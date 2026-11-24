#include "ReleaseFx.h"

#include <algorithm>
#include <cmath>

namespace rtx::fx
{

namespace
{
constexpr double kHistorySeconds = 10.0; // back spin at 8 beats / 70 BPM reaches ~6 s into the past
constexpr double kEchoBeats = 0.5;
constexpr float kEchoFeedback = 0.6f;

/** Fade-out applied over the last part of a release so it never ends on a click. */
inline float tailGain (double u, double fadeFrom) noexcept
{
    return u < fadeFrom ? 1.0f : static_cast<float> (std::max (0.0, (1.0 - u) / (1.0 - fadeFrom)));
}

/** Back spin speed: grabbed from +1 to -3 in the first 8 %, then running down to a stop. */
inline double backSpinRate (double u) noexcept
{
    constexpr double grab = 0.08;
    if (u < grab)
        return 1.0 - 4.0 * (u / grab);
    const double v = (u - grab) / (1.0 - grab);
    return -3.0 * (1.0 - v) * (1.0 - v);
}
} // namespace

void ReleaseFx::prepare (double newSampleRate, int, int)
{
    sampleRate = newSampleRate;

    std::size_t size = 1;
    while (size < static_cast<std::size_t> (sampleRate * kHistorySeconds))
        size <<= 1;
    historyL.assign (size, 0.0f);
    historyR.assign (size, 0.0f);
    mask = size - 1;

    echoLine.prepare (sampleRate, 2.0);
    effectMix.prepare (sampleRate, 0.010);

    reset();
}

void ReleaseFx::reset() noexcept
{
    std::fill (historyL.begin(), historyL.end(), 0.0f);
    std::fill (historyR.begin(), historyR.end(), 0.0f);
    written = 0;
    echoLine.reset();
    echoLine.setFeedback (0.0f);
    running = false;
    effectMix.setImmediate (0.0f);
    displayedActive.store (false, std::memory_order_relaxed);
}

void ReleaseFx::setEffect (int index) noexcept { effect = std::clamp (index, 0, kNumEffects - 1); }

float ReleaseFx::readHistory (const std::vector<float>& buf, double index) const noexcept
{
    const double floorIndex = std::floor (index);
    const auto i = static_cast<std::size_t> (static_cast<long long> (floorIndex));
    const auto frac = static_cast<float> (index - floorIndex);
    const float a = buf[i & mask];
    const float b = buf[(i + 1) & mask];
    return a + frac * (b - a);
}

void ReleaseFx::start (const dsp::Clock& clock) noexcept
{
    if (effect == fxOff)
        return; // only the other sections are cleared (done by the processor)

    running = true;
    runningEffect = effect;
    elapsed = 0.0;
    duration = std::max (1.0, clock.samplesForBeats (lengthBeats));
    readPos = static_cast<double> (written); // the next sample written is "now"
    effectMix.setTarget (1.0f);
}

void ReleaseFx::process (float* const* channels, int numChannels, int numSamples, const dsp::Clock& clock) noexcept
{
    if (triggerRequest.exchange (false, std::memory_order_relaxed) && enabled)
        start (clock);

    echoLine.setDelaySamples (clock.samplesForBeats (kEchoBeats));

    float* l = channels[0];
    float* r = numChannels > 1 ? channels[1] : nullptr;

    // The oldest absolute index still held in the history.
    const auto historySpan = static_cast<double> (mask - 4);

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = l[i];
        const float inR = r != nullptr ? r[i] : inL;

        historyL[written & mask] = inL;
        historyR[written & mask] = inR;
        ++written;

        // The echo is always primed with the live input. An Echo release fades its
        // send out and its feedback in with the same 10 ms ramp, so the cut leaves
        // no hard edge in the buffer (which would click on every repeat).
        const bool echoReleasing = (running || effectMix.getCurrent() > 0.0f) && runningEffect == echo;
        const float send = echoReleasing ? 1.0f - effectMix.getCurrent() : 1.0f;
        echoLine.setFeedback (echoReleasing ? kEchoFeedback * effectMix.getCurrent() : 0.0f);
        float wetL, wetR;
        echoLine.processFrame (send * inL, send * inR, wetL, wetR);

        if (! running && effectMix.getCurrent() == 0.0f && ! effectMix.isSmoothing())
            continue; // idle: untouched

        const double u = std::min (1.0, elapsed / duration);
        float outL = 0.0f, outR = 0.0f;

        switch (runningEffect)
        {
            case vinylBrake:
            {
                const float g = tailGain (u, 0.85);
                outL = g * readHistory (historyL, readPos);
                outR = g * readHistory (historyR, readPos);
                readPos += std::max (0.0, 1.0 - u);
                break;
            }
            case backSpin:
            {
                const float g = tailGain (u, 0.6);
                outL = g * readHistory (historyL, readPos);
                outR = g * readHistory (historyR, readPos);
                readPos = std::max (readPos + backSpinRate (u), static_cast<double> (written) - historySpan);
                break;
            }
            case echo:
            default:
            {
                const float g = tailGain (u, 0.7);
                outL = g * wetL;
                outR = g * wetR;
                break;
            }
        }

        if (running)
        {
            elapsed += 1.0;
            if (elapsed >= duration)
            {
                running = false;
                effectMix.setTarget (0.0f); // music comes back
            }
        }

        const float m = effectMix.getNext();
        if (m >= 1.0f)
        {
            l[i] = outL;
            if (r != nullptr) r[i] = outR;
        }
        else
        {
            l[i] = inL + m * (outL - inL);
            if (r != nullptr) r[i] = inR + m * (outR - inR);
        }

    }

    displayedActive.store (running || effectMix.getCurrent() > 0.0f, std::memory_order_relaxed);
}

} // namespace rtx::fx
