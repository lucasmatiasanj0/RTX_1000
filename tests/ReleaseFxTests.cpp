#include "TestHarness.h"
#include "TestSignals.h"

#include "../src/engine/Engine.h"
#include "../src/fx/ReleaseFx.h"

#include <cstring>

using namespace rtx;
using namespace rtx::test;
using Release = fx::ReleaseFx;

namespace
{
constexpr double kFs = 48000.0;
constexpr int kBlock = 64;
constexpr std::size_t kBeat = 24000; // 120 BPM at 48 kHz

struct Rig
{
    Engine engine;
    Release* rel = nullptr;

    Rig()
    {
        auto s = std::make_unique<Release>();
        rel = s.get();
        engine.addSection (std::move (s));
        engine.prepare (kFs, kBlock, 2);
        engine.setLimiterEnabled (false);
        engine.setBpm (120.0);
    }

    template <typename Fn>
    void run (std::vector<float>& l, std::vector<float>& r, Fn&& beforeBlock)
    {
        for (std::size_t off = 0; off < l.size(); off += kBlock)
        {
            beforeBlock (off);
            float* ch[] = { l.data() + off, r.data() + off };
            engine.process (ch, 2, static_cast<int> (std::min<std::size_t> (kBlock, l.size() - off)));
        }
    }
    void run (std::vector<float>& l, std::vector<float>& r) { run (l, r, [] (std::size_t) {}); }

    /** Run with a release triggered at the block starting at `at`. */
    void runWithRelease (std::vector<float>& l, std::vector<float>& r, std::size_t at)
    {
        run (l, r, [&] (std::size_t off) { if (off == at) rel->trigger(); });
    }
};

bool identicalFrom (const std::vector<float>& a, const std::vector<float>& b, std::size_t from, std::size_t to)
{
    return std::memcmp (a.data() + from, b.data() + from, (to - from) * sizeof (float)) == 0;
}

/** Positive-going zero crossings in [from, to). */
int crossings (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    int n = 0;
    for (std::size_t i = from + 1; i < to; ++i)
        if (x[i - 1] <= 0.0f && x[i] > 0.0f)
            ++n;
    return n;
}
} // namespace

RTX_TEST (release_idle_is_bit_identical)
{
    Rig rig;
    auto l = noise (48000, 1u, 0.9f), r = noise (48000, 2u, 0.9f);
    const auto refL = l, refR = r;
    rig.run (l, r);
    RTX_CHECK (identicalFrom (l, refL, 0, l.size()) && identicalFrom (r, refR, 0, r.size()));
}

RTX_TEST (release_fx_off_leaves_audio_untouched)
{
    Rig rig;
    rig.rel->setEffect (Release::fxOff);
    auto l = noise (48000, 3u, 0.9f), r = l;
    const auto ref = l;
    rig.runWithRelease (l, r, 6400);
    RTX_CHECK (identicalFrom (l, ref, 0, l.size()));
}

RTX_TEST (release_vinyl_brake_slows_stops_and_returns)
{
    Rig rig;
    rig.rel->setEffect (Release::vinylBrake);
    rig.rel->setLengthBeats (2.0); // 48000 samples
    auto l = sine (1000.0, kFs, 4 * 48000, 0.5f), r = l;
    const auto ref = l;
    const std::size_t at = 9600; // block-aligned
    rig.runWithRelease (l, r, at);

    RTX_CHECK (identicalFrom (l, ref, 0, at)); // untouched before

    // Speed falls: the pitch in the third quarter is well below the first quarter.
    const std::size_t q = 12000;
    const int early = crossings (l, at, at + q);
    const int late = crossings (l, at + 2 * q, at + 3 * q);
    RTX_CHECK (early > 100);
    RTX_CHECK (late < early * 0.6);

    // Faded to (nearly) nothing at the very end of the brake.
    RTX_CHECK (rms (l.data(), at + 47800, at + 48000) < 0.01);

    // Music back, untouched, after the 10 ms return fade.
    const std::size_t back = at + 48000 + 480 + 64;
    RTX_CHECK (identicalFrom (l, ref, back, l.size()));
    RTX_CHECK (! rig.rel->isActive());
}

RTX_TEST (release_echo_cuts_dry_and_repeats_what_just_played)
{
    Rig rig;
    rig.rel->setEffect (Release::echo);
    rig.rel->setLengthBeats (4.0);

    // An impulse before the release; loud noise after it, which must not come through.
    std::vector<float> l (5 * kBeat, 0.0f), r = l;
    l[1000] = r[1000] = 1.0f;
    const std::size_t at = 6400;
    for (std::size_t i = at; i < l.size(); ++i)
        l[i] = r[i] = (i % 2 == 0) ? 0.8f : -0.8f;
    rig.runWithRelease (l, r, at);

    // The impulse's echoes land every half beat (12000) after it.
    RTX_CHECK (std::fabs (l[1000 + 12000]) > 0.3f);
    RTX_CHECK (std::fabs (l[1000 + 24000]) > 0.1f);
    RTX_CHECK (std::fabs (l[1000 + 24000]) < std::fabs (l[1000 + 12000]));

    // Between echoes the loud live input is gone (dry cut after the 10 ms fade).
    // The cut itself fades over 10 ms, so that sliver of live audio is echoed once
    // half a beat later (at + 12000 .. + 480); skip it.
    RTX_CHECK (rms (l.data(), at + 600, 12900) < 1.0e-3);
    RTX_CHECK (rms (l.data(), 13100, at + 12000) < 1.0e-3);
    RTX_CHECK (rms (l.data(), at + 12000 + 600, 24900) < 1.0e-3);
}

RTX_TEST (release_back_spin_reverses_and_returns)
{
    Rig rig;
    rig.rel->setEffect (Release::backSpin);
    rig.rel->setLengthBeats (2.0);

    // A rising ramp makes direction visible: forward playback rises, reverse falls.
    std::vector<float> l (4 * 48000), r;
    for (std::size_t i = 0; i < l.size(); ++i)
        l[i] = static_cast<float> (i % 48000) / 48000.0f * 0.5f;
    r = l;
    const auto ref = l;
    const std::size_t at = 32000;
    rig.runWithRelease (l, r, at);

    // Well into the spin (playing backwards) the output falls sample to sample.
    int falling = 0, rising = 0;
    for (std::size_t i = at + 6000; i < at + 16000; ++i)
    {
        if (l[i] < l[i - 1]) ++falling;
        if (l[i] > l[i - 1]) ++rising;
    }
    RTX_CHECK (falling > 5 * rising);

    bool finite = true;
    for (float v : l)
        finite = finite && std::isfinite (v);
    RTX_CHECK (finite);

    const std::size_t back = at + 48000 + 480 + 64;
    RTX_CHECK (identicalFrom (l, ref, back, l.size()));
}

RTX_TEST (release_start_and_return_are_click_free)
{
    for (int effect : { Release::vinylBrake, Release::echo, Release::backSpin })
    {
        Rig rig;
        rig.rel->setEffect (effect);
        rig.rel->setLengthBeats (1.0);
        auto l = sine (55.0, kFs, 3 * 48000, 0.5f), r = l;
        rig.runWithRelease (l, r, 9600);

        float maxStep = 0.0f;
        for (std::size_t i = 1; i < l.size(); ++i)
            maxStep = std::fmax (maxStep, std::fabs (l[i] - l[i - 1]));
        if (maxStep >= 0.05f)
            std::printf ("    effect %d: max step %.4f\n", effect, maxStep);
        RTX_CHECK (maxStep < 0.05f); // the 55 Hz sine itself moves ~0.0036 per sample
    }
}

RTX_TEST (release_retrigger_restarts)
{
    Rig rig;
    rig.rel->setEffect (Release::vinylBrake);
    rig.rel->setLengthBeats (1.0);
    auto l = sine (440.0, kFs, 3 * 48000, 0.5f), r = l;
    const auto ref = l;
    // Second press half-way through the first brake: the brake runs a full beat from there.
    rig.run (l, r, [&] (std::size_t off) { if (off == 6400 || off == 6400 + 12032) rig.rel->trigger(); });
    const std::size_t secondEnd = 6400 + 12032 + kBeat;
    RTX_CHECK (rms (l.data(), secondEnd - 100, secondEnd) < 0.02);
    RTX_CHECK (identicalFrom (l, ref, secondEnd + 480 + 64, l.size()));
}
