#pragma once

#include <algorithm>
#include <cmath>

namespace rtx::dsp
{

/** Peak envelope follower with separate attack and release (one-pole). */
class EnvelopeFollower
{
public:
    void prepare (double sampleRate, float attackMs, float releaseMs) noexcept
    {
        fs = sampleRate;
        setTimes (attackMs, releaseMs);
        reset();
    }

    void setTimes (float attackMs, float releaseMs) noexcept
    {
        attack = coeffFor (attackMs);
        release = coeffFor (releaseMs);
    }

    void reset() noexcept { env = 0.0f; }
    float getEnvelope() const noexcept { return env; }

    float process (float in) noexcept
    {
        const float x = std::fabs (in);
        const float c = x > env ? attack : release;
        env = x + c * (env - x);
        if (env < 1.0e-12f) env = 0.0f;
        return env;
    }

private:
    float coeffFor (float ms) const noexcept
    {
        return ms <= 0.0f ? 0.0f : std::exp (-1.0f / (static_cast<float> (fs) * ms * 0.001f));
    }

    double fs = 48000.0;
    float attack = 0.0f, release = 0.0f, env = 0.0f;
};

/**
 * Threshold gate for Isolate FX "Gate": opens when the stereo-linked envelope
 * exceeds the threshold, holds, then closes smoothly. Gain changes are ramped
 * (attack/release) so the gate never clicks.
 */
class Gate
{
public:
    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        detector.prepare (sampleRate, 0.1f, 30.0f);
        setThresholdDb (thresholdDb);
        setTimes (attackMs, holdMs, releaseMs);
        reset();
    }

    void reset() noexcept { detector.reset(); gain = 0.0f; holdCounter = 0; }

    void setThresholdDb (float db) noexcept
    {
        thresholdDb = db;
        threshold = std::pow (10.0f, db / 20.0f);
    }

    void setTimes (float newAttackMs, float newHoldMs, float newReleaseMs) noexcept
    {
        attackMs = newAttackMs; holdMs = newHoldMs; releaseMs = newReleaseMs;
        attackStep = stepFor (attackMs);
        releaseStep = stepFor (releaseMs);
        holdSamples = static_cast<int> (fs * holdMs * 0.001);
    }

    /** Floor gain when closed: 0 = full cut. */
    void setRange (float closedGain01) noexcept { floorGain = std::clamp (closedGain01, 0.0f, 1.0f); }

    float getGain() const noexcept { return floorGain + (1.0f - floorGain) * gain; }

    /** Feed the detector one (stereo-linked) frame, returns the gain to apply. */
    float processFrame (float detectorInput) noexcept
    {
        const bool open = detector.process (detectorInput) >= threshold;

        if (open)
            holdCounter = holdSamples;
        else if (holdCounter > 0)
            --holdCounter;

        if (open || holdCounter > 0)
            gain = std::min (1.0f, gain + attackStep);
        else
            gain = std::max (0.0f, gain - releaseStep);

        return getGain();
    }

private:
    float stepFor (float ms) const noexcept
    {
        const double n = fs * std::max (ms, 0.05f) * 0.001;
        return static_cast<float> (1.0 / n);
    }

    double fs = 48000.0;
    EnvelopeFollower detector;
    float thresholdDb = -30.0f, threshold = 0.0316f;
    float attackMs = 0.5f, holdMs = 10.0f, releaseMs = 40.0f;
    float attackStep = 0.0f, releaseStep = 0.0f;
    int holdSamples = 0, holdCounter = 0;
    float gain = 0.0f, floorGain = 0.0f;
};

} // namespace rtx::dsp
