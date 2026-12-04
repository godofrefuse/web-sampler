#include "MainShared.h"
#include "FetchTools.h"

// MainComponent: Painting, drag and drop onto the window, the keyboard, and the window buttons.

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    if (topRow.getWidth() > 0)
    {
        g.setColour (juce::Colour (0xff22282a));
        g.fillRect (0, topRow.getBottom() - 1, getWidth(), 1);
    }
}

void MainComponent::paintOverChildren (juce::Graphics& g)
{
    if (fileDragActive)
    {
        g.setColour (juce::Colour (0xff8eb6d9));
        g.drawRect (getLocalArea (&table, table.getLocalBounds()).expanded (1), 2);
    }

    if (clipDropIndex < 0 || table.getRowHeight() <= 0 || ! table.isShowing())
        return;

    auto* rowView = table.getViewport();

    if (rowView == nullptr)
        return;

    const int rowH = table.getRowHeight();
    const int lineY = table.getHeaderHeight() + clipDropIndex * rowH - rowView->getViewPositionY();
    const auto rows = rowView->getBounds();

    if (lineY < rows.getY() || lineY > rows.getBottom())
        return;

    const auto rowsInMain = getLocalArea (&table, rows);
    const auto listInMain = getLocalArea (&listViewport, listViewport.getLocalBounds());
    const auto clip = rowsInMain.getIntersection (listInMain);

    if (clip.isEmpty())
        return;

    const int y = juce::jlimit (clip.getY(), clip.getBottom() - 1,
                                getLocalPoint (&table, juce::Point<int> (0, lineY)).y);

    g.saveState();
    g.reduceClipRegion (clip);
    g.setColour (juce::Colour (0xff6e7681));
    g.fillRect (clip.getX(), y, clip.getWidth(), 1);
    g.restoreState();
}

int MainComponent::clipInsertIndex (juce::Point<int> localInMain) const
{
    const auto pos = table.getLocalPoint (this, localInMain);

    if (! table.getLocalBounds().contains (pos) || pos.y < table.getHeaderHeight())
        return -1;

    auto* viewport = table.getViewport();
    const int scrolled = viewport != nullptr ? viewport->getViewPositionY() : 0;
    const int rowH = juce::jmax (1, table.getRowHeight());
    const int yInRows = pos.y - table.getHeaderHeight() + scrolled;
    const int row = yInRows / rowH;
    const int into = yInRows - row * rowH;
    const int index = row + (into > rowH / 2 ? 1 : 0);
    return juce::jlimit (0, (int) clips.size(), index);
}

void MainComponent::moveClips (const std::vector<juce::String>& ids, int insertBefore)
{
    if (ids.empty() || clips.empty() || insertBefore < 0 || insertBefore > (int) clips.size())
        return;

    juce::String playingId;

    if (playingRow >= 0 && playingRow < (int) clips.size())
        playingId = clips[(size_t) playingRow].id;

    std::vector<int> moving;

    for (int index = 0; index < (int) clips.size(); ++index)
        for (const auto& id : ids)
            if (clips[(size_t) index].id == id)
                moving.push_back (index);

    if (moving.empty())
        return;

    const bool block = (int) moving.size() == moving.back() - moving.front() + 1;

    if (block && insertBefore >= moving.front() && insertBefore <= moving.back() + 1)
        return;

    std::vector<char> stay ((size_t) clips.size(), 1);

    for (const int index : moving)
        stay[(size_t) index] = 0;

    std::vector<Clip> next;
    next.reserve (clips.size());

    auto takeMoving = [&]
    {
        for (const int index : moving)
            next.push_back (std::move (clips[(size_t) index]));
    };

    for (int index = 0; index <= (int) clips.size(); ++index)
    {
        if (index == insertBefore)
            takeMoving();

        if (index < (int) clips.size() && stay[(size_t) index])
            next.push_back (std::move (clips[(size_t) index]));
    }

    clips = std::move (next);
    playingRow = playingId.isNotEmpty() ? indexOf (playingId) : -1;
    storeClipList();
    refresh();
    selectionKeepsPlayback = true;
    auto first = true;

    for (int index = 0; index < (int) clips.size(); ++index)
    {
        for (const auto& id : ids)
        {
            if (clips[(size_t) index].id != id)
                continue;

            table.selectRow (index, true, first);
            first = false;

            if (index == indexOf (ids.front()))
                revealClipRow (index);
        }
    }

    selectionKeepsPlayback = false;
    setStatus (ids.size() == 1 ? "Moved the sample." : "Moved " + juce::String ((int) ids.size()) + " samples.");
}

bool MainComponent::isInterestedInDragSource (const juce::DragAndDropTarget::SourceDetails& details)
{
    // JUCE asks this before localPosition is in this component's coordinates.
    // Pads, the beat box, and the synth still win when the pointer is over them.
    return details.description.toString().startsWith ("clip:");
}

void MainComponent::itemDragEnter (const juce::DragAndDropTarget::SourceDetails& details)
{
    itemDragMove (details);
}

void MainComponent::itemDragMove (const juce::DragAndDropTarget::SourceDetails& details)
{
    auto scrolled = false;

    if (auto* viewport = table.getViewport())
    {
        const auto pos = table.getLocalPoint (this, details.localPosition);

        if (table.getLocalBounds().contains (pos) && pos.y >= table.getHeaderHeight())
        {
            const int margin = 20;
            int delta = 0;

            if (pos.y < table.getHeaderHeight() + margin)
                delta = -12;
            else if (pos.y > table.getHeight() - margin)
                delta = 12;

            if (delta != 0)
            {
                viewport->setViewPosition (viewport->getViewPositionX(),
                                           juce::jmax (0, viewport->getViewPositionY() + delta));
                scrolled = true;
            }
        }
    }

    const int next = clipInsertIndex (details.localPosition);

    if (next == clipDropIndex)
    {
        if (scrolled)
            repaint();

        return;
    }

    clipDropIndex = next;
    repaint();
    table.repaint();
}

void MainComponent::itemDragExit (const juce::DragAndDropTarget::SourceDetails&)
{
    if (clipDropIndex < 0)
        return;

    clipDropIndex = -1;
    repaint();
    table.repaint();
}

void MainComponent::itemDropped (const juce::DragAndDropTarget::SourceDetails& details)
{
    const int insert = clipInsertIndex (details.localPosition);
    clipDropIndex = -1;
    clipDragId.clear();
    clipDragMovesSelection = false;
    repaint();
    table.repaint();

    if (insert < 0)
        return;

    const auto dragged = details.description.toString().fromFirstOccurrenceOf ("clip:", false, false);
    std::vector<juce::String> ids;
    auto draggedIsSelected = false;

    for (int index = 0; index < (int) clips.size(); ++index)
    {
        if (! table.isRowSelected (index))
            continue;

        ids.push_back (clips[(size_t) index].id);

        if (clips[(size_t) index].id == dragged)
            draggedIsSelected = true;
    }

    if (! draggedIsSelected)
        ids = { dragged };

    moveClips (ids, insert);
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& path : files)
    {
        const juce::File file (path);

        if (file.isDirectory() || isImportableAudio (file) || isVideoFile (file))
            return true;
    }

    return false;
}

void MainComponent::fileDragEnter (const juce::StringArray&, int, int)
{
    if (fileDragActive)
        return;

    fileDragActive = true;
    repaint();
}

void MainComponent::fileDragExit (const juce::StringArray&)
{
    if (! fileDragActive)
        return;

    fileDragActive = false;
    repaint();
}

void MainComponent::filesDropped (const juce::StringArray& paths, int, int)
{
    fileDragActive = false;
    repaint();

    juce::Array<juce::File> files;

    juce::Array<juce::File> videos;

    const auto addFile = [&files, &videos] (const juce::File& candidate)
    {
        // A video's sound comes in; the file stays where it is.
        if (isVideoFile (candidate))
        {
            videos.addIfNotAlreadyThere (candidate);
            return;
        }

        if (! isImportableAudio (candidate))
            return;

        for (const auto& have : files)
            if (have == candidate)
                return;

        files.add (candidate);
    };

    for (const auto& path : paths)
    {
        const juce::File file (path);

        if (file.isDirectory())
        {
            // One level only. A folder of folders is not walked.
            auto inside = file.findChildFiles (juce::File::findFiles, false);

            struct NameOrder
            {
                static int compareElements (const juce::File& left, const juce::File& right)
                {
                    return left.getFileName().compareNatural (right.getFileName());
                }
            };

            NameOrder order;
            inside.sort (order);

            for (const auto& child : inside)
                addFile (child);
        }
        else
        {
            addFile (file);
        }
    }

    if (! videos.isEmpty())
        importVideoFiles (videos);

    if (files.isEmpty())
    {
        if (videos.isEmpty())
            setStatus ("Nothing to import");

        return;
    }

    importFiles (files);
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto alt = key.getModifiers().isAltDown();

    if (key == juce::KeyPress::escapeKey && midiMap != nullptr && midiMap->isMapMode())
    {
        setMapMode (false);
        return true;
    }

    // Shortcuts from Options > Hotkeys. While typing in a box only those with Ctrl (Cmd), Alt,
    // or an F key answer, so a plain letter still types.
    const bool textFocused = dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr;
    const auto pressed = [&] (int action)
    {
        return hotkeyMatches (action, key) && (! textFocused || hotkeyWhileTyping (action));
    };

    if (pressed (hkScreenshot))
    {
        takeScreenshot();
        return true;
    }

    if (pressed (hkBack))
    {
        goBack();
        return true;
    }

    if (pressed (hkForward))
    {
        goForward();
        return true;
    }

    if (pressed (hkFind))
    {
        showFind();
        return true;
    }

    if (! textFocused && hotkeyMatches (hkEffectsOff, key))
    {
        allEffectsOff();
        return true;
    }

    if (! textFocused && hotkeyMatches (hkRename, key))
    {
        quickRename();
        return true;
    }

    const bool copyKey = hotkeyMatches (hkCopy, key);
    const bool cutKey = hotkeyMatches (hkCut, key);
    const bool pasteKey = hotkeyMatches (hkPaste, key);
    const bool duplicateKey = hotkeyMatches (hkDuplicate, key);

    if (! textFocused && (copyKey || cutKey || pasteKey || duplicateKey))
    {
        const bool rollPick = rollOpen && keyboard.hasRollSelection();
        const bool stepPick = ! rollPick && seqOpen && drumRack.hasStepSelection();

        if (pasteKey)
        {
            if (gridClipOwner == 1 && rollOpen && keyboard.hasRollClipboard())
            {
                keyboard.pasteRollNotes();
                return true;
            }

            if (gridClipOwner == 2 && seqOpen && drumRack.hasStepClipboard())
            {
                drumRack.pasteSteps();
                return true;
            }

            if (rollOpen && keyboard.hasRollClipboard())
            {
                keyboard.pasteRollNotes();
                return true;
            }

            if (seqOpen && drumRack.hasStepClipboard())
            {
                drumRack.pasteSteps();
                return true;
            }

            setStatus ("Copy notes or steps before pasting.");
            return true;
        }

        if (rollPick)
        {
            bool did = false;

            if (copyKey)
                did = keyboard.copyRollSelection();
            else if (cutKey)
                did = keyboard.cutRollSelection();
            else if (duplicateKey)
                did = keyboard.duplicateRollSelection();

            if (did && (copyKey || cutKey))
                gridClipOwner = 1;

            return true;
        }

        if (stepPick)
        {
            bool did = false;

            if (copyKey)
                did = drumRack.copyStepSelection();
            else if (cutKey)
                did = drumRack.cutStepSelection();
            else if (duplicateKey)
                did = drumRack.duplicateStepSelection();

            if (did && (copyKey || cutKey))
                gridClipOwner = 2;

            return true;
        }

        if (duplicateKey)
        {
            duplicateClips (selectedClipIds());
            return true;
        }

        setStatus (rollOpen || seqOpen ? "Select notes or steps to copy."
                                       : hotkeyLabel (hkDuplicate) + " duplicates the selected clip.");
        return true;
    }

    if (! textFocused && hotkeyMatches (hkUndo, key))
    {
        undoClipEdit();
        return true;
    }

    if (! textFocused && hotkeyMatches (hkRedo, key))
    {
        redoClipEdit();
        return true;
    }

    // The tap key is quiet until Tap is lit, so an assigned letter still types elsewhere.
    if (! textFocused && tapEnabled && hotkeyMatches (hkTap, key))
    {
        tapTempo();
        return true;
    }

    if (! textFocused && hotkeyMatches (hkPen, key))
    {
        if (pencilKeyHeld)
            return true;

        pencilKeyHeld = true;
        togglePencil();
        return true;
    }

    if (findOpen && key.isKeyCode (juce::KeyPress::escapeKey))
    {
        hideFind();
        return true;
    }

    // Play (Space) plays or pauses the selected clip. While the sequencer is open it
    // plays or stops that pattern instead. A held key must not toggle again.
    if (! textFocused && hotkeyMatches (hkPlay, key))
    {
        if (spacePlayHeld)
            return true;

        if (seqOpen && ! recording && ! inputRecording)
        {
            spacePlayHeld = true;
            drumRack.setSequencePlaying (! drumRack.isSequencePlaying());
            return true;
        }

        const int row = activeRow();

        if (row >= 0 && row < (int) clips.size() && ! recording && ! inputRecording)
        {
            spacePlayHeld = true;
            const bool clipMoving = playingRow == row
                                 && ! pausedPlayback
                                 && (transport.isPlaying() || playheadClock || playheadDraining);

            if (clipMoving)
                pauseClicked();
            else
                playClicked();

            return true;
        }
    }

    return false;
}

bool MainComponent::keyStateChanged (bool isKeyDown)
{
    if (! isKeyDown && ! hotkeyHeld (hkPlay))
        spacePlayHeld = false;

    if (! isKeyDown && ! hotkeyHeld (hkPen))
        pencilKeyHeld = false;

    return false;
}

void MainComponent::togglePencil()
{
    // The roll and the sequencer share one pen; setting one sets the other.
    keyboard.setPencil (! (keyboard.isPencil() || drumRack.isPencil()));
}

bool MainComponent::FindField::keyPressed (const juce::KeyPress& key)
{
    if (isFindKey != nullptr && isFindKey (key))
    {
        selectAll();
        return true;
    }

    if (key.isKeyCode (juce::KeyPress::escapeKey))
    {
        if (onDismiss)
            onDismiss();

        return true;
    }

    if (key.isKeyCode (juce::KeyPress::returnKey))
    {
        if (key.getModifiers().isShiftDown())
        {
            if (onPrevious)
                onPrevious();
        }
        else if (onNext)
        {
            onNext();
        }

        return true;
    }

    return juce::TextEditor::keyPressed (key);
}

bool MainComponent::isWindowDragPoint (juce::Point<int> point) const
{
    if (! leftChrome.contains (point) && ! topRow.contains (point))
        return false;

    auto* hit = const_cast<MainComponent*> (this)->getComponentAt (point);

    if (hit == nullptr || hit == this)
        return true;

    if (hit != &menuBar)
        return false;

    // File and Help fill this bar. A click there opens the menu.
    // An empty pixel past the items still drags the window.
    const int localX = point.x - menuBar.getX();
    int used = 0;
    int index = 0;
    auto& bar = const_cast<juce::MenuBarComponent&> (menuBar);

    for (const auto& name : const_cast<MainComponent*> (this)->getMenuBarNames())
        used += getLookAndFeel().getMenuBarItemWidth (bar, index++, name);

    return localX >= used;
}

bool MainComponent::isWindowZoomed() const
{
   #if JUCE_WINDOWS
    if (auto* peer = getPeer())
        if (auto hwnd = static_cast<HWND> (peer->getNativeHandle()))
            return ::IsZoomed (hwnd) != FALSE;
   #endif

    return false;
}

void MainComponent::windowMinimise()
{
   #if JUCE_WINDOWS
    if (auto* peer = getPeer())
        if (auto hwnd = static_cast<HWND> (peer->getNativeHandle()))
            ::ShowWindow (hwnd, SW_MINIMIZE);
   #endif
}

void MainComponent::windowMaximise()
{
   #if JUCE_WINDOWS
    if (auto* peer = getPeer())
        if (auto hwnd = static_cast<HWND> (peer->getNativeHandle()))
            ::ShowWindow (hwnd, ::IsZoomed (hwnd) ? SW_RESTORE : SW_MAXIMIZE);
   #endif
}

void MainComponent::windowClose()
{
    juce::JUCEApplication::getInstance()->systemRequestedQuit();
}

void MainComponent::CaptionButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto colour = highlighted ? juce::Colours::white : juce::Colour (0xff9197a1);

    if (kind == Kind::close && highlighted)
        colour = juce::Colour (0xffef0101);

    if (down)
        colour = juce::Colours::white;

    g.setColour (colour);
    auto mark = getLocalBounds().toFloat().reduced (17.0f, 11.0f);
    const float thickness = 1.0f;

    if (kind == Kind::minimise)
    {
        g.fillRect (mark.getX(), mark.getCentreY(), mark.getWidth(), thickness);
        return;
    }

    if (kind == Kind::close)
    {
        g.drawLine (mark.getX(), mark.getY(), mark.getRight(), mark.getBottom(), thickness);
        g.drawLine (mark.getRight(), mark.getY(), mark.getX(), mark.getBottom(), thickness);
        return;
    }

    if (! owner.isWindowZoomed())
    {
        g.drawRect (mark, thickness);
        return;
    }

    auto front = mark.reduced (2.0f).translated (-2.0f, 2.0f);
    auto back = mark.reduced (2.0f).translated (2.0f, -2.0f);
    g.drawRect (back, thickness);
    g.setColour (juce::Colour (0xff000000));
    g.fillRect (front);
    g.setColour (colour);
    g.drawRect (front, thickness);
}
