#include "MainShared.h"

// MainComponent: The FX, Glitch, and Vocoder panels.

void MainComponent::FxPanel::arm (CompKnob& knob)
{
    knob.onBegin = [this] { if (! quiet && onBegin) onBegin(); };
    knob.onCommit = [this] { if (! quiet && onEnd) onEnd(); };
    knob.onChange = [this, target = &knob] (float value)
    {
        if (quiet)
            return;

        if (target == &aKnob && ((shown == 2 && delay.sync) || (shown == 3 && chorus.rateSync)))
        {
            const float snapped = delayDivisionStored (delayDivisionIndex (value));

            if (std::abs (value - snapped) > 1.0e-4f)
            {
                quiet = true;
                aKnob.setValue (snapped, false);
                quiet = false;
            }
        }

        storeShownKnobs();
        refreshKnobs();

        if (onChange)
            onChange();
    };
}

void MainComponent::FxPanel::chooseKind (int kind)
{
    if (quiet || ! reverbButton.isEnabled())
        return;

    if (onBegin)
        onBegin();

    const bool leftHarmony = harmonyShown;
    harmonyShown = false;
    shown = juce::jlimit (1, 3, kind);

    // Coming back from the Harmonizer only shows the effect. A second click turns it on or off.
    if (leftHarmony)
    {
        refreshButtons();
        loadShownKnobs();
        refreshKnobs();

        if (onLayout)
            onLayout();

        if (onEnd)
            onEnd();

        return;
    }

    setShownOn (! shownLayer().on);
    refreshButtons();
    loadShownKnobs();
    refreshKnobs();

    // The reverb can need a taller section than delay or chorus.
    if (onLayout)
        onLayout();

    if (onChange)
        onChange();

    if (onEnd)
        onEnd();
}

void MainComponent::FxPanel::chooseType (int type)
{
    if (quiet || ! roomButton.isEnabled() || harmonyShown)
        return;

    if (onBegin)
        onBegin();

    shownLayer().type = juce::jlimit (0, shown == 3 ? 2 : 3, type);
    refreshButtons();

    if (onChange)
        onChange();

    if (onEnd)
        onEnd();
}

void MainComponent::FxPanel::refreshButtons()
{
    reverbButton.setToggleState (reverb.on, juce::dontSendNotification);
    delayButton.setToggleState (delay.on, juce::dontSendNotification);
    chorusButton.setToggleState (chorus.on, juce::dontSendNotification);
    harmonyButton.setToggleState (harmony.on, juce::dontSendNotification);
    const bool editingReverb = shown == 1;
    const bool types = ! harmonyShown;
    const int type = shownLayer().type;
    juce::TextButton* typeButtons[] = { &roomButton, &hallButton, &plateButton, &springButton };
    const char* reverbNames[] = { "Room", "Hall", "Plate", "Spring" };
    const char* delayNames[] = { "Stereo", "Ping-Pong", "Tape", "Grain" };
    const char* chorusNames[] = { "Chorus", "Flanger", "Vibrato", "" };
    const char* reverbTips[] = { "A short room.", "A long hall.", "A bright plate.", "A narrow spring." };
    const char* delayTips[] = { "Each side repeats on its own.", "The repeats bounce between left and right.",
                                "A warm tape echo. The repeats get darker and wobble a little.",
                                "Grain: the repeats come back as a cloud of short grains, scattered and some backwards. Feedback grows the cloud." };
    const char* chorusTips[] = { "A wide chorus.", "A flanger: a short sweep with feedback for the jet sound.",
                                 "Vibrato: only the moving copy is heard, so the pitch wavers.", "" };

    for (int index = 0; index < 4; ++index)
    {
        const char* name = shown == 2 ? delayNames[index] : (shown == 3 ? chorusNames[index] : reverbNames[index]);
        const char* tip = shown == 2 ? delayTips[index] : (shown == 3 ? chorusTips[index] : reverbTips[index]);
        const bool exists = editingReverb || shown == 2 || index < 3;
        typeButtons[index]->setButtonText (name);
        typeButtons[index]->setTooltip (tip);
        typeButtons[index]->setToggleState (type == index, juce::dontSendNotification);
        typeButtons[index]->setEnabled (reverbButton.isEnabled() && types);
        typeButtons[index]->setVisible (types && exists);
    }

    powerButton.setToggleState (harmonyShown ? harmony.on : shownOn(), juce::dontSendNotification);
    powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");
    harmonyEditor.setVisible (harmonyShown);
    mixKnob.setVisible (! harmonyShown);
    aKnob.setVisible (! harmonyShown);
    bKnob.setVisible (! harmonyShown);

    for (auto* knob : reverbExtras())
        knob->setVisible (! harmonyShown && shown == 1);

    syncButton.setVisible (! harmonyShown && (shown == 2 || shown == 3));
    syncButton.setButtonText (shown == 3 ? (chorus.rateSync ? "Note" : "Hz") : (delay.sync ? "Note" : "ms"));
    syncButton.setEnabled (reverbButton.isEnabled());

    if (getWidth() > 0)
        resized();
}

void MainComponent::FxPanel::refreshKnobs()
{
    const bool enabled = reverbButton.isEnabled();
    const auto percent = [] (float shown)
    {
        return juce::String (juce::roundToInt (juce::jlimit (0.0f, 1.0f, shown) * 100.0f)) + "%";
    };

    mixKnob.setNameText ("Dry/Wet");
    mixKnob.setTooltip ("Dry/Wet: how much of the effect you hear against the dry sound. Drag up or down. Double-click returns to 28%.");
    mixKnob.setRange (0.0f, 1.0f, 0.01f, 0.28f);
    mixKnob.format = percent;

    if (shown == 2 && ! delay.sync)
    {
        aKnob.setNameText ("Time");
        aKnob.setTooltip ("Delay time in milliseconds, from 1 ms to 2 s. Click Note to follow the tempo instead. Double-click returns to 100 ms.");
        aKnob.setRange (0.0f, 1.0f, 0.005f, FxLayer().ms);
        aKnob.format = [] (float shown)
        {
            const double ms = delayFreeMs (shown);
            return ms >= 1000.0 ? juce::String (ms / 1000.0, 2) + " s" : juce::String (juce::roundToInt (ms)) + " ms";
        };
        bKnob.setNameText ("Repeat");
        bKnob.setTooltip ("How much of the delay repeats. Drag up or down. Double-click returns to 35%.");
        bKnob.setRange (0.0f, 1.0f, 0.01f, 0.35f);
        bKnob.format = percent;
    }
    else if (shown == 2)
    {
        const int ms = juce::roundToInt (delayDivisionSeconds (aKnob.getValue(), tempo) * 1000.0);
        aKnob.setNameText ("Time");
        aKnob.setTooltip ("Delay time, as a note at the current tempo. "
                          + juce::String (ms) + " ms. A dot is longer. T is a triplet. Drag up or down. Double-click returns to 1/4.");
        aKnob.setRange (0.0f, 1.0f, 1.0f / (float) juce::jmax (1, delayDivisionCount - 1), 0.55f);
        aKnob.format = [] (float shown)
        {
            return juce::String (delayDivisions[delayDivisionIndex (shown)].label);
        };
        bKnob.setNameText ("Repeat");
        bKnob.setTooltip ("How much of the delay repeats. Drag up or down. Double-click returns to 35%.");
        bKnob.setRange (0.0f, 1.0f, 0.01f, 0.35f);
        bKnob.format = percent;
    }
    else if (shown == 3 && chorus.rateSync)
    {
        aKnob.setNameText ("Rate");
        aKnob.setTooltip ("How long one sweep takes, as a note at the current tempo. Click Hz for a free rate.");
        aKnob.setRange (0.0f, 1.0f, 1.0f / (float) juce::jmax (1, delayDivisionCount - 1), 0.55f);
        aKnob.format = [] (float shown)
        {
            return juce::String (delayDivisions[delayDivisionIndex (shown)].label);
        };
        bKnob.setNameText ("Depth");
        bKnob.setTooltip ("How wide the chorus moves. Drag up or down. Double-click returns to 35%.");
        bKnob.setRange (0.0f, 1.0f, 0.01f, 0.35f);
        bKnob.format = percent;
    }
    else if (shown == 3)
    {
        aKnob.setNameText ("Rate");
        aKnob.setTooltip ("Speed of the sweep. Click Note to follow the tempo instead. Double-click returns to the usual rate.");
        aKnob.setRange (0.0f, 1.0f, 0.01f, 0.55f);
        aKnob.format = [type = chorus.type] (float shown)
        {
            const double low = type == 1 ? 0.05 : 0.15;
            const double span = type == 2 ? 7.0 : 4.0;
            return juce::String (low + shown * span, 2) + " Hz";
        };
        bKnob.setNameText ("Depth");
        bKnob.setTooltip ("How wide the chorus moves. Drag up or down. Double-click returns to 35%.");
        bKnob.setRange (0.0f, 1.0f, 0.01f, 0.35f);
        bKnob.format = percent;
    }
    else
    {
        aKnob.setNameText ("Size");
        aKnob.setTooltip ("Reverb size. Drag up or down. Double-click returns to 55%.");
        aKnob.setRange (0.0f, 1.0f, 0.01f, 0.55f);
        aKnob.format = percent;
        bKnob.setNameText ("Tone");
        bKnob.setTooltip ("Reverb tone. Drag up or down. Double-click returns to 35%.");
        bKnob.setRange (0.0f, 1.0f, 0.01f, 0.35f);
        bKnob.format = percent;
    }

    mixKnob.setEnabled (enabled);
    aKnob.setEnabled (enabled);
    bKnob.setEnabled (enabled);

    for (auto* knob : reverbExtras())
    {
        knob->setEnabled (enabled);
        knob->repaint();
    }

    mixKnob.repaint();
    aKnob.repaint();
    bKnob.repaint();
}

void MainComponent::FxPanel::setReading (const FxSettings& settings, int shownKind, bool enabled)
{
    quiet = true;
    reverb = settings.reverb;
    delay = settings.delay;
    chorus = settings.chorus;
    harmony = settings.harmony;
    reverb.type = juce::jlimit (0, 3, settings.reverb.type);
    delay.type = juce::jlimit (0, 3, settings.delay.type);
    chorus.type = juce::jlimit (0, 2, settings.chorus.type);
    shown = juce::jlimit (1, 3, shownKind);
    loadShownKnobs();
    harmonyEditor.setSettings (harmony, enabled);

    for (auto* button : { &reverbButton, &delayButton, &chorusButton, &powerButton, &harmonyButton })
        button->setEnabled (enabled);

    refreshButtons();
    refreshKnobs();
    quiet = false;
    repaint();
}

FxLayer& MainComponent::FxPanel::shownLayer()
{
    if (shown == 2)
        return delay;

    if (shown == 3)
        return chorus;

    return reverb;
}

const FxLayer& MainComponent::FxPanel::shownLayer() const
{
    if (shown == 2)
        return delay;

    if (shown == 3)
        return chorus;

    return reverb;
}

bool MainComponent::FxPanel::shownOn() const
{
    return shownLayer().on;
}

void MainComponent::FxPanel::setShownOn (bool on)
{
    if (harmonyShown)
    {
        harmony.on = on;
        harmonyEditor.setSettings (harmony, true);
        return;
    }

    shownLayer().on = on;
}

void MainComponent::FxPanel::loadShownKnobs()
{
    const FxLayer& layer = shownLayer();
    mixKnob.setValue (layer.mix, false);

    if (shown == 2 && ! layer.sync)
        aKnob.setValue (layer.ms, false);
    else
        aKnob.setValue (shown == 2 ? delayDivisionStored (delayDivisionIndex (layer.a)) : layer.a, false);

    bKnob.setValue (layer.b, false);
    preKnob.setValue (reverb.pre, false);
    decayKnob.setValue (reverb.decay, false);
    lowCutKnob.setValue (reverb.lowCut, false);
    widthKnob.setValue (reverb.width, false);
    modKnob.setValue (reverb.mod, false);
}

void MainComponent::FxPanel::storeShownKnobs()
{
    FxLayer& layer = shownLayer();
    layer.mix = mixKnob.getValue();

    if (shown == 2 && ! layer.sync)
        layer.ms = aKnob.getValue();
    else
        layer.a = aKnob.getValue();

    layer.b = bKnob.getValue();

    if (shown == 1)
    {
        reverb.pre = preKnob.getValue();
        reverb.decay = decayKnob.getValue();
        reverb.lowCut = lowCutKnob.getValue();
        reverb.width = widthKnob.getValue();
        reverb.mod = modKnob.getValue();
    }
}

FxSettings MainComponent::FxPanel::settings() const
{
    FxSettings result;
    result.reverb = reverb;
    result.delay = delay;
    result.chorus = chorus;
    result.harmony = harmony;
    result.type = reverb.type;
    result.kind = shown;
    result.on = reverb.on || delay.on || chorus.on;
    const FxLayer& layer = shownLayer();
    result.mix = layer.mix;
    result.a = layer.a;
    result.b = layer.b;
    return result;
}

void MainComponent::FxPanel::setTempo (double bpm)
{
    const double next = juce::jlimit (20.0, 300.0, bpm > 0.0 ? bpm : 120.0);

    if (std::abs (tempo - next) < 0.05)
        return;

    tempo = next;

    if (shown == 2)
        refreshKnobs();
}

void MainComponent::FxPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto kinds = area.removeFromTop (26);
    reverbButton.setBounds (kinds.removeFromLeft (72));
    kinds.removeFromLeft (6);
    delayButton.setBounds (kinds.removeFromLeft (64));
    kinds.removeFromLeft (6);
    chorusButton.setBounds (kinds.removeFromLeft (72));
    kinds.removeFromLeft (6);
    harmonyButton.setBounds (kinds.removeFromLeft (92));
    powerButton.setBounds (kinds.removeFromRight (52).withSizeKeepingCentre (52, juce::jmin (26, kinds.getHeight())));

    if (kinds.getWidth() > 8)
        kinds.removeFromRight (6);

    if (kinds.getWidth() > 0)
        kinds.removeFromLeft (juce::jmin (12, kinds.getWidth()));

    clipChip.setBounds (kinds.removeFromLeft (juce::jmin (188, juce::jmax (0, kinds.getWidth()))));

    if (harmonyShown)
    {
        area.removeFromTop (6);
        harmonyEditor.setBounds (area);

        for (auto* button : { &roomButton, &hallButton, &plateButton, &springButton })
            button->setBounds ({});

        return;
    }

    {
        area.removeFromTop (6);
        auto types = area.removeFromTop (26);

        if (shown == 2 || shown == 3)
        {
            syncButton.setBounds (types.removeFromRight (56));
            types.removeFromRight (6);
        }
        else
        {
            syncButton.setBounds ({});
        }

        const int count = shown == 3 ? 3 : 4;
        const int typeW = juce::jmax (40, (types.getWidth() - 6 * (count - 1)) / count);
        juce::TextButton* typeButtons[] = { &roomButton, &hallButton, &plateButton, &springButton };

        for (int index = 0; index < 4; ++index)
        {
            if (index >= count)
            {
                typeButtons[index]->setBounds ({});
                continue;
            }

            typeButtons[index]->setBounds (index == count - 1 ? types : types.removeFromLeft (typeW));
            types.removeFromLeft (6);
        }
    }

    area.removeFromTop (8);

    if (shown == 1)
    {
        // Size, Tone, Pre, Decay, Low Cut, Width, Mod, then Dry/Wet last on the right,
        // where it sits on most devices. One row when it fits, else two.
        std::vector<CompKnob*> knobs { &aKnob, &bKnob };

        for (auto* knob : reverbExtras())
            knobs.push_back (knob);

        knobs.push_back (&mixKnob);

        const bool oneRow = getWidth() >= reverbOneRowWidth;
        const int perRow = oneRow ? 8 : 4;
        const int rowsCount = oneRow ? 1 : 2;
        const int gap = 8;
        const int rowH = (area.getHeight() - (rowsCount - 1) * gap) / rowsCount;

        for (int row = 0; row < rowsCount; ++row)
        {
            auto line = area.removeFromTop (rowH);
            area.removeFromTop (gap);
            const int slot = juce::jmax (0, (line.getWidth() - gap * (perRow - 1)) / perRow);

            for (int column = 0; column < perRow; ++column)
            {
                knobs[(size_t) (row * perRow + column)]->setBounds (line.removeFromLeft (slot));
                line.removeFromLeft (gap);
            }
        }

        return;
    }

    for (auto* knob : reverbExtras())
        knob->setBounds ({});

    const int knobGap = 12;
    const int slotW = juce::jmax (0, (area.getWidth() - knobGap * 2) / 3);
    // Dry/Wet sits on the right, as it does on the reverb.
    aKnob.setBounds (area.getX(), area.getY(), slotW, area.getHeight());
    bKnob.setBounds (area.getX() + slotW + knobGap, area.getY(), slotW, area.getHeight());
    mixKnob.setBounds (area.getX() + (slotW + knobGap) * 2, area.getY(), slotW, area.getHeight());
}

void MainComponent::FxPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));
}

void MainComponent::refreshFxPanel()
{
    const int bus = effectRoute[routeFx].bus;
    updatingFx = true;

    if (bus >= 0 && bus < effectBusCount)
    {
        fxPanel.setReading (busRack[bus].fx, busRack[bus].fxShown, true);
        updatingFx = false;
        return;
    }

    const int row = effectClipRow (routeFx);
    const bool ready = row >= 0 && row < (int) clips.size()
                       && clips[(size_t) row].audio != nullptr
                       && clips[(size_t) row].status != "capturing";

    if (! ready)
        fxPanel.setReading ({}, 1, false);
    else
    {
        const auto& clip = clips[(size_t) row];
        fxPanel.setReading (fxSettingsFromClip (clip), clip.fxShown, true);
    }

    updatingFx = false;
}

void MainComponent::publishFx (bool resetState)
{
    FxSettings settings;

    if (playingRow >= 0 && playingRow < (int) clips.size())
        settings = fxSettingsFromClip (clips[(size_t) playingRow]);

    outputLevel.setFx (settings, resetState);
}

void MainComponent::beginFxEdit()
{
    if (applyingHistory || updatingFx || effectRoute[routeFx].bus >= 0)
        return;

    const int row = effectClipRow (routeFx);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];

    if (historyArmed)
        commitClipHistory (clip);

    armClipHistory (clip);
}

void MainComponent::applyFxFromPanel()
{
    if (updatingFx)
        return;

    const int bus = effectRoute[routeFx].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        busRack[bus].fx = fxPanel.settings();
        busRack[bus].fxShown = fxPanel.shownKind();
        publishBus (bus, false);
        return;
    }

    const int row = effectClipRow (routeFx);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];
    const auto next = fxPanel.settings();
    const bool reset = clip.fxReverbOn != next.reverb.on
                    || clip.fxDelayOn != next.delay.on
                    || clip.fxChorusOn != next.chorus.on
                    || clip.fxType != next.reverb.type
                    || fxSettingsFromClip (clip).harmony.on != next.harmony.on;
    applyFxSettings (clip, next, fxPanel.shownKind());

    if (playingRow == row || ! effectOnClip (2))
        publishFx (reset);
}

void MainComponent::endFxEdit()
{
    const int bus = effectRoute[routeFx].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        storeRack (bus);
        setStatus (busRack[bus].fx.active() ? "FX on " + juce::String (effectBusName (bus)) + "."
                                            : "FX off on " + juce::String (effectBusName (bus)) + ".");
        return;
    }

    const int row = effectClipRow (routeFx);

    if (row < 0 || row >= (int) clips.size())
    {
        historyArmed = false;
        return;
    }

    auto& clip = clips[(size_t) row];
    commitClipHistory (clip);
    storeClipList();
    juce::StringArray parts;

    if (clip.fxReverbOn)
    {
        const char* name = clip.fxType == 1 ? "Hall" : (clip.fxType == 2 ? "Plate" : (clip.fxType == 3 ? "Spring" : "Room"));
        parts.add (juce::String (name) + " reverb");
    }

    if (clip.fxDelayOn)
        parts.add ("delay " + juce::String (delayDivisions[delayDivisionIndex (clip.fxDelayA)].label));

    if (clip.fxChorusOn)
        parts.add ("chorus");

    if (fxSettingsFromClip (clip).harmony.active())
        parts.add ("harmonizer");

    const juce::String text = parts.isEmpty() ? juce::String ("FX off.") : parts.joinIntoString (", ") + ".";

    setStatus (text);
}

MainComponent::GlitchPanel::GlitchPanel()
{
    setOpaque (true);
    quiet = true;

    const auto style = [] (juce::TextButton& button)
    {
        styleMetaButton (button);
        button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
        button.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
        button.setMouseClickGrabsKeyboardFocus (false);
        button.setClickingTogglesState (true);
    };

    style (powerButton);
    powerButton.setTooltip ("Turn Glitch on or off. The kind and its settings stay while it is off.");
    powerButton.onClick = [this]
    {
        if (quiet || ! stutterButton.isEnabled())
            return;

        if (onBegin)
            onBegin();

        powered = ! powered;

        if (chosenKind == 0)
            chosenKind = 1;

        refreshButtons();
        refreshKnobs();

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };
    addAndMakeVisible (powerButton);
    style (stutterButton);
    style (reverseButton);
    style (crushButton);
    stutterButton.onClick = [this] { chooseKind (1); };
    reverseButton.onClick = [this] { chooseKind (2); };
    crushButton.onClick = [this] { chooseKind (3); };
    stutterButton.setTooltip ("Repeat the previous slice. Size is a note at the current tempo.");
    reverseButton.setTooltip ("Play the sample backwards, from the end to the start. Mix is how much of that backwards sample you hear.");
    crushButton.setTooltip ("Reduce the bit depth and the sample rate. Pick a style and a filter for its character.");

    arm (aKnob);
    arm (bKnob);
    arm (toneKnob);
    arm (mixKnob);
    aKnob.setValue (0.2f, false);
    bKnob.setValue (0.7f, false);
    toneKnob.setNameText ("Tone");
    toneKnob.setTooltip ("The filter's cutoff. Pick the filter and where it goes from the menu. Double-click returns to 2 kHz.");
    toneKnob.setRange (0.0f, 1.0f, 0.01f, 0.7f);
    toneKnob.format = [] (float shown)
    {
        const double hz = glitchToneHz (shown);
        return hz >= 1000.0 ? juce::String (hz / 1000.0, 1) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
    };
    toneKnob.setValue (0.7f, false);
    mixKnob.setNameText ("Dry/Wet");
    mixKnob.setTooltip ("How much of the crushed sound you hear. Double-click returns to 100%.");
    mixKnob.setRange (0.0f, 1.0f, 0.01f, 1.0f);
    mixKnob.format = [] (float shown) { return juce::String (juce::roundToInt (shown * 100.0f)) + "%"; };
    mixKnob.setValue (1.0f, false);

    for (int index = 0; index < glitchCrushStyleCount; ++index)
        styleBox.addItem (glitchCrushStyles[index], index + 1);

    for (int index = 0; index < glitchCrushFilterCount; ++index)
        filterBox.addItem (glitchCrushFilters[index], index + 1);

    styleBox.setSelectedId (1, juce::dontSendNotification);
    filterBox.setSelectedId (1, juce::dontSendNotification);
    styleBox.setTooltip ("How the bits are cut. Classic rounds. Vintage is a warm old 12-bit sampler, smoothed before and after. "
                         "Dirty truncates, harsher. Mu-law keeps quiet detail, like a phone line. Dither turns the buzz to hiss. "
                         "Bit Flip toggles low bits for a broken-chip rasp.");
    filterBox.setTooltip ("A filter on the crush. Low before smooths what goes in, for a darker crunch. "
                          "Low, High, or Band after shapes the steps it leaves. Tone sets the cutoff.");

    for (auto* box : { &styleBox, &filterBox })
    {
        box->setMouseClickGrabsKeyboardFocus (false);
        box->onChange = [this]
        {
            if (quiet)
                return;

            if (onBegin)
                onBegin();

            refreshKnobs();

            if (onChange)
                onChange();

            if (onEnd)
                onEnd();
        };
        addChildComponent (box);
    }

    addAndMakeVisible (aKnob);
    addAndMakeVisible (bKnob);
    addChildComponent (toneKnob);
    addChildComponent (mixKnob);

    // Stutter's pattern grid, with Clear and Random beside it.
    stutterGrid.onBegin = [this] { if (! quiet && onBegin) onBegin(); };
    stutterGrid.onEdited = [this]
    {
        if (quiet)
            return;

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };
    addChildComponent (stutterGrid);

    for (auto* button : { &gridClearButton, &gridRandomButton })
    {
        styleMetaButton (*button);
        button->setMouseClickGrabsKeyboardFocus (false);
        addChildComponent (*button);
    }

    gridClearButton.setTooltip ("Clear the pattern: Stutter goes back to repeating the slice before, over and over.");
    gridRandomButton.setTooltip ("A new random pattern, with room left for the sound to pass.");
    const auto setGrid = [this] (juce::int64 steps)
    {
        if (onBegin)
            onBegin();

        stutterGrid.setSteps (steps);

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };
    gridClearButton.onClick = [setGrid] { setGrid (0); };
    stutterGrid.onClear = [setGrid] { setGrid (0); };
    gridRandomButton.onClick = [this, setGrid]
    {
        juce::int64 steps = 0;

        for (int step = 0; step < glitchStepCount; ++step)
            if (dice.nextFloat() < 0.45f)
                steps = glitchWithStep (steps, step, 1 + dice.nextInt (glitchStepKinds));

        setGrid (steps);
    };

    for (auto* button : { &stutterButton, &reverseButton, &crushButton })
        addAndMakeVisible (button);

    routeBox.addItem ("Clips", 1);
    routeBox.addItem ("Synth", 2);
    routeBox.addItem ("Sampler", 3);
    routeBox.addItem ("Sequence", 4);
    routeBox.addItem ("Piano", 5);
    routeBox.setSelectedId (1, juce::dontSendNotification);
    routeBox.setMouseClickGrabsKeyboardFocus (false);
    routeBox.setTooltip ("Send Clips, Synth, Sampler, Sequence, or Piano through Glitch. Gate follows this route. Clips is the playing clip.");
    routeBox.onChange = [this]
    {
        if (quiet)
            return;

        chosenRoute = juce::jlimit (0, 4, routeBox.getSelectedId() - 1);

        if (onChange)
            onChange();
    };
    addAndMakeVisible (routeBox);
    routeBox.setVisible (false);
    clipChip.setTooltip ("Choose Drums, Seq, Synth, Piano, Sampler, Looper, Vocoder, or a clip. Drop a clip to give it its own settings. Switching back keeps what you set.");
    clipChip.onDrop = [this] (const juce::String& id) { if (onClipDrop) onClipDrop (id); };
    clipChip.onPick = [this] (const juce::String& id) { if (onPick) onPick (id); };
    addAndMakeVisible (clipChip);
    refreshButtons();
    refreshKnobs();
    quiet = false;
}

void MainComponent::GlitchPanel::setRoute (int route)
{
    chosenRoute = juce::jlimit (0, 4, route);
    routeBox.setSelectedId (chosenRoute + 1, juce::dontSendNotification);
}

void MainComponent::GlitchPanel::arm (CompKnob& knob)
{
    knob.onBegin = [this] { if (! quiet && onBegin) onBegin(); };
    knob.onCommit = [this] { if (! quiet && onEnd) onEnd(); };
    knob.onChange = [this, target = &knob] (float shown)
    {
        if (quiet)
            return;

        if (target == &aKnob && chosenKind != 3 && (chosenKind != 2 || live))
        {
            const float snapped = glitchSizeStored (glitchSizeIndex (shown));

            if (std::abs (shown - snapped) > 1.0e-4f)
            {
                quiet = true;
                aKnob.setValue (snapped, false);
                quiet = false;
            }
        }
        else if (target == &bKnob && chosenKind == 3)
        {
            const float snapped = (float) juce::roundToInt (shown * 6.0f) / 6.0f;

            if (std::abs (shown - snapped) > 1.0e-4f)
            {
                quiet = true;
                bKnob.setValue (juce::jlimit (0.0f, 1.0f, snapped), false);
                quiet = false;
            }
        }

        refreshKnobs();

        if (onChange)
            onChange();
    };
}

void MainComponent::GlitchPanel::chooseKind (int kind)
{
    if (quiet || ! stutterButton.isEnabled())
        return;

    if (onBegin)
        onBegin();

    // Picking a kind turns Glitch on as that kind; Off turns it off.
    chosenKind = kind;
    powered = true;
    refreshButtons();
    refreshKnobs();

    if (onChange)
        onChange();

    if (onEnd)
        onEnd();
}

void MainComponent::GlitchPanel::refreshButtons()
{
    const bool enabled = stutterButton.isEnabled();
    stutterButton.setToggleState (enabled && chosenKind == 1, juce::dontSendNotification);
    reverseButton.setToggleState (enabled && chosenKind == 2, juce::dontSendNotification);
    crushButton.setToggleState (enabled && chosenKind == 3, juce::dontSendNotification);
    powerButton.setEnabled (enabled);
    powerButton.setToggleState (enabled && powered, juce::dontSendNotification);
    powerButton.setButtonText (powered ? "On" : "Off");
}

void MainComponent::GlitchPanel::refreshKnobs()
{
    const bool enabled = stutterButton.isEnabled();

    if (chosenKind == 3)
    {
        aKnob.setNameText ("Bits");
        aKnob.setTooltip ("Bit depth, from 1 up to 16 (clean). Fewer bits is grainier; with Rate it turns to crunch. Double-click returns to 8.");
        aKnob.setRange (0.0f, 1.0f, 1.0f / 15.0f, 7.0f / 15.0f);
        aKnob.format = [] (float shown) { return juce::String (glitchCrushBits (shown)); };
        bKnob.setNameText ("Rate");
        bKnob.setTooltip ("Sample-rate reduction: how many samples each crushed step holds. 1/1 keeps the rate; 1/16 and up is lo-fi crunch.");
        bKnob.setRange (0.0f, 1.0f, 1.0f / 6.0f, 0.7f);
        bKnob.format = [] (float shown)
        {
            const int hold = 1 << juce::jlimit (0, 6, juce::roundToInt (shown * 6.0f));
            return "1/" + juce::String (hold);
        };
    }
    else
    {
        aKnob.setNameText ("Size");
        aKnob.setTooltip (chosenKind == 2 && ! live
                              ? "Reverse plays the whole clip backwards, so Size stays on Whole. On an instrument or the Looper, Size is how long each reversed slice is."
                              : chosenKind == 2
                                  ? "How long each reversed slice is, as a note at the current tempo. A live part is reversed a slice at a time."
                                  : "Slice size, as a note at the current tempo. Drag up or down. Double-click returns to 1/16.");
        aKnob.setRange (0.0f, 1.0f, 0.2f, 0.2f);
        aKnob.format = [this] (float shown)
        {
            if (chosenKind == 2 && ! live)
                return juce::String ("Whole");

            return juce::String (glitchSizeLabels[glitchSizeIndex (shown)]);
        };
        bKnob.setNameText (chosenKind == 4 ? "Open" : "Dry/Wet");
        bKnob.setTooltip (chosenKind == 4
                              ? "How much of each slice is heard. Drag up or down. Double-click returns to 70%."
                              : "How much of the glitch you hear. Drag up or down. Double-click returns to 70%.");
        bKnob.setRange (0.0f, 1.0f, 0.01f, 0.7f);
        bKnob.format = [] (float shown)
        {
            return juce::String (juce::roundToInt (shown * 100.0f)) + "%";
        };
    }

    aKnob.setEnabled (enabled && chosenKind >= 1 && (chosenKind != 2 || live));
    bKnob.setEnabled (enabled && chosenKind >= 1);

    // Crush's style, filter, tone, and mix show only with Crush; the pattern grid with Stutter.
    const bool crushing = chosenKind == 3;
    const bool stuttering = chosenKind == 1;

    for (juce::Component* part : { (juce::Component*) &stutterGrid, (juce::Component*) &gridClearButton,
                                   (juce::Component*) &gridRandomButton })
        part->setVisible (stuttering);

    stutterGrid.setEnabled (enabled && stuttering);

    for (juce::Component* part : { (juce::Component*) &styleBox, (juce::Component*) &filterBox,
                                   (juce::Component*) &toneKnob, (juce::Component*) &mixKnob })
        part->setVisible (crushing);

    toneKnob.setEnabled (enabled && crushing && filterBox.getSelectedId() > 1);
    mixKnob.setEnabled (enabled && crushing);
    aKnob.repaint();
    bKnob.repaint();
    toneKnob.repaint();
    resized();
}

void MainComponent::GlitchPanel::setCrush (int style, int filter, float tone, float mix)
{
    quiet = true;
    styleBox.setSelectedId (juce::jlimit (0, glitchCrushStyleCount - 1, style) + 1, juce::dontSendNotification);
    filterBox.setSelectedId (juce::jlimit (0, glitchCrushFilterCount - 1, filter) + 1, juce::dontSendNotification);
    toneKnob.setValue (juce::jlimit (0.0f, 1.0f, tone), false);
    mixKnob.setValue (juce::jlimit (0.0f, 1.0f, mix), false);
    refreshKnobs();
    quiet = false;
}

void MainComponent::GlitchPanel::setReading (int kind, float a, float b, bool enabled, bool on)
{
    quiet = true;
    // The kind shows even while Glitch is off, so On brings back what was set.
    const int shownKind = kind == 4 ? 0 : kind;
    chosenKind = juce::jlimit (1, 3, shownKind == 0 ? 1 : shownKind);
    powered = enabled && on && shownKind != 0;
    aKnob.setValue (chosenKind == 3 ? juce::jlimit (0.0f, 1.0f, a)
                                    : glitchSizeStored (glitchSizeIndex (a)),
                    false);
    bKnob.setValue (juce::jlimit (0.0f, 1.0f, b), false);

    for (auto* button : { &stutterButton, &reverseButton, &crushButton })
        button->setEnabled (enabled);

    refreshButtons();
    refreshKnobs();
    quiet = false;
    repaint();
}

void MainComponent::GlitchPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
}

void MainComponent::GlitchPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto row = area.removeFromTop (26);
    clipChip.setBounds (row.removeFromRight (juce::jmin (188, juce::jmax (0, row.getWidth() - 220))));

    if (row.getWidth() > 6)
        row.removeFromRight (6);

    const int gap = 6;
    powerButton.setBounds (row.removeFromLeft (48));
    row.removeFromLeft (gap + 6);
    stutterButton.setBounds (row.removeFromLeft (72));
    row.removeFromLeft (gap);
    reverseButton.setBounds (row.removeFromLeft (74));
    row.removeFromLeft (gap);
    crushButton.setBounds (row.removeFromLeft (58));
    area.removeFromTop (8);

    const int knobGap = 16;

    if (chosenKind == 3)
    {
        // Crush: the style and the filter on a row, then Bits, Rate, Tone, and Mix.
        auto menus = area.removeFromTop (24);
        const int menuW = juce::jmin (150, juce::jmax (0, (menus.getWidth() - 8) / 2));
        styleBox.setBounds (menus.removeFromLeft (menuW));
        menus.removeFromLeft (8);
        filterBox.setBounds (menus.removeFromLeft (menuW));
        area.removeFromTop (8);
        const int slotW = juce::jmax (0, (area.getWidth() - knobGap * 3) / 4);
        CompKnob* knobs[] = { &aKnob, &bKnob, &toneKnob, &mixKnob };

        for (int index = 0; index < 4; ++index)
            knobs[index]->setBounds (area.getX() + (slotW + knobGap) * index, area.getY(), slotW, area.getHeight());

        return;
    }

    if (chosenKind == 1)
    {
        // Stutter: the pattern grid, with Clear and Random above it, then Size and Dry/Wet.
        auto knobs = area.removeFromRight (juce::jmin (170, juce::jmax (0, area.getWidth() / 3)));
        area.removeFromRight (10);
        auto buttons = area.removeFromTop (22);
        gridClearButton.setBounds (buttons.removeFromLeft (60));
        buttons.removeFromLeft (6);
        gridRandomButton.setBounds (buttons.removeFromLeft (72));
        area.removeFromTop (4);
        stutterGrid.setBounds (area);
        const int half = knobs.getWidth() / 2;
        aKnob.setBounds (knobs.removeFromLeft (half));
        bKnob.setBounds (knobs);
        return;
    }

    const int slotW = juce::jmax (0, (area.getWidth() - knobGap) / 2);
    aKnob.setBounds (area.getX(), area.getY(), slotW, area.getHeight());
    bKnob.setBounds (area.getX() + slotW + knobGap, area.getY(), slotW, area.getHeight());
}

void MainComponent::refreshGlitchPanel()
{
    const int bus = effectRoute[routeGlitch].bus;
    updatingGlitch = true;

    if (bus >= 0 && bus < effectBusCount)
    {
        const auto& glitch = busRack[bus].glitch;
        glitchPanel.setLive (true);
        glitchPanel.setReading (glitch.kind, glitch.a, glitch.b, true, glitch.on);
        glitchPanel.setCrush (glitch.style, glitch.filter, glitch.tone, glitch.mix);
        glitchPanel.setStutterSteps (glitch.steps);
        updatingGlitch = false;
        return;
    }

    const int row = effectClipRow (routeGlitch);
    const bool ready = row >= 0 && row < (int) clips.size()
                       && clips[(size_t) row].audio != nullptr
                       && clips[(size_t) row].status != "capturing";

    glitchPanel.setLive (false);

    if (! ready)
        glitchPanel.setReading (0, 0.2f, 0.7f, false, false);
    else
    {
        const auto& clip = clips[(size_t) row];
        glitchPanel.setReading (clip.glitchKind, clip.glitchA, clip.glitchB, true, clip.glitchOn);
        glitchPanel.setCrush (clip.glitchStyle, clip.glitchFilter, clip.glitchTone, clip.glitchMix);
        glitchPanel.setStutterSteps (clip.glitchSteps);
    }

    updatingGlitch = false;
}

void MainComponent::publishGlitch (bool resetState)
{
    GlitchSettings settings;

    if (playingRow >= 0 && playingRow < (int) clips.size())
    {
        const auto& clip = clips[(size_t) playingRow];
        settings.kind = clip.glitchKind;
        settings.a = clip.glitchA;
        settings.b = clip.glitchB;
        settings.c = clip.glitchC;
        settings.style = clip.glitchStyle;
        settings.filter = clip.glitchFilter;
        settings.tone = clip.glitchTone;
        settings.mix = clip.glitchMix;
        settings.steps = clip.glitchSteps;
        settings.on = clip.glitchOn;
    }

    outputLevel.setGlitch (settings, resetState);
}

void MainComponent::beginGlitchEdit()
{
    if (applyingHistory || updatingGlitch || effectRoute[routeGlitch].bus >= 0)
        return;

    const int row = effectClipRow (routeGlitch);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];

    if (historyArmed)
        commitClipHistory (clip);

    armClipHistory (clip);
}

void MainComponent::applyGlitchFromPanel()
{
    publishEffectRoutes();

    if (updatingGlitch)
        return;

    const int bus = effectRoute[routeGlitch].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        auto& glitch = busRack[bus].glitch;
        const int kind = glitchPanel.kind();
        glitch.kind = kind;
        glitch.on = glitchPanel.isOn();
        glitch.a = glitchPanel.paramA();
        glitch.b = glitchPanel.paramB();
        glitch.style = glitchPanel.crushStyle();
        glitch.filter = glitchPanel.crushFilter();
        glitch.tone = glitchPanel.crushTone();
        glitch.mix = glitchPanel.crushMix();
        glitch.steps = glitchPanel.stutterSteps();
        publishBus (bus, false);

        if (effectRoutesShare (routeGlitch, routeDyn))
            refreshDynamicsGate();

        return;
    }

    const int row = effectClipRow (routeGlitch);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];
    const int kind = glitchPanel.kind();
    const bool on = glitchPanel.isOn();
    const bool wasReverse = clip.glitchOn && clip.glitchKind == 2;
    const bool reset = clip.glitchKind != kind || clip.glitchOn != on;
    clip.glitchKind = kind;
    clip.glitchA = glitchPanel.paramA();
    clip.glitchB = glitchPanel.paramB();
    clip.glitchStyle = glitchPanel.crushStyle();
    clip.glitchFilter = glitchPanel.crushFilter();
    clip.glitchTone = glitchPanel.crushTone();
    clip.glitchMix = glitchPanel.crushMix();
    clip.glitchSteps = glitchPanel.stutterSteps();
    clip.glitchOn = on;

    if ((playingRow == row || ! effectOnClip (5)) && ! wasReverse && kind != 2)
        publishGlitch (reset);

    if (effectRoutesShare (routeGlitch, routeDyn))
        refreshDynamicsGate();
}

void MainComponent::endGlitchEdit()
{
    const int bus = effectRoute[routeGlitch].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        storeRack (bus);
        const auto& glitch = busRack[bus].glitch;

        if (glitch.on && glitch.kind == 2)
            setStatus ("Reverse plays a clip backwards. A live part keeps its own stutter, crush, and gate.");
        else if (glitch.on && glitch.kind == 1)
            setStatus ("Stutter on " + juce::String (effectBusName (bus)) + ".");
        else if (glitch.on && glitch.kind == 3)
            setStatus ("Crush on " + juce::String (effectBusName (bus)) + ".");
        else if (glitch.on && glitch.kind == 4)
            setStatus ("Gate on " + juce::String (effectBusName (bus)) + ".");
        else
            setStatus ("Glitch off on " + juce::String (effectBusName (bus)) + ".");

        return;
    }

    const int row = effectClipRow (routeGlitch);

    if (row < 0 || row >= (int) clips.size())
    {
        historyArmed = false;
        return;
    }

    auto& clip = clips[(size_t) row];
    commitClipHistory (clip);
    storeClipList();
    juce::String text = "Glitch off.";

    if (clip.glitchOn && clip.glitchKind == 1)
        text = "Stutter " + juce::String (glitchSizeLabels[glitchSizeIndex (clip.glitchA)]) + ".";
    else if (clip.glitchOn && clip.glitchKind == 2)
        text = "Reverse. The sample plays backwards.";
    else if (clip.glitchOn && clip.glitchKind == 3)
        text = "Crush, " + juce::String (glitchCrushStyles[juce::jlimit (0, glitchCrushStyleCount - 1, clip.glitchStyle)])
             + (clip.glitchFilter > 0 ? ", " + juce::String (glitchCrushFilters[juce::jlimit (0, glitchCrushFilterCount - 1, clip.glitchFilter)]).toLowerCase() : juce::String())
             + ".";
    else if (clip.glitchOn && clip.glitchKind == 4)
        text = "Gate " + juce::String (juce::roundToInt (gateThresholdDb (clip.glitchA))) + " dB.";

    setStatus (text);

    if (playingRow == row && (previewReversed || (clip.glitchOn && clip.glitchKind == 2)))
    {
        const double seconds = juce::jmax (0.0, transport.getCurrentPosition() * playingPitchRatio);
        previewRow (row, seconds);
    }
}

MainComponent::VocoderPanel::VocoderPanel()
{
    setOpaque (true);
    quiet = true;

    const auto style = [] (juce::TextButton& button)
    {
        styleMetaButton (button);
        button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
        button.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
        button.setMouseClickGrabsKeyboardFocus (false);
        button.setClickingTogglesState (true);
    };

    style (powerButton);
    powerButton.setClickingTogglesState (false);
    powerButton.setTooltip ("Turn the vocoder on or off. Off, the Sampler plays as it is. On brings back the input it had.");
    powerButton.onClick = [this]
    {
        if (quiet)
            return;

        if (chosenRoute >= 0)
            lastRoute = chosenRoute;

        chosenRoute = chosenRoute >= 0 ? -1 : lastRoute;
        refreshButtons();
        sharpBar.repaint();

        if (onChange)
            onChange();
    };
    addAndMakeVisible (powerButton);
    style (samplerButton);
    style (micButton);
    style (seqButton);
    style (rollButton);
    samplerButton.onClick = [this] { chooseSource (1); };
    micButton.onClick = [this] { chooseRoute (1); };
    seqButton.onClick = [this] { chooseRoute (4); };
    rollButton.onClick = [this] { chooseRoute (3); };
    samplerButton.setTooltip ("The Sampler keys are the carrier. Play or hold notes for the pitch. The dry Sampler is replaced by the vocoder while it is on. A bright, sustained sample speaks clearest; Sustain and Fill help the rest.");
    micButton.setTooltip ("The microphone speaks through the carrier. Record prints it. Use headphones.");
    seqButton.setTooltip ("The drum sequencer speaks through the carrier. Mix blends that with the dry sequence.");
    rollButton.setTooltip ("The piano roll speaks through the carrier. Mix blends that with the dry roll.");

    for (auto* caption : { &carrierCaption, &inputCaption })
    {
        caption->setFont (juce::FontOptions (12.0f));
        caption->setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
        caption->setJustificationType (juce::Justification::centredLeft);
        caption->setBorderSize ({});
        caption->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (caption);
    }

    const auto arm = [this] (Bar& bar)
    {
        bar.setMouseClickGrabsKeyboardFocus (false);
        bar.setRepaintsOnMouseActivity (true);
        bar.onChange = [this]
        {
            if (quiet)
                return;

            if (onChange)
                onChange();
        };
        addAndMakeVisible (bar);
    };

    mixBar.setNameText ("Dry/Wet");
    mixBar.setReset (0.8);
    mixBar.format = [] (double shown)
    {
        return juce::String (juce::roundToInt (shown * 100.0)) + "%";
    };
    mixBar.setValue (0.8, false);
    mixBar.setTooltip ("How much of the vocoded sound you hear. Seq and Piano Roll keep the rest of the dry input. Mic uses this as the level. Double-click returns to 80%.");
    sharpBar.setNameText ("Sharp");
    sharpBar.setReset (0.35);
    sharpBar.format = [this] (double shown)
    {
        return juce::String (vocoderBandQ ((float) shown), 1);
    };
    sharpBar.setValue (0.35, false);
    sharpBar.setTooltip ("How narrow the vocoder bands are. Wider is easier to understand. Narrower is thinner. Double-click returns to the usual width.");
    const auto percent = [] (double shown) { return juce::String (juce::roundToInt (shown * 100.0)) + "%"; };
    sustainBar.setNameText ("Sustain");
    sustainBar.setReset (0.8);
    sustainBar.format = percent;
    sustainBar.setValue (0.8, false);
    sustainBar.setTooltip ("Holds the voice steady while a key sounds, so a fading piano or pluck keeps speaking until you let go. 0 follows the sample's own fade. Double-click returns to 80%.");
    fillBar.setNameText ("Fill");
    fillBar.setReset (0.25);
    fillBar.format = percent;
    fillBar.setValue (0.25, false);
    fillBar.setTooltip ("Adds harmonics and air to the carrier, so a soft pad, a sine, or a dull sample still has highs for the words. Double-click returns to 25%.");
    formantBar.setNameText ("Formant");
    formantBar.setReset (0.5);
    formantBar.format = [] (double shown)
    {
        const int amount = juce::roundToInt ((shown * 2.0 - 1.0) * 100.0);
        return amount == 0 ? juce::String ("0") : (amount > 0 ? "+" : "") + juce::String (amount);
    };
    formantBar.setValue (0.5, false);
    formantBar.setTooltip ("Moves the voice's shape up or down without changing the notes. Right sounds smaller and brighter, "
                           "left bigger and deeper. Double-click returns to the middle.");

    for (auto* button : { &samplerButton, &micButton, &seqButton, &rollButton })
        addAndMakeVisible (button);

    arm (mixBar);
    arm (sharpBar);
    arm (sustainBar);
    arm (fillBar);
    arm (formantBar);
    refreshButtons();
    quiet = false;
}

void MainComponent::VocoderPanel::Bar::setNameText (const juce::String& text)
{
    nameText = text;
    repaint();
}

void MainComponent::VocoderPanel::Bar::setReset (double shown)
{
    reset = shown;
}

void MainComponent::VocoderPanel::Bar::setValue (double shown, bool notify)
{
    shown = juce::jlimit (0.0, 1.0, shown);

    if (std::abs (shown - value) < 0.00001)
        return;

    value = shown;
    repaint();

    if (notify && onChange)
        onChange();
}

void MainComponent::VocoderPanel::Bar::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f, 1.0f);
    const bool hot = isMouseOverOrDragging();
    g.setColour (juce::Colour (0xff0c0c0c));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (hot ? juce::Colour (0xff9197a1) : juce::Colour (0xff6e7681));
    g.drawRoundedRectangle (bounds, 6.0f, 1.0f);

    const float amount = (float) juce::jlimit (0.0, 1.0, value);

    if (amount > 0.001f)
    {
        juce::Graphics::ScopedSaveState saved (g);
        juce::Path clip;
        clip.addRoundedRectangle (bounds, 6.0f);
        g.reduceClipRegion (clip);
        g.setColour (juce::Colour (0xff3a4046));
        g.fillRect (bounds.withWidth (juce::jmax (2.0f, bounds.getWidth() * amount)));
    }

    auto row = bounds.reduced (8.0f, 2.0f).getSmallestIntegerContainer();
    g.setFont (juce::FontOptions (12.0f));
    g.setColour (juce::Colour (0xff9197a1));
    const int nameW = juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (12.0f)), nameText) + 6;
    g.drawText (nameText, row.removeFromLeft (juce::jmin (nameW, juce::jmax (0, row.getWidth() / 2))),
                juce::Justification::centredLeft, false);
    const auto shown = format != nullptr ? format (value) : juce::String (value, 2);
    g.setColour (juce::Colour (0xffe7e9ea));
    g.drawText (shown, row, juce::Justification::centredRight, false);
}

double MainComponent::VocoderPanel::Bar::proportionAt (float x) const
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f, 1.0f);
    return (double) juce::jlimit (0.0f, 1.0f, (x - bounds.getX()) / juce::jmax (1.0f, bounds.getWidth()));
}

void MainComponent::VocoderPanel::Bar::mouseDown (const juce::MouseEvent& event)
{
    if (event.getNumberOfClicks() >= 2)
    {
        doubled = true;
        setValue (reset, true);
        return;
    }

    doubled = false;
    setValue (proportionAt (event.position.x), true);
}

void MainComponent::VocoderPanel::Bar::mouseDrag (const juce::MouseEvent& event)
{
    if (! doubled)
        setValue (proportionAt (event.position.x), true);
}

void MainComponent::VocoderPanel::Bar::mouseUp (const juce::MouseEvent& event)
{
    const int travel = juce::jmax (std::abs (event.getDistanceFromDragStartX()),
                                    std::abs (event.getDistanceFromDragStartY()));
    const auto now = juce::Time::getMillisecondCounter();
    const bool tap = travel < 8;

    if (doubled || event.getNumberOfClicks() >= 2)
    {
        doubled = false;
        lastClick = 0;
        return;
    }

    if (tap && lastClick != 0 && now - lastClick <= (juce::uint32) juce::MouseEvent::getDoubleClickTimeout())
    {
        lastClick = 0;
        setValue (reset, true);
        return;
    }

    lastClick = tap ? now : 0;
}

void MainComponent::VocoderPanel::chooseRoute (int picked)
{
    if (quiet)
        return;

    chosenRoute = chosenRoute == picked ? -1 : picked;
    rememberRoute (picked);
    refreshButtons();
    sharpBar.repaint();

    if (onChange)
        onChange();
}

void MainComponent::VocoderPanel::chooseSource (int picked)
{
    if (quiet)
        return;

    juce::ignoreUnused (picked);
    chosenSource = 1;
    refreshButtons();

    if (onChange)
        onChange();
}

void MainComponent::VocoderPanel::refreshButtons()
{
    samplerButton.setToggleState (true, juce::dontSendNotification);
    micButton.setToggleState (chosenRoute == 1, juce::dontSendNotification);
    rollButton.setToggleState (chosenRoute == 3, juce::dontSendNotification);
    seqButton.setToggleState (chosenRoute == 4, juce::dontSendNotification);
    powerButton.setToggleState (chosenRoute >= 0, juce::dontSendNotification);
    powerButton.setButtonText (chosenRoute >= 0 ? "On" : "Off");
}

void MainComponent::VocoderPanel::setReading (int which, int source, float mixValue, float sharpValue)
{
    quiet = true;
    chosenRoute = which == 1 || which == 3 || which == 4 ? which : -1;
    rememberRoute (which);
    juce::ignoreUnused (source);
    chosenSource = 1;
    mixBar.setValue (juce::jlimit (0.0f, 1.0f, mixValue), false);
    sharpBar.setValue (juce::jlimit (0.0f, 1.0f, sharpValue), false);
    refreshButtons();
    sharpBar.repaint();
    quiet = false;
    repaint();
}

void MainComponent::VocoderPanel::setTone (float sustainValue, float fillValue, float formantValue)
{
    quiet = true;
    sustainBar.setValue (juce::jlimit (0.0f, 1.0f, sustainValue), false);
    fillBar.setValue (juce::jlimit (0.0f, 1.0f, fillValue), false);
    formantBar.setValue (juce::jlimit (0.0f, 1.0f, formantValue * 0.5f + 0.5f), false);
    quiet = false;
}

void MainComponent::VocoderPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
}

void MainComponent::VocoderPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    const int gap = 6;
    const int captionW = 52;
    auto carrierRow = area.removeFromTop (26);
    powerButton.setBounds (carrierRow.removeFromLeft (48));
    carrierRow.removeFromLeft (12);
    carrierCaption.setBounds (carrierRow.removeFromLeft (captionW));
    samplerButton.setBounds (carrierRow.removeFromLeft (72));

    area.removeFromTop (gap);
    auto inputRow = area.removeFromTop (26);
    inputRow.removeFromLeft (60);
    inputCaption.setBounds (inputRow.removeFromLeft (captionW));
    micButton.setBounds (inputRow.removeFromLeft (44));
    inputRow.removeFromLeft (gap);
    seqButton.setBounds (inputRow.removeFromLeft (44));
    inputRow.removeFromLeft (gap);
    rollButton.setBounds (inputRow.removeFromLeft (84));

    // Dry/Wet and Sharp, then Sustain and Fill, then Formant: three columns of two rows when
    // there is room, two columns with Formant under them, or one column when narrow.
    area.removeFromTop (8);
    const bool threeColumns = area.getWidth() >= 3 * 120 + 24;
    const bool sideBySide = area.getWidth() >= 2 * 180 + 12;
    const int barW = threeColumns ? juce::jmin (180, (area.getWidth() - 24) / 3)
                                  : juce::jmin (180, juce::jmax (0, area.getWidth()));
    auto first = area.removeFromTop (22);
    mixBar.setBounds (first.removeFromLeft (barW));
    area.removeFromTop (6);
    auto second = area.removeFromTop (22);
    sharpBar.setBounds (second.removeFromLeft (barW));

    if (threeColumns)
    {
        first.removeFromLeft (12);
        second.removeFromLeft (12);
        sustainBar.setBounds (first.removeFromLeft (barW));
        fillBar.setBounds (second.removeFromLeft (barW));
        first.removeFromLeft (12);
        formantBar.setBounds (first.removeFromLeft (barW));
    }
    else if (sideBySide)
    {
        first.removeFromLeft (12);
        second.removeFromLeft (12);
        sustainBar.setBounds (first.removeFromLeft (barW));
        fillBar.setBounds (second.removeFromLeft (barW));
        area.removeFromTop (6);
        formantBar.setBounds (area.removeFromTop (22).removeFromLeft (barW));
    }
    else
    {
        for (auto* bar : { &sustainBar, &fillBar, &formantBar })
        {
            area.removeFromTop (6);
            bar->setBounds (area.removeFromTop (22).removeFromLeft (barW));
        }
    }
}

void MainComponent::publishVocoder (bool resetState)
{
    outputLevel.setVocoderTone (vocoderSustain, vocoderFill, vocoderFormant);
    outputLevel.setVocoder (vocoderRoute, vocoderSource, vocoderMix, vocoderSharp, vocoderOn, resetState);
}

void MainComponent::applyVocoderFromPanel()
{
    if (updatingVocoder)
        return;

    const int chosen = vocoderPanel.route();
    const int source = vocoderPanel.source();
    const bool on = chosen >= 0;
    const bool wasListening = vocoderOn && vocoderRoute == 1;
    const bool routeChanged = vocoderOn != on || (on && chosen != vocoderRoute) || source != vocoderSource;
    vocoderOn = on;
    vocoderSource = source;

    if (on)
        vocoderRoute = chosen;

    vocoderMix = vocoderPanel.mix();
    vocoderSharp = vocoderPanel.sharp();
    vocoderSustain = vocoderPanel.sustain();
    vocoderFill = vocoderPanel.fill();
    vocoderFormant = vocoderPanel.formant();
    storeFlag ("vocoderOn", vocoderOn);
    storeStringProperty ("vocoderRoute", vocoderRoute == 3 ? "roll" : vocoderRoute == 4 ? "seq" : "mic");
    storeStringProperty ("vocoderCarrier", "sampler");
    storeUnitProperty ("vocoderMix", vocoderMix);
    storeUnitProperty ("vocoderSharp", vocoderSharp);
    storeUnitProperty ("vocoderSustain", vocoderSustain);
    storeUnitProperty ("vocoderFill", vocoderFill);
    storeUnitProperty ("vocoderFormant", vocoderFormant * 0.5f + 0.5f);
    publishVocoder (routeChanged);

    if (! routeChanged)
        return;

    const bool listening = vocoderOn && vocoderRoute == 1;

    if (listening)
        armVocoderInput (true);
    else
    {
        if (wasListening)
            releaseVocoderInput();

        if (! vocoderOn)
            setStatus ("Vocoder off.");
        else
            setStatus (juce::String (vocoderRoute == 4 ? "The sequencer" : "The piano roll")
                       + (vocoderSource == 1 ? " speaks through the Sampler. Play Sampler keys for the pitch."
                                             : " speaks through the synth. It sits on C4 until you play synth keys."));
    }
}

bool MainComponent::preferredMicIsOpen() const
{
    const auto name = preferredInput;

    if (name.isEmpty() || isResample (name) || isDesktopAudio (name) || isHardwareLoopback (name))
        return false;

    auto* device = deviceManager.getCurrentAudioDevice();

    if (device == nullptr || device->getActiveInputChannels().countNumberOfSetBits() <= 0)
        return false;

    if (asioActive())
    {
        const int index = matchingAsioInputIndex (name);

        if (! juce::isPositiveAndBelow (index, (int) inputChoices.size()))
            return false;

        const auto& choice = inputChoices[(size_t) index];
        const auto bits = device->getActiveInputChannels();

        if (choice.count <= 0)
            return false;

        for (int channel = 0; channel < choice.count; ++channel)
            if (! bits[choice.start + channel])
                return false;

        return true;
    }

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup (setup);
    return setup.inputDeviceName == name;
}

bool MainComponent::micWanted() const
{
    if (vocoderOn && vocoderRoute == 1)
        return true;

    if (analysisWantsMic())
        return true;

    if (autoTune.on)
        return true;

    const auto state = outputLevel.looper().state();
    return outputLevel.looper().getSource() != 0
        && (looperArming || state == LooperEngine::State::waiting || state == LooperEngine::State::recording);
}

void MainComponent::armVocoderInput (bool announce)
{
    if (inputRecording || ! micWanted())
        return;

    const auto name = preferredInput;

    if (name.isEmpty() || isResample (name) || isDesktopAudio (name) || isHardwareLoopback (name))
    {
        if (announce)
            setStatus ("Choose a microphone as the input. The vocoder Mic, Auto-Tune, the looper, the tuner, and the spectrum follow it.");

        return;
    }

    if (asioActive() && inputChoices.empty())
        rebuildAsioChoices();

    const bool forVocoder = vocoderOn && vocoderRoute == 1;
    const auto listening = forVocoder
                               ? "Mic is listening to " + name
                                     + (vocoderSource == 1 ? ". Play Sampler keys for the pitch." : ". It sits on C4 until you play synth keys.")
                                     + " Record prints it. Use headphones."
                               : autoTune.on ? "Auto-Tune is listening to " + name + ". Record prints the tuned voice. Use headphones."
                               : analysisWantsMic() ? (tunerOpen ? "The tuner is listening to " : "The spectrum is listening to ") + name + "."
                                             : "The looper is listening to " + name + ".";

    if (preferredMicIsOpen())
    {
        if (announce)
            setStatus (listening);

        return;
    }

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup (setup);

    if (asioActive())
    {
        const int index = matchingAsioInputIndex (name);

        if (! juce::isPositiveAndBelow (index, (int) inputChoices.size()))
        {
            if (announce)
                setStatus ("Choose a microphone as the input. The vocoder Mic, Auto-Tune, the looper, the tuner, and the spectrum follow it.");

            return;
        }

        const auto& choice = inputChoices[(size_t) index];
        setup.inputDeviceName = setup.outputDeviceName;
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();

        for (int channel = 0; channel < choice.count; ++channel)
            setup.inputChannels.setBit (choice.start + channel);
    }
    else
    {
        setup.inputDeviceName = name;
        setup.useDefaultInputChannels = true;
        setup.inputChannels.clear();
        setup.useDefaultOutputChannels = true;
        setup.outputChannels.clear();
    }

    auto error = deviceManager.setAudioDeviceSetup (setup, true);
    auto* device = deviceManager.getCurrentAudioDevice();
    int channels = device != nullptr ? device->getActiveInputChannels().countNumberOfSetBits() : 0;

    if (device == nullptr || channels <= 0)
    {
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();
        setup.inputChannels.setBit (0);
        setup.inputChannels.setBit (1);
        setup.sampleRate = 0;
        setup.bufferSize = 0;
        error = deviceManager.setAudioDeviceSetup (setup, true);
        device = deviceManager.getCurrentAudioDevice();
        channels = device != nullptr ? device->getActiveInputChannels().countNumberOfSetBits() : 0;
    }

    if (error.isNotEmpty() || device == nullptr || channels <= 0)
    {
        if (announce)
            setStatus (error.isNotEmpty() ? error : "Could not open " + name);

        return;
    }

    if (announce)
        setStatus (listening);
}

void MainComponent::releaseVocoderInput()
{
    if (inputRecording || arrangeRecording || micWanted())
        return;

    closeInputDevice();
}

void MainComponent::keepVocoderInput()
{
    if (micWanted())
        armVocoderInput (false);
}

MainComponent::CompKnob::CompKnob()
{
    setMouseClickGrabsKeyboardFocus (false);
    setRepaintsOnMouseActivity (true);
}
