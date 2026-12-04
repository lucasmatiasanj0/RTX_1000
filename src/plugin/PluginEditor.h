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

/**
 * The X-Pad touch strip: five zones, 1/1 on the left to 1/16 on the right.
 *   Latch on  (default): click a zone to start rolling, click it again to stop;
 *                        clicking another zone switches the speed.
 *   Latch off          : roll only while the mouse is held (drag to change speed).
 */
class XPadStrip final : public juce::Component,
                        public juce::SettableTooltipClient
{
public:
    std::function<void (int)> onTouch; // active zone, or -1 when stopped

    void setRolling (int zone);
    void setLatch (bool shouldLatch);
    /** Latch mode: start this zone, or stop it if it is the one already running. */
    void toggleZone (int zone);
    /** Stop whatever is held or latched (e.g. on RELEASE). */
    void stop();

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    int zoneAt (int x) const;
    void setHeld (int zone);
    bool latch = true;
    int held = -1, rolling = -1;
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
    bool keyStateChanged (bool isKeyDown) override;

private:
    void timerCallback() override;
    juce::String describeLatency() const;
    void tap();

    RtxAudioProcessor& processor;
    RtxLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 600 }; // without one, no tooltip is ever shown

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    juce::TextButton fxOnButton { "FX ON" };
    juce::TextButton limiterButton { "LIMITER" };
    juce::TextButton tapButton { "TAP" };
    juce::TextButton linkButton { "LINK" };
    juce::TextButton autoSyncButton { "SYNC" };
    juce::TextButton autoBpmButton { "AUTO" };
    bool autoSyncRunning = false;
    juce::String syncMessage;
    juce::uint32 syncMessageUntil = 0;
    void startAutoSync();
    void updateAutoSync();
    juce::Slider linkOffsetSlider { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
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

    // X-Pad FX
    juce::TextButton xpadOnButton { "ON" }, xpadQuantizeButton { "QUANTIZE" }, xpadLatchButton { "LATCH" };
    juce::ComboBox xpadSourceBox;
    XPadStrip xpadStrip;
    std::array<juce::Slider, 4> xpadKnobs;      // level, pitch, decay, filter of the selected sound
    std::array<juce::Label, 4> xpadKnobLabels;
    int stripHeld = -1, keyHeld = -1;
    std::array<bool, 5> latchKeyDown {}; // ignores key auto-repeat in latch mode
    void updateXPadTouch();
    void attachSoundKnobs (int source);

    // Release FX
    juce::TextButton releaseOnButton { "ON" }, releaseButton { "RELEASE" };
    juce::ComboBox releaseFxBox, releaseLengthBox;
    juce::Label releaseLengthLabel { {}, "LENGTH" };
    void doRelease();

    void toggleAuto (int direction);
    void nudgeScene (float delta);
    juce::Label statusLabel;
    PeakMeter inMeter, outMeter;
    juce::Label inLabel { {}, "IN" }, outLabel { {}, "OUT" };

    std::unique_ptr<ButtonAttachment> fxOnAttachment, limiterAttachment, linkAttachment, autoBpmAttachment;
    std::unique_ptr<SliderAttachment> linkOffsetAttachment;
    std::unique_ptr<SliderAttachment> mixAttachment, bpmAttachment, sceneAttachment;
    std::unique_ptr<ButtonAttachment> sceneOnAttachment, isoOnAttachment;
    std::array<std::unique_ptr<SliderAttachment>, 3> isoKnobAttachments;
    std::array<std::unique_ptr<ButtonAttachment>, 3> isoSelectAttachments;
    std::unique_ptr<SliderAttachment> isoAmountAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> isoFxAttachment, isoDivAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> buildAttachment, breakAttachment, lengthAttachment;
    std::unique_ptr<ButtonAttachment> xpadOnAttachment, xpadQuantizeAttachment, xpadLatchAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> xpadSourceAttachment;
    std::array<std::unique_ptr<SliderAttachment>, 4> xpadKnobAttachments;
    std::unique_ptr<ButtonAttachment> releaseOnAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> releaseFxAttachment, releaseLengthAttachment;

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
