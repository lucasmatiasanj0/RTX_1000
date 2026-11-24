# Roadmap

Follows section 12 of the blueprint ("Virtual RMX-1000 – Blueprint & Action Plan").

| # | Step | Status |
|---|---|---|
| 1 | **Project setup:** JUCE + CMake, Standalone and VST3 targets, CI, pass-through processor | ✅ done |
| 2 | **Audio I/O:** device/rate/buffer selection, latency readout, bit-identical bypass null test | 🟡 bypass + null test + latency readout done; ASIO needs the SDK (see README) |
| 3 | **Routing:** rekordbox → virtual device → app → FLX4, measure total latency, two-device fallback | ⬜ docs started in [ROUTING.md](ROUTING.md) |
| 4 | **Core DSP library** | ✅ smoothing, biquads, LR4 3-band crossover, delay line, limiter, pitch shifter, reverb, bit-crusher, noise, envelope follower, gate |
| 5 | **Clock:** tap tempo, manual BPM, auto BPM detection, beat phase | 🟡 manual + tap done; auto detection and phase still to do |
| 6 | **Scene FX:** 5 Build Up + 5 Break Down effects, bipolar knob, auto-length | ⬜ |
| 7 | **Isolate FX:** crossover, band knobs, band-select effects | ⬜ (crossover ready) |
| 8 | **X-Pad FX:** sample playback, quantized rolls, beat-repeat | ⬜ |
| 9 | **Release FX:** Vinyl Brake, Echo, Back Spin, reset-all | ⬜ |
| 10 | **UI:** full layout, meters, shortcuts | 🟡 skeleton layout, meters, F/L/T shortcuts |
| 11 | **MIDI learn** and presets | ⬜ |
| 12 | **Quality pass:** listening tests, CPU < 15 % of one core, no dropouts at 64 samples, 4-hour run | ⬜ |
| 13 | **Packaging:** installer, code signing, user guide | ⬜ |

## Acceptance checklist

- [x] Bypass null test passes (difference exactly zero) — `engine_bypass_is_bit_identical`
- [ ] Round-trip latency measured and shown; under 10 ms on a good ASIO setup (shown: yes; measured: not yet)
- [ ] No clicks when switching or turning any effect (bypass toggle covered by `engine_bypass_toggle_is_click_free`)
- [ ] All Scene, Isolate, X-Pad and Release effects present and tempo-synced
- [ ] Runs 4 hours with no dropouts

## Open questions

- Check the Isolate FX list against the original manual (Cut/Add, Trans, Gate, Drive are provisional).
- Choose the virtual loopback driver (step 3).
- Licensing: JUCE 8 is AGPLv3 or commercial, and the ASIO SDK is GPLv3 or a Steinberg licence. Pick before any distribution.
