#pragma once

#include "StereoEcho.h"

#include "../dsp/SmoothedValue.h"
#include "../engine/FxSection.h"

#include <array>
#include <atomic>
#include <vector>

namespace rtx::fx
{

/**
 * Release FX (blueprint section 9). Last in the chain.
 *
 * Pressing RELEASE plays the chosen effect for LENGTH beats, then the music
 * comes back (10 ms fade). The processor also returns every other section to
 * neutral at the same moment, so the release leaves a clean mix behind.
 *
 *   Vinyl Brake : playback slows to a stop, like the platter being braked
 *   Echo        : the dry signal cuts; a synced echo of what just played rings out
 *   Back Spin   : the record is spun backwards and runs down
 *   FX Off      : no sound effect; only the other sections are cleared (the
 *                 "opposite mode": the original music keeps playing)
 *
 * Idle, the output is bit-identical to the input. The section keeps a short
 * history of the input and a primed echo running, so a release can reach back
 * into what has just played.
 */
class ReleaseFx final : public FxSection
{
public:
    enum Effect { vinylBrake = 0, echo = 1, backSpin = 2, fxOff = 3 };

    static constexpr int kNumEffects = 4;
    static constexpr std::array<const char*, kNumEffects> effectNames { "Vinyl Brake", "Echo", "Back Spin", "FX Off" };
    static constexpr std::array<double, 5> lengthChoices { 0.5, 1.0, 2.0, 4.0, 8.0 };
    static constexpr std::array<const char*, 5> lengthNames { "1/2 beat", "1 beat", "2 beats", "4 beats", "8 beats" };

    void prepare (double sampleRate, int maxBlockSize, int numChannels) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples, const dsp::Clock&) noexcept override;

    // [audio] setters
    void setEnabled (bool on) noexcept { enabled = on; }
    void setEffect (int index) noexcept;
    void setLengthBeats (double beats) noexcept { lengthBeats = beats > 0.0 ? beats : 2.0; }

    // any thread
    void trigger() noexcept { triggerRequest.store (true, std::memory_order_relaxed); }
    /** For the UI: true while a release effect is sounding. */
    bool isActive() const noexcept { return displayedActive.load (std::memory_order_relaxed); }

private:
    void start (const dsp::Clock&) noexcept;
    float readHistory (const std::vector<float>& buf, double index) const noexcept;

    double sampleRate = 48000.0;
    bool enabled = true;
    int effect = vinylBrake;
    double lengthBeats = 2.0;

    // Always-running input history (for brake and back spin).
    std::vector<float> historyL, historyR;
    std::size_t mask = 0;
    std::size_t written = 0; // total samples written (absolute index of the next write)

    // Primed echo (for Echo release).
    StereoEcho echoLine;

    // Running release
    bool running = false;
    int runningEffect = vinylBrake;
    double readPos = 0.0;      // absolute index into the history
    double elapsed = 0.0, duration = 1.0;
    dsp::SmoothedValue effectMix { 0.0f }; // 0 = live input, 1 = release output (10 ms ramps)

    std::atomic<bool> triggerRequest { false };
    std::atomic<bool> displayedActive { false };
};

} // namespace rtx::fx
