# RTX-1000

A native Windows desktop remix-effects station for DJs, modelled on the workflow of
a hardware remix station: Scene FX (Build Up / Break Down), Isolate FX, X-Pad FX
and Release FX, all locked to a shared BPM clock. It processes rekordbox's live
output with very low latency. With effects off it is a true bypass, bit-identical
to the input.

Built with C++20 and [JUCE](https://juce.com) as a **standalone .exe** and a
**VST3** from one codebase. The artwork is original, with no third-party logos or names.

- Architecture and project report (diagrams, decisions, status): [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- How to route rekordbox → app → DDJ-FLX4: [docs/ROUTING.md](docs/ROUTING.md)
- Plan and status: [docs/ROADMAP.md](docs/ROADMAP.md)
- Hardware knobs and buttons with an Arduino Leonardo: [docs/CONTROLLER.md](docs/CONTROLLER.md)

## Layout

```
src/dsp/      JUCE-free DSP building blocks (header-only)
src/engine/   Engine: chain, true bypass, wet/dry, limiter, clock (JUCE-free)
src/fx/       Effect sections: Isolate, Scene, X-Pad, Release (JUCE-free)
src/control/  Hardware controller MIDI map and lock-free MIDI queue (JUCE-free)
src/plugin/   JUCE AudioProcessor + editor (Standalone and VST3)
hardware/     Arduino Leonardo controller sketch
tests/        Unit tests for DSP and engine (no JUCE needed)
```

Real-time rules on the audio thread: no allocation, locks, file I/O or logging.
Parameters are atomics, and every control is smoothed (10 ms).

## Build (Windows)

Requirements: Visual Studio 2022 (Desktop C++), CMake ≥ 3.22, Git. JUCE is
fetched automatically.

```bat
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Output:

- `build/RTX1000_artefacts/Release/Standalone/RTX-1000.exe`
- `build/RTX1000_artefacts/Release/VST3/RTX-1000.vst3`

### Enabling ASIO

The Steinberg ASIO SDK is not in the repo. To enable ASIO:

1. Download the SDK from Steinberg (https://www.steinberg.net/asiosdk) and unzip
   its `ASIOSDK` folder to `third_party/asiosdk` (git-ignored, so it is never committed).
2. Point CMake at it:

```bat
cmake -S . -B build -A x64 -DRTX_ASIO_SDK_DIR=%CD%/third_party/asiosdk
```

The SDK is dual-licensed (Steinberg ASIO licence or GPLv3); pick one before
distributing builds.

Without it the app uses WASAPI.

## Tests only (any OS, no JUCE)

```sh
cmake -S . -B build-tests -DRTX_BUILD_PLUGIN=OFF
cmake --build build-tests
./build-tests/rtx_tests          # or: ctest --test-dir build-tests
```

## Keyboard shortcuts

| Key | Action |
|---|---|
| F | FX on / true bypass |
| L | Output limiter on / off |
| T or Space | Tap tempo |
| S | Scene FX on / off |
| ← / → | Nudge Scene FX knob (left = Break Down, right = Build Up) |
| B / N | Auto Build Up / Auto Break Down over LENGTH beats (press again to stop) |
| Esc | Stop auto and centre the Scene FX knob |
| I | Isolate FX on / off |
| 1 / 2 / 3 | Kill / restore LOW / MID / HI |
| X | X-Pad FX on / off |
| 6 / 7 / 8 / 9 / 0 | X-Pad roll at 1/1, 1/2, 1/4, 1/8, 1/16 beat. LATCH on (default): press to start, press again to stop. LATCH off: rolls while held |
| R | RELEASE: play the release effect and clear all other effects |
| A | SYNC: listen to the kick for a few beats and line the beat grid up with it (AUTO BPM does this continuously) |

## Licence

RTX-1000 is licensed under the [GNU AGPL v3.0](LICENSE). Third-party components and
trademarks are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
RTX-1000 is an independent project, not affiliated with Pioneer DJ / AlphaTheta.
