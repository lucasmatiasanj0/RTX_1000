#pragma once

#include "Biquad.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace rtx::dsp
{

/**
 * Finds the tempo of the incoming music (AUTO BPM), so the DJ can use the
 * tempo fader in rekordbox freely and RTX-1000 follows by ear.
 *
 *  1. Onset strength: every hop (~5 ms) the energy of a kick band (< 150 Hz)
 *     and a hi-hat band (> 4 kHz) is taken; rises in log energy are onsets.
 *  2. Once a second the autocorrelation of the last 6 s of onsets is computed
 *     at whole-frame lags; each tempo 70..180 BPM is scored by the correlation
 *     at 1..4 beat periods (cubic interpolation between lags), weighted toward
 *     ~125 BPM to avoid half/double tempo.
 *  3. The best coarse tempo (0.5 BPM steps) is refined in 0.01 BPM steps.
 *  4. A first lock needs two agreeing analyses. Once locked: no kick/bass in the
 *     window (vocal part, breakdown) holds the tempo; a tempo fader move (within
 *     +/-4%) is followed at once; a big jump (a new track at another tempo) needs
 *     ~6 s of agreeing analyses with a kick present. See updateLocked().
 *
 * Real-time safe: memory is allocated in prepare(), and the autocorrelation is
 * spread over several audio blocks (40 lags per block).
 */
class TempoTracker
{
public:
    static constexpr double kMinBpm = 70.0;
    static constexpr double kMaxBpm = 180.0;
    static constexpr double kWindowSeconds = 6.0;
    static constexpr double kUpdateSeconds = 1.0;
    static constexpr double kMinConfidence = 1.4;

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        hop = sampleRate > 60000.0 ? 512 : 256;
        frameRate = sampleRate / hop;
        frames = static_cast<int> (std::ceil (kWindowSeconds * frameRate));
        updateFrames = static_cast<int> (std::lround (kUpdateSeconds * frameRate));

        ring.assign (static_cast<std::size_t> (frames), 0.0f);
        ringLowEnergy.assign (static_cast<std::size_t> (frames), 0.0f);
        ringFullEnergy.assign (static_cast<std::size_t> (frames), 0.0f);
        linear.assign (static_cast<std::size_t> (frames), 0.0f);

        coarse.clear();
        for (double b = kMinBpm; b <= kMaxBpm + 1.0e-9; b += 0.5)
            coarse.push_back (b);
        coarseScores.assign (coarse.size(), 0.0);

        // Lags needed: from the shortest beat (180 BPM) to four of the longest (70 BPM),
        // plus room for the cubic interpolation.
        lagMin = std::max (1, static_cast<int> (std::floor (60.0 * frameRate / kMaxBpm)) - 2);
        lagMax = std::min (frames - 2, static_cast<int> (std::ceil (4.0 * 60.0 * frameRate / kMinBpm)) + 2);
        corr.assign (static_cast<std::size_t> (lagMax + 1), 0.0);

        const auto lp = BiquadCoefficients::lowPass (sampleRate, 150.0, std::numbers::sqrt2 / 2.0);
        low1.setCoefficients (lp);
        low2.setCoefficients (lp);
        high1.setCoefficients (BiquadCoefficients::highPass (sampleRate, 4000.0, std::numbers::sqrt2 / 2.0));

        reset();
    }

    void reset() noexcept
    {
        low1.reset(); low2.reset(); high1.reset();
        std::fill (ring.begin(), ring.end(), 0.0f);
        std::fill (ringLowEnergy.begin(), ringLowEnergy.end(), 0.0f);
        std::fill (ringFullEnergy.begin(), ringFullEnergy.end(), 0.0f);
        energyFull = 0.0;
        writeIndex = filled = hopCount = framesSinceUpdate = 0;
        jumpCandidate = 0.0;
        jumpCount = 0;
        kickLevel = 0.0;
        clearHistory();
        energyLow = energyHigh = 0.0;
        prevLow = prevHigh = std::log (kEnergyFloor);
        stage = Stage::idle;
        bpm = candidate = 0.0;
        agree = 0;
        locked = newEstimate = false;
        confidence = 0.0;
    }

    void process (const float* mono, int numSamples) noexcept
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const double lo = low2.processSample (low1.processSample (mono[i]));
            const double hi = high1.processSample (mono[i]);
            energyLow += lo * lo;
            energyHigh += hi * hi;
            energyFull += static_cast<double> (mono[i]) * mono[i];
            if (++hopCount == hop)
                pushFrame();
        }
        advanceAnalysis();
    }

    bool isLocked() const noexcept { return locked; }
    double getBpm() const noexcept { return bpm; }
    double getConfidence() const noexcept { return confidence; }
    /** Mean onset strength of the last analysed window (no rhythm -> about 0). */
    double getOnsetLevel() const noexcept { return onsetLevel; }
    /** Share of the last window's energy below 150 Hz (kick and bass): low in vocal / no-bass parts. */
    double getKickLevel() const noexcept { return kickLevel; }

    /** True once after every accepted estimate. */
    bool consumeNewEstimate() noexcept
    {
        const bool r = newEstimate;
        newEstimate = false;
        return r;
    }

private:
    enum class Stage { idle, correlate };
    static constexpr double kEnergyFloor = 1.0e-10;
    static constexpr int kLagsPerBlock = 40;
    static constexpr double kMinOnsetLevel = 0.15; // steady tones sit near 0.06, music near 0.5+
    static constexpr double kMinKickLevel = 0.2;   // share of energy < 150 Hz: beats ~0.9, vocals/hats ~0.0
    static constexpr double kFollowRange = 0.04;   // +/-4%: a tempo fader move
    static constexpr double kKeepRatio = 0.5;
    static constexpr int kJumpAnalyses = 6;        // ~6 s of agreeing evidence for a big jump
    static constexpr int kHistory = 5;             // median of the last 5 readings (~5 s)
    static constexpr double kDeadband = 0.02;      // BPM: smaller median changes are ignored
    static constexpr double kFastFollow = 0.3;     // BPM: a bigger change is a fader move, followed at once

    void pushFrame() noexcept
    {
        const double l = std::log (energyLow / hop + kEnergyFloor);
        const double h = std::log (energyHigh / hop + kEnergyFloor);
        const double flux = std::max (0.0, l - prevLow) + 0.5 * std::max (0.0, h - prevHigh);
        prevLow = l;
        prevHigh = h;

        ring[static_cast<std::size_t> (writeIndex)] = static_cast<float> (flux);
        ringLowEnergy[static_cast<std::size_t> (writeIndex)] = static_cast<float> (energyLow);
        ringFullEnergy[static_cast<std::size_t> (writeIndex)] = static_cast<float> (energyFull);
        energyLow = energyHigh = energyFull = 0.0;
        hopCount = 0;
        writeIndex = (writeIndex + 1) % frames;
        filled = std::min (filled + 1, frames);

        if (++framesSinceUpdate >= updateFrames && filled == frames && stage == Stage::idle)
            startAnalysis();
    }

    void startAnalysis() noexcept
    {
        framesSinceUpdate = 0;

        // Chronological copy, smoothed with a small Gaussian (sigma ~1.5 frames): onsets are
        // one-frame spikes, and smoothing lets the correlation peak fall between frames
        // instead of snapping to them (which biased the tempo by 0.1-0.3 BPM).
        constexpr float kernel[] = { 0.0175f, 0.0835f, 0.2213f, 0.3554f, 0.2213f, 0.0835f, 0.0175f };
        double mean = 0.0;
        for (int t = 0; t < frames; ++t)
        {
            float v = 0.0f;
            for (int k = -3; k <= 3; ++k)
            {
                const int s = std::clamp (t + k, 0, frames - 1);
                v += kernel[k + 3] * ring[static_cast<std::size_t> ((writeIndex + s) % frames)];
            }
            linear[static_cast<std::size_t> (t)] = v;
            mean += v;
        }
        mean /= frames;
        onsetLevel = mean;

        double lowSum = 0.0, fullSum = 0.0;
        for (int t = 0; t < frames; ++t)
        {
            lowSum += ringLowEnergy[static_cast<std::size_t> (t)];
            fullSum += ringFullEnergy[static_cast<std::size_t> (t)];
        }
        kickLevel = fullSum > 0.0 ? lowSum / fullSum : 0.0;

        double energy = 0.0;
        for (auto& v : linear)
        {
            v -= static_cast<float> (mean);
            energy += static_cast<double> (v) * v;
        }
        if (energy < 1.0e-6)
            return; // silence: keep the last tempo

        stage = Stage::correlate;
        nextLag = lagMin;
    }

    /**
     * Autocorrelation at a fractional lag: Catmull-Rom (cubic) interpolation of the
     * integer-lag values. Correlating against a linearly interpolated copy of the
     * onset curve instead blurs its spikes and pulls every estimate onto a whole
     * number of frames; a cubic through the correlation itself has no such bias.
     */
    double corrAt (double lag) const noexcept
    {
        const auto i = static_cast<int> (std::floor (lag));
        if (i - 1 < lagMin || i + 2 > lagMax)
            return 0.0;
        const double f = lag - i;
        const double p0 = corr[static_cast<std::size_t> (i - 1)], p1 = corr[static_cast<std::size_t> (i)];
        const double p2 = corr[static_cast<std::size_t> (i + 1)], p3 = corr[static_cast<std::size_t> (i + 2)];
        return p1 + 0.5 * f * (p2 - p0 + f * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3 + f * (3.0 * (p1 - p2) + p3 - p0)));
    }

    /** Comb score: the beat period and its multiples up to 4 beats. */
    double score (double tempo, bool withPrior) const noexcept
    {
        const double period = 60.0 * frameRate / tempo;
        constexpr double weights[] = { 1.0, 0.5, 0.25, 0.125 };
        double s = 0.0;
        for (int k = 1; k <= 4; ++k)
            s += weights[k - 1] * corrAt (k * period);

        if (! withPrior)
            return s;

        // Coarse search only: prefer the usual DJ range so a 128 track isn't read as
        // 64 or 85.3. (Applied in the fine search, its slope would bias the result.)
        const double octaves = std::log2 (tempo / 125.0);
        return s * std::exp (-0.5 * (octaves / 0.6) * (octaves / 0.6));
    }

    void advanceAnalysis() noexcept
    {
        if (stage != Stage::correlate)
            return;

        // A few dozen lags per audio block keeps every callback light.
        for (int n = 0; n < kLagsPerBlock && nextLag <= lagMax; ++n, ++nextLag)
        {
            double sum = 0.0;
            for (int t = nextLag; t < frames; ++t)
                sum += static_cast<double> (linear[static_cast<std::size_t> (t)]) * linear[static_cast<std::size_t> (t - nextLag)];
            corr[static_cast<std::size_t> (nextLag)] = sum / (frames - nextLag);
        }

        if (nextLag > lagMax)
            evaluate();
    }

    void evaluate() noexcept
    {
        stage = Stage::idle;

        // Coarse: 0.5 BPM steps across the range, weighted toward the DJ range.
        std::size_t best = 0;
        double sumPositive = 0.0;
        for (std::size_t i = 0; i < coarse.size(); ++i)
        {
            coarseScores[i] = score (coarse[i], true);
            sumPositive += std::max (0.0, coarseScores[i]);
            if (coarseScores[i] > coarseScores[best])
                best = i;
        }

        const double meanPositive = sumPositive / static_cast<double> (coarse.size());
        if (coarseScores[best] <= 0.0 || meanPositive <= 0.0)
            return;
        confidence = coarseScores[best] / meanPositive;
        if (confidence < kMinConfidence || onsetLevel < kMinOnsetLevel)
            return;

        // Fine: 0.01 BPM steps around the coarse winner, without the range weighting.
        double estimate = coarse[best], bestScore = -1.0e300;
        for (int step = -60; step <= 60; ++step)
        {
            const double tempo = coarse[best] + step * 0.01;
            const double s = score (tempo, false);
            if (s > bestScore) { bestScore = s; estimate = tempo; }
        }

        if (locked)
            updateLocked (estimate, bestScore);
        else
            accept (estimate);
    }

    /**
     * Once locked, the tempo only changes the way a DJ changes it:
     *  - No kick/bass in the window (vocal or breakdown part): hold. Without a kick
     *    the rhythm we hear is unreliable (a vocal line can read as 104 in a 130 track).
     *  - A tempo fader move: follow the best tempo within +/-4% of the current one, as
     *    long as it still explains the rhythm reasonably well (half the best score).
     *  - Anything else (a new track at another tempo): needs kJumpAnalyses analyses in
     *    a row agreeing on the same tempo, each with a kick present.
     */
    void updateLocked (double globalBest, double globalScore) noexcept
    {
        if (kickLevel < kMinKickLevel)
        {
            jumpCount = 0;
            return; // hold through the vocal part / breakdown
        }

        double local = bpm, localScore = -1.0e300;
        const int steps = static_cast<int> (std::ceil (bpm * kFollowRange / 0.01));
        for (int step = -steps; step <= steps; ++step)
        {
            const double tempo = bpm + step * 0.01;
            const double s = score (tempo, false);
            if (s > localScore) { localScore = s; local = tempo; }
        }

        if (localScore > 0.0 && localScore >= kKeepRatio * globalScore)
        {
            jumpCount = 0;

            // A clear move (well above the reading-to-reading noise): the DJ moved the
            // tempo fader, follow at once.
            if (std::fabs (local - bpm) > kFastFollow)
            {
                bpm = local;
                newEstimate = true;
                clearHistory();
                return;
            }

            // Otherwise steady: use the median of the last readings, and only move when
            // it differs by at least the deadband, so the tempo doesn't wobble.
            pushHistory (local);
            if (historyCount >= 3)
            {
                const double med = historyMedian();
                if (std::fabs (med - bpm) >= kDeadband)
                {
                    bpm = std::round (med * 100.0) / 100.0;
                    newEstimate = true;
                }
            }
            return;
        }

        if (jumpCount > 0 && std::fabs (globalBest - jumpCandidate) / jumpCandidate < 0.01)
            ++jumpCount;
        else
        {
            jumpCandidate = globalBest;
            jumpCount = 1;
        }

        if (jumpCount >= kJumpAnalyses)
        {
            bpm = globalBest;
            newEstimate = true;
            jumpCount = 0;
            clearHistory();
        }
    }

    void clearHistory() noexcept { historyCount = 0; historyNext = 0; }

    void pushHistory (double value) noexcept
    {
        history[static_cast<std::size_t> (historyNext)] = value;
        historyNext = (historyNext + 1) % kHistory;
        historyCount = std::min (historyCount + 1, kHistory);
    }

    double historyMedian() const noexcept
    {
        std::array<double, kHistory> sorted {};
        std::copy (history.begin(), history.begin() + historyCount, sorted.begin());
        std::sort (sorted.begin(), sorted.begin() + historyCount);
        return historyCount % 2 == 1 ? sorted[static_cast<std::size_t> (historyCount / 2)]
                                     : 0.5 * (sorted[static_cast<std::size_t> (historyCount / 2 - 1)] + sorted[static_cast<std::size_t> (historyCount / 2)]);
    }

    void accept (double estimate) noexcept
    {
        // First lock: wait for two analyses that agree.
        if (candidate > 0.0 && std::fabs (estimate - candidate) / candidate < 0.01)
            ++agree;
        else
        {
            candidate = estimate;
            agree = 1;
        }

        if (agree >= 2)
        {
            bpm = estimate;
            locked = true;
            newEstimate = true;
            agree = 0;
            candidate = 0.0;
        }
    }

    double sampleRate = 48000.0, frameRate = 187.5;
    int hop = 256, frames = 1, updateFrames = 1;

    Biquad low1, low2, high1;
    double energyLow = 0.0, energyHigh = 0.0, energyFull = 0.0, prevLow = 0.0, prevHigh = 0.0;
    int hopCount = 0;

    std::vector<float> ring, ringLowEnergy, ringFullEnergy, linear;
    int writeIndex = 0, filled = 0, framesSinceUpdate = 0;

    std::vector<double> coarse, coarseScores, corr;
    Stage stage = Stage::idle;
    int lagMin = 1, lagMax = 2, nextLag = 0;

    double bpm = 0.0, candidate = 0.0, confidence = 0.0, onsetLevel = 0.0, kickLevel = 0.0;
    double jumpCandidate = 0.0;
    int jumpCount = 0;
    std::array<double, kHistory> history {};
    int historyCount = 0, historyNext = 0;
    int agree = 0;
    bool locked = false, newEstimate = false;
};

} // namespace rtx::dsp
