#pragma once

#include "../dsp/Clock.h"

namespace rtx
{

/**
 * One section of the global chain (blueprint section 4):
 *   Isolate FX → Scene FX → X-Pad FX → Release FX → limiter → out.
 *
 * Implementations must be real-time safe in process(): no allocation, locks,
 * file I/O or logging. All memory is acquired in prepare().
 */
class FxSection
{
public:
    virtual ~FxSection() = default;

    virtual void prepare (double sampleRate, int maxBlockSize, int numChannels) = 0;
    virtual void reset() noexcept = 0;

    /** Process in place. `clock` is the shared musical clock for this block. */
    virtual void process (float* const* channels, int numChannels, int numSamples,
                          const dsp::Clock& clock) noexcept = 0;
};

} // namespace rtx
