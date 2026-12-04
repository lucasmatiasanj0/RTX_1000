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
    // Standalone: 4 channels = master L/R (effects) + headphone cue L/R (passed through
    // untouched), so cue and master take exactly the same route and latency to the
    // controller. One main bus, because the standalone wrapper disables any extra bus.
    // Plug-in: plain stereo.
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", mainLayout(), true)
                          .withOutput ("Output", mainLayout(), true)),
      state (*this, nullptr, "RTX1000", createLayout())
{
    fxOnParam    = state.getRawParameterValue (ParamIDs::fxOn);
    mixParam     = state.getRawParameterValue (ParamIDs::mix);
    limiterParam = state.getRawParameterValue (ParamIDs::limiterOn);
    bpmParam     = state.getRawParameterValue (ParamIDs::bpm);
    linkOnParam     = state.getRawParameterValue (ParamIDs::linkOn);
    autoBpmParam    = state.getRawParameterValue (ParamIDs::autoBpm);
    linkOffsetParam = state.getRawParameterValue (ParamIDs::linkOffset);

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

    xpadOnParam       = state.getRawParameterValue (ParamIDs::xpadOn);
    xpadSourceParam   = state.getRawParameterValue (ParamIDs::xpadSource);
    xpadQuantizeParam = state.getRawParameterValue (ParamIDs::xpadQuantize);
    for (std::size_t s = 0; s < fx::XPadFx::kNumSounds; ++s)
    {
        xpadLevelParams[s]  = state.getRawParameterValue (ParamIDs::xpadLevel[s]);
        xpadPitchParams[s]  = state.getRawParameterValue (ParamIDs::xpadPitch[s]);
        xpadDecayParams[s]  = state.getRawParameterValue (ParamIDs::xpadDecay[s]);
        xpadFilterParams[s] = state.getRawParameterValue (ParamIDs::xpadFilter[s]);
    }

    releaseOnParam     = state.getRawParameterValue (ParamIDs::releaseOn);
    releaseFxParam     = state.getRawParameterValue (ParamIDs::releaseFx);
    releaseLengthParam = state.getRawParameterValue (ParamIDs::releaseLength);

    // Chain order (blueprint section 4): Isolate → Scene → X-Pad → Release.
    auto isolateFx = std::make_unique<fx::IsolateFx>();
    isolate = isolateFx.get();
    engine.addSection (std::move (isolateFx));

    auto sceneFx = std::make_unique<fx::SceneFx>();
    scene = sceneFx.get();
    engine.addSection (std::move (sceneFx));

    auto xpadFx = std::make_unique<fx::XPadFx>();
    xpad = xpadFx.get();
    engine.addSection (std::move (xpadFx));

    auto releaseFx = std::make_unique<fx::ReleaseFx>();
    release = releaseFx.get();
    engine.addSection (std::move (releaseFx));

    // Link is switched on/off from the message thread (it is not real-time safe).
    timerCallback();
    juce::Timer::startTimerHz (5);

    juce::HighResolutionTimer::startTimer (2); // controller MIDI polling
}

RtxAudioProcessor::~RtxAudioProcessor()
{
    juce::HighResolutionTimer::stopTimer();
    juce::Timer::stopTimer();
}

void RtxAudioProcessor::timerCallback()
{
   #if RTX_WITH_LINK
    link.setEnabled (linkOnParam->load() >= 0.5f, engine.getDisplayedBpm());
    linkEnabled.store (link.isEnabled(), std::memory_order_relaxed);
    linkPeers.store (static_cast<int> (link.numPeers()), std::memory_order_relaxed);
   #endif
}

void RtxAudioProcessor::setParameter (const char* id, float value)
{
    if (auto* p = state.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

void RtxAudioProcessor::triggerRelease()
{
    if (releaseOnParam->load() < 0.5f)
        return;

    release->trigger();

    // Every other section back to neutral; each one ramps there without clicks.
    scene->requestAuto (fx::SceneFx::AutoRequest::cancel);
    setParameter (ParamIDs::sceneDepth, 0.0f);
    for (auto* id : ParamIDs::isoLevel)
        setParameter (id, 0.0f);
    setParameter (ParamIDs::isoAmount, 0.0f);
    xpad->touch (-1);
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
    // Link is off by default: in rekordbox, Link makes the decks follow the session tempo.
    // AUTO BPM (on by default) follows the music instead and leaves rekordbox free.
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::linkOn, 1 }, "Link", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::autoBpm, 1 }, "Auto BPM", true));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::linkOffset, 1 }, "Link Sync Offset",
                                                       NormalisableRange<float> (-250.0f, 250.0f, 1.0f), 0.0f,
                                                       AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (
                                                           [] (float v, int) { return (v > 0.0f ? "+" : "") + String (roundToInt (v)) + " ms"; })));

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

    // X-Pad FX
    StringArray sourceNames;
    for (auto* n : fx::XPadFx::sourceNames) sourceNames.add (n);
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::xpadOn, 1 }, "X-Pad On", true));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::xpadSource, 1 }, "X-Pad Sound", sourceNames, 0));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::xpadQuantize, 1 }, "X-Pad Quantize", true));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::xpadLatch, 1 }, "X-Pad Latch", true));

    auto percent = AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; });

    for (std::size_t s = 0; s < fx::XPadFx::kNumSounds; ++s)
    {
        const String name = String (fx::XPadFx::sourceNames[s]) + " ";
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::xpadLevel[s], 1 }, name + "Level",
                                                           NormalisableRange<float> (0.0f, 1.0f), 0.8f, percent));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::xpadPitch[s], 1 }, name + "Pitch",
                                                           NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
                                                           AudioParameterFloatAttributes().withLabel ("st").withStringFromValueFunction (
                                                               [] (float v, int) { return (v > 0.05f ? "+" : "") + String (v, 1) + " st"; })));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::xpadDecay[s], 1 }, name + "Decay",
                                                           NormalisableRange<float> (0.0f, 1.0f), 1.0f, percent));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::xpadFilter[s], 1 }, name + "Filter",
                                                           NormalisableRange<float> (0.0f, 1.0f), 1.0f,
                                                           AudioParameterFloatAttributes().withStringFromValueFunction (
                                                               [] (float v, int) { return v >= 0.999f ? String ("OPEN") : String (roundToInt (v * 100.0f)) + " %"; })));
    }

    // Release FX
    StringArray releaseNames, releaseLengths;
    for (auto* n : fx::ReleaseFx::effectNames) releaseNames.add (n);
    for (auto* n : fx::ReleaseFx::lengthNames) releaseLengths.add (n);
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::releaseOn, 1 }, "Release On", true));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::releaseFx, 1 }, "Release FX", releaseNames, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::releaseLength, 1 }, "Release Length", releaseLengths, 2));

    return layout;
}

bool RtxAudioProcessor::isStandalone()
{
    return juce::PluginHostType::getPluginLoadedAs() == juce::AudioProcessor::wrapperType_Standalone;
}

juce::AudioChannelSet RtxAudioProcessor::mainLayout()
{
    return isStandalone() ? juce::AudioChannelSet::discreteChannels (4) : juce::AudioChannelSet::stereo();
}

bool RtxAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Mono, stereo, or 4 channels (master + cue); same layout in and out.
    const auto out = layouts.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono()
            || out == juce::AudioChannelSet::discreteChannels (4))
        && layouts.getMainInputChannelSet() == out;
}

void RtxAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    // The engine (effects) only ever sees the master pair; cue channels are never touched.
    engine.prepare (sampleRate, samplesPerBlock, std::min (getMainBusNumOutputChannels(), 2));

    // Apply current parameter values without ramps.
    lastBpmParam = -1.0f;
    forwardParameters();
    engine.setBpm (bpmParam->load()); // starting tempo, also with AUTO BPM (until it locks)
    engine.reset();

    samplesProcessed = 0.0;
   #if RTX_WITH_LINK
    link.resetTimeFilter();
   #endif

    setLatencySamples (0); // no look-ahead anywhere in the chain
}

void RtxAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto start = juce::Time::getHighResolutionTicks();

    // Channels 0-1 are the master (processed); channels 2-3 (standalone) are the headphone
    // cue, left exactly as they arrived: in-place processing makes them bit-identical to
    // the input, with the same (zero) added latency as the master.
    const int mainCh = std::min ({ getMainBusNumInputChannels(), getMainBusNumOutputChannels(), 2 });
    const int numSamples = buffer.getNumSamples();

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    // Controller MIDI: hand off to the control thread (no parameter work on the audio thread).
    for (const auto meta : midi)
    {
        const auto* raw = meta.data;
        if (meta.numBytes == 3)
            midiQueue.push ({ raw[0], raw[1], raw[2] });
    }
    midi.clear();

    storePeak (inputPeak, peakOf (buffer, mainCh, numSamples));

    forwardParameters();

    // Follow rekordbox's tempo and beat over Link when a peer is there; otherwise
    // the manual / tap BPM stays in charge. The offset lines our beat grid up with
    // the music as it reaches us (positive = our grid later).
    bool following = false;
   #if RTX_WITH_LINK
    double linkBpm = 0.0, linkBeat = 0.0;
    if (link.capture (samplesProcessed, -1000.0 * linkOffsetParam->load (std::memory_order_relaxed), linkBpm, linkBeat))
    {
        engine.syncClock (linkBpm, linkBeat);
        following = true;
    }
   #endif
    linkFollowing.store (following, std::memory_order_relaxed);
    samplesProcessed += numSamples;

    engine.process (buffer.getArrayOfWritePointers(), mainCh, numSamples);

    storePeak (outputPeak, peakOf (buffer, mainCh, numSamples));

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

    // AUTO BPM: the engine follows the music; the BPM parameter only mirrors it.
    const bool autoBpm = autoBpmParam->load (relaxed) >= 0.5f;
    engine.setAutoTempo (autoBpm);

    // Manual: push BPM only when the parameter itself moved, so tap tempo isn't overwritten.
    if (const float bpm = bpmParam->load (relaxed); bpm != lastBpmParam)
    {
        lastBpmParam = bpm;
        if (! autoBpm)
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

    xpad->setEnabled (xpadOnParam->load (relaxed) >= 0.5f);
    xpad->setSource (static_cast<int> (xpadSourceParam->load (relaxed)));
    xpad->setQuantize (xpadQuantizeParam->load (relaxed) >= 0.5f);
    for (std::size_t s = 0; s < fx::XPadFx::kNumSounds; ++s)
    {
        const auto slot = static_cast<int> (s);
        xpad->setSoundLevel (slot, xpadLevelParams[s]->load (relaxed));
        xpad->setSoundPitch (slot, xpadPitchParams[s]->load (relaxed));
        xpad->setSoundDecay (slot, xpadDecayParams[s]->load (relaxed));
        xpad->setSoundFilter (slot, xpadFilterParams[s]->load (relaxed));
    }

    release->setEnabled (releaseOnParam->load (relaxed) >= 0.5f);
    release->setEffect (static_cast<int> (releaseFxParam->load (relaxed)));
    const auto releaseIndex = std::clamp (static_cast<int> (releaseLengthParam->load (relaxed)), 0,
                                          static_cast<int> (fx::ReleaseFx::lengthChoices.size()) - 1);
    release->setLengthBeats (fx::ReleaseFx::lengthChoices[static_cast<std::size_t> (releaseIndex)]);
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

        case K::tap:
            setParameter (ParamIDs::autoBpm, 0.0f); // tapping means "I set the tempo", as on screen
            engine.requestTap();
            break;

        case K::release:   triggerRelease(); break;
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
