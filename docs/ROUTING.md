# Audio routing with rekordbox (Windows)

rekordbox does not load third-party plug-ins, so the RTX-1000 standalone app has
to sit **between rekordbox's output and the DDJ-FLX4 sound card**.

ASIO normally lets one app open only one driver, and RTX-1000 needs rekordbox's
audio in *and* the FLX4 out. The chosen route uses **Voicemeeter Banana**
(VB-Audio, donationware) as the hub, and its **Insert** ASIO driver as the one
device RTX-1000 opens:

```
rekordbox ──► Voicemeeter Input (VAIO) ──► Insert ──► RTX-1000.exe ──► back into Voicemeeter ──► A1 = DDJ-FLX4
                                         (Voicemeeter Insert Virtual ASIO, one ASIO device)
```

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

1. **Voicemeeter Banana:** hardware output **A1 = WDM "Linha (2- DDJ-FLX4)"**
   (`setup-routing.ps1 -Apply`). WDM, not KS: the KS entry is just called
   "Linha", too ambiguous to pick safely, and VB-Audio recommends WDM.
2. **Voicemeeter → Patch Insert:** insert on for channels **7 and 8**, the
   Voicemeeter Input (VAIO) strip's left/right (also `setup-routing.ps1 -Apply`).
   That strip already routes to A1 by default (`check-strip.ps1`).
3. **Voicemeeter buffering:** WDM buffer **128** (`set-buffer.ps1 -Buffer 128`).
   The Insert ASIO driver then runs at 256 samples. At the default (512) it ran
   at 512 samples and reported 32 ms.
4. **RTX-1000 → Options → Audio/MIDI Settings:** type **ASIO**, device
   **Voicemeeter Insert Virtual ASIO**, input and output channels **7 + 8**.
5. **rekordbox → Preferences → Audio:** audio device **Voicemeeter Virtual ASIO**
   (not the "Voicemeeter Input" Windows device: Windows exposes that one as
   stereo only, so rekordbox has nowhere to send the headphone cue). Output
   channels: **Master 1/2, Headphones 3/4**. Voicemeeter passes 1/2 through
   RTX-1000 (insert 7/8) and 3/4 untouched to the FLX4, whose Windows device has
   4 channels (master 1/2, headphones 3/4). So the cue is unprocessed, as the
   blueprint asks.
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
| Voicemeeter WDM buffer 64 | not tried yet (try if 128 plays without crackles) |

Driver-reported figures leave out rekordbox's own buffer and Voicemeeter's
buffering; a loopback measurement (cable from FLX4 out to an input) gives the
real total and goes here once done.

## Two devices and clock drift (fallback)

If the Voicemeeter route doesn't work out, the alternative is a two-device mode
in RTX-1000 (virtual cable in, FLX4 ASIO out) with a lock-free FIFO and a
sample-rate converter that runs only when the two clocks differ.

> Status: not implemented; only needed if the Voicemeeter route fails.
