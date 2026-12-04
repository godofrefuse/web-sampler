#include "MainShared.h"

// MainComponent: The metronome, tempo box, meter, and the grids that follow the tempo.

void MainComponent::MetronomeKnob::setOn (bool next)
{
    if (on == next)
        return;

    on = next;
    repaint();
}

void MainComponent::MetronomeKnob::setLevel (float next)
{
    next = juce::jlimit (0.0f, 1.0f, next);

    if (std::abs (level - next) < 0.0005f)
        return;

    level = next;
    repaint();
}

void MainComponent::MetronomeKnob::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (1.0f);
    FlatKnobLook look;
    look.hot = isMouseOverOrDragging();
    look.dimmed = ! on;
    paintFlatKnob (g, area.withSizeKeepingCentre (juce::jmin (area.getWidth(), area.getHeight()),
                                                  juce::jmin (area.getWidth(), area.getHeight())), level, look);
}

void MainComponent::MetronomeKnob::mouseDown (const juce::MouseEvent& event)
{
    if (event.getNumberOfClicks() >= 2)
    {
        doubled = true;

        if (toggled)
        {
            toggled = false;
            on = ! on;
            repaint();

            if (onToggle)
                onToggle (on);
        }

        level = 0.46f;
        repaint();
        lastClick = 0;

        if (onLevel)
            onLevel (level);

        if (onCommit)
            onCommit();

        return;
    }

    doubled = false;
    dragged = false;
    dragOrigin = level;
}

void MainComponent::MetronomeKnob::mouseDrag (const juce::MouseEvent& event)
{
    if (doubled)
        return;

    const int movedX = event.getDistanceFromDragStartX();
    const int movedY = event.getDistanceFromDragStartY();

    if (std::abs (movedX) >= 3 || std::abs (movedY) >= 3)
        dragged = true;

    if (! dragged)
        return;

    const float next = juce::jlimit (0.0f, 1.0f, dragOrigin - (float) movedY / 140.0f);

    if (std::abs (next - level) < 0.0005f)
        return;

    level = next;
    repaint();

    if (! on)
    {
        on = true;

        if (onToggle)
            onToggle (true);
    }

    if (onLevel)
        onLevel (level);
}

void MainComponent::MetronomeKnob::mouseUp (const juce::MouseEvent& event)
{
    if (doubled)
    {
        doubled = false;
        return;
    }

    const int travel = juce::jmax (std::abs (event.getDistanceFromDragStartX()),
                                    std::abs (event.getDistanceFromDragStartY()));
    const auto now = juce::Time::getMillisecondCounter();
    const bool tap = ! dragged && travel < 8;

    if (tap && toggled && lastClick != 0
        && now - lastClick <= (juce::uint32) juce::MouseEvent::getDoubleClickTimeout())
    {
        lastClick = 0;
        toggled = false;
        on = ! on;
        level = 0.46f;
        repaint();

        if (onToggle)
            onToggle (on);

        if (onLevel)
            onLevel (level);

        if (onCommit)
            onCommit();

        return;
    }

    if (dragged)
    {
        lastClick = 0;
        toggled = false;

        if (onCommit)
            onCommit();

        return;
    }

    on = ! on;
    repaint();
    toggled = true;
    lastClick = now;

    if (onToggle)
        onToggle (on);
}

void MainComponent::TempoBox::mouseDown (const juce::MouseEvent&)
{
    dragged = false;
    const auto text = getText().trim();
    const double typed = text.getDoubleValue();
    origin = text.isNotEmpty() && std::isfinite (typed) && typed > 0.0 ? typed : shown;
}

void MainComponent::TempoBox::mouseDrag (const juce::MouseEvent& event)
{
    if (std::abs (event.getDistanceFromDragStartY()) < 3)
        return;

    dragged = true;
    const double next = clampTempo (origin - (double) event.getDistanceFromDragStartY() * 0.1);

    if (onScrub)
        onScrub (next, false);
}

void MainComponent::TempoBox::mouseUp (const juce::MouseEvent& event)
{
    if (dragged)
    {
        if (onScrub)
            onScrub (shown, true);

        return;
    }

    juce::TextEditor::mouseDown (event);
    juce::TextEditor::mouseUp (event);
}

void MainComponent::setMetronomeTempo (double bpm, bool store)
{
    bpm = clampTempo (bpm);
    metronomeBpm = bpm;
    tempoBox.shown = bpm;
    tempoBox.setText (tempoLabel (bpm), juce::dontSendNotification);
    outputLevel.setMetronomeBpm (bpm);
    outputLevel.setDrumBpm (bpm);
    fxPanel.setTempo (bpm);

    if (! store)
        return;

    storeDoubleProperty ("metronomeBpm", bpm);

    if (metronomeKnob.isOn())
        setStatus ("Metronome at " + tempoLabel (bpm) + ".");
}

void MainComponent::applyMetronomeBpm()
{
    const auto typed = tempoBox.getText().trim();
    double bpm = typed.getDoubleValue();

    if (typed.isEmpty() || ! std::isfinite (bpm) || bpm <= 0.0)
        bpm = 120.0;

    setMetronomeTempo (bpm, true);
}

void MainComponent::applyMeter()
{
    int beats = beatsBox.getText().trim().getIntValue();
    int unit = nearestMeterUnit (unitBox.getText().trim().getIntValue());

    if (beats < 1)
        beats = meterBeats;

    beats = juce::jlimit (1, 12, beats);

    const int drumGrid = gridThatFits (beats, unit, gridDivision);
    const int rollGrid = gridThatFits (beats, unit, rollGridDivision);

    if (drumGrid == 0 || rollGrid == 0)
    {
        beatsBox.setText (juce::String (meterBeats), juce::dontSendNotification);
        unitBox.setText (juce::String (meterUnit), juce::dontSendNotification);
        setStatus ("That time signature does not fit the grid.");
        return;
    }

    meterBeats = beats;
    meterUnit = unit;
    gridDivision = drumGrid;
    rollGridDivision = rollGrid;
    beatsBox.setText (juce::String (beats), juce::dontSendNotification);
    unitBox.setText (juce::String (unit), juce::dontSendNotification);
    outputLevel.setMeter (beats, unit);
    drumRack.setMeter (beats, unit, drumGrid);
    keyboard.setMeter (beats, unit, rollGrid);
    drumRack.sequencePanel()->repaint();
    keyboard.rollPanel()->repaint();
    storeIntProperty ("meterBeats", beats);
    storeIntProperty ("meterUnit", unit);
    storeIntProperty ("gridDivision", drumGrid);
    storeIntProperty ("rollGrid", rollGrid);
    setStatus (juce::String (beats) + "/" + juce::String (unit));
}

void MainComponent::applyDrumGrid (int grid)
{
    if (grid != 1 && grid != 4 && grid != 8 && grid != 16 && grid != 32 && grid != DrumRack::noGrid)
        return;

    if (gridThatFits (meterBeats, meterUnit, grid) != grid)
    {
        setStatus ("That grid does not fit the time signature.");
        return;
    }

    gridDivision = grid;
    drumRack.setMeter (meterBeats, meterUnit, grid, true);
    storeIntProperty ("gridDivision", grid);
    setStatus (grid == DrumRack::noGrid ? juce::String ("Sequencer grid off. Steps can start and end anywhere.")
                                        : "Sequencer grid 1/" + juce::String (grid) + ".");
}

void MainComponent::applyRollGrid (int grid)
{
    if (grid != 1 && grid != 4 && grid != 8 && grid != 16 && grid != 32 && grid != KeyboardSynth::noGrid)
        return;

    if (gridThatFits (meterBeats, meterUnit, grid) != grid)
    {
        setStatus ("That grid does not fit the time signature.");
        return;
    }

    rollGridDivision = grid;
    keyboard.setMeter (meterBeats, meterUnit, grid, true);
    storeIntProperty ("rollGrid", grid);
    setStatus (grid == KeyboardSynth::noGrid ? juce::String ("Piano roll grid off. Draw a note as long or short as you like.")
                                             : "Piano roll grid 1/" + juce::String (grid) + ".");
}

MainComponent::TunerPanel::TunerPanel()
{
    setOpaque (true);
    addAndMakeVisible (pitchCaption);
    pitchCaption.setText ("A", juce::dontSendNotification);
    pitchCaption.setFont (juce::FontOptions (14.5f));
    pitchCaption.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
    pitchCaption.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    pitchCaption.setJustificationType (juce::Justification::centredRight);
    const int pitches[] = { 432, 434, 436, 438, 440, 442, 444, 446, 448 };

    for (int hz : pitches)
        pitchBox.addItem (juce::String (hz), hz);

    pitchBox.setSelectedId (440, juce::dontSendNotification);
    addAndMakeVisible (pitchBox);
    sourceBox.addItem ("Auto", 1);
    {
        const auto names = LiveTaps::sourceNames();

        for (int index = 0; index < names.size(); ++index)
            if (index != LiveTaps::synth)
                sourceBox.addItem (names[index], index + 2);
    }
    sourceBox.setSelectedId (1, juce::dontSendNotification);
    sourceBox.setTooltip ("What the tuner listens to. Auto follows the Sampler or piano roll while they play, "
                          "the microphone while it is open, and the selected clip otherwise.");
    sourceBox.setMouseClickGrabsKeyboardFocus (false);
    addAndMakeVisible (sourceBox);
    addAndMakeVisible (keyReadout);
    keyReadout.setFont (juce::FontOptions (14.5f));
    keyReadout.setColour (juce::Label::textColourId, juce::Colour (0xffd4d6dc));
    keyReadout.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    keyReadout.setJustificationType (juce::Justification::centredRight);
    keyReadout.setText ("Key  -", juce::dontSendNotification);

    for (auto* button : { &tunerMode, &autoMode })
    {
        styleMetaButton (*button);
        button->setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
        button->setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
        button->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    styleMetaButton (powerButton);
    powerButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    powerButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    powerButton.setMouseClickGrabsKeyboardFocus (false);
    powerButton.setClickingTogglesState (true);
    powerButton.setToggleState (true, juce::dontSendNotification);
    powerButton.onClick = [this]
    {
        powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");

        if (onPower)
            onPower (powerButton.getToggleState());
    };
    addAndMakeVisible (powerButton);
    powerButton.setTooltip ("Turn the tuner on or off. Off, it stops listening.");
    tunerMode.setToggleState (true, juce::dontSendNotification);
    tunerMode.setTooltip ("Tuner. Reads the note of what is playing: the selected clip, an instrument, or the microphone.");
    autoMode.setTooltip ("Auto-Tune. Tunes your microphone to a key and scale as you sing.");
}
