#include "PluginProcessor.h"
#include "PluginEditor.h"

#include "control/MidiMap.h"

namespace rtx
{

namespace
{
float peakOf (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples)
{
    float peak = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
        peak = std::max (peak, buffer.getMagnitude (ch, 0, numSamples));
    return peak;
}

/** Keep the max since the UI last read it (UI resets by exchanging 0). */
void storePeak (std::atomic<float>& target, float value)
{
    float prev = target.load (std::memory_order_relaxed);
    while (value > prev && ! target.compare_exchange_weak (prev, value, std::memory_order_relaxed)) {}
}
} // namespace

RtxAudioProcessor::RtxAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "RTX1000", createLayout())
{
    fxOnParam    = state.getRawParameterValue (ParamIDs::fxOn);
    mixParam     = state.getRawParameterValue (ParamIDs::mix);
    limiterParam = state.getRawParameterValue (ParamIDs::limiterOn);
    bpmParam     = state.getRawParameterValue (ParamIDs::bpm);

    sceneOnParam     = state.getRawParameterValue (ParamIDs::sceneOn);
    sceneDepthParam  = state.getRawParameterValue (ParamIDs::sceneDepth);
    sceneBuildParam  = state.getRawParameterValue (ParamIDs::sceneBuild);
    sceneBreakParam  = state.getRawParameterValue (ParamIDs::sceneBreak);
    sceneLengthParam = state.getRawParameterValue (ParamIDs::sceneLength);

    isoOnParam = state.getRawParameterValue (ParamIDs::isoOn);
    for (std::size_t b = 0; b < 3; ++b)
    {
        isoLevelParams[b]  = state.getRawParameterValue (ParamIDs::isoLevel[b]);
        isoSelectParams[b] = state.getRawParameterValue (ParamIDs::isoSelect[b]);
    }
    isoFxParam       = state.getRawParameterValue (ParamIDs::isoFx);
    isoAmountParam   = state.getRawParameterValue (ParamIDs::isoAmount);
    isoTransDivParam = state.getRawParameterValue (ParamIDs::isoTransDiv);

    // Chain order (blueprint section 4): Isolate → Scene → X-Pad → Release.
    // X-Pad and Release are added here as they are implemented.
    auto isolateFx = std::make_unique<fx::IsolateFx>();
    isolate = isolateFx.get();
    engine.addSection (std::move (isolateFx));

    auto sceneFx = std::make_unique<fx::SceneFx>();
    scene = sceneFx.get();
    engine.addSection (std::move (sceneFx));

    startTimer (2); // controller MIDI polling
}

RtxAudioProcessor::~RtxAudioProcessor()
{
    stopTimer();
}

juce::AudioProcessorValueTreeState::ParameterLayout RtxAudioProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::fxOn, 1 }, "FX On", true));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::mix, 1 }, "Master Wet/Dry",
                                                       NormalisableRange<float> (0.0f, 1.0f), 1.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (
                                                           [] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::limiterOn, 1 }, "Output Limiter", true));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::bpm, 1 }, "BPM",
                                                       NormalisableRange<float> (70.0f, 180.0f, 0.1f), 128.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (
                                                           [] (float v, int) { return String (v, 1); })));

    // Isolate FX
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::isoOn, 1 }, "Isolate On", true));
    const char* bandNames[] = { "Low", "Mid", "High" };
    for (std::size_t b = 0; b < 3; ++b)
    {
        NormalisableRange<float> range (fx::IsolateFx::kKillDb, fx::IsolateFx::kMaxDb);
        range.setSkewForCentre (0.0f);
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::isoLevel[b], 1 }, String ("Isolate ") + bandNames[b],
                                                           range, 0.0f,
                                                           AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (
                                                               [] (float v, int)
                                                               {
                                                                   if (v <= fx::IsolateFx::kKillDb) return String ("KILL");
                                                                   return (v > 0.05f ? "+" : "") + String (v, 1) + " dB";
                                                               })));
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::isoSelect[b], 1 },
                                                          String ("Isolate FX on ") + bandNames[b], false));
    }

    StringArray isoFxNames, divNames;
    for (auto* n : fx::IsolateFx::effectNames)        isoFxNames.add (n);
    for (auto* n : fx::IsolateFx::transDivisionNames) divNames.add (n);
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::isoFx, 1 }, "Isolate FX", isoFxNames, 0));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::isoAmount, 1 }, "Isolate FX Amount",
                                                       NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (
                                                           [] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; })));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::isoTransDiv, 1 }, "Trans Rate", divNames, 1));

    // Scene FX
    StringArray buildNames, breakNames, lengthNames;
    for (auto* n : fx::SceneFx::buildUpNames)   buildNames.add (n);
    for (auto* n : fx::SceneFx::breakDownNames) breakNames.add (n);
    for (auto beats : fx::SceneFx::lengthChoices)
        lengthNames.add (String (static_cast<int> (beats)) + (beats == 1.0 ? " beat" : " beats"));

    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::sceneOn, 1 }, "Scene FX On", true));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::sceneDepth, 1 }, "Scene FX",
                                                       NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction (
                                                           [] (float v, int)
                                                           {
                                                               const int pct = roundToInt (std::abs (v) * 100.0f);
                                                               return pct == 0 ? String ("CENTRE")
                                                                               : (v > 0.0f ? "BUILD " : "BREAK ") + String (pct) + " %";
                                                           })));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::sceneBuild, 1 }, "Build Up FX", buildNames, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::sceneBreak, 1 }, "Break Down FX", breakNames, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::sceneLength, 1 }, "Scene Length", lengthNames, 3));

    return layout;
}

bool RtxAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono())
        && layouts.getMainInputChannelSet() == out;
}

void RtxAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock, getTotalNumOutputChannels());

    // Apply current parameter values without ramps.
    lastBpmParam = -1.0f;
    forwardParameters();
    engine.reset();

    setLatencySamples (0); // no look-ahead anywhere in the chain
}

void RtxAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto start = juce::Time::getHighResolutionTicks();

    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, numSamples);

    // Controller MIDI: hand off to the control thread (no parameter work on the audio thread).
    for (const auto meta : midi)
    {
        const auto* raw = meta.data;
        if (meta.numBytes == 3)
            midiQueue.push ({ raw[0], raw[1], raw[2] });
    }
    midi.clear();

    storePeak (inputPeak, peakOf (buffer, numIn, numSamples));

    forwardParameters();

    engine.process (buffer.getArrayOfWritePointers(), numOut, numSamples);

    storePeak (outputPeak, peakOf (buffer, numOut, numSamples));

    const double elapsed = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start);
    const double available = numSamples / std::max (getSampleRate(), 1.0);
    cpuLoad.store (static_cast<float> (elapsed / std::max (available, 1.0e-9)), std::memory_order_relaxed);
}

void RtxAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = state.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void RtxAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
            state.replaceState (juce::ValueTree::fromXml (*xml));
}

void RtxAudioProcessor::forwardParameters() noexcept
{
    constexpr auto relaxed = std::memory_order_relaxed;

    engine.setBypassed (fxOnParam->load (relaxed) < 0.5f);
    engine.setMix (mixParam->load (relaxed));
    engine.setLimiterEnabled (limiterParam->load (relaxed) >= 0.5f);

    // Only push BPM when the parameter itself moved, so tap tempo isn't overwritten.
    if (const float bpm = bpmParam->load (relaxed); bpm != lastBpmParam)
    {
        lastBpmParam = bpm;
        engine.setBpm (bpm);
    }

    isolate->setEnabled (isoOnParam->load (relaxed) >= 0.5f);
    for (std::size_t b = 0; b < 3; ++b)
    {
        isolate->setBandLevelDb (static_cast<int> (b), isoLevelParams[b]->load (relaxed));
        isolate->setBandSelected (static_cast<int> (b), isoSelectParams[b]->load (relaxed) >= 0.5f);
    }
    isolate->setEffect (static_cast<int> (isoFxParam->load (relaxed)));
    isolate->setAmount (isoAmountParam->load (relaxed));
    const auto divIndex = std::clamp (static_cast<int> (isoTransDivParam->load (relaxed)), 0,
                                      static_cast<int> (fx::IsolateFx::transDivisions.size()) - 1);
    isolate->setTransDivisionBeats (fx::IsolateFx::transDivisions[static_cast<std::size_t> (divIndex)]);

    scene->setEnabled (sceneOnParam->load (relaxed) >= 0.5f);
    scene->setDepth (sceneDepthParam->load (relaxed));
    scene->setBuildUpEffect (static_cast<int> (sceneBuildParam->load (relaxed)));
    scene->setBreakDownEffect (static_cast<int> (sceneBreakParam->load (relaxed)));
    const auto lengthIndex = std::clamp (static_cast<int> (sceneLengthParam->load (relaxed)), 0,
                                         static_cast<int> (fx::SceneFx::lengthChoices.size()) - 1);
    scene->setLengthBeats (fx::SceneFx::lengthChoices[static_cast<std::size_t> (lengthIndex)]);
}

void RtxAudioProcessor::hiResTimerCallback()
{
    control::ShortMidi m;
    while (midiQueue.pop (m))
    {
        midiActivity.fetch_add (1, std::memory_order_relaxed);
        applyMidi (m.status, m.data1, m.data2);
    }
}

void RtxAudioProcessor::applyMidi (std::uint8_t status, std::uint8_t data1, std::uint8_t data2)
{
    using K = control::MidiAction::Kind;
    const auto action = control::mapMidi (status, data1, data2);

    auto* param = action.paramId != nullptr ? state.getParameter (action.paramId) : nullptr;

    switch (action.kind)
    {
        case K::none:
            break;

        case K::setNormalised:
            if (param != nullptr)
                param->setValueNotifyingHost (action.value);
            break;

        case K::toggle:
            if (param != nullptr)
                param->setValueNotifyingHost (param->getValue() >= 0.5f ? 0.0f : 1.0f);
            break;

        case K::nextChoice:
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (param))
            {
                const int next = (choice->getIndex() + 1) % choice->choices.size();
                choice->setValueNotifyingHost (choice->convertTo0to1 (static_cast<float> (next)));
            }
            break;

        case K::tap:       engine.requestTap(); break;
        case K::autoBuild: toggleSceneAuto (1); break;
        case K::autoBreak: toggleSceneAuto (-1); break;
    }
}

void RtxAudioProcessor::toggleSceneAuto (int direction)
{
    using R = fx::SceneFx::AutoRequest;

    if (scene->getAutoDirection() == direction)
    {
        scene->requestAuto (R::cancel);
        return;
    }

    // Auto ramps from the centre, so park the knob there first (no jump when it is cancelled).
    if (auto* p = state.getParameter (ParamIDs::sceneDepth))
        p->setValueNotifyingHost (p->convertTo0to1 (0.0f));
    scene->requestAuto (direction > 0 ? R::build : R::breakDown);
}

juce::AudioProcessorEditor* RtxAudioProcessor::createEditor()
{
    return new RtxAudioProcessorEditor (*this);
}

} // namespace rtx

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new rtx::RtxAudioProcessor();
}
