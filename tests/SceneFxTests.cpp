#include "TestHarness.h"
#include "TestSignals.h"

#include "../src/engine/Engine.h"
#include "../src/fx/SceneFx.h"

#include <cstring>

using namespace rtx;
using namespace rtx::test;

namespace
{
constexpr double kFs = 48000.0;
constexpr int kBlock = 64;

struct Rig
{
    Engine engine;
    fx::SceneFx* scene = nullptr;

    Rig()
    {
        auto s = std::make_unique<fx::SceneFx>();
        scene = s.get();
        engine.addSection (std::move (s));
        engine.prepare (kFs, kBlock, 2);
        engine.setLimiterEnabled (false); // measure the effect itself
        engine.setBpm (120.0);
    }

    /** Run stereo buffers through in blocks; `beforeBlock(sampleIndex)` may change settings. */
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
};

bool allFinite (const std::vector<float>& x)
{
    for (float v : x)
        if (! std::isfinite (v) || ! isNormalOrZero (v))
            return false;
    return true;
}

float peak (const std::vector<float>& x, std::size_t from = 0)
{
    float p = 0.0f;
    for (std::size_t i = from; i < x.size(); ++i)
        p = std::fmax (p, std::fabs (x[i]));
    return p;
}

/** Engage one effect at `depth` and return the stereo result for `in`. */
std::pair<std::vector<float>, std::vector<float>> render (bool buildSide, int effect, float depth,
                                                          const std::vector<float>& inL, const std::vector<float>& inR)
{
    Rig rig;
    if (buildSide) rig.scene->setBuildUpEffect (effect);
    else           rig.scene->setBreakDownEffect (effect);
    rig.scene->setDepth (buildSide ? depth : -depth);

    auto l = inL, r = inR;
    rig.run (l, r);
    return { l, r };
}
} // namespace

RTX_TEST (scene_centre_is_bit_identical)
{
    Rig rig;
    auto l = noise (48000, 5u, 0.8f), r = noise (48000, 6u, 0.8f);
    const auto refL = l, refR = r;

    // Wiggle effect selections while at centre: still untouched.
    rig.run (l, r, [&] (std::size_t off) { rig.scene->setBuildUpEffect (static_cast<int> (off / 640) % 5); });

    RTX_CHECK (std::memcmp (l.data(), refL.data(), l.size() * sizeof (float)) == 0);
    RTX_CHECK (std::memcmp (r.data(), refR.data(), r.size() * sizeof (float)) == 0);
}

RTX_TEST (scene_returns_to_bit_identical_after_use)
{
    Rig rig;
    rig.scene->setBreakDownEffect (4); // reverb down: long tails
    auto l = noise (96000, 1u, 0.5f), r = noise (96000, 2u, 0.5f);
    const auto refL = l;

    rig.run (l, r, [&] (std::size_t off) { rig.scene->setDepth (off < 48000 ? -1.0f : 0.0f); });

    // After the 10 ms return ramp everything is untouched again.
    const std::size_t from = 48000 + 2 * 480;
    RTX_CHECK (std::memcmp (l.data() + from, refL.data() + from, (l.size() - from) * sizeof (float)) == 0);
}

RTX_TEST (scene_every_effect_is_finite_bounded_and_audible)
{
    const auto inL = sine (220.0, kFs, 96000, 0.5f);
    const auto inR = sine (330.0, kFs, 96000, 0.5f);

    for (bool build : { true, false })
        for (int fx = 0; fx < fx::SceneFx::kNumEffects; ++fx)
        {
            const auto [l, r] = render (build, fx, 1.0f, inL, inR);
            const char* name = build ? fx::SceneFx::buildUpNames[static_cast<std::size_t> (fx)]
                                     : fx::SceneFx::breakDownNames[static_cast<std::size_t> (fx)];

            double diff = 0.0;
            for (std::size_t i = 0; i < l.size(); ++i)
                diff += std::fabs (l[i] - inL[i]);

            const bool ok = allFinite (l) && allFinite (r) && peak (l) < 6.0f && peak (r) < 6.0f && diff / l.size() > 0.01;
            if (! ok)
                std::printf ("    effect '%s': peak %.2f, mean diff %.4f\n", name, peak (l), diff / l.size());
            RTX_CHECK (ok);
        }
}

RTX_TEST (scene_engaging_any_effect_is_click_free)
{
    // A slow sine moves at most ~0.002 per sample. Turning the knob from centre to
    // full in one go must not produce a jump far bigger than the signal itself.
    const auto inL = sine (50.0, kFs, 24000, 0.5f);
    for (bool build : { true, false })
        for (int fx = 0; fx < fx::SceneFx::kNumEffects; ++fx)
        {
            if (build && fx == 2) continue; // Noise is meant to add broadband jumps

            Rig rig;
            if (build) rig.scene->setBuildUpEffect (fx); else rig.scene->setBreakDownEffect (fx);
            auto l = inL, r = inL;
            rig.run (l, r, [&] (std::size_t off) { rig.scene->setDepth (off >= 4800 ? (build ? 1.0f : -1.0f) : 0.0f); });

            // Look only at the 10 ms engage ramp plus a little: later output is the effect itself.
            float maxStep = 0.0f;
            for (std::size_t i = 4800; i < 4800 + 720; ++i)
                maxStep = std::fmax (maxStep, std::fabs (l[i] - l[i - 1]));
            if (maxStep >= 0.05f)
                std::printf ("    %s effect %d: max step %.4f\n", build ? "build" : "break", fx, maxStep);
            RTX_CHECK (maxStep < 0.05f);
        }
}

RTX_TEST (scene_echo_repeats_on_the_beat)
{
    // Echo at full depth uses a 1/4 beat delay: 6000 samples at 120 BPM / 48 kHz.
    std::vector<float> l (48000, 0.0f), r (48000, 0.0f);
    l[24000] = r[24000] = 1.0f;
    const auto [outL, outR] = render (true, 1, 1.0f, l, r);

    std::size_t best = 0;
    float bestVal = 0.0f;
    for (std::size_t i = 24001; i < 24000 + 9000; ++i)
        if (std::fabs (outL[i]) > bestVal) { bestVal = std::fabs (outL[i]); best = i; }
    RTX_CHECK (best >= 24000 + 5999 && best <= 24000 + 6001);
    RTX_CHECK (bestVal > 0.3f);
}

RTX_TEST (scene_hpf_echo_removes_bass_and_lpf_echo_removes_treble)
{
    const auto bass = sine (60.0, kFs, 48000, 0.5f);
    const auto treble = sine (8000.0, kFs, 48000, 0.5f);

    // Measure only the dry/filtered path: compare against a no-echo region by using a
    // continuous tone and checking the level drop at full depth.
    const auto [hl, hr] = render (false, 0, 1.0f, bass, bass);
    const auto [ll, lr] = render (false, 1, 1.0f, treble, treble);

    RTX_CHECK (toDb (rms (hl.data(), 24000, hl.size()) / rms (bass.data(), 24000, bass.size())) < -20.0);
    RTX_CHECK (toDb (rms (ll.data(), 24000, ll.size()) / rms (treble.data(), 24000, treble.size())) < -20.0);
}

RTX_TEST (scene_reverb_down_replaces_dry_with_tail)
{
    // Full Reverb Down: the dry tone is gone, but the reverb keeps sounding after it stops.
    std::vector<float> l = sine (440.0, kFs, 96000, 0.5f), r = l;
    for (std::size_t i = 48000; i < l.size(); ++i) l[i] = r[i] = 0.0f;
    const auto [outL, outR] = render (false, 4, 1.0f, l, r);

    RTX_CHECK (rms (outL.data(), 48000 + 4800, 48000 + 9600) > 0.01);   // tail after input stops
    RTX_CHECK (rms (outL.data(), 90000, 96000) < rms (outL.data(), 48000 + 4800, 48000 + 9600)); // decaying
}

RTX_TEST (scene_auto_ramps_over_length_and_holds)
{
    Rig rig;
    rig.scene->setLengthBeats (4.0); // 4 beats at 120 BPM = 96000 samples
    rig.scene->requestAuto (fx::SceneFx::AutoRequest::build);

    std::vector<float> l (96000 * 2, 0.0f), r = l;
    float atHalf = 0.0f;
    rig.run (l, r, [&] (std::size_t off) { if (off == 48000) atHalf = rig.scene->getDisplayedDepth(); });

    RTX_CHECK_NEAR (atHalf, 0.5, 0.02);
    RTX_CHECK (rig.scene->getDisplayedDepth() == 1.0f);
    RTX_CHECK (rig.scene->getAutoDirection() == 1);

    // Cancel returns to the knob position (centre).
    rig.scene->requestAuto (fx::SceneFx::AutoRequest::cancel);
    std::vector<float> l2 (4800, 0.0f), r2 = l2;
    rig.run (l2, r2);
    RTX_CHECK (rig.scene->getDisplayedDepth() == 0.0f);
    RTX_CHECK (rig.scene->getAutoDirection() == 0);
}

RTX_TEST (scene_moving_knob_cancels_auto)
{
    Rig rig;
    rig.scene->setLengthBeats (1.0);
    rig.scene->requestAuto (fx::SceneFx::AutoRequest::breakDown);
    std::vector<float> l (9600, 0.0f), r = l;
    rig.run (l, r);
    RTX_CHECK (rig.scene->getAutoDirection() == -1);

    rig.scene->setDepth (0.3f);
    rig.run (l, r);
    RTX_CHECK (rig.scene->getAutoDirection() == 0);
    RTX_CHECK_NEAR (rig.scene->getDisplayedDepth(), 0.3, 1.0e-6);
}

RTX_TEST (scene_switching_effect_while_engaged_is_click_free)
{
    Rig rig;
    rig.scene->setBreakDownEffect (1); // LPF echo
    rig.scene->setDepth (-0.6f);
    auto l = sine (50.0, kFs, 48000, 0.5f), r = l;
    rig.run (l, r, [&] (std::size_t off) { if (off == 24000) rig.scene->setBreakDownEffect (0); }); // to HPF echo

    float maxStep = 0.0f;
    for (std::size_t i = 23900; i < 25500; ++i)
        maxStep = std::fmax (maxStep, std::fabs (l[i] - l[i - 1]));
    RTX_CHECK (maxStep < 0.05f);
}

RTX_TEST (scene_disabled_fades_out_to_bit_identical)
{
    Rig rig;
    rig.scene->setDepth (0.8f);
    auto l = noise (48000, 9u, 0.5f), r = l;
    const auto ref = l;
    rig.run (l, r, [&] (std::size_t off) { rig.scene->setEnabled (off < 9600); });
    const std::size_t from = 9600 + 1024;
    RTX_CHECK (std::memcmp (l.data() + from, ref.data() + from, (l.size() - from) * sizeof (float)) == 0);
}
