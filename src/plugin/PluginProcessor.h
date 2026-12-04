#pragma once

#include "control/MidiQueue.h"
#include "control/ParamIDs.h"
#include "engine/Engine.h"
#include "fx/IsolateFx.h"
#include "fx/ReleaseFx.h"
#include "fx/SceneFx.h"
#include "fx/XPadFx.h"
#if RTX_WITH_LINK
 #include "LinkSync.h"
#endif

#include <juce_audio_processors/juce_audio_processors.h>

namespace rtx
{


/**
 * JUCE wrapper around rtx::Engine. Used unchanged by the Standalone app (which
 * sits between rekordbox's virtual output and the FLX4, see docs/ROUTING.md)
 * and by the VST3.
 */
class RtxAudioProcessor final : public juce::AudioProcessor,
                                private juce::Timer,              // Link on/off (message thread, 5 Hz)
                                private juce::HighResolutionTimer // controller MIDI (2 ms)
{
public:
    RtxAudioProcessor();
    ~RtxAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return state; }
    Engine& getEngine() noexcept { return engine; }
    fx::SceneFx& getSceneFx() noexcept { return *scene; }
    fx::IsolateFx& getIsolateFx() noexcept { return *isolate; }
    fx::XPadFx& getXPadFx() noexcept { return *xpad; }
    fx::ReleaseFx& getReleaseFx() noexcept { return *release; }

    /**
     * The RELEASE action (message thread): plays the selected release effect and
     * returns Isolate, Scene and X-Pad to neutral so the mix comes back clean.
     */
    void triggerRelease();

    /** Audio-thread load as a fraction of the available block time (0..1+). */
    float getCpuLoad() const noexcept { return cpuLoad.load (std::memory_order_relaxed); }
    float getInputPeak() const noexcept { return inputPeak.load (std::memory_order_relaxed); }
    float getOutputPeak() const noexcept { return outputPeak.load (std::memory_order_relaxed); }
    void resetPeaks() noexcept { inputPeak.store (0.0f); outputPeak.store (0.0f); }

    /** For the UI: is the clock following Link right now, and how many Link peers are there? */
    bool isLinkFollowing() const noexcept { return linkFollowing.load (std::memory_order_relaxed); }
    int getLinkPeers() const noexcept { return linkPeers.load (std::memory_order_relaxed); }
    bool isLinkEnabled() const noexcept { return linkEnabled.load (std::memory_order_relaxed); }

    /** Start or stop Scene FX auto mode (+1 build, -1 break down). Any non-audio thread. */
    void toggleSceneAuto (int direction);

    /** Count of controller MIDI messages received; the UI shows activity when it changes. */
    std::uint32_t getMidiActivity() const noexcept { return midiActivity.load (std::memory_order_relaxed); }

private:
    static bool isStandalone();
    static juce::AudioChannelSet mainLayout();
    void timerCallback() override;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    juce::AudioProcessorValueTreeState state;
    Engine engine;

    std::atomic<float>* fxOnParam = nullptr;
    std::atomic<float>* mixParam = nullptr;
    std::atomic<float>* limiterParam = nullptr;
    std::atomic<float>* bpmParam = nullptr;
    float lastBpmParam = -1.0f;

    std::atomic<float>* linkOnParam = nullptr;
    std::atomic<float>* autoBpmParam = nullptr;
    std::atomic<float>* linkOffsetParam = nullptr;
   #if RTX_WITH_LINK
    LinkSync link;
   #endif
    double samplesProcessed = 0.0;
    std::atomic<bool> linkFollowing { false }, linkEnabled { false };
    std::atomic<int> linkPeers { 0 };

    fx::IsolateFx* isolate = nullptr; // owned by engine
    std::atomic<float>* isoOnParam = nullptr;
    std::array<std::atomic<float>*, 3> isoLevelParams {}, isoSelectParams {};
    std::atomic<float>* isoFxParam = nullptr;
    std::atomic<float>* isoAmountParam = nullptr;
    std::atomic<float>* isoTransDivParam = nullptr;

    fx::SceneFx* scene = nullptr; // owned by engine
    std::atomic<float>* sceneOnParam = nullptr;
    std::atomic<float>* sceneDepthParam = nullptr;
    std::atomic<float>* sceneBuildParam = nullptr;
    std::atomic<float>* sceneBreakParam = nullptr;
    std::atomic<float>* sceneLengthParam = nullptr;

    fx::XPadFx* xpad = nullptr; // owned by engine
    std::atomic<float>* xpadOnParam = nullptr;
    std::atomic<float>* xpadSourceParam = nullptr;
    std::atomic<float>* xpadQuantizeParam = nullptr;
    std::array<std::atomic<float>*, fx::XPadFx::kNumSounds> xpadLevelParams {}, xpadPitchParams {},
                                                            xpadDecayParams {}, xpadFilterParams {};

    fx::ReleaseFx* release = nullptr; // owned by engine
    std::atomic<float>* releaseOnParam = nullptr;
    std::atomic<float>* releaseFxParam = nullptr;
    std::atomic<float>* releaseLengthParam = nullptr;

    void setParameter (const char* id, float value);

    void forwardParameters() noexcept;

    // Controller MIDI: queued on the audio thread, applied on a 2 ms control thread.
    void hiResTimerCallback() override;
    void applyMidi (std::uint8_t status, std::uint8_t data1, std::uint8_t data2);
    control::MidiQueue midiQueue;
    std::atomic<std::uint32_t> midiActivity { 0 };

    std::atomic<float> cpuLoad { 0.0f };
    std::atomic<float> inputPeak { 0.0f };
    std::atomic<float> outputPeak { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RtxAudioProcessor)
};

} // namespace rtx
