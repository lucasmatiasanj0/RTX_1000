#pragma once

#include "DelayLine.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rtx::dsp
{

/**
 * Real-time pitch shifter: two read heads sweep through a short delay line at
 * a rate set by the pitch ratio, cross-faded with complementary sin²/cos²
 * windows (their sum is exactly 1, so correlated material keeps its level).
 *
 * Cheap and latency-light (about half a window), which is what the Scene FX
 * Spiral Up / Spiral Down need: the shifter sits inside an echo feedback loop,
 * so every repeat climbs or falls by the set interval.
 *
 * Single channel. Memory is allocated in prepare() only.
 */
class PitchShifter
{
public:
    void prepare (double sampleRate, double windowSeconds = 0.050)
    {
        window = std::max (16.0, sampleRate * windowSeconds);
        delay.prepare (static_cast<std::size_t> (window) + 4);
        reset();
    }

    void reset() noexcept
    {
        delay.reset();
        phase = 0.0;
    }

    /** Pitch ratio: 2 = up an octave, 0.5 = down an octave, 1 = no shift. */
    void setRatio (double newRatio) noexcept { ratio = std::clamp (newRatio, 0.25, 4.0); }
    void setSemitones (double semitones) noexcept { setRatio (std::pow (2.0, semitones / 12.0)); }
    double getRatio() const noexcept { return ratio; }

    /** Approximate added latency in samples (centre of the sweep). */
    double getLatencySamples() const noexcept { return window * 0.5; }

    float processSample (float in) noexcept
    {
        delay.push (in);

        // Delay shrinks when pitching up (heads catch up with the writer), grows when pitching down.
        phase += (1.0 - ratio) / window;
        phase -= std::floor (phase);

        const double p2 = phase + 0.5 - std::floor (phase + 0.5);
        const double s = std::sin (std::numbers::pi * phase);
        const double g1 = s * s;
        const double g2 = 1.0 - g1;

        const auto a = delay.read (1.0 + phase * window);
        const auto b = delay.read (1.0 + p2 * window);
        return static_cast<float> (g1 * a + g2 * b);
    }

private:
    DelayLine delay;
    double window = 2400.0;
    double ratio = 1.0;
    double phase = 0.0;
};

} // namespace rtx::dsp
