#pragma once

#include "Biquad.h"

#include <algorithm>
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
 *  4. A first lock needs two agreeing analyses; once locked, small changes
 *     (a tempo fader move) are followed at once, a big jump (a new track at
 *     another tempo) needs two agreeing analyses again.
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
        writeIndex = filled = hopCount = framesSinceUpdate = 0;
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

    void pushFrame() noexcept
    {
        const double l = std::log (energyLow / hop + kEnergyFloor);
        const double h = std::log (energyHigh / hop + kEnergyFloor);
        const double flux = std::max (0.0, l - prevLow) + 0.5 * std::max (0.0, h - prevHigh);
        prevLow = l;
        prevHigh = h;
        energyLow = energyHigh = 0.0;
        hopCount = 0;

        ring[static_cast<std::size_t> (writeIndex)] = static_cast<float> (flux);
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

        accept (estimate);
    }

    void accept (double estimate) noexcept
    {
        const bool nearCurrent = locked && std::fabs (estimate - bpm) / bpm < 0.04;

        if (nearCurrent)
        {
            bpm = estimate; // follow a tempo fader move straight away
            newEstimate = true;
            agree = 0;
            return;
        }

        // First lock, or a big jump: wait for two analyses that agree.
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
    double energyLow = 0.0, energyHigh = 0.0, prevLow = 0.0, prevHigh = 0.0;
    int hopCount = 0;

    std::vector<float> ring, linear;
    int writeIndex = 0, filled = 0, framesSinceUpdate = 0;

    std::vector<double> coarse, coarseScores, corr;
    Stage stage = Stage::idle;
    int lagMin = 1, lagMax = 2, nextLag = 0;

    double bpm = 0.0, candidate = 0.0, confidence = 0.0, onsetLevel = 0.0;
    int agree = 0;
    bool locked = false, newEstimate = false;
};

} // namespace rtx::dsp
