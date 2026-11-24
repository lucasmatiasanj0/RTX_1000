#include "PluginEditor.h"

#if JucePlugin_Build_Standalone
 #include <juce_audio_utils/juce_audio_utils.h>
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

namespace rtx
{

namespace Colours
{
    const juce::Colour background { 0xff111316 };
    const juce::Colour panel      { 0xff1b1e23 };
    const juce::Colour outline    { 0xff2c3038 };
    const juce::Colour text       { 0xffd8dce3 };
    const juce::Colour dim        { 0xff7d8590 };
    const juce::Colour accent     { 0xff2fd3c6 };
    const juce::Colour hot        { 0xffff4d5e };
}

// ------------------------------------------------------------------ LookAndFeel

RtxLookAndFeel::RtxLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, Colours::background);
    setColour (juce::TextButton::buttonColourId, Colours::panel);
    setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    setColour (juce::TextButton::textColourOffId, Colours::text);
    setColour (juce::TextButton::textColourOnId, Colours::background);
    setColour (juce::ComboBox::outlineColourId, Colours::outline);
    setColour (juce::Slider::textBoxTextColourId, Colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, Colours::outline);
    setColour (juce::Slider::textBoxBackgroundColourId, Colours::panel);
    setColour (juce::Slider::rotarySliderFillColourId, Colours::accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, Colours::outline);
    setColour (juce::Label::textColourId, Colours::dim);
}

void RtxLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                       float startAngle, float endAngle, juce::Slider&)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (6.0f);
    const float radius = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float track = std::max (3.0f, radius * 0.09f);
    const float angle = startAngle + pos * (endAngle - startAngle);

    juce::Path bg, value;
    bg.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, endAngle, true);
    value.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, angle, true);

    const juce::PathStrokeType stroke (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (Colours::outline);
    g.strokePath (bg, stroke);
    g.setColour (Colours::accent);
    g.strokePath (value, stroke);

    const float capRadius = radius - track * 2.5f;
    g.setColour (Colours::panel.brighter (0.08f));
    g.fillEllipse (juce::Rectangle<float> (capRadius * 2.0f, capRadius * 2.0f).withCentre (centre));

    const auto tip = centre.getPointOnCircumference (capRadius * 0.85f, angle);
    g.setColour (Colours::text);
    g.drawLine ({ centre.getPointOnCircumference (capRadius * 0.35f, angle), tip }, track * 0.8f);
}

// ------------------------------------------------------------------ Meter

void PeakMeter::setLevel (float newPeak)
{
    // Fast attack, ~300 ms visual fall-off at 30 Hz refresh.
    level = std::max (newPeak, level * 0.8f);
    clipped = clipped || newPeak >= 1.0f;
    repaint();
}

void PeakMeter::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (b, 3.0f);

    auto clipArea = b.removeFromTop (8.0f);
    g.setColour (clipped ? Colours::hot : Colours::outline);
    g.fillRoundedRectangle (clipArea.reduced (1.0f), 2.0f);

    const float db = juce::Decibels::gainToDecibels (level, -60.0f);
    const float norm = juce::jmap (db, -60.0f, 0.0f, 0.0f, 1.0f);
    auto fill = b.reduced (2.0f);
    fill = fill.removeFromBottom (fill.getHeight() * juce::jlimit (0.0f, 1.0f, norm));
    g.setColour (db > -3.0f ? Colours::hot : Colours::accent);
    g.fillRoundedRectangle (fill, 2.0f);
}

// ------------------------------------------------------------------ Editor

RtxAudioProcessorEditor::RtxAudioProcessorEditor (RtxAudioProcessor& p)
    : AudioProcessorEditor (p), processor (p)
{
    setLookAndFeel (&lookAndFeel);

    for (auto* b : { &fxOnButton, &limiterButton })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (b);
    }
    fxOnButton.setTooltip ("Engage effects (F). Off = true bypass, bit-identical output.");
    limiterButton.setTooltip ("Soft output limiter (L)");

    tapButton.setTooltip ("Tap tempo (T or Space)");
    tapButton.onClick = [this] { tap(); };
    addAndMakeVisible (tapButton);

    mixKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 20);
    addAndMakeVisible (mixKnob);

    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 70, 24);
    addAndMakeVisible (bpmSlider);

    for (auto* l : { &mixLabel, &bpmLabel, &inLabel, &outLabel })
    {
        l->setJustificationType (juce::Justification::centred);
        l->setMinimumHorizontalScale (1.0f);
        l->setBorderSize ({});
        addAndMakeVisible (l);
    }

    statusLabel.setJustificationType (juce::Justification::centredLeft);
    statusLabel.setFont (juce::FontOptions (13.0f));
    addAndMakeVisible (statusLabel);

    addAndMakeVisible (inMeter);
    addAndMakeVisible (outMeter);

    auto& s = processor.getState();
    fxOnAttachment    = std::make_unique<ButtonAttachment> (s, ParamIDs::fxOn, fxOnButton);
    limiterAttachment = std::make_unique<ButtonAttachment> (s, ParamIDs::limiterOn, limiterButton);
    mixAttachment     = std::make_unique<SliderAttachment> (s, ParamIDs::mix, mixKnob);
    bpmAttachment     = std::make_unique<SliderAttachment> (s, ParamIDs::bpm, bpmSlider);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (720, 420, 3840, 2160);
    getConstrainer()->setFixedAspectRatio (16.0 / 9.0);
    setSize (960, 540);

   #if JucePlugin_Build_Standalone
    // The input IS the music (rekordbox -> virtual device -> this app), so it must not
    // be muted. JUCE mutes it by default to avoid mic feedback; see docs/ROUTING.md.
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
        holder->getMuteInputValue().setValue (false);
   #endif

    startTimerHz (30);
}

RtxAudioProcessorEditor::~RtxAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

void RtxAudioProcessorEditor::tap()
{
    processor.getEngine().requestTap();
}

bool RtxAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (c == 't' || key == juce::KeyPress::spaceKey) { tap(); return true; }
    if (c == 'f') { fxOnButton.triggerClick(); return true; }
    if (c == 'l') { limiterButton.triggerClick(); return true; }
    return false;
}

juce::String RtxAudioProcessorEditor::describeLatency() const
{
   #if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
    {
        if (auto* device = holder->deviceManager.getCurrentAudioDevice())
        {
            const double sr = device->getCurrentSampleRate();
            const int in = device->getInputLatencyInSamples();
            const int out = device->getOutputLatencyInSamples();
            const int buffer = device->getCurrentBufferSizeSamples();
            const double ms = sr > 0.0 ? (in + out) * 1000.0 / sr : 0.0;

            return device->getTypeName() + " | " + juce::String (sr / 1000.0, 1) + " kHz | buffer "
                 + juce::String (buffer) + " | round-trip " + juce::String (ms, 2) + " ms (driver-reported)";
        }
        return "No audio device - open Options > Audio/MIDI Settings";
    }
   #endif

    const double sr = processor.getSampleRate();
    const int block = processor.getBlockSize();
    return "Plug-in | " + juce::String (sr / 1000.0, 1) + " kHz | block " + juce::String (block)
         + " | added latency 0 samples";
}

void RtxAudioProcessorEditor::timerCallback()
{
    auto& engine = processor.getEngine();

    // Tap tempo runs in the engine; mirror the result into the BPM parameter.
    if (auto* bpmParam = processor.getState().getParameter (ParamIDs::bpm))
    {
        const auto engineBpm = static_cast<float> (engine.getDisplayedBpm());
        const auto paramBpm = processor.getState().getRawParameterValue (ParamIDs::bpm)->load();
        if (std::abs (engineBpm - paramBpm) >= 0.05f)
            bpmParam->setValueNotifyingHost (bpmParam->convertTo0to1 (engineBpm));
    }

    const int beat = static_cast<int> (std::floor (engine.getDisplayedBeatPosition()));
    if (beat != lastBeat)
    {
        lastBeat = beat;
        beatFlash = 1.0f;
    }
    else
    {
        beatFlash *= 0.75f;
    }

    inMeter.setLevel (processor.getInputPeak());
    outMeter.setLevel (processor.getOutputPeak());
    processor.resetPeaks();

    const float limiterGr = juce::Decibels::gainToDecibels (engine.getLimiterGain());
    statusLabel.setText (describeLatency()
                             + " | CPU " + juce::String (juce::roundToInt (processor.getCpuLoad() * 100.0f)) + " %"
                             + (limiterGr < -0.05f ? " | limiting " + juce::String (limiterGr, 1) + " dB" : juce::String())
                             + (engine.isFullyBypassed() ? " | TRUE BYPASS" : ""),
                         juce::dontSendNotification);

    repaint (tapButton.getBounds().expanded (juce::roundToInt (32.0f * getHeight() / 540.0f)));
}

void RtxAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);

    const float scale = getHeight() / 540.0f;
    auto header = getLocalBounds().removeFromTop (juce::roundToInt (48 * scale));
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (22.0f * scale, juce::Font::bold));
    g.drawText ("RTX-1000", header.reduced (juce::roundToInt (16 * scale), 0), juce::Justification::centredLeft);

    // Placeholder panels for the sections still to build, so the layout is visible early.
    const struct { juce::Rectangle<int> area; const char* name; } panels[] = {
        { getLocalBounds().getProportion (juce::Rectangle<float> (0.02f, 0.12f, 0.26f, 0.60f)), "ISOLATE FX" },
        { getLocalBounds().getProportion (juce::Rectangle<float> (0.30f, 0.12f, 0.40f, 0.60f)), "SCENE FX" },
        { getLocalBounds().getProportion (juce::Rectangle<float> (0.72f, 0.12f, 0.18f, 0.60f)), "RELEASE FX" },
        { getLocalBounds().getProportion (juce::Rectangle<float> (0.02f, 0.75f, 0.88f, 0.14f)), "X-PAD FX" },
    };

    for (const auto& p : panels)
    {
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (p.area.toFloat(), 6.0f * scale);
        g.setColour (Colours::outline);
        g.drawRoundedRectangle (p.area.toFloat(), 6.0f * scale, 1.0f);
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (12.0f * scale, juce::Font::bold));
        g.drawText (p.name, p.area.reduced (juce::roundToInt (10 * scale)), juce::Justification::topLeft);
    }

    // Beat indicator next to TAP.
    const auto led = tapButton.getBounds().toFloat().withWidth (10.0f * scale).withHeight (10.0f * scale)
                         .translated (-16.0f * scale, tapButton.getHeight() * 0.5f - 5.0f * scale);
    g.setColour (Colours::outline.interpolatedWith (Colours::accent, beatFlash));
    g.fillEllipse (led);
}

void RtxAudioProcessorEditor::resized()
{
    const auto bounds = getLocalBounds();
    const float scale = getHeight() / 540.0f;
    auto prop = [&] (float x, float y, float w, float h)
    { return bounds.getProportion (juce::Rectangle<float> (x, y, w, h)); };

    // Header controls
    fxOnButton.setBounds (prop (0.30f, 0.025f, 0.10f, 0.065f));
    limiterButton.setBounds (prop (0.41f, 0.025f, 0.10f, 0.065f));
    bpmLabel.setBounds (prop (0.53f, 0.025f, 0.05f, 0.065f));
    bpmSlider.setBounds (prop (0.58f, 0.025f, 0.20f, 0.065f));
    tapButton.setBounds (prop (0.82f, 0.025f, 0.08f, 0.065f));

    // Master wet/dry sits in the Scene FX panel until the Scene knob arrives.
    auto scene = prop (0.30f, 0.12f, 0.40f, 0.60f).reduced (juce::roundToInt (24 * scale));
    mixLabel.setBounds (scene.removeFromBottom (juce::roundToInt (20 * scale)));
    mixKnob.setBounds (scene.withSizeKeepingCentre (std::min (scene.getWidth(), scene.getHeight()),
                                                    std::min (scene.getWidth(), scene.getHeight())));
    mixKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, juce::roundToInt (70 * scale), juce::roundToInt (20 * scale));

    // Meters on the right edge
    auto meters = prop (0.92f, 0.12f, 0.06f, 0.77f);
    auto labels = meters.removeFromBottom (juce::roundToInt (18 * scale));
    const int half = meters.getWidth() / 2;
    inMeter.setBounds (meters.removeFromLeft (half).reduced (2, 0));
    outMeter.setBounds (meters.reduced (2, 0));
    inLabel.setBounds (labels.removeFromLeft (half));
    outLabel.setBounds (labels);

    statusLabel.setBounds (prop (0.02f, 0.91f, 0.96f, 0.07f));
    statusLabel.setFont (juce::FontOptions (13.0f * scale));
}

} // namespace rtx
