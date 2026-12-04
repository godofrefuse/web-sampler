#include "MainShared.h"

// MainComponent: The menu bar.

juce::StringArray MainComponent::getMenuBarNames()
{
    return { "File", "Edit", "Options", "Help" };
}

juce::PopupMenu MainComponent::getMenuForIndex (int topLevelMenuIndex, const juce::String&)
{
    juce::PopupMenu menu;

    if (topLevelMenuIndex == 0)
    {
        const auto filesBusy = choosingFolder || choosingImport || choosingWork || workBusy;
        menu.addItem (1, "Open...", ! filesBusy);
        menu.addItem (2, "Save", ! filesBusy);
        menu.addItem (3, "Save As...", ! filesBusy);
        menu.addSeparator();
        menu.addItem (4, "Import...", ! filesBusy);
        {
            const int picked = activeRow();
            auto singleReady = false;

            if (picked >= 0 && picked < (int) clips.size())
            {
                const auto& clip = clips[(size_t) picked];
                singleReady = clip.audio != nullptr && clip.status != "saving";
            }

            const bool more = ! clips.empty() || drumRack.hasPadAudio() || drumRack.hasSequence()
                               || keyboard.hasRollNotes() || arrangeTrackHasAudio (-1);
            menu.addSubMenu ("Export", makeExportMenu (singleReady), more, nullptr, false, 0);
        }
    }
    else if (topLevelMenuIndex == 1)
    {
        juce::PopupMenu::Item undo;
        undo.itemID = 1;
        undo.text = "Undo";
        undo.isEnabled = ! undoStack.empty();
        undo.shortcutKeyDescription = hotkeyLabel (hkUndo);
        menu.addItem (undo);

        juce::PopupMenu::Item redo;
        redo.itemID = 2;
        redo.text = "Redo";
        redo.isEnabled = ! redoStack.empty();
        redo.shortcutKeyDescription = hotkeyLabel (hkRedo);
        menu.addItem (redo);

        const int row = activeRow();
        juce::PopupMenu::Item rename;
        rename.itemID = 3;
        rename.text = "Rename";
        rename.isEnabled = row >= 0 && row < (int) clips.size();
       #if JUCE_MAC
        rename.shortcutKeyDescription = "Cmd + R";
       #else
        rename.shortcutKeyDescription = "Ctrl + R";
       #endif
        menu.addItem (rename);
        menu.addSeparator();
        addHideItems (menu);
        menu.addItem (8, "Modular mode", true, modularMode);
        menu.addItem (7, "Tooltips", true, tooltipsOn);
        menu.addSeparator();
        menu.addItem (9, "All effects off");
        menu.addSeparator();
        menu.addItem (4, "Reset view");
    }
    else if (topLevelMenuIndex == 2)
    {
        menu.addItem (1, "Audio settings", ! inputRecording && ! arrangeRecording);
        menu.addItem (2, "Hotkeys");
        menu.addItem (3, "MIDI");
        menu.addItem (4, "Colors");
        menu.addItem (6, "AI control (MCP)...", true, aiControlOn());

        const auto start = startPageUrl();
        const auto here = address.getText().trim();
        const bool web = here.startsWithIgnoreCase ("http://") || here.startsWithIgnoreCase ("https://");
        juce::PopupMenu startMenu;
        startMenu.addItem (10, "Use This Page at Startup", web && here != start);
        startMenu.addItem (11, "Reset to Freesound", true, start == juce::String (defaultSiteUrl));
        startMenu.addSeparator();
        startMenu.addItem (12, "Opens: " + juce::URL (start).getDomain(), false);
        // Options > Browser > Start Page.
        juce::PopupMenu browserMenu;
        browserMenu.addSubMenu ("Start Page", startMenu);
        menu.addSubMenu ("Browser", browserMenu);
    }
    else if (topLevelMenuIndex == 3)
    {
        menu.addItem (2, "Report a bug");
        menu.addItem (5, "Logs");
        menu.addItem (3, "About");
        menu.addItem (4, "Check for updates", ! updateBusy);
    }

    return menu;
}

void MainComponent::menuItemSelected (int menuItemID, int topLevelMenuIndex)
{
    if (topLevelMenuIndex == 0)
    {
        if (handleExportCommand (menuItemID))
            return;

        if (menuItemID == 1)
            openWork();
        else if (menuItemID == 2)
            saveWork();
        else if (menuItemID == 3)
            saveWorkAs();
        else if (menuItemID == 4)
            importAudio();
        else if (menuItemID == 46)
        {
            const int picked = activeRow();

            if (picked >= 0 && picked < (int) clips.size())
                saveClips ({ clips[(size_t) picked].id });
        }
        else if (menuItemID == 6 || menuItemID == 40)
            exportAll();
        else if (menuItemID == 41)
            exportDrumKit (DrumRack::ExportPart::pads);
        else if (menuItemID == 42)
            exportDrumKit (DrumRack::ExportPart::sequence);
        else if (menuItemID == 43)
            exportPianoRoll();
        else if (menuItemID == 44)
            exportSequenceMidi();
        else if (menuItemID == 45)
            exportRollMidi();
    }
    else if (topLevelMenuIndex == 1)
    {
        if (menuItemID == 1)
            undoClipEdit();
        else if (menuItemID == 2)
            redoClipEdit();
        else if (menuItemID == 3)
            quickRename();
        else if (menuItemID == 4)
            resetView();
        else if (menuItemID == 5)
            setBrowserHidden (! browserHidden);
        else if (handleHideCommand (menuItemID))
            return;
        else if (menuItemID == 7)
            setTooltips (! tooltipsOn);
        else if (menuItemID == 8)
            setModularMode (! modularMode);
        else if (menuItemID == 9)
            allEffectsOff();
    }
    else if (topLevelMenuIndex == 2)
    {
        if (menuItemID == 1)
            showAudioSettings();
        else if (menuItemID == 2)
            showHotkeys();
        else if (menuItemID == 3)
            showMidi();
        else if (menuItemID == 4)
            showColors();
        else if (menuItemID == 6)
            showAiControl();
        else if (menuItemID == 10)
            setStartPage (address.getText());
        else if (menuItemID == 11)
            setStartPage ({});
    }
    else if (topLevelMenuIndex == 3)
    {
        if (menuItemID == 2)
            reportBug();
        else if (menuItemID == 5)
            openLogs();
        else if (menuItemID == 3)
            showAbout();
        else if (menuItemID == 4)
            checkForUpdate (true);
    }
}
