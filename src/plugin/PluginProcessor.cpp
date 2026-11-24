#include "PluginProcessor.h"
#include "PluginEditor.h"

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

    // Chain order (blueprint section 4): Isolate → Scene → X-Pad → Release.
    // Isolate, X-Pad and Release are added here as they are implemented.
    auto sceneFx = std::make_unique<fx::SceneFx>();
    scene = sceneFx.get();
    engine.addSection (std::move (sceneFx));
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

    midi.clear(); // MIDI learn arrives in a later step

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

    scene->setEnabled (sceneOnParam->load (relaxed) >= 0.5f);
    scene->setDepth (sceneDepthParam->load (relaxed));
    scene->setBuildUpEffect (static_cast<int> (sceneBuildParam->load (relaxed)));
    scene->setBreakDownEffect (static_cast<int> (sceneBreakParam->load (relaxed)));
    const auto lengthIndex = std::clamp (static_cast<int> (sceneLengthParam->load (relaxed)), 0,
                                         static_cast<int> (fx::SceneFx::lengthChoices.size()) - 1);
    scene->setLengthBeats (fx::SceneFx::lengthChoices[static_cast<std::size_t> (lengthIndex)]);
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
