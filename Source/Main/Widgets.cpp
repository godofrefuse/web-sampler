#include "MainShared.h"

// MainComponent: The small parts of the main window: volume dial, splitters, grips, page cropper, buttons.

MainComponent::VolumeDial::VolumeDial (const juce::String& nameIn)
    : nameText (nameIn)
{
    setMouseClickGrabsKeyboardFocus (false);
    setMouseCursor (openHandCursor());
    setRepaintsOnMouseActivity (true);
    speakerButton.setMouseClickGrabsKeyboardFocus (false);
    speakerButton.setTooltip ("Click to mute.");
    addChildComponent (speakerButton);
    speakerButton.onClick = [this]
    {
        if (onMute)
            onMute();
    };
}

void MainComponent::VolumeDial::setBar (bool next, bool withSpeaker)
{
    bar = next;
    speaker = withSpeaker && next;
    speakerButton.setVisible (speaker);
    refreshSpeaker();
    resized();
    repaint();
}

void MainComponent::VolumeDial::setAccent (juce::Colour colour)
{
    accented = true;
    accent = colour;
    bar = true;
    speaker = false;
    speakerButton.setVisible (false);
    repaint();
}

juce::Rectangle<float> MainComponent::VolumeDial::speakerArea() const
{
    const float side = juce::jlimit (16.0f, 22.0f, (float) getHeight());
    return getLocalBounds().toFloat().removeFromLeft (side).withSizeKeepingCentre (side, side);
}

bool MainComponent::VolumeDial::overSpeaker (juce::Point<float> position) const
{
    return accented && position.x <= speakerArea().getRight() + 3.0f;
}

// The speaker is a button: the plain arrow there, the hand only over the bar.
juce::MouseCursor MainComponent::VolumeDial::getMouseCursor()
{
    // The round beat knob keeps the plain pointer; only the bar is grabbed.
    if (! bar)
        return juce::MouseCursor::NormalCursor;

    const bool dragging = isMouseButtonDown() && ! speakerPress;

    if (! dragging && overSpeaker (getMouseXYRelative().toFloat()))
        return juce::MouseCursor::NormalCursor;

    return juce::Component::getMouseCursor();
}

void MainComponent::VolumeDial::paintAccent (juce::Graphics& g)
{
    const bool inactive = ! isEnabled();
    const bool muted = value <= 0.001;
    const bool grabbed = isMouseButtonDown() && ! speakerPress;
    const bool active = ! inactive && (grabbed || isMouseOver());
    const auto ink = inactive ? juce::Colour (0xff545d63) : active ? juce::Colour (0xffffffff) : accent;

    const auto file = volumeIconFile (value, muted);
    const auto iconInk = ink;
    const auto key = file + juce::String::toHexString ((int) iconInk.getARGB());

    if (key != speakerArtKey)
    {
        speakerArtKey = key;
        speakerArt = loadIcon (file, iconInk, false);
    }

    // Each level's SVG covers a different width. Placing the 24-unit viewBox, not the
    // drawn shape, keeps the speaker still as the level changes.
    if (speakerArt != nullptr)
    {
        const auto box = speakerArea().reduced (2.0f);
        const float scale = juce::jmin (box.getWidth(), box.getHeight()) / 24.0f;
        speakerArt->draw (g, 1.0f, juce::AffineTransform::scale (scale).translated (box.getX(), box.getY()));
    }

    auto area = barArea();
    auto track = area.withSizeKeepingCentre (juce::jmax (1.0f, area.getWidth()), 6.0f);
    g.setColour (juce::Colour (0xff2e3438));
    g.fillRoundedRectangle (track, 3.0f);

    const float prop = (float) juce::jlimit (0.0, 1.0, value);
    g.setColour (ink);
    g.fillRoundedRectangle (track.withWidth (juce::jmax (6.0f, track.getWidth() * prop)), 3.0f);

    const float knob = juce::jmin (grabbed ? 15.0f : 13.0f, (float) getHeight() - 4.0f);
    const juce::Point<float> centre (track.getX() + track.getWidth() * prop, track.getCentreY());
    g.fillEllipse (juce::Rectangle<float> (knob, knob).withCentre (centre));

    if (! active)
        return;

    auto label = getLocalBounds().toFloat().removeFromRight (38.0f);
    g.setColour (ink);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (juce::String (juce::roundToInt (value * 100.0)) + "%", label,
                juce::Justification::centredRight, false);
}

void MainComponent::VolumeDial::refreshSpeaker()
{
    if (! speaker)
        return;

    const auto file = volumeIconFile (value, dimmed);
    const auto ink = dimmed ? juce::Colour (0xff6e7681) : juce::Colour (0xffe7e9ea);

    if (file == speakerFile && speakerDimmed == dimmed)
        return;

    speakerFile = file;
    speakerDimmed = dimmed;
    applyIcon (speakerButton, file, false, ink);
}

juce::Rectangle<float> MainComponent::VolumeDial::barArea() const
{
    auto area = getLocalBounds().toFloat();

    if (accented)
    {
        area.removeFromLeft (speakerArea().getRight() + 6.0f);
        area.removeFromRight (42.0f);
        return area.reduced (6.0f, 0.0f);
    }

    if (speakerButton.isVisible())
        area.removeFromLeft ((float) speakerButton.getWidth() + 4.0f);

    if (nameText.isNotEmpty())
        area.removeFromRight (36.0f);

    return area.reduced (2.0f, 0.0f);
}

double MainComponent::VolumeDial::valueFromX (float x) const
{
    const auto area = barArea();

    if (area.getWidth() < 1.0f)
        return value;

    return juce::jlimit (0.0, 1.0, (double) ((x - area.getX()) / area.getWidth()));
}

void MainComponent::VolumeDial::setValue (double next, juce::NotificationType notice)
{
    next = juce::jlimit (0.0, 1.0, next);

    if (std::abs (next - value) < 0.0005)
    {
        if (notice != juce::dontSendNotification && onChange)
            onChange();

        return;
    }

    value = next;
    refreshSpeaker();
    repaint();

    if (notice != juce::dontSendNotification && onChange)
        onChange();
}

void MainComponent::VolumeDial::setDimmed (bool next)
{
    if (dimmed == next)
        return;

    dimmed = next;
    refreshSpeaker();
    repaint();
}

void MainComponent::VolumeDial::resized()
{
    if (! speaker)
        return;

    auto area = getLocalBounds();
    const int side = juce::jlimit (16, 26, area.getHeight());
    speakerButton.setBounds (area.removeFromLeft (juce::jmin (side, area.getWidth()))
                                  .withSizeKeepingCentre (side, side));
}

void MainComponent::VolumeDial::paint (juce::Graphics& g)
{
    if (accented)
    {
        paintAccent (g);
        return;
    }

    if (bar)
    {
        auto area = barArea();
        const float trackH = 4.0f;
        auto track = area.withSizeKeepingCentre (juce::jmax (1.0f, area.getWidth()), trackH);
        g.setColour (juce::Colour (0xff2e3438));
        g.fillRect (track);

        const bool moving = isMouseButtonDown();
        const bool inactive = dimmed || ! isEnabled();
        const auto ink = inactive ? juce::Colour (0xff545d63)
                                   : (moving ? juce::Colour (0xffe7e9ea)
                                             : (isMouseOver() ? juce::Colour (0xff9197a1)
                                                              : juce::Colour (0xff6e7681)));
        const float prop = (float) juce::jlimit (0.0, 1.0, value);
        auto fill = track.withWidth (track.getWidth() * prop);
        g.setColour (ink);
        g.fillRect (fill);

        const float thumbW = 3.0f;
        const float thumbH = juce::jmin (12.0f, (float) getHeight() - 4.0f);
        const float thumbX = prop >= 0.999f ? track.getRight() - thumbW
                                             : track.getX() + track.getWidth() * prop - thumbW * 0.5f;
        g.fillRect (juce::Rectangle<float> (thumbX,
                                            (float) getHeight() * 0.5f - thumbH * 0.5f,
                                            thumbW, thumbH));

        if (nameText.isEmpty())
            return;

        const bool hot = isMouseOverOrDragging();
        const auto caption = hot ? juce::String (juce::roundToInt (value * 100.0)) + "%" : nameText;
        auto label = getLocalBounds().toFloat().removeFromRight (36.0f);
        g.setColour (inactive ? juce::Colour (0xff6e7681) : juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (caption, label, juce::Justification::centredLeft, false);
        return;
    }

    auto bounds = getLocalBounds().toFloat().reduced (0.0f, 1.0f);
    auto knobArea = bounds;

    if (nameText.isNotEmpty() && bounds.getWidth() > bounds.getHeight() + 6.0f)
        knobArea = bounds.removeFromLeft (bounds.getHeight());

    const float side = juce::jmin (knobArea.getWidth(), knobArea.getHeight());

    if (side < 8.0f)
        return;

    auto circle = juce::Rectangle<float> (side, side).withCentre (knobArea.getCentre());
    const bool hot = isMouseOverOrDragging();
    const bool inactive = dimmed || ! isEnabled();
    FlatKnobLook look;
    look.hot = hot;
    look.dimmed = inactive;
    paintFlatKnob (g, circle, (float) value, look);

    if (nameText.isEmpty() || bounds.getWidth() < 8.0f)
        return;

    const auto caption = hot ? juce::String (juce::roundToInt (value * 100.0)) + "%" : nameText;
    g.setColour (inactive ? juce::Colour (0xff6e7681) : juce::Colour (0xff9197a1));
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (caption, bounds, juce::Justification::centredLeft, false);
}

// Volume moves only by dragging: a click or a double-click leaves it where it is. The bar
// moves from where it was by as far as the mouse goes, so grabbing it never jumps the level.
void MainComponent::VolumeDial::mouseDown (const juce::MouseEvent& event)
{
    ++clickTicket;
    dragged = false;
    speakerPress = overSpeaker (event.position);

    if (speakerPress)
    {
        repaint();

        if (onMute)
            onMute();

        return;
    }

    origin = value;
    setMouseCursor (closedHandCursor());
}

void MainComponent::VolumeDial::mouseDrag (const juce::MouseEvent& event)
{
    if (speakerPress)
        return;

    if (bar)
    {
        if (std::abs (event.getDistanceFromDragStartX()) < 2 && ! dragged)
            return;

        dragged = true;
        const float width = juce::jmax (1.0f, barArea().getWidth());
        setValue (origin + (double) event.getDistanceFromDragStartX() / (double) width, juce::sendNotificationSync);
        return;
    }

    if (std::abs (event.getDistanceFromDragStartY()) < 2 && ! dragged)
        return;

    dragged = true;
    setValue (origin - (double) event.getDistanceFromDragStartY() / 90.0, juce::sendNotificationSync);
}

void MainComponent::VolumeDial::mouseUp (const juce::MouseEvent& event)
{
    juce::ignoreUnused (event);
    setMouseCursor (openHandCursor());

    if (speakerPress)
    {
        speakerPress = false;
        repaint();
        return;
    }

    if (dragged && onCommit)
        onCommit();

    // The round knob's tap still mutes, as its speaker does.
    if (! bar && ! dragged && onMute)
    {
        const int ticket = clickTicket;
        juce::Timer::callAfterDelay (220, [safe = juce::Component::SafePointer<VolumeDial> (this), ticket]
        {
            if (safe != nullptr && safe->clickTicket == ticket && safe->onMute != nullptr)
                safe->onMute();
        });
    }

    dragged = false;
}

void MainComponent::armPageVolumePercentHide()
{
    const int ticket = ++pageVolumePercentTicket;
    juce::Timer::callAfterDelay (450, [safe = juce::Component::SafePointer<MainComponent> (this), ticket]
    {
        if (safe == nullptr || safe->pageVolumePercentTicket != ticket)
            return;

        if (safe->pageVolumeDial.isMouseButtonDown())
        {
            safe->armPageVolumePercentHide();
            return;
        }

        safe->pageVolumePercentLive = false;
        safe->pageVolumeDial.repaint();
        safe->placePageVolume();
    });
}

void MainComponent::placePageVolume()
{
    // The number is the slot to the right of the knob.
    const bool show = pageVolumePercentLive && pageVolumeDial.isVisible() && pageVolumePercent.getWidth() > 0;
    pageVolumePercent.setVisible (show);

    if (show)
        pageVolumePercent.toFront (false);
}

#if ! JUCE_MAC
bool MainComponent::BugBrowser::pageAboutToLoad (const juce::String& newURL)
{
    if (newURL.startsWithIgnoreCase ("data:") && newURL.containsIgnoreCase ("Error code:"))
        return false;

    if (! newURL.startsWithIgnoreCase ("about:"))
        return true;

    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<BugBrowser> (this)]
    {
        if (safe != nullptr)
            safe->goToURL (shellPageUrl());
    });
    return false;
}
#endif

MainComponent::PaneSplitter::PaneSplitter (MainComponent& ownerIn)
    : owner (ownerIn)
{
    setOpaque (true);
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    setRepaintsOnMouseActivity (true);
}

void MainComponent::PaneSplitter::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    if (! owner.splitterHeld)
        return;

    g.setColour (juce::Colour (0xff9197a1));
    const float x = std::floor ((float) getWidth() * 0.5f);
    g.fillRect (x, 0.0f, 1.0f, (float) getHeight());
}

void MainComponent::PaneSplitter::mouseDown (const juce::MouseEvent& event)
{
    anchor = event.getScreenX();
    owner.splitterHeld = true;

    // The automatic width becomes a set one, from where the column is now.
    if (owner.clipListWidth <= 0)
        owner.clipListWidth = owner.listWidthShown;
    ++owner.layoutGeneration;
    repaint();
}

void MainComponent::PaneSplitter::mouseDrag (const juce::MouseEvent& event)
{
    const int now = event.getScreenX();
    owner.clipListWidth -= now - anchor;
    anchor = now;
    owner.resized();
}

void MainComponent::PaneSplitter::mouseUp (const juce::MouseEvent&)
{
    owner.splitterHeld = false;
    owner.applyBrowserGrowth = true;
    owner.resized();
}

MainComponent::SideGrip::SideGrip (MainComponent& ownerIn, int edgeIn, int zoneIn)
    : owner (ownerIn),
      edge (edgeIn),
      zone (zoneIn)
{
    setOpaque (true);
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    setRepaintsOnMouseActivity (true);
}

void MainComponent::SideGrip::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    // Hidden at rest so the areas' own borders are the only lines. The cursor
    // still shows it can be dragged, and the line appears while dragging.
    if (! isMouseButtonDown())
        return;

    g.setColour (juce::Colour (0xff9197a1));
    const float x = std::floor ((float) getWidth() * 0.5f);
    g.fillRect (x, 0.0f, 1.0f, (float) getHeight());
}

void MainComponent::SideGrip::mouseEnter (const juce::MouseEvent&)
{
    owner.showHint (zone < 0 ? "Drag to resize the work area. Drag inward for wider black sides. Double-click to put the width back."
                             : "Drag to make this zone narrower or wider; it stays centred. Double-click for the full width.");
}

void MainComponent::SideGrip::mouseExit (const juce::MouseEvent&)
{
    owner.clearHint();
}

void MainComponent::SideGrip::mouseDown (const juce::MouseEvent& event)
{
    anchor = event.getScreenX();
    dragWidth = zone < 0 ? juce::jmax (340, owner.focusShown)
                         : owner.zoneRect[zone == 0 ? zoneTop : zoneBottom].getWidth();
}

void MainComponent::SideGrip::mouseDrag (const juce::MouseEvent& event)
{
    const int now = event.getScreenX();
    const int delta = now - anchor;
    anchor = now;
    dragWidth = juce::jmax (zone < 0 ? 340 : 240, dragWidth + edge * delta * 2);

    if (zone < 0)
        owner.focusWidth = dragWidth;
    else
        owner.zoneWidth[zone] = dragWidth;

    owner.resized();
}

void MainComponent::SideGrip::mouseUp (const juce::MouseEvent&)
{
    if (zone >= 0)
        storeIntProperty (("zoneWidth" + juce::String (zone)).toRawUTF8(), owner.zoneWidth[zone]);
    else if (owner.focusWidth > 0)
        storeIntProperty ("focusWidth", owner.focusWidth);
}

void MainComponent::SideGrip::mouseDoubleClick (const juce::MouseEvent&)
{
    if (zone >= 0)
    {
        owner.zoneWidth[zone] = 0;
        storeIntProperty (("zoneWidth" + juce::String (zone)).toRawUTF8(), 0);
    }
    else
    {
        owner.focusWidth = 0;
        storeIntProperty ("focusWidth", 0);
    }

    owner.clearHint();
    owner.resized();
}

MainComponent::PageCropper::PageCropper (MainComponent& ownerIn)
    : owner (ownerIn)
{
    setOpaque (true);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    setRepaintsOnMouseActivity (true);
}

void MainComponent::PageCropper::mouseEnter (const juce::MouseEvent&)
{
    owner.showHint (owner.pageCrop <= 0
                        ? "Drag down to hide the top of the page. Double-click to show it again."
                        : "Hiding " + juce::String (owner.pageCrop) + "px. Drag to adjust, or double-click to show the page.");
}

void MainComponent::PageCropper::mouseExit (const juce::MouseEvent&)
{
    owner.clearHint();
}

void MainComponent::PageCropper::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    // Hidden at rest so each section's own border is the only line between
    // sections. The cursor still shows it can be dragged, and the line appears while dragging.
    if (! isMouseButtonDown())
        return;

    g.setColour (juce::Colour (0xff9197a1));
    const float y = std::floor ((float) getHeight() * 0.5f);
    g.fillRect (0.0f, y, (float) getWidth(), 1.0f);
}

void MainComponent::PageCropper::mouseDown (const juce::MouseEvent&)
{
    anchorCrop = owner.pageCrop;
    moved = false;
}

void MainComponent::PageCropper::mouseDrag (const juce::MouseEvent& event)
{
    const int next = juce::jlimit (0, owner.maxPageCrop(), anchorCrop + event.getDistanceFromDragStartY());

    if (next == owner.pageCrop)
        return;

    moved = true;
    owner.setPageCropFromDrag (next);
}

void MainComponent::PageCropper::mouseUp (const juce::MouseEvent&)
{
    if (! moved)
        return;

    owner.applyPageCrop();
    owner.commitPageCrop();
}

void MainComponent::PageCropper::mouseDoubleClick (const juce::MouseEvent&)
{
    moved = false;
    owner.setPageCropFromDrag (0);
    owner.applyPageCrop();
    owner.commitPageCrop();
}

void MainComponent::TapButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    // Armed tap keeps the bright label. The plate itself is raised again
    // once the click is over, so it does not stay pushed in.
    paintShadedFace (g, getLocalBounds(), highlighted, down);
    getLookAndFeel().drawButtonText (g, *this, highlighted, down);
}

void MainComponent::IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    if (fittedNormal != nullptr)
    {
        auto* image = (highlighted || down) && fittedOver != nullptr ? fittedOver.get() : fittedNormal.get();
        const int inset = getWidth() < 28 ? 2 : getWidth() > 34 ? 1 : 3;
        image->drawWithin (g, getLocalBounds().reduced (inset).toFloat(),
                           juce::RectanglePlacement::centred, 1.0f);
        return;
    }

    if (! plate)
    {
        juce::DrawableButton::paintButton (g, highlighted, down);
        return;
    }

    paintShadedFace (g, getLocalBounds(), highlighted, down || getToggleState());
}
