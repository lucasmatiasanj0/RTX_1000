#include "TestHarness.h"
#include "TestSignals.h"

#include "../src/dsp/BeatPhaseMeter.h"
#include "../src/engine/Engine.h"

using namespace rtx;
using namespace rtx::test;

namespace
{
constexpr double kFs = 48000.0;
constexpr double kSpb = 24000.0; // 120 BPM
constexpr int kBlock = 256;

/** Four-on-the-floor: a decaying 55 Hz kick at every beat + phase, over light noise. */
std::vector<float> kicks (double phaseBeats, int beats)
{
    auto x = noise (static_cast<int> (beats * kSpb), 99u, 0.02f);
    for (int k = 0; k < beats; ++k)
    {
        const double startD = (k + phaseBeats) * kSpb;
        if (startD < 0.0) continue;
        const auto start = static_cast<std::size_t> (startD);
        for (std::size_t i = 0; i < static_cast<std::size_t> (0.25 * kFs) && start + i < x.size(); ++i)
        {
            const double t = static_cast<double> (i) / kFs;
            x[start + i] += static_cast<float> (0.8 * std::sin (2.0 * std::numbers::pi * 55.0 * t) * std::exp (-t / 0.08));
        }
    }
    return x;
}

/** Run the meter alone over a signal, grid starting at beat 0. */
dsp::BeatPhaseMeter measure (const std::vector<float>& x)
{
    dsp::BeatPhaseMeter m;
    m.prepare (kFs);
    m.start();
    for (std::size_t off = 0; off < x.size() && m.getState() == dsp::BeatPhaseMeter::State::measuring; off += kBlock)
    {
        const int n = static_cast<int> (std::min<std::size_t> (kBlock, x.size() - off));
        m.process (x.data() + off, n, static_cast<double> (off) / kSpb, kSpb);
    }
    return m;
}
} // namespace

RTX_TEST (phase_meter_finds_kicks_after_the_grid)
{
    const auto m = measure (kicks (0.2, 30));
    RTX_CHECK (m.getState() == dsp::BeatPhaseMeter::State::done);
    RTX_CHECK_NEAR (m.getPhase(), 0.2, 0.01); // 0.01 beat = 5 ms at 120 BPM
    RTX_CHECK (m.getConfidence() > 0.95);
}

RTX_TEST (phase_meter_finds_kicks_before_the_grid)
{
    const auto m = measure (kicks (-0.1, 30));
    RTX_CHECK (m.getState() == dsp::BeatPhaseMeter::State::done);
    RTX_CHECK_NEAR (m.getPhase(), -0.1, 0.01);
}

RTX_TEST (phase_meter_gives_up_without_a_kick)
{
    const auto m = measure (noise (static_cast<int> (30 * kSpb), 5u, 0.3f));
    RTX_CHECK (m.getState() == dsp::BeatPhaseMeter::State::failed);
}

RTX_TEST (engine_auto_sync_lines_the_grid_up_with_the_kicks)
{
    // Manual clock (no Link): kicks sit 0.25 beat after our grid. Measure, correct, measure again.
    Engine e;
    e.prepare (kFs, kBlock, 2);
    e.setBpm (120.0);

    auto signal = kicks (0.25, 80);
    std::size_t pos = 0;
    auto runUntilMeasured = [&]
    {
        std::vector<float> l (kBlock), r (kBlock);
        while (pos + kBlock <= signal.size())
        {
            std::copy (signal.begin() + static_cast<long> (pos), signal.begin() + static_cast<long> (pos + kBlock), l.begin());
            r = l;
            float* ch[] = { l.data(), r.data() };
            e.process (ch, 2, kBlock);
            pos += kBlock;
            const auto s = e.getPhaseMeasureState();
            if (s == Engine::PhaseMeasure::done || s == Engine::PhaseMeasure::failed)
                return;
        }
    };

    e.requestPhaseMeasure();
    runUntilMeasured();
    RTX_CHECK (e.getPhaseMeasureState() == Engine::PhaseMeasure::done);
    RTX_CHECK_NEAR (e.getMeasuredPhase(), 0.25, 0.01);

    e.requestNudge (-e.getMeasuredPhase()); // move the grid onto the kicks
    e.requestPhaseMeasure();
    runUntilMeasured();
    RTX_CHECK (e.getPhaseMeasureState() == Engine::PhaseMeasure::done);
    RTX_CHECK_NEAR (e.getMeasuredPhase(), 0.0, 0.01);
}
