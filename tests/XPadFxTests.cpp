#include "TestHarness.h"
#include "TestSignals.h"

#include "../src/engine/Engine.h"
#include "../src/fx/XPadFx.h"

#include <cstring>

using namespace rtx;
using namespace rtx::test;
using XPad = fx::XPadFx;

namespace
{
constexpr double kFs = 48000.0;
constexpr int kBlock = 64;
constexpr std::size_t kQuarter = 6000; // 1/4 beat at 120 BPM, 48 kHz

struct Rig
{
    Engine engine;
    XPad* xpad = nullptr;

    Rig()
    {
        auto s = std::make_unique<XPad>();
        xpad = s.get();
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
};

/** Sample indices where an impulse sample (value 1) landed. */
std::vector<std::size_t> hits (const std::vector<float>& x)
{
    std::vector<std::size_t> h;
    for (std::size_t i = 0; i < x.size(); ++i)
        if (x[i] > 0.5f)
            h.push_back (i);
    return h;
}

/** Rig with an impulse in the kick slot at unity level, so hits are exact single samples. */
void useImpulseKick (Rig& rig)
{
    rig.xpad->setSample (XPad::kick, { 1.0f, 0.0f, 0.0f });
    rig.xpad->setSoundLevel (XPad::kick, 1.0f);
    rig.xpad->setSoundFilter (XPad::kick, 1.0f);
    rig.xpad->setSource (XPad::kick);
}
} // namespace

RTX_TEST (xpad_idle_is_bit_identical)
{
    Rig rig;
    auto l = noise (48000, 1u, 0.9f), r = noise (48000, 2u, 0.9f);
    const auto refL = l, refR = r;
    rig.run (l, r);
    RTX_CHECK (std::memcmp (l.data(), refL.data(), l.size() * sizeof (float)) == 0);
    RTX_CHECK (std::memcmp (r.data(), refR.data(), r.size() * sizeof (float)) == 0);
}

RTX_TEST (xpad_builtin_sounds_are_sane)
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (int s = 0; s < XPad::kNumSounds; ++s)
        {
            const auto x = XPad::synthesise (s, fs);
            float peak = 0.0f;
            bool finite = true;
            for (float v : x) { peak = std::fmax (peak, std::fabs (v)); finite = finite && std::isfinite (v); }
            RTX_CHECK (x.size() > static_cast<std::size_t> (fs * 0.1));
            RTX_CHECK (finite);
            RTX_CHECK (peak > 0.5f && peak <= 1.0f);
            RTX_CHECK (std::fabs (x.back()) < 1.0e-3f); // ends without a click
        }
}

RTX_TEST (xpad_quantized_roll_lands_on_the_grid)
{
    Rig rig;
    useImpulseKick (rig);
    std::vector<float> l (48000, 0.0f), r = l;
    // Press at sample 1024 (between grid lines), hold the 1/4 division.
    rig.run (l, r, [&] (std::size_t off) { rig.xpad->touch (off >= 1024 && off < 29000 ? 2 : -1); });

    const auto h = hits (l);
    RTX_CHECK (h.size() == 4); // 6000, 12000, 18000, 24000 (30000 is after release)
    for (std::size_t k = 0; k < h.size(); ++k)
        RTX_CHECK (h[k] == kQuarter * (k + 1));
}

RTX_TEST (xpad_late_press_snaps_back_to_the_line)
{
    // A press just after a grid line (within 0.02 beat) fires immediately.
    Rig rig;
    useImpulseKick (rig);
    std::vector<float> l (24000, 0.0f), r = l;
    rig.run (l, r, [&] (std::size_t off) { rig.xpad->touch (off >= 6016 && off < 13000 ? 2 : -1); });
    const auto h = hits (l);
    RTX_CHECK (h.size() == 2);
    if (h.size() == 2)
    {
        RTX_CHECK (h[0] == 6016);
        RTX_CHECK (h[1] == 12000);
    }
}

RTX_TEST (xpad_unquantized_roll_starts_at_touch)
{
    Rig rig;
    useImpulseKick (rig);
    rig.xpad->setQuantize (false);
    std::vector<float> l (24000, 0.0f), r = l;
    rig.run (l, r, [&] (std::size_t off) { rig.xpad->touch (off >= 1024 && off < 14000 ? 2 : -1); });
    const auto h = hits (l);
    RTX_CHECK (h.size() == 3);
    if (h.size() == 3)
    {
        RTX_CHECK (h[0] == 1024);
        RTX_CHECK (h[1] == 1024 + kQuarter);
        RTX_CHECK (h[2] == 1024 + 2 * kQuarter);
    }
}

RTX_TEST (xpad_speed_change_while_held)
{
    Rig rig;
    useImpulseKick (rig);
    std::vector<float> l (36000, 0.0f), r = l;
    // 1/4 until just after 12000, then 1/8 (3000 samples) to the end.
    rig.run (l, r, [&] (std::size_t off) { rig.xpad->touch (off < 12032 ? 2 : 3); });
    const auto h = hits (l);
    // 0, 6000, 12000 at 1/4, then 15000, 18000, ... 33000 at 1/8
    std::vector<std::size_t> expected { 0, 6000, 12000 };
    for (std::size_t t = 15000; t < 36000; t += 3000)
        expected.push_back (t);
    RTX_CHECK (h == expected);
}

RTX_TEST (xpad_external_clock_jump_does_not_burst)
{
    // Rolling 1/16 while the external clock (Link) jumps 10 beats ahead, then 3 back.
    Rig rig;
    useImpulseKick (rig);
    std::vector<float> l (48000, 0.0f), r = l;
    double beat = 0.0;
    rig.run (l, r, [&] (std::size_t off)
    {
        rig.xpad->touch (4);
        if (off == 12032) beat += 10.0;
        if (off == 24000) beat -= 3.0;
        rig.engine.syncClock (120.0, beat);
        beat += static_cast<double> (kBlock) / 24000.0;
    });

    // 1/16 beat = 1500 samples: never two hits closer than that.
    const auto h = hits (l);
    bool spaced = h.size() > 20;
    for (std::size_t k = 1; k < h.size(); ++k)
        spaced = spaced && h[k] - h[k - 1] >= 1400;
    RTX_CHECK (spaced);
}

RTX_TEST (xpad_follows_external_clock_grid)
{
    // Link says beat 0.3 at sample 0: 1/4 hits must land where the beat crosses 0.5, 0.75, ...
    Rig rig;
    useImpulseKick (rig);
    std::vector<float> l (24000, 0.0f), r = l;
    double beat = 0.3;
    rig.run (l, r, [&] (std::size_t)
    {
        rig.xpad->touch (2);
        rig.engine.syncClock (120.0, beat);
        beat += static_cast<double> (kBlock) / 24000.0;
    });
    const auto h = hits (l);
    RTX_CHECK (! h.empty());
    if (! h.empty())
        RTX_CHECK (h[0] == 4800); // (0.5 - 0.3) beats * 24000 samples per beat
}

RTX_TEST (xpad_pitch_changes_playback_speed)
{
    Rig rig;
    std::vector<float> ramp (1000);
    for (std::size_t i = 0; i < ramp.size(); ++i)
        ramp[i] = 0.5f * static_cast<float> (i) / 1000.0f;
    rig.xpad->setSample (XPad::snare, ramp);
    rig.xpad->setSoundLevel (XPad::snare, 1.0f);
    rig.xpad->setSoundPitch (XPad::snare, 12.0f);
    rig.xpad->setSource (XPad::snare);

    std::vector<float> l (2000, 0.0f), r = l;
    rig.run (l, r, [&] (std::size_t off) { rig.xpad->touch (off == 0 ? 0 : -1); });

    // An octave up plays the 1000-sample ramp in 500 samples.
    std::size_t last = 0;
    for (std::size_t i = 0; i < l.size(); ++i)
        if (std::fabs (l[i]) > 1.0e-6f) last = i;
    RTX_CHECK (last >= 495 && last <= 500);
}

RTX_TEST (xpad_release_stops_new_hits_but_lets_sound_ring)
{
    Rig rig;
    rig.xpad->setSource (XPad::kick);
    std::vector<float> l (48000, 0.0f), r = l;
    rig.run (l, r, [&] (std::size_t off) { rig.xpad->touch (off < 64 ? 0 : -1); });
    // One kick at 0; it rings for its natural length, then silence and no further hits.
    RTX_CHECK (rms (l.data(), 0, 4800) > 0.05);
    RTX_CHECK (rms (l.data(), 24000, 48000) == 0.0);
}

RTX_TEST (xpad_beat_repeat_loops_the_captured_slice)
{
    Rig rig;
    rig.xpad->setSource (XPad::beatRepeat);
    auto l = noise (48000, 7u, 0.5f), r = noise (48000, 8u, 0.5f);
    const auto in = l;
    // Hold 1/4 from sample 1024: capture starts at 6000 and loops [6000, 12000).
    rig.run (l, r, [&] (std::size_t off) { rig.xpad->touch (off >= 1024 && off < 40000 ? 2 : -1); });

    // Live until the slice is captured.
    RTX_CHECK (std::memcmp (l.data(), in.data(), 12000 * sizeof (float)) == 0);

    // Later loops replay the slice exactly (outside the short wrap cross-fade).
    bool loops = true;
    for (std::size_t t = 12000; t < 36000; ++t)
    {
        const auto pos = (t - 12000) % kQuarter;
        if (pos < 200) continue; // wrap cross-fade region
        loops = loops && l[t] == in[6000 + pos];
    }
    RTX_CHECK (loops);

    // After release (and a 5 ms fade) the music is live again.
    const std::size_t back = 40000 + 64 + 300;
    RTX_CHECK (std::memcmp (l.data() + back, in.data() + back, (l.size() - back) * sizeof (float)) == 0);
}

RTX_TEST (xpad_beat_repeat_is_click_free)
{
    Rig rig;
    rig.xpad->setSource (XPad::beatRepeat);
    auto l = sine (55.0, kFs, 48000, 0.5f), r = l;
    rig.run (l, r, [&] (std::size_t off) { rig.xpad->touch (off >= 1024 && off < 30000 ? 3 : -1); });

    float maxStep = 0.0f;
    for (std::size_t i = 1; i < l.size(); ++i)
        maxStep = std::fmax (maxStep, std::fabs (l[i] - l[i - 1]));
    RTX_CHECK (maxStep < 0.03f); // the 55 Hz sine itself moves ~0.0036 per sample
}

RTX_TEST (xpad_disabled_ignores_the_strip)
{
    Rig rig;
    rig.xpad->setEnabled (false);
    rig.xpad->touch (2);
    auto l = noise (12000, 4u, 0.5f), r = l;
    const auto ref = l;
    rig.run (l, r);
    RTX_CHECK (std::memcmp (l.data(), ref.data(), l.size() * sizeof (float)) == 0);
}
