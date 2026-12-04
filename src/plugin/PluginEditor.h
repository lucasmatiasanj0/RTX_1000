#pragma once

#include "PluginProcessor.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace rtx
{

/** Original dark look; no third-party logos or names (blueprint section 10). */
class RtxLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    RtxLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
};

/** Simple peak meter with clip indicator. */
class PeakMeter final : public juce::Component
{
public:
    void setLevel (float newPeak);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { clipped = false; repaint(); }

private:
    float level = 0.0f;
    bool clipped = false;
};

class RtxAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                      private juce::Timer
{
public:
    explicit RtxAudioProcessorEditor (RtxAudioProcessor&);
    ~RtxAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;
    juce::String describeLatency() const;
    void tap();

    RtxAudioProcessor& processor;
    RtxLookAndFeel lookAndFeel;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    juce::TextButton fxOnButton { "FX ON" };
    juce::TextButton limiterButton { "LIMITER" };
    juce::TextButton tapButton { "TAP" };
    juce::Slider mixKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Slider bpmSlider { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    juce::Label mixLabel { {}, "MASTER WET / DRY" }, bpmLabel { {}, "BPM" };

    // Scene FX
    juce::Slider sceneKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::TextButton sceneOnButton { "ON" };
    juce::TextButton autoBuildButton { "AUTO BUILD" }, autoBreakButton { "AUTO BREAK" };
    juce::ComboBox buildBox, breakBox, lengthBox;
    juce::Label buildLabel { {}, "BUILD UP" }, breakLabel { {}, "BREAK DOWN" }, lengthLabel { {}, "LENGTH" };
    // Isolate FX
    juce::TextButton isoOnButton { "ON" };
    juce::ComboBox isoFxBox, isoDivBox;
    std::array<juce::Slider, 3> isoKnobs;
    std::array<juce::TextButton, 3> isoSelectButtons;
    std::array<juce::Label, 3> isoBandLabels;
    juce::Slider isoAmountKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Label isoAmountLabel { {}, "FX AMOUNT" }, isoDivLabel { {}, "TRANS RATE" };
    std::array<float, 3> isoPreKillDb { 0.0f, 0.0f, 0.0f };
    void toggleKill (int band);

    void toggleAuto (int direction);
    void nudgeScene (float delta);
    juce::Label statusLabel;
    PeakMeter inMeter, outMeter;
    juce::Label inLabel { {}, "IN" }, outLabel { {}, "OUT" };

    std::unique_ptr<ButtonAttachment> fxOnAttachment, limiterAttachment;
    std::unique_ptr<SliderAttachment> mixAttachment, bpmAttachment, sceneAttachment;
    std::unique_ptr<ButtonAttachment> sceneOnAttachment, isoOnAttachment;
    std::array<std::unique_ptr<SliderAttachment>, 3> isoKnobAttachments;
    std::array<std::unique_ptr<ButtonAttachment>, 3> isoSelectAttachments;
    std::unique_ptr<SliderAttachment> isoAmountAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> isoFxAttachment, isoDivAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> buildAttachment, breakAttachment, lengthAttachment;

    // Hardware controller (Arduino Leonardo, see docs/CONTROLLER.md)
    void scanForController();
    juce::String controllerName;
    int controllerScanCountdown = 0;
    std::uint32_t lastMidiActivity = 0;
    int midiFlashFrames = 0;

    float beatFlash = 0.0f;
    int lastBeat = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RtxAudioProcessorEditor)
};

} // namespace rtx
