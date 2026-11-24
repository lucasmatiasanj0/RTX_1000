#include "TestHarness.h"
#include "TestSignals.h"

#include "../src/dsp/Biquad.h"
#include "../src/dsp/Clock.h"
#include "../src/dsp/DelayLine.h"
#include "../src/dsp/LinkwitzRiley.h"
#include "../src/dsp/SmoothedValue.h"
#include "../src/dsp/SoftLimiter.h"

using namespace rtx;
using namespace rtx::test;

// ---------------------------------------------------------------- SmoothedValue

RTX_TEST (smoothed_value_lands_exactly_on_target)
{
    dsp::SmoothedValue v (0.0f);
    v.prepare (48000.0, 0.010); // 480 samples
    v.setTarget (1.0f);

    float last = 0.0f;
    for (int i = 0; i < 479; ++i)
    {
        const float x = v.getNext();
        RTX_CHECK (x > last);
        RTX_CHECK (x < 1.0f);
        last = x;
    }

    RTX_CHECK (v.getNext() == 1.0f);
    RTX_CHECK (! v.isSmoothing());
    RTX_CHECK (v.getNext() == 1.0f);
}

RTX_TEST (smoothed_value_skip_matches_stepping)
{
    dsp::SmoothedValue a (0.0f), b (0.0f);
    a.prepare (44100.0, 0.02);
    b.prepare (44100.0, 0.02);
    a.setTarget (-2.0f);
    b.setTarget (-2.0f);

    for (int i = 0; i < 300; ++i)
        a.getNext();
    b.skip (300);
    RTX_CHECK_NEAR (a.getCurrent(), b.getCurrent(), 1.0e-5);

    b.skip (100000);
    RTX_CHECK (b.getCurrent() == -2.0f);
}

// ---------------------------------------------------------------- Biquad

RTX_TEST (biquad_lowpass_passes_dc_and_kills_nyquist)
{
    dsp::Biquad f;
    f.setCoefficients (dsp::BiquadCoefficients::lowPass (48000.0, 1000.0, 0.7071));

    float y = 0.0f;
    for (int i = 0; i < 20000; ++i)
        y = f.processSample (1.0f);
    RTX_CHECK_NEAR (y, 1.0, 1.0e-6);

    f.reset();
    double peak = 0.0;
    for (int i = 0; i < 20000; ++i)
    {
        y = f.processSample ((i & 1) ? 1.0f : -1.0f);
        if (i > 1000)
            peak = std::fmax (peak, std::fabs (y));
    }
    RTX_CHECK (peak < 1.0e-6);
}

RTX_TEST (biquad_decays_to_exact_zero_without_denormals)
{
    dsp::Biquad f;
    f.setCoefficients (dsp::BiquadCoefficients::bandPass (96000.0, 40.0, 10.0)); // long ringing

    float y = f.processSample (1.0f);
    bool allNormal = true;
    for (int i = 0; i < 96000 * 20; ++i)
    {
        y = f.processSample (0.0f);
        allNormal = allNormal && isNormalOrZero (y);
    }
    RTX_CHECK (allNormal);
    RTX_CHECK (y == 0.0f);
}

// ---------------------------------------------------------------- Crossovers

static double splitterGainAt (double freq, double fs, double lowHz, double highHz)
{
    dsp::ThreeBandSplitter split;
    split.prepare (fs, lowHz, highHz);

    const int n = static_cast<int> (fs); // 1 s
    const auto in = sine (freq, fs, n);
    std::vector<float> out (in.size());

    for (std::size_t i = 0; i < in.size(); ++i)
    {
        float l, m, h;
        split.processSample (in[i], l, m, h);
        out[i] = l + m + h;
    }

    const std::size_t settle = in.size() / 2;
    return rms (out.data(), settle, out.size()) / rms (in.data(), settle, in.size());
}

RTX_TEST (three_band_splitter_sums_flat)
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (double f : { 30.0, 100.0, 250.0, 600.0, 1000.0, 2500.0, 5000.0, 10000.0, 16000.0 })
            RTX_CHECK_NEAR (toDb (splitterGainAt (f, fs, 250.0, 2500.0)), 0.0, 0.01);
}

RTX_TEST (three_band_splitter_flat_with_close_crossovers)
{
    for (double f : { 50.0, 400.0, 800.0, 3000.0 })
        RTX_CHECK_NEAR (toDb (splitterGainAt (f, 48000.0, 500.0, 700.0)), 0.0, 0.01);
}

RTX_TEST (linkwitz_riley_bands_are_minus_6db_at_crossover)
{
    const double fs = 48000.0, fc = 1000.0;
    dsp::LinkwitzRiley4 lr;
    lr.prepare (fs, fc);

    const auto in = sine (fc, fs, 48000);
    std::vector<float> low (in.size()), high (in.size());
    for (std::size_t i = 0; i < in.size(); ++i)
        lr.processSample (in[i], low[i], high[i]);

    const double ref = rms (in.data(), 24000, in.size());
    RTX_CHECK_NEAR (toDb (rms (low.data(), 24000, low.size()) / ref), -6.02, 0.05);
    RTX_CHECK_NEAR (toDb (rms (high.data(), 24000, high.size()) / ref), -6.02, 0.05);
}

// ---------------------------------------------------------------- Delay line

RTX_TEST (delay_line_integer_and_fractional_reads)
{
    dsp::DelayLine d;
    d.prepare (1000);
    RTX_CHECK (d.getMaxDelay() >= 1000);

    for (int i = 0; i < 2000; ++i)
        d.push (static_cast<float> (i));

    // last pushed value is 1999; delay 1 == 1999, delay 10 == 1990
    RTX_CHECK (d.read (1.0) == 1999.0f);
    RTX_CHECK (d.read (10.0) == 1990.0f);
    RTX_CHECK_NEAR (d.read (10.25), 1989.75, 1.0e-3);
    RTX_CHECK (d.read (1000.0) == 1000.0f);
}

// ---------------------------------------------------------------- Clock

RTX_TEST (clock_beat_math)
{
    dsp::Clock c;
    c.prepare (48000.0);
    c.setBpm (120.0);
    RTX_CHECK_NEAR (c.samplesPerBeat(), 24000.0, 1.0e-9);
    RTX_CHECK_NEAR (c.samplesFor (dsp::BeatDivision::Sixteenth), 1500.0, 1.0e-9);
    RTX_CHECK_NEAR (c.samplesFor (dsp::BeatDivision::Sixteen), 384000.0, 1.0e-6);

    c.advance (36000);
    RTX_CHECK_NEAR (c.getBeatPosition(), 1.5, 1.0e-12);
    RTX_CHECK_NEAR (c.getBeatPhase(), 0.5, 1.0e-12);
}

RTX_TEST (clock_bpm_rounding_and_range)
{
    dsp::Clock c;
    c.prepare (44100.0);
    c.setBpm (127.96);
    RTX_CHECK_NEAR (c.getBpm(), 128.0, 1.0e-9);
    c.setBpm (40.0);
    RTX_CHECK (c.getBpm() == dsp::Clock::kMinBpm);
    c.setBpm (300.0);
    RTX_CHECK (c.getBpm() == dsp::Clock::kMaxBpm);
}

RTX_TEST (clock_tap_tempo)
{
    dsp::Clock c;
    c.prepare (48000.0);

    // Taps every 0.5 s (120 BPM), landing at different offsets inside 512-sample blocks.
    const int block = 512;
    long long sample = 0;
    long long nextTap = 100;
    int taps = 0;
    while (taps < 6)
    {
        if (nextTap < sample + block)
        {
            c.tap (static_cast<int> (nextTap - sample));
            ++taps;
            nextTap += 24000;
        }
        c.advance (block);
        sample += block;
    }
    RTX_CHECK_NEAR (c.getBpm(), 120.0, 1.0e-9);

    // A long gap starts a fresh sequence; a single tap afterwards keeps the BPM.
    c.advance (48000 * 3);
    c.tap (0);
    RTX_CHECK_NEAR (c.getBpm(), 120.0, 1.0e-9);

    // New tempo: 0.4 s intervals == 150 BPM
    for (int i = 0; i < 4; ++i)
    {
        c.advance (19200);
        c.tap (0);
    }
    RTX_CHECK_NEAR (c.getBpm(), 150.0, 1.0e-9);
}

// ---------------------------------------------------------------- Limiter

RTX_TEST (limiter_is_transparent_below_threshold)
{
    dsp::SoftLimiter lim;
    lim.prepare (48000.0);

    auto l = sine (440.0, 48000.0, 4800, 0.5f);
    auto r = l;
    const auto ref = l;
    float* ch[] = { l.data(), r.data() };
    lim.process (ch, 2, static_cast<int> (l.size()));

    bool identical = true;
    for (std::size_t i = 0; i < ref.size(); ++i)
        identical = identical && l[i] == ref[i] && r[i] == ref[i];
    RTX_CHECK (identical);
}

RTX_TEST (limiter_never_exceeds_ceiling)
{
    dsp::SoftLimiter lim;
    lim.prepare (48000.0, -0.3f);

    auto l = noise (48000, 1u, 4.0f);
    auto r = noise (48000, 2u, 4.0f);
    float* ch[] = { l.data(), r.data() };
    lim.process (ch, 2, static_cast<int> (l.size()));

    float peak = 0.0f;
    bool finite = true;
    for (std::size_t i = 0; i < l.size(); ++i)
    {
        peak = std::fmax (peak, std::fmax (std::fabs (l[i]), std::fabs (r[i])));
        finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]);
    }
    RTX_CHECK (finite);
    RTX_CHECK (peak <= lim.getCeiling());
}
