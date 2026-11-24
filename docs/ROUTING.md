# Audio routing with rekordbox (Windows)

rekordbox does not load third-party plug-ins, so the RTX-1000 standalone app sits
**between rekordbox's output and the DDJ-FLX4 sound card**:

```
rekordbox ──► virtual ASIO / loopback device ──► RTX-1000.exe ──► DDJ-FLX4 ASIO driver
             (master 1/2, cue 3/4)              (processes master) (master out, headphones)
```

## Setup

1. **Install a low-latency virtual device.** Candidates to evaluate (step 3 of the
   action plan): VB-Audio Voicemeeter (its ASIO-capable virtual inputs) or VB-Cable,
   or a dedicated ASIO loopback driver.
2. **rekordbox → Preferences → Audio:** set the output to the virtual device.
   Master on channels 1/2; headphone cue on 3/4 if the device has four channels.
3. **RTX-1000 → Options → Audio/MIDI Settings:** input = the virtual device,
   output = the DDJ-FLX4 ASIO driver. Choose the device sample rate (44.1 or 48 kHz)
   and a buffer of 64–128 samples.
4. Check the status line at the bottom of the app: driver type, sample rate,
   buffer size and the driver-reported round-trip latency.

The app turns off JUCE's default "mute audio input" safety on start-up, because
the input is the music. Don't route a live microphone into it.

## Latency budget (target: under 10 ms round trip)

| Stage | Typical |
|---|---|
| rekordbox → virtual device | one virtual-device buffer |
| RTX-1000 processing | 0 samples added (no look-ahead) + one audio buffer |
| RTX-1000 → FLX4 driver | FLX4 driver output latency |

At 48 kHz, one 64-sample buffer is 1.33 ms and one 128-sample buffer is 2.67 ms.
We'll measure the real total in step 3 with a loopback cable and record it here.

## Two devices and clock drift

If ASIO can't open the virtual input and the FLX4 output as one device (normal
ASIO allows only one driver per process), step 3 adds a multi-device fallback:
the input arrives from a second device through a lock-free FIFO, and a
sample-rate converter runs **only** when the two clocks actually differ. The UI
says when it's active, because it breaks the bit-identical guarantee.

> Status: not implemented yet. Today the app opens one device for input and output.
