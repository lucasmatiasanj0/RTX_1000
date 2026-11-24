#pragma once

#include "Biquad.h"

#include <numbers>

namespace rtx::dsp
{

/**
 * 4th-order Linkwitz-Riley crossover (two cascaded Butterworth sections).
 * low + high sums to a 2nd-order all-pass: perfectly flat magnitude.
 */
class LinkwitzRiley4
{
public:
    void prepare (double sampleRate, double crossoverHz) noexcept
    {
        fs = sampleRate;
        setFrequency (crossoverHz);
        reset();
    }

    void setFrequency (double hz) noexcept
    {
        frequency = hz;
        constexpr double q = std::numbers::sqrt2 / 2.0;
        const auto lp = BiquadCoefficients::lowPass (fs, hz, q);
        const auto hp = BiquadCoefficients::highPass (fs, hz, q);
        lp1.setCoefficients (lp); lp2.setCoefficients (lp);
        hp1.setCoefficients (hp); hp2.setCoefficients (hp);
    }

    double getFrequency() const noexcept { return frequency; }

    void reset() noexcept
    {
        lp1.reset(); lp2.reset(); hp1.reset(); hp2.reset();
    }

    void processSample (float in, float& low, float& high) noexcept
    {
        low = lp2.processSample (lp1.processSample (in));
        high = hp2.processSample (hp1.processSample (in));
    }

private:
    double fs = 48000.0;
    double frequency = 1000.0;
    Biquad lp1, lp2, hp1, hp2;
};

/**
 * Three-band split for Isolate FX (blueprint section 7).
 *
 *   in ─┬─ LR4 @ lowFreq ─ low  ── all-pass @ highFreq ── LOW
 *       └────────────────  rest ─ LR4 @ highFreq ─┬────── MID
 *                                                 └────── HIGH
 *
 * The low band gets the all-pass that matches the phase of the upper crossover,
 * so LOW + MID + HIGH is an all-pass (flat magnitude) for any settings.
 */
class ThreeBandSplitter
{
public:
    void prepare (double sampleRate, double lowHz, double highHz) noexcept
    {
        fs = sampleRate;
        lowSplit.prepare (sampleRate, lowHz);
        highSplit.prepare (sampleRate, highHz);
        updateAllPass (highHz);
        reset();
    }

    void setFrequencies (double lowHz, double highHz) noexcept
    {
        lowSplit.setFrequency (lowHz);
        highSplit.setFrequency (highHz);
        updateAllPass (highHz);
    }

    void reset() noexcept
    {
        lowSplit.reset();
        highSplit.reset();
        lowPhaseMatch.reset();
    }

    void processSample (float in, float& low, float& mid, float& high) noexcept
    {
        float rest = 0.0f;
        lowSplit.processSample (in, low, rest);
        low = lowPhaseMatch.processSample (low);
        highSplit.processSample (rest, mid, high);
    }

private:
    void updateAllPass (double highHz) noexcept
    {
        lowPhaseMatch.setCoefficients (BiquadCoefficients::allPass (fs, highHz, std::numbers::sqrt2 / 2.0));
    }

    double fs = 48000.0;
    LinkwitzRiley4 lowSplit, highSplit;
    Biquad lowPhaseMatch;
};

} // namespace rtx::dsp
