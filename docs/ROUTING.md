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

1. **DDJ-FLX4 audio driver** (AlphaTheta/Pioneer DJ, free). Their site blocks
   automated downloads, so get it in a browser:
   pioneerdj.com → Support → Software → DDJ-FLX4 → Drivers → Windows.
   This also gives rekordbox and Voicemeeter a proper low-latency driver for the
   FLX4 (today it runs on Windows' generic USB audio driver).
2. **Voicemeeter Banana** (VB-Audio). Restart Windows after installing; its
   virtual drivers only appear after a restart.
3. **RTX-1000 built with ASIO.** The Steinberg ASIO SDK goes in
   `third_party/asiosdk` (git-ignored, never committed) and the build is
   configured with `-DRTX_ASIO_SDK_DIR=<that folder>`. See the README.

## Wiring it up

1. **Voicemeeter Banana:** set hardware output **A1** to the DDJ-FLX4 (its ASIO
   driver once installed; until then the WDM/KS "DDJ-FLX4" device).
2. **rekordbox → Preferences → Audio:** output to **Voicemeeter Input (VAIO)**.
   *To verify:* with the FLX4 connected in Performance mode rekordbox may want to
   use the controller's own audio; if it won't offer other outputs, we revisit.
3. **Voicemeeter → Menu → System Settings / Options → Patch Insert:** enable insert
   on the Voicemeeter Input (VAIO) strip's left/right channels. In Banana those are
   insert channels **7 and 8** (hardware inputs use 1–6); check the numbers in
   that panel.
4. **RTX-1000 → Options → Audio/MIDI Settings:** type **ASIO**, device
   **Voicemeeter Insert Virtual ASIO**, input and output channels **7 + 8**,
   buffer as small as plays without dropouts (start at 128, try 64).
5. Play a track. RTX-1000's IN meter should move; FX ON / OFF should be audible
   in the FLX4's master and headphones. The status line shows driver, rate,
   buffer and the driver-reported round-trip latency.

The app turns off JUCE's default "mute audio input" safety on start-up, because
the input is the music. Don't route a live microphone into it.

## Latency (target: under 10 ms round trip)

| Setup on the dev laptop | Reported round trip |
|---|---|
| Windows Audio (WASAPI shared), 48 kHz, 480-sample buffer, no routing | 20 ms |
| Voicemeeter Insert ASIO | to measure |

Driver-reported figures leave out rekordbox's own buffer and Voicemeeter's
buffering; a loopback measurement (cable from FLX4 out to an input) gives the
real total and goes here once done.

## Two devices and clock drift (fallback)

If the Voicemeeter route doesn't work out, the alternative is a two-device mode
in RTX-1000 (virtual cable in, FLX4 ASIO out) with a lock-free FIFO and a
sample-rate converter that runs only when the two clocks differ.

> Status: not implemented; only needed if the Voicemeeter route fails.
