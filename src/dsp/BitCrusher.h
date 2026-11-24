#pragma once

#include <algorithm>
#include <cmath>

namespace rtx::dsp
{

/**
 * Bit-depth and sample-rate reducer for the Scene FX "Crush Echo".
 *
 * - bits: continuous 1..24 (fractional values morph smoothly between depths)
 * - downsample: hold factor >= 1 (1 = off), fractional allowed
 *
 * Single channel. At 24 bits and downsample 1 the error is below 1e-7.
 */
class BitCrusher
{
public:
    void reset() noexcept { phase = -1.0; held = 0.0f; }

    void setBits (float newBits) noexcept
    {
        bits = std::clamp (newBits, 1.0f, 24.0f);
        // Mid-tread quantiser with 2^bits steps across [-1, 1].
        steps = std::pow (2.0f, bits) * 0.5f;
    }

    void setDownsample (float factor) noexcept { downsample = std::max (1.0f, factor); }

    float getBits() const noexcept { return bits; }
    float getDownsample() const noexcept { return downsample; }

    float processSample (float in) noexcept
    {
        if (phase < 0.0 || phase >= downsample)
        {
            phase = phase < 0.0 ? 0.0 : phase - downsample;
            held = std::round (in * steps) / steps;
        }
        phase += 1.0;
        return held;
    }

    void process (float* data, int numSamples) noexcept
    {
        for (int i = 0; i < numSamples; ++i)
            data[i] = processSample (data[i]);
    }

private:
    float bits = 24.0f;
    float steps = 8388608.0f;
    float downsample = 1.0f;
    double phase = -1.0; // negative = take the next sample immediately
    float held = 0.0f;
};

} // namespace rtx::dsp
