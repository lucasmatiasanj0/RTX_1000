#pragma once

#include "FxSection.h"
#include "../dsp/BeatPhaseMeter.h"
#include "../dsp/Clock.h"
#include "../dsp/SmoothedValue.h"
#include "../dsp/SoftLimiter.h"
#include "../dsp/TempoTracker.h"

#include <atomic>
#include <memory>
#include <vector>

namespace rtx
{

/**
 * The complete audio engine, independent of JUCE so it can be unit tested and
 * reused by both the standalone app and the VST3.
 *
 * Threading: setters marked [audio] must be called from the audio thread (the
 * plug-in processor forwards its atomic parameters at the start of each block).
 * requestTap() and getDisplayedBpm() are safe from any thread.
 */
class Engine
{
public:
    static constexpr int kMaxChannels = 2;
    static constexpr double kSmoothingSeconds = 0.010; // 10 ms, inside the 5–20 ms spec

    Engine();

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset() noexcept;

    // [audio] setters
    void setBypassed (bool shouldBypass) noexcept;
    void setMix (float wet01) noexcept;
    void setLimiterEnabled (bool enabled) noexcept { limiterEnabled = enabled; }
    void setBpm (double bpm) noexcept;
    /** [audio] Follow an external clock for this block (call before process). */
    void syncClock (double bpm, double beatPosition) noexcept;

    /**
     * [audio] AUTO BPM: follow the tempo detected in the music and keep the grid on
     * its kick. Ignored for any block where syncClock() drives the clock (Link).
     */
    void setAutoTempo (bool on) noexcept { autoTempo = on; }

    // any thread
    bool isAutoTempoActive() const noexcept { return autoTempoActive.load (std::memory_order_relaxed); }
    bool isTempoLocked() const noexcept { return tempoLocked.load (std::memory_order_relaxed); }

    // any thread
    void requestTap() noexcept { pendingTaps.fetch_add (1, std::memory_order_relaxed); }
    double getDisplayedBpm() const noexcept { return displayedBpm.load (std::memory_order_relaxed); }
    float getLimiterGain() const noexcept { return limiterGainDisplay.load (std::memory_order_relaxed); }
    double getDisplayedBeatPosition() const noexcept { return displayedBeat.load (std::memory_order_relaxed); }

    // AUTO SYNC (any thread): measure where the music's kicks sit against our grid.
    enum class PhaseMeasure : int { idle = 0, measuring = 1, done = 2, failed = 3 };
    void requestPhaseMeasure() noexcept { phaseRequest.store (true, std::memory_order_relaxed); }
    PhaseMeasure getPhaseMeasureState() const noexcept { return static_cast<PhaseMeasure> (measureState.load (std::memory_order_acquire)); }
    /** Kicks relative to the grid in beats (-0.5 .. 0.5; positive = after our lines). Valid when done. */
    double getMeasuredPhase() const noexcept { return measuredPhase.load (std::memory_order_relaxed); }
    double getMeasuredConfidence() const noexcept { return measuredConfidence.load (std::memory_order_relaxed); }
    /** Shift the internal clock's phase by this many beats at the next block (manual / tap clock). */
    void requestNudge (double beats) noexcept { pendingNudge.store (beats, std::memory_order_relaxed); }

    /**
     * Process in place. When fully bypassed the buffer is left untouched, so the
     * output is bit-identical to the input (true bypass).
     */
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    bool isFullyBypassed() const noexcept { return bypassAmount.getTarget() >= 1.0f && ! bypassAmount.isSmoothing(); }

    /** [audio] The clock itself; UI threads use the getDisplayed*() accessors instead. */
    const dsp::Clock& getClock() const noexcept { return clock; }

    /** Sections are appended in chain order before prepare(); see FxSection.h. */
    void addSection (std::unique_ptr<FxSection> section) { sections.push_back (std::move (section)); }

private:
    void processChunk (float* const* channels, int numCh, int numSamples) noexcept;

    double sampleRate = 48000.0;
    int maxBlock = 0;
    int preparedChannels = 0;

    dsp::Clock clock;
    dsp::SmoothedValue bypassAmount { 0.0f }; // 0 = effects active, 1 = bypassed
    dsp::SmoothedValue mix { 1.0f };
    dsp::SoftLimiter limiter;
    bool limiterEnabled = true;

    std::vector<std::unique_ptr<FxSection>> sections;
    std::vector<std::vector<float>> dryBuffers;

    std::atomic<int> pendingTaps { 0 };
    std::atomic<double> displayedBpm { 128.0 };
    std::atomic<float> limiterGainDisplay { 1.0f };
    std::atomic<double> displayedBeat { 0.0 };

    dsp::BeatPhaseMeter phaseMeter;
    dsp::TempoTracker tempoTracker;
    bool autoTempo = false; // the app turns it on via its AUTO BPM parameter
    bool externalThisBlock = false;
    bool continuousPhase = false; // the running phase measurement is AUTO BPM's own
    std::atomic<bool> autoTempoActive { false }, tempoLocked { false };
    std::vector<float> monoScratch;
    std::atomic<bool> phaseRequest { false };
    std::atomic<int> measureState { 0 };
    std::atomic<double> measuredPhase { 0.0 }, measuredConfidence { 0.0 };
    std::atomic<double> pendingNudge { 0.0 };
};

} // namespace rtx
