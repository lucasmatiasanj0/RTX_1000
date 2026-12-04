// End-to-end controller test against the real plug-in processor:
// MIDI in processBlock -> lock-free queue -> control thread -> parameters.

#include "../src/control/MidiMap.h"
#include "../src/plugin/PluginProcessor.h"

#include <juce_events/juce_events.h>

#include <cstdio>

using namespace rtx;

namespace
{
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("%s %s\n", ok ? "[ OK ]" : "[FAIL]", what);
    if (! ok)
        ++failures;
}

/** Send MIDI through processBlock, then give the 2 ms control thread time to apply it. */
void send (RtxAudioProcessor& p, std::initializer_list<juce::MidiMessage> messages)
{
    juce::AudioBuffer<float> audio (2, 64);
    audio.clear();
    juce::MidiBuffer midi;
    for (const auto& m : messages)
        midi.addEvent (m, 0);
    p.processBlock (audio, midi);
    juce::Thread::sleep (40);
}

float value (RtxAudioProcessor& p, const char* id) { return p.getState().getRawParameterValue (id)->load(); }
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    RtxAudioProcessor p;
    p.prepareToPlay (48000.0, 64);

    using namespace control;
    const int ch = Midi::channel + 1; // JUCE channels are 1-based

    send (p, { juce::MidiMessage::controllerEvent (ch, Midi::ccScene, 127) });
    check (value (p, ParamIDs::sceneDepth) == 1.0f, "scene knob CC 127 -> full Build Up");

    send (p, { juce::MidiMessage::controllerEvent (ch, Midi::ccScene, 64) });
    check (value (p, ParamIDs::sceneDepth) == 0.0f, "scene knob CC 64 -> exact centre");

    send (p, { juce::MidiMessage::controllerEvent (ch, Midi::ccIsoLow, 0) });
    check (value (p, ParamIDs::isoLevel[0]) <= fx::IsolateFx::kKillDb, "LOW knob CC 0 -> kill");

    send (p, { juce::MidiMessage::controllerEvent (ch, Midi::ccIsoLow, 64) });
    check (std::abs (value (p, ParamIDs::isoLevel[0])) < 0.05f, "LOW knob centre -> 0 dB");

    send (p, { juce::MidiMessage::noteOn (ch, Midi::noteFxOn, (juce::uint8) 127),
               juce::MidiMessage::noteOff (ch, Midi::noteFxOn) });
    check (value (p, ParamIDs::fxOn) < 0.5f, "FX ON button press toggles off (release ignored)");

    send (p, { juce::MidiMessage::noteOn (ch, Midi::noteFxOn, (juce::uint8) 127) });
    check (value (p, ParamIDs::fxOn) >= 0.5f, "FX ON button press toggles back on");

    send (p, { juce::MidiMessage::noteOn (ch, Midi::noteBreakNext, (juce::uint8) 127) });
    check (value (p, ParamIDs::sceneBreak) == 1.0f, "Break Down next -> second effect");

    send (p, { juce::MidiMessage::noteOn (ch, Midi::noteIsoSelHigh, (juce::uint8) 127) });
    check (value (p, ParamIDs::isoSelect[2]) >= 0.5f, "HI band FX select toggles on");

    send (p, { juce::MidiMessage::noteOn (ch, Midi::noteAutoBuild, (juce::uint8) 127) });
    send (p, {}); // the audio thread picks up the auto request on its next block
    check (p.getSceneFx().getAutoDirection() == 1, "AUTO BUILD button starts auto mode");

    send (p, { juce::MidiMessage::noteOn (ch, Midi::noteAutoBuild, (juce::uint8) 127) });
    send (p, {});
    check (p.getSceneFx().getAutoDirection() == 0, "AUTO BUILD again stops it");

    send (p, { juce::MidiMessage::controllerEvent (ch, Midi::ccScene, 127),
               juce::MidiMessage::controllerEvent (ch, Midi::ccIsoLow, 0) });
    send (p, { juce::MidiMessage::noteOn (ch, Midi::noteRelease, (juce::uint8) 127) });
    check (value (p, ParamIDs::sceneDepth) == 0.0f && std::abs (value (p, ParamIDs::isoLevel[0])) < 0.05f,
           "RELEASE button returns Scene and Isolate to neutral");

    p.getState().getParameter (ParamIDs::autoBpm)->setValueNotifyingHost (1.0f);
    send (p, { juce::MidiMessage::noteOn (ch, Midi::noteTap, (juce::uint8) 127) });
    check (value (p, ParamIDs::autoBpm) < 0.5f, "TAP button switches AUTO BPM off, like the on-screen TAP");

    send (p, { juce::MidiMessage::controllerEvent (2, Midi::ccScene, 127) });
    check (value (p, ParamIDs::sceneDepth) == 0.0f, "other MIDI channels are ignored");

    check (p.getMidiActivity() > 0, "MIDI activity counter advances");

    std::printf ("\n%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
