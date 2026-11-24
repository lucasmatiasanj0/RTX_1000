#pragma once

#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace rtx::test
{

inline std::vector<float> sine (double freq, double sampleRate, int numSamples, float amplitude = 0.5f)
{
    std::vector<float> out (static_cast<std::size_t> (numSamples));
    for (int i = 0; i < numSamples; ++i)
        out[static_cast<std::size_t> (i)] = amplitude * static_cast<float> (std::sin (2.0 * std::numbers::pi * freq * i / sampleRate));
    return out;
}

/** Deterministic full-scale white noise (xorshift), so failures reproduce. */
inline std::vector<float> noise (int numSamples, std::uint32_t seed = 0x1234567u, float amplitude = 1.0f)
{
    std::vector<float> out (static_cast<std::size_t> (numSamples));
    std::uint32_t s = seed;
    for (auto& v : out)
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        v = amplitude * (static_cast<float> (s) / 4294967295.0f * 2.0f - 1.0f);
    }
    return out;
}

inline double rms (const float* data, std::size_t begin, std::size_t end)
{
    double sum = 0.0;
    for (std::size_t i = begin; i < end; ++i)
        sum += static_cast<double> (data[i]) * data[i];
    return std::sqrt (sum / static_cast<double> (end - begin));
}

inline bool isNormalOrZero (float x)
{
    return x == 0.0f || std::isnormal (x);
}

inline double toDb (double gain) { return 20.0 * std::log10 (gain); }

} // namespace rtx::test
