# Roadmap

Follows section 12 of the blueprint ("Virtual RMX-1000 – Blueprint & Action Plan").

| # | Step | Status |
|---|---|---|
| 1 | **Project setup:** JUCE + CMake, Standalone and VST3 targets, CI, pass-through processor | ✅ done |
| 2 | **Audio I/O:** device/rate/buffer selection, latency readout, bit-identical bypass null test | ✅ ASIO build (SDK in `third_party/`), device/rate/buffer selection, latency readout, bypass null test |
| 3 | **Routing:** rekordbox → virtual device → app → FLX4, measure total latency, two-device fallback | 🟡 Voicemeeter Banana route set up on the dev laptop (RTX-1000 on Voicemeeter Insert ASIO, A1 = FLX4); driver-reported 16 ms. Still to do: rekordbox output, listening check, loopback measurement. See [ROUTING.md](ROUTING.md) |
| 4 | **Core DSP library** | ✅ smoothing, biquads, LR4 3-band crossover, delay line, limiter, pitch shifter, reverb, bit-crusher, noise, envelope follower, gate |
| 5 | **Clock:** tap tempo, manual BPM, auto BPM detection, beat phase | ✅ **AUTO BPM** (default): tempo detected from the music (±0.1 BPM in tests, locks in ~7–10 s, follows tempo-fader moves) and the grid kept on the kick continuously; **SYNC** one-shot kick alignment; manual BPM and tap; optional **Ableton Link** (off by default: in rekordbox, Link makes the decks follow the session tempo). Needs checking on real tracks |
| 6 | **Scene FX:** 5 Build Up + 5 Break Down effects, bipolar knob, auto-length | ✅ all 10 effects, bipolar knob, LENGTH auto ramp + hold, click-free effect switching; < 1 % CPU each. Needs listening tests against the original |
| 7 | **Isolate FX:** crossover, band knobs, band-select effects | ✅ LR4 3-band split (flat sum), kill…+6 dB per band, band select, Cut/Add, Trans (synced), Gate, Drive; bit-identical when neutral; ≤ 1.2 % CPU. Effect list still to verify against the manual |
| 8 | **X-Pad FX:** sample playback, quantized rolls, beat-repeat | ✅ Kick / Snare / Clap / Hi-Hat synthesised in code (original), per-sound level, pitch ±12 st, decay, filter; 5-zone strip 1/1…1/16 with beat-locked rolls; quantize on/off; Beat Repeat of the music with seamless loop wraps; bit-identical when idle. Loading your own samples comes with step 11 |
| 9 | **Release FX:** Vinyl Brake, Echo, Back Spin, reset-all | ✅ Vinyl Brake, Echo (smooth cut, synced tail), Back Spin, FX Off; LENGTH 1/2–8 beats then the music returns; RELEASE also returns Isolate, Scene and X-Pad to neutral; bit-identical when idle |
| 10 | **UI:** full layout, meters, shortcuts | 🟡 all five panels, meters, tooltips, shortcuts; needs a polish pass with real use |
| 11 | **MIDI learn** and presets | 🟡 fixed MIDI map for the Arduino Leonardo controller (docs/CONTROLLER.md), auto-enabled in the app; MIDI learn, soft takeover, LED feedback and presets still to do |
| 12 | **Quality pass:** listening tests, CPU < 15 % of one core, no dropouts at 64 samples, 4-hour run | ⬜ |
| 13 | **Packaging:** installer, code signing, user guide | ⬜ |

## Acceptance checklist

- [x] Bypass null test passes (difference exactly zero) — `engine_bypass_is_bit_identical`
- [ ] Round-trip latency measured and shown; under 10 ms on a good ASIO setup (shown: yes; first reading on the dev laptop: 20 ms with Windows Audio/WASAPI at a 480-sample buffer, before ASIO)
- [ ] No clicks when switching or turning any effect (covered so far: bypass toggle, Scene FX engage and effect switching, Isolate kill and effect switching, X-Pad Beat Repeat)
- [ ] All Scene, Isolate, X-Pad and Release effects present and tempo-synced
- [ ] Runs 4 hours with no dropouts

## Open questions

- Check the Isolate FX list against the original manual (Cut/Add, Trans, Gate, Drive are provisional).
- Choose the virtual loopback driver (step 3).
- Licensing: JUCE 8 is AGPLv3 or commercial, the ASIO SDK is GPLv3 or a Steinberg licence, and Ableton Link is GPLv2+ or an Ableton licence. Pick before any distribution.
