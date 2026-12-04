#include "TestHarness.h"

#include "../src/control/MidiMap.h"
#include "../src/control/MidiQueue.h"
#include "../src/fx/IsolateFx.h"

#include <cstring>
#include <thread>

using namespace rtx;
using namespace rtx::control;
using K = MidiAction::Kind;

namespace
{
bool sameId (const char* a, const char* b) { return a != nullptr && b != nullptr && std::strcmp (a, b) == 0; }
} // namespace

RTX_TEST (midi_knobs_map_to_parameters)
{
    const auto a = mapMidi (0xB0, Midi::ccScene, 127);
    RTX_CHECK (a.kind == K::setNormalised && sameId (a.paramId, ParamIDs::sceneDepth) && a.value == 1.0f);

    const auto b = mapMidi (0xB0, Midi::ccIsoLow, 0);
    RTX_CHECK (b.kind == K::setNormalised && sameId (b.paramId, ParamIDs::isoLevel[0]) && b.value == 0.0f);

    const auto c = mapMidi (0xB0, Midi::ccMix, 127);
    RTX_CHECK (c.kind == K::setNormalised && sameId (c.paramId, ParamIDs::mix) && c.value == 1.0f);

    RTX_CHECK (mapMidi (0xB0, Midi::ccIsoHigh, 100).kind == K::setNormalised);
    RTX_CHECK (mapMidi (0xB0, Midi::ccIsoAmount, 100).kind == K::setNormalised);
    RTX_CHECK (mapMidi (0xB0, 7, 100).kind == K::none); // unmapped CC
}

RTX_TEST (midi_centre_window_snaps_to_exact_centre)
{
    for (int v = Midi::centreLow; v <= Midi::centreHigh; ++v)
        RTX_CHECK (centredFromCC (static_cast<std::uint8_t> (v)) == 0.5f);

    // Monotonic and continuous at the window edges.
    float prev = -1.0f;
    for (int v = 0; v < 128; ++v)
    {
        const float x = centredFromCC (static_cast<std::uint8_t> (v));
        RTX_CHECK (x >= prev);
        prev = x;
    }
    RTX_CHECK (centredFromCC (0) == 0.0f);
    RTX_CHECK (centredFromCC (127) == 1.0f);
    RTX_CHECK (centredFromCC (Midi::centreLow - 1) < 0.5f);
    RTX_CHECK (centredFromCC (Midi::centreHigh + 1) > 0.5f);
    RTX_CHECK (centredFromCC (Midi::centreHigh + 1) - 0.5f < 0.01f);
}

RTX_TEST (midi_buttons_act_on_press_only)
{
    const auto press = mapMidi (0x90, Midi::noteFxOn, 127);
    RTX_CHECK (press.kind == K::toggle && sameId (press.paramId, ParamIDs::fxOn));

    RTX_CHECK (mapMidi (0x80, Midi::noteFxOn, 0).kind == K::none);  // Note Off
    RTX_CHECK (mapMidi (0x90, Midi::noteFxOn, 0).kind == K::none);  // Note On velocity 0 = release

    RTX_CHECK (mapMidi (0x90, Midi::noteTap, 127).kind == K::tap);
    RTX_CHECK (mapMidi (0x90, Midi::noteAutoBuild, 127).kind == K::autoBuild);
    RTX_CHECK (mapMidi (0x90, Midi::noteAutoBreak, 127).kind == K::autoBreak);
    RTX_CHECK (mapMidi (0x90, Midi::noteRelease, 127).kind == K::release);

    const auto next = mapMidi (0x90, Midi::noteBreakNext, 127);
    RTX_CHECK (next.kind == K::nextChoice && sameId (next.paramId, ParamIDs::sceneBreak));

    const auto sel = mapMidi (0x90, Midi::noteIsoSelMid, 127);
    RTX_CHECK (sel.kind == K::toggle && sameId (sel.paramId, ParamIDs::isoSelect[1]));
}

RTX_TEST (midi_every_note_and_cc_in_the_map_is_handled)
{
    for (int n = Midi::noteFxOn; n <= Midi::noteRelease; ++n)
        RTX_CHECK (mapMidi (0x90, static_cast<std::uint8_t> (n), 100).kind != K::none);
    for (int cc = Midi::ccIsoLow; cc <= Midi::ccMix; ++cc)
        RTX_CHECK (mapMidi (0xB0, static_cast<std::uint8_t> (cc), 64).kind != K::none);
}

RTX_TEST (midi_other_channels_are_ignored)
{
    RTX_CHECK (mapMidi (0xB1, Midi::ccScene, 127).kind == K::none);
    RTX_CHECK (mapMidi (0x9F, Midi::noteFxOn, 127).kind == K::none);
}

RTX_TEST (midi_queue_preserves_order_and_handles_full)
{
    MidiQueue q;
    for (std::size_t i = 0; i < MidiQueue::kCapacity; ++i)
        RTX_CHECK (q.push ({ 0xB0, static_cast<std::uint8_t> (i & 0x7F), static_cast<std::uint8_t> ((i >> 7) & 0x7F) }));
    RTX_CHECK (! q.push ({ 0x90, 1, 1 })); // full: dropped

    ShortMidi m;
    bool ordered = true;
    for (std::size_t i = 0; i < MidiQueue::kCapacity; ++i)
    {
        ordered = ordered && q.pop (m) && m.data1 == (i & 0x7F) && m.data2 == ((i >> 7) & 0x7F);
    }
    RTX_CHECK (ordered);
    RTX_CHECK (! q.pop (m));
}

RTX_TEST (midi_queue_across_threads)
{
    MidiQueue q;
    constexpr int total = 100000;
    std::thread producer ([&]
    {
        for (int i = 0; i < total; )
            if (q.push ({ 0xB0, static_cast<std::uint8_t> (i % 128), static_cast<std::uint8_t> ((i / 128) % 128) }))
                ++i;
    });

    int received = 0;
    bool ordered = true;
    ShortMidi m;
    while (received < total)
        if (q.pop (m))
        {
            ordered = ordered && m.data1 == received % 128 && m.data2 == (received / 128) % 128;
            ++received;
        }
    producer.join();
    RTX_CHECK (ordered);
}

RTX_TEST (isolate_near_zero_level_counts_as_unity)
{
    // A hardware knob at centre can land a hair off 0 dB through a skewed range.
    fx::IsolateFx iso;
    iso.prepare (48000.0, 64, 2);
    iso.setBandLevelDb (fx::IsolateFx::low, 1.0e-6f);
    iso.setBandLevelDb (fx::IsolateFx::mid, -0.01f);
    std::vector<float> l (64, 0.25f), r (64, 0.25f);
    float* ch[] = { l.data(), r.data() };
    dsp::Clock clock;
    clock.prepare (48000.0);
    iso.process (ch, 2, 64, clock);
    RTX_CHECK (iso.isNeutral());
}
