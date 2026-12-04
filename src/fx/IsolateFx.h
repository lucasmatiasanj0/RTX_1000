#pragma once

#include "../dsp/Dynamics.h"
#include "../dsp/LinkwitzRiley.h"
#include "../dsp/SmoothedValue.h"
#include "../engine/FxSection.h"

#include <array>
#include <cmath>

namespace rtx::fx
{

/**
 * Isolate FX (blueprint section 7).
 *
 * The signal is split into LOW / MID / HI with Linkwitz-Riley crossovers
 * (default 250 Hz and 2.5 kHz), which add back up flat. Each band has a level
 * from full kill to +6 dB. The selected isolate effect runs only on the bands
 * whose select button is on:
 *
 *   Cut/Add : bipolar; left cuts the selected bands to silence, right adds up to +6 dB
 *   Trans   : tempo-synced chop of the selected bands (left = inverted rhythm)
 *   Gate    : threshold gate on each selected band (threshold rises with the knob)
 *   Drive   : saturation of the selected bands
 *
 * Neutral settings (section off, or every band at 0 dB with no effect applied)
 * leave the audio untouched: bit-identical. The crossovers keep running on a
 * copy so engaging is seamless.
 */
class IsolateFx final : public FxSection
{
public:
    enum Band { low = 0, mid = 1, high = 2 };
    enum class Effect { cutAdd = 0, trans = 1, gate = 2, drive = 3 };

    static constexpr int kNumBands = 3;
    static constexpr int kNumEffects = 4;
    static constexpr float kKillDb = -40.0f; // knob minimum; at or below this the band is silent
    static constexpr float kMaxDb = 6.0f;
    static constexpr double kSmoothingSeconds = 0.010;

    static constexpr std::array<const char*, kNumEffects> effectNames { "Cut/Add", "Trans", "Gate", "Drive" };
    static constexpr std::array<double, 5> transDivisions { 1.0 / 16.0, 1.0 / 8.0, 1.0 / 4.0, 1.0 / 2.0, 1.0 };
    static constexpr std::array<const char*, 5> transDivisionNames { "1/16", "1/8", "1/4", "1/2", "1" };

    static float dbToGain (float db) noexcept;

    void prepare (double sampleRate, int maxBlockSize, int numChannels) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples, const dsp::Clock&) noexcept override;

    // [audio] setters
    void setEnabled (bool on) noexcept { enabled = on; }
    void setBandLevelDb (int band, float db) noexcept;
    void setBandSelected (int band, bool selected) noexcept { bandSelected[static_cast<std::size_t> (band)] = selected; }
    void setEffect (int index) noexcept;
    /** Effect amount, bipolar -1..1; 0 = no effect. */
    void setAmount (float bipolar) noexcept;
    void setTransDivisionBeats (double beats) noexcept { transBeats = beats > 0.0 ? beats : 0.125; }
    void setCrossovers (double lowHz, double highHz) noexcept;

    /** True when the section is currently passing audio untouched. */
    bool isNeutral() const noexcept { return neutral; }

private:
    float effectAmountFor (int band) const noexcept;
    float applyEffect (int band, float x, float a, float transGain) noexcept;

    double sampleRate = 48000.0;
    bool enabled = true;
    bool neutral = true;

    std::array<dsp::ThreeBandSplitter, 2> splitters;
    std::array<float, kNumBands> bandLevelDb { 0.0f, 0.0f, 0.0f };
    std::array<bool, kNumBands> bandSelected { false, false, false };
    std::array<dsp::SmoothedValue, kNumBands> bandGain { dsp::SmoothedValue (1.0f), dsp::SmoothedValue (1.0f), dsp::SmoothedValue (1.0f) };
    std::array<dsp::SmoothedValue, kNumBands> bandFxAmount;
    std::array<dsp::Gate, kNumBands> gates;

    Effect activeEffect = Effect::cutAdd, pendingEffect = Effect::cutAdd;
    float amount = 0.0f;
    double transBeats = 0.125;
    float transGain = 1.0f, transCoeff = 0.0f;

    dsp::SmoothedValue wet { 0.0f }; // 0 = untouched input, 1 = isolator output
};

} // namespace rtx::fx
