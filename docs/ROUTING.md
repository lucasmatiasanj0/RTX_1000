# Audio routing with rekordbox (Windows)

rekordbox does not load third-party plug-ins, so the RTX-1000 standalone app has
to sit **between rekordbox's output and the DDJ-FLX4 sound card**.

ASIO normally lets one app open only one driver, and RTX-1000 needs rekordbox's
audio in *and* the FLX4 out. The chosen route uses **Voicemeeter Banana**
(VB-Audio, donationware) as the hub, and its **Insert** ASIO driver as the one
device RTX-1000 opens:

```
rekordbox ──► Voicemeeter Input (VAIO) ──► Insert ──► RTX-1000.exe ──► back into Voicemeeter ──► A1 = DDJ-FLX4
              ch 1/2 master                ch 7/8     effects                                     master out
              ch 3/4 headphone cue         ch 9/10    passed through untouched                    headphones
```

**Timing rule (the whole product follows it):** every output path takes the same
route with the same latency, and RTX-1000 adds no latency of its own (no
look-ahead anywhere; it reports 0 samples). That is why the headphone cue goes
through RTX-1000 too, untouched and bit-identical: if it bypassed the insert it
would reach the headphones earlier than the master reaches the speakers, which
makes beatmatching by ear harder. The status line says "cue in sync" when this
holds and "cue NOT routed through RTX-1000" when it doesn't.

## One-time installs

1. **DDJ-FLX4:** no driver needed. AlphaTheta confirms it uses the standard
   Windows USB audio driver (it shows up as "Linha (2- DDJ-FLX4)"); there is no
   FLX4 ASIO driver to install.
2. **Voicemeeter Banana** (VB-Audio, v2.1.3.0 tested). Restart Windows after
   installing; its virtual drivers only appear after a restart.
3. **RTX-1000 built with ASIO.** The Steinberg ASIO SDK goes in
   `third_party/asiosdk` (git-ignored, never committed) and the build is
   configured with `-DRTX_ASIO_SDK_DIR=<that folder>`. See the README.

## Wiring it up

Steps 1–3 can be done by script with Voicemeeter's remote DLL
(`tools/voicemeeter/`); they are listed here so they can also be done by hand.

1. **Voicemeeter Banana:** hardware output **A1 = the DDJ-FLX4**
   (`setup-routing.ps1 -Apply` sets WDM "Linha (2- DDJ-FLX4)").
2. **Voicemeeter → Patch Insert:** insert on for channels **7–10**: the
   Voicemeeter Input (VAIO) strip's channels 1–4, master and cue (also
   `setup-routing.ps1 -Apply`). That strip already routes to A1 by default
   (`check-strip.ps1`).
3. **Voicemeeter buffering** (sets RTX-1000's buffer, so the latency):
   `set-output.ps1 -Mode KS -Buffer 64` for the lowest latency, or
   `set-output.ps1 -Mode WDM -Buffer 128` as the safe fallback (WDM refuses
   anything below 128). If KS isn't available the script falls back to WDM 128
   on its own, so the FLX4 is never left without audio. The FLX4 must be
   connected: Voicemeeter only lists devices that are plugged in (and doesn't
   list one for KS while it holds it in WDM).
4. **RTX-1000 → Options → Audio/MIDI Settings:** type **ASIO**, device
   **Voicemeeter Insert Virtual ASIO**, input and output channels **7, 8, 9, 10**
   (master on the first pair, cue on the second).
5. **rekordbox → Preferences → Audio:** audio device **Voicemeeter Virtual ASIO**
   (not the "Voicemeeter Input" Windows device: Windows exposes that one as
   stereo only, so rekordbox has nowhere to send the headphone cue). Output
   channels: **Master 1/2, Headphones 3/4**. Voicemeeter sends both pairs
   through RTX-1000 (insert 7/8 and 9/10): the master gets the effects, the cue
   comes back untouched, so it stays unprocessed (as the blueprint asks) and in
   time with the master. The FLX4's Windows device has 4 channels (master 1/2,
   headphones 3/4).
6. **Tempo: leave it to AUTO BPM** (the AUTO button next to the BPM, on by
   default). RTX-1000 detects the tempo from the music and keeps its beat grid
   on the kick, so rekordbox stays completely free: use its tempo faders as
   usual. The status line reads "AUTO BPM: locked 128.00" after ~7–10 s of music.
   *Optional, Link:* turning LINK on in both rekordbox (top bar + the deck's
   LINK button) and RTX-1000 gives the exact tempo instantly, but rekordbox then
   makes the linked deck follow the Link session tempo, which limits the tempo
   fader. The ms box next to LINK and the SYNC button line the grid up in that mode.
7. Play a track. RTX-1000's IN meter should move; FX ON / OFF should be audible
   in the FLX4's master. The status line shows driver, rate, buffer and the
   driver-reported round-trip latency.

The app turns off JUCE's default "mute audio input" safety on start-up, because
the input is the music. Don't route a live microphone into it.

## Latency (target: under 10 ms round trip)

| Setup on the dev laptop | Reported round trip |
|---|---|
| Windows Audio (WASAPI shared), 48 kHz, 480-sample buffer, no routing | 20 ms |
| Voicemeeter Insert ASIO, Voicemeeter default buffering (512) | 32 ms |
| Voicemeeter Insert ASIO, Voicemeeter WDM buffer 128 → insert 256 | 16 ms |
| Voicemeeter WDM buffer 64 | refused by Voicemeeter (WDM minimum is 128) |
| Voicemeeter KS buffer 64 | to try (needs the FLX4 connected) |

Headphones vs speakers: with the cue routed through RTX-1000 (above), both
take the identical path, so their offset is zero by construction.

Driver-reported figures leave out rekordbox's own buffer and Voicemeeter's
buffering; a loopback measurement (cable from FLX4 out to an input) gives the
real total and goes here once done.

## Two devices and clock drift (fallback)

If the Voicemeeter route doesn't work out, the alternative is a two-device mode
in RTX-1000 (virtual cable in, FLX4 ASIO out) with a lock-free FIFO and a
sample-rate converter that runs only when the two clocks differ.

> Status: not implemented; only needed if the Voicemeeter route fails.
