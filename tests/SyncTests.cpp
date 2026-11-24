#include "TestHarness.h"
#include "TestSignals.h"

#include "../src/dsp/BeatPhaseMeter.h"
#include "../src/dsp/TempoTracker.h"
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

/**
 * A simple dance loop at any tempo: kick on every beat (+ phase), a short bright
 * hi-hat on every off-beat, light noise. `bpmAt(seconds)` may change over time.
 */
template <typename TempoFn>
std::vector<float> danceLoop (TempoFn bpmAt, double seconds, double phaseBeats)
{
    auto x = noise (static_cast<int> (seconds * kFs), 7u, 0.01f);
    auto hat = noise (static_cast<int> (0.03 * kFs), 8u, 0.15f);
    dsp::Biquad hp;
    hp.setCoefficients (dsp::BiquadCoefficients::highPass (kFs, 6000.0, 0.7));
    for (auto& h : hat) h = hp.processSample (h);

    auto addAt = [&] (double t, bool kick)
    {
        const auto start = static_cast<std::size_t> (t * kFs);
        const std::size_t len = kick ? static_cast<std::size_t> (0.25 * kFs) : hat.size();
        for (std::size_t i = 0; i < len && start + i < x.size(); ++i)
        {
            const double u = static_cast<double> (i) / kFs;
            x[start + i] += kick ? static_cast<float> (0.8 * std::sin (2.0 * std::numbers::pi * 55.0 * u) * std::exp (-u / 0.08))
                                 : hat[i] * static_cast<float> (std::exp (-u / 0.01));
        }
    };

    // Walk the beats with the (possibly changing) tempo.
    double t = phaseBeats * 60.0 / bpmAt (0.0);
    while (t < seconds)
    {
        const double beat = 60.0 / bpmAt (t);
        addAt (t, true);
        addAt (t + 0.5 * beat, false);
        t += beat;
    }
    return x;
}

/** Run the tracker over a signal; returns the BPM it locked to (0 if none). */
double trackTempo (const std::vector<float>& x, std::size_t from = 0, std::size_t to = SIZE_MAX)
{
    dsp::TempoTracker tr;
    tr.prepare (kFs);
    for (std::size_t off = from; off < std::min (to, x.size()); off += kBlock)
        tr.process (x.data() + off, static_cast<int> (std::min<std::size_t> (kBlock, x.size() - off)));
    return tr.isLocked() ? tr.getBpm() : 0.0;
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

namespace
{
/** "Vocal" breakdown: mid-band syllable bursts on a 104 BPM pulse (no kick, little bass). */
std::vector<float> vocalSection (double seconds, double pulseBpm)
{
    std::vector<float> x (static_cast<std::size_t> (seconds * kFs), 0.0f);
    auto n = noise (static_cast<int> (x.size()), 21u, 0.4f);
    dsp::Biquad bp;
    bp.setCoefficients (dsp::BiquadCoefficients::bandPass (kFs, 900.0, 1.0));
    const double period = 60.0 / pulseBpm;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const double t = static_cast<double> (i) / kFs;
        const double u = std::fmod (t, period);
        x[i] = static_cast<float> (bp.processSample (n[i]) * std::exp (-u / 0.12));
    }
    return x;
}

/** Bassline without a kick: 55/73 Hz notes changing every half beat at 130 BPM. */
std::vector<float> bassOnly (double seconds)
{
    std::vector<float> x (static_cast<std::size_t> (seconds * kFs), 0.0f);
    const double halfBeat = 30.0 / 130.0;
    double phase = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const double t = static_cast<double> (i) / kFs;
        const double f = (static_cast<int> (t / halfBeat) % 2 == 0) ? 55.0 : 73.4;
        phase += 2.0 * std::numbers::pi * f / kFs;
        x[i] = static_cast<float> (0.5 * std::sin (phase));
    }
    return x;
}
} // namespace

namespace
{
std::vector<float> concat (std::initializer_list<std::vector<float>> parts)
{
    std::vector<float> out;
    for (const auto& p : parts)
        out.insert (out.end(), p.begin(), p.end());
    return out;
}

/** Feed the tracker and report the tempo it holds at each whole second. */
std::vector<double> tempoPerSecond (const std::vector<float>& x)
{
    dsp::TempoTracker tr;
    tr.prepare (kFs);
    std::vector<double> perSecond;
    for (std::size_t off = 0; off + kBlock <= x.size(); off += kBlock)
    {
        tr.process (x.data() + off, kBlock);
        if ((off + kBlock) / static_cast<std::size_t> (kFs) != off / static_cast<std::size_t> (kFs))
            perSecond.push_back (tr.isLocked() ? tr.getBpm() : 0.0);
    }
    return perSecond;
}
} // namespace

RTX_TEST (tempo_tracker_steady_tempo_varies_at_most_003_bpm)
{
    // After locking, a steady track's tempo may vary by at most 0.03 BPM (and stay within 0.05 of the truth).
    auto check = [] (const std::vector<double>& t, double truth, const char* name)
    {
        double lo = 1e9, hi = -1e9;
        for (std::size_t s = 12; s < t.size(); ++s) { lo = std::min (lo, t[s]); hi = std::max (hi, t[s]); }
        const bool ok = hi - lo <= 0.0301 && std::fabs (lo - truth) <= 0.05 && std::fabs (hi - truth) <= 0.05;
        if (! ok)
            std::printf ("    %s: min %.3f max %.3f (spread %.3f)\n", name, lo, hi, hi - lo);
        RTX_CHECK (ok);
    };

    for (double bpm : { 98.0, 122.0, 126.0, 128.0, 130.0, 132.5, 140.0, 174.0 })
        check (tempoPerSecond (danceLoop ([bpm] (double) { return bpm; }, 40.0, 0.0)), bpm, "steady loop");

    const auto beat = [] (double s) { return danceLoop ([] (double) { return 130.0; }, s, 0.0); };
    check (tempoPerSecond (concat ({ beat (20.0), vocalSection (16.0, 104.0), beat (10.0) })), 130.0, "130 with vocal part");
}

RTX_TEST (tempo_tracker_kick_level_separates_beats_from_vocals)
{
    auto kickLevel = [] (const std::vector<float>& x)
    {
        dsp::TempoTracker tr;
        tr.prepare (kFs);
        for (std::size_t off = 0; off + kBlock <= x.size(); off += kBlock)
            tr.process (x.data() + off, kBlock);
        return tr.getKickLevel();
    };
    RTX_CHECK (kickLevel (danceLoop ([] (double) { return 130.0; }, 10.0, 0.0)) > 0.5);
    RTX_CHECK (kickLevel (bassOnly (10.0)) > 0.5);
    RTX_CHECK (kickLevel (vocalSection (10.0, 104.0)) < 0.05);
}

RTX_TEST (tempo_tracker_holds_through_a_vocal_part)
{
    // 130 BPM beat, then 16 s of vocals pulsing at 104 BPM with no kick, then the beat returns.
    const auto beat = [] (double s) { return danceLoop ([] (double) { return 130.0; }, s, 0.0); };
    const auto x = concat ({ beat (20.0), vocalSection (16.0, 104.0), beat (10.0) });
    const auto t = tempoPerSecond (x);

    bool steady = true;
    for (std::size_t s = 12; s < t.size(); ++s)
    {
        if (std::fabs (t[s] - 130.0) > 0.2)
            std::printf ("    at %zu s: %.2f BPM\n", s, t[s]);
        steady = steady && std::fabs (t[s] - 130.0) <= 0.2;
    }
    RTX_CHECK (steady);
}

RTX_TEST (tempo_tracker_switches_to_a_new_track_tempo)
{
    // A track at 130, then (not beatmatched) a track at 104 with its own kick.
    const auto x = concat ({ danceLoop ([] (double) { return 130.0; }, 20.0, 0.0),
                             danceLoop ([] (double) { return 104.0; }, 20.0, 0.0) });
    const auto t = tempoPerSecond (x);
    RTX_CHECK_NEAR (t[18], 130.0, 0.2);
    RTX_CHECK_NEAR (t.back(), 104.0, 0.2);
}

RTX_TEST (tempo_tracker_ignores_steady_tones)
{
    RTX_CHECK (trackTempo (sine (440.0, kFs, static_cast<int> (15 * kFs), 0.3f)) == 0.0);
}

RTX_TEST (tempo_tracker_finds_common_dj_tempos)
{
    for (double bpm : { 98.0, 122.0, 126.0, 128.0, 132.5, 140.0, 174.0 })
    {
        const auto x = danceLoop ([bpm] (double) { return bpm; }, 14.0, 0.0);
        const double found = trackTempo (x);
        if (std::fabs (found - bpm) > 0.1)
            std::printf ("    %.1f BPM -> found %.2f\n", bpm, found);
        RTX_CHECK_NEAR (found, bpm, 0.1);
    }
}

RTX_TEST (tempo_tracker_locks_within_ten_seconds)
{
    const auto x = danceLoop ([] (double) { return 126.0; }, 10.0, 0.0);
    RTX_CHECK_NEAR (trackTempo (x), 126.0, 0.1);
}

RTX_TEST (tempo_tracker_follows_a_tempo_fader_move)
{
    // 126 BPM, then the DJ pushes the fader up to 129 BPM over 2 s (at 20-22 s).
    auto bpmAt = [] (double t) { return t < 20.0 ? 126.0 : (t < 22.0 ? 126.0 + 1.5 * (t - 20.0) : 129.0); };
    const auto x = danceLoop (bpmAt, 32.0, 0.0);
    RTX_CHECK_NEAR (trackTempo (x, 0, static_cast<std::size_t> (19.0 * kFs)), 126.0, 0.1);
    RTX_CHECK_NEAR (trackTempo (x), 129.0, 0.15); // 10 s after the move
}

RTX_TEST (tempo_tracker_stays_unlocked_on_noise)
{
    RTX_CHECK (trackTempo (noise (static_cast<int> (15 * kFs), 3u, 0.3f)) == 0.0);
}

RTX_TEST (engine_auto_bpm_follows_tempo_and_kick)
{
    // The clock starts at 120 BPM with its grid off the music; the track plays at 124 BPM
    // with its kicks 0.3 beat after our grid. AUTO BPM must fix both by itself.
    Engine e;
    e.prepare (kFs, kBlock, 2);
    e.setBpm (120.0);
    e.setAutoTempo (true);

    const auto x = danceLoop ([] (double) { return 124.0; }, 45.0, 0.3);
    std::vector<float> l (kBlock), r (kBlock);
    for (std::size_t off = 0; off + kBlock <= x.size(); off += kBlock)
    {
        std::copy (x.begin() + static_cast<long> (off), x.begin() + static_cast<long> (off + kBlock), l.begin());
        r = l;
        float* ch[] = { l.data(), r.data() };
        e.process (ch, 2, kBlock);
    }

    RTX_CHECK (e.isTempoLocked());
    RTX_CHECK_NEAR (e.getDisplayedBpm(), 124.0, 0.1);

    // AUTO BPM keeps re-measuring the kick; once locked, the last correction it needed is tiny.
    RTX_CHECK (e.getPhaseMeasureState() == Engine::PhaseMeasure::done);
    RTX_CHECK (std::fabs (e.getMeasuredPhase()) < 0.03);
}

RTX_TEST (engine_auto_sync_lines_the_grid_up_with_the_kicks)
{
    // Manual clock (no Link): kicks sit 0.25 beat after our grid. Measure, correct, measure again.
    Engine e;
    e.prepare (kFs, kBlock, 2);
    e.setBpm (120.0);
    e.setAutoTempo (false);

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
