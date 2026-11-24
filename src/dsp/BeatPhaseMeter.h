#pragma once

#include "Biquad.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rtx::dsp
{

/**
 * Measures where the music's kick drum falls relative to our beat grid, so the
 * grid can be lined up with the track (AUTO SYNC).
 *
 * The input is low-passed (kick band), an envelope follower tracks it, and each
 * sharp rise well above the recent average counts as a kick onset. For every
 * onset we note the grid's beat phase at that moment. On a four-on-the-floor
 * track the phases cluster around one value: the circular mean of that cluster
 * is how far the kicks sit after our beat lines (-0.5 .. +0.5 beat), and its
 * concentration says how sure we are.
 *
 * Real-time safe; feed it the dry input once per block while measuring.
 */
class BeatPhaseMeter
{
public:
    enum class State { idle, measuring, done, failed };

    static constexpr int kWantedOnsets = 16;
    static constexpr int kMinOnsets = 6;
    static constexpr double kMinConfidence = 0.8;
    static constexpr double kTimeoutBeats = 24.0;

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        const auto lp = BiquadCoefficients::lowPass (sampleRate, 150.0, std::numbers::sqrt2 / 2.0);
        lowPass1.setCoefficients (lp);
        lowPass2.setCoefficients (lp);
        attack = static_cast<float> (std::exp (-1.0 / (0.0005 * sampleRate)));
        release = static_cast<float> (std::exp (-1.0 / (0.030 * sampleRate)));
        average = static_cast<float> (std::exp (-1.0 / (0.300 * sampleRate)));
        state = State::idle;
    }

    /** Begin a measurement that ends after `wanted` kicks (or the timeout). */
    void start (int wanted = kWantedOnsets) noexcept
    {
        wantedOnsets = std::max (wanted, kMinOnsets);
        lowPass1.reset();
        lowPass2.reset();
        env = slow = 0.0f;
        sumCos = sumSin = 0.0;
        onsets = 0;
        beatsElapsed = 0.0;
        lastOnsetBeat = -1.0e9;
        state = State::measuring;
    }

    State getState() const noexcept { return state; }
    int getOnsetCount() const noexcept { return onsets; }

    /** Kick position relative to the grid, in beats (-0.5 .. 0.5). Positive = kicks come after our beat lines. */
    double getPhase() const noexcept { return phase; }
    /** 0 .. 1: how tightly the kicks cluster. */
    double getConfidence() const noexcept { return confidence; }

    /**
     * Feed one block of mono input. beat0 = grid beat position at its first
     * sample, samplesPerBeat = current tempo.
     */
    void process (const float* mono, int numSamples, double beat0, double samplesPerBeat) noexcept
    {
        if (state != State::measuring)
            return;

        for (int i = 0; i < numSamples; ++i)
        {
            const float x = std::fabs (lowPass2.processSample (lowPass1.processSample (mono[i])));
            env = x + (x > env ? attack : release) * (env - x);
            slow = env + average * (slow - env);

            const double beat = beat0 + static_cast<double> (i) / samplesPerBeat;
            const bool rising = env > 2.0f * slow && env > 0.005f;
            if (rising && beat - lastOnsetBeat > 0.6)
            {
                lastOnsetBeat = beat;
                const double ph = beat - std::floor (beat);
                sumCos += std::cos (2.0 * std::numbers::pi * ph);
                sumSin += std::sin (2.0 * std::numbers::pi * ph);
                ++onsets;
            }
        }

        beatsElapsed += numSamples / samplesPerBeat;
        if (onsets >= wantedOnsets || beatsElapsed >= kTimeoutBeats)
            finish();
    }

private:
    void finish() noexcept
    {
        if (onsets == 0)
        {
            confidence = 0.0;
            state = State::failed;
            return;
        }

        confidence = std::sqrt (sumCos * sumCos + sumSin * sumSin) / onsets;
        phase = std::atan2 (sumSin, sumCos) / (2.0 * std::numbers::pi); // -0.5 .. 0.5
        state = (onsets >= kMinOnsets && confidence >= kMinConfidence) ? State::done : State::failed;
    }

    double sampleRate = 48000.0;
    Biquad lowPass1, lowPass2;
    float attack = 0.0f, release = 0.0f, average = 0.0f;
    float env = 0.0f, slow = 0.0f;

    double sumCos = 0.0, sumSin = 0.0;
    int onsets = 0, wantedOnsets = kWantedOnsets;
    double beatsElapsed = 0.0;
    double lastOnsetBeat = -1.0e9;

    State state = State::idle;
    double phase = 0.0, confidence = 0.0;
};

} // namespace rtx::dsp
