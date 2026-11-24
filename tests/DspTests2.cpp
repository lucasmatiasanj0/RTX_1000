#include "TestHarness.h"
#include "TestSignals.h"

#include "../src/dsp/BitCrusher.h"
#include "../src/dsp/Dynamics.h"
#include "../src/dsp/Noise.h"
#include "../src/dsp/PitchShifter.h"
#include "../src/dsp/Reverb.h"

#include <set>

using namespace rtx;
using namespace rtx::test;

namespace
{
/** Frequency from positive-going zero crossings (linear-interpolated). */
double estimateFrequency (const std::vector<float>& x, std::size_t begin, double fs)
{
    double first = -1.0, last = -1.0;
    int crossings = 0;
    for (std::size_t i = begin + 1; i < x.size(); ++i)
    {
        if (x[i - 1] <= 0.0f && x[i] > 0.0f)
        {
            const double t = static_cast<double> (i - 1) + x[i - 1] / (x[i - 1] - x[i]);
            if (first < 0.0) first = t; else ++crossings;
            last = t;
        }
    }
    return crossings > 0 ? fs * crossings / (last - first) : 0.0;
}
} // namespace

// ---------------------------------------------------------------- Noise

RTX_TEST (noise_is_uniform_zero_mean_and_deterministic)
{
    dsp::NoiseGenerator a (42u), b (42u);
    double sum = 0.0, sumSq = 0.0;
    float lo = 1.0f, hi = -1.0f;
    bool same = true;
    const int n = 1 << 20;
    for (int i = 0; i < n; ++i)
    {
        const float x = a.next();
        same = same && x == b.next();
        sum += x; sumSq += static_cast<double> (x) * x;
        lo = std::fmin (lo, x); hi = std::fmax (hi, x);
    }
    RTX_CHECK (same);
    RTX_CHECK (lo >= -1.0f && hi < 1.0f);
    RTX_CHECK_NEAR (sum / n, 0.0, 0.005);
    RTX_CHECK_NEAR (std::sqrt (sumSq / n), 1.0 / std::sqrt (3.0), 0.005);
}

// ---------------------------------------------------------------- BitCrusher

RTX_TEST (bitcrusher_is_transparent_at_24_bits)
{
    dsp::BitCrusher c;
    c.setBits (24.0f);
    c.setDownsample (1.0f);
    const auto in = noise (10000, 7u, 0.9f);
    double maxErr = 0.0;
    for (float x : in)
        maxErr = std::fmax (maxErr, std::fabs (c.processSample (x) - x));
    RTX_CHECK (maxErr < 1.0e-6);
}

RTX_TEST (bitcrusher_quantises_and_holds)
{
    dsp::BitCrusher c;
    c.setBits (3.0f); // 8 steps across [-1, 1]
    c.setDownsample (4.0f);
    const auto in = sine (110.0, 48000.0, 48000, 0.99f);

    std::set<float> levels;
    std::vector<float> out;
    for (float x : in)
        out.push_back (c.processSample (x));
    for (float y : out)
        levels.insert (y);
    RTX_CHECK (levels.size() <= 9);

    bool held = true; // each value repeats in runs of exactly 4
    for (std::size_t i = 0; i + 4 <= out.size(); i += 4)
        held = held && out[i] == out[i + 1] && out[i] == out[i + 2] && out[i] == out[i + 3];
    RTX_CHECK (held);
}

// ---------------------------------------------------------------- PitchShifter

static double shiftedFrequency (double semitones)
{
    const double fs = 48000.0;
    dsp::PitchShifter p;
    p.prepare (fs);
    p.setSemitones (semitones);
    auto x = sine (440.0, fs, 48000);
    for (auto& s : x)
        s = p.processSample (s);
    return estimateFrequency (x, 9600, fs);
}

RTX_TEST (pitch_shifter_shifts_by_interval)
{
    RTX_CHECK_NEAR (shiftedFrequency (0.0), 440.0, 1.0);
    RTX_CHECK_NEAR (shiftedFrequency (12.0) / 880.0, 1.0, 0.02);
    RTX_CHECK_NEAR (shiftedFrequency (-12.0) / 220.0, 1.0, 0.02);
    RTX_CHECK_NEAR (shiftedFrequency (7.0) / (440.0 * std::pow (2.0, 7.0 / 12.0)), 1.0, 0.02);
}

RTX_TEST (pitch_shifter_keeps_level)
{
    const double fs = 48000.0;
    dsp::PitchShifter p;
    p.prepare (fs);
    p.setSemitones (5.0);
    auto x = sine (220.0, fs, 48000);
    const double inRms = rms (x.data(), 9600, x.size());
    for (auto& s : x)
        s = p.processSample (s);
    // Window cross-fades of uncorrelated phases cost a little level; stay within 3 dB.
    RTX_CHECK_NEAR (toDb (rms (x.data(), 9600, x.size()) / inRms), 0.0, 3.0);
}

// ---------------------------------------------------------------- Reverb

static double tailEnergyAfter (float size, double seconds)
{
    const double fs = 48000.0;
    dsp::Reverb r;
    r.prepare (fs);
    r.setSize (size);
    double energy = 0.0;
    const int start = static_cast<int> (fs * seconds);
    for (int i = 0; i < start + 4800; ++i)
    {
        float l, rr;
        const float in = i == 0 ? 1.0f : 0.0f;
        r.processFrame (in, in, l, rr);
        if (i >= start)
            energy += static_cast<double> (l) * l + static_cast<double> (rr) * rr;
    }
    return energy;
}

RTX_TEST (reverb_size_sets_tail_length)
{
    RTX_CHECK (tailEnergyAfter (1.0f, 1.0) > 10.0 * tailEnergyAfter (0.2f, 1.0));
    RTX_CHECK (tailEnergyAfter (0.5f, 1.0) > 0.0);
}

RTX_TEST (reverb_decays_to_zero_without_denormals)
{
    dsp::Reverb r;
    r.prepare (44100.0);
    r.setSize (0.9f);
    bool ok = true;
    float l = 0.0f, rr = 0.0f;
    for (int i = 0; i < 44100 * 60; ++i)
    {
        const float in = i < 100 ? 1.0f : 0.0f;
        r.processFrame (in, -in, l, rr);
        ok = ok && isNormalOrZero (l) && isNormalOrZero (rr) && std::isfinite (l);
    }
    RTX_CHECK (ok);
    RTX_CHECK (l == 0.0f && rr == 0.0f);
}

RTX_TEST (reverb_is_stable_with_full_scale_noise)
{
    // Largest room, no damping, continuous full-scale input: the tail must reach a
    // steady level, not keep growing.
    const double fs = 96000.0;
    dsp::Reverb r;
    r.prepare (fs);
    r.setSize (1.0f);
    r.setDamping (0.0f);
    const auto n = noise (static_cast<int> (fs) * 10, 3u, 1.0f);
    std::vector<float> out (n.size());
    bool finite = true;
    for (std::size_t i = 0; i < n.size(); ++i)
    {
        float l, rr;
        r.processFrame (n[i], n[i], l, rr);
        out[i] = l;
        finite = finite && std::isfinite (l) && std::isfinite (rr);
    }
    RTX_CHECK (finite);
    const auto sec = static_cast<std::size_t> (fs);
    const double early = rms (out.data(), 4 * sec, 5 * sec);
    const double late = rms (out.data(), 9 * sec, 10 * sec);
    RTX_CHECK_NEAR (toDb (late / early), 0.0, 1.0);
}

// ---------------------------------------------------------------- Dynamics

RTX_TEST (envelope_follower_attack_and_release)
{
    dsp::EnvelopeFollower e;
    e.prepare (48000.0, 1.0f, 100.0f);
    for (int i = 0; i < 480; ++i) e.process (1.0f);         // 10 attack constants
    RTX_CHECK (e.getEnvelope() > 0.99f);
    for (int i = 0; i < 4800; ++i) e.process (0.0f);        // one release constant
    RTX_CHECK_NEAR (e.getEnvelope(), std::exp (-1.0), 0.01);
}

RTX_TEST (gate_opens_above_and_closes_below_threshold)
{
    dsp::Gate g;
    g.prepare (48000.0);
    g.setThresholdDb (-20.0f);
    g.setTimes (1.0f, 10.0f, 20.0f);

    const auto loud = sine (200.0, 48000.0, 4800, 0.5f);   // -6 dBFS
    const auto quiet = sine (200.0, 48000.0, 9600, 0.01f); // -40 dBFS

    for (float x : loud) g.processFrame (x);
    RTX_CHECK (g.getGain() == 1.0f);

    float maxStep = 0.0f, prev = g.getGain();
    for (float x : quiet)
    {
        const float now = g.processFrame (x);
        maxStep = std::fmax (maxStep, std::fabs (now - prev));
        prev = now;
    }
    RTX_CHECK (g.getGain() == 0.0f);
    RTX_CHECK (maxStep < 0.002f); // ramped, no click
}
