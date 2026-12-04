#include "MainShared.h"

// MainComponent: The EQ panel, channel strips, and which clip each effect follows.

void copyEqPoints (Clip& clip, const EqSettings& settings)
{
    for (int index = 0; index < eqPointCount; ++index)
    {
        clip.eqPointOn[index] = settings.point[index].on;
        clip.eqPointType[index] = settings.point[index].type;
        clip.eqPointHz[index] = settings.point[index].hz;
        clip.eqPointDb[index] = settings.point[index].gainDb;
        clip.eqPointQ[index] = settings.point[index].q;
        clip.eqPointSlope[index] = eqNormalizeSlope (settings.point[index].slope);
    }
}

void MainComponent::EqPanel::armKnob (CompKnob& knob)
{
    knob.onBegin = [this] { if (! quiet && onBegin) onBegin(); };
    knob.onChange = [this] (float)
    {
        if (quiet)
            return;

        refreshReadout();
        repaint();

        if (onChange)
            onChange();
    };
    knob.onCommit = [this] { if (! quiet && onEnd) onEnd(); };
}

void MainComponent::EqPanel::wireSlider (juce::Slider& slider)
{
    auto* held = &slider;
    slider.setRange (0.0, 1.0);
    slider.setSliderStyle (juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setScrollWheelEnabled (false);
    slider.setMouseClickGrabsKeyboardFocus (false);
    slider.onDragStart = [this] { if (! quiet && onBegin) onBegin(); };
    slider.onDragEnd = [this] { if (! quiet && onEnd) onEnd(); };
    slider.onValueChange = [this, held]
    {
        if (quiet)
            return;

        const bool tap = ! held->isMouseButtonDown();

        if (tap && onBegin)
            onBegin();

        refreshReadout();
        repaint();

        if (onChange)
            onChange();

        if (tap && onEnd)
            onEnd();
    };
}

double MainComponent::EqPanel::lowCut() const
{
    const double value = lowSlider.getValue();

    if (value <= 0.04)
        return 0.0;

    const double t = juce::jlimit (0.0, 1.0, (value - 0.04) / 0.96);
    return 20.0 * std::pow (500.0 / 20.0, t);
}

double MainComponent::EqPanel::highCut() const
{
    const double value = highSlider.getValue();

    if (value >= 0.92)
        return 0.0;

    const double t = juce::jlimit (0.0, 1.0, value / 0.90);
    return 1000.0 * std::pow (14000.0 / 1000.0, t);
}

int MainComponent::EqPanel::curve() const
{
    const int id = curveBox.getSelectedId();
    return juce::jlimit (0, 2, id > 0 ? id - 1 : 1);
}

bool MainComponent::EqPanel::isOn() const
{
    for (int index = 0; index < eqPointCount; ++index)
        if (point[index].on)
            return true;

    return false;
}

void MainComponent::EqPanel::refreshReadout()
{
    const double low = lowCut();
    const double high = highCut();
    lowReadout.setText (low >= 20.0 ? frequencyText (low) : "Off", juce::dontSendNotification);
    highReadout.setText (high >= 1000.0 ? frequencyText (high) : "Off", juce::dontSendNotification);

    if (! quiet)
        storePoint();

    const auto& band = point[shownPointIndex];
    const bool cut = band.type == 2 || band.type == 3;
    typeBox.setSelectedId (juce::jlimit (0, 5, band.type) + 1, juce::dontSendNotification);
    slopeBox.setSelectedId (eqNormalizeSlope (band.slope) >= 96 ? 3 : eqNormalizeSlope (band.slope) >= 24 ? 2 : 1, juce::dontSendNotification);
    slopeBox.setEnabled (controlsEnabled && cut);

    for (int index = 0; index < eqPointCount; ++index)
        pointButton[index].setToggleState (point[index].on, juce::dontSendNotification);

    masterButton.setEnabled (controlsEnabled);
    masterButton.setToggleState (isOn(), juce::dontSendNotification);
    masterButton.setButtonText (isOn() ? "On" : "Off");
}

void MainComponent::EqPanel::togglePoints()
{
    if (quiet || ! controlsEnabled)
        return;

    if (onBegin)
        onBegin();

    if (isOn())
    {
        for (int index = 0; index < eqPointCount; ++index)
        {
            resumePoint[index] = point[index].on;
            point[index].on = false;
        }
    }
    else
    {
        bool any = false;

        for (const bool kept : resumePoint)
            any = any || kept;

        // Nothing to bring back: the number showing turns on.
        for (int index = 0; index < eqPointCount; ++index)
            point[index].on = any ? resumePoint[index] : index == shownPointIndex;
    }

    loadPoint();
    refreshReadout();
    repaint();

    if (onChange)
        onChange();

    if (onEnd)
        onEnd();
}

void MainComponent::EqPanel::setReading (float lowHz, float highHz, int nextCurve, bool enabled, bool on)
{
    quiet = true;
    double lowValue = 0.0;

    if (lowHz >= 20.0f)
    {
        const double t = std::log ((double) lowHz / 20.0) / std::log (500.0 / 20.0);
        lowValue = 0.04 + 0.96 * juce::jlimit (0.0, 1.0, t);
    }

    double highValue = 1.0;

    if (highHz >= 1000.0f)
    {
        const double t = std::log ((double) highHz / 1000.0) / std::log (14000.0 / 1000.0);
        highValue = 0.90 * juce::jlimit (0.0, 1.0, t);
    }

    lowSlider.setValue (lowValue, juce::dontSendNotification);
    highSlider.setValue (highValue, juce::dontSendNotification);
    curveBox.setSelectedId (juce::jlimit (0, 2, nextCurve) + 1, juce::dontSendNotification);
    lowSlider.setEnabled (enabled);
    highSlider.setEnabled (enabled);
    curveBox.setEnabled (enabled);
    powerButton.setEnabled (enabled);
    powerButton.setToggleState (enabled && on, juce::dontSendNotification);
    powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");
    controlsEnabled = enabled;
    refreshReadout();
    quiet = false;
    repaint();
}

void MainComponent::EqPanel::resized()
{
    lowCaption.setVisible (false);
    lowReadout.setVisible (false);
    highCaption.setVisible (false);
    highReadout.setVisible (false);
    lowSlider.setVisible (false);
    highSlider.setVisible (false);
    curveBox.setVisible (false);
    auto area = getLocalBounds().reduced (8, 4);
    auto knobs = area.removeFromBottom (72);
    area.removeFromBottom (4);
    auto menus = area.removeFromBottom (26);
    area.removeFromBottom (4);
    auto pointsRow = area.removeFromBottom (26);
    const int pointW = 28;
    powerButton.setVisible (false);
    powerButton.setBounds ({});
    masterButton.setBounds (pointsRow.removeFromLeft (juce::jmin (44, pointsRow.getWidth())));
    pointsRow.removeFromLeft (juce::jmin (10, pointsRow.getWidth()));

    for (int index = 0; index < eqPointCount; ++index)
    {
        pointButton[index].setBounds (pointsRow.removeFromLeft (juce::jmin (pointW, pointsRow.getWidth()))
                                          .withSizeKeepingCentre (pointW, juce::jmin (26, pointsRow.getHeight())));

        if (pointsRow.getWidth() > 0)
            pointsRow.removeFromLeft (juce::jmin (4, pointsRow.getWidth()));
    }

    typeBox.setBounds (menus.removeFromLeft (juce::jmin (132, menus.getWidth())).reduced (0, 1));

    if (menus.getWidth() > 0)
        menus.removeFromLeft (juce::jmin (8, menus.getWidth()));

    slopeBox.setBounds (menus.removeFromLeft (juce::jmin (104, menus.getWidth())).reduced (0, 1));

    if (menus.getWidth() > 8)
        menus.removeFromLeft (8);

    clipChip.setBounds (menus.removeFromLeft (juce::jmin (188, juce::jmax (0, menus.getWidth()))).reduced (0, 1));
    const int knobGap = 8;
    const int slot = juce::jmax (0, (knobs.getWidth() - knobGap * 2) / 3);
    freqKnob.setBounds (knobs.getX(), knobs.getY(), slot, knobs.getHeight());
    gainKnob.setBounds (knobs.getX() + slot + knobGap, knobs.getY(), slot, knobs.getHeight());
    qKnob.setBounds (knobs.getX() + (slot + knobGap) * 2, knobs.getY(), slot, knobs.getHeight());
}

juce::Rectangle<float> MainComponent::EqPanel::plotBounds() const
{
    auto area = getLocalBounds().toFloat().reduced (8.0f, 4.0f);
    area.removeFromBottom (132.0f);
    area.removeFromBottom (8.0f);
    area.removeFromBottom (14.0f);
    return area.withTrimmedTop (2.0f);
}

juce::Point<float> MainComponent::EqPanel::dotPosition (int index) const
{
    const auto plot = plotBounds();
    const double logMin = std::log (20.0);
    const double logSpan = std::log (20000.0) - logMin;
    const double hz = juce::jlimit (20.0, 20000.0, (double) point[index].hz);
    const float across = (float) ((std::log (hz) - logMin) / logSpan);
    const float gain = point[index].type == 1 ? 0.0f : point[index].gainDb;
    const float raised = juce::jlimit (0.0f, 1.0f, (gain / eqMaxGainDb + 1.0f) * 0.5f);
    return { plot.getX() + across * plot.getWidth(),
             plot.getBottom() - raised * juce::jmax (1.0f, plot.getHeight()) };
}

int MainComponent::EqPanel::dotAt (juce::Point<float> pos) const
{
    int found = -1;
    float nearest = 12.0f;

    for (int index = 0; index < eqPointCount; ++index)
    {
        if (! point[index].on)
            continue;

        const float distance = pos.getDistanceFrom (dotPosition (index));

        if (distance <= nearest)
        {
            nearest = distance;
            found = index;
        }
    }

    return found;
}

void MainComponent::EqPanel::moveDot (int index, juce::Point<float> pos)
{
    const auto plot = plotBounds();

    if (plot.getWidth() < 8.0f || plot.getHeight() < 8.0f || index < 0 || index >= eqPointCount)
        return;

    const double logMin = std::log (20.0);
    const double logSpan = std::log (20000.0) - logMin;
    const float across = juce::jlimit (0.0f, 1.0f, (pos.x - plot.getX()) / plot.getWidth());
    const float raised = juce::jlimit (0.0f, 1.0f, (plot.getBottom() - pos.y) / plot.getHeight());
    point[index].hz = (float) std::exp (logMin + (double) across * logSpan);

    if (point[index].type != 1)
        point[index].gainDb = eqMaxGainDb * (raised * 2.0f - 1.0f);
}

void MainComponent::EqPanel::mouseMove (const juce::MouseEvent& event)
{
    const bool grabbing = controlsEnabled && (dragPoint >= 0 || dotAt (event.position) >= 0);
    setMouseCursor (dragPoint >= 0 ? closedHandCursor()
                    : grabbing ? openHandCursor()
                               : juce::MouseCursor (juce::MouseCursor::NormalCursor));
}

void MainComponent::EqPanel::mouseDown (const juce::MouseEvent& event)
{
    if (! controlsEnabled || quiet)
        return;

    const int hit = dotAt (event.position);

    if (hit < 0)
        return;

    if (onBegin)
        onBegin();

    shownPointIndex = hit;
    dragPoint = hit;
    setMouseCursor (closedHandCursor());
    loadPoint();
    refreshReadout();
    repaint();

    if (onChange)
        onChange();
}

void MainComponent::EqPanel::mouseDrag (const juce::MouseEvent& event)
{
    if (! controlsEnabled || quiet || dragPoint < 0)
        return;

    moveDot (dragPoint, event.position);
    loadPoint();
    refreshReadout();
    repaint();

    if (onChange)
        onChange();
}

void MainComponent::EqPanel::mouseUp (const juce::MouseEvent&)
{
    if (dragPoint < 0)
        return;

    dragPoint = -1;
    setMouseCursor (juce::MouseCursor::NormalCursor);

    if (onEnd)
        onEnd();
}

void MainComponent::EqPanel::setAnalyzer (const std::vector<float>& db, bool live)
{
    analyzer = db;
    analyzerLive = live;
    repaint (plotBounds().getSmallestIntegerContainer().expanded (2));
}

void MainComponent::EqPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));
    const auto plot = plotBounds();

    if (plot.getWidth() < 8.0f || plot.getHeight() < 8.0f)
        return;

    // One point per pixel so narrow bells and notches keep their true peak.
    const int curveSteps = juce::jlimit (64, 4096, (int) std::ceil (plot.getWidth()) + 1);
    std::vector<double> curveDb ((size_t) curveSteps);
    eqCurveDb (points(), 48000.0, curveDb.data(), curveSteps);

    // The analyzer sits behind everything: what the clip sounds like after this EQ while it
    // plays, or its averaged spectrum when it is stopped. -84 dB is the floor, 0 dB the top.
    if (analyzer.size() > 1)
    {
        juce::Path shape;
        const int count = (int) analyzer.size();
        shape.startNewSubPath (plot.getX(), plot.getBottom());

        // One point per pixel, read between the analyzer's columns, so the edge is as smooth
        // as the curve. Where the curve cuts, the height is scaled by how far the curve has
        // dropped toward -12 dB, where it leaves the plot: the analyzer's edge follows the
        // curve's own shape, and a cut reads as gone. A boost raises a stopped clip, which is
        // measured from its file before the EQ; while it plays, the tap is already after it.
        for (int step = 0; step < curveSteps; ++step)
        {
            const float t = (float) step / (float) (curveSteps - 1);
            const float column = juce::jlimit (0.0f, (float) (count - 1), t * (float) count - 0.5f);
            const int left = (int) column;
            const int right = juce::jmin (count - 1, left + 1);
            const float blend = column - (float) left;
            float level = analyzer[(size_t) left] + (analyzer[(size_t) right] - analyzer[(size_t) left]) * blend;
            const float db = (float) curveDb[(size_t) step];

            if (! analyzerLive && db > 0.0f)
                level += db;

            float raised = juce::jlimit (0.0f, 1.0f, (level + 84.0f) / 84.0f);

            if (db < 0.0f)
                raised *= juce::jlimit (0.0f, 1.0f, 1.0f + db / eqMaxGainDb);

            shape.lineTo (plot.getX() + t * plot.getWidth(), plot.getBottom() - raised * plot.getHeight());
        }

        shape.lineTo (plot.getRight(), plot.getBottom());
        shape.closeSubPath();
        juce::Graphics::ScopedSaveState keep (g);
        g.reduceClipRegion (plot.toNearestInt());
        g.setColour (analyzerLive ? Accents::spectrumFill() : juce::Colour (0xff17191c));
        g.fillPath (shape);
        g.setColour (analyzerLive ? Accents::get (Accents::spectrum) : juce::Colour (0xff2c3136));
        g.strokePath (shape, juce::PathStrokeType (1.0f));
    }

    const double logMin = std::log (20.0);
    const double logSpan = std::log (20000.0) - logMin;
    const struct
    {
        double hz;
        const char* text;
    } marks[] = {
        { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" }
    };

    for (const auto& mark : marks)
    {
        const float t = (float) ((std::log (mark.hz) - logMin) / logSpan);
        const float x = plot.getX() + t * plot.getWidth();
        g.setColour (juce::Colour (0xff2a2e32));
        g.fillRect (x, plot.getY(), 1.0f, plot.getHeight());
        g.setColour (juce::Colour (0xff6e7681));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (mark.text, juce::Rectangle<int> ((int) std::lround (x) - 16, (int) plot.getBottom() + 1, 32, 12),
                    juce::Justification::centred, false);
    }

    const auto yForDb = [&plot] (double db)
    {
        return plot.getBottom() - (float) ((db / eqMaxGainDb + 1.0) * 0.5) * plot.getHeight();
    };

    g.setColour (juce::Colour (0xff1b1e21));
    g.fillRect (plot.getX(), yForDb (6.0), plot.getWidth(), 1.0f);
    g.fillRect (plot.getX(), yForDb (-6.0), plot.getWidth(), 1.0f);
    g.setColour (juce::Colour (0xff2a2e32));
    g.fillRect (plot.getX(), yForDb (0.0), plot.getWidth(), 1.0f);
    g.fillRect (plot.getX(), plot.getBottom() - 1.0f, plot.getWidth(), 1.0f);
    g.setColour (juce::Colour (0xff6e7681));
    g.setFont (juce::FontOptions (10.0f));
    g.drawText ("+12", juce::Rectangle<float> (plot.getX() + 2.0f, plot.getY(), 28.0f, 12.0f), juce::Justification::topLeft, false);
    g.drawText ("-12", juce::Rectangle<float> (plot.getX() + 2.0f, plot.getBottom() - 13.0f, 28.0f, 12.0f), juce::Justification::bottomLeft, false);

    juce::Path curvePath;

    for (int index = 0; index < curveSteps; ++index)
    {
        const float t = (float) index / (float) (curveSteps - 1);
        const float x = plot.getX() + t * plot.getWidth();
        const float y = juce::jlimit (plot.getY() - 4.0f, plot.getBottom() + 4.0f, yForDb (curveDb[(size_t) index]));

        if (index == 0)
            curvePath.startNewSubPath (x, y);
        else
            curvePath.lineTo (x, y);
    }

    {
        // Anything past +-12 dB leaves the plot instead of flattening along the edge.
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (plot.toNearestInt());
        g.setColour (isOn() ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff545d63));
        g.strokePath (curvePath, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    for (int pass = 0; pass < 2; ++pass)
    {
        for (int index = 0; index < eqPointCount; ++index)
        {
            if (! point[index].on)
                continue;

            const bool selected = index == shownPointIndex;

            if (selected != (pass == 1))
                continue;

            const auto centre = dotPosition (index);
            const float radius = selected ? 8.0f : 6.5f;
            auto dot = juce::Rectangle<float> (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
            g.setColour (juce::Colour (0xffe7e9ea));
            g.fillEllipse (dot);
            g.setColour (juce::Colour (0xffe7e9ea));
            g.drawEllipse (dot, selected ? 1.5f : 1.0f);
            g.setColour (juce::Colour (0xff0c0c0c));
            g.setFont (juce::FontOptions (10.0f));
            g.drawText (juce::String (index + 1), dot.getSmallestIntegerContainer(), juce::Justification::centred, false);
        }
    }
}

void MainComponent::EqPanel::pickPoint (int index)
{
    if (quiet || index < 0 || index >= eqPointCount)
        return;

    if (onBegin)
        onBegin();

    if (index == shownPointIndex)
        point[index].on = ! point[index].on;
    else
    {
        shownPointIndex = index;
        if (! point[index].on)
            point[index].on = true;
    }

    loadPoint();
    refreshReadout();
    repaint();

    if (onChange)
        onChange();

    if (onEnd)
        onEnd();
}

void MainComponent::EqPanel::loadPoint()
{
    const auto& band = point[shownPointIndex];
    const double freqT = std::log (juce::jlimit (20.0, 20000.0, (double) band.hz) / 20.0) / std::log (1000.0);
    freqKnob.setValue ((float) juce::jlimit (0.0, 1.0, freqT), false);
    gainKnob.setValue (juce::jlimit (0.0f, 1.0f, (band.gainDb / eqMaxGainDb + 1.0f) * 0.5f), false);
    const double qT = std::log (juce::jlimit (0.3, 8.0, (double) band.q) / 0.3) / std::log (8.0 / 0.3);
    qKnob.setValue ((float) juce::jlimit (0.0, 1.0, qT), false);
}

void MainComponent::EqPanel::storePoint()
{
    auto& band = point[shownPointIndex];
    band.hz = (float) (20.0 * std::pow (1000.0, juce::jlimit (0.0, 1.0, (double) freqKnob.getValue())));
    band.gainDb = eqMaxGainDb * (juce::jlimit (0.0f, 1.0f, gainKnob.getValue()) * 2.0f - 1.0f);
    band.q = (float) (0.3 * std::pow (8.0 / 0.3, juce::jlimit (0.0, 1.0, (double) qKnob.getValue())));
}

void MainComponent::EqPanel::setPoints (const EqSettings& settings, bool enabled)
{
    quiet = true;
    shownPointIndex = 0;

    for (int index = 0; index < eqPointCount; ++index)
        point[index] = settings.point[index];

    freqKnob.setEnabled (enabled);
    gainKnob.setEnabled (enabled);
    qKnob.setEnabled (enabled);
    typeBox.setEnabled (enabled);
    slopeBox.setEnabled (enabled);

    for (int index = 0; index < eqPointCount; ++index)
        pointButton[index].setEnabled (enabled);

    controlsEnabled = enabled;
    loadPoint();
    refreshReadout();
    quiet = false;
    repaint();
}

EqSettings MainComponent::EqPanel::points() const
{
    EqSettings settings;
    settings.on = isOn();

    for (int index = 0; index < eqPointCount; ++index)
        settings.point[index] = point[index];

    return settings;
}

void MainComponent::refreshEqPanel()
{
    const int bus = effectRoute[routeEq].bus;
    updatingEq = true;

    if (bus >= 0 && bus < effectBusCount)
    {
        const auto& rack = busRack[bus];
        eqPanel.setReading (0.0f, 0.0f, 1, true, rack.eq.on);
        eqPanel.setPoints (rack.eq, true);
        updatingEq = false;
        return;
    }

    const int row = effectClipRow (routeEq);
    const bool ready = row >= 0 && row < (int) clips.size()
                       && clips[(size_t) row].audio != nullptr
                       && clips[(size_t) row].status != "capturing";

    if (! ready)
    {
        eqPanel.setReading (0.0f, 0.0f, 1, false, false);
        EqSettings empty;
        defaultEqPoints (empty.point);
        eqPanel.setPoints (empty, false);
    }
    else
    {
        const auto& clip = clips[(size_t) row];
        eqPanel.setReading (clip.eqLowHz, clip.eqHighHz, clip.eqCurve, true, clip.eqOn);
        eqPanel.setPoints (eqSettingsFromClip (clip), true);
    }

    updatingEq = false;
}

void MainComponent::publishRolloff (bool resetState)
{
    outputLevel.setRolloff (0.0f, 0.0f, 1, resetState);
}

void MainComponent::publishEqBands (bool resetState)
{
    EqSettings settings;

    if (playingRow >= 0 && playingRow < (int) clips.size())
        settings = eqSettingsFromClip (clips[(size_t) playingRow]);

    outputLevel.setEqBands (settings, resetState);
}

void MainComponent::publishEffectRoutes()
{
    // EQ, FX, Dynamics, Drive, and Glitch stay on the selected clip.
    int bus[5] = {};
    int slotOf[5] = {};
    outputLevel.setInsertMap (bus, slotOf);
}

void MainComponent::publishChannelStrip()
{
    for (int channel = 0; channel < 7; ++channel)
        for (int kind = 0; kind < 3; ++kind)
            outputLevel.setStrip (channel, kind, false, 0.0f);
}

void MainComponent::setChannelStrip (int channel, int kind, bool on, float mix, bool store)
{
    if (channel < 0 || channel >= 7 || kind < 0 || kind >= 3)
        return;

    static const char* stripKey[7][3] = {
        { "stDrumEq", "stDrumFx", "stDrumDyn" },
        { "stSeqEq", "stSeqFx", "stSeqDyn" },
        { "stSynthEq", "stSynthFx", "stSynthDyn" },
        { "stPianoEq", "stPianoFx", "stPianoDyn" },
        { "stSamplerEq", "stSamplerFx", "stSamplerDyn" },
        { "stBeatEq", "stBeatFx", "stBeatDyn" },
        { "stVocEq", "stVocFx", "stVocDyn" }
    };
    static const char* mixKey[7][3] = {
        { "stDrumEqMix", "stDrumFxMix", "stDrumDynMix" },
        { "stSeqEqMix", "stSeqFxMix", "stSeqDynMix" },
        { "stSynthEqMix", "stSynthFxMix", "stSynthDynMix" },
        { "stPianoEqMix", "stPianoFxMix", "stPianoDynMix" },
        { "stSamplerEqMix", "stSamplerFxMix", "stSamplerDynMix" },
        { "stBeatEqMix", "stBeatFxMix", "stBeatDynMix" },
        { "stVocEqMix", "stVocFxMix", "stVocDynMix" }
    };

    channelStripOn[channel][kind] = on;
    channelStripMix[channel][kind] = juce::jlimit (0.0f, 1.0f, mix);
    outputLevel.setStrip (channel, kind, on, channelStripMix[channel][kind]);

    if (! store)
        return;

    storeIntProperty (stripKey[channel][kind], on ? 1 : 0);
    storeDoubleProperty (mixKey[channel][kind], channelStripMix[channel][kind]);
}

void MainComponent::selectMixerChannel (int channel)
{
    mixerChannel = juce::jlimit (0, 6, channel);
    storeIntProperty ("mixerStrip", mixerChannel);

    if (mixerPanel != nullptr)
        mixerPanel->refreshStrip();
}

void MainComponent::setMixerInsert (int channel, int slot, int effect)
{
    if (channel < 0 || channel >= 7 || slot < 0 || slot >= 3)
        return;

    effect = juce::jlimit (0, 5, effect);

    if (effect != 0)
        for (int otherChannel = 0; otherChannel < 7; ++otherChannel)
            for (int otherSlot = 0; otherSlot < 3; ++otherSlot)
                if ((otherChannel != channel || otherSlot != slot) && mixInsert[otherChannel][otherSlot] == effect)
                    mixInsert[otherChannel][otherSlot] = 0;

    mixInsert[channel][slot] = effect;
    publishEffectRoutes();
}

bool MainComponent::effectOnClip (int effectId) const
{
    if (effectId < 1 || effectId > 5)
        return true;

    for (int channel = 0; channel < 7; ++channel)
        for (int slot = 0; slot < 3; ++slot)
            if (mixInsert[channel][slot] == effectId)
                return false;

    return true;
}

void MainComponent::refreshClipTargets()
{
    const auto clipLabel = [this] (const juce::String& id)
    {
        for (const auto& clip : clips)
            if (clip.id == id)
                return clip.name;

        return juce::String ("Clip");
    };
    const auto rowOf = [this] (const juce::String& id)
    {
        for (int row = 0; row < (int) clips.size(); ++row)
            if (clips[(size_t) row].id == id)
                return row;

        return -1;
    };

    for (int which = 0; which < routeCount; ++which)
    {
        auto& route = effectRoute[which];
        juce::StringArray kept;
        bool changed = false;

        for (const auto& id : route.pinned)
            if (rowOf (id) >= 0)
                kept.add (id);

        if (kept.size() != route.pinned.size())
        {
            route.pinned = kept;
            changed = true;
        }

        if (route.clipId.isNotEmpty() && rowOf (route.clipId) < 0)
        {
            route.clipId.clear();
            changed = true;
            refreshRoutedPanel (which);
        }

        if (changed)
            rememberRoute (which);

        // The clip picked in the list (or dropped on the device) first, then the instruments.
        juce::StringArray ids;
        juce::StringArray labels;
        const int activeClip = activeRow();
        ids.add ("follow");
        labels.add (activeClip >= 0 && activeClip < (int) clips.size() ? "Selected clip: " + clips[(size_t) activeClip].name
                                                                          : juce::String ("Selected clip"));
        ids.add ("|");
        labels.add ("|");

        for (int bus = 0; bus < effectBusCount; ++bus)
        {
            // The Synth bus is set aside with the Synth.
            if (bus == synthBus)
                continue;

            ids.add ("bus:" + juce::String (bus));
            labels.add (effectBusName (bus));
        }

        juce::String selected;
        juce::String caption = "Clip";
        const bool pinned = route.bus >= 0 || route.clipId.isNotEmpty();

        if (route.bus >= 0)
        {
            selected = "bus:" + juce::String (route.bus);
            caption = effectBusName (route.bus);
        }
        else
        {
            selected = "follow";
            const int row = activeRow();

            if (row >= 0 && row < (int) clips.size())
                caption = clips[(size_t) row].name;
        }

        if (which == routeEq)
            eqPanel.setTargetMenu (ids, labels, selected, caption, pinned);
        else if (which == routeFx)
            fxPanel.setTargetMenu (ids, labels, selected, caption, pinned);
        else if (which == routeDrive)
            drivePanel.setTargetMenu (ids, labels, selected, caption, pinned);
        else if (which == routeGlitch)
            glitchPanel.setTargetMenu (ids, labels, selected, caption, pinned);
        else if (which == routeDyn)
            dynamicsPanel.setTargetMenu (ids, labels, selected, caption, pinned);
        else
            arpPanel.setTargetMenu (ids, labels, selected, caption, pinned);
    }
}

void MainComponent::chooseClipById (const juce::String& id, bool reveal)
{
    for (int row = 0; row < (int) clips.size(); ++row)
        if (clips[(size_t) row].id == id)
        {
            table.selectRow (row);

            if (reveal)
                revealClipRow (row);

            return;
        }
}

void MainComponent::publishDrive (bool resetState)
{
    DriveSettings settings;

    if (playingRow >= 0 && playingRow < (int) clips.size())
    {
        const auto& clip = clips[(size_t) playingRow];
        settings.on = clip.driveOn;
        settings.drive = clip.driveAmount;
        settings.filter = clip.driveFilter;
        settings.mix = clip.driveMix;
        settings.mode = clip.driveMode;
        settings.wave = clip.driveWave;
        settings.color = clip.color;
    }

    outputLevel.setDrive (settings, resetState);
}

void MainComponent::publishLimit (bool resetState)
{
    LimitSettings settings;

    if (playingRow >= 0 && playingRow < (int) clips.size())
    {
        const auto& clip = clips[(size_t) playingRow];
        settings.on = clip.limitOn;
        settings.thresholdDb = clip.limitThreshold;
        settings.releaseMs = clip.limitRelease;
        settings.ceilingDb = clip.limitCeiling;
        settings.gainDb = clip.limitGain;
    }

    outputLevel.setLimit (settings, resetState);
}

void MainComponent::beginEqEdit()
{
    if (applyingHistory || updatingEq || effectRoute[routeEq].bus >= 0)
        return;

    const int row = effectClipRow (routeEq);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];

    if (historyArmed)
        commitClipHistory (clip);

    armClipHistory (clip);
}

void MainComponent::applyEqFromPanel()
{
    if (updatingEq)
        return;

    const int bus = effectRoute[routeEq].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        busRack[bus].eq = eqPanel.points();
        publishBus (bus, false);
        return;
    }

    const int row = effectClipRow (routeEq);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];
    clip.eqLowHz = (float) eqPanel.lowCut();
    clip.eqHighHz = (float) eqPanel.highCut();
    clip.eqCurve = eqPanel.curve();
    clip.eqOn = eqPanel.isOn();
    copyEqPoints (clip, eqPanel.points());

    if (playingRow == row || ! effectOnClip (1))
    {
        publishRolloff (false);
        publishEqBands (false);
    }

    if (playingRow == row)
    {
        publishFx (false);
        publishGlitch (false);
    }
}

void MainComponent::endEqEdit()
{
    const int bus = effectRoute[routeEq].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        storeRack (bus);
        const int pointsOn = eqPanel.isOn() ? 1 : 0;
        setStatus (pointsOn > 0 ? "EQ on " + juce::String (effectBusName (bus)) + "."
                                : "EQ off on " + juce::String (effectBusName (bus)) + ".");
        return;
    }

    const int row = effectClipRow (routeEq);

    if (row < 0 || row >= (int) clips.size())
    {
        historyArmed = false;
        return;
    }

    auto& clip = clips[(size_t) row];
    commitClipHistory (clip);
    storeClipList();
    const char* shape = clip.eqCurve <= 0 ? "Gentle" : (clip.eqCurve == 1 ? "Smooth" : "Steep");
    juce::String text = "EQ off. The settings stay on this clip.";

    if (clip.eqOn && clip.eqLowHz >= 20.0f && clip.eqHighHz >= 1000.0f)
        text = juce::String (shape) + " rolloff from " + frequencyText ((double) clip.eqLowHz)
               + " to " + frequencyText ((double) clip.eqHighHz) + ".";
    else if (clip.eqOn && clip.eqLowHz >= 20.0f)
        text = juce::String (shape) + " low cut at " + frequencyText ((double) clip.eqLowHz) + ".";
    else if (clip.eqOn && clip.eqHighHz >= 1000.0f)
        text = juce::String (shape) + " high cut at " + frequencyText ((double) clip.eqHighHz) + ".";
    else if (clip.eqOn)
        text = juce::String (shape) + " rolloff off.";

    if (clip.eqOn)
    {
        int pointsOn = 0;

        for (int index = 0; index < eqPointCount; ++index)
            if (clip.eqPointOn[index])
                ++pointsOn;

        if (pointsOn > 0)
            text += " " + juce::String (pointsOn) + (pointsOn == 1 ? " filter point on." : " filter points on.");
    }

    setStatus (text);
}

MainComponent::FxPanel::FxPanel()
{
    setOpaque (true);
    quiet = true;

    auto styleButton = [] (juce::TextButton& button)
    {
        styleMetaButton (button);
        button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
        button.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
        button.setMouseClickGrabsKeyboardFocus (false);
        button.setClickingTogglesState (false);
    };

    styleButton (reverbButton);
    styleButton (delayButton);
    styleButton (chorusButton);
    styleButton (roomButton);
    styleButton (hallButton);
    styleButton (plateButton);
    styleButton (springButton);
    styleButton (powerButton);
    styleButton (harmonyButton);
    styleButton (syncButton);
    syncButton.setTooltip ("Delay time, or the chorus rate, as a note at the tempo; or in milliseconds and Hz. Click to switch.");
    syncButton.onClick = [this]
    {
        if (quiet || (shown != 2 && shown != 3) || harmonyShown)
            return;

        if (onBegin)
            onBegin();

        if (shown == 3)
            chorus.rateSync = ! chorus.rateSync;
        else
            delay.sync = ! delay.sync;
        loadShownKnobs();
        refreshButtons();
        refreshKnobs();

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };
    addAndMakeVisible (syncButton);
    powerButton.setClickingTogglesState (true);
    reverbButton.onClick = [this] { chooseKind (1); };
    delayButton.onClick = [this] { chooseKind (2); };
    chorusButton.onClick = [this] { chooseKind (3); };
    harmonyButton.setTooltip ("Harmonizer. Adds up to four pitched copies of the sound. Place each one on the grid: across is left to right, up and down is the interval. Click again while it shows to turn it off.");
    harmonyButton.onClick = [this]
    {
        if (quiet || ! reverbButton.isEnabled())
            return;

        if (onBegin)
            onBegin();

        if (harmonyShown)
            harmony.on = ! harmony.on;
        else
        {
            harmonyShown = true;

            if (! harmony.on)
                harmony.on = true;
        }

        harmonyEditor.setSettings (harmony, true);
        refreshButtons();

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();

        if (onLayout)
            onLayout();
    };
    harmonyEditor.onBegin = [this] { if (! quiet && onBegin) onBegin(); };
    harmonyEditor.onChange = [this]
    {
        if (quiet)
            return;

        harmony = harmonyEditor.getSettings();
        refreshButtons();

        if (onChange)
            onChange();
    };
    harmonyEditor.onEnd = [this] { if (! quiet && onEnd) onEnd(); };
    addChildComponent (harmonyEditor);
    addAndMakeVisible (harmonyButton);
    roomButton.onClick = [this] { chooseType (0); };
    hallButton.onClick = [this] { chooseType (1); };
    plateButton.onClick = [this] { chooseType (2); };
    springButton.onClick = [this] { chooseType (3); };
    powerButton.onClick = [this]
    {
        if (quiet)
            return;

        if (onBegin)
            onBegin();

        setShownOn (powerButton.getToggleState());
        refreshButtons();
        refreshKnobs();

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };
    reverbButton.setTooltip ("Turn reverb on or off. The other effects stay as they are.");
    delayButton.setTooltip ("Turn delay on or off. The other effects stay as they are.");
    chorusButton.setTooltip ("Turn chorus on or off. The other effects stay as they are.");
    roomButton.setTooltip ("A short room.");
    hallButton.setTooltip ("A long hall.");
    plateButton.setTooltip ("A bright plate.");
    springButton.setTooltip ("A narrow spring.");
    powerButton.setTooltip ("Turn the effect you are editing on or off. The others stay as they are.");
    arm (mixKnob);
    arm (aKnob);
    arm (bKnob);

    for (auto* knob : reverbExtras())
    {
        arm (*knob);
        addAndMakeVisible (*knob);
    }

    const auto percentText = [] (float shown) { return juce::String (juce::roundToInt (juce::jlimit (0.0f, 1.0f, shown) * 100.0f)) + "%"; };
    const FxLayer plain;
    preKnob.setNameText ("Pre");
    preKnob.setTooltip ("Pre-delay: a gap before the reverb starts, so the dry sound stays clear. Double-click returns to the usual gap.");
    preKnob.setRange (0.0f, 1.0f, 0.01f, plain.pre);
    preKnob.format = [] (float shown) { return juce::String (juce::roundToInt (reverbPreMs (shown))) + " ms"; };
    decayKnob.setNameText ("Decay");
    decayKnob.setTooltip ("How long the tail rings, from a quarter second to many seconds. Double-click returns to the usual length.");
    decayKnob.setRange (0.0f, 1.0f, 0.01f, plain.decay);
    decayKnob.format = [] (float shown)
    {
        const double seconds = reverbDecaySec (shown);
        return juce::String (seconds, seconds < 10.0 ? 1 : 0) + " s";
    };
    lowCutKnob.setNameText ("Low Cut");
    lowCutKnob.setTooltip ("Cuts the low end of the reverb, so the tail does not muddy the bass. Double-click returns to the usual cut.");
    lowCutKnob.setRange (0.0f, 1.0f, 0.01f, plain.lowCut);
    lowCutKnob.format = [] (float shown) { return juce::String (juce::roundToInt (reverbLowCutHz (shown))) + " Hz"; };
    widthKnob.setNameText ("Width");
    widthKnob.setTooltip ("Stereo width of the tail. 0 is mono. Double-click returns to full width.");
    widthKnob.setRange (0.0f, 1.0f, 0.01f, plain.width);
    widthKnob.format = percentText;
    modKnob.setNameText ("Mod");
    modKnob.setTooltip ("Movement in the tail. A little keeps long reverbs smooth; more gives a chorused shimmer. Double-click returns to the usual amount.");
    modKnob.setRange (0.0f, 1.0f, 0.01f, plain.mod);
    modKnob.format = percentText;
    mixKnob.setValue (0.28f, false);
    aKnob.setValue (0.55f, false);
    bKnob.setValue (0.35f, false);

    for (auto* button : { &reverbButton, &delayButton, &chorusButton, &roomButton, &hallButton,
                          &plateButton, &springButton, &powerButton })
        addAndMakeVisible (button);

    addAndMakeVisible (mixKnob);
    addAndMakeVisible (aKnob);
    addAndMakeVisible (bKnob);
    clipChip.setTooltip ("Choose Drums, Seq, Synth, Piano, Sampler, Looper, Vocoder, or a clip. Drop a clip to give it its own settings. Switching back keeps what you set.");
    clipChip.onDrop = [this] (const juce::String& id) { if (onClipDrop) onClipDrop (id); };
    clipChip.onPick = [this] (const juce::String& id) { if (onPick) onPick (id); };
    addAndMakeVisible (clipChip);
    refreshButtons();
    refreshKnobs();
    quiet = false;
}
