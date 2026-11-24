#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace rtx::dsp
{

/**
 * Single-channel circular delay line with fractional (linear-interpolated) reads.
 * Memory is allocated in prepare() only; push/read are real-time safe.
 * Used by every echo-based effect; the caller converts beat divisions to samples
 * via Clock::samplesForBeats().
 */
class DelayLine
{
public:
    void prepare (std::size_t maxDelaySamples)
    {
        std::size_t size = 1;
        while (size < maxDelaySamples + 2)
            size <<= 1;

        buffer.assign (size, 0.0f);
        mask = size - 1;
        writePos = 0;
    }

    void reset() noexcept { std::fill (buffer.begin(), buffer.end(), 0.0f); writePos = 0; }

    std::size_t getMaxDelay() const noexcept { return buffer.empty() ? 0 : buffer.size() - 2; }

    void push (float sample) noexcept
    {
        buffer[writePos] = sample;
        writePos = (writePos + 1) & mask;
    }

    /** Read the sample written `delaySamples` pushes ago (1.0 == previous push). */
    float read (double delaySamples) const noexcept
    {
        const double d = std::clamp (delaySamples, 1.0, static_cast<double> (getMaxDelay()));
        const auto whole = static_cast<std::size_t> (d);
        const auto frac = static_cast<float> (d - static_cast<double> (whole));

        const float a = buffer[(writePos - whole) & mask];
        const float b = buffer[(writePos - whole - 1) & mask];
        return a + frac * (b - a);
    }

private:
    std::vector<float> buffer;
    std::size_t mask = 0;
    std::size_t writePos = 0;
};

} // namespace rtx::dsp
