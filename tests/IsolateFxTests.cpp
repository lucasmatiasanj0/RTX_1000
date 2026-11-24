#include "TestHarness.h"
#include "TestSignals.h"

#include "../src/engine/Engine.h"
#include "../src/fx/IsolateFx.h"

#include <cstring>

using namespace rtx;
using namespace rtx::test;
using Iso = fx::IsolateFx;

namespace
{
constexpr double kFs = 48000.0;
constexpr int kBlock = 64;

struct Rig
{
    Engine engine;
    Iso* iso = nullptr;

    Rig()
    {
        auto s = std::make_unique<Iso>();
        iso = s.get();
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

/** Level change in dB of a steady tone after processing (second half only). */
double toneGainDb (double freq, const std::function<void (Iso&)>& setup)
{
    Rig rig;
    setup (*rig.iso);
    auto l = sine (freq, kFs, 48000, 0.25f), r = l;
    const auto ref = l;
    rig.run (l, r);
    return toDb (rms (l.data(), 24000, l.size()) / rms (ref.data(), 24000, ref.size()));
}

bool identical (const std::vector<float>& a, const std::vector<float>& b, std::size_t from = 0)
{
    return std::memcmp (a.data() + from, b.data() + from, (a.size() - from) * sizeof (float)) == 0;
}
} // namespace

RTX_TEST (isolate_neutral_is_bit_identical)
{
    Rig rig;
    rig.iso->setAmount (0.8f); // effect amount set, but no band selected: still neutral
    rig.iso->setEffect (static_cast<int> (Iso::Effect::drive));
    auto l = noise (48000, 3u, 0.9f), r = noise (48000, 4u, 0.9f);
    const auto refL = l, refR = r;
    rig.run (l, r);
    RTX_CHECK (identical (l, refL) && identical (r, refR));
    RTX_CHECK (rig.iso->isNeutral());
}

RTX_TEST (isolate_disabled_is_bit_identical)
{
    Rig rig;
    rig.iso->setEnabled (false);
    rig.iso->setBandLevelDb (Iso::low, Iso::kKillDb);
    auto l = noise (24000, 5u, 0.9f), r = l;
    const auto ref = l;
    rig.run (l, r);
    RTX_CHECK (identical (l, ref));
}

RTX_TEST (isolate_bands_at_unity_but_engaged_sum_flat)
{
    // Select-only with Cut/Add at a tiny amount on one band forces the split path;
    // the split must sum flat everywhere else.
    for (double f : { 50.0, 1000.0, 8000.0 })
        RTX_CHECK_NEAR (toneGainDb (f, [] (Iso& i) { i.setBandLevelDb (Iso::mid, -0.001f); }), 0.0, 0.05);
}

RTX_TEST (isolate_band_kill_and_boost)
{
    auto killLow = [] (Iso& i) { i.setBandLevelDb (Iso::low, Iso::kKillDb); };
    RTX_CHECK (toneGainDb (50.0, killLow) < -40.0);
    RTX_CHECK_NEAR (toneGainDb (8000.0, killLow), 0.0, 0.5);

    auto killHigh = [] (Iso& i) { i.setBandLevelDb (Iso::high, Iso::kKillDb); };
    RTX_CHECK (toneGainDb (12000.0, killHigh) < -40.0);
    RTX_CHECK_NEAR (toneGainDb (60.0, killHigh), 0.0, 0.5);

    auto boostMid = [] (Iso& i) { i.setBandLevelDb (Iso::mid, 6.0f); };
    RTX_CHECK_NEAR (toneGainDb (800.0, boostMid), 6.0, 0.6);
}

RTX_TEST (isolate_cut_add_on_selected_bands_only)
{
    auto cutLow = [] (Iso& i) { i.setBandSelected (Iso::low, true); i.setAmount (-1.0f); };
    RTX_CHECK (toneGainDb (50.0, cutLow) < -40.0);
    RTX_CHECK_NEAR (toneGainDb (6000.0, cutLow), 0.0, 0.5);

    auto addHigh = [] (Iso& i) { i.setBandSelected (Iso::high, true); i.setAmount (1.0f); };
    RTX_CHECK_NEAR (toneGainDb (10000.0, addHigh), 6.0, 0.6);
}

RTX_TEST (isolate_trans_chops_on_the_beat_grid)
{
    // 1/4-beat chop at 120 BPM: period 6000 samples, open for the first 3000.
    Rig rig;
    rig.iso->setEffect (static_cast<int> (Iso::Effect::trans));
    rig.iso->setTransDivisionBeats (0.25);
    rig.iso->setBandSelected (Iso::mid, true);
    rig.iso->setAmount (1.0f);

    auto l = sine (1000.0, kFs, 48000, 0.5f), r = l;
    rig.run (l, r);

    for (std::size_t period = 2; period < 7; ++period)
    {
        const std::size_t start = period * 6000;
        const double open = rms (l.data(), start + 300, start + 2700);
        const double closed = rms (l.data(), start + 3300, start + 5700);
        // Limited by crossover leakage of 1 kHz into the unselected bands (~-32 dB).
        RTX_CHECK (toDb (closed / open) < -30.0);
    }
}

RTX_TEST (isolate_trans_negative_inverts_rhythm)
{
    Rig rig;
    rig.iso->setEffect (static_cast<int> (Iso::Effect::trans));
    rig.iso->setTransDivisionBeats (0.25);
    rig.iso->setBandSelected (Iso::mid, true);
    rig.iso->setAmount (-1.0f);

    auto l = sine (1000.0, kFs, 48000, 0.5f), r = l;
    rig.run (l, r);
    const std::size_t start = 3 * 6000;
    RTX_CHECK (rms (l.data(), start + 300, start + 2700) < 0.03 * rms (l.data(), start + 3300, start + 5700));
}

RTX_TEST (isolate_gate_closes_quiet_band)
{
    // Quiet low tone (-46 dBFS) under a gate threshold of ~-15 dB: silenced.
    auto gateLow = [] (Iso& i)
    {
        i.setEffect (static_cast<int> (Iso::Effect::gate));
        i.setBandSelected (Iso::low, true);
        i.setAmount (0.9f);
    };
    Rig rig;
    gateLow (*rig.iso);
    auto l = sine (60.0, kFs, 48000, 0.005f), r = l;
    rig.run (l, r);
    // Residual is crossover leakage of 60 Hz into the (ungated) mid band: > 30 dB down.
    RTX_CHECK (toDb (rms (l.data(), 24000, l.size()) / (0.005 / std::sqrt (2.0))) < -30.0);

    // A loud tone passes the same gate.
    RTX_CHECK_NEAR (toneGainDb (60.0, [&] (Iso& i) { gateLow (i); }), 0.0, 0.5);
}

RTX_TEST (isolate_drive_saturates_bounded)
{
    Rig rig;
    rig.iso->setEffect (static_cast<int> (Iso::Effect::drive));
    for (int b = 0; b < Iso::kNumBands; ++b)
        rig.iso->setBandSelected (b, true);
    rig.iso->setAmount (1.0f);

    auto l = sine (200.0, kFs, 48000, 1.0f), r = l;
    rig.run (l, r);
    float peak = 0.0f;
    bool finite = true;
    for (float v : l) { peak = std::fmax (peak, std::fabs (v)); finite = finite && std::isfinite (v); }
    RTX_CHECK (finite);
    RTX_CHECK (peak < 1.5f);
    RTX_CHECK (peak > 0.2f);
}

RTX_TEST (isolate_kill_and_effect_switch_are_click_free)
{
    Rig rig;
    rig.iso->setBandSelected (Iso::low, true);
    auto l = sine (50.0, kFs, 48000, 0.5f), r = l;
    rig.run (l, r, [&] (std::size_t off)
    {
        if (off == 4800)  rig.iso->setBandLevelDb (Iso::low, Iso::kKillDb);   // kill
        if (off == 14400) rig.iso->setBandLevelDb (Iso::low, 0.0f);           // back
        if (off == 24000) rig.iso->setAmount (0.7f);                          // Cut/Add engaged
        if (off == 33600) rig.iso->setEffect (static_cast<int> (Iso::Effect::drive)); // switch
    });

    float maxStep = 0.0f;
    for (std::size_t i = 1; i < l.size(); ++i)
        maxStep = std::fmax (maxStep, std::fabs (l[i] - l[i - 1]));
    RTX_CHECK (maxStep < 0.03f); // a 50 Hz, 0.5 sine itself moves ~0.0033 per sample
}

RTX_TEST (isolate_returns_to_bit_identical)
{
    Rig rig;
    auto l = noise (48000, 8u, 0.5f), r = l;
    const auto ref = l;
    rig.run (l, r, [&] (std::size_t off) { rig.iso->setBandLevelDb (Iso::high, off < 9600 ? -12.0f : 0.0f); });
    RTX_CHECK (identical (l, ref, 9600 + 1024));
}
