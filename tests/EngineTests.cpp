#include "TestHarness.h"
#include "TestSignals.h"

#include "../src/engine/Engine.h"

#include <cstring>

using namespace rtx;
using namespace rtx::test;

namespace
{

/** Test section: fixed gain, so engaging/bypassing produces an audible change. */
class GainSection final : public FxSection
{
public:
    explicit GainSection (float g) : gain (g) {}
    void prepare (double, int, int) override {}
    void reset() noexcept override {}
    void process (float* const* ch, int numCh, int n, const dsp::Clock&) noexcept override
    {
        for (int c = 0; c < numCh; ++c)
            for (int i = 0; i < n; ++i)
                ch[c][i] *= gain;
    }

private:
    float gain;
};

struct Stereo
{
    std::vector<float> l, r;
    float* ptr[2] {};

    explicit Stereo (int n) : l (noise (n, 11u, 0.9f)), r (noise (n, 22u, 0.9f)) { ptr[0] = l.data(); ptr[1] = r.data(); }
    Stereo (const Stereo& o) : l (o.l), r (o.r) { ptr[0] = l.data(); ptr[1] = r.data(); }

    bool identicalTo (const Stereo& o) const
    {
        return std::memcmp (l.data(), o.l.data(), l.size() * sizeof (float)) == 0
            && std::memcmp (r.data(), o.r.data(), r.size() * sizeof (float)) == 0;
    }
};

void runBlocks (Engine& e, Stereo& s, int block)
{
    const int total = static_cast<int> (s.l.size());
    for (int off = 0; off < total; off += block)
    {
        float* ch[] = { s.l.data() + off, s.r.data() + off };
        e.process (ch, 2, std::min (block, total - off));
    }
}

} // namespace

RTX_TEST (engine_bypass_is_bit_identical)
{
    Engine e;
    e.addSection (std::make_unique<GainSection> (0.25f));
    e.prepare (48000.0, 64, 2);
    e.setBypassed (true);
    e.reset(); // jump straight to bypassed

    Stereo in (48000 * 2);
    Stereo out (in);
    runBlocks (e, out, 64);

    RTX_CHECK (e.isFullyBypassed());
    RTX_CHECK (out.identicalTo (in));
}

RTX_TEST (engine_with_no_active_effects_nulls)
{
    // FX on, nothing in the chain, limiter off: output must equal input exactly at any mix.
    for (float mix : { 0.0f, 0.37f, 1.0f })
    {
        Engine e;
        e.prepare (44100.0, 128, 2);
        e.setLimiterEnabled (false);
        e.setMix (mix);

        Stereo in (44100);
        Stereo out (in);
        runBlocks (e, out, 128);
        RTX_CHECK (out.identicalTo (in));
    }
}

RTX_TEST (engine_bypass_toggle_is_click_free)
{
    Engine e;
    e.addSection (std::make_unique<GainSection> (-1.0f)); // polarity flip: worst case for clicks
    e.prepare (48000.0, 64, 2);
    e.setLimiterEnabled (false);

    // DC input makes any discontinuity obvious.
    const int n = 48000;
    std::vector<float> l (n, 0.5f), r (n, 0.5f);

    int processed = 0;
    auto run = [&] (int samples)
    {
        for (int end = processed + samples; processed < end; processed += 64)
        {
            float* ch[] = { l.data() + processed, r.data() + processed };
            e.process (ch, 2, 64);
        }
    };

    run (4800);
    e.setBypassed (true);
    run (9600);
    e.setBypassed (false);
    run (n - processed);

    // 10 ms ramp from -0.5 to +0.5 over 480 samples: max step ~ 1/480.
    float maxStep = 0.0f;
    for (int i = 1; i < n; ++i)
        maxStep = std::fmax (maxStep, std::fabs (l[static_cast<std::size_t> (i)] - l[static_cast<std::size_t> (i - 1)]));
    RTX_CHECK (maxStep < 0.003f);

    RTX_CHECK (l[4799] == -0.5f);
    RTX_CHECK (l[4800 + 4000] == 0.5f); // fully bypassed mid-way
    RTX_CHECK (l[n - 1] == -0.5f);
}

RTX_TEST (engine_handles_blocks_larger_than_prepared)
{
    Engine e;
    e.addSection (std::make_unique<GainSection> (0.5f));
    e.prepare (48000.0, 64, 2);
    e.setLimiterEnabled (false);

    Stereo in (4096);
    Stereo out (in);
    e.process (out.ptr, 2, 4096);

    bool ok = true;
    for (std::size_t i = 0; i < in.l.size(); ++i)
        ok = ok && out.l[i] == in.l[i] * 0.5f && out.r[i] == in.r[i] * 0.5f;
    RTX_CHECK (ok);
}

RTX_TEST (engine_output_is_finite_and_limited)
{
    Engine e;
    e.addSection (std::make_unique<GainSection> (8.0f));
    e.prepare (48000.0, 128, 2);

    Stereo s (48000);
    runBlocks (e, s, 128);

    bool finite = true;
    float peak = 0.0f;
    for (std::size_t i = 0; i < s.l.size(); ++i)
    {
        finite = finite && std::isfinite (s.l[i]) && std::isfinite (s.r[i]);
        peak = std::fmax (peak, std::fmax (std::fabs (s.l[i]), std::fabs (s.r[i])));
    }
    RTX_CHECK (finite);
    RTX_CHECK (peak <= 1.0f);
}

RTX_TEST (engine_tap_requests_reach_clock)
{
    Engine e;
    e.prepare (48000.0, 480, 2);
    std::vector<float> l (480), r (480);
    float* ch[] = { l.data(), r.data() };

    // Tap every 50 blocks of 480 samples == 0.5 s == 120 BPM.
    for (int b = 0; b < 300; ++b)
    {
        if (b % 50 == 0)
            e.requestTap();
        e.process (ch, 2, 480);
    }
    RTX_CHECK_NEAR (e.getDisplayedBpm(), 120.0, 1.0e-9);
}
