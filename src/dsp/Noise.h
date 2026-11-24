#pragma once

#include <cstdint>

namespace rtx::dsp
{

/**
 * White noise, uniform in [-1, 1). Xorshift32: cheap, allocation-free and
 * deterministic for a given seed (so tests and offline renders reproduce).
 * Used by the Scene FX "Noise" build-up.
 */
class NoiseGenerator
{
public:
    explicit NoiseGenerator (std::uint32_t seed = 0x9e3779b9u) noexcept { setSeed (seed); }

    void setSeed (std::uint32_t seed) noexcept { state = seed != 0 ? seed : 0x9e3779b9u; }

    float next() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        // Top 24 bits -> exact float in [0, 1), then map to [-1, 1).
        return static_cast<float> (state >> 8) * (2.0f / 16777216.0f) - 1.0f;
    }

private:
    std::uint32_t state = 0x9e3779b9u;
};

} // namespace rtx::dsp
