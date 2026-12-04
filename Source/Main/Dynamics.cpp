#include "MainShared.h"

// MainComponent: Compressor, gate, and limiter.

void MainComponent::CompKnob::setNameText (const juce::String& text)
{
    nameText = text;
    repaint();
}

void MainComponent::CompKnob::setRange (float minValue, float maxValue, float stepValue, float resetValue)
{
    minimum = minValue;
    maximum = juce::jmax (minValue, maxValue);
    wheelStep = stepValue > 0.0f ? stepValue : 0.1f;
    reset = juce::jlimit (minimum, maximum, resetValue);
    value = juce::jlimit (minimum, maximum, value);
}

void MainComponent::CompKnob::setSnap (float step)
{
    snap = step > 0.0f ? step : 0.0f;
}

void MainComponent::CompKnob::setStepped (bool on)
{
    stepped = on;

    if (on && wheelStep > 0.0f)
        snap = wheelStep;
}

void MainComponent::CompKnob::setValue (float shown, bool notify)
{
    if (snap > 0.0f)
        shown = std::round (shown / snap) * snap;

    shown = juce::jlimit (minimum, maximum, shown);

    if (std::abs (shown - value) <= 0.00005f)
        return;

    value = shown;
    repaint();

    if (notify && onChange)
        onChange (value);
}

void MainComponent::CompKnob::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const float valueH = 15.0f;
    const float nameH = 13.0f;
    auto valueArea = bounds.removeFromBottom (valueH);
    auto nameArea = bounds.removeFromBottom (nameH);
    const float side = juce::jmin (32.0f, bounds.getWidth(), bounds.getHeight());
    const bool enabled = isEnabled();
    const bool hot = enabled && (isMouseOverOrDragging() || adjusting);
    const auto valueText = format != nullptr ? format (value) : juce::String (value, 2);

    auto textRect = [] (juce::Rectangle<float> area)
    {
        return juce::Rectangle<int> (juce::roundToInt (area.getX()), juce::roundToInt (area.getY()),
                                     juce::roundToInt (area.getWidth()), juce::roundToInt (area.getHeight()));
    };

    g.setFont (juce::FontOptions (11.0f));
    g.setColour (juce::Colour (0xff9197a1));
    g.drawFittedText (nameText, textRect (nameArea), juce::Justification::centred, 1, 0.7f);
    g.setFont (juce::FontOptions (12.0f));
    g.setColour (enabled ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
    g.drawFittedText (valueText, textRect (valueArea), juce::Justification::centred, 1, 0.7f);

    if (side < 8.0f)
        return;

    auto circle = juce::Rectangle<float> (side, side).withCentre (bounds.getCentre());
    FlatKnobLook look;
    look.hot = hot;
    look.enabled = enabled;
    look.bipolar = minimum < 0.0f && maximum > 0.0f;
    paintFlatKnob (g, circle, (value - minimum) / juce::jmax (0.0001f, maximum - minimum), look);
}

void MainComponent::CompKnob::mouseDown (const juce::MouseEvent& event)
{
    if (! isEnabled())
        return;

    if (event.getNumberOfClicks() >= 2)
    {
        doubled = true;

        if (onBegin)
            onBegin();

        setValue (reset, true);

        if (onCommit)
            onCommit();

        return;
    }

    doubled = false;

    if (onBegin)
        onBegin();

    origin = value;
    adjusting = false;
}

void MainComponent::CompKnob::mouseDrag (const juce::MouseEvent& event)
{
    if (! isEnabled() || doubled)
        return;

    const float span = juce::jmax (0.0001f, maximum - minimum);
    const int positions = (int) std::round (span / juce::jmax (0.0001f, wheelStep)) + 1;

    if (stepped && positions < 128)
    {
        const int jumped = -event.getDistanceFromDragStartY() / 16;

        if (jumped != 0)
            adjusting = true;

        setValue (origin + (float) jumped * wheelStep, true);
        return;
    }

    const float shown = origin - (float) event.getDistanceFromDragStartY() * span / 150.0f;

    if (std::abs (event.getDistanceFromDragStartY()) >= 2)
        adjusting = true;

    setValue (shown, true);
}

void MainComponent::CompKnob::mouseUp (const juce::MouseEvent& event)
{
    if (! isEnabled())
        return;

    const bool dragged = adjusting;
    adjusting = false;
    repaint();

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

        if (onCommit)
            onCommit();

        return;
    }

    lastClick = tap ? now : 0;

    if (stepped && ! dragged)
    {
        const float span = juce::jmax (0.0001f, maximum - minimum);
        const int positions = (int) std::round (span / juce::jmax (0.0001f, wheelStep)) + 1;
        float next = value + wheelStep;

        if (positions < 128 && next > maximum + 0.0001f)
            next = minimum;

        setValue (next, true);
    }

    if (onCommit)
        onCommit();
}

MainComponent::CompPanel::CompPanel()
{
    setOpaque (true);
    quiet = true;

    styleMetaButton (powerButton);
    powerButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    powerButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    powerButton.setMouseClickGrabsKeyboardFocus (false);
    powerButton.setClickingTogglesState (true);
    powerButton.setTooltip ("Turn the compressor on or off. The settings stay.");
    powerButton.onClick = [this]
    {
        if (quiet)
            return;

        if (onBegin)
            onBegin();

        powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };

    const auto setup = [this] (CompKnob& knob, const juce::String& name, const juce::String& tip,
                               float minValue, float maxValue, float stepValue, float resetValue,
                               std::function<juce::String (float)> text)
    {
        knob.setNameText (name);
        knob.setTooltip (tip);
        knob.setRange (minValue, maxValue, stepValue, resetValue);
        knob.format = std::move (text);
        arm (knob);
        addAndMakeVisible (knob);
    };
    const auto hundredths = [] (float shown)
    {
        const int scaled = juce::roundToInt (shown * 100.0f);
        const bool negative = scaled < 0;
        const int absScaled = negative ? -scaled : scaled;
        return (negative ? "-" : "") + juce::String (absScaled / 100) + "."
             + juce::String (absScaled % 100).paddedLeft ('0', 2);
    };
    setup (threshKnob, "Thresh",
           "Level where compression starts. Drag up or down. Double-click returns to -18 dB.",
           -48.0f, 0.0f, 0.1f, -18.0f,
           [hundredths] (float shown) { return hundredths (shown) + " dB"; });
    threshKnob.setSnap (0.01f);
    setup (ratioKnob, "Ratio",
           "How hard it compresses, from 1:1 to 20:1. Drag up or down. Double-click returns to 4.",
           1.0f, 20.0f, 0.1f, 4.0f,
           [] (float shown) { return juce::String (shown, 2) + ":1"; });
    setup (attackKnob, "Attack",
           "How fast the compressor grabs, in milliseconds. Drag up or down. Double-click returns to 12.",
           0.2f, 80.0f, 0.5f, 12.0f,
           [hundredths] (float shown) { return hundredths (shown) + " ms"; });
    attackKnob.setSnap (0.01f);
    setup (releaseKnob, "Release",
           "How fast it lets go, in milliseconds. Drag up or down. Double-click returns to 140.",
           10.0f, 500.0f, 1.0f, 140.0f,
           [hundredths] (float shown) { return hundredths (shown) + " ms"; });
    releaseKnob.setSnap (0.01f);
    setup (gainKnob, "Gain",
           "Makeup gain, in dB. Drag up or down. Double-click returns to 0.",
           0.0f, 24.0f, 0.1f, 0.0f,
           [] (float shown) { return "+" + juce::String (shown, 2) + " dB"; });
    addAndMakeVisible (powerButton);
    setReading (-18.0f, 4.0f, 12.0f, 140.0f, 0.0f, true, false);
    quiet = false;
}

MainComponent::DynamicsPanel::DynamicsPanel()
{
    setOpaque (true);
    quiet = true;
    const auto style = [] (juce::TextButton& button, const juce::String& tip)
    {
        styleMetaButton (button);
        button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
        button.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
        button.setMouseClickGrabsKeyboardFocus (false);
        button.setClickingTogglesState (false);
        button.setTooltip (tip);
    };
    style (powerButton, "Turn Dynamics on or off. Off turns Comp, Limit, and Gate off; On brings back the ones that were on.");
    powerButton.onClick = [this] { togglePower(); };
    addAndMakeVisible (powerButton);
    style (compPage, "Compressor. Click to show it and turn it on. Click again while it is showing to turn it off.");
    style (limitPage, "Limiter. Click to show it and turn it on. Click again while it is showing to turn it off.");
    style (gatePage, "Rhythmic gate. Click to show it and turn it on. Click again while it is showing to turn it off.");
    compPage.onClick = [this]
    {
        if (compEditor == nullptr)
        {
            show (0);
            return;
        }

        if (shown == 0 && compEditor->isOn())
            compEditor->setPower (false);
        else
        {
            show (0);

            if (! compEditor->isOn())
                compEditor->setPower (true);
        }

        reflect();
    };
    limitPage.onClick = [this]
    {
        if (limitEditor == nullptr)
        {
            show (1);
            return;
        }

        if (shown == 1 && limitEditor->isOn())
            limitEditor->setPower (false);
        else
        {
            show (1);

            if (! limitEditor->isOn())
                limitEditor->setPower (true);
        }

        reflect();
    };
    gatePage.onClick = [this]
    {
        if (shown == 2 && gateOn())
            setGatePower (false);
        else
        {
            show (2);

            if (! gateOn())
                setGatePower (true);
        }

        reflect();
    };
    styleMetaButton (gatePower);
    gatePower.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    gatePower.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    gatePower.setMouseClickGrabsKeyboardFocus (false);
    gatePower.setClickingTogglesState (true);
    gatePower.setTooltip ("Turn the gate on or off. Threshold, attack, and release stay.");
    gatePower.onClick = [this]
    {
        if (quiet)
            return;

        gatePower.setButtonText (gatePower.getToggleState() ? "On" : "Off");

        if (onGateBegin)
            onGateBegin();

        if (onGateChange)
            onGateChange();

        if (onGateEnd)
            onGateEnd();
    };
    gateThresholdKnob.setNameText ("Threshold");
    gateThresholdKnob.setTooltip ("Sound under this level is shut off. Drag up or down. Double-click returns to -40 dB.");
    gateThresholdKnob.setRange (0.0f, 1.0f, 0.005f, 0.5f);
    gateThresholdKnob.format = [] (float shown) { return juce::String (juce::roundToInt (gateThresholdDb (shown))) + " dB"; };
    gateAttackKnob.setNameText ("Attack");
    gateAttackKnob.setTooltip ("How fast the gate opens when the sound goes over the threshold. Double-click returns to 0.8 ms.");
    gateAttackKnob.setRange (0.0f, 1.0f, 0.005f, 0.3f);
    gateAttackKnob.format = [] (float shown) { return gateMsText (gateAttackMs (shown)); };
    gateReleaseKnob.setNameText ("Release");
    gateReleaseKnob.setTooltip ("How slowly the gate closes after the sound drops under the threshold. Double-click returns to 100 ms.");
    gateReleaseKnob.setRange (0.0f, 1.0f, 0.005f, 0.5f);
    gateReleaseKnob.format = [] (float shown) { return gateMsText (gateReleaseMs (shown)); };
    armGate (gateThresholdKnob);
    armGate (gateAttackKnob);
    armGate (gateReleaseKnob);
    addAndMakeVisible (compPage);
    addAndMakeVisible (limitPage);
    addAndMakeVisible (gatePage);
    addAndMakeVisible (gatePower);
    gatePower.setVisible (false);
    addAndMakeVisible (gateThresholdKnob);
    addAndMakeVisible (gateAttackKnob);
    addAndMakeVisible (gateReleaseKnob);
    routeBox.addItem ("Clips", 1);
    routeBox.addItem ("Synth", 2);
    routeBox.addItem ("Sampler", 3);
    routeBox.addItem ("Sequence", 4);
    routeBox.addItem ("Piano", 5);
    routeBox.setSelectedId (1, juce::dontSendNotification);
    routeBox.setMouseClickGrabsKeyboardFocus (false);
    routeBox.setTooltip ("Send Clips, Synth, Sampler, Sequence, or Piano through Comp and Limit. Gate follows the Glitch route. Clips is the playing clip.");
    routeBox.onChange = [this]
    {
        if (quiet)
            return;

        chosenRoute = juce::jlimit (0, 4, routeBox.getSelectedId() - 1);

        if (onRoute)
            onRoute();
    };
    addAndMakeVisible (routeBox);
    routeBox.setVisible (false);
    clipChip.setTooltip ("Choose Drums, Seq, Synth, Piano, Sampler, Looper, Vocoder, or a clip. Drop a clip to give it its own settings. Switching back keeps what you set.");
    clipChip.onDrop = [this] (const juce::String& id) { if (onClipDrop) onClipDrop (id); };
    clipChip.onPick = [this] (const juce::String& id) { if (onPick) onPick (id); };
    addAndMakeVisible (clipChip);
    setGate (0.5f, 0.3f, 0.5f, true, false);
    show (0);
    quiet = false;
}

void MainComponent::DynamicsPanel::setRoute (int route)
{
    chosenRoute = juce::jlimit (0, 4, route);
    routeBox.setSelectedId (chosenRoute + 1, juce::dontSendNotification);
}

void MainComponent::DynamicsPanel::adopt (CompPanel& compIn, LimitPanel& limitIn)
{
    compEditor = &compIn;
    limitEditor = &limitIn;
    addAndMakeVisible (compIn);
    addAndMakeVisible (limitIn);
    show (shown);
}

void MainComponent::DynamicsPanel::armGate (CompKnob& knob)
{
    knob.onBegin = [this] { if (! quiet && onGateBegin) onGateBegin(); };
    knob.onCommit = [this] { if (! quiet && onGateEnd) onGateEnd(); };
    knob.onChange = [this, target = &knob] (float shown)
    {
        if (quiet)
            return;

        juce::ignoreUnused (target, shown);

        if (onGateChange)
            onGateChange();
    };
}

void MainComponent::DynamicsPanel::show (int page)
{
    shown = juce::jlimit (0, 2, page);

    if (compEditor != nullptr)
        compEditor->setVisible (shown == 0);

    if (limitEditor != nullptr)
        limitEditor->setVisible (shown == 1);

    gatePower.setVisible (false);
    gateThresholdKnob.setVisible (shown == 2);
    gateAttackKnob.setVisible (shown == 2);
    gateReleaseKnob.setVisible (shown == 2);
    reflect();
    resized();
}

void MainComponent::DynamicsPanel::reflect()
{
    compPage.setToggleState (compEditor != nullptr && compEditor->isOn(), juce::dontSendNotification);
    limitPage.setToggleState (limitEditor != nullptr && limitEditor->isOn(), juce::dontSendNotification);
    gatePage.setToggleState (gateOn(), juce::dontSendNotification);
    const bool any = compPage.getToggleState() || limitPage.getToggleState() || gatePage.getToggleState();
    powerButton.setToggleState (any, juce::dontSendNotification);
    powerButton.setButtonText (any ? "On" : "Off");
}

void MainComponent::DynamicsPanel::togglePower()
{
    const bool comp = compEditor != nullptr && compEditor->isOn();
    const bool limit = limitEditor != nullptr && limitEditor->isOn();
    const bool gate = gateOn();

    if (comp || limit || gate)
    {
        resumeComp = comp;
        resumeLimit = limit;
        resumeGate = gate;

        if (comp)
            compEditor->setPower (false);

        if (limit)
            limitEditor->setPower (false);

        if (gate)
            setGatePower (false);
    }
    else
    {
        // Nothing to bring back: the part showing turns on.
        if (! resumeComp && ! resumeLimit && ! resumeGate)
        {
            resumeComp = shown == 0;
            resumeLimit = shown == 1;
            resumeGate = shown == 2;
        }

        if (resumeComp && compEditor != nullptr)
            compEditor->setPower (true);

        if (resumeLimit && limitEditor != nullptr)
            limitEditor->setPower (true);

        if (resumeGate)
            setGatePower (true);
    }

    reflect();
}

void MainComponent::DynamicsPanel::setGatePower (bool on)
{
    if (! gatePower.isEnabled() || gatePower.getToggleState() == on)
        return;

    gatePower.setToggleState (on, juce::dontSendNotification);
    gatePower.setButtonText (on ? "On" : "Off");

    if (quiet)
        return;

    if (onGateBegin)
        onGateBegin();

    if (onGateChange)
        onGateChange();

    if (onGateEnd)
        onGateEnd();
}

void MainComponent::DynamicsPanel::setGate (float threshold, float attack, float release, bool enabled, bool on)
{
    quiet = true;
    gateThresholdKnob.setValue (juce::jlimit (0.0f, 1.0f, threshold), false);
    gateAttackKnob.setValue (juce::jlimit (0.0f, 1.0f, attack), false);
    gateReleaseKnob.setValue (juce::jlimit (0.0f, 1.0f, release), false);
    gatePower.setToggleState (enabled && on, juce::dontSendNotification);
    gatePower.setEnabled (enabled);
    gatePower.setButtonText (gatePower.getToggleState() ? "On" : "Off");
    gateThresholdKnob.setEnabled (enabled);
    gateAttackKnob.setEnabled (enabled);
    gateReleaseKnob.setEnabled (enabled);
    quiet = false;
    reflect();
    repaint();
}

float MainComponent::DynamicsPanel::gateThreshold() const
{
    return gateThresholdKnob.getValue();
}

float MainComponent::DynamicsPanel::gateAttack() const
{
    return gateAttackKnob.getValue();
}

float MainComponent::DynamicsPanel::gateRelease() const
{
    return gateReleaseKnob.getValue();
}

bool MainComponent::DynamicsPanel::gateOn() const
{
    return gatePower.getToggleState();
}

void MainComponent::DynamicsPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    if (shown != 2)
        return;

    const auto paintBar = [&] (juce::Rectangle<int> bounds, float amount, const juce::String& caption)
    {
        if (bounds.isEmpty())
            return;

        g.setColour (juce::Colour (0xff16181a));
        g.fillRect (bounds);
        g.setColour (juce::Colour (0xff6e7681));
        g.drawRect (bounds);
        auto inner = bounds.reduced (1);
        const int fillH = juce::roundToInt ((float) inner.getHeight() * juce::jlimit (0.0f, 1.0f, amount));

        if (fillH > 0)
        {
            g.setColour (juce::Colour (0xff3ddc6a));
            g.fillRect (inner.getX(), inner.getBottom() - fillH, inner.getWidth(), fillH);
        }

        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (caption, bounds.getX() - 2, bounds.getBottom() + 1, bounds.getWidth() + 4, 12,
                    juce::Justification::centred, false);
    };

    paintBar (inputBounds, inputShown, "In");
    paintBar (closedBounds, closedShown, "GR");
}

void MainComponent::DynamicsPanel::visibilityChanged()
{
    if (isVisible())
        startTimerHz (15);
    else
        stopTimer();
}

void MainComponent::DynamicsPanel::timerCallback()
{
    const float peak = readGateInput ? readGateInput() : 0.0f;
    const float db = peak > 1.0e-8f ? 20.0f * std::log10 (peak) : -80.0f;
    const float inputTarget = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);
    const float closedTarget = readGateClosed ? juce::jlimit (0.0f, 1.0f, readGateClosed()) : 0.0f;
    const float nextInput = juce::jmax (inputTarget, inputShown * 0.72f);
    const float nextClosed = juce::jmax (closedTarget, closedShown * 0.72f);
    inputShown = nextInput < 0.004f ? 0.0f : nextInput;
    closedShown = nextClosed < 0.004f ? 0.0f : nextClosed;

    if (shown == 2)
        repaint();
}

void MainComponent::DynamicsPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 4);
    auto row = area.removeFromTop (26);
    clipChip.setBounds (row.removeFromRight (juce::jmin (188, juce::jmax (0, row.getWidth() - 210))));

    if (row.getWidth() > 6)
        row.removeFromRight (6);

    powerButton.setBounds (row.removeFromLeft (48));
    row.removeFromLeft (12);
    compPage.setBounds (row.removeFromLeft (64));
    row.removeFromLeft (6);
    limitPage.setBounds (row.removeFromLeft (64));
    row.removeFromLeft (6);
    gatePage.setBounds (row.removeFromLeft (58));

    if (compEditor != nullptr)
        compEditor->setBounds (area);

    if (limitEditor != nullptr)
        limitEditor->setBounds (area);

    auto gateArea = area.reduced (0, 2);
    gatePower.setVisible (false);
    gatePower.setBounds ({});
    auto meters = gateArea.removeFromRight (42);
    gateArea.removeFromRight (12);
    auto inputCol = meters.removeFromLeft (16);
    meters.removeFromLeft (10);
    auto closedCol = meters.removeFromLeft (16);
    inputBounds = inputCol.withTrimmedBottom (14);
    closedBounds = closedCol.withTrimmedBottom (14);
    const int gap = 12;
    const int slotW = juce::jmax (0, (gateArea.getWidth() - gap * 2) / 3);
    gateThresholdKnob.setBounds (gateArea.getX(), gateArea.getY(), slotW, gateArea.getHeight());
    gateAttackKnob.setBounds (gateArea.getX() + slotW + gap, gateArea.getY(), slotW, gateArea.getHeight());
    gateReleaseKnob.setBounds (gateArea.getX() + (slotW + gap) * 2, gateArea.getY(), slotW, gateArea.getHeight());
}

void MainComponent::refreshDynamicsGate()
{
    const int bus = effectRoute[routeDyn].bus;
    updatingGlitch = true;

    if (bus >= 0 && bus < effectBusCount)
    {
        const auto& glitch = busRack[bus].glitch;
        const bool gate = glitch.on && glitch.kind == 4;
        dynamicsPanel.setGate (gate ? glitch.a : dynamicsPanel.gateThreshold(),
                               gate ? glitch.c : dynamicsPanel.gateAttack(),
                               gate ? glitch.b : dynamicsPanel.gateRelease(),
                               true, gate);
        updatingGlitch = false;
        return;
    }

    const int row = effectClipRow (routeDyn);
    const bool ready = row >= 0 && row < (int) clips.size()
                       && clips[(size_t) row].audio != nullptr
                       && clips[(size_t) row].status != "capturing";

    if (! ready)
        dynamicsPanel.setGate (dynamicsPanel.gateThreshold(), dynamicsPanel.gateAttack(), dynamicsPanel.gateRelease(), false, false);
    else
    {
        const auto& clip = clips[(size_t) row];
        const bool gate = clip.glitchOn && clip.glitchKind == 4;
        dynamicsPanel.setGate (gate ? clip.glitchA : dynamicsPanel.gateThreshold(),
                               gate ? clip.glitchC : dynamicsPanel.gateAttack(),
                               gate ? clip.glitchB : dynamicsPanel.gateRelease(),
                               true, gate);
    }

    updatingGlitch = false;
}

void MainComponent::applyGateFromDynamics()
{
    if (updatingGlitch)
        return;

    const int bus = effectRoute[routeDyn].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        auto& glitch = busRack[bus].glitch;
        const bool on = dynamicsPanel.gateOn();
        const int kind = on ? 4 : (glitch.kind == 4 ? 0 : glitch.kind);
        const bool enabled = on || (glitch.on && glitch.kind != 4);
        glitch.kind = kind;
        glitch.on = enabled;

        if (on || kind == 4)
        {
            glitch.a = dynamicsPanel.gateThreshold();
            glitch.b = dynamicsPanel.gateRelease();
            glitch.c = dynamicsPanel.gateAttack();
        }

        publishBus (bus, false);

        if (effectRoutesShare (routeDyn, routeGlitch))
            refreshGlitchPanel();

        return;
    }

    const int row = effectClipRow (routeDyn);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];
    const bool on = dynamicsPanel.gateOn();
    const bool wasReverse = clip.glitchOn && clip.glitchKind == 2;
    const int kind = on ? 4 : (clip.glitchKind == 4 ? 0 : clip.glitchKind);
    const bool enabled = on || (clip.glitchOn && clip.glitchKind != 4);
    const bool reset = clip.glitchKind != kind || clip.glitchOn != enabled;
    clip.glitchKind = kind;
    clip.glitchOn = enabled;

    if (on || kind == 4)
    {
        clip.glitchA = dynamicsPanel.gateThreshold();
        clip.glitchB = dynamicsPanel.gateRelease();
        clip.glitchC = dynamicsPanel.gateAttack();
    }

    if ((playingRow == row || ! effectOnClip (5)) && ! wasReverse)
        publishGlitch (reset);

    if (effectRoutesShare (routeDyn, routeGlitch))
        refreshGlitchPanel();
}

void MainComponent::CompPanel::arm (CompKnob& knob)
{
    knob.onBegin = [this] { if (! quiet && onBegin) onBegin(); };
    knob.onChange = [this] (float) { if (! quiet && onChange) onChange(); };
    knob.onCommit = [this] { if (! quiet && onEnd) onEnd(); };
}

float MainComponent::CompPanel::thresholdDb() const
{
    return threshKnob.getValue();
}

float MainComponent::CompPanel::ratio() const
{
    return ratioKnob.getValue();
}

float MainComponent::CompPanel::attackMs() const
{
    return attackKnob.getValue();
}

float MainComponent::CompPanel::releaseMs() const
{
    return releaseKnob.getValue();
}

float MainComponent::CompPanel::makeupDb() const
{
    return gainKnob.getValue();
}

void MainComponent::CompPanel::setReading (float threshold, float nextRatio, float attack, float release,
                                           float makeup, bool enabled, bool on)
{
    quiet = true;
    threshKnob.setValue (juce::jlimit (-48.0f, 0.0f, threshold), false);
    ratioKnob.setValue (juce::jlimit (1.0f, 20.0f, nextRatio), false);
    attackKnob.setValue (juce::jlimit (0.2f, 80.0f, attack), false);
    releaseKnob.setValue (juce::jlimit (10.0f, 500.0f, release), false);
    gainKnob.setValue (juce::jlimit (0.0f, 24.0f, makeup), false);
    powerButton.setToggleState (enabled && on, juce::dontSendNotification);
    powerButton.setEnabled (enabled);
    powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");

    for (auto* knob : { &threshKnob, &ratioKnob, &attackKnob, &releaseKnob, &gainKnob })
        knob->setEnabled (enabled);

    quiet = false;
    repaint();
}

void MainComponent::CompPanel::setPower (bool on)
{
    if (! powerButton.isEnabled() || powerButton.getToggleState() == on)
        return;

    powerButton.setToggleState (on, juce::dontSendNotification);
    powerButton.setButtonText (on ? "On" : "Off");

    if (quiet)
        return;

    if (onBegin)
        onBegin();

    if (onChange)
        onChange();

    if (onEnd)
        onEnd();
}

void MainComponent::CompPanel::setReduction (float amount)
{
    reductionShown = juce::jlimit (0.0f, 1.0f, amount);
    repaint();
}

void MainComponent::CompPanel::visibilityChanged()
{
    if (isVisible())
        startTimerHz (15);
    else
        stopTimer();
}

void MainComponent::CompPanel::timerCallback()
{
    const float target = readReduction ? juce::jlimit (0.0f, 1.0f, readReduction() / 24.0f) : 0.0f;
    const float held = juce::jmax (target, reductionShown * 0.82f);
    setReduction (held < 0.004f ? 0.0f : held);
}

void MainComponent::CompPanel::resized()
{
    powerButton.setVisible (false);
    auto area = getLocalBounds().reduced (8, 6);
    powerButton.setBounds ({});
    meterBounds = area.removeFromRight (14).reduced (0, 6);
    area.removeFromRight (8);

    CompKnob* knobs[] = { &threshKnob, &ratioKnob, &attackKnob, &releaseKnob, &gainKnob };
    const int gap = 8;
    const int count = 5;
    const int slotW = juce::jmax (0, (area.getWidth() - gap * (count - 1)) / count);

    for (int index = 0; index < count; ++index)
        knobs[index]->setBounds (area.getX() + index * (slotW + gap), area.getY(), slotW, area.getHeight());
}

void MainComponent::CompPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    if (meterBounds.isEmpty())
        return;

    g.setColour (juce::Colour (0xff16181a));
    g.fillRect (meterBounds);
    g.setColour (juce::Colour (0xff6e7681));
    g.drawRect (meterBounds);
    auto inner = meterBounds.reduced (1);
    const int fillH = juce::roundToInt ((float) inner.getHeight() * reductionShown);

    if (fillH > 0)
    {
        g.setColour (juce::Colour (0xff3ddc6a));
        g.fillRect (inner.getX(), inner.getBottom() - fillH, inner.getWidth(), fillH);
    }
}

void MainComponent::refreshCompPanel()
{
    const int bus = effectRoute[routeDyn].bus;
    updatingComp = true;

    if (bus >= 0 && bus < effectBusCount)
    {
        const auto& comp = busRack[bus].comp;
        compPanel.setReading (comp.thresholdDb, comp.ratio, comp.attackMs, comp.releaseMs,
                              comp.makeupDb, true, comp.on);
        updatingComp = false;
        dynamicsPanel.reflect();
        return;
    }

    const int row = effectClipRow (routeDyn);
    const bool ready = row >= 0 && row < (int) clips.size()
                       && clips[(size_t) row].audio != nullptr
                       && clips[(size_t) row].status != "capturing";

    if (! ready)
        compPanel.setReading (-18.0f, 4.0f, 12.0f, 140.0f, 0.0f, false, false);
    else
    {
        const auto& clip = clips[(size_t) row];
        compPanel.setReading (clip.compThreshold, clip.compRatio, clip.compAttack, clip.compRelease,
                              clip.compMakeup, true, clip.compOn);
    }

    updatingComp = false;
    dynamicsPanel.reflect();
}

void MainComponent::publishComp (bool resetState)
{
    CompSettings settings;

    if (playingRow >= 0 && playingRow < (int) clips.size())
    {
        const auto& clip = clips[(size_t) playingRow];
        settings.on = clip.compOn;
        settings.thresholdDb = clip.compThreshold;
        settings.ratio = clip.compRatio;
        settings.attackMs = clip.compAttack;
        settings.releaseMs = clip.compRelease;
        settings.makeupDb = clip.compMakeup;
        settings.deEssOn = clip.deEssOn;
        settings.deEssFreq = clip.deEssFreq;
        settings.deEssThresholdDb = clip.deEssThreshold;
        settings.deEssRangeDb = clip.deEssRange;
    }

    outputLevel.setComp (settings, resetState);
}

void MainComponent::beginCompEdit()
{
    if (applyingHistory || updatingComp || effectRoute[routeDyn].bus >= 0)
        return;

    const int row = effectClipRow (routeDyn);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];

    if (historyArmed)
        commitClipHistory (clip);

    armClipHistory (clip);
}

void MainComponent::applyCompFromPanel()
{
    if (updatingComp)
        return;

    const int bus = effectRoute[routeDyn].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        auto& comp = busRack[bus].comp;
        comp.on = compPanel.isOn();
        comp.thresholdDb = compPanel.thresholdDb();
        comp.ratio = compPanel.ratio();
        comp.attackMs = compPanel.attackMs();
        comp.releaseMs = compPanel.releaseMs();
        comp.makeupDb = compPanel.makeupDb();
        publishBus (bus, false);
        return;
    }

    const int row = effectClipRow (routeDyn);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];
    const bool on = compPanel.isOn();
    const bool reset = clip.compOn != on;
    clip.compOn = on;
    clip.compThreshold = compPanel.thresholdDb();
    clip.compRatio = compPanel.ratio();
    clip.compAttack = compPanel.attackMs();
    clip.compRelease = compPanel.releaseMs();
    clip.compMakeup = compPanel.makeupDb();

    if (playingRow == row || ! effectOnClip (3))
        publishComp (reset);
}

void MainComponent::endCompEdit()
{
    const int bus = effectRoute[routeDyn].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        storeRack (bus);
        setStatus (busRack[bus].comp.on ? "Compressor on " + juce::String (effectBusName (bus)) + "."
                                       : "Compressor off on " + juce::String (effectBusName (bus)) + ".");
        return;
    }

    const int row = effectClipRow (routeDyn);

    if (row < 0 || row >= (int) clips.size())
    {
        historyArmed = false;
        return;
    }

    auto& clip = clips[(size_t) row];
    commitClipHistory (clip);
    storeClipList();
    juce::String text = "Compressor off.";

    if (clip.compOn)
        text = "Compressor at " + juce::String (clip.compThreshold, 2) + " dB, "
               + juce::String (clip.compRatio, 2) + ":1.";

    setStatus (text);
}

void MainComponent::refreshLimitPanel()
{
    const int bus = effectRoute[routeDyn].bus;
    updatingLimit = true;

    if (bus >= 0 && bus < effectBusCount)
    {
        const auto& limit = busRack[bus].limit;
        limitPanel.setReading (limit.thresholdDb, limit.releaseMs, limit.ceilingDb, limit.gainDb, true, limit.on);
        updatingLimit = false;
        dynamicsPanel.reflect();
        return;
    }

    const int row = effectClipRow (routeDyn);
    const bool ready = row >= 0 && row < (int) clips.size()
                       && clips[(size_t) row].audio != nullptr
                       && clips[(size_t) row].status != "capturing";

    if (! ready)
        limitPanel.setReading (-3.0f, 80.0f, -0.3f, 0.0f, false, false);
    else
    {
        const auto& clip = clips[(size_t) row];
        limitPanel.setReading (clip.limitThreshold, clip.limitRelease, clip.limitCeiling, clip.limitGain, true, clip.limitOn);
    }

    updatingLimit = false;
    dynamicsPanel.reflect();
}

void MainComponent::refreshDrivePanel()
{
    const int bus = effectRoute[routeDrive].bus;
    updatingDrive = true;

    if (bus >= 0 && bus < effectBusCount)
    {
        const auto& drive = busRack[bus].drive;
        drivePanel.setReading (drive.drive, drive.filter, drive.mix, drive.mode, drive.wave, true, drive.on);
        drivePanel.setColor (drive.color);
        updatingDrive = false;
        return;
    }

    const int row = effectClipRow (routeDrive);
    const bool ready = row >= 0 && row < (int) clips.size()
                       && clips[(size_t) row].audio != nullptr
                       && clips[(size_t) row].status != "capturing";

    if (! ready)
    {
        drivePanel.setReading (0.35f, 0.75f, 0.8f, 0, 0, false, false);
        drivePanel.setColor ({});
    }
    else
    {
        const auto& clip = clips[(size_t) row];
        drivePanel.setReading (clip.driveAmount, clip.driveFilter, clip.driveMix, clip.driveMode, clip.driveWave, true, clip.driveOn);
        drivePanel.setColor (clip.color);
    }

    updatingDrive = false;
}

void MainComponent::beginLimitEdit()
{
    if (applyingHistory || updatingLimit || effectRoute[routeDyn].bus >= 0)
        return;

    const int row = effectClipRow (routeDyn);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];

    if (historyArmed)
        commitClipHistory (clip);

    armClipHistory (clip);
}

void MainComponent::beginDriveEdit()
{
    if (applyingHistory || updatingDrive || effectRoute[routeDrive].bus >= 0)
        return;

    const int row = effectClipRow (routeDrive);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];

    if (historyArmed)
        commitClipHistory (clip);

    armClipHistory (clip);
}

void MainComponent::applyLimitFromPanel()
{
    if (updatingLimit)
        return;

    const int bus = effectRoute[routeDyn].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        auto& limit = busRack[bus].limit;
        limit.on = limitPanel.isOn();
        limit.thresholdDb = limitPanel.thresholdDb();
        limit.releaseMs = limitPanel.releaseMs();
        limit.ceilingDb = limitPanel.ceilingDb();
        limit.gainDb = limitPanel.gainDb();
        publishBus (bus, false);
        return;
    }

    const int row = effectClipRow (routeDyn);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];
    const bool reset = clip.limitOn != limitPanel.isOn();
    clip.limitOn = limitPanel.isOn();
    clip.limitThreshold = limitPanel.thresholdDb();
    clip.limitRelease = limitPanel.releaseMs();
    clip.limitCeiling = limitPanel.ceilingDb();
    clip.limitGain = limitPanel.gainDb();

    if (playingRow == row || ! effectOnClip (3))
        publishLimit (reset);
}

void MainComponent::applyDriveFromPanel()
{
    publishEffectRoutes();

    if (updatingDrive)
        return;

    const int bus = effectRoute[routeDrive].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        auto& drive = busRack[bus].drive;
        drive.on = drivePanel.isOn();
        drive.drive = drivePanel.drive();
        drive.filter = drivePanel.filter();
        drive.mix = drivePanel.mix();
        drive.mode = drivePanel.mode();
        drive.wave = drivePanel.wave();
        drive.color = drivePanel.colorSettings();
        publishBus (bus, false);
        return;
    }

    const int row = effectClipRow (routeDrive);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];
    const auto& color = drivePanel.colorSettings();
    const bool reset = clip.driveOn != drivePanel.isOn() || clip.driveMode != drivePanel.mode()
                    || clip.driveWave != drivePanel.wave() || clip.color.ampOn != color.ampOn
                    || clip.color.tapeOn != color.tapeOn || clip.color.exciterOn != color.exciterOn;
    clip.driveOn = drivePanel.isOn();
    clip.driveAmount = drivePanel.drive();
    clip.driveFilter = drivePanel.filter();
    clip.driveMix = drivePanel.mix();
    clip.driveMode = drivePanel.mode();
    clip.driveWave = drivePanel.wave();
    clip.color = color;

    if (playingRow == row || ! effectOnClip (4))
        publishDrive (reset);
}

void MainComponent::endLimitEdit()
{
    const int bus = effectRoute[routeDyn].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        storeRack (bus);
        setStatus (busRack[bus].limit.on ? "Limiter on " + juce::String (effectBusName (bus)) + "."
                                        : "Limiter off on " + juce::String (effectBusName (bus)) + ".");
        return;
    }

    const int row = effectClipRow (routeDyn);

    if (row < 0 || row >= (int) clips.size())
    {
        historyArmed = false;
        return;
    }

    auto& clip = clips[(size_t) row];
    commitClipHistory (clip);
    storeClipList();
    setStatus (clip.limitOn ? "Limiter at " + juce::String (clip.limitThreshold, 2) + " dB"
                                + (clip.limitGain > 0.01f ? ", pushed +" + juce::String (clip.limitGain, 1) + " dB." : juce::String ("."))
                            : "Limiter off.");
}

void MainComponent::endDriveEdit()
{
    const int bus = effectRoute[routeDrive].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        storeRack (bus);
        setStatus (busRack[bus].drive.active() ? "Color on " + juce::String (effectBusName (bus)) + "."
                                               : "Color off on " + juce::String (effectBusName (bus)) + ".");
        return;
    }

    const int row = effectClipRow (routeDrive);

    if (row < 0 || row >= (int) clips.size())
    {
        historyArmed = false;
        return;
    }

    auto& clip = clips[(size_t) row];
    commitClipHistory (clip);
    storeClipList();
    setStatus (clip.driveOn ? "Drive " + juce::String (driveWaveNames[juce::jlimit (0, driveWaveCount - 1, clip.driveWave)])
                               + ", " + juce::String (driveFilterNames[juce::jlimit (0, driveFilterCount - 1, clip.driveMode)])
                               + ", " + juce::String (juce::roundToInt (clip.driveAmount * 100.0f)) + "%."
                            : clip.color.active() ? juce::String ("Color: ") + (clip.color.ampOn ? "Amp " : "") + (clip.color.tapeOn ? "Tape " : "")
                                                       + (clip.color.exciterOn ? "Exciter" : "") + "."
                                                  : juce::String ("Color off."));
}

MainComponent::LimitPanel::LimitPanel()
{
    setOpaque (true);
    quiet = true;
    styleMetaButton (powerButton);
    powerButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    powerButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    powerButton.setMouseClickGrabsKeyboardFocus (false);
    powerButton.setClickingTogglesState (true);
    powerButton.setTooltip ("Turn the limiter on or off. The settings stay.");
    powerButton.onClick = [this]
    {
        if (quiet)
            return;

        if (onBegin)
            onBegin();

        powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };
    reductionLabel.setFont (juce::FontOptions (14.5f));
    reductionLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
    reductionLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    reductionLabel.setJustificationType (juce::Justification::centredRight);
    reductionLabel.setInterceptsMouseClicks (false, false);
    reductionLabel.setMinimumHorizontalScale (1.0f);
    reductionLabel.setText ("GR -0.00 dB", juce::dontSendNotification);
    const auto hundredths = [] (float shown)
    {
        const int scaled = juce::roundToInt (shown * 100.0f);
        const bool negative = scaled < 0;
        const int absScaled = negative ? -scaled : scaled;
        return (negative ? "-" : "") + juce::String (absScaled / 100) + "."
             + juce::String (absScaled % 100).paddedLeft ('0', 2);
    };
    const auto setup = [this] (CompKnob& knob, const juce::String& name, const juce::String& tip,
                               float minValue, float maxValue, float stepValue, float resetValue,
                               std::function<juce::String (float)> text)
    {
        knob.setNameText (name);
        knob.setTooltip (tip);
        knob.setRange (minValue, maxValue, stepValue, resetValue);
        knob.format = std::move (text);
        arm (knob);
        addAndMakeVisible (knob);
    };
    setup (gainKnob, "Gain",
           "Pushes the sound into the limiter, so it gets louder while the peaks stay at the threshold. Drag up or down. Double-click returns to 0 dB.",
           0.0f, 24.0f, 0.1f, 0.0f,
           [] (float shown) { return "+" + juce::String (shown, 1) + " dB"; });
    gainKnob.setSnap (0.1f);
    setup (threshKnob, "Thresh",
           "Level where the limiter holds the peak. It looks ahead, so peaks are caught cleanly. Drag up or down. Double-click returns to -3 dB.",
           -24.0f, 0.0f, 0.1f, -3.0f,
           [hundredths] (float shown) { return hundredths (shown) + " dB"; });
    threshKnob.setSnap (0.01f);
    setup (releaseKnob, "Release",
           "How fast the limiter lets go, in milliseconds. Drag up or down. Double-click returns to 80.",
           10.0f, 500.0f, 1.0f, 80.0f,
           [hundredths] (float shown) { return hundredths (shown) + " ms"; });
    releaseKnob.setSnap (0.01f);
    setup (ceilingKnob, "Ceiling",
           "Nothing gets louder than this. Drag up or down. Double-click returns to -0.30 dB.",
           -12.0f, 0.0f, 0.1f, -0.3f,
           [hundredths] (float shown) { return hundredths (shown) + " dB"; });
    ceilingKnob.setSnap (0.01f);
    addAndMakeVisible (powerButton);
    powerButton.setVisible (false);
    addAndMakeVisible (reductionLabel);
    setReading (-3.0f, 80.0f, -0.3f, 0.0f, true, false);
    quiet = false;
}

void MainComponent::LimitPanel::arm (CompKnob& knob)
{
    knob.onBegin = [this] { if (! quiet && onBegin) onBegin(); };
    knob.onChange = [this] (float) { if (! quiet && onChange) onChange(); };
    knob.onCommit = [this] { if (! quiet && onEnd) onEnd(); };
}

float MainComponent::LimitPanel::thresholdDb() const { return threshKnob.getValue(); }

float MainComponent::LimitPanel::releaseMs() const { return releaseKnob.getValue(); }

float MainComponent::LimitPanel::ceilingDb() const { return ceilingKnob.getValue(); }

float MainComponent::LimitPanel::gainDb() const { return gainKnob.getValue(); }

void MainComponent::LimitPanel::setReading (float threshold, float release, float ceiling, float gain, bool enabled, bool on)
{
    quiet = true;
    gainKnob.setValue (juce::jlimit (0.0f, 24.0f, gain), false);
    threshKnob.setValue (threshold, false);
    releaseKnob.setValue (release, false);
    ceilingKnob.setValue (ceiling, false);
    powerButton.setToggleState (enabled && on, juce::dontSendNotification);
    powerButton.setEnabled (enabled);
    powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");

    for (auto* knob : { &gainKnob, &threshKnob, &releaseKnob, &ceilingKnob })
        knob->setEnabled (enabled);

    quiet = false;
    repaint();
}

void MainComponent::LimitPanel::setPower (bool on)
{
    if (! powerButton.isEnabled() || powerButton.getToggleState() == on)
        return;

    powerButton.setToggleState (on, juce::dontSendNotification);
    powerButton.setButtonText (on ? "On" : "Off");

    if (quiet)
        return;

    if (onBegin)
        onBegin();

    if (onChange)
        onChange();

    if (onEnd)
        onEnd();
}

void MainComponent::LimitPanel::setReduction (float db)
{
    const float shown = juce::jmax (0.0f, db);
    reductionLabel.setText ("GR -" + juce::String (shown, 2) + " dB", juce::dontSendNotification);

    // Same scale and fall as the compressor's meter.
    const float target = juce::jlimit (0.0f, 1.0f, shown / 24.0f);
    const float held = juce::jmax (target, reductionShown * 0.82f);
    const float next = held < 0.004f ? 0.0f : held;

    if (std::abs (next - reductionShown) > 0.0005f)
    {
        reductionShown = next;
        repaint (meterBounds);
    }
}

void MainComponent::LimitPanel::visibilityChanged()
{
    if (isVisible())
        startTimerHz (15);
    else
        stopTimer();
}

void MainComponent::LimitPanel::timerCallback()
{
    setReduction (readReduction ? readReduction() : 0.0f);
}

void MainComponent::LimitPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    if (meterBounds.isEmpty())
        return;

    g.setColour (juce::Colour (0xff16181a));
    g.fillRect (meterBounds);
    g.setColour (juce::Colour (0xff6e7681));
    g.drawRect (meterBounds);
    auto inner = meterBounds.reduced (1);
    const int fillH = juce::roundToInt ((float) inner.getHeight() * reductionShown);

    if (fillH > 0)
    {
        g.setColour (juce::Colour (0xff3ddc6a));
        g.fillRect (inner.getX(), inner.getBottom() - fillH, inner.getWidth(), fillH);
    }
}

void MainComponent::LimitPanel::resized()
{
    powerButton.setVisible (false);
    powerButton.setBounds ({});
    const auto font = juce::Font (juce::FontOptions (14.5f));
    const int reductionW = juce::GlyphArrangement::getStringWidthInt (font, "GR -24.00 dB") + 14;
    auto area = getLocalBounds().reduced (8, 6);
    meterBounds = area.removeFromRight (14).reduced (0, 6);
    area.removeFromRight (8);
    auto top = area.removeFromTop (16);
    reductionLabel.setBounds (top.removeFromRight (juce::jmin (reductionW, juce::jmax (0, top.getWidth()))));
    area.removeFromTop (4);
    const int gap = 12;
    const int slotW = juce::jmax (0, (area.getWidth() - gap * 3) / 4);
    CompKnob* knobs[] = { &gainKnob, &threshKnob, &releaseKnob, &ceilingKnob };

    for (int index = 0; index < 4; ++index)
        knobs[index]->setBounds (area.getX() + (slotW + gap) * index, area.getY(), slotW, area.getHeight());
}
