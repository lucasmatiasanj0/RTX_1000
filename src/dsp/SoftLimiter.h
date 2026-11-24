#pragma once

#include <algorithm>
#include <cmath>

namespace rtx::dsp
{

/**
 * Output safety limiter (blueprint section 1: "soft limiter only on the output,
 * switchable"). Stereo-linked peak gain computer with instant attack and a
 * smooth release, followed by a soft knee clip so nothing ever exceeds the
 * ceiling. Signals that stay below the threshold pass through with unity gain.
 */
class SoftLimiter
{
public:
    void prepare (double sampleRate, float ceilingDb = -0.3f, float releaseMs = 80.0f) noexcept
    {
        ceiling = std::pow (10.0f, ceilingDb / 20.0f);
        knee = ceiling * 0.9f;
        releaseCoeff = std::exp (-1.0f / (static_cast<float> (sampleRate) * releaseMs * 0.001f));
        gain = 1.0f;
    }

    void reset() noexcept { gain = 1.0f; }

    float getCeiling() const noexcept { return ceiling; }
    float getCurrentGain() const noexcept { return gain; }

    /** Process a stereo-linked frame in place. */
    void processFrame (float* const* channels, int numChannels, int index) noexcept
    {
        float peak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            peak = std::max (peak, std::fabs (channels[ch][index]));

        const float wanted = peak > knee ? knee / peak : 1.0f;
        gain = wanted < gain ? wanted : wanted + releaseCoeff * (gain - wanted);

        for (int ch = 0; ch < numChannels; ++ch)
            channels[ch][index] = softClip (channels[ch][index] * gain);
    }

    void process (float* const* channels, int numChannels, int numSamples) noexcept
    {
        for (int i = 0; i < numSamples; ++i)
            processFrame (channels, numChannels, i);
    }

private:
    /** Identity below the knee, smooth tanh-shaped approach to the ceiling above it. */
    float softClip (float x) const noexcept
    {
        const float ax = std::fabs (x);
        if (ax <= knee)
            return x;

        const float range = ceiling - knee;
        const float shaped = knee + range * std::tanh ((ax - knee) / range);
        return std::copysign (shaped, x);
    }

    float ceiling = 1.0f;
    float knee = 0.9f;
    float releaseCoeff = 0.999f;
    float gain = 1.0f;
};

} // namespace rtx::dsp
