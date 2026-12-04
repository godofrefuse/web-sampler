#include "MainShared.h"

// MainComponent: Mouse handling, hiding parts, scrolling, and the export menu.

void MainComponent::DeviceBackgroundClicks::mouseDown (const juce::MouseEvent& event)
{
    // A click outside the text box being typed in lets go of it, so its cursor does not stay,
    // unless what was clicked took the keyboard itself (its own handler has run by now).
    if (auto* typing = dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()))
        if (event.eventComponent != typing && ! typing->isParentOf (event.eventComponent))
            juce::Component::unfocusAllComponents();

    // The control's own handler runs first; if it opened a menu, leave it alone.
    if (! event.mods.isPopupMenu() || ! owner.isDeviceBackground (event.eventComponent)
        || juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0 || gridMenuJustOpened())
        return;

    owner.showHideMenu();
}

void MainComponent::showHideMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (theme.get());
    menu.addItem (16, "All effects off");
    menu.addSeparator();
    addHideItems (menu);
    menu.addItem (15, "Modular mode", true, modularMode);
    menu.addSeparator();
    menu.addItem (12, "Reset view");
    menu.showMenuAsync (juce::PopupMenu::Options(),
                        [safe = juce::Component::SafePointer<MainComponent> (this)] (int result)
                        {
                            if (safe == nullptr)
                                return;

                            if (safe->handleHideCommand (result))
                                return;

                            if (result == 14)
                                safe->setBrowserHidden (! safe->browserHidden);
                            else if (result == 15)
                                safe->setModularMode (! safe->modularMode);
                            else if (result == 16)
                                safe->allEffectsOff();
                            else if (result == 12)
                                safe->resetView();
                        });
}

// Every effect off, so nothing colours the sound: each device as its own Off button would turn
// it off for what it is set to (EQ, Dynamics, Chain, FX, Color, Glitch, Vocoder, MIDI, Arp,
// Filter, Auto-Tune), every mixer channel's effects and Arp, and every clip's Arp. Settings stay
// for On. The instruments keep playing; effects kept on a clip are cleared from the clip's menu.
void MainComponent::allEffectsOff()
{
    eqPanel.switchOff();
    dynamicsPanel.switchOff();
    chainPanel.switchOff();
    fxPanel.switchOff();
    drivePanel.switchOff();
    glitchPanel.switchOff();
    vocoderPanel.switchOff();
    arpPanel.switchOff();
    midiTools.switchOff();
    filterPanel.switchOff();
    autoTunePanel.switchOff();

    for (int channel = 0; channel < effectBusCount; ++channel)
        busEffectsOff (channel);

    for (auto& entry : clipArps)
        entry.settings.on = false;

    storeClipArps();
    publishArp (true);

    for (int which = 0; which < routeCount; ++which)
        refreshRoutedPanel (which);

    setStatus ("All effects off: every device, mixer channel, and Arp. Each keeps its settings for On.");
}

void MainComponent::showWaveMenu()
{
    const int row = activeRow();
    const bool clipShown = ! waveSampler && ! waveBeat && wavePad < 0 && row >= 0 && row < (int) clips.size()
                           && clips[(size_t) row].audio != nullptr && clips[(size_t) row].status != "capturing"
                           && clips[(size_t) row].status != "saving";
    const juce::String id = clipShown ? clips[(size_t) row].id : juce::String();

    juce::PopupMenu menu;
    menu.setLookAndFeel (theme.get());
    menu.addItem (90, "Export clip", clipShown);
    menu.addItem (91, "Bounce to clip", clipShown);
    menu.addSeparator();
    menu.addItem (16, "All effects off");
    menu.addSeparator();
    addHideItems (menu);
    menu.addItem (15, "Modular mode", true, modularMode);
    menu.addSeparator();
    menu.addItem (12, "Reset view");
    menu.showMenuAsync (juce::PopupMenu::Options(),
                        [safe = juce::Component::SafePointer<MainComponent> (this), id] (int result)
                        {
                            if (safe == nullptr)
                                return;

                            if (safe->handleHideCommand (result))
                                return;

                            if (result == 90)
                                safe->saveClips ({ id });
                            else if (result == 91)
                                safe->bounceClip (id);
                            else if (result == 16)
                                safe->allEffectsOff();
                            else if (result == 15)
                                safe->setModularMode (! safe->modularMode);
                            else if (result == 12)
                                safe->resetView();
                        });
}

void MainComponent::bounceClip (const juce::String& id)
{
    const int index = indexOf (id);

    if (index < 0)
        return;

    const auto name = clips[(size_t) index].name;
    duplicateClips ({ id });

    // The copy sits right under the clip; Crop then prints its edits and devices in.
    if (index + 1 >= (int) clips.size() || clips[(size_t) index + 1].id == id)
        return;

    const auto copyId = clips[(size_t) index + 1].id;
    cropClips ({ copyId });
    setStatus ("Bounced " + name + " to a new clip with its edits and devices in the sound.");
}

void MainComponent::setPartHidden (int part, bool hidden)
{
    bool* flag = part == hideWave ? &waveHidden : part == hideDevices ? &devicesHidden
               : part == hideClips ? &clipsHidden : part == hideTransport ? &transportHidden
               : part == hideExport ? &exportHidden : part == hideTicks ? &ticksHidden : &ioHidden;
    const char* key = part == hideWave ? "waveHidden" : part == hideDevices ? "devicesHidden"
                    : part == hideClips ? "clipsHidden" : part == hideTransport ? "transportHidden"
                    : part == hideExport ? "exportHidden" : part == hideTicks ? "ticksHidden" : "ioHidden";
    const char* name = part == hideWave ? "Waveform" : part == hideDevices ? "Devices"
                     : part == hideClips ? "Clip area" : part == hideTransport ? "Playback controls"
                     : part == hideExport ? "Export settings" : part == hideTicks ? "Menu row icons" : "Inputs and outputs";

    if (*flag == hidden)
        return;

    *flag = hidden;
    storeFlag (key, hidden);
    setStatus (juce::String (name) + (hidden ? " hidden. Right-click the window or use Edit to show it again."
                                             : " shown."));
    resized();
}

void MainComponent::mouseDoubleClick (const juce::MouseEvent&)
{
}

void MainComponent::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    auto* target = event.eventComponent;

    if (target == nullptr || target == &listViewport || target == &clipYBar || target == &clipXBar)
        return;

    if (target->findParentComponentOfClass<juce::ComboBox>() != nullptr
        || target->findParentComponentOfClass<juce::TextEditor>() != nullptr)
        return;

    if (keyboard.rollPanel() != nullptr
        && (target == keyboard.rollPanel() || keyboard.rollPanel()->isParentOf (target)))
        return;

    if (target == &table || table.isParentOf (target))
        if (auto* own = table.getViewport(); own != nullptr && own->canScrollVertically())
            return;

    // Modular mode: the wheel scrolls the whole canvas, unless what is under it scrolls itself.
    if (modularMode && modularBar.isVisible() && ! event.mods.isCommandDown()
        && target->findParentComponentOfClass<juce::Slider>() == nullptr
        && dynamic_cast<juce::Slider*> (target) == nullptr)
    {
        const auto* ownList = table.getViewport();
        const bool inList = (target == &table || table.isParentOf (target)) && ownList != nullptr && ownList->canScrollVertically();
        bool inScrollingZone = false;

        for (auto* parent = target->getParentComponent(); parent != nullptr && parent != this; parent = parent->getParentComponent())
            if (auto* view = dynamic_cast<juce::Viewport*> (parent); view != nullptr && view != &listViewport && view->canScrollVertically())
                inScrollingZone = true;

        if (! inList && ! inScrollingZone)
        {
            scrollModular (-juce::roundToInt (wheel.deltaY * 14.0f * 16.0f));
            return;
        }
    }

    // With the browser hidden, the black margins either side of the work column
    // scroll it too, so the wheel works anywhere beside it.
    const bool inMargin = (target == this || target == &focusLeft || target == &focusRight) && browserHidden
                          && (event.getEventRelativeTo (this).position.x < (float) listViewport.getX()
                              || event.getEventRelativeTo (this).position.x > (float) listViewport.getRight());

    if (! inMargin && target != &listBody && ! listBody.isParentOf (target))
        return;

    if (! clipYBar.isVisible() && ! workXBar.isVisible())
        return;

    // Shift and the wheel, or a sideways wheel, move left and right when the work area is wider than the window.
    if (workXBar.isVisible() && (event.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY)))
    {
        const float across = (std::abs (wheel.deltaX) > 0.0f ? wheel.deltaX : wheel.deltaY) * 14.0f * 16.0f;
        listViewport.setViewPosition (listViewport.getViewPositionX() - juce::roundToInt (across), listViewport.getViewPositionY());
        syncWorkXBar();
        return;
    }

    if (! clipYBar.isVisible())
        return;

    const float distance = wheel.deltaY * 14.0f * 16.0f;
    const int step = juce::roundToInt (distance < 0.0f ? juce::jmin (distance, -1.0f)
                                                        : juce::jmax (distance, 1.0f));
    listViewport.setViewPosition (listViewport.getViewPositionX(), listViewport.getViewPositionY() - step);
    keepClipScrollHorizontal();
}

void MainComponent::syncWorkXBar()
{
    if (! workXBar.isVisible())
        return;

    const int total = listBody.getWidth();
    const int shown = listViewport.getViewWidth();
    workXBar.setRangeLimits (0.0, (double) total, juce::dontSendNotification);
    workXBar.setCurrentRange ((double) listViewport.getViewPositionX(), (double) shown, juce::dontSendNotification);
    workXBar.setSingleStepSize ((double) juce::jmax (16, shown / 10));
}

void MainComponent::scrollBarMoved (juce::ScrollBar* bar, double newRangeStart)
{
    if (clipBarSync || bar == nullptr || closing)
        return;

    if (bar == &modularBar)
    {
        scrollModular (juce::roundToInt (newRangeStart) - modularScrollY);
        return;
    }

    if (bar == &workXBar)
    {
        clipBarSync = true;
        listViewport.setViewPosition (juce::roundToInt (newRangeStart), listViewport.getViewPositionY());
        clipBarSync = false;
        return;
    }

    if (bar == &listViewport.getHorizontalScrollBar())
    {
        syncWorkXBar();
        return;
    }

    if (bar == &clipYBar)
    {
        clipBarSync = true;
        listViewport.setViewPosition (0, juce::roundToInt (newRangeStart));
        clipBarSync = false;
        keepClipScrollHorizontal();
        return;
    }

    if (bar == &listViewport.getVerticalScrollBar())
    {
        syncClipYBar();
        return;
    }

    auto* clipScroll = table.getViewport();

    if (clipScroll == nullptr)
        return;

    if (bar == &clipXBar)
    {
        clipBarSync = true;
        clipScroll->setViewPosition (juce::roundToInt (newRangeStart), clipScroll->getViewPositionY());
        clipBarSync = false;
        return;
    }

    if (bar != &clipScroll->getHorizontalScrollBar() || clipScroll->isHorizontalScrollBarShown())
        return;

    // The table's hidden bar can grow by a scrollbar's width at the bottom of
    // the list. The custom bar only travels across the real columns.
    const int visibleW = juce::jmax (1, clipScroll->getMaximumVisibleWidth());
    const int maxX = juce::jmax (0, table.getHeader().getTotalWidth() - visibleW);
    const int x = juce::jlimit (0, maxX, juce::roundToInt (bar->getCurrentRangeStart()));

    if ((maxX > 0) != clipXBar.isVisible())
    {
        clipBarSync = true;
        resized();
        clipBarSync = false;
        return;
    }

    clipBarSync = true;

    if (clipScroll->getViewPositionX() != x || clipScroll->getViewPositionY() != 0)
        clipScroll->setViewPosition (x, 0);

    clipXBar.setCurrentRange ((double) x, (double) visibleW, juce::dontSendNotification);
    clipBarSync = false;
}

void MainComponent::revealClipRow (int row)
{
    if (row < 0 || row >= getNumRows())
        return;

    if (inZone (sectionClips))
    {
        table.scrollToEnsureRowIsOnscreen (row);
        return;
    }

    const int top = table.getY() + table.getHeaderHeight() + row * table.getRowHeight();
    const int bottom = top + table.getRowHeight();
    const auto view = listViewport.getViewArea();

    if (top < view.getY())
        listViewport.setViewPosition (0, top);
    else if (bottom > view.getBottom())
        listViewport.setViewPosition (0, bottom - view.getHeight());

    keepClipScrollHorizontal();
}

void MainComponent::setTooltips (bool on)
{
    if (tooltipsOn == on)
        return;

    tooltipsOn = on;
    storeFlag ("tooltipsOn", on);

    if (! on)
        clearHint();

    noteInfoRow();
    resized();
}

bool MainComponent::infoRowWanted() const
{
    if (workShown || tooltipsOn)
        return true;

    return ! statusHint && statusMessage.isNotEmpty();
}

void MainComponent::noteInfoRow()
{
    // The info strip is always reserved, so a new message does not relayout.
    infoRowLive = infoRowWanted();
}

void MainComponent::keepClipScrollHorizontal()
{
    // The list scrolls inside its own window now, so moving the work area leaves it where it is.
    auto* clipScroll = table.getViewport();

    if (clipScroll == nullptr || clipScroll->isVerticalScrollBarShown() || clipScroll->isHorizontalScrollBarShown())
        return;

    const int visibleW = juce::jmax (1, clipScroll->getMaximumVisibleWidth());
    const int maxX = juce::jmax (0, table.getHeader().getTotalWidth() - visibleW);
    const int x = juce::jlimit (0, maxX, clipScroll->getViewPositionX());

    if (clipScroll->getViewPositionX() == x && clipScroll->getViewPositionY() == 0)
        return;

    clipBarSync = true;
    clipScroll->setViewPosition (x, 0);
    clipBarSync = false;

    if (clipXBar.isVisible())
    {
        clipBarSync = true;
        clipXBar.setCurrentRange ((double) x, (double) visibleW, juce::dontSendNotification);
        clipBarSync = false;
    }
}

void MainComponent::syncClipYBar()
{
    if (clipBarSync || ! clipYBar.isVisible())
        return;

    const int shown = juce::jmax (1, listViewport.getViewHeight());
    const int contentH = juce::jmax (shown, listBody.getHeight());
    const int y = juce::jlimit (0, juce::jmax (0, contentH - shown), listViewport.getViewPositionY());
    clipBarSync = true;
    clipYBar.setRangeLimits (0.0, (double) contentH, juce::dontSendNotification);
    clipYBar.setCurrentRange ((double) y, (double) shown, juce::dontSendNotification);
    clipYBar.setSingleStepSize ((double) juce::jmax (16, shown / 10));
    clipBarSync = false;
}

void MainComponent::setBrowserHidden (bool hidden)
{
    if (browserHidden == hidden)
        return;

    browserHidden = hidden;
    storeFlag ("browserHidden", hidden);
    setStatus (hidden ? "Browser hidden. Drag either side to resize the work area."
                      : "Browser shown.");
    resized();
}

void MainComponent::setLevelMeterHidden (bool hidden)
{
    if (meterHidden == hidden)
        return;

    meterHidden = hidden;
    storeFlag ("meterHidden", hidden);
    setStatus (hidden ? "Level meter hidden. Double-click or right-click the status line to show it."
                      : (meterVertical ? "Level meter on the right, under the wave."
                                       : "Level meter under the list."));
    resized();
}

void MainComponent::setLevelMeterVertical (bool vertical)
{
    if (meterVertical == vertical)
        return;

    meterVertical = vertical;
    storeFlag ("meterVertical", vertical);
    setStatus (vertical ? "Level meter on the right, under the wave."
                        : "Level meter under the list.");
    resized();
}

void MainComponent::LevelMeter::mouseDown (const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu() && onSide)
        onSide();
}

void MainComponent::LevelMeter::mouseDoubleClick (const juce::MouseEvent&)
{
    if (onHide)
        onHide();
}

void MainComponent::mouseDrag (const juce::MouseEvent& event)
{
    if (drumClipDrag && ! isDragAndDropActive())
        drumClipDrag = false;

    if (! isDragAndDropActive() && clipDragId.isNotEmpty())
    {
        clipDragId.clear();
        clipDragMovesSelection = false;
        clipDropIndex = -1;
        table.repaint();
    }

    if (drumClipDrag || isDragAndDropActive() || ! event.mods.isLeftButtonDown())
        return;

    if (event.eventComponent == nullptr || (event.eventComponent != &table && ! table.isParentOf (event.eventComponent)))
        return;

    if (event.getDistanceFromDragStart() < 8)
        return;

    const auto rel = event.getEventRelativeTo (&table);

    if (rel.getMouseDownY() < table.getHeaderHeight())
        return;

    const int row = table.getRowContainingPosition (rel.getMouseDownX(), rel.getMouseDownY());

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].audio == nullptr)
        return;

    drumClipDrag = true;
    clipDragId = clips[(size_t) row].id;
    clipDragMovesSelection = table.isRowSelected (row);
    juce::Image hint (juce::Image::ARGB, 120, 24, true);
    juce::Graphics g (hint);
    g.setColour (juce::Colour (0xff16181a));
    g.fillAll();
    const int selectedCount = juce::jmax (1, table.getNumSelectedRows());
    const auto label = selectedCount > 1 ? juce::String (selectedCount) + " samples"
                                         : clips[(size_t) row].name;
    g.setColour (juce::Colour (0xffe7e9ea));
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (label, hint.getBounds().reduced (6, 0), juce::Justification::centredLeft, true);
    startDragging ("clip:" + clips[(size_t) row].id, &table, juce::ScaledImage (hint), true);
    table.repaint();
}

void MainComponent::mouseUp (const juce::MouseEvent&)
{
    drumClipDrag = false;

    if (clipDragId.isEmpty())
        return;

    clipDragId.clear();
    clipDragMovesSelection = false;
    table.repaint();
}

void MainComponent::dragOperationStarted (const juce::DragAndDropTarget::SourceDetails&)
{
    dragScroll.tick = [this] { dragScrollTick(); };
    dragScroll.startTimerHz (60);
}

void MainComponent::dragScrollTick()
{
    if (! isDragAndDropActive())
    {
        dragScroll.stopTimer();
        return;
    }

    const auto mouse = listViewport.getMouseXYRelative();
    const int height = listViewport.getHeight();

    if (mouse.x < 0 || mouse.x > listViewport.getWidth() || height <= 0)
        return;

    // Faster the closer to the edge, and a little past it, so a quick drag up to
    // the tool buttons keeps going.
    constexpr int edge = 60;
    int step = 0;

    if (mouse.y < edge && mouse.y > -edge)
        step = -juce::jmax (2, (edge - mouse.y) / 3);
    else if (mouse.y > height - edge && mouse.y < height + edge)
        step = juce::jmax (2, (mouse.y - (height - edge)) / 3);

    if (step == 0)
        return;

    const int before = listViewport.getViewPositionY();
    listViewport.setViewPosition (0, before + step);

    if (listViewport.getViewPositionY() != before)
    {
        keepClipScrollHorizontal();
        syncClipYBar();
    }
}

void MainComponent::dragOperationEnded (const juce::DragAndDropTarget::SourceDetails&)
{
    dragScroll.stopTimer();

    const bool wasMoving = clipDragId.isNotEmpty() || clipDropIndex >= 0;
    clipDragId.clear();
    clipDragMovesSelection = false;
    clipDropIndex = -1;

    if (! wasMoving)
        return;

    repaint();
    table.repaint();
}

juce::PopupMenu MainComponent::makeExportMenu (bool singleReady)
{
    auto anyClip = false;

    for (const auto& clip : clips)
        if (clip.audio != nullptr && clip.status != "saving")
            anyClip = true;

    juce::PopupMenu menu;
    menu.setLookAndFeel (theme.get());
    menu.addItem (46, "Single clip", singleReady);
    menu.addItem (40, "Export All", anyClip);
    menu.addItem (41, "Drums", drumRack.hasPadAudio());
    menu.addItem (42, "Sequence", drumRack.hasSequence());
    menu.addItem (43, "Piano Roll", keyboard.hasRollNotes());
    juce::PopupMenu midiMenu;
    midiMenu.setLookAndFeel (theme.get());
    midiMenu.addItem (44, "Sequence", drumRack.hasSequence());
    midiMenu.addItem (45, "Piano Roll", keyboard.hasRollNotes());
    menu.addSubMenu ("MIDI", midiMenu, drumRack.hasSequence() || keyboard.hasRollNotes());
    return menu;
}

void MainComponent::exportDrumKit (DrumRack::ExportPart part)
{
    if (choosingDrum || choosingFolder || choosingImport || choosingWork)
        return;

    if (part == DrumRack::ExportPart::pads && ! drumRack.hasPadAudio())
    {
        setStatus ("The drum rack is empty.");
        return;
    }

    if (part == DrumRack::ExportPart::sequence && ! drumRack.hasSequence())
    {
        setStatus ("The sequence is empty.");
        return;
    }

    choosingDrum = true;
    const auto title = part == DrumRack::ExportPart::pads ? juce::String ("Export drums")
                                                          : juce::String ("Export sequence");
    chooser = std::make_shared<juce::FileChooser> (title, outputFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<MainComponent> (this), part] (const juce::FileChooser& dialog)
                          {
                              if (safe == nullptr)
                                  return;

                              safe->choosingDrum = false;
                              const auto folder = dialog.getResult();

                              if (folder == juce::File())
                                  return;

                              const auto result = safe->drumRack.exportKit (folder, (double) safe->metronomeBpm, part);

                              if (result.error.isNotEmpty())
                              {
                                  safe->setStatus (result.error);
                                  return;
                              }

                              if (part == DrumRack::ExportPart::sequence)
                                  safe->setStatus ("Exported the sequence to " + folder.getFullPathName() + ".");
                              else
                                  safe->setStatus ("Exported " + juce::String (result.pads) + " drum sounds to " + folder.getFullPathName() + ".");
                          });
}

void MainComponent::exportPianoRoll()
{
    if (choosingDrum || choosingFolder || choosingImport || choosingWork)
        return;

    if (! keyboard.hasRollNotes())
    {
        setStatus ("The piano roll is empty.");
        return;
    }

    choosingDrum = true;
    chooser = std::make_shared<juce::FileChooser> ("Export piano roll", outputFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& dialog)
                          {
                              if (safe == nullptr)
                                  return;

                              safe->choosingDrum = false;
                              const auto folder = dialog.getResult();

                              if (folder == juce::File())
                                  return;

                              if (! folder.createDirectory())
                              {
                                  safe->setStatus ("Could not create " + folder.getFullPathName());
                                  return;
                              }

                              juce::AudioBuffer<float> audio;
                              if (! safe->keyboard.bounceRoll (audio, 48000.0, (double) safe->metronomeBpm))
                              {
                                  if (! safe->keyboard.rollPlaysSampler() || ! safe->keyboard.hasRollNotes())
                                      safe->setStatus ("The piano roll is empty.");

                                  return;
                              }

                              const auto file = folder.getChildFile ("Piano Roll.wav");
                              juce::String error;

                              if (! writeWavFile (file, audio, 48000.0, 24, {}, error))
                              {
                                  safe->setStatus (error.isNotEmpty() ? error : "Could not write the piano roll.");
                                  return;
                              }

                              safe->setStatus ("Exported the piano roll to " + file.getFullPathName() + ".");
                          });
}

void MainComponent::exportSequenceMidi()
{
    if (choosingDrum || choosingFolder || choosingImport || choosingWork)
        return;

    if (! drumRack.hasSequence())
    {
        setStatus ("The sequence is empty.");
        return;
    }

    choosingDrum = true;
    chooser = std::make_shared<juce::FileChooser> ("Export sequence MIDI", outputFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& dialog)
                          {
                              if (safe == nullptr)
                                  return;

                              safe->choosingDrum = false;
                              const auto folder = dialog.getResult();

                              if (folder == juce::File())
                                  return;

                              const auto file = folder.getChildFile ("Sequence.mid");
                              juce::String error;

                              if (! safe->drumRack.exportSequenceMidi (file, (double) safe->metronomeBpm, safe->midiDrumBase.load(), error))
                              {
                                  safe->setStatus (error.isNotEmpty() ? error : "Could not write the sequence.");
                                  return;
                              }

                              safe->setStatus ("Exported the sequence to " + file.getFullPathName() + ".");
                          });
}

void MainComponent::exportRollMidi()
{
    if (choosingDrum || choosingFolder || choosingImport || choosingWork)
        return;

    if (! keyboard.hasRollNotes())
    {
        setStatus ("The piano roll is empty.");
        return;
    }

    choosingDrum = true;
    chooser = std::make_shared<juce::FileChooser> ("Export piano roll MIDI", outputFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& dialog)
                          {
                              if (safe == nullptr)
                                  return;

                              safe->choosingDrum = false;
                              const auto folder = dialog.getResult();

                              if (folder == juce::File())
                                  return;

                              const auto file = folder.getChildFile ("Piano Roll.mid");
                              juce::String error;

                              if (! safe->keyboard.exportRollMidi (file, (double) safe->metronomeBpm, error))
                              {
                                  safe->setStatus (error.isNotEmpty() ? error : "Could not write the piano roll.");
                                  return;
                              }

                              safe->setStatus ("Exported the piano roll to " + file.getFullPathName() + ".");
                          });
}

namespace
{
#if JUCE_WINDOWS
// The window as Windows draws it, the web page included (a snapshot of the components leaves
// the page out, since it is the system's own window). Empty if Windows will not draw it.
juce::Image windowPicture (HWND window)
{
    RECT box {};

    if (window == nullptr || ! GetWindowRect (window, &box))
        return {};

    const int width = box.right - box.left;
    const int height = box.bottom - box.top;

    if (width <= 0 || height <= 0)
        return {};

    juce::Image picture;
    HDC screen = GetDC (nullptr);
    HDC memory = CreateCompatibleDC (screen);
    HBITMAP bitmap = CreateCompatibleBitmap (screen, width, height);
    auto* previous = SelectObject (memory, bitmap);

    // 2 is PW_RENDERFULLCONTENT: it draws the page's GPU content too.
    if (PrintWindow (window, memory, 2))
    {
        BITMAPINFO info {};
        info.bmiHeader.biSize = sizeof (BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        std::vector<juce::uint8> pixels ((size_t) width * (size_t) height * 4);

        if (GetDIBits (memory, bitmap, 0, (UINT) height, pixels.data(), &info, DIB_RGB_COLORS) == height)
        {
            picture = juce::Image (juce::Image::RGB, width, height, false);
            juce::Image::BitmapData data (picture, juce::Image::BitmapData::writeOnly);

            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x)
                {
                    const auto* bgr = pixels.data() + ((size_t) y * (size_t) width + (size_t) x) * 4;
                    data.setPixelColour (x, y, juce::Colour (bgr[2], bgr[1], bgr[0]));
                }
        }
    }

    SelectObject (memory, previous);
    DeleteObject (bitmap);
    DeleteDC (memory);
    ReleaseDC (nullptr, screen);
    return picture;
}

// Puts the picture on the clipboard, for pasting into a chat or another app.
bool copyPicture (const juce::Image& picture)
{
    const int width = picture.getWidth();
    const int height = picture.getHeight();
    const size_t rowBytes = (size_t) width * 4;
    const size_t total = sizeof (BITMAPINFOHEADER) + rowBytes * (size_t) height;
    HGLOBAL memory = GlobalAlloc (GMEM_MOVEABLE, total);

    if (memory == nullptr)
        return false;

    auto* bytes = static_cast<juce::uint8*> (GlobalLock (memory));
    auto* header = reinterpret_cast<BITMAPINFOHEADER*> (bytes);
    *header = {};
    header->biSize = sizeof (BITMAPINFOHEADER);
    header->biWidth = width;
    header->biHeight = height;   // bottom-up, as CF_DIB is read
    header->biPlanes = 1;
    header->biBitCount = 32;
    header->biCompression = BI_RGB;
    auto* rows = bytes + sizeof (BITMAPINFOHEADER);
    const juce::Image::BitmapData data (picture, juce::Image::BitmapData::readOnly);

    for (int y = 0; y < height; ++y)
    {
        auto* row = rows + (size_t) (height - 1 - y) * rowBytes;

        for (int x = 0; x < width; ++x)
        {
            const auto colour = data.getPixelColour (x, y);
            row[x * 4] = colour.getBlue();
            row[x * 4 + 1] = colour.getGreen();
            row[x * 4 + 2] = colour.getRed();
            row[x * 4 + 3] = 255;
        }
    }

    GlobalUnlock (memory);

    if (! OpenClipboard (nullptr))
    {
        GlobalFree (memory);
        return false;
    }

    EmptyClipboard();
    const bool placed = SetClipboardData (CF_DIB, memory) != nullptr;
    CloseClipboard();

    if (! placed)
        GlobalFree (memory);

    return placed;
}
#endif
} // namespace

void MainComponent::takeScreenshot()
{
    juce::Image picture;
    bool copied = false;

   #if JUCE_WINDOWS
    if (auto* peer = getPeer())
        picture = windowPicture ((HWND) peer->getNativeHandle());
   #endif

    // Elsewhere, or if Windows would not draw it: the app's own parts (the page shows blank).
    if (! picture.isValid())
    {
        auto* top = getTopLevelComponent();
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (top->getScreenBounds());
        picture = top->createComponentSnapshot (top->getLocalBounds(), true, display != nullptr ? (float) display->scale : 1.0f);
    }

    if (! picture.isValid())
    {
        setStatus ("Could not take a screenshot.");
        return;
    }

    const auto folder = juce::File::getSpecialLocation (juce::File::userPicturesDirectory).getChildFile ("Web Sampler");
    folder.createDirectory();
    const auto file = folder.getNonexistentChildFile ("Screenshot " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"), ".png", false);
    bool saved = false;

    if (auto out = file.createOutputStream(); out != nullptr)
    {
        juce::PNGImageFormat png;
        saved = png.writeImageToStream (picture, *out);
    }

   #if JUCE_WINDOWS
    copied = copyPicture (picture);
   #endif

    if (! saved)
    {
        setStatus (copied ? "Screenshot copied to paste; it could not be saved in Pictures." : "Could not save the screenshot.");
        return;
    }

    setStatus ("Screenshot saved in " + folder.getFullPathName() + ": " + file.getFileName()
               + (copied ? ". It is copied too, to paste." : "."));
}

void MainComponent::slicesToDrums (std::shared_ptr<juce::AudioBuffer<float>> sample, double rate, const juce::String& name,
                                   const std::vector<int>& cuts, int end)
{
    if (sample == nullptr || cuts.empty() || rate < 1000.0)
        return;

    const int total = sample->getNumSamples();
    end = juce::jlimit (1, total, end);
    const int count = juce::jmin ((int) cuts.size(), DrumRack::padCount);
    const auto stem = name.upToLastOccurrenceOf (".", false, false).trim();
    const int fadeIn = juce::jmax (1, (int) std::lround (rate * 0.001));
    const int fadeOut = juce::jmax (1, (int) std::lround (rate * 0.004));

    // The kit is replaced: every pad cleared, then a slice on each, all one undo step.
    drumRack.beginEdit();
    drumRack.clearAllPads();

    for (int index = 0; index < count; ++index)
    {
        const int from = juce::jlimit (0, total - 1, cuts[(size_t) index]);
        const int to = juce::jlimit (from + 1, total, index + 1 < (int) cuts.size() ? cuts[(size_t) index + 1] : end);
        juce::AudioBuffer<float> slice (sample->getNumChannels(), to - from);

        for (int channel = 0; channel < slice.getNumChannels(); ++channel)
            slice.copyFrom (channel, 0, *sample, channel, from, to - from);

        // A short fade at each end, so a cut never clicks.
        const int length = slice.getNumSamples();
        slice.applyGainRamp (0, juce::jmin (fadeIn, length / 2), 0.0f, 1.0f);
        const int out = juce::jmin (fadeOut, length / 2);
        slice.applyGainRamp (length - out, out, 1.0f, 0.0f);
        drumRack.assignAudio (index, slice, rate, (stem.isNotEmpty() ? stem : juce::String ("Slice")) + " " + juce::String (index + 1));
    }

    drumRack.endEdit();

    if (! drumOpen)
    {
        drumOpen = true;
        refreshDrumButtons();
        resized();
    }

    setStatus (juce::String (count) + (count == 1 ? " slice is" : " slices are") + " on pads 1 to " + juce::String (count)
               + ((int) cuts.size() > count ? " (the first 16 of " + juce::String ((int) cuts.size()) + ")" : juce::String())
               + ". Undo puts the old pads back.");
}

