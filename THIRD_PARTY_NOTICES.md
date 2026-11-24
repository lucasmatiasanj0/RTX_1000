# Third-party notices

RTX-1000 itself is licensed under the GNU Affero General Public License v3.0
(see [LICENSE](LICENSE)). None of the third-party code below is committed to this
repository: it is downloaded at build time or supplied by the user.

| Component | How it is used | Licence used by this project |
|---|---|---|
| [JUCE](https://juce.com) 8.0.9 | Fetched by CMake (FetchContent). Linked into the app and the VST3 | AGPLv3 (JUCE is dual-licensed: AGPLv3 or a commercial JUCE licence) |
| [Ableton Link](https://github.com/Ableton/link) 3.1.5 | Fetched by CMake when `RTX_WITH_LINK=ON`. Linked into the app and the VST3 | GPLv2 or later (compatible with AGPLv3) |
| Steinberg ASIO SDK 2.3.4 | **Not distributed.** The user downloads it into `third_party/asiosdk` (git-ignored) and enables it with `RTX_ASIO_SDK_DIR` | GPLv3 option of the ASIO SDK's dual licence, for builds that include ASIO |
| VST3 SDK (bundled with JUCE) | Used by JUCE to build the VST3 | MIT (VST3 SDK 3.7.x and later) |
| [Voicemeeter](https://vb-audio.com/Voicemeeter/) (VB-Audio) | **Not distributed.** The scripts in `tools/voicemeeter/` call the user's installed `VoicemeeterRemote64.dll` | Voicemeeter's own licence, accepted by the user when they install it |

## Binaries

Builds published by CI (`.github/workflows/build.yml`) include JUCE and Link and
are distributed under AGPLv3. The CI builds don't include ASIO. The full source
is this repository.

## Trademarks

Pioneer DJ, AlphaTheta, rekordbox, DDJ-FLX4 and RMX-1000 are trademarks of their
owners. They are mentioned only to describe compatibility and the workflow this
project is inspired by. RTX-1000 is an independent project, not affiliated with or
endorsed by any of them, and it contains no artwork, samples or code from their
products. ASIO and VST are trademarks of Steinberg Media Technologies GmbH.
