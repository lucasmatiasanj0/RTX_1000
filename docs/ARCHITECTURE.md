# RTX-1000: architecture and project report

*Status as of 24 November 2026, commit `3855627` on `main`.*

This report explains what RTX-1000 is, how it is built, why it is built that way, and
what is still missing. It covers the live audio rig, the software layers, the threading
model, every effect section, the tempo/sync system, the build and test setup, and the
technical decisions in the order they were made (including the ones that turned out wrong
and were corrected).

---

## Contents

1. [What RTX-1000 is](#1-what-rtx-1000-is)
2. [Status at a glance](#2-status-at-a-glance)
3. [The live rig: where RTX-1000 sits](#3-the-live-rig-where-rtx-1000-sits)
4. [Software architecture](#4-software-architecture)
5. [Threads and real-time rules](#5-threads-and-real-time-rules)
6. [The engine and the signal chain](#6-the-engine-and-the-signal-chain)
7. [Clock, tempo and sync](#7-clock-tempo-and-sync)
8. [Effect sections](#8-effect-sections)
9. [DSP building blocks](#9-dsp-building-blocks)
10. [The app layer: parameters, UI, settings](#10-the-app-layer-parameters-ui-settings)
11. [Build, dependencies and tooling](#11-build-dependencies-and-tooling)
12. [Testing](#12-testing)
13. [Performance and latency](#13-performance-and-latency)
14. [Technical decisions over time](#14-technical-decisions-over-time)
15. [Known problems and next steps](#15-known-problems-and-next-steps)
16. [Glossary](#16-glossary)

---

## 1. What RTX-1000 is

RTX-1000 is a native Windows remix-effects station for DJs, built from the blueprint
*"Virtual RMX-1000 – Blueprint & Action Plan"*. It recreates the workflow of a hardware
remix station: **Isolate FX**, **Scene FX** (Build Up / Break Down), **X-Pad FX** and
**Release FX**, all locked to one beat clock. It processes rekordbox's live master on its
way to a Pioneer DDJ-FLX4 controller.

![RTX-1000 main window](images/rtx-1000-ui.png)

*The app on the development laptop: Isolate (left), Scene (centre), Release and master
wet/dry (right), X-Pad strip (bottom), meters (far right), and the status line with
driver, buffer, latency, "cue in sync", AUTO BPM and Link state.*

Requirements from the blueprint that shaped every decision:

| Requirement | What it means in the code |
|---|---|
| 32-bit float, **bit-identical bypass** | Every section and the engine leave samples untouched when neutral; tests compare bytes (`memcmp`). |
| **Low latency** (< 10 ms round trip) | Nothing adds look-ahead; RTX-1000 reports 0 samples of latency. The remaining latency is the audio driver path. |
| **No clicks** | Every control is smoothed (5–20 ms ramps); effect switches cross-fade; tests measure the largest sample-to-sample step. |
| Native Windows app + VST3 | JUCE: one codebase builds a Standalone `.exe` and a `.vst3`. |
| Feature parity with the original's sections | Isolate, Scene (5 + 5 effects), X-Pad, Release, BPM sync. |
| Real-time safety | No allocation, locks, file I/O or logging on the audio thread. |

The artwork, names and sounds are original; there are no third-party logos or samples.

---

## 2. Status at a glance

| # | Blueprint step | Status |
|---|---|---|
| 1 | Project setup (JUCE + CMake, Standalone + VST3, CI) | ✅ |
| 2 | Audio I/O (ASIO, device/rate/buffer, latency readout, null test) | ✅ |
| 3 | Routing rekordbox → app → FLX4 | 🟡 working through Voicemeeter Banana; low-latency mode pending (FLX4 was unplugged) |
| 4 | Core DSP library | ✅ |
| 5 | Clock (tap, manual, auto BPM, beat phase) | ✅ AUTO BPM + kick phase lock; optional Ableton Link |
| 6 | Scene FX | ✅ |
| 7 | Isolate FX | ✅ |
| 8 | X-Pad FX | ✅ |
| 9 | Release FX | ✅ |
| 10 | UI | 🟡 all panels; polish pending |
| 11 | MIDI learn and presets | ⬜ |
| 12 | Quality pass (listening, 4-hour run, 64-sample buffers) | ⬜ |
| 13 | Packaging (installer, signing) | ⬜ |

**Codebase:** about 6,500 lines of C++ (4,700 in `src/`, 1,800 in `tests/`) plus 200 lines
of PowerShell tooling. **85 unit tests**, all passing on Windows (MSVC) and, for the
earlier steps, on Linux (GCC).

---

## 3. The live rig: where RTX-1000 sits

### 3.1 The problem

rekordbox cannot load third-party plug-ins, so RTX-1000 cannot live *inside* rekordbox.
It has to sit **between rekordbox's audio output and the FLX4's sound card**. On
Windows, ASIO (the low-latency driver model) normally lets one application open only
**one** driver, but RTX-1000 needs rekordbox's audio *in* and the FLX4 *out*.

### 3.2 The chosen route: Voicemeeter Banana's Insert

```mermaid
flowchart LR
    RB["rekordbox<br/>(audio device:<br/>Voicemeeter Virtual ASIO)"]
    subgraph VM ["Voicemeeter Banana"]
        VAIO["Voicemeeter Input strip<br/>ch 1/2 master<br/>ch 3/4 headphone cue"]
        INS["Patch Insert<br/>channels 7-10"]
        A1["Hardware out A1"]
    end
    subgraph RTX ["RTX-1000.exe (ASIO: Voicemeeter Insert Virtual ASIO)"]
        FX["ch 1/2: effects chain"]
        CUE["ch 3/4: cue passed through<br/>untouched"]
    end
    FLX["DDJ-FLX4<br/>(Windows USB audio, 4 ch)<br/>master out + headphones"]

    RB --> VAIO --> INS
    INS -- "7/8" --> FX
    INS -- "9/10" --> CUE
    FX --> A1
    CUE --> A1
    A1 --> FLX
```

* rekordbox plays into **Voicemeeter Virtual ASIO** (8 channels): master on 1/2,
  headphone cue on 3/4. The Windows device "Voicemeeter Input" is not used: Windows
  exposes it as stereo only, which is why the cue was lost at first.
* Voicemeeter's **Insert** hands channels 7–10 of its mixer (the Voicemeeter Input
  strip's channels 1–4) to whatever ASIO application opens **Voicemeeter Insert Virtual
  ASIO**: RTX-1000. That is a single ASIO device carrying both input and output, so the
  one-driver limit doesn't bite.
* Voicemeeter sends the result to hardware output **A1 = the DDJ-FLX4**, whose Windows
  device has 4 channels (master 1/2, headphones 3/4). The FLX4 needs no driver of its
  own: AlphaTheta confirms it runs on Windows' standard USB audio driver.

### 3.3 The timing rule

> **Every output path takes the same route with the same latency, and RTX-1000 adds no
> latency of its own.**

The headphone cue goes through RTX-1000 too, untouched. If it bypassed the insert, the
headphones would hear the music earlier than the speakers, which makes beatmatching by
ear harder. RTX-1000's status line shows **"cue in sync"** when the rule holds and
**"cue NOT routed through RTX-1000"** when it doesn't.

### 3.4 Setup tooling

The whole Voicemeeter side is scripted through Voicemeeter's remote-control DLL
(`VoicemeeterRemote64.dll`) in `tools/voicemeeter/`:

| Script | Does |
|---|---|
| `setup.ps1` | One command: routing, low-latency output, strip check. Refuses to touch anything while the FLX4 is unplugged. |
| `setup-routing.ps1` | A1 = DDJ-FLX4 (WDM), insert on channels 7–10. |
| `set-output.ps1` | A1 driver mode and buffer: KS 64 (lowest latency) or WDM 128 (safe); falls back to WDM 128 so the FLX4 is never left silent. |
| `check-strip.ps1` | Verifies the Voicemeeter Input strip goes to A1, unmuted, at 0 dB. |
| `levels.ps1` | Live peak levels at the input and at A1, channel by channel: shows where a signal stops. |

The routing manual, including how to do each step by hand, is in [ROUTING.md](ROUTING.md).

---

## 4. Software architecture

### 4.1 Layers

```mermaid
flowchart TB
    subgraph APP ["App layer (JUCE)  src/plugin/"]
        PROC["RtxAudioProcessor<br/>parameters, block entry, Link"]
        ED["RtxAudioProcessorEditor<br/>UI, shortcuts, status line"]
        LINK["LinkSync<br/>(Ableton Link, pimpl)"]
    end
    subgraph ENG ["Engine  src/engine/  (no JUCE)"]
        E["Engine<br/>chain, true bypass, wet/dry,<br/>limiter, clock, AUTO BPM"]
        S["FxSection interface"]
    end
    subgraph FX ["Effect sections  src/fx/  (no JUCE)"]
        ISO["IsolateFx"]
        SCN["SceneFx + StereoEcho"]
        XP["XPadFx"]
        REL["ReleaseFx"]
    end
    subgraph DSP ["DSP library  src/dsp/  (header-only, no JUCE)"]
        D1["Biquad, LinkwitzRiley, DelayLine,<br/>SmoothedValue, SoftLimiter, Clock"]
        D2["PitchShifter, Reverb, BitCrusher,<br/>Noise, Dynamics"]
        D3["TempoTracker, BeatPhaseMeter"]
    end
    T["tests/  (85 tests, no JUCE)"]

    ED --> PROC
    PROC --> E
    PROC --> LINK
    E --> S
    S -. "implemented by" .-> ISO & SCN & XP & REL
    ISO & SCN & XP & REL --> DSP
    E --> DSP
    T --> E
    T --> FX
    T --> DSP
```

The key design decision: **everything that touches audio is plain C++20 with no JUCE
dependency** (`src/dsp`, `src/fx`, `src/engine`, built as the static library
`rtx_engine`). Only `src/plugin` knows about JUCE. That gives:

* fast, deterministic unit tests that build anywhere (they ran on Linux in the cloud and
  on Windows), with no audio device or GUI;
* the same engine in the Standalone app and in the VST3;
* a clean place to enforce real-time rules.

### 4.2 Directory map

```
src/dsp/        DSP building blocks (header-only)
  Biquad.h            RBJ biquad, TDF-II, double state, denormal flush
  LinkwitzRiley.h     LR4 crossover + 3-band splitter (sums flat)
  DelayLine.h         circular buffer, fractional reads
  SmoothedValue.h     linear parameter ramps
  SoftLimiter.h       stereo-linked limiter + soft clip
  Clock.h             BPM, beat position, tap tempo, external sync
  PitchShifter.h      two-head delay pitch shifter
  Reverb.h            8 combs + 4 all-passes per side (wet only)
  BitCrusher.h        bit depth + sample-rate reduction
  Noise.h             xorshift white noise
  Dynamics.h          envelope follower, gate
  TempoTracker.h      AUTO BPM: tempo from the music
  BeatPhaseMeter.h    where the kick sits against the grid
src/engine/     Engine (chain, bypass, wet/dry, limiter, clock, AUTO BPM), FxSection
src/fx/         IsolateFx, SceneFx (+ StereoEcho), XPadFx, ReleaseFx
src/plugin/     JUCE processor, editor, LinkSync
tests/          dependency-free test harness + 85 tests
tools/          Voicemeeter setup and diagnostics (PowerShell)
docs/           ROADMAP.md, ROUTING.md, this report
```

### 4.3 The section interface

Every effect section implements one small interface (`src/engine/FxSection.h`):

```cpp
class FxSection {
public:
    virtual void prepare (double sampleRate, int maxBlockSize, int numChannels) = 0; // may allocate
    virtual void reset() noexcept = 0;
    virtual void process (float* const* channels, int numChannels, int numSamples,
                          const dsp::Clock& clock) noexcept = 0;                       // real-time
};
```

The engine owns the sections in chain order and passes every one of them the same
`Clock`, so all tempo-based behaviour agrees on the beat.

---

## 5. Threads and real-time rules

```mermaid
flowchart LR
    subgraph MSG ["Message thread (UI)"]
        UI["Editor<br/>30 Hz timer: meters,<br/>status, BPM mirror"]
        TMR["Processor timer 5 Hz:<br/>Link on/off"]
    end
    subgraph AUD ["Audio thread (ASIO callback)"]
        PB["processBlock"]
    end
    PARAMS[("Parameters<br/>atomic floats")]
    REQ[("Requests<br/>atomic flags/counters:<br/>tap, auto ramp, X-Pad touch,<br/>release, phase measure, nudge")]
    DISP[("Display values<br/>atomics: BPM, beat, depth,<br/>peaks, CPU, lock state")]

    UI -- "knob/button" --> PARAMS
    UI -- "momentary actions" --> REQ
    PARAMS -- "read each block" --> PB
    REQ -- "exchange each block" --> PB
    PB -- "store each block" --> DISP
    DISP --> UI
```

Rules enforced in the design:

* **No allocation on the audio thread.** All buffers (delay lines, reverb combs, the
  10-second Release history, the X-Pad capture, the tempo tracker's 6-second window and
  its correlation array) are allocated in `prepare()`.
* **No locks.** UI → audio communication is through atomics only: parameter values
  (JUCE's `AudioProcessorValueTreeState` raw atomics), and request flags/counters that
  the audio thread `exchange()`s once per block. Audio → UI is through atomics the UI
  polls at 30 Hz.
* **Heavy work is spread over blocks.** The tempo tracker computes its autocorrelation
  40 lags per audio block, so no callback spikes.
* **Link** is switched on and off on the message thread (Link's `enable()` isn't
  real-time safe), while its session state is read on the audio thread with the
  real-time-safe `captureAudioSessionState()`.

### 5.1 One audio block

```mermaid
sequenceDiagram
    participant H as ASIO driver
    participant P as RtxAudioProcessor
    participant L as LinkSync
    participant E as Engine
    participant S as Sections

    H->>P: processBlock(4 channels)
    P->>P: input peak (master only)
    P->>E: forward parameters (atomics)
    alt Link on and a peer connected
        P->>L: capture(sample time, offset)
        L-->>P: tempo, beat
        P->>E: syncClock(tempo, beat)
    end
    P->>E: process(channels 1-2 only)
    E->>E: taps, nudges, phase-measure requests
    E->>E: tempo tracker + kick phase on dry input
    alt fully bypassed
        E-->>P: untouched (bit-identical)
    else
        E->>E: copy dry
        E->>S: Isolate → Scene → X-Pad → Release
        E->>E: wet/dry mix, limiter, bypass cross-fade
    end
    E-->>P: done (clock advanced)
    P->>P: output peak, CPU load
    Note over P: channels 3-4 (headphone cue) never touched
```

---

## 6. The engine and the signal chain

```mermaid
flowchart LR
    IN(["Input<br/>master L/R"]) --> DRY["copy dry"]
    DRY --> ISO["Isolate FX"] --> SCN["Scene FX"] --> XP["X-Pad FX"] --> REL["Release FX"]
    REL --> MIX["master wet/dry<br/>(smoothed)"]
    DRY -. dry .-> MIX
    MIX --> LIM["soft limiter<br/>(switchable)"]
    LIM --> BYP["bypass cross-fade<br/>10 ms"]
    DRY -. dry .-> BYP
    BYP --> OUT(["Output"])
    IN -. "FX OFF: true bypass,<br/>nothing touched" .-> OUT
```

* **True bypass.** When FX is off and its 10 ms fade has finished, the engine returns
  without writing a single sample: the output is the input, byte for byte
  (`engine_bypass_is_bit_identical`). Each section also has its own neutral state that is
  bit-identical (centre Scene knob, Isolate at 0 dB with no effect, idle X-Pad, idle
  Release).
* **Click-free transitions.** Turning FX on/off cross-fades dry and processed over 10 ms.
* **Wet/dry at 100 %** passes the effects' output through exactly. (`dry + 1·(wet − dry)`
  is not always bit-equal to `wet` in floating point; this was found by a test.)
* **Soft limiter:** stereo-linked peak gain computer, instant attack, 80 ms release,
  ceiling −0.3 dBFS, soft knee from 90 % of the ceiling; transparent below the knee.
* **Block size safety:** if a host sends more samples than it announced, the engine
  splits the block instead of dropping processing.
* **Clock:** advanced once per block, after the sections, so every section sees the beat
  position of the block's first sample.

---

## 7. Clock, tempo and sync

All tempo-based behaviour (echo times, rolls, Trans chops, auto ramps, release lengths)
reads one `dsp::Clock`: a tempo and a running beat position. Four things can drive it.

```mermaid
flowchart TB
    LINKQ{"Link on and<br/>a peer connected?"}
    AUTOQ{"AUTO BPM on?"}
    LINKQ -- yes --> LINKD["Ableton Link:<br/>session tempo + beat<br/>(+ sync offset in ms)"]
    LINKQ -- no --> AUTOQ
    AUTOQ -- yes --> AUTOD["AUTO BPM:<br/>TempoTracker sets the tempo,<br/>BeatPhaseMeter keeps the grid on the kick"]
    AUTOQ -- no --> MAN["Manual BPM / TAP<br/>(SYNC button aligns the phase once)"]
    LINKD --> CLK[("Clock")]
    AUTOD --> CLK
    MAN --> CLK
```

### 7.1 AUTO BPM (default)

The DJ uses rekordbox normally, tempo faders included, and RTX-1000 follows **by ear**.

```mermaid
flowchart LR
    X(["dry input<br/>(mono)"]) --> B1["kick band<br/>LP 150 Hz (×2)"]
    X --> B2["hi-hat band<br/>HP 4 kHz"]
    B1 --> F["onset strength per 5.3 ms hop:<br/>rise in log energy<br/>kick + 0.5 × hi-hat"]
    B2 --> F
    F --> W["6 s window<br/>Gaussian smoothing"]
    W --> AC["autocorrelation at whole-frame lags<br/>(40 lags per audio block)"]
    AC --> SC["score each tempo 70–180 BPM:<br/>correlation at 1, 2, 3, 4 beats<br/>(cubic interpolation)"]
    SC --> CO["coarse: 0.5 BPM steps<br/>× preference for ~125 BPM"]
    CO --> FI["fine: 0.01 BPM steps<br/>(no preference)"]
    FI --> DEC["decision rules<br/>(state diagram below)"]
    B1 --> K["kick share =<br/>energy below 150 Hz / total"]
    K --> DEC
```

Why each part is there:

| Part | Reason |
|---|---|
| Two bands (kick, hi-hat) | The kick carries the beat; hi-hats help on sparse kicks. Log-energy rises are level-independent. |
| Autocorrelation at whole-frame lags + cubic interpolation | Correlating against a linearly interpolated copy snapped every estimate to a whole number of frames (128 → 127.84). Interpolating the correlation itself has no such bias. |
| Comb over 1–4 beats | A true beat period also correlates at its multiples; this sharpens the peak. |
| Preference for ~125 BPM (coarse search only) | Resolves half/double tempo (64 vs 128). Applied in the fine search too, its slope biased results toward 125. |
| Kick share | Absolute measure of "is there a kick or bass": ~0.9 on beats, ~0.00 on vocals or hats. The first attempt (log flux) couldn't tell vocals from kicks. |

Decision rules, which mirror how a DJ actually changes tempo:

```mermaid
stateDiagram-v2
    [*] --> Listening
    Listening --> Locked: two analyses agree (within 1%)
    state Locked {
        [*] --> Check
        Check --> Hold: no kick or bass (share below 0.2) - vocal part, breakdown
        Check --> Follow: best tempo within 4 percent still explains the rhythm
        Check --> JumpCandidate: another tempo clearly wins
        Follow --> Check: over 0.3 BPM away = fader move, taken at once - else median of 5, moved only if 0.02 BPM or more
        JumpCandidate --> Check: needs 6 analyses in a row (about 6 s), each with a kick
        Hold --> Check: next analysis
    }
```

Measured on test loops: locks in under 10 s; steady tempo varies **at most 0.03 BPM**
(98–174 BPM, and 130 BPM with a 16-second vocal part pulsing at 104); within 0.05 BPM
of the true tempo; a 126 → 129 BPM fader move is followed; a new, non-beatmatched track
at another tempo is taken after ~6 s; noise and steady tones never lock.

### 7.2 Keeping the grid on the kick

`BeatPhaseMeter` low-passes the input to the kick band, follows its envelope (0.5 ms
attack, 30 ms release) and counts a kick whenever the envelope rises above twice its
300 ms average. For each kick it notes the grid's beat phase; the **circular mean** of
those phases is how far the kicks sit from our beat lines, and its concentration is the
confidence. A 0.6-beat gap after each kick keeps an off-beat bass out.

* With AUTO BPM, the engine re-measures continuously (every 8 kicks) and nudges the grid
  by 80 % of the error, **capped at 0.1 beat per measurement**.
* The **SYNC** button (key A) runs one 16-kick measurement: with Link it adds the result
  to the Link sync offset, with a manual clock it nudges the phase.

### 7.3 Ableton Link (optional, off by default)

rekordbox can share its tempo over Link, which is exact and instant. But in rekordbox,
Link makes the deck **follow** the Link session tempo, which limits the tempo fader. And
on the development laptop, RTX-1000 joined first with a default 120 BPM, and rekordbox
adopted it, pulling a 130 BPM deck down to 120. Hence:

* Link is **off by default**; AUTO BPM is the default.
* When Link starts, RTX-1000 proposes its **current** tempo, never a fixed default.
* RTX-1000 only listens: it never commits tempo changes to the session.
* Quantum 4 (bars line up); a **sync offset** (−250 … +250 ms) shifts the grid against
  the music, set by ear or by SYNC.
* X-Pad realigns to the next grid line when the external beat jumps (seek, track load),
  instead of firing a burst of catch-up hits.

---

## 8. Effect sections

### 8.1 Isolate FX

```mermaid
flowchart LR
    IN(["in"]) --> SPL["LR4 crossovers<br/>250 Hz / 2.5 kHz"]
    SPL --> LO["LOW"] & MI["MID"] & HI["HI"]
    LO --> FXL["effect if selected"] --> GL["level: kill … +6 dB"]
    MI --> FXM["effect if selected"] --> GM["level"]
    HI --> FXH["effect if selected"] --> GH["level"]
    GL & GM & GH --> SUM["Σ"] --> OUT(["out"])
```

* **Crossovers:** 4th-order Linkwitz-Riley. The low band gets the all-pass of the upper
  crossover, so LOW + MID + HIGH sums flat (within 0.01 dB in tests).
* **Band level:** from kill (−40 dB on the knob = silence) to +6 dB, 10 ms ramps.
* **Effects on the selected bands:** Cut/Add (bipolar: cut to silence or add +6 dB),
  Trans (beat-synced chop, 1/16–1 beat, 1.5 ms edges; left inverts the rhythm), Gate
  (threshold −60 … −10 dB, 1/20/60 ms attack/hold/release), Drive (tanh saturation).
* **Neutral = bit-identical**, while the crossovers keep running on a copy so engaging is
  seamless. Effect changes ramp the amount to zero, swap, and ramp back.
* Separation between bands is limited by the crossover slopes (~30–38 dB at the test
  frequencies); that is physics, not a bug.

### 8.2 Scene FX

One bipolar knob: right = Build Up, left = Break Down, centre = nothing (bit-identical).
Processed in 32-sample sub-blocks; gains follow the knob per sample, filter coefficients
per sub-block.

| Side | Effect | What it does |
|---|---|---|
| Build Up | BPF Echo | band-pass sweeping 250 Hz → 8 kHz into a ½-beat echo with rising feedback |
| | Echo | synced echo; time shortens 1 → ½ → ¼ beat as the knob turns |
| | Noise | white noise through a high-pass rising 300 Hz → 9 kHz |
| | Spiral Up | ½-beat echo with a pitch shifter in the loop: each repeat climbs |
| | Reverb Up | growing reverb, high-pass 100 Hz → 1.2 kHz into the tail |
| Break Down | HPF Echo | high-pass 20 Hz → 8 kHz on the music + echo |
| | LPF Echo | low-pass 20 kHz → 250 Hz + echo |
| | Crush Echo | bit-crusher (16 → 4 bits, sample-rate hold) into a ¼-beat echo |
| | Spiral Down | repeats fall in pitch; dry pulled back |
| | Reverb Down | the dry fades out while a darkening reverb tail takes over |

* **StereoEcho** (shared by seven effects): delay → optional pitch shift → optional loop
  filter → tanh-limited feedback; delay time glides (40 ms) so time changes never click.
* **Auto ramp:** AUTO BUILD / AUTO BREAK ramp the knob to full over LENGTH (1–32 beats),
  then hold; moving the knob or pressing again cancels.
* Switching effects while engaged cross-fades over 10 ms; tails are cleared once the
  knob is back at centre.

### 8.3 X-Pad FX

```mermaid
flowchart LR
    STRIP["strip zone 1/1 … 1/16<br/>(latch or hold)"] --> SCHED["roll scheduler<br/>quantized to the grid"]
    SCHED -- "drum source" --> V["8 voices<br/>pitch, decay, filter, level"]
    SCHED -- "Beat Repeat" --> CAP["capture the music<br/>loop the slice"]
    V --> SUM["+ music"]
    CAP --> SUM
```

* **Sounds:** Kick, Snare, Clap and Hi-Hat are **synthesised in code** at the device
  sample rate (original, no samples), with per-sound level, pitch (±12 st), decay and
  low-pass filter. Each slot can take a custom sample (`setSample`); loading files comes
  with step 11.
* **Rolls:** quantize on starts on the next grid line (a press up to 0.02 beat late snaps
  back onto the line it just passed); quantize off starts at the touch. Speed changes
  while rolling follow the grid. **LATCH** (default): click to start, click again to stop.
* **Voices:** 8 sounding at most; the oldest beyond that fades out in 1.5 ms.
* **Beat Repeat:** captures the music from the quantized start and loops a slice of the
  roll length, with 2 ms cross-fades at every wrap and a 5 ms fade back to live.

### 8.4 Release FX

Pressing **RELEASE** plays the chosen effect for LENGTH (½–8 beats), then the music
returns with a 10 ms fade. The processor also returns Isolate, Scene and X-Pad to neutral
at the same moment.

| Effect | How |
|---|---|
| Vinyl Brake | reads an always-running 10 s input history at a rate falling 1 → 0; fades over the last 15 % |
| Echo | the dry cuts; a ½-beat echo that was primed with the live input rings out. Send and feedback ramp together over 10 ms, so the cut leaves no hard edge in the loop |
| Back Spin | the history is read backwards: "grabbed" from +1 to −3 speed in 8 % of the time, then running down to a stop |
| FX Off | no sound effect: only clears the other sections (the blueprint's "opposite mode") |

---

## 9. DSP building blocks

| Block | Algorithm | Used by | Key tests |
|---|---|---|---|
| `SmoothedValue` | linear ramp that lands exactly on the target | everything | lands exactly; skip ≡ stepping |
| `Biquad` | RBJ cookbook, transposed DF-II, double state, flush < 1e−20 | filters everywhere | DC/Nyquist; decays to exact zero without denormals |
| `LinkwitzRiley4`, `ThreeBandSplitter` | 2 × Butterworth per side; all-pass phase match | Isolate | sums flat (±0.01 dB at 44.1/48/96 kHz); −6 dB at the crossover |
| `DelayLine` | power-of-two ring, linear fractional read | echoes, pitch shifter | integer/fractional reads |
| `PitchShifter` | two read heads, sin²/cos² cross-fade (sums to 1) | Spiral | pitch within 2 % (±12, +7 st); level within 3 dB |
| `Reverb` | 8 damped combs + 4 all-passes per side (public-domain Freeverb tunings) | Scene, Release | size sets tail; decays to zero; stable at full scale |
| `BitCrusher` | mid-tread quantiser + fractional sample hold | Crush Echo | transparent at 24 bits; level count and hold alignment |
| `NoiseGenerator` | xorshift32 | Noise, drum synthesis | uniform, zero mean, deterministic |
| `EnvelopeFollower`, `Gate` | one-pole peak follower; ramped gate with hold | Isolate Gate | attack/release times; no clicks |
| `SoftLimiter` | see §6 | Engine | transparent below threshold; never above the ceiling |
| `Clock` | tempo, beat position, tap tempo (average of the last 4 intervals, 2 s timeout), external sync | all timed effects | beat maths, rounding, tap |
| `TempoTracker` | see §7.1 | AUTO BPM | 9 tests |
| `BeatPhaseMeter` | see §7.2 | AUTO BPM, SYNC | phase within 0.01 beat; gives up without a kick |

---

## 10. The app layer: parameters, UI, settings

### 10.1 Processor

`RtxAudioProcessor` (JUCE) owns the parameters, the engine and Link. It is the only
place that knows about JUCE buses:

* **Standalone app:** one **4-channel** main bus: channels 1–2 master (effects), 3–4
  headphone cue (untouched). One bus because JUCE's standalone wrapper disables every
  non-main bus at start-up.
* **VST3:** plain stereo (or mono).
* Reports **0 samples** of latency to the host.

Parameters (all automatable, saved with the app's state):

| Area | Parameters |
|---|---|
| Global | FX On, Master Wet/Dry, Output Limiter, BPM, Auto BPM, Link, Link Sync Offset |
| Isolate | On, Low/Mid/High level, Low/Mid/High FX select, FX type, FX amount, Trans rate |
| Scene | On, depth, Build Up FX, Break Down FX, Length |
| X-Pad | On, sound, Quantize, Latch, and per sound: level, pitch, decay, filter |
| Release | On, FX type, Length |

Momentary actions (TAP, AUTO BUILD/BREAK, X-Pad strip, RELEASE, SYNC) are not
parameters; they go through the atomic request channels described in §5.

### 10.2 Editor

* Original dark look; resizable 16:9 window (720×420 up to 4K); bipolar knobs draw from
  their centre; a ring around the Scene knob shows the depth actually applied (it follows
  auto ramps).
* Tooltips on every control (the editor owns a `TooltipWindow`; without one, JUCE shows
  none, which went unnoticed until step 8).
* **Status line:** driver, sample rate, buffer, driver-reported round trip, cue routing,
  AUTO BPM state, Link state, SYNC results, CPU.
* Keyboard shortcuts: F, L, T/Space, S, B, N, ←/→, Esc, I, 1/2/3, X, 6–0, R, A (see the
  README).

### 10.3 Settings

The standalone app stores its state and audio-device setup in
`%APPDATA%\RTX-1000\RTX-1000.settings`: ASIO device "Voicemeeter Insert Virtual ASIO",
input and output channels 7–10 (bitmask `1111000000`).

---

## 11. Build, dependencies and tooling

```mermaid
flowchart LR
    CM["CMakeLists.txt"] --> ENGL["rtx_engine<br/>(static lib, C++20, PIC)"]
    CM --> TST["rtx_tests<br/>(no JUCE)"]
    CM --> PLG["RTX1000<br/>Standalone .exe + VST3"]
    JUCE["JUCE 8.0.9<br/>(FetchContent)"] --> PLG
    LINKL["Ableton Link 3.1.5<br/>+ asio-standalone<br/>(FetchContent)"] --> PLG
    ASIO["Steinberg ASIO SDK 2.3.4<br/>third_party/asiosdk<br/>(git-ignored)"] -. "-DRTX_ASIO_SDK_DIR" .-> PLG
    ENGL --> TST
    ENGL --> PLG
```

| Item | Choice |
|---|---|
| Language | C++20 |
| Framework | JUCE 8.0.9, fetched at configure time |
| Build | CMake (≥ 3.22); on the laptop the Visual Studio 2022 Build Tools (MSVC 14.44) and their bundled CMake 3.31 |
| ASIO | Steinberg ASIO SDK 2.3.4, kept out of git (`third_party/asiosdk`); without it the app builds with WASAPI only |
| Link | Ableton Link 3.1.5 (option `RTX_WITH_LINK`, on), headers only, kept behind a pimpl so its networking headers don't leak into the rest |
| CI | GitHub Actions: Linux job builds and runs the tests without JUCE; Windows job builds the Standalone and VST3 and uploads them (without ASIO, since the SDK isn't in the repo) |
| Options | `RTX_BUILD_PLUGIN`, `RTX_BUILD_TESTS`, `RTX_WITH_LINK`, `RTX_ASIO_SDK_DIR` |

Development happened in two environments: a Linux cloud container (steps 1–7, Linux
builds and tests, screenshots under a virtual display) and then directly on the Windows
laptop with the DDJ-FLX4 (from step 8 on: MSVC builds, ASIO, Voicemeeter, real devices).

---

## 12. Testing

* **Harness:** a 50-line, dependency-free test framework (`tests/TestHarness.h`):
  `RTX_TEST`, `RTX_CHECK`, `RTX_CHECK_NEAR`; `rtx_tests [filter]` runs a subset.
* **Signals:** deterministic generators (`tests/TestSignals.h`): sines, xorshift noise,
  plus synthetic dance loops (kick on every beat, hi-hat on the off-beats, optional
  tempo curves), vocal-like bursts and basslines for the tempo tests.
* **What the tests measure:** exact equality for every "bit-identical" claim
  (`memcmp`); maximum sample-to-sample step for every "no clicks" claim; exact sample
  positions for every "on the grid" claim; dB levels for filters and crossovers; BPM
  error and spread for the tempo tracker.

| File | Tests | Covers |
|---|---|---|
| DspTests.cpp | 13 | smoothing, biquads, crossovers, delay, clock, limiter |
| DspTests2.cpp | 10 | noise, crusher, pitch shifter, reverb, envelope, gate |
| EngineTests.cpp | 6 | true bypass, null at any mix, click-free bypass, block splitting, limiting, tap |
| IsolateFxTests.cpp | 11 | neutral/disabled null, kill/boost, Cut/Add, Trans grid, Gate, Drive, clicks |
| SceneFxTests.cpp | 11 | centre null, all 10 effects, click-free engage/switch, echo timing, auto ramp |
| XPadFxTests.cpp | 13 | idle null, sounds, quantized/unquantized rolls, speed change, Link jumps, pitch, beat repeat |
| ReleaseFxTests.cpp | 7 | idle null, FX Off, brake, echo cut, back spin, clicks, retrigger |
| SyncTests.cpp | 14 | phase meter, tempo tracker accuracy, lock time, fader moves, vocal hold, jumps, ≤ 0.03 BPM spread, engine auto mode |
| **Total** | **85** | |

**Not covered by automated tests:** the JUCE layer (parameters, editor, buses, Link,
the RELEASE action that resets other sections), real music, real devices, listening.

---

## 13. Performance and latency

**CPU** (per effect, one core, 48 kHz, 64-sample blocks; measured in the Linux build
environment):

| Section | Worst case |
|---|---|
| Scene FX | 0.96 % (Spiral Up) |
| Isolate FX | 1.16 % (Drive on all bands) |
| Whole app on the laptop (status line) | 1–2 % |

Blueprint budget: under 15 % of one core.

**Latency** (driver-reported round trip on the development laptop):

| Setup | Round trip |
|---|---|
| Windows Audio (WASAPI shared), 480-sample buffer, no routing | 20 ms |
| Voicemeeter Insert, default buffering (insert 512) | 32 ms |
| Voicemeeter WDM 128 → insert 256 | **16 ms** (current working setup) |
| Voicemeeter WDM 64 | refused by Voicemeeter (WDM minimum is 128) |
| Voicemeeter KS 64 | pending: the FLX4 was unplugged when it was tried |

RTX-1000 itself adds **0** samples. Headphone vs speaker offset: **0** by construction
(§3.3). The real end-to-end latency (including rekordbox's own buffer) has not been
measured; that needs a loopback cable.

---

## 14. Technical decisions over time

```mermaid
timeline
    title RTX-1000 on 24 November 2026 (commit times)
    01h27 : Project setup - JUCE + CMake, JUCE-free engine, true bypass, CI
    12h12 : Core DSP library complete
    12h27 : Scene FX
    12h35 : Isolate FX
    15h13 : X-Pad FX - first build on the Windows laptop
    15h34 : Release FX
    16h25 : Voicemeeter route working, ASIO build
    17h07 : Ableton Link, X-Pad latch
    17h34 : SYNC - kick phase measurement
    18h13 : AUTO BPM, Link off by default
    18h29 : Hold tempo in vocal parts
    18h53 : Tempo spread at most 0.03 BPM
    19h48 : Cue through RTX-1000 - headphones and speakers in sync
```

| When (commit) | Decision | Alternatives considered | Why |
|---|---|---|---|
| Step 1 (`f241bbc`) | JUCE for the app, **engine and DSP without JUCE** | All-JUCE | One codebase for Standalone + VST3; DSP testable anywhere without devices |
| Step 1 | Own 50-line test harness | Catch2/doctest | No extra download for CI on Windows; enough for what's needed |
| Step 1 | True bypass returns without touching samples; 10 ms cross-fade around it | Always run the chain | The blueprint's bit-identical requirement; null test proves it |
| Step 1 | ASIO SDK optional and outside git | Vendor it | Steinberg's licence; builds still work with WASAPI |
| Step 4 (`4b855c7`) | Simple, cheap algorithms: two-head pitch shifter, Freeverb-style reverb | Phase vocoder, convolution | Low latency and CPU; good enough for effect tails; revisit after listening |
| Step 4 | Bit-crusher off-by-one found by a test, fixed | — | Held samples were misaligned |
| Step 6 (`3c81849`) | One `StereoEcho` shared by 7 Scene effects; delay-time glide | Separate echoes | Less code, consistent sound; glide avoids clicks when the time changes |
| Step 6 | Reverb Up high-pass capped at 1.2 kHz (was 3 kHz) | — | At 3 kHz the effect was nearly silent on bass-heavy music (test failure) |
| Step 7 (`1f66ae4`) | Crossovers keep running while neutral | Start them on demand | Engaging is seamless with no filter transient |
| Step 7 | Effect switch → ramp out, swap, ramp in | Instant swap | No clicks; a bug where picking an effect while idle left "neutral" was found and fixed |
| Step 8 (`2016e25`) | Drum sounds **synthesised in code** | Bundled samples | Original sounds, no licensing, any sample rate |
| Step 8 | Engine passes 100 % wet output through exactly | Always mix | `a + 1·(b − a) ≠ b` in floats broke a bit-exact test |
| Step 8 | Late press snaps back onto the grid line it just passed | Always wait for the next line | Musicians press slightly late; later hits must stay on the grid (bug found by hand-checking expected timings) |
| Step 8 | Editor gets a `TooltipWindow` | — | Without it JUCE shows no tooltips at all |
| Step 9 (`bd22f9d`) | Release Echo: send and feedback ramp together over 10 ms | Hard cut | A hard cut leaves an edge in the loop that clicks on every repeat |
| Step 9 | Release also returns the other sections to neutral | Effect only | The blueprint: "every other active effect switches off cleanly" |
| Routing (`fbdb8d7`) | **Voicemeeter Banana Insert** as the hub | VB-Cable + own two-device mode with drift correction | One ASIO device, no new clock-drift code, lower latency; scripted setup |
| Routing | A1 = FLX4 via WDM, buffer 128 | KS | KS name was ambiguous at first; WDM is VB-Audio's recommendation; 512 → 128 halved the latency (32 → 16 ms) |
| Routing | rekordbox on **Voicemeeter Virtual ASIO** | Windows "Voicemeeter Input" | That device is stereo only, so the headphone cue was dropped |
| Link (`1fd2a55`) | Ableton Link for instant, exact tempo | Audio detection only | rekordbox shares its analysed BPM and beat grid |
| Link | X-Pad realigns to the next grid line on beat jumps | Catch up | Seeks/track loads would fire bursts or double hits (test) |
| SYNC (`8b0d071`) | Measure the kick's phase (circular mean) and correct | Fixed offset by ear only | Automatic, accurate to ~5 ms in tests |
| AUTO BPM (`ca7eacd`) | **Tempo from the audio by default; Link off by default** | Link as main source | In rekordbox, Link locks the deck tempo; RTX-1000 had imposed 120 BPM. The DJ must keep full control |
| AUTO BPM | Correlation at whole-frame lags + cubic interpolation | Correlate against an interpolated signal | The latter snapped estimates to whole frames (128 → 127.84) |
| AUTO BPM | Tempo preference only in the coarse search | Everywhere | Its slope biased fine results toward 125 BPM |
| AUTO BPM | Minimum onset level | — | A steady tone locked at 150 BPM in a test |
| Vocal hold (`aaa7775`) | Hold without a kick; follow ±4 %; jumps need ~6 s with a kick | Two agreeing analyses | Vocal parts read as 104 in a 130 track (4/5); DJs only change tempo with the fader, while the kick plays |
| Vocal hold | Kick share = energy below 150 Hz / total | Kick-band log flux | Log flux couldn't separate vocals from kicks (0.46 vs 0.56); energy share does (0.001 vs 0.96) |
| Vocal hold | Grid corrections capped at 0.1 beat | Unlimited | One misleading reading can't throw the X-Pad off |
| Spread (`e72d5ee`) | Median of 5 readings + 0.02 BPM deadband; > 0.3 BPM = fader move | Apply every reading | Measured spread 0.02–0.08 → 0.00–0.03 BPM |
| Timing (`552289b`, `3855627`) | **Cue through RTX-1000**, untouched; one 4-channel bus in the standalone app | Cue bypassing the insert; a separate Cue bus | Headphones and speakers must have the same latency; JUCE's standalone wrapper disables extra buses, which the new status check caught |
| Timing | `setup.ps1` refuses to run without the FLX4; KS falls back to WDM 128 | — | An earlier attempt released A1 while the FLX4 was unplugged |

---

## 15. Known problems and next steps

| Problem | Impact | Next step |
|---|---|---|
| Nothing tested on real music or by ear | Effect tuning and AUTO BPM thresholds come from synthetic signals | Listening session with real tracks; compare with the original's manual |
| Depends on Voicemeeter | If it stops, the speakers go silent; several manual settings | Keep `setup.ps1` current; consider the two-device mode later |
| Latency 16 ms (target < 10) | Noticeable for some DJs | Reconnect the FLX4, run `setup.ps1` (KS 64), listen for crackles; measure end to end with a loopback cable |
| AUTO BPM limits | 7–10 s to lock; four-on-the-floor assumption; ~6 s for an unbeatmatched tempo jump | Tests on real tracks; maybe use rekordbox's BPM over Link when it's on |
| No MIDI learn, presets or sample loading | Mouse/keyboard only | Step 11 |
| Stability unproven | No 4-hour run, no 64-sample test, no device-loss handling | Step 12 |
| Licensing | JUCE (AGPLv3), ASIO SDK (GPLv3), Link (GPLv2+) need commercial licences or a GPL release | Decide before sharing builds |
| No tests for the JUCE layer | Parameter wiring, buses, Link, RELEASE resets untested | Add a JUCE-based test target |

---

## 16. Glossary

| Term | Meaning |
|---|---|
| ASIO | Steinberg's low-latency Windows audio driver model |
| WDM / KS | Windows driver modes Voicemeeter can use for hardware: WDM (exclusive WASAPI) and Kernel Streaming (lower latency) |
| Insert (Voicemeeter) | Voicemeeter feature that sends some of its mixer channels to an external ASIO app and takes them back |
| True bypass | Output byte-identical to the input |
| LR4 | 4th-order Linkwitz-Riley crossover: two bands that sum flat |
| Onset | The start of a sound (a drum hit, a syllable) |
| Autocorrelation | How similar a signal is to itself shifted in time; peaks at the beat period |
| Circular mean | Average of angles (here, beat phases) that handles wrap-around |
| Ableton Link | Network protocol apps use to share tempo and beat |
| Quantum | Link's bar length (4 beats here), so bars line up between apps |
| Beat grid | Our running beat position; X-Pad hits and synced effects land on its lines |
