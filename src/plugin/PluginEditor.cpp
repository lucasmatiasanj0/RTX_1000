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
    const juce::Colour build      { 0xff2fd3c6 };   // Build Up side (same as accent)
    const juce::Colour breakDown  { 0xffffa53d };   // Break Down side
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
                                       float startAngle, float endAngle, juce::Slider& slider)
{
    const bool bipolar = slider.getProperties()["bipolar"];
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (6.0f);
    const float radius = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float track = std::max (3.0f, radius * 0.09f);
    const float angle = startAngle + pos * (endAngle - startAngle);

    juce::Path bg, value;
    bg.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, endAngle, true);
    const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    value.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f,
                         std::min (from, angle), std::max (from, angle), true);

    const juce::PathStrokeType stroke (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (Colours::outline);
    g.strokePath (bg, stroke);
    if (std::abs (angle - from) > 0.01f)
    {
        g.setColour (bipolar && angle < from ? Colours::breakDown : Colours::accent);
        g.strokePath (value, stroke);
    }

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

// ------------------------------------------------------------------ X-Pad strip

void XPadStrip::setRolling (int zone)
{
    if (zone != rolling)
    {
        rolling = zone;
        repaint();
    }
}

int XPadStrip::zoneAt (int x) const
{
    return juce::jlimit (0, fx::XPadFx::kNumDivisions - 1, x * fx::XPadFx::kNumDivisions / std::max (1, getWidth()));
}

void XPadStrip::setHeld (int zone)
{
    if (zone == held)
        return;
    held = zone;
    if (onTouch) onTouch (held);
    repaint();
}

void XPadStrip::setLatch (bool shouldLatch)
{
    if (shouldLatch != latch)
    {
        latch = shouldLatch;
        stop(); // switching modes never leaves a roll running
    }
}

void XPadStrip::toggleZone (int zone) { setHeld (zone == held ? -1 : zone); }
void XPadStrip::stop() { setHeld (-1); }

void XPadStrip::mouseDown (const juce::MouseEvent& e)
{
    if (latch)
        toggleZone (zoneAt (e.x));
    else
        setHeld (zoneAt (e.x));
}

void XPadStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (! latch)
        setHeld (zoneAt (e.x));
}

void XPadStrip::mouseUp (const juce::MouseEvent&)
{
    if (! latch)
        setHeld (-1);
}

void XPadStrip::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (bounds, 5.0f);

    const float zoneW = bounds.getWidth() / static_cast<float> (fx::XPadFx::kNumDivisions);
    g.setFont (juce::FontOptions (std::max (11.0f, bounds.getHeight() * 0.28f), juce::Font::bold));

    for (int z = 0; z < fx::XPadFx::kNumDivisions; ++z)
    {
        const auto zone = juce::Rectangle<float> (bounds.getX() + zoneW * static_cast<float> (z), bounds.getY(), zoneW, bounds.getHeight()).reduced (2.0f);
        const bool active = z == rolling || z == held;
        g.setColour (active ? Colours::accent : Colours::panel.brighter (0.05f));
        g.fillRoundedRectangle (zone, 4.0f);
        g.setColour (active ? Colours::background : Colours::dim);
        g.drawText (fx::XPadFx::rollNames[static_cast<std::size_t> (z)], zone, juce::Justification::centred);
    }

    g.setColour (Colours::outline);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 5.0f, 1.0f);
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

    linkButton.setClickingTogglesState (true);
    linkButton.setTooltip ("Follow rekordbox's BPM and beat via Ableton Link (press LINK in rekordbox too)");
    addAndMakeVisible (linkButton);
    linkOffsetSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 24);
    linkOffsetSlider.setTooltip ("Link sync offset: if the X-Pad hits land early, raise it; if late, lower it");
    addAndMakeVisible (linkOffsetSlider);
    autoSyncButton.setTooltip ("SYNC (A): listens to the kick drum for a few beats and lines the beat grid up with it");
    autoSyncButton.onClick = [this] { startAutoSync(); };
    addAndMakeVisible (autoSyncButton);

    autoBpmButton.setClickingTogglesState (true);
    autoBpmButton.setTooltip ("AUTO BPM: detect the tempo from the music and keep the beat grid on its kick. "
                              "Change tempo freely in rekordbox; RTX-1000 follows. TAP switches it off.");
    addAndMakeVisible (autoBpmButton);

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

    // Scene FX: knob left = Break Down, right = Build Up, centre = no effect.
    sceneKnob.getProperties().set ("bipolar", true);
    sceneKnob.setDoubleClickReturnValue (true, 0.0);
    sceneKnob.setTooltip ("Scene FX depth. Left = Break Down, right = Build Up. Double-click or Esc to centre; arrow keys nudge.");
    addAndMakeVisible (sceneKnob);

    sceneOnButton.setClickingTogglesState (true);
    sceneOnButton.setTooltip ("Scene FX on/off (S)");
    addAndMakeVisible (sceneOnButton);

    autoBuildButton.setTooltip ("Ramp to full Build Up over LENGTH beats, then hold (B). Click again to stop.");
    autoBreakButton.setTooltip ("Ramp to full Break Down over LENGTH beats, then hold (N). Click again to stop.");
    autoBuildButton.onClick = [this] { toggleAuto (1); };
    autoBreakButton.onClick = [this] { toggleAuto (-1); };
    addAndMakeVisible (autoBuildButton);
    addAndMakeVisible (autoBreakButton);

    for (auto* b : { &buildBox, &breakBox, &lengthBox })
        addAndMakeVisible (b);

    for (auto* l : { &buildLabel, &breakLabel, &lengthLabel })
    {
        l->setJustificationType (juce::Justification::centred);
        l->setBorderSize ({});
        addAndMakeVisible (l);
    }

    // Isolate FX
    isoOnButton.setClickingTogglesState (true);
    isoOnButton.setTooltip ("Isolate FX on/off (I)");
    addAndMakeVisible (isoOnButton);
    addAndMakeVisible (isoFxBox);
    addAndMakeVisible (isoDivBox);

    const char* bandNames[] = { "LOW", "MID", "HI" };
    for (std::size_t b = 0; b < 3; ++b)
    {
        auto& k = isoKnobs[b];
        k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 18);
        k.setDoubleClickReturnValue (true, 0.0);
        k.getProperties().set ("bipolar", true); // 0 dB sits at the top (skewed range)
        k.setTooltip (juce::String (bandNames[b]) + " level: kill to +6 dB. Double-click for 0 dB; key "
                      + juce::String (static_cast<int> (b) + 1) + " toggles kill.");
        addAndMakeVisible (k);

        auto& sel = isoSelectButtons[b];
        sel.setButtonText ("FX");
        sel.setClickingTogglesState (true);
        sel.setTooltip (juce::String ("Apply the isolate effect to the ") + bandNames[b] + " band");
        addAndMakeVisible (sel);

        auto& lab = isoBandLabels[b];
        lab.setText (bandNames[b], juce::dontSendNotification);
        lab.setJustificationType (juce::Justification::centred);
        lab.setBorderSize ({});
        addAndMakeVisible (lab);
    }

    isoAmountKnob.getProperties().set ("bipolar", true);
    isoAmountKnob.setDoubleClickReturnValue (true, 0.0);
    isoAmountKnob.setTooltip ("Isolate effect amount on the selected bands. Cut/Add: left cuts, right adds. "
                              "Trans: left inverts the rhythm.");
    addAndMakeVisible (isoAmountKnob);
    for (auto* l : { &isoAmountLabel, &isoDivLabel })
    {
        l->setJustificationType (juce::Justification::centred);
        l->setBorderSize ({});
        addAndMakeVisible (l);
    }

    // X-Pad FX
    xpadOnButton.setClickingTogglesState (true);
    xpadOnButton.setTooltip ("X-Pad FX on/off (X)");
    xpadQuantizeButton.setClickingTogglesState (true);
    xpadQuantizeButton.setTooltip ("On: rolls start on the next beat-grid line. Off: they start at the touch.");
    xpadLatchButton.setClickingTogglesState (true);
    xpadLatchButton.setTooltip ("On: click a zone to start, click it again to stop. Off: rolls only while held.");
    addAndMakeVisible (xpadOnButton);
    addAndMakeVisible (xpadQuantizeButton);
    addAndMakeVisible (xpadLatchButton);
    addAndMakeVisible (xpadSourceBox);

    xpadStrip.setTooltip ("Rolls locked to the beat. Left = 1/1, right = 1/16. LATCH on: click to start, click again to stop. "
                          "Keys 6 7 8 9 0 do the same.");
    xpadStrip.onTouch = [this] (int zone) { stripHeld = zone; updateXPadTouch(); };
    addAndMakeVisible (xpadStrip);

    const char* knobNames[] = { "LEVEL", "PITCH", "DECAY", "FILTER" };
    for (std::size_t k = 0; k < 4; ++k)
    {
        auto& knob = xpadKnobs[k];
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        knob.setPopupDisplayEnabled (true, true, this);
        addAndMakeVisible (knob);

        auto& lab = xpadKnobLabels[k];
        lab.setText (knobNames[k], juce::dontSendNotification);
        lab.setJustificationType (juce::Justification::centred);
        lab.setBorderSize ({});
        addAndMakeVisible (lab);
    }
    xpadKnobs[1].getProperties().set ("bipolar", true);
    xpadKnobs[1].setDoubleClickReturnValue (true, 0.0);

    // Release FX
    releaseOnButton.setClickingTogglesState (true);
    releaseOnButton.setTooltip ("Release FX on/off");
    releaseButton.setTooltip ("Play the release effect and clear every other effect (R)");
    releaseButton.setColour (juce::TextButton::buttonColourId, Colours::breakDown.withAlpha (0.25f));
    releaseButton.setColour (juce::TextButton::buttonOnColourId, Colours::breakDown);
    releaseButton.onClick = [this] { doRelease(); };
    releaseLengthLabel.setJustificationType (juce::Justification::centred);
    releaseLengthLabel.setBorderSize ({});
    for (juce::Component* c : { static_cast<juce::Component*> (&releaseOnButton), static_cast<juce::Component*> (&releaseButton),
                                static_cast<juce::Component*> (&releaseFxBox), static_cast<juce::Component*> (&releaseLengthBox),
                                static_cast<juce::Component*> (&releaseLengthLabel) })
        addAndMakeVisible (c);

    auto& s = processor.getState();

    // ComboBox items must exist before the attachments connect.
    auto fill = [&] (juce::ComboBox& box, const char* id)
    {
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (s.getParameter (id)))
            box.addItemList (choice->choices, 1);
    };
    fill (buildBox, ParamIDs::sceneBuild);
    fill (breakBox, ParamIDs::sceneBreak);
    fill (lengthBox, ParamIDs::sceneLength);
    fill (isoFxBox, ParamIDs::isoFx);
    fill (isoDivBox, ParamIDs::isoTransDiv);
    fill (xpadSourceBox, ParamIDs::xpadSource);
    fill (releaseFxBox, ParamIDs::releaseFx);
    fill (releaseLengthBox, ParamIDs::releaseLength);

    releaseOnAttachment     = std::make_unique<ButtonAttachment> (s, ParamIDs::releaseOn, releaseOnButton);
    releaseFxAttachment     = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (s, ParamIDs::releaseFx, releaseFxBox);
    releaseLengthAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (s, ParamIDs::releaseLength, releaseLengthBox);

    xpadOnAttachment       = std::make_unique<ButtonAttachment> (s, ParamIDs::xpadOn, xpadOnButton);
    xpadQuantizeAttachment = std::make_unique<ButtonAttachment> (s, ParamIDs::xpadQuantize, xpadQuantizeButton);
    xpadLatchAttachment    = std::make_unique<ButtonAttachment> (s, ParamIDs::xpadLatch, xpadLatchButton);
    xpadLatchButton.onClick = [this] { keyHeld = -1; xpadStrip.setLatch (xpadLatchButton.getToggleState()); };
    xpadStrip.setLatch (xpadLatchButton.getToggleState());
    xpadSourceAttachment   = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (s, ParamIDs::xpadSource, xpadSourceBox);
    // The four knobs follow the selected sound.
    xpadSourceBox.onChange = [this] { attachSoundKnobs (xpadSourceBox.getSelectedItemIndex()); };
    attachSoundKnobs (xpadSourceBox.getSelectedItemIndex());

    isoOnAttachment     = std::make_unique<ButtonAttachment> (s, ParamIDs::isoOn, isoOnButton);
    isoAmountAttachment = std::make_unique<SliderAttachment> (s, ParamIDs::isoAmount, isoAmountKnob);
    isoFxAttachment     = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (s, ParamIDs::isoFx, isoFxBox);
    isoDivAttachment    = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (s, ParamIDs::isoTransDiv, isoDivBox);
    for (std::size_t b = 0; b < 3; ++b)
    {
        isoKnobAttachments[b]   = std::make_unique<SliderAttachment> (s, ParamIDs::isoLevel[b], isoKnobs[b]);
        isoSelectAttachments[b] = std::make_unique<ButtonAttachment> (s, ParamIDs::isoSelect[b], isoSelectButtons[b]);
    }

    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    sceneAttachment   = std::make_unique<SliderAttachment> (s, ParamIDs::sceneDepth, sceneKnob);
    sceneOnAttachment = std::make_unique<ButtonAttachment> (s, ParamIDs::sceneOn, sceneOnButton);
    buildAttachment   = std::make_unique<ComboAttachment> (s, ParamIDs::sceneBuild, buildBox);
    breakAttachment   = std::make_unique<ComboAttachment> (s, ParamIDs::sceneBreak, breakBox);
    lengthAttachment  = std::make_unique<ComboAttachment> (s, ParamIDs::sceneLength, lengthBox);

    fxOnAttachment    = std::make_unique<ButtonAttachment> (s, ParamIDs::fxOn, fxOnButton);
    limiterAttachment = std::make_unique<ButtonAttachment> (s, ParamIDs::limiterOn, limiterButton);
    mixAttachment     = std::make_unique<SliderAttachment> (s, ParamIDs::mix, mixKnob);
    bpmAttachment     = std::make_unique<SliderAttachment> (s, ParamIDs::bpm, bpmSlider);
    linkAttachment       = std::make_unique<ButtonAttachment> (s, ParamIDs::linkOn, linkButton);
    autoBpmAttachment    = std::make_unique<ButtonAttachment> (s, ParamIDs::autoBpm, autoBpmButton);
    linkOffsetAttachment = std::make_unique<SliderAttachment> (s, ParamIDs::linkOffset, linkOffsetSlider);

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

    scanForController();
    startTimerHz (30);
}

void RtxAudioProcessorEditor::scanForController()
{
   #if JucePlugin_Build_Standalone
    // Enable the RTX-1000 controller as soon as it is plugged in; no trip to the settings needed.
    // rekordbox keeps the DDJ-FLX4: only devices that look like our Arduino are enabled here.
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
    {
        juce::String found;
        for (const auto& device : juce::MidiInput::getAvailableDevices())
        {
            const bool isController = device.name.containsIgnoreCase ("Leonardo")
                                   || device.name.containsIgnoreCase ("Arduino")
                                   || device.name.containsIgnoreCase ("RTX");
            if (! isController)
                continue;

            if (! holder->deviceManager.isMidiInputDeviceEnabled (device.identifier))
                holder->deviceManager.setMidiInputDeviceEnabled (device.identifier, true);
            found = device.name;
        }
        controllerName = found;
    }
   #endif
}

RtxAudioProcessorEditor::~RtxAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

void RtxAudioProcessorEditor::tap()
{
    // Tapping means "I set the tempo": AUTO BPM steps aside.
    if (autoBpmButton.getToggleState())
        autoBpmButton.setToggleState (false, juce::sendNotificationSync);
    processor.getEngine().requestTap();
}

void RtxAudioProcessorEditor::toggleAuto (int direction)
{
    processor.toggleSceneAuto (direction);
}

void RtxAudioProcessorEditor::toggleKill (int band)
{
    const auto b = static_cast<std::size_t> (band);
    auto& knob = isoKnobs[b];
    if (knob.getValue() <= fx::IsolateFx::kKillDb)
    {
        knob.setValue (isoPreKillDb[b], juce::sendNotificationSync);
    }
    else
    {
        isoPreKillDb[b] = static_cast<float> (knob.getValue());
        knob.setValue (fx::IsolateFx::kKillDb, juce::sendNotificationSync);
    }
}

void RtxAudioProcessorEditor::attachSoundKnobs (int source)
{
    for (auto& a : xpadKnobAttachments)
        a.reset();

    const bool isSound = source >= 0 && source < fx::XPadFx::kNumSounds;
    for (auto& k : xpadKnobs)
        k.setEnabled (isSound);
    if (! isSound)
        return; // Beat Repeat has no per-sound settings

    auto& s = processor.getState();
    const auto i = static_cast<std::size_t> (source);
    xpadKnobAttachments[0] = std::make_unique<SliderAttachment> (s, ParamIDs::xpadLevel[i], xpadKnobs[0]);
    xpadKnobAttachments[1] = std::make_unique<SliderAttachment> (s, ParamIDs::xpadPitch[i], xpadKnobs[1]);
    xpadKnobAttachments[2] = std::make_unique<SliderAttachment> (s, ParamIDs::xpadDecay[i], xpadKnobs[2]);
    xpadKnobAttachments[3] = std::make_unique<SliderAttachment> (s, ParamIDs::xpadFilter[i], xpadKnobs[3]);
}

void RtxAudioProcessorEditor::startAutoSync()
{
    processor.getEngine().requestPhaseMeasure();
    autoSyncRunning = true;
    syncMessage = "SYNC: listening for the kick...";
    syncMessageUntil = juce::Time::getMillisecondCounter() + 60000;
}

void RtxAudioProcessorEditor::updateAutoSync()
{
    if (! autoSyncRunning)
        return;

    auto& engine = processor.getEngine();
    const auto state = engine.getPhaseMeasureState();
    if (state == Engine::PhaseMeasure::measuring || state == Engine::PhaseMeasure::idle)
        return;

    autoSyncRunning = false;
    syncMessageUntil = juce::Time::getMillisecondCounter() + 8000;

    if (state == Engine::PhaseMeasure::failed)
    {
        syncMessage = "SYNC: no steady kick found - try again on a part with a clear four-on-the-floor kick";
        return;
    }

    const double phase = engine.getMeasuredPhase();       // kicks after our lines, in beats
    const double beatMs = 60000.0 / std::max (engine.getDisplayedBpm(), 1.0);
    const double shiftMs = phase * beatMs;

    if (engine.isAutoTempoActive())
    {
        // AUTO BPM applies its own phase corrections; just report.
        syncMessage = "SYNC: kick found " + juce::String (juce::roundToInt (shiftMs)) + " ms off - AUTO BPM keeps the grid on it";
    }
    else if (processor.isLinkFollowing())
    {
        // Link: move our grid later by the measured amount via the sync offset.
        if (auto* p = processor.getState().getParameter (ParamIDs::linkOffset))
        {
            const auto current = processor.getState().getRawParameterValue (ParamIDs::linkOffset)->load();
            const auto wanted = juce::jlimit (-250.0f, 250.0f, current + static_cast<float> (shiftMs));
            p->setValueNotifyingHost (p->convertTo0to1 (wanted));
            syncMessage = "SYNC: grid moved " + juce::String (juce::roundToInt (shiftMs)) + " ms (offset now "
                        + juce::String (juce::roundToInt (wanted)) + " ms)";
        }
    }
    else
    {
        engine.requestNudge (-phase);
        syncMessage = "SYNC: grid moved " + juce::String (juce::roundToInt (shiftMs)) + " ms onto the kick";
    }
}

void RtxAudioProcessorEditor::doRelease()
{
    // The processor clears X-Pad too; drop any latched zone or keyboard hold so it doesn't restart.
    keyHeld = -1;
    xpadStrip.stop();
    processor.triggerRelease();
}

void RtxAudioProcessorEditor::updateXPadTouch()
{
    // The mouse on the strip wins over the keyboard.
    processor.getXPadFx().touch (stripHeld >= 0 ? stripHeld : keyHeld);
}

bool RtxAudioProcessorEditor::keyStateChanged (bool)
{
    constexpr int keys[] = { '6', '7', '8', '9', '0' };

    if (xpadLatchButton.getToggleState())
    {
        // Latch mode toggles in keyPressed; here we only notice keys being let go.
        for (std::size_t z = 0; z < latchKeyDown.size(); ++z)
            if (! juce::KeyPress::isKeyCurrentlyDown (keys[z]))
                latchKeyDown[z] = false;
        return false;
    }

    // Keys 6 7 8 9 0 hold strip zones 1/1 .. 1/16 (the rightmost held key wins).
    int zone = -1;
    for (int z = 0; z < 5; ++z)
        if (juce::KeyPress::isKeyCurrentlyDown (keys[z]))
            zone = z;

    if (zone == keyHeld)
        return false;

    keyHeld = zone;
    updateXPadTouch();
    return true;
}

void RtxAudioProcessorEditor::nudgeScene (float delta)
{
    sceneKnob.setValue (juce::jlimit (-1.0, 1.0, sceneKnob.getValue() + delta), juce::sendNotificationSync);
}

bool RtxAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (c == 'b') { toggleAuto (1); return true; }
    if (c == 'n') { toggleAuto (-1); return true; }
    if (c == 's') { sceneOnButton.triggerClick(); return true; }
    if (c == 'i') { isoOnButton.triggerClick(); return true; }
    if (c >= '1' && c <= '3') { toggleKill (static_cast<int> (c - '1')); return true; }
    if (c == 'x') { xpadOnButton.triggerClick(); return true; }
    if (c == 'r') { doRelease(); return true; }
    if (c == 'a') { startAutoSync(); return true; }
    if ((c >= '6' && c <= '9') || c == '0')
    {
        // Latch: press once to start that zone, again to stop. Hold mode: see keyStateChanged.
        const int zone = c == '0' ? 4 : static_cast<int> (c - '6');
        auto& down = latchKeyDown[static_cast<std::size_t> (zone)];
        if (xpadLatchButton.getToggleState() && ! key.getModifiers().isAnyModifierKeyDown() && ! down)
        {
            down = true; // auto-repeat while held does nothing more
            xpadStrip.toggleZone (zone);
        }
        return true;
    }
    if (key == juce::KeyPress::rightKey) { nudgeScene (0.05f); return true; }
    if (key == juce::KeyPress::leftKey)  { nudgeScene (-0.05f); return true; }
    if (key == juce::KeyPress::escapeKey)
    {
        processor.getSceneFx().requestAuto (fx::SceneFx::AutoRequest::cancel);
        sceneKnob.setValue (0.0, juce::sendNotificationSync);
        return true;
    }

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

            // Cue routed through us too = headphones and speakers take the same path (in sync).
            const bool cueInSync = processor.getMainBusNumOutputChannels() >= 4
                                && device->getActiveInputChannels().countNumberOfSetBits() >= 4
                                && device->getActiveOutputChannels().countNumberOfSetBits() >= 4;

            return device->getTypeName() + " | " + juce::String (sr / 1000.0, 1) + " kHz | buffer "
                 + juce::String (buffer) + " | round-trip " + juce::String (ms, 2) + " ms (driver-reported)"
                 + (cueInSync ? " | cue in sync" : " | cue NOT routed through RTX-1000");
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

    if (--controllerScanCountdown <= 0)
    {
        controllerScanCountdown = 60; // every 2 s at 30 Hz: picks up hot-plugging
        scanForController();
    }

    const auto activity = processor.getMidiActivity();
    if (activity != lastMidiActivity)
    {
        lastMidiActivity = activity;
        midiFlashFrames = 6;
    }
    else if (midiFlashFrames > 0)
    {
        --midiFlashFrames;
    }

    juce::String controllerText;
    if (controllerName.isNotEmpty())
        controllerText = " | " + controllerName + (midiFlashFrames > 0 ? " [MIDI]" : "");
    else if (midiFlashFrames > 0)
        controllerText = " | [MIDI]";

    const float limiterGr = juce::Decibels::gainToDecibels (engine.getLimiterGain());
    updateAutoSync();
    autoSyncButton.setToggleState (autoSyncRunning, juce::dontSendNotification);

    juce::String linkText;
    if (engine.isAutoTempoActive())
        linkText = engine.isTempoLocked() ? " | AUTO BPM: locked " + juce::String (engine.getDisplayedBpm(), 2)
                                          : " | AUTO BPM: listening...";
   #if RTX_WITH_LINK
    if (processor.isLinkFollowing())
        linkText += " | LINK: following " + juce::String (engine.getDisplayedBpm(), 1) + " BPM";
    else if (processor.isLinkEnabled())
        linkText += processor.getLinkPeers() > 0 ? " | LINK: connected, starting" : " | LINK: waiting for rekordbox";
   #endif

    if (juce::Time::getMillisecondCounter() < syncMessageUntil)
        linkText += " | " + syncMessage;

    statusLabel.setText (describeLatency() + linkText
                             + " | CPU " + juce::String (juce::roundToInt (processor.getCpuLoad() * 100.0f)) + " %"
                             + (limiterGr < -0.05f ? " | limiting " + juce::String (limiterGr, 1) + " dB" : juce::String())
                             + (engine.isFullyBypassed() ? " | TRUE BYPASS" : "")
                             + controllerText,
                         juce::dontSendNotification);

    const int autoDir = processor.getSceneFx().getAutoDirection();
    autoBuildButton.setToggleState (autoDir > 0, juce::dontSendNotification);
    autoBreakButton.setToggleState (autoDir < 0, juce::dontSendNotification);

    xpadStrip.setRolling (processor.getXPadFx().getDisplayedDivision());
    releaseButton.setToggleState (processor.getReleaseFx().isActive(), juce::dontSendNotification);

    repaint (tapButton.getBounds().expanded (juce::roundToInt (32.0f * getHeight() / 540.0f)));
    repaint (sceneKnob.getBounds().expanded (8));
}

void RtxAudioProcessorEditor::paintOverChildren (juce::Graphics& g)
{
    // Outer ring: the depth actually applied (follows auto mode, which the knob doesn't).
    const float depth = processor.getSceneFx().getDisplayedDepth();
    if (std::abs (depth) < 0.001f)
        return;

    const auto area = sceneKnob.getBounds().toFloat();
    const float textBox = static_cast<float> (sceneKnob.getTextBoxHeight());
    const auto knobArea = area.withTrimmedBottom (textBox).reduced (6.0f);
    const float radius = std::min (knobArea.getWidth(), knobArea.getHeight()) * 0.5f + 4.0f;
    const auto centre = knobArea.getCentre();

    const auto params = sceneKnob.getRotaryParameters();
    const float mid = (params.startAngleRadians + params.endAngleRadians) * 0.5f;
    const float angle = mid + depth * (params.endAngleRadians - params.startAngleRadians) * 0.5f;

    juce::Path ring;
    ring.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, std::min (mid, angle), std::max (mid, angle), true);
    g.setColour ((depth > 0.0f ? Colours::build : Colours::breakDown).withAlpha (0.55f));
    g.strokePath (ring, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void RtxAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);

    const float scale = getHeight() / 540.0f;
    auto header = getLocalBounds().removeFromTop (juce::roundToInt (48 * scale));
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (22.0f * scale, juce::Font::bold));
    g.drawText ("RTX-1000", header.reduced (juce::roundToInt (16 * scale), 0), juce::Justification::centredLeft);

    const struct { juce::Rectangle<int> area; const char* name; } panels[] = {
        { getLocalBounds().getProportion (juce::Rectangle<float> (0.02f, 0.12f, 0.26f, 0.56f)), "ISOLATE FX" },
        { getLocalBounds().getProportion (juce::Rectangle<float> (0.30f, 0.12f, 0.40f, 0.56f)), "SCENE FX" },
        { getLocalBounds().getProportion (juce::Rectangle<float> (0.72f, 0.12f, 0.18f, 0.56f)), "RELEASE FX" },
        { getLocalBounds().getProportion (juce::Rectangle<float> (0.02f, 0.70f, 0.88f, 0.19f)), "X-PAD FX" },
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
    linkButton.setBounds (prop (0.155f, 0.025f, 0.048f, 0.065f));
    linkOffsetSlider.setBounds (prop (0.205f, 0.025f, 0.082f, 0.065f));
    autoSyncButton.setBounds (prop (0.29f, 0.025f, 0.057f, 0.065f));
    linkOffsetSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, juce::roundToInt (56 * scale), juce::roundToInt (24 * scale));
    fxOnButton.setBounds (prop (0.35f, 0.025f, 0.08f, 0.065f));
    limiterButton.setBounds (prop (0.44f, 0.025f, 0.08f, 0.065f));
    bpmLabel.setBounds (prop (0.53f, 0.025f, 0.05f, 0.065f));
    bpmSlider.setBounds (prop (0.575f, 0.025f, 0.165f, 0.065f));
    autoBpmButton.setBounds (prop (0.745f, 0.025f, 0.06f, 0.065f));
    tapButton.setBounds (prop (0.835f, 0.025f, 0.07f, 0.065f));

    // Isolate FX panel
    {
        auto iso = prop (0.02f, 0.12f, 0.26f, 0.56f).reduced (juce::roundToInt (12 * scale));
        iso.removeFromTop (juce::roundToInt (16 * scale)); // panel title

        const int rowH = juce::roundToInt (26 * scale);
        const int labelH = juce::roundToInt (16 * scale);
        const int gap = juce::roundToInt (6 * scale);

        auto top = iso.removeFromTop (rowH);
        isoOnButton.setBounds (top.removeFromLeft (top.getWidth() / 3).reduced (2, 0));
        top.removeFromLeft (gap);
        isoFxBox.setBounds (top.reduced (2, 0));
        iso.removeFromTop (gap);

        auto bandLabels = iso.removeFromTop (labelH);
        auto knobs = iso.removeFromTop (juce::roundToInt (iso.getHeight() * 0.42f));
        auto selects = iso.removeFromTop (rowH);
        iso.removeFromTop (gap);

        const int col = knobs.getWidth() / 3;
        for (std::size_t b = 0; b < 3; ++b)
        {
            isoBandLabels[b].setBounds (bandLabels.removeFromLeft (col));
            isoKnobs[b].setBounds (knobs.removeFromLeft (col));
            isoKnobs[b].setTextBoxStyle (juce::Slider::TextBoxBelow, false, col - 4, juce::roundToInt (18 * scale));
            isoSelectButtons[b].setBounds (selects.removeFromLeft (col).reduced (3, 0));
        }

        auto amountArea = iso.removeFromLeft (iso.getWidth() / 2);
        isoAmountLabel.setBounds (amountArea.removeFromBottom (labelH));
        const int side = std::min (amountArea.getWidth(), amountArea.getHeight());
        isoAmountKnob.setBounds (amountArea.withSizeKeepingCentre (side, side));
        isoAmountKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, juce::roundToInt (56 * scale), juce::roundToInt (18 * scale));

        auto divArea = iso.withSizeKeepingCentre (iso.getWidth() - 8, rowH + labelH);
        isoDivLabel.setBounds (divArea.removeFromTop (labelH));
        isoDivBox.setBounds (divArea);
    }

    // Scene FX panel
    {
        auto scene = prop (0.30f, 0.12f, 0.40f, 0.56f).reduced (juce::roundToInt (12 * scale));
        scene.removeFromTop (juce::roundToInt (16 * scale)); // panel title

        const int rowH = juce::roundToInt (26 * scale);
        const int labelH = juce::roundToInt (16 * scale);
        const int third = scene.getWidth() / 3;

        auto labels = scene.removeFromTop (labelH);
        breakLabel.setBounds (labels.removeFromLeft (third));
        buildLabel.setBounds (labels.removeFromRight (third));

        auto top = scene.removeFromTop (rowH);
        breakBox.setBounds (top.removeFromLeft (third).reduced (4, 0));
        buildBox.setBounds (top.removeFromRight (third).reduced (4, 0));
        sceneOnButton.setBounds (top.reduced (juce::roundToInt (20 * scale), 0));

        auto bottom = scene.removeFromBottom (rowH);
        auto bottomLabels = scene.removeFromBottom (labelH);
        autoBreakButton.setBounds (bottom.removeFromLeft (third).reduced (4, 0));
        autoBuildButton.setBounds (bottom.removeFromRight (third).reduced (4, 0));
        lengthBox.setBounds (bottom.reduced (4, 0));
        bottomLabels.removeFromLeft (third);
        lengthLabel.setBounds (bottomLabels.removeFromLeft (third));

        const int side = std::min (scene.getWidth(), scene.getHeight());
        sceneKnob.setBounds (scene.withSizeKeepingCentre (side, side).reduced (juce::roundToInt (4 * scale)));
        sceneKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, juce::roundToInt (110 * scale), juce::roundToInt (20 * scale));
    }

    // Release FX panel: [ON | effect] [LENGTH] [RELEASE] and the master wet/dry below.
    {
        auto release = prop (0.72f, 0.12f, 0.18f, 0.56f).reduced (juce::roundToInt (12 * scale));
        release.removeFromTop (juce::roundToInt (16 * scale)); // panel title

        const int rowH = juce::roundToInt (24 * scale);
        const int gap = juce::roundToInt (6 * scale);

        auto top = release.removeFromTop (rowH);
        releaseOnButton.setBounds (top.removeFromLeft (top.getWidth() / 4).reduced (2, 0));
        top.removeFromLeft (gap / 2);
        releaseFxBox.setBounds (top.reduced (2, 0));
        release.removeFromTop (gap);

        auto lengthRow = release.removeFromTop (rowH);
        releaseLengthLabel.setBounds (lengthRow.removeFromLeft (lengthRow.getWidth() / 3));
        releaseLengthBox.setBounds (lengthRow.reduced (2, 0));
        release.removeFromTop (gap);

        releaseButton.setBounds (release.removeFromTop (juce::roundToInt (44 * scale)).reduced (2, 0));
        release.removeFromTop (gap);

        auto knob = release;
        mixLabel.setBounds (knob.removeFromBottom (juce::roundToInt (16 * scale)));
        const int side = std::min (knob.getWidth(), knob.getHeight());
        mixKnob.setBounds (knob.withSizeKeepingCentre (side, side));
        mixKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, juce::roundToInt (60 * scale), juce::roundToInt (18 * scale));
    }

    // X-Pad FX panel: [title / ON QUANTIZE / sound] [strip] [level pitch decay filter]
    {
        auto xp = prop (0.02f, 0.70f, 0.88f, 0.19f).reduced (juce::roundToInt (10 * scale));
        const int gap = juce::roundToInt (10 * scale);
        const int rowH = juce::roundToInt (24 * scale);

        auto left = xp.removeFromLeft (juce::roundToInt (xp.getWidth() * 0.20f));
        left.removeFromTop (juce::roundToInt (18 * scale)); // panel title
        auto buttons = left.removeFromTop (rowH);
        const int bw = buttons.getWidth();
        xpadOnButton.setBounds (buttons.removeFromLeft (bw / 5).reduced (2, 0));
        xpadQuantizeButton.setBounds (buttons.removeFromLeft (bw * 9 / 20).reduced (2, 0));
        xpadLatchButton.setBounds (buttons.reduced (2, 0));
        left.removeFromTop (juce::roundToInt (6 * scale));
        xpadSourceBox.setBounds (left.removeFromTop (rowH).reduced (2, 0));

        xp.removeFromLeft (gap);
        auto knobs = xp.removeFromRight (juce::roundToInt (xp.getWidth() * 0.36f));
        xp.removeFromRight (gap);
        xpadStrip.setBounds (xp);

        const int col = knobs.getWidth() / 4;
        const int labelH = juce::roundToInt (14 * scale);
        for (std::size_t k = 0; k < 4; ++k)
        {
            auto c = knobs.removeFromLeft (col);
            xpadKnobLabels[k].setBounds (c.removeFromBottom (labelH));
            const int side = std::min (c.getWidth(), c.getHeight());
            xpadKnobs[k].setBounds (c.withSizeKeepingCentre (side, side));
        }
    }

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
