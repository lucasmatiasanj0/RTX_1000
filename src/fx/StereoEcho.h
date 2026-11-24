#pragma once

#include "../dsp/Biquad.h"
#include "../dsp/DelayLine.h"
#include "../dsp/PitchShifter.h"

#include <cmath>

namespace rtx::fx
{

/**
 * Stereo feedback echo shared by the Scene FX echoes.
 *
 *   send ──►(+)──► delay ──► [pitch shift] ──► [loop filter] ──┬──► wet
 *            ▲                                                 │
 *            └───────────── feedback (soft-saturated) ◄────────┘
 *
 * Delay-time changes glide (~40 ms one-pole), so switching 1 → 1/2 → 1/4 beat
 * never clicks. The pitch shifter in the loop makes each repeat climb or fall:
 * the Spiral effects.
 */
class StereoEcho
{
public:
    void prepare (double sampleRate, double maxDelaySeconds)
    {
        fs = sampleRate;
        const auto maxSamples = static_cast<std::size_t> (sampleRate * maxDelaySeconds) + 1;
        for (auto& d : delays)
            d.prepare (maxSamples);
        for (auto& p : shifters)
            p.prepare (sampleRate, 0.040);
        glide = 1.0 - std::exp (-1.0 / (0.040 * sampleRate));
        maxDelay = static_cast<double> (delays[0].getMaxDelay());
        reset();
    }

    void reset() noexcept
    {
        for (auto& d : delays) d.reset();
        for (auto& p : shifters) p.reset();
        for (auto& f : loopFilters) f.reset();
        snapDelay = true;
    }

    void setDelaySamples (double samples) noexcept
    {
        target = std::fmin (std::fmax (samples, 1.0), maxDelay);
        if (snapDelay)
        {
            current = target;
            snapDelay = false;
        }
    }

    void setFeedback (float fb) noexcept { feedback = fb; }

    void setPitchSemitones (double semitones) noexcept
    {
        pitchOn = semitones != 0.0;
        for (auto& p : shifters)
            p.setSemitones (semitones);
    }

    void setLoopFilter (const dsp::BiquadCoefficients& c) noexcept
    {
        filterOn = true;
        for (auto& f : loopFilters)
            f.setCoefficients (c);
    }

    void processFrame (float sendL, float sendR, float& wetL, float& wetR) noexcept
    {
        current += glide * (target - current);

        const float sends[2] = { sendL, sendR };
        float wets[2];

        for (int ch = 0; ch < 2; ++ch)
        {
            float w = delays[ch].read (current);
            if (pitchOn)
                w = shifters[ch].processSample (w);
            if (filterOn)
                w = loopFilters[ch].processSample (w);

            // tanh keeps high-feedback builds musical and bounded.
            delays[ch].push (sends[ch] + std::tanh (feedback * w));
            wets[ch] = w;
        }

        wetL = wets[0];
        wetR = wets[1];
    }

private:
    double fs = 48000.0;
    dsp::DelayLine delays[2];
    dsp::PitchShifter shifters[2];
    dsp::Biquad loopFilters[2];

    double current = 1.0, target = 1.0, glide = 0.0005, maxDelay = 1.0;
    bool snapDelay = true;
    float feedback = 0.0f;
    bool pitchOn = false, filterOn = false;
};

} // namespace rtx::fx
