#pragma once

#include "../dsp/SmoothedValue.h"
#include "../engine/FxSection.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace rtx::fx
{

/** One Scene FX algorithm. `amount` runs 0 (centre, no effect) .. 1 (full). */
class SceneEffect
{
public:
    virtual ~SceneEffect() = default;
    virtual void prepare (double sampleRate) = 0;
    virtual void reset() noexcept = 0;

    /**
     * Process a sub-block (<= SceneFx::kSubBlock frames) in place. The amount
     * moves linearly from a0 to a1 across the sub-block; per-sample gains must
     * follow it, filter coefficients may be updated once per sub-block.
     */
    virtual void process (float* l, float* r, int n, float a0, float a1, const dsp::Clock&) noexcept = 0;
};

/**
 * Scene FX (blueprint section 6): one bipolar depth control.
 *   depth > 0 : Build Up side   (BPF Echo, Echo, Noise, Spiral Up, Reverb Up)
 *   depth < 0 : Break Down side (HPF Echo, LPF Echo, Crush Echo, Spiral Down, Reverb Down)
 *   depth = 0 : nothing happens; output is bit-identical to the input.
 *
 * Auto mode ramps the depth from the centre to the chosen side over LENGTH
 * beats, then holds there until cancelled or the knob is moved.
 */
class SceneFx final : public FxSection
{
public:
    static constexpr int kNumEffects = 5;
    static constexpr int kSubBlock = 32;
    static constexpr double kSmoothingSeconds = 0.010;

    static constexpr std::array<const char*, kNumEffects> buildUpNames { "BPF Echo", "Echo", "Noise", "Spiral Up", "Reverb Up" };
    static constexpr std::array<const char*, kNumEffects> breakDownNames { "HPF Echo", "LPF Echo", "Crush Echo", "Spiral Down", "Reverb Down" };
    static constexpr std::array<double, 6> lengthChoices { 1.0, 2.0, 4.0, 8.0, 16.0, 32.0 };

    SceneFx();
    ~SceneFx() override;

    void prepare (double sampleRate, int maxBlockSize, int numChannels) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples, const dsp::Clock&) noexcept override;

    // [audio] setters (the processor forwards parameters at block start)
    void setEnabled (bool on) noexcept { enabled = on; }
    void setDepth (float bipolar) noexcept;
    void setBuildUpEffect (int index) noexcept;
    void setBreakDownEffect (int index) noexcept;
    void setLengthBeats (double beats) noexcept { lengthBeats = beats > 0.0 ? beats : 1.0; }

    // any thread
    enum class AutoRequest : int { none = 0, build = 1, breakDown = 2, cancel = 3 };
    void requestAuto (AutoRequest r) noexcept { autoRequest.store (static_cast<int> (r), std::memory_order_relaxed); }

    /** Depth actually applied (manual or auto), for the UI. */
    float getDisplayedDepth() const noexcept { return displayedDepth.load (std::memory_order_relaxed); }
    /** +1 auto build running/holding, -1 auto break down, 0 off. */
    int getAutoDirection() const noexcept { return displayedAuto.load (std::memory_order_relaxed); }

private:
    struct Side
    {
        std::array<std::unique_ptr<SceneEffect>, kNumEffects> effects;
        int active = 0, pending = 0;
        dsp::SmoothedValue switchGain { 1.0f };
        bool idle = true;
    };

    void handleAutoRequest() noexcept;
    void processSide (Side&, float* l, float* r, int n, float a0, float a1, const dsp::Clock&) noexcept;

    double sampleRate = 48000.0;
    bool enabled = true;
    float manualDepth = 0.0f;
    double lengthBeats = 8.0;

    int autoDirection = 0;     // +1 / -1 / 0
    double autoProgress = 0.0; // 0..1 across LENGTH beats

    dsp::SmoothedValue depth { 0.0f };
    Side buildUp, breakDown;

    std::array<float, kSubBlock> dryL {}, dryR {};

    std::atomic<int> autoRequest { 0 };
    std::atomic<float> displayedDepth { 0.0f };
    std::atomic<int> displayedAuto { 0 };
};

} // namespace rtx::fx
