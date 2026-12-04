#include "MainShared.h"

// MainComponent: Drive and the arpeggiator.

namespace
{
const char* driveWaveName (int wave)
{
    return driveWaveNames[juce::jlimit (0, driveWaveCount - 1, wave)];
}

void drawDriveWave (juce::Graphics& g, juce::Rectangle<float> area, int wave)
{
    const float mid = area.getCentreY();
    const float amp = juce::jmax (1.0f, area.getHeight() * 0.36f);
    const float left = area.getX();
    const float span = juce::jmax (1.0f, area.getWidth());
    juce::Path path;
    // A saw is a ramp and a vertical reset. A single falling line reads as a slash.
    const bool saw = wave == 3;

    if (saw)
    {
        constexpr int teeth = 3;
        const float inset = 0.6f;
        const float x0 = left + inset;
        const float usable = juce::jmax (1.0f, span - inset * 2.0f);
        const float high = mid - amp;
        const float low = mid + amp;
        path.startNewSubPath (x0, high);

        for (int tooth = 0; tooth < teeth; ++tooth)
        {
            const float x1 = x0 + usable * (float) (tooth + 1) / (float) teeth;
            path.lineTo (x1, low);
            path.lineTo (x1, high);
        }
    }
    else if (wave >= 5)
    {
        // The newer shapes are drawn from the engine itself: a sine pushed through the curve.
        constexpr int steps = 48;
        float values[steps + 1] {};
        float peak = 0.0001f;

        for (int step = 0; step <= steps; ++step)
        {
            const float along = (float) step / (float) steps;
            values[step] = DriveEngine::shapeSample (0.6f * std::sin (along * juce::MathConstants<float>::twoPi), 4.0f, wave);
            peak = juce::jmax (peak, std::abs (values[step]));
        }

        for (int step = 0; step <= steps; ++step)
        {
            const float x = left + (float) step / (float) steps * span;
            const float y = mid - values[step] / peak * amp;

            if (step == 0)
                path.startNewSubPath (x, y);
            else
                path.lineTo (x, y);
        }
    }
    else
    {
        constexpr int steps = 28;

        for (int step = 0; step <= steps; ++step)
        {
            const float along = (float) step / (float) steps;
            float raised = 0.0f;

            if (wave <= 0)
                raised = std::tanh (3.2f * std::sin (along * juce::MathConstants<float>::twoPi));
            else if (wave == 1)
                raised = std::sin (along * juce::MathConstants<float>::twoPi);
            else if (wave == 2)
                raised = along < 0.5f ? along * 4.0f - 1.0f : 3.0f - along * 4.0f;
            else
                raised = along < 0.5f ? 1.0f : -1.0f;

            const float x = left + along * span;
            const float y = mid - raised * amp;

            if (step == 0)
                path.startNewSubPath (x, y);
            else
                path.lineTo (x, y);
        }
    }

    g.strokePath (path, saw ? juce::PathStrokeType (1.4f, juce::PathStrokeType::beveled, juce::PathStrokeType::butt)
                            : juce::PathStrokeType (1.4f));
}

class DriveWaveItem : public juce::PopupMenu::CustomComponent
{
public:
    DriveWaveItem (int waveIn, bool selectedIn)
        : wave (waveIn), selected (selectedIn)
    {
    }

    void getIdealSize (int& width, int& height) override
    {
        width = 88;
        height = 28;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (isItemHighlighted() || selected ? juce::Colour (0xff16181a)
                                                   : juce::Colour (0xff0c0c0c));

        g.setColour (juce::Colour (0xffe7e9ea));
        drawDriveWave (g, getLocalBounds().toFloat().reduced (8.0f, 4.0f), wave);
    }

    void mouseUp (const juce::MouseEvent&) override { triggerMenuItem(); }

private:
    int wave = 0;
    bool selected = false;
};

} // namespace

MainComponent::DrivePanel::WaveMenu::WaveMenu()
    : juce::Button ("drive-wave")
{
    setMouseClickGrabsKeyboardFocus (false);
    setTooltip ("Shape of the saturation.");
}

void MainComponent::DrivePanel::WaveMenu::setWave (int wave, bool notify)
{
    wave = juce::jlimit (0, driveWaveCount - 1, wave);

    if (wave == index)
        return;

    index = wave;
    repaint();

    if (notify && onPick)
        onPick();
}

void MainComponent::DrivePanel::WaveMenu::paintButton (juce::Graphics& g, bool highlighted, bool) 
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f, 1.0f);
    const bool live = isEnabled();
    g.setColour (highlighted && live ? juce::Colour (0xff16181a) : juce::Colour (0xff0c0c0c));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (juce::Colour (0xff6e7681).withAlpha (live ? 1.0f : 0.4f));
    g.drawRoundedRectangle (bounds, 6.0f, 1.0f);
    auto labelArea = bounds.reduced (6.0f, 2.0f);
    labelArea.removeFromRight (14.0f);
    g.setColour (juce::Colour (0xffe7e9ea).withAlpha (live ? 1.0f : 0.4f));
    drawDriveWave (g, labelArea.reduced (2.0f, 1.0f), index);
    const float markX = bounds.getRight() - 12.0f;
    const float markY = bounds.getCentreY();
    juce::Path chevron;
    chevron.addTriangle (markX - 4.0f, markY - 2.0f, markX + 4.0f, markY - 2.0f, markX, markY + 3.0f);
    g.fillPath (chevron);
}

void MainComponent::DrivePanel::WaveMenu::clicked()
{
    if (! isEnabled())
        return;

    juce::PopupMenu menu;
    // Without this the window uses the default striped popup, not the app face.
    menu.setLookAndFeel (&getLookAndFeel());

    for (int wave = 0; wave < driveWaveCount; ++wave)
        menu.addCustomItem (wave + 1, std::make_unique<DriveWaveItem> (wave, wave == index),
                            nullptr, driveWaveName (wave));

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                                  .withMinimumWidth (getWidth()),
                        [safe = juce::Component::SafePointer<WaveMenu> (this)] (int result)
                        {
                            if (safe == nullptr || result <= 0)
                                return;

                            safe->setWave (result - 1, true);
                        });
}

MainComponent::DrivePanel::DrivePanel()
{
    setOpaque (true);
    quiet = true;
    styleMetaButton (powerButton);
    powerButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    powerButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    powerButton.setMouseClickGrabsKeyboardFocus (false);
    powerButton.setClickingTogglesState (true);
    powerButton.setTooltip ("Turn the saturator on or off. The settings stay.");
    powerButton.onClick = [this]
    {
        if (quiet)
            return;

        if (onBegin)
            onBegin();

        powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");
        reflectColor();

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };
    const auto setup = [this] (CompKnob& knob, const juce::String& name, const juce::String& tip,
                               float resetValue, const juce::String& extra)
    {
        knob.setNameText (name);
        knob.setTooltip (tip);
        knob.setRange (0.0f, 1.0f, 0.01f, resetValue);
        knob.format = [extra] (float shown)
        {
            return juce::String (juce::roundToInt (juce::jlimit (0.0f, 1.0f, shown) * 100.0f)) + extra;
        };
        arm (knob);
        addAndMakeVisible (knob);
    };
    setup (driveKnob, "Drive",
           "How hard the sound saturates. Drag up or down. Double-click returns to 35%.",
           0.35f, "%");
    setup (filterKnob, "Cutoff",
           "How open the filter is. Low is dark, high leaves the new harmonics. Double-click returns to 75%.",
           0.75f, "%");
    setup (mixKnob, "Dry/Wet",
           "How much of the saturated sound you hear. Drag up or down. Double-click returns to 80%.",
           0.8f, "%");
    auto styleChoice = [] (juce::Label& label, const juce::String& name)
    {
        label.setText (name, juce::dontSendNotification);
        label.setFont (juce::FontOptions (13.0f));
        label.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
        label.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        label.setJustificationType (juce::Justification::centredLeft);
        label.setInterceptsMouseClicks (false, false);
    };
    styleChoice (filterLabel, "Filter");
    styleChoice (waveLabel, "Wave");
    for (int mode = 0; mode < driveFilterCount; ++mode)
        filterBox.addItem (driveFilterNames[mode], mode + 1);

    filterBox.setTooltip ("Filter after the saturation. Low, high, band, or notch; Reso Low and Reso High ring at the cutoff; "
                          "Phone is a narrow middle the Cutoff knob moves; Formant talks, and Cutoff morphs it through u, o, a, e, i.");
    filterBox.setMouseClickGrabsKeyboardFocus (false);
    filterBox.onChange = [this]
    {
        if (quiet)
            return;

        pickMode (filterBox.getSelectedId() - 1);
    };
    waveMenu.onPick = [this]
    {
        if (quiet)
            return;

        pickWave (waveMenu.getWave());
    };
    addAndMakeVisible (filterLabel);
    addAndMakeVisible (waveLabel);
    addAndMakeVisible (filterBox);
    addAndMakeVisible (waveMenu);
    routeBox.addItem ("Clips", 1);
    routeBox.addItem ("Synth", 2);
    routeBox.addItem ("Sampler", 3);
    routeBox.addItem ("Sequence", 4);
    routeBox.addItem ("Piano", 5);
    routeBox.setSelectedId (1, juce::dontSendNotification);
    routeBox.setMouseClickGrabsKeyboardFocus (false);
    routeBox.setTooltip ("Send Clips, Synth, Sampler, Sequence, or Piano through Drive. Clips is the playing clip.");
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
    addAndMakeVisible (powerButton);

    // The parts: Drive, then Color's Amp, Tape, Exciter, and Crush. A lit name is a part that is on.
    const char* partNames[] = { "Drive", "Amp", "Tape", "Exciter", "Crush" };
    const char* partTips[] = { "Drive: hard saturation in a chosen wave, then a filter. For sound design.",
                               "Amp: a guitar amp's preamp, its bass, mid, and treble, and the speaker cabinet.",
                               "Tape: gentle saturation, the low bump of tape heads, and the top rolling off with age.",
                               "Exciter: new harmonics made from the highs only, added back for air and presence.",
                               "Crush: fewer bits and a lower sample rate, in a chosen style, with a filter before or after." };

    for (int part = 0; part < partButtonCount; ++part)
    {
        auto& button = partButtons[part];
        button.setButtonText (partNames[part]);
        styleMetaButton (button);
        button.setMouseClickGrabsKeyboardFocus (false);
        button.setTooltip (juce::String (partTips[part]) + " They run in this order: Drive, Amp, Tape, Exciter, Crush.");
        button.onClick = [this, part] { showPart (part); };
        addAndMakeVisible (button);
    }

    for (auto* button : { &partPower })
    {
        styleMetaButton (*button);
        button->setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
        button->setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
        button->setMouseClickGrabsKeyboardFocus (false);
        button->setClickingTogglesState (true);
        addChildComponent (*button);
    }

    partPower.setTooltip ("Turn this part on or off. The settings stay.");
    partPower.onClick = [this]
    {
        if (quiet || shownPart == 0)
            return;

        const bool on = partPower.getToggleState();
        (shownPart == 1 ? color.ampOn : shownPart == 2 ? color.tapeOn : shownPart == 3 ? color.exciterOn : color.crushOn) = on;
        colorChanged();
    };

    for (int style = 0; style < glitchCrushStyleCount; ++style)
        crushStyleBox.addItem (glitchCrushStyles[style], style + 1);

    for (int filter = 0; filter < glitchCrushFilterCount; ++filter)
        crushFilterBox.addItem (glitchCrushFilters[filter], filter + 1);

    crushStyleBox.setTooltip ("How the bits are cut: Classic, Vintage (an old sampler), Dirty, Mu-law (a phone line), Dither (hiss), or Bit Flip.");
    crushFilterBox.setTooltip ("A filter before the crush (smoother, darker) or after it (shaping the steps). Tone sets where.");

    for (auto* box : { &crushStyleBox, &crushFilterBox })
    {
        box->setMouseClickGrabsKeyboardFocus (false);
        box->onChange = [this]
        {
            if (quiet)
                return;

            color.crushStyle = crushStyleBox.getSelectedId() - 1;
            color.crushFilter = crushFilterBox.getSelectedId() - 1;
            colorChanged();
        };
        addChildComponent (*box);
    }
    for (int cabinet = 0; cabinet < ColorSettings::cabinetCount; ++cabinet)
        cabinetBox.addItem (ColorSettings::cabinetName (cabinet), cabinet + 1);

    cabinetBox.setTooltip ("The speaker cabinet after the amp. Bigger boxes thump more and sound darker; none is the amp's raw, fizzier sound.");
    cabinetBox.setMouseClickGrabsKeyboardFocus (false);
    cabinetBox.onChange = [this]
    {
        if (quiet)
            return;

        color.ampCabinet = cabinetBox.getSelectedId() - 1;
        colorChanged();
    };
    addChildComponent (cabinetBox);

    for (auto& knob : colorKnobs)
    {
        knob.onBegin = [this] { if (! quiet && onBegin) onBegin(); };
        knob.onCommit = [this] { if (! quiet && onEnd) onEnd(); };
        addChildComponent (knob);
    }

    setReading (0.35f, 0.75f, 0.8f, 0, 0, true, false);
    showPart (0);
    quiet = false;
}

namespace
{
juce::String colorPercent (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
juce::String colorTone (float v) { const float db = (v - 0.5f) * 24.0f; return (db > 0.0f ? "+" : "") + juce::String (db, 1) + " dB"; }
juce::String colorDb (float v) { return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB"; }
juce::String colorHz (float v) { return juce::String (v / 1000.0f, 1) + " kHz"; }
juce::String colorBits (float v) { return juce::String (glitchCrushBits (v)) + " bit"; }
juce::String colorRate (float v)
{
    const int hold = 1 << juce::jlimit (0, 6, juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * 6.0f));
    return hold == 1 ? juce::String ("Full") : "1/" + juce::String (hold);
}
juce::String colorCrushTone (float v)
{
    const double hz = glitchToneHz (v);
    return hz >= 1000.0 ? juce::String (hz / 1000.0, 1) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
}

struct ColorKnob
{
    const char* name;
    float low, high, step, reset;
    juce::String (*format) (float);
    const char* tip;
    float ColorSettings::* value;
};

std::vector<ColorKnob> colorKnobsFor (int part)
{
    if (part == 1)
        return { { "Gain", 0.0f, 1.0f, 0.01f, 0.4f, colorPercent, "How hard the preamp is pushed.", &ColorSettings::ampGain },
                 { "Bass", 0.0f, 1.0f, 0.01f, 0.5f, colorTone, "The lows, around 120 Hz.", &ColorSettings::ampBass },
                 { "Mid", 0.0f, 1.0f, 0.01f, 0.5f, colorTone, "The middle, around 700 Hz.", &ColorSettings::ampMid },
                 { "Treble", 0.0f, 1.0f, 0.01f, 0.5f, colorTone, "The top, over 3 kHz.", &ColorSettings::ampTreble },
                 { "Level", -18.0f, 6.0f, 0.1f, 0.0f, colorDb, "How loud it comes out.", &ColorSettings::ampLevelDb },
                 { "Dry/Wet", 0.0f, 1.0f, 0.01f, 1.0f, colorPercent, "How much of the amp you hear against the sound going in.", &ColorSettings::ampMix } };

    if (part == 2)
        return { { "Drive", 0.0f, 1.0f, 0.01f, 0.3f, colorPercent, "How hard the tape is hit.", &ColorSettings::tapeDrive },
                 { "Warmth", 0.0f, 1.0f, 0.01f, 0.5f, colorPercent, "The low bump tape heads give, around 80 Hz.", &ColorSettings::tapeWarmth },
                 { "Age", 0.0f, 1.0f, 0.01f, 0.2f, colorPercent, "Older tape: a darker top, and a slow waver in the pitch.", &ColorSettings::tapeAge } };

    if (part == 3)
        return { { "Amount", 0.0f, 1.0f, 0.01f, 0.3f, colorPercent, "How much air is added.", &ColorSettings::exciterAmount },
                 { "From", 1000.0f, 10000.0f, 10.0f, 3500.0f, colorHz, "The frequency the highs start at.", &ColorSettings::exciterHz } };

    if (part == 4)
        return { { "Bits", 0.0f, 1.0f, 1.0f / 15.0f, ColorSettings().crushBits, colorBits, "Fewer bits: grainier and buzzier. 16 is clean.", &ColorSettings::crushBits },
                 { "Rate", 0.0f, 1.0f, 1.0f / 6.0f, ColorSettings().crushRate, colorRate, "Each step held longer: a lower sample rate, with its metallic edge.", &ColorSettings::crushRate },
                 { "Tone", 0.0f, 1.0f, 0.01f, 0.7f, colorCrushTone, "Where the filter sits, when a filter is chosen.", &ColorSettings::crushTone },
                 { "Dry/Wet", 0.0f, 1.0f, 0.01f, 1.0f, colorPercent, "How much of the crush you hear against the sound going in.", &ColorSettings::crushMix } };

    return {};
}
} // namespace

void MainComponent::DrivePanel::showPart (int part)
{
    shownPart = juce::jlimit (0, partButtonCount - 1, part);
    const bool drive = shownPart == 0;

    for (juce::Component* each : { (juce::Component*) &powerButton, (juce::Component*) &filterLabel, (juce::Component*) &filterBox,
                                   (juce::Component*) &waveLabel, (juce::Component*) &waveMenu, (juce::Component*) &driveKnob,
                                   (juce::Component*) &filterKnob, (juce::Component*) &mixKnob })
        each->setVisible (drive);

    partPower.setVisible (! drive);
    cabinetBox.setVisible (shownPart == 1);
    crushStyleBox.setVisible (shownPart == 4);
    crushFilterBox.setVisible (shownPart == 4);
    const auto specs = colorKnobsFor (shownPart);
    colorKnobCount = (int) specs.size();
    const juce::ScopedValueSetter<bool> hold (quiet, true);

    for (int k = 0; k < 6; ++k)
    {
        auto& knob = colorKnobs[k];
        knob.setVisible (k < colorKnobCount);

        if (k >= colorKnobCount)
            continue;

        const auto spec = specs[(size_t) k];
        knob.setNameText (spec.name);
        knob.setTooltip (juce::String (spec.tip) + " Double-click puts it back.");
        knob.setRange (spec.low, spec.high, spec.step, spec.reset);
        knob.format = spec.format;
        knob.onChange = [this, spec] (float value)
        {
            if (quiet)
                return;

            color.*(spec.value) = value;
            colorChanged();
        };
    }

    reflectColor();
    resized();
}

void MainComponent::DrivePanel::reflectColor()
{
    const juce::ScopedValueSetter<bool> hold (quiet, true);
    const bool on[] = { powerButton.getToggleState(), color.ampOn, color.tapeOn, color.exciterOn, color.crushOn };

    for (int part = 0; part < partButtonCount; ++part)
    {
        auto& button = partButtons[part];
        button.setToggleState (part == shownPart, juce::dontSendNotification);
        const auto lit = on[part] ? Accents::get (Accents::spectrum) : juce::Colour (0xff9197a1);
        button.setColour (juce::TextButton::textColourOffId, lit);
        button.setColour (juce::TextButton::textColourOnId, on[part] ? lit : juce::Colour (0xffe7e9ea));
        button.setEnabled (enabledNow);
    }

    if (shownPart > 0)
    {
        partPower.setToggleState (enabledNow && on[shownPart], juce::dontSendNotification);
        partPower.setButtonText (partPower.getToggleState() ? "On" : "Off");
        partPower.setEnabled (enabledNow);
        cabinetBox.setSelectedId (color.ampCabinet + 1, juce::dontSendNotification);
        cabinetBox.setEnabled (enabledNow);
        crushStyleBox.setSelectedId (juce::jlimit (0, glitchCrushStyleCount - 1, color.crushStyle) + 1, juce::dontSendNotification);
        crushFilterBox.setSelectedId (juce::jlimit (0, glitchCrushFilterCount - 1, color.crushFilter) + 1, juce::dontSendNotification);
        crushStyleBox.setEnabled (enabledNow);
        crushFilterBox.setEnabled (enabledNow);
        const auto specs = colorKnobsFor (shownPart);

        for (int k = 0; k < colorKnobCount; ++k)
        {
            colorKnobs[k].setValue (color.*(specs[(size_t) k].value), false);
            colorKnobs[k].setEnabled (enabledNow);
        }
    }

    repaint();
}

void MainComponent::DrivePanel::colorChanged()
{
    if (onBegin)
        onBegin();

    reflectColor();

    if (onChange)
        onChange();

    if (onEnd)
        onEnd();
}

void MainComponent::DrivePanel::setColor (const ColorSettings& next)
{
    color = next;
    reflectColor();
}

void MainComponent::DrivePanel::switchOff()
{
    if (powerButton.getToggleState() && powerButton.isEnabled())
        powerButton.triggerClick();

    if (color.active() && enabledNow)
    {
        color.ampOn = color.tapeOn = color.exciterOn = color.crushOn = false;
        colorChanged();
    }
}

void MainComponent::DrivePanel::pickMode (int mode)
{
    mode = juce::jlimit (0, driveFilterCount - 1, mode);

    if (chosenMode == mode)
        return;

    if (! quiet && onBegin)
        onBegin();

    chosenMode = mode;
    filterBox.setSelectedId (chosenMode + 1, juce::dontSendNotification);

    if (! quiet && onChange)
        onChange();

    if (! quiet && onEnd)
        onEnd();
}

void MainComponent::DrivePanel::pickWave (int wave)
{
    wave = juce::jlimit (0, driveWaveCount - 1, wave);

    if (chosenWave == wave)
        return;

    if (! quiet && onBegin)
        onBegin();

    chosenWave = wave;
    waveMenu.setWave (chosenWave, false);

    if (! quiet && onChange)
        onChange();

    if (! quiet && onEnd)
        onEnd();
}

void MainComponent::DrivePanel::arm (CompKnob& knob)
{
    knob.onBegin = [this] { if (! quiet && onBegin) onBegin(); };
    knob.onChange = [this] (float) { if (! quiet && onChange) onChange(); };
    knob.onCommit = [this] { if (! quiet && onEnd) onEnd(); };
}

float MainComponent::DrivePanel::drive() const { return driveKnob.getValue(); }

float MainComponent::DrivePanel::filter() const { return filterKnob.getValue(); }

float MainComponent::DrivePanel::mix() const { return mixKnob.getValue(); }

void MainComponent::DrivePanel::setRoute (int route)
{
    chosenRoute = juce::jlimit (0, 4, route);
    routeBox.setSelectedId (chosenRoute + 1, juce::dontSendNotification);
}

void MainComponent::DrivePanel::setReading (float driveAmount, float filterAmount, float mixAmount, int mode,
                                            int wave, bool enabled, bool on)
{
    quiet = true;
    driveKnob.setValue (driveAmount, false);
    filterKnob.setValue (filterAmount, false);
    mixKnob.setValue (mixAmount, false);
    chosenMode = juce::jlimit (0, driveFilterCount - 1, mode);
    chosenWave = juce::jlimit (0, driveWaveCount - 1, wave);
    filterBox.setSelectedId (chosenMode + 1, juce::dontSendNotification);
    waveMenu.setWave (chosenWave, false);
    powerButton.setToggleState (enabled && on, juce::dontSendNotification);
    powerButton.setEnabled (enabled);
    powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");
    filterBox.setEnabled (enabled);
    waveMenu.setEnabled (enabled);

    for (auto* knob : { &driveKnob, &filterKnob, &mixKnob })
        knob->setEnabled (enabled);

    enabledNow = enabled;
    quiet = false;
    reflectColor();
}

void MainComponent::DrivePanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));
}

void MainComponent::DrivePanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);

    // The parts, with the target at the right.
    {
        auto tabs = area.removeFromTop (26);
        clipChip.setBounds (tabs.removeFromRight (juce::jmin (188, juce::jmax (0, tabs.getWidth() - 300))));

        for (auto& button : partButtons)
        {
            button.setBounds (tabs.removeFromLeft (juce::jmin (68, tabs.getWidth())));
            tabs.removeFromLeft (juce::jmin (4, tabs.getWidth()));
        }

        area.removeFromTop (6);
    }

    // Amp, Tape, Exciter, or Crush: its On, the cabinet for the amp or Crush's style and filter, and its knobs.
    if (shownPart > 0)
    {
        auto top = area.removeFromTop (26);
        partPower.setBounds (top.removeFromLeft (52));
        top.removeFromLeft (8);
        cabinetBox.setBounds (top.withWidth (juce::jmin (140, top.getWidth())));
        crushStyleBox.setBounds (top.removeFromLeft (juce::jmin (120, top.getWidth())));
        top.removeFromLeft (juce::jmin (8, top.getWidth()));
        crushFilterBox.setBounds (top.removeFromLeft (juce::jmin (120, top.getWidth())));
        area.removeFromTop (6);
        const int knobGap = 12;
        const int count = juce::jmax (1, colorKnobCount);
        const int slotW = juce::jmin (120, juce::jmax (0, (area.getWidth() - knobGap * (count - 1)) / count));

        for (int k = 0; k < colorKnobCount; ++k)
            colorKnobs[k].setBounds (area.getX() + k * (slotW + knobGap), area.getY(), slotW, area.getHeight());

        return;
    }

    auto top = area.removeFromTop (26);
    powerButton.setBounds (top.removeFromLeft (52));

    if (top.getWidth() > 8)
        top.removeFromLeft (8);

    filterLabel.setBounds (top.removeFromLeft (juce::jmin (48, top.getWidth())));
    top.removeFromLeft (juce::jmin (4, top.getWidth()));
    filterBox.setBounds (top.removeFromLeft (juce::jmin (100, top.getWidth())));
    top.removeFromLeft (juce::jmin (10, top.getWidth()));
    waveLabel.setBounds (top.removeFromLeft (juce::jmin (40, top.getWidth())));
    top.removeFromLeft (juce::jmin (4, top.getWidth()));
    waveMenu.setBounds (top.removeFromLeft (juce::jmin (112, top.getWidth())));
    area.removeFromTop (6);
    const int knobGap = 12;
    const int slotW = juce::jmax (0, (area.getWidth() - knobGap * 2) / 3);
    driveKnob.setBounds (area.getX(), area.getY(), slotW, area.getHeight());
    filterKnob.setBounds (area.getX() + slotW + knobGap, area.getY(), slotW, area.getHeight());
    mixKnob.setBounds (area.getX() + (slotW + knobGap) * 2, area.getY(), slotW, area.getHeight());
}

MainComponent::ArpPanel::ArpPanel()
{
    setOpaque (true);
    quiet = true;
    const auto style = [] (juce::TextButton& button, const juce::String& tip)
    {
        styleMetaButton (button);
        button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
        button.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
        button.setMouseClickGrabsKeyboardFocus (false);
        button.setClickingTogglesState (true);
        button.setTooltip (tip);
    };
    style (synthButton, "Turn this arpeggio on or off. Synth, Sampler, and a clip each keep their own pattern.");
    style (samplerButton, "Step through the notes held on the sampler.");
    synthButton.setButtonText ("Off");
    synthButton.onClick = [this]
    {
        if (quiet)
            return;

        synthButton.setButtonText (synthButton.getToggleState() ? "On" : "Off");
        emit (true);
    };
    samplerButton.setVisible (false);
    clipChip.setTooltip ("Choose Drums, Seq, Synth, Piano, Sampler, Looper, Vocoder, or a clip. Drop a clip to give it its own settings. Switching back keeps what you set.");
    clipChip.onDrop = [this] (const juce::String& id)
    {
        if (onClipDrop)
            onClipDrop (id);
    };
    clipChip.onPick = [this] (const juce::String& id) { if (onPick) onPick (id); };
    patternKnob.setNameText ("Pattern");
    patternKnob.setTooltip ("Up, down, up and down, octave, fifths, random, or Custom. Custom plays the pattern you draw below. Click for the next setting, or drag one step at a time.");
    patternKnob.setRange (0.0f, (float) (arpPatternCount - 1), 1.0f, 0.0f);
    patternKnob.setStepped (true);
    patternKnob.format = [] (float shown) { return juce::String (arpPatternName (juce::roundToInt (shown))); };
    rateKnob.setNameText ("Rate");
    rateKnob.setTooltip ("How fast the pattern moves, in notes at the current tempo.");
    rateKnob.setRange (0.0f, 5.0f, 1.0f, 2.0f);
    rateKnob.setStepped (true);
    rateKnob.format = [] (float shown) { return juce::String (arpRateName (juce::roundToInt (shown))); };
    octaveKnob.setNameText ("Octaves");
    octaveKnob.setTooltip ("How many octaves the pattern climbs. Click for the next one. Double-click returns to 2.");
    octaveKnob.setRange (1.0f, 4.0f, 1.0f, 2.0f);
    octaveKnob.setStepped (true);
    octaveKnob.format = [] (float shown) { return juce::String (juce::roundToInt (shown)); };
    gateKnob.setNameText ("Gate");
    gateKnob.setTooltip ("How long each note sounds. Click or drag in steps. Double-click returns to 70%.");
    gateKnob.setRange (0.15f, 1.0f, 0.01f, 0.7f);
    gateKnob.setStepped (true);
    gateKnob.format = [] (float shown)
    {
        return juce::String (juce::roundToInt (juce::jlimit (0.0f, 1.0f, shown) * 100.0f)) + "%";
    };
    arm (patternKnob);
    arm (rateKnob);
    arm (octaveKnob);
    arm (gateKnob);
    addAndMakeVisible (synthButton);
    addChildComponent (samplerButton);
    samplerButton.setVisible (false);
    addAndMakeVisible (clipChip);
    addAndMakeVisible (patternKnob);
    addAndMakeVisible (rateKnob);
    addAndMakeVisible (octaveKnob);
    addAndMakeVisible (gateKnob);

    patternGrid.setTooltip ("Draw your own arpeggio; drawing switches the pattern to Custom. Each column is a step and each row is semitones above the lowest held note. Click a lit cell again to make that step a rest. Click past the end to add steps. The strip under it shifts a step's octave: click to go up, Shift-click to go down.");
    patternGrid.onEdited = [this] { patternEdited(); };
    patternGrid.onClear = [this] { clearButton.triggerClick(); };

    for (auto* button : { &fewerButton, &moreButton, &clearButton, &shiftLeftButton, &shiftRightButton, &randomButton,
                          &slotButtons[0], &slotButtons[1], &slotButtons[2], &slotButtons[3] })
    {
        styleMetaButton (*button);
        button->setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe7e9ea));
        button->setMouseClickGrabsKeyboardFocus (false);
    }

    fewerButton.setTooltip ("One step shorter.");
    moreButton.setTooltip ("One step longer. The new step starts as a rest.");
    clearButton.setTooltip ("Make every step a rest.");
    fewerButton.onClick = [this]
    {
        auto& custom = arpCustom();
        custom.length.store (juce::jmax (1, custom.size() - 1));
        patternEdited();
    };
    moreButton.onClick = [this]
    {
        auto& custom = arpCustom();
        const int len = custom.size();

        if (len >= ArpCustom::maxSteps)
            return;

        custom.steps[len].store (ArpCustom::rest);
        custom.length.store (len + 1);
        patternEdited();
    };
    clearButton.onClick = [this]
    {
        auto& custom = arpCustom();

        for (auto& step : custom.steps)
            step.store (ArpCustom::rest);

        for (auto& octave : custom.octaves)
            octave.store (0);

        patternEdited();
    };
    shiftLeftButton.setTooltip ("Move every step one place earlier. The first step wraps to the end.");
    shiftRightButton.setTooltip ("Move every step one place later. The last step wraps to the start.");
    randomButton.setTooltip ("Draw a new pattern from the notes of a minor pentatonic, with a few rests and octave jumps. Click again for another.");

    const auto rotate = [this] (int by)
    {
        auto& custom = arpCustom();
        const int len = custom.size();
        int notes[ArpCustom::maxSteps];
        int octs[ArpCustom::maxSteps];

        for (int index = 0; index < len; ++index)
        {
            notes[index] = custom.stepAt (index);
            octs[index] = custom.octaveAt (index);
        }

        for (int index = 0; index < len; ++index)
        {
            const int from = ((index - by) % len + len) % len;
            custom.steps[index].store (notes[from]);
            custom.octaves[index].store (octs[from]);
        }

        patternEdited();
    };
    shiftLeftButton.onClick = [rotate] { rotate (-1); };
    shiftRightButton.onClick = [rotate] { rotate (1); };
    randomButton.onClick = [this]
    {
        static const int scale[] = { 0, 3, 5, 7, 10, 12 };
        auto& custom = arpCustom();
        const int len = custom.size();

        for (int index = 0; index < len; ++index)
        {
            // The first step stays on the root so the pattern lands on the chord.
            const bool rest = index > 0 && dice.nextInt (6) == 0;
            custom.steps[index].store (rest ? ArpCustom::rest : index == 0 ? 0 : scale[dice.nextInt (6)]);
            custom.octaves[index].store (index > 0 && dice.nextInt (5) == 0 ? 1 : 0);
        }

        patternEdited();
    };

    for (int index = 0; index < 4; ++index)
    {
        slotButtons[index].setClickingTogglesState (false);
        slotButtons[index].setTooltip ("Variation " + slotButtons[index].getButtonText()
                                       + ". Each keeps its own drawn pattern; click one to play and edit it.");
        slotButtons[index].onClick = [this, index] { chooseSlot (index); };
        addChildComponent (slotButtons[index]);
    }

    addChildComponent (shiftLeftButton);
    addChildComponent (shiftRightButton);
    addChildComponent (randomButton);
    stepsLabel.setJustificationType (juce::Justification::centred);
    stepsLabel.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
    stepsLabel.setFont (juce::FontOptions (12.0f));
    stepsLabel.setInterceptsMouseClicks (false, false);
    addChildComponent (patternGrid);
    addChildComponent (fewerButton);
    addChildComponent (moreButton);
    addChildComponent (stepsLabel);
    addChildComponent (clearButton);

    ArpSettings initial;
    setReading (initial);
    quiet = false;
}

void MainComponent::ArpPanel::arm (CompKnob& knob)
{
    knob.onBegin = [this] {};
    knob.onChange = [this] (float) { if (! quiet) emit (false); };
    knob.onCommit = [this] { if (! quiet) emit (true); };
}

void MainComponent::ArpPanel::emit (bool commit)
{
    syncCreator();

    if (onChange)
        onChange();

    if (commit && onCommit)
        onCommit();
}

void MainComponent::ArpPanel::syncCreator()
{
    // The creator always shows, so a pattern can be drawn without choosing Custom first.
    const bool want = true;

    if (want == showingCreator && patternGrid.isVisible())
        return;

    showingCreator = want;

    for (juce::Component* part : { (juce::Component*) &patternGrid, (juce::Component*) &fewerButton,
                                   (juce::Component*) &moreButton, (juce::Component*) &stepsLabel,
                                   (juce::Component*) &clearButton, (juce::Component*) &shiftLeftButton,
                                   (juce::Component*) &shiftRightButton, (juce::Component*) &randomButton,
                                   (juce::Component*) &slotButtons[0], (juce::Component*) &slotButtons[1],
                                   (juce::Component*) &slotButtons[2], (juce::Component*) &slotButtons[3] })
        part->setVisible (want);

    resized();

    if (onLayout)
        onLayout();
}

void MainComponent::ArpPanel::refreshSteps()
{
    const int len = arpCustom().size();
    stepsLabel.setText (juce::String (len) + (len == 1 ? " step" : " steps"), juce::dontSendNotification);
    fewerButton.setEnabled (len > 1);
    moreButton.setEnabled (len < ArpCustom::maxSteps);
    patternGrid.repaint();
}

void MainComponent::ArpPanel::patternEdited()
{
    refreshSteps();
    slotPatterns[slot] = arpCustom().toText();

    // Drawing plays what was drawn: the pattern switches to Custom.
    if (juce::roundToInt (patternKnob.getValue()) != arpCustomPattern)
    {
        patternKnob.setValue ((float) arpCustomPattern, false);
        emit (true);
    }

    if (onPatternEdited)
        onPatternEdited();
}

void MainComponent::ArpPanel::chooseSlot (int next)
{
    next = juce::jlimit (0, 3, next);
    slotPatterns[slot] = arpCustom().toText();

    // An empty variation starts as a copy of the one showing.
    if (slotPatterns[next].isEmpty())
        slotPatterns[next] = slotPatterns[slot];

    slot = next;
    arpCustom().fromText (slotPatterns[slot]);
    refreshSlots();
    patternEdited();
}

void MainComponent::ArpPanel::refreshSlots()
{
    for (int index = 0; index < 4; ++index)
    {
        slotButtons[index].setToggleState (index == slot, juce::dontSendNotification);
        slotButtons[index].setColour (juce::TextButton::textColourOffId,
                                      index == slot ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
    }
}

juce::String MainComponent::ArpPanel::slotsText() const
{
    juce::StringArray parts;
    parts.add (juce::String (slot));

    for (int index = 0; index < 4; ++index)
        parts.add (index == slot ? arpCustom().toText() : slotPatterns[index]);

    return parts.joinIntoString ("|");
}

void MainComponent::ArpPanel::setSlotsText (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text, "|", "");

    if (parts.size() >= 5)
    {
        slot = juce::jlimit (0, 3, parts[0].getIntValue());

        for (int index = 0; index < 4; ++index)
            slotPatterns[index] = parts[index + 1];

        if (slotPatterns[slot].isNotEmpty())
            arpCustom().fromText (slotPatterns[slot]);
    }
    else
    {
        slot = 0;
        slotPatterns[0] = arpCustom().toText();
    }

    refreshSlots();
    refreshSteps();
}

juce::Rectangle<int> MainComponent::ArpPanel::PatternGrid::cells() const
{
    return getLocalBounds().withTrimmedLeft (26).withTrimmedBottom (20);
}

juce::Rectangle<int> MainComponent::ArpPanel::PatternGrid::octaveLane() const
{
    return getLocalBounds().withTrimmedLeft (26).removeFromBottom (18);
}

bool MainComponent::ArpPanel::PatternGrid::cellAt (juce::Point<int> at, int& column, int& semitone) const
{
    const auto area = cells();

    if (area.isEmpty())
        return false;

    const int rows = ArpCustom::maxSemitone + 1;
    column = juce::jlimit (0, ArpCustom::maxSteps - 1, (at.x - area.getX()) * ArpCustom::maxSteps / area.getWidth());
    const int row = juce::jlimit (0, rows - 1, (at.y - area.getY()) * rows / area.getHeight());
    semitone = ArpCustom::maxSemitone - row;
    return at.x >= area.getX();
}

void MainComponent::ArpPanel::PatternGrid::place (int column, int semitone)
{
    auto& custom = arpCustom();
    const int len = custom.size();

    if (column >= len)
    {
        if (erasing)
            return;

        for (int index = len; index < column; ++index)
            custom.steps[index].store (ArpCustom::rest);

        custom.length.store (column + 1);
        changed = true;
    }

    const int now = custom.stepAt (column);
    const int next = erasing ? (now == semitone ? ArpCustom::rest : now) : semitone;

    if (next != now)
    {
        custom.steps[column].store (next);
        changed = true;
    }

    repaint();
}

void MainComponent::ArpPanel::PatternGrid::mouseDown (const juce::MouseEvent& event)
{
    int column = 0, semitone = 0;
    changed = false;

    // The octave strip: click raises that step an octave, Shift-click lowers it, wrapping round.
    if (const auto lane = octaveLane(); lane.contains (event.getPosition()))
    {
        auto& custom = arpCustom();
        const int at = juce::jlimit (0, ArpCustom::maxSteps - 1, (event.x - lane.getX()) * ArpCustom::maxSteps / juce::jmax (1, lane.getWidth()));

        if (at >= custom.size())
            return;

        const int span = ArpCustom::maxOctave - ArpCustom::minOctave + 1;
        const int now = custom.octaveAt (at) - ArpCustom::minOctave;
        const int next = (now + (event.mods.isShiftDown() || event.mods.isPopupMenu() ? span - 1 : 1)) % span;
        custom.octaves[at].store (next + ArpCustom::minOctave);
        repaint();

        if (onEdited)
            onEdited();

        return;
    }
    if (event.mods.isPopupMenu())
    {
        showGridMenu (*this, "Clear pattern", onClear);
        return;
    }

    painting = cellAt (event.getPosition(), column, semitone);

    if (! painting)
        return;

    const auto& custom = arpCustom();
    erasing = column < custom.size() && custom.stepAt (column) == semitone;
    place (column, semitone);
}

void MainComponent::ArpPanel::PatternGrid::mouseDrag (const juce::MouseEvent& event)
{
    int column = 0, semitone = 0;

    if (painting && cellAt (event.getPosition(), column, semitone))
        place (column, semitone);
}

void MainComponent::ArpPanel::PatternGrid::mouseUp (const juce::MouseEvent&)
{
    painting = false;

    if (changed && onEdited)
        onEdited();

    changed = false;
}

void MainComponent::ArpPanel::PatternGrid::paint (juce::Graphics& g)
{
    const auto area = cells();

    if (area.isEmpty())
        return;

    const auto& custom = arpCustom();
    const int len = custom.size();
    const int rows = ArpCustom::maxSemitone + 1;
    const auto colX = [&] (int column) { return area.getX() + column * area.getWidth() / ArpCustom::maxSteps; };
    const auto rowY = [&] (int row) { return area.getY() + row * area.getHeight() / rows; };

    g.setColour (juce::Colour (0xff0b0d0e));
    g.fillRect (area);
    g.setColour (juce::Colour (0xff15191b));
    g.fillRect (area.withLeft (colX (len)));
    g.setColour (juce::Colour (0xff12161a));
    g.fillRect (area.getX(), rowY (rows - 1), colX (len) - area.getX(), rowY (rows) - rowY (rows - 1));

    g.setFont (juce::FontOptions (10.0f));

    for (int row = 0; row < rows; ++row)
    {
        const int semitone = ArpCustom::maxSemitone - row;

        if (semitone == 0 || semitone == 7 || semitone == 12)
        {
            g.setColour (juce::Colour (0xff6e7681));
            g.drawText (semitone == 0 ? "Root" : "+" + juce::String (semitone),
                        juce::Rectangle<int> (0, rowY (row), area.getX() - 4, rowY (row + 1) - rowY (row)).expanded (0, 2),
                        juce::Justification::centredRight, false);
        }

        if (row > 0)
        {
            g.setColour (juce::Colour (semitone == 11 || semitone == 6 ? 0xff2a3134 : 0xff1a1f22));
            g.fillRect (area.getX(), rowY (row), area.getWidth(), 1);
        }
    }

    for (int column = 1; column < ArpCustom::maxSteps; ++column)
    {
        g.setColour (juce::Colour (column % 4 == 0 ? 0xff2f373b : 0xff1a1f22));
        g.fillRect (colX (column), area.getY(), 1, area.getHeight());
    }

    for (int column = 0; column < len; ++column)
    {
        const int semitone = custom.stepAt (column);

        if (semitone < 0)
            continue;

        const int row = ArpCustom::maxSemitone - semitone;
        const auto cell = juce::Rectangle<int> (colX (column), rowY (row), colX (column + 1) - colX (column), rowY (row + 1) - rowY (row))
                              .reduced (1);
        g.setColour (juce::Colour (0xffc5cacf));
        g.fillRect (cell);
    }

    g.setColour (juce::Colour (0xff6e7681));
    g.fillRect (colX (len) - 1, area.getY(), 2, area.getHeight());
    g.setColour (juce::Colour (0xff22282a));
    g.drawRect (area);

    // The octave strip: each step's shift, lit when it moves the note.
    const auto lane = octaveLane();
    g.setColour (juce::Colour (0xff6e7681));
    g.setFont (juce::FontOptions (10.0f));
    g.drawText ("Oct", juce::Rectangle<int> (0, lane.getY(), lane.getX() - 4, lane.getHeight()), juce::Justification::centredRight, false);

    for (int column = 0; column < ArpCustom::maxSteps; ++column)
    {
        const auto cell = juce::Rectangle<int> (colX (column), lane.getY(), colX (column + 1) - colX (column), lane.getHeight()).reduced (1, 1);

        if (column >= len)
        {
            g.setColour (juce::Colour (0xff15191b));
            g.fillRect (cell);
            continue;
        }

        const int octave = custom.octaveAt (column);
        g.setColour (octave != 0 ? juce::Colour (0xff3a4046) : juce::Colour (0xff0b0d0e));
        g.fillRect (cell);
        g.setColour (octave != 0 ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff3a4046));
        g.drawText (octave > 0 ? "+" + juce::String (octave) : juce::String (octave), cell, juce::Justification::centred, false);
    }
}

void MainComponent::ArpPanel::setReading (const ArpSettings& settings)
{
    quiet = true;
    synthButton.setToggleState (settings.on, juce::dontSendNotification);
    synthButton.setButtonText (settings.on ? "On" : "Off");
    samplerButton.setVisible (false);
    patternKnob.setValue ((float) juce::jlimit (0, arpPatternCount - 1, settings.pattern), false);
    rateKnob.setValue ((float) juce::jlimit (0, arpRateCount - 1, settings.rate), false);
    octaveKnob.setValue ((float) juce::jlimit (1, 4, settings.octaves), false);
    gateKnob.setValue (juce::jlimit (0.15f, 1.0f, settings.gate), false);
    refreshSteps();
    syncCreator();
    quiet = false;
    repaint();
}

ArpSettings MainComponent::ArpPanel::settings() const
{
    ArpSettings current;
    current.on = synthButton.getToggleState();
    current.sample = false;
    current.synth = false;
    current.sampler = false;
    current.pattern = juce::jlimit (0, arpPatternCount - 1, juce::roundToInt (patternKnob.getValue()));
    current.rate = juce::jlimit (0, arpRateCount - 1, juce::roundToInt (rateKnob.getValue()));
    current.octaves = juce::jlimit (1, 4, juce::roundToInt (octaveKnob.getValue()));
    current.gate = juce::jlimit (0.15f, 1.0f, gateKnob.getValue());
    return current;
}

void MainComponent::ArpPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));
    g.setColour (juce::Colour (0xff22282a));
    g.drawRect (getLocalBounds());
}

void MainComponent::ArpPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto top = area.removeFromTop (26);
    clipChip.setBounds (top.removeFromRight (juce::jmin (188, juce::jmax (0, top.getWidth() - 60))));

    if (top.getWidth() > 8)
        top.removeFromRight (8);

    synthButton.setBounds (top.removeFromLeft (52));
    samplerButton.setVisible (false);
    samplerButton.setBounds ({});
    area.removeFromTop (8);

    if (showingCreator)
    {
        auto creator = area.removeFromBottom (juce::jmin (area.getHeight(), creatorHeight() - 8));
        area.removeFromBottom (8);
        auto side = creator.removeFromLeft (76);
        creator.removeFromLeft (8);
        stepsLabel.setBounds (side.removeFromTop (20));
        side.removeFromTop (4);
        auto nudge = side.removeFromTop (24);
        fewerButton.setBounds (nudge.removeFromLeft (nudge.getWidth() / 2 - 2));
        nudge.removeFromLeft (4);
        moreButton.setBounds (nudge);
        side.removeFromTop (6);
        auto shift = side.removeFromTop (24);
        shiftLeftButton.setBounds (shift.removeFromLeft (shift.getWidth() / 2 - 2));
        shift.removeFromLeft (4);
        shiftRightButton.setBounds (shift);
        side.removeFromTop (6);
        randomButton.setBounds (side.removeFromTop (24));
        side.removeFromTop (6);
        clearButton.setBounds (side.removeFromTop (24));
        // Variations A to D over the grid.
        auto slots = creator.removeFromTop (24);
        creator.removeFromTop (6);
        slots.removeFromLeft (26);

        for (auto& button : slotButtons)
        {
            button.setBounds (slots.removeFromLeft (juce::jmin (32, slots.getWidth())));
            slots.removeFromLeft (4);
        }

        patternGrid.setBounds (creator);
    }
    const int gap = 12;
    const int slotW = juce::jmax (0, (area.getWidth() - gap * 3) / 4);
    patternKnob.setBounds (area.getX(), area.getY(), slotW, area.getHeight());
    rateKnob.setBounds (area.getX() + (slotW + gap), area.getY(), slotW, area.getHeight());
    octaveKnob.setBounds (area.getX() + (slotW + gap) * 2, area.getY(), slotW, area.getHeight());
    gateKnob.setBounds (area.getX() + (slotW + gap) * 3, area.getY(), slotW, area.getHeight());
}
