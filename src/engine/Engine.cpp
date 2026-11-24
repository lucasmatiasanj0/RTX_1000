#include "Engine.h"

#include <algorithm>
#include <cstring>

namespace rtx
{

Engine::Engine() = default;

void Engine::prepare (double newSampleRate, int maxBlockSize, int numChannels)
{
    sampleRate = newSampleRate;
    maxBlock = maxBlockSize;
    preparedChannels = std::min (numChannels, kMaxChannels);

    clock.prepare (sampleRate);
    bypassAmount.prepare (sampleRate, kSmoothingSeconds);
    mix.prepare (sampleRate, kSmoothingSeconds);
    limiter.prepare (sampleRate);

    dryBuffers.assign (static_cast<std::size_t> (preparedChannels),
                       std::vector<float> (static_cast<std::size_t> (maxBlockSize), 0.0f));

    phaseMeter.prepare (sampleRate);
    tempoTracker.prepare (sampleRate);
    continuousPhase = false;
    monoScratch.assign (static_cast<std::size_t> (std::max (maxBlockSize, 1)), 0.0f);
    measureState.store (static_cast<int> (PhaseMeasure::idle), std::memory_order_release);

    for (auto& s : sections)
        s->prepare (sampleRate, maxBlockSize, preparedChannels);

    displayedBpm.store (clock.getBpm(), std::memory_order_relaxed);
}

void Engine::reset() noexcept
{
    bypassAmount.snapToTarget();
    mix.snapToTarget();
    limiter.reset();
    for (auto& s : sections)
        s->reset();
}

void Engine::setBypassed (bool shouldBypass) noexcept
{
    const float target = shouldBypass ? 1.0f : 0.0f;
    if (target == bypassAmount.getTarget())
        return;

    // Coming out of full bypass: sections have not run, so start them clean.
    if (! shouldBypass && isFullyBypassed())
    {
        limiter.reset();
        for (auto& s : sections)
            s->reset();
    }

    bypassAmount.setTarget (target);
}

void Engine::setMix (float wet01) noexcept
{
    mix.setTarget (std::clamp (wet01, 0.0f, 1.0f));
}

void Engine::setBpm (double bpm) noexcept
{
    clock.setBpm (bpm);
    displayedBpm.store (clock.getBpm(), std::memory_order_relaxed);
}

void Engine::syncClock (double bpm, double beatPosition) noexcept
{
    externalThisBlock = true;
    clock.syncTo (bpm, beatPosition);
    displayedBpm.store (clock.getBpm(), std::memory_order_relaxed);
}

void Engine::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    // Taps are honoured even in bypass so the DJ can set tempo before engaging.
    for (int taps = pendingTaps.exchange (0, std::memory_order_relaxed); taps > 0; --taps)
        clock.tap (0);
    displayedBpm.store (clock.getBpm(), std::memory_order_relaxed);

    if (const double nudge = pendingNudge.exchange (0.0, std::memory_order_relaxed); nudge != 0.0)
        clock.nudge (nudge);

    if (phaseRequest.exchange (false, std::memory_order_relaxed))
    {
        phaseMeter.start();
        continuousPhase = false;
        measureState.store (static_cast<int> (PhaseMeasure::measuring), std::memory_order_release);
    }

    autoTempoActive.store (autoTempo && ! externalThisBlock, std::memory_order_relaxed);

    const int numCh = std::min ({ numChannels, preparedChannels, kMaxChannels });

    // Hosts may exceed the announced block size; split rather than drop processing.
    float* chunk[kMaxChannels] {};
    for (int offset = 0; offset < numSamples; offset += std::max (maxBlock, 1))
    {
        const int n = std::min (std::max (maxBlock, 1), numSamples - offset);
        for (int ch = 0; ch < numCh; ++ch)
            chunk[ch] = channels[ch] + offset;
        processChunk (chunk, numCh, n);
    }

    displayedBeat.store (clock.getBeatPosition(), std::memory_order_relaxed);
    displayedBpm.store (clock.getBpm(), std::memory_order_relaxed);
    tempoLocked.store (tempoTracker.isLocked(), std::memory_order_relaxed);
    externalThisBlock = false; // syncClock() must be called again for the next block
}

void Engine::processChunk (float* const* channels, int numCh, int numSamples) noexcept
{
    // Tempo detection and AUTO SYNC listen to the dry input (also while bypassed).
    if (numCh > 0)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            float sum = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
                sum += channels[ch][i];
            monoScratch[static_cast<std::size_t> (i)] = sum / static_cast<float> (numCh);
        }

        // AUTO BPM: the tracker always listens (so it is ready if Link drops out);
        // its tempo is used only when nothing external drives the clock.
        tempoTracker.process (monoScratch.data(), numSamples);
        const bool autoActive = autoTempo && ! externalThisBlock;
        if (tempoTracker.consumeNewEstimate() && autoActive)
            clock.setTempo (tempoTracker.getBpm());

        // Keep the grid on the kick: re-measure the phase continuously once locked.
        if (autoActive && tempoTracker.isLocked() && phaseMeter.getState() != dsp::BeatPhaseMeter::State::measuring)
        {
            phaseMeter.start (8);
            continuousPhase = true;
        }

        if (phaseMeter.getState() == dsp::BeatPhaseMeter::State::measuring)
        {
            phaseMeter.process (monoScratch.data(), numSamples, clock.getBeatPosition(), clock.samplesPerBeat());

            if (phaseMeter.getState() != dsp::BeatPhaseMeter::State::measuring)
            {
                const bool ok = phaseMeter.getState() == dsp::BeatPhaseMeter::State::done;

                // In AUTO BPM mode the engine applies the correction itself (mostly, to
                // stay smooth); otherwise the UI applies a manual AUTO SYNC result.
                // Capped per measurement, so one misleading reading can't throw the grid off.
                if (ok && autoActive)
                    clock.nudge (std::clamp (-0.8 * phaseMeter.getPhase(), -0.1, 0.1));

                if (! continuousPhase || autoActive)
                {
                    measuredPhase.store (phaseMeter.getPhase(), std::memory_order_relaxed);
                    measuredConfidence.store (phaseMeter.getConfidence(), std::memory_order_relaxed);
                    measureState.store (static_cast<int> (ok ? PhaseMeasure::done : PhaseMeasure::failed),
                                        std::memory_order_release);
                }
                continuousPhase = false;
            }
        }
    }

    if (isFullyBypassed() || numCh <= 0 || maxBlock <= 0)
    {
        // True bypass: do not touch a single sample. Keep the smoothers and clock in step.
        mix.skip (numSamples);
        clock.advance (numSamples);
        limiterGainDisplay.store (1.0f, std::memory_order_relaxed);
        return;
    }

    for (int ch = 0; ch < numCh; ++ch)
        std::memcpy (dryBuffers[static_cast<std::size_t> (ch)].data(), channels[ch],
                     sizeof (float) * static_cast<std::size_t> (numSamples));

    for (auto& s : sections)
        s->process (channels, numCh, numSamples, clock);

    // Master wet/dry. When wet == dry this is exactly dry (difference is zero).
    // At 100 % wet the effects' output passes through exactly (dry + 1 * (wet - dry)
    // is not always bit-equal to wet in floating point).
    if (mix.getTarget() >= 1.0f && ! mix.isSmoothing())
    {
        mix.skip (numSamples);
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float m = mix.getNext();
            for (int ch = 0; ch < numCh; ++ch)
            {
                const float dry = dryBuffers[static_cast<std::size_t> (ch)][static_cast<std::size_t> (i)];
                channels[ch][i] = dry + m * (channels[ch][i] - dry);
            }
        }
    }

    if (limiterEnabled)
        limiter.process (channels, numCh, numSamples);

    // Click-free crossfade into / out of bypass.
    if (bypassAmount.isSmoothing())
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float b = bypassAmount.getNext();
            for (int ch = 0; ch < numCh; ++ch)
            {
                const float dry = dryBuffers[static_cast<std::size_t> (ch)][static_cast<std::size_t> (i)];
                channels[ch][i] += b * (dry - channels[ch][i]);
            }
        }
    }

    clock.advance (numSamples);
    limiterGainDisplay.store (limiterEnabled ? limiter.getCurrentGain() : 1.0f, std::memory_order_relaxed);
}

} // namespace rtx
