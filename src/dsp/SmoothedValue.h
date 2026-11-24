#pragma once

#include <cmath>

namespace rtx::dsp
{

/**
 * Linear parameter ramp, used for every user-facing control so moves never click.
 *
 * The ramp always lands exactly on the target (no exponential tail), which keeps
 * behaviour deterministic and lets callers detect "settled" cheaply.
 * Real-time safe: no allocation, no locks.
 */
class SmoothedValue
{
public:
    SmoothedValue() = default;
    explicit SmoothedValue (float initial) noexcept : current (initial), target (initial) {}

    /** Ramp time is typically 5–20 ms (see blueprint, section 1). */
    void prepare (double sampleRate, double rampSeconds) noexcept
    {
        rampLength = rampSeconds > 0.0 ? static_cast<int> (std::lround (sampleRate * rampSeconds)) : 0;
        if (rampLength < 1)
            rampLength = 0;
        snapToTarget();
    }

    void setTarget (float newTarget) noexcept
    {
        if (newTarget == target)
            return;

        target = newTarget;

        if (rampLength == 0)
        {
            current = target;
            remaining = 0;
            return;
        }

        remaining = rampLength;
        step = (target - current) / static_cast<float> (rampLength);
    }

    /** Jump straight to a value (e.g. on prepare or preset load). */
    void setImmediate (float value) noexcept
    {
        target = value;
        snapToTarget();
    }

    void snapToTarget() noexcept
    {
        current = target;
        remaining = 0;
        step = 0.0f;
    }

    float getNext() noexcept
    {
        if (remaining <= 0)
            return target;

        if (--remaining == 0)
            current = target;
        else
            current += step;

        return current;
    }

    /** Advance by n samples without producing output. */
    void skip (int n) noexcept
    {
        if (remaining <= 0)
            return;

        if (n >= remaining)
        {
            snapToTarget();
            return;
        }

        remaining -= n;
        current += step * static_cast<float> (n);
    }

    bool isSmoothing() const noexcept { return remaining > 0; }
    float getCurrent() const noexcept { return remaining > 0 ? current : target; }
    float getTarget() const noexcept { return target; }

private:
    float current = 0.0f;
    float target = 0.0f;
    float step = 0.0f;
    int remaining = 0;
    int rampLength = 0;
};

} // namespace rtx::dsp
