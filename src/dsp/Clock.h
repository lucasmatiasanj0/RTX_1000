#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace rtx::dsp
{

/** Beat divisions available to timed effects (blueprint section 5.4). */
enum class BeatDivision
{
    Sixteenth, Eighth, Quarter, Half, One, Two, Four, Eight, Sixteen
};

constexpr double beatsFor (BeatDivision d) noexcept
{
    switch (d)
    {
        case BeatDivision::Sixteenth: return 1.0 / 16.0;
        case BeatDivision::Eighth:    return 1.0 / 8.0;
        case BeatDivision::Quarter:   return 1.0 / 4.0;
        case BeatDivision::Half:      return 1.0 / 2.0;
        case BeatDivision::One:       return 1.0;
        case BeatDivision::Two:       return 2.0;
        case BeatDivision::Four:      return 4.0;
        case BeatDivision::Eight:     return 8.0;
        case BeatDivision::Sixteen:   return 16.0;
    }
    return 1.0;
}

/**
 * Shared musical clock used by all time-based effects (blueprint section 4/5).
 * Holds BPM and a running beat position. Auto BPM detection will feed setBpm()
 * later; for now BPM comes from manual entry or tap tempo.
 */
class Clock
{
public:
    static constexpr double kMinBpm = 70.0;
    static constexpr double kMaxBpm = 180.0;

    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        beatPosition = 0.0;
        tapCount = 0;
        hasLastTap = false;
        samplesSinceLastTap = 0.0;
    }

    /** Manual BPM entry, rounded to one decimal and clamped to the supported range. */
    void setBpm (double newBpm) noexcept
    {
        bpm = std::clamp (std::round (newBpm * 10.0) / 10.0, kMinBpm, kMaxBpm);
    }

    double getBpm() const noexcept { return bpm; }
    double getSampleRate() const noexcept { return sampleRate; }

    double samplesPerBeat() const noexcept { return sampleRate * 60.0 / bpm; }
    double samplesForBeats (double beats) const noexcept { return samplesPerBeat() * beats; }
    double samplesFor (BeatDivision d) const noexcept { return samplesForBeats (beatsFor (d)); }

    /** Running position in beats since prepare(); fractional part is the beat phase. */
    double getBeatPosition() const noexcept { return beatPosition; }
    double getBeatPhase() const noexcept { return beatPosition - std::floor (beatPosition); }

    /** Exact tempo from detection (no 0.1 rounding, wide range); the beat position carries on. */
    void setTempo (double exactBpm) noexcept { bpm = std::clamp (exactBpm, 20.0, 999.0); }

    /**
     * Follow an external clock (Ableton Link): exact tempo, no rounding, and the
     * beat position the external source reports for the start of this block.
     */
    void syncTo (double externalBpm, double externalBeat) noexcept
    {
        bpm = std::clamp (externalBpm, 20.0, 999.0);
        beatPosition = externalBeat;
    }

    /** Manual phase nudge in beats (positive = later). */
    void nudge (double beats) noexcept { beatPosition += beats; }

    /** Advance the clock by one audio block. Also drives the tap-tempo timeout. */
    void advance (int numSamples) noexcept
    {
        beatPosition += static_cast<double> (numSamples) / samplesPerBeat();
        if (hasLastTap)
            samplesSinceLastTap += numSamples;
    }

    /**
     * Register a tap. Call from the audio thread with the sample offset inside the
     * current block so taps are sample-accurate. Averages the last few intervals;
     * a gap longer than 2 s starts a new tap sequence. A tap also realigns the
     * beat phase to the tap.
     */
    void tap (int sampleOffsetInBlock = 0) noexcept
    {
        const double now = samplesSinceLastTap + sampleOffsetInBlock;

        if (! hasLastTap || now <= 0.0 || now > sampleRate * 2.0)
        {
            tapCount = 0;
        }
        else
        {
            intervals[static_cast<std::size_t> (tapCount % kMaxIntervals)] = now;
            ++tapCount;

            const int n = std::min (tapCount, kMaxIntervals);
            double sum = 0.0;
            for (int i = 0; i < n; ++i)
                sum += intervals[static_cast<std::size_t> (i)];

            setBpm (60.0 * sampleRate / (sum / n));
        }

        hasLastTap = true;
        samplesSinceLastTap = -static_cast<double> (sampleOffsetInBlock);
        beatPosition = std::round (beatPosition);
    }

private:
    static constexpr int kMaxIntervals = 4;

    double sampleRate = 48000.0;
    double bpm = 128.0;
    double beatPosition = 0.0;

    std::array<double, kMaxIntervals> intervals {};
    int tapCount = 0;
    bool hasLastTap = false;
    double samplesSinceLastTap = 0.0;
};

} // namespace rtx::dsp
