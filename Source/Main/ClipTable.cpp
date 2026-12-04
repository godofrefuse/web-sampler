#include "MainShared.h"

// MainComponent: The clip list as a table: rows, cells, metadata, clicks, and preview.

namespace
{
// The column fields above are copied onto every clip, so they do not count.
// Update (page, address, channels), typed lines, and tags read from a file do.
bool hasClipMetadata (const Clip& clip)
{
    static const char* const copied[] = { "Type", "Length", "BPM", "Key", "Rate", "Bit" };

    for (const auto& tag : clip.fileTags)
    {
        if (tag.value.trim().isEmpty())
            continue;

        bool isCopied = false;

        for (const auto* label : copied)
            isCopied = isCopied || tag.label.equalsIgnoreCase (label);

        if (! isCopied)
            return true;
    }

    return false;
}

} // namespace

int MainComponent::getNumRows()
{
    return (int) clips.size();
}

void MainComponent::paintRowBackground (juce::Graphics& g, int row, int, int, bool selected)
{
    const bool moving = isDragAndDropActive()
                     && clipDragId.isNotEmpty()
                     && row >= 0
                     && row < (int) clips.size()
                     && (clips[(size_t) row].id == clipDragId
                         || (clipDragMovesSelection && selected));

    g.fillAll (moving ? juce::Colour (0xff2c3238)
                      : (selected ? juce::Colour (0xff1a1a1a)
                                  : (row % 2 == 0 ? juce::Colour (0xff0c0c0c)
                                                  : juce::Colour (0xff000000))));
}

void MainComponent::paintCell (juce::Graphics& g, int row, int columnId, int width, int height, bool selected)
{
    if (row < 0 || row >= (int) clips.size())
        return;

    const auto& clip = clips[(size_t) row];
    const bool renaming = renamingColumn > 0 && columnId == renamingColumn
                       && renamingId.isNotEmpty() && clip.id == renamingId;
    const auto ink = selected ? juce::Colour (0xffe7e9ea) : juce::Colour (0xffd4d6dc);
    int textX = 6;

    if (columnId == 1)
    {
        const auto marks = exportMarkText (clip);

        if (marks.isNotEmpty())
        {
            const auto markFont = exportMarkFont();
            const int markWidth = juce::GlyphArrangement::getStringWidthInt (markFont, marks);
            g.setColour (ink);
            g.setFont (markFont);
            g.drawText (marks, 6, 0, markWidth + 2, height, juce::Justification::centredLeft, false);
            textX = 6 + exportMarkAdvance (clip);
        }
    }

    if (renaming)
        return;

    const auto text = cellText (row, columnId);

    // The Quality column keeps the normal text colour.
    g.setColour (columnId != 11 && (text.containsIgnoreCase ("could") || text.containsIgnoreCase ("fail") || text.containsIgnoreCase ("error"))
                     ? juce::Colour (0xffef0101)
                     : ink);
    g.setFont (juce::FontOptions (13.5f));
    g.drawText (text, textX, 0, juce::jmax (0, width - textX - 4), height, juce::Justification::centredLeft, true);
}

juce::String MainComponent::cellText (int row, int columnId) const
{
    if (row < 0 || row >= (int) clips.size())
        return {};

    const auto& clip = clips[(size_t) row];

    switch (columnId)
    {
        case 7: return juce::String (row + 1);
        case 1: return clip.name;
        case 2: return clip.kind;
        case 3: return lengthFieldText (clip);
        case 6: return bpmText (clip.bpm);
        case 4: return rateFieldText (clip);
        case 5: return clip.key;
        case 8: return bitFieldText (clip);
        case 9: return hasClipMetadata (clip) ? "Yes" : "No";
        case 10: return clipDescription (clip);
        case 11: return clip.quality;
        default: return {};
    }
}

int MainComponent::getColumnAutoSizeWidth (int columnId)
{
    // The cell font and padding from paintCell, and room for the title.
    const juce::Font cellFont (juce::FontOptions (13.5f));
    const juce::Font titleFont (juce::FontOptions (14.0f, juce::Font::bold));
    int widest = juce::GlyphArrangement::getStringWidthInt (titleFont, table.getHeader().getColumnName (columnId)) + 16;

    for (int row = 0; row < (int) clips.size(); ++row)
    {
        int lead = 6;

        if (columnId == 1)
            lead += exportMarkAdvance (clips[(size_t) row]);

        widest = juce::jmax (widest, lead + juce::GlyphArrangement::getStringWidthInt (cellFont, cellText (row, columnId)) + 10);
    }

    // A long description or name stops at 600; the column's own limits still apply.
    return juce::jmin (widest, 600);
}

juce::String MainComponent::getCellTooltip (int row, int columnId)
{
    if (row < 0 || row >= (int) clips.size())
        return {};

    if (columnId == 9)
        return "Right-click, then Metadata. View reads the lines. Edit changes them. Update writes the captured reading.";

    if (columnId == 2 || columnId == 3 || columnId == 4 || columnId == 5 || columnId == 6 || columnId == 8)
        return "Double-click to edit. The value is kept in Metadata.";

    if (columnId == 10)
        return "Double-click to type a description. It is saved as the Description line in Metadata.";

    if (columnId == 11)
        return "What was grabbed: the format, the bitrate for MP3 and other lossy files, and the sample rate.";

    if (columnId == 1)
        return "Double-click to play. Right-click Rename, or Ctrl+R, changes the name.";

    return {};
}

void MainComponent::updateFoundMetadata (const std::vector<juce::String>& ids)
{
    juce::String reopenId;
    bool reopenEdit = true;

    if (metadataWindow != nullptr)
    {
        if (auto* panel = dynamic_cast<MetadataPanel*> (metadataWindow->getContentComponent()))
        {
            for (const auto& id : ids)
            {
                if (panel->clipId == id)
                {
                    reopenId = id;
                    reopenEdit = panel->isEditing();
                    discardMetadata();
                    break;
                }
            }
        }
    }

    auto touched = 0;
    auto changed = 0;
    juce::String changedName;

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index < 0)
            continue;

        auto& clip = clips[(size_t) index];

        if (clip.status == "capturing")
            continue;

        ++touched;
        const auto before = clip.fileTags;

        if (! applyingHistory)
        {
            if (historyArmed)
                commitClipHistory (clip);

            armClipHistory (clip);
        }

        // Type, length, tempo, key, rate, and bit already live on the clip.
        // Page, address, and channel count were kept with the sample too.
        syncFieldTags (clip);

        if (clip.pageTitle.isNotEmpty())
            upsertFieldTag (clip.fileTags, "Page", clip.pageTitle);

        if (clip.pageUrl.isNotEmpty())
            upsertFieldTag (clip.fileTags, "URL", clip.pageUrl);

        if (clip.channels > 0)
            upsertFieldTag (clip.fileTags, "Channels", juce::String (clip.channels));

        if (sameFileTags (before, clip.fileTags))
        {
            if (! applyingHistory && historyArmed && historyBefore.id == clip.id)
                historyArmed = false;

            continue;
        }

        ++changed;
        changedName = clip.name;

        if (! applyingHistory)
            commitClipHistory (clip);
    }

    if (changed > 0)
    {
        refresh();
        storeClipList();
    }

    if (reopenId.isNotEmpty())
        showMetadata (reopenId, reopenEdit);

    if (touched == 0)
        setStatus (ids.size() > 1 ? "Those samples are still being captured."
                                  : "That sample is still being captured.");
    else if (changed == 0)
        setStatus (touched == 1 ? "Metadata already has that reading."
                                : "Metadata already has those readings.");
    else if (changed == 1)
        setStatus ("Updated metadata for " + changedName + ".");
    else
        setStatus ("Updated metadata for " + juce::String (changed) + " clips.");
}

void MainComponent::showMetadata (const juce::String& id, bool edit)
{
    if (indexOf (id) < 0)
        return;

    if (metadataWindow != nullptr)
    {
        if (auto* panel = dynamic_cast<MetadataPanel*> (metadataWindow->getContentComponent()))
        {
            if (panel->clipId == id && panel->isEditing() == edit)
            {
                metadataWindow->toFront (true);
                return;
            }
        }

        closeMetadata (true);
    }

    const int row = indexOf (id);

    if (row < 0)
        return;

    auto& clip = clips[(size_t) row];
    const auto tagsBefore = clip.fileTags;
    syncFieldTags (clip);

    if (! sameFileTags (tagsBefore, clip.fileTags))
        storeClipList();

    auto shownTags = clip.fileTags;

    // Description is one of the usual lines while editing, even before it has text.
    if (edit)
    {
        bool hasDescription = false;
        int after = -1;
        static const char* const fieldLabels[] = { "Type", "Length", "BPM", "Key", "Rate", "Bit" };

        for (int index = 0; index < (int) shownTags.size(); ++index)
        {
            hasDescription = hasDescription || shownTags[(size_t) index].label.equalsIgnoreCase ("Description");

            for (const auto* label : fieldLabels)
                if (shownTags[(size_t) index].label.equalsIgnoreCase (label))
                    after = index;
        }

        if (! hasDescription && (int) shownTags.size() < 40)
            shownTags.insert (shownTags.begin() + (std::ptrdiff_t) (after + 1), FileTag { "Description", {} });
    }

    auto* panel = new MetadataPanel (clip.id, clip.name, shownTags, edit);
    metadataWindow = std::make_unique<MetadataWindow> (*this, panel, theme.get());
    metadataWindow->setVisible (true);

    if (edit)
        panel->focusFirst();
}

void MainComponent::closeMetadata (bool announce)
{
    if (metadataWindow == nullptr)
        return;

    storeIntProperty ("metadataWidth", metadataWindow->getWidth());
    storeIntProperty ("metadataHeight", metadataWindow->getHeight());

    juce::String id;
    std::vector<FileTag> edited;
    auto partial = false;

    if (auto* panel = dynamic_cast<MetadataPanel*> (metadataWindow->getContentComponent()))
    {
        if (! panel->isEditing())
        {
            metadataWindow->setLookAndFeel (nullptr);
            metadataWindow.reset();
            return;
        }

        id = panel->clipId;
        edited = panel->currentTags();
        partial = panel->hasPartialRow();
    }

    metadataWindow->setLookAndFeel (nullptr);
    metadataWindow.reset();

    const int index = indexOf (id);

    if (index < 0)
        return;

    auto& clip = clips[(size_t) index];

    if (sameFileTags (clip.fileTags, edited))
    {
        if (announce && partial)
            setStatus ("A metadata line needs both a name and a value.");

        return;
    }

    if (! applyingHistory && historyArmed)
        commitClipHistory (clip);

    if (! applyingHistory)
        armClipHistory (clip);

    const auto tagText = [&edited] (const char* label) -> juce::String
    {
        for (const auto& tag : edited)
            if (tag.label.equalsIgnoreCase (label))
                return tag.value.trim();

        return {};
    };
    const auto hasTag = [&edited] (const char* label)
    {
        for (const auto& tag : edited)
            if (tag.label.equalsIgnoreCase (label))
                return true;

        return false;
    };

    if (hasTag ("Type"))
    {
        const auto typed = tagText ("Type").substring (0, 32);

        if (typed != clip.kind)
        {
            clip.kind = typed;
            clip.kindEdited = typed.isNotEmpty();

            if (! clip.kindEdited && clip.kind != "LINK")
                clip.kind = kindFor (clip.loop, clip.seconds);
            else if (typed.equalsIgnoreCase ("loop"))
                clip.loop = true;
        }
    }

    if (hasTag ("Key"))
    {
        const auto typed = tagText ("Key").substring (0, 24);

        if (typed != clip.key)
        {
            clip.key = typed;
            clip.keyEdited = true;
        }
    }

    if (hasTag ("BPM"))
    {
        const auto typed = tagText ("BPM");
        double bpm = 0.0;

        if (typed.isEmpty())
        {
            clip.bpm = 0.0;
            clip.bpmEdited = true;
        }
        else if (parseBpmField (typed, bpm) && std::abs (bpm - clip.bpm) > 0.05)
        {
            clip.bpm = bpm;
            clip.bpmEdited = true;
        }
    }

    if (hasTag ("Length"))
    {
        const auto typed = tagText ("Length");
        double seconds = 0.0;

        if (typed != lengthFieldText (clip) && parseLengthField (typed, seconds)
            && clip.audio != nullptr && clip.sampleRate > 0.0)
        {
            clip.lengthText.clear();
            const int start = keptStart (clip);
            const int total = clip.audio->getNumSamples();
            const int end = juce::jlimit (start + 1, total, start + (int) std::llround (seconds * clip.sampleRate));
            clip.cropStart = start;
            clip.cropEnd = end;
            clip.seconds = (double) (end - start) / clip.sampleRate;

            if (! clip.kindEdited && clip.kind != "LINK")
                clip.kind = kindFor (clip.loop, clip.seconds);
        }
        else if (typed != lengthFieldText (clip))
        {
            clip.lengthText = typed.substring (0, 32);
        }
    }

    if (hasTag ("Rate"))
    {
        const auto typed = tagText ("Rate");
        double hz = 0.0;

        if (parseRateField (typed, hz) && clip.audio != nullptr && std::abs (hz - clip.sampleRate) >= 1.0)
        {
            if (playingRow == index)
                stopPreview();

            if (auto rendered = renderBeat (*clip.audio, clip.sampleRate, hz))
            {
                const double scale = hz / clip.sampleRate;
                const int total = rendered->getNumSamples();
                clip.cropStart = juce::jlimit (0, juce::jmax (0, total - 1), (int) std::llround (clip.cropStart * scale));
                clip.cropEnd = juce::jlimit (clip.cropStart + 1, total, (int) std::llround (clip.cropEnd * scale));
                clip.audio = std::move (rendered);
                clip.sampleRate = hz;
                clip.seconds = (double) (clip.cropEnd - clip.cropStart) / hz;
                clip.rateText.clear();
                clip.overviewPeaks.clear();
                clip.sessionDirty = true;

                if (! clip.kindEdited && clip.kind != "LINK")
                    clip.kind = kindFor (clip.loop, clip.seconds);
            }
        }
        else if (! parseRateField (typed, hz) && typed != rateFieldText (clip))
        {
            clip.rateText = typed.substring (0, 32);
        }
    }

    if (hasTag ("Bit"))
    {
        const auto typed = tagText ("Bit");
        int depth = 0;
        auto isFloat = false;

        if (parseBitField (typed, depth, isFloat))
        {
            clip.bitDepth = depth;
            clip.bitFloat = isFloat;
            clip.bitText.clear();
        }
        else if (typed != bitFieldText (clip))
        {
            clip.bitText = typed.substring (0, 32);
        }
    }

    clip.fileTags = std::move (edited);
    syncFieldTags (clip);

    if (! applyingHistory)
        commitClipHistory (clip);

    if (announce)
    {
        refresh();
        updateWaveform();
        setStatus (! hasClipMetadata (clip) ? "Cleared metadata for " + clip.name
                                         : "Saved metadata for " + clip.name);
    }

    storeClipList();
}

void MainComponent::discardMetadata()
{
    if (metadataWindow == nullptr)
        return;

    metadataWindow->setLookAndFeel (nullptr);
    metadataWindow.reset();
}

void MainComponent::cellClicked (int row, int columnId, const juce::MouseEvent& event)
{
    juce::ignoreUnused (columnId);

    if (row < 0 || row >= (int) clips.size())
        return;

    if (wavePad >= 0)
    {
        wavePad = -1;
        drumRack.refreshEdit();
        updateWaveform();
        refreshClipVolume();
        refreshFollowingEffects();
    }

    if (! event.mods.isPopupMenu())
        return;

    if (! table.isRowSelected (row))
        table.selectRow (row);

    auto ids = selectedClipIds();

    if (ids.empty())
        ids.push_back (clips[(size_t) row].id);

    const auto clickedId = clips[(size_t) row].id;
    const auto& clicked = clips[(size_t) row];
    const bool clickedReady = clicked.audio != nullptr && clicked.status != "saving";
    const bool many = ids.size() > 1;
    auto canAnalyze = false;

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index < 0)
            continue;

        const auto& clip = clips[(size_t) index];

        if (clip.audio != nullptr && clip.audio->getNumSamples() > 0 && clip.sampleRate > 0.0)
            canAnalyze = true;
    }

    auto canSaveAll = false;

    for (const auto& clip : clips)
        if (clip.audio != nullptr && clip.status != "saving")
            canSaveAll = true;

    auto allNormalize = ! ids.empty();
    auto allMono = ! ids.empty();
    auto allSpread = ! ids.empty();
    auto canCrop = false;
    auto sharedDither = 0;
    auto ditherKnown = ! ids.empty();

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index < 0)
        {
            allNormalize = false;
            allMono = false;
            allSpread = false;
            ditherKnown = false;
            continue;
        }

        const auto& clip = clips[(size_t) index];

        if (! clip.normalize)
            allNormalize = false;

        if (! clip.mono)
            allMono = false;

        if (! clip.spread)
            allSpread = false;

        if ((cropIsActive (clip) || editsPending (clip) || devicesPending (clip)) && clip.audio != nullptr
            && clip.status != "capturing" && clip.status != "saving")
            canCrop = true;

        if (ditherKnown && id == ids.front())
            sharedDither = clip.dither;
        else if (clip.dither != sharedDither)
            ditherKnown = false;
    }

    if (! ditherKnown)
        sharedDither = -1;

    const auto metadataId = clips[(size_t) row].id;
    juce::PopupMenu ditherMenu;
    ditherMenu.setLookAndFeel (theme.get());
    ditherMenu.addItem (20, "No dither", true, sharedDither == 0);
    ditherMenu.addItem (21, "Rectangular", true, sharedDither == 1);
    ditherMenu.addItem (22, "Triangular", true, sharedDither == 2);
    ditherMenu.addItem (23, "Noise shaped", true, sharedDither == 3);
    juce::PopupMenu menu;
    menu.setLookAndFeel (theme.get());
    menu.addItem (1, "Rename", ! many);
    juce::PopupMenu metadataMenu;
    metadataMenu.setLookAndFeel (theme.get());
    metadataMenu.addItem (31, "View");
    metadataMenu.addItem (9, "Edit");
    metadataMenu.addItem (30, many ? "Update " + juce::String ((int) ids.size()) + " clips" : "Update");
    menu.addSubMenu ("Metadata", metadataMenu, true);
    juce::PopupMenu convertMenu;
    convertMenu.setLookAndFeel (theme.get());
    convertMenu.addItem (10, "Mono", true, allMono);
    convertMenu.addItem (11, "Stereo", true, allSpread);
    menu.addItem (7, "Normalize", true, allNormalize);
    menu.addSubMenu ("Convert", convertMenu, true);
    menu.addSubMenu ("Dither", ditherMenu, true);
    menu.addItem (8, many ? "Analyze " + juce::String ((int) ids.size()) + " clips" : "Analyze", canAnalyze);
    menu.addItem (60, many ? "Crop " + juce::String ((int) ids.size()) + " clips" : "Crop clip", canCrop);
    menu.addItem (47, many ? "Reset " + juce::String ((int) ids.size()) + " samples" : "Reset sample");
    menu.addSeparator();
    menu.addSubMenu ("Export",
                     makeExportMenu (clickedReady),
                     clickedReady || drumRack.hasPadAudio() || drumRack.hasSequence() || keyboard.hasRollNotes(),
                     nullptr, false, 0);
    menu.addItem (50, "Import...", ! (choosingFolder || choosingImport || choosingWork || workBusy));
    {
        const auto& shown = clips[(size_t) row];
        const bool hasPage = shown.pageUrl.startsWithIgnoreCase ("http://") || shown.pageUrl.startsWithIgnoreCase ("https://");
        const bool hasFile = shown.savedFile.existsAsFile();
        juce::PopupMenu showMenu;
        showMenu.setLookAndFeel (theme.get());
        showMenu.addItem (70, "Browser", hasPage);
        showMenu.addItem (71, "Folder", hasFile);
        menu.addSubMenu ("Show in", showMenu, ! many && (hasPage || hasFile));
    }
    menu.addSeparator();
    menu.addItem (2, many ? "Remove " + juce::String ((int) ids.size()) + " clips" : "Remove");
    menu.addSeparator();
    menu.addItem (3, "Clear list");
    menu.addSeparator();
    addHideItems (menu);
    menu.addItem (12, "Reset view");
    menu.addItem (6, "Refresh list");
    menu.showMenuAsync (clipMenuOptions(),
                        [safe = juce::Component::SafePointer<MainComponent> (this), ids, clickedId, allNormalize, allMono, allSpread, metadataId] (int result)
                        {
                            if (safe == nullptr)
                                return;

                            if (safe->handleExportCommand (result) || safe->handleHideCommand (result))
                                return;

                            if (result == 50)
                            {
                                safe->importAudio();
                                return;
                            }

                            if (result == 1 && ! ids.empty())
                                safe->beginRename (ids.front());
                            else if (result == 31)
                                safe->showMetadata (metadataId, false);
                            else if (result == 9)
                                safe->showMetadata (metadataId, true);
                            else if (result == 30)
                                safe->updateFoundMetadata (ids);
                            else if (result == 10)
                                safe->setMono (ids, ! allMono);
                            else if (result == 11)
                                safe->setSpread (ids, ! allSpread);
                            else if (result == 7)
                                safe->setNormalize (ids, ! allNormalize);
                            else if (result >= 20 && result <= 23)
                                safe->setDither (ids, result - 20);
                            else if (result == 8)
                                safe->analyzeClips (ids);
                            else if (result == 60)
                                safe->cropClips (ids);
                            else if (result == 47)
                                safe->resetSampleEdits (ids);
                            else if (result == 70)
                                safe->showClipPage (metadataId);
                            else if (result == 71)
                                safe->showClipFile (metadataId);
                            else if (result == 46)
                                safe->saveClips ({ clickedId });
                            else if (result == 5 || result == 40)
                                safe->exportAll();
                            else if (result == 41)
                                safe->exportDrumKit (DrumRack::ExportPart::pads);
                            else if (result == 42)
                                safe->exportDrumKit (DrumRack::ExportPart::sequence);
                            else if (result == 43)
                                safe->exportPianoRoll();
                            else if (result == 44)
                                safe->exportSequenceMidi();
                            else if (result == 45)
                                safe->exportRollMidi();
                            else if (result == 2)
                                safe->removeClips (ids);
                            else if (result == 3)
                                safe->clearClips();
                            else if (result == 14)
                                safe->setBrowserHidden (! safe->browserHidden);
                            else if (result == 12)
                                safe->resetView();
                            else if (result == 6)
                                safe->refreshList();
                        });
}

juce::PopupMenu::Options MainComponent::clipMenuOptions()
{
    // Opened at the mouse, a long menu near the bottom of the screen flipped or ran
    // off it. Its bottom sits on the clip list's bottom edge instead, under the mouse.
    const auto mouse = juce::Desktop::getMousePosition();
    const auto list = table.getScreenBounds();
    const int bottom = list.getHeight() > 0 ? list.getBottom() : mouse.y;

    return juce::PopupMenu::Options()
        .withTargetScreenArea ({ mouse.x, bottom, 1, 1 })
        .withPreferredPopupDirection (juce::PopupMenu::Options::PopupDirection::upwards);
}

void MainComponent::backgroundClicked (const juce::MouseEvent& event)
{
    if (! event.mods.isPopupMenu())
        return;

    if (clips.empty())
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel (theme.get());
        addHideItems (menu);
        menu.addItem (12, "Reset view");
        menu.addItem (6, "Refresh list");
        menu.showMenuAsync (clipMenuOptions(),
                            [safe = juce::Component::SafePointer<MainComponent> (this)] (int result)
                            {
                                if (safe == nullptr || safe->handleHideCommand (result))
                                    return;

                                if (result == 14)
                                    safe->setBrowserHidden (! safe->browserHidden);
                                else if (result == 12)
                                    safe->resetView();
                                else if (result == 6)
                                    safe->refreshList();
                            });
        return;
    }

    auto canSaveAll = false;

    for (const auto& clip : clips)
        if (clip.audio != nullptr && clip.status != "saving")
            canSaveAll = true;

    const int picked = activeRow();
    auto singleReady = false;
    juce::String singleId;

    if (picked >= 0 && picked < (int) clips.size())
    {
        const auto& clip = clips[(size_t) picked];
        singleId = clip.id;
        singleReady = clip.audio != nullptr && clip.status != "saving";
    }

    juce::PopupMenu menu;
    menu.setLookAndFeel (theme.get());
    menu.addSubMenu ("Export", makeExportMenu (singleReady),
                     singleReady || canSaveAll || drumRack.hasPadAudio() || drumRack.hasSequence() || keyboard.hasRollNotes(),
                     nullptr, false, 0);
    menu.addItem (50, "Import...", ! (choosingFolder || choosingImport || choosingWork || workBusy));
    menu.addSeparator();
    menu.addItem (1, "Clear list");
    menu.addSeparator();
    addHideItems (menu);
    menu.addItem (12, "Reset view");
    menu.addItem (6, "Refresh list");
    menu.showMenuAsync (clipMenuOptions(),
                        [safe = juce::Component::SafePointer<MainComponent> (this), singleId] (int result)
                        {
                            if (safe == nullptr)
                                return;

                            if (safe->handleExportCommand (result) || safe->handleHideCommand (result))
                                return;

                            if (result == 50)
                            {
                                safe->importAudio();
                                return;
                            }

                            if (result == 14)
                                safe->setBrowserHidden (! safe->browserHidden);
                            else if (result == 46)
                                safe->saveClips ({ singleId });
                            else if (result == 5 || result == 40)
                                safe->exportAll();
                            else if (result == 41)
                                safe->exportDrumKit (DrumRack::ExportPart::pads);
                            else if (result == 42)
                                safe->exportDrumKit (DrumRack::ExportPart::sequence);
                            else if (result == 43)
                                safe->exportPianoRoll();
                            else if (result == 44)
                                safe->exportSequenceMidi();
                            else if (result == 45)
                                safe->exportRollMidi();
                            else if (result == 1)
                                safe->clearClips();
                            else if (result == 12)
                                safe->resetView();
                            else if (result == 6)
                                safe->refreshList();
                        });
}

void MainComponent::deleteKeyPressed (int)
{
    removeClips (selectedClipIds());
}

void MainComponent::stopPreview()
{
    pausedPlayback = false;
    playingRow = -1;
    playheadClock = false;
    playheadDraining = false;
    playheadWrapping = false;
    playheadShown = -1.0;
    playheadSpeed = 1.0;
    playingPitchRatio = 1.0;
    playheadReported = -1.0;
    playingOrigin = 0;
    playingLength = 0;

    if (! inputRecording && ! arrangeRecording)
        stopTimer();

    waveform.setPlayhead (-1.0f);
    transport.stop();
    setClipSource (nullptr, 0.0);
    readerSource.reset();
    updatePreviewButton();
    refresh();
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &deviceManager)
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            if (safe == nullptr || ! safe->alive)
                return;

            safe->refreshPlaybackDevices();
            safe->refreshInputDevices();
            safe->applyClipGain();
        });
        return;
    }

    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe == nullptr || ! safe->alive)
            return;

        if (safe->pausedPlayback)
        {
            safe->playheadClock = false;
            safe->playheadDraining = false;
            safe->playheadWrapping = false;

            if (safe->playingRow >= 0 && safe->playingRow < (int) safe->clips.size() && safe->playheadShown >= 0.0)
                safe->showPlayhead (safe->clips[(size_t) safe->playingRow], safe->playheadShown);

            return;
        }

        if (safe->playingRow < 0 || safe->transport.isPlaying())
            return;

        // The read finished. The last samples are still in the device, so the
        // timer keeps the line moving until they have been heard.
        safe->playheadDraining = true;

        if (! safe->isTimerRunning())
            safe->startTimerHz (60);

        safe->updatePreviewButton();
        safe->table.updateContent();
    });
}

void MainComponent::selectedRowsChanged (int lastRowSelected)
{
    // One clip at a time. Moving to another sample stops playback; Play starts it again.
    if (! selectionKeepsPlayback && playingRow >= 0 && lastRowSelected != playingRow
        && (transport.isPlaying() || pausedPlayback || playheadDraining || playheadClock))
    {
        stopPreview();
        setStatus ("Stopped");
    }

    if (! selectionKeepsPad)
        wavePad = -1;

    // Picking a clip shows that clip, even while the Sampler or the Looper is open.
    waveSampler = false;
    waveBeat = false;

    drumRack.refreshEdit();
    updatePreviewButton();
    updateWaveform();
    refreshClipVolume();
    refreshTuner();
    refreshSpectrum();
    refreshFollowingEffects();

    // A pad pick selects its clip without pulling the view down to the list.
    if (! selectionKeepsPad)
        revealClipRow (lastRowSelected);
}

void MainComponent::previewClicked()
{
    const int row = activeRow();

    if (row >= 0 && row < (int) clips.size() && clips[(size_t) row].status == "capturing")
    {
        stopCapture (clips[(size_t) row].id);
        setStatus ("Stopped");
        return;
    }

    if (playingRow >= 0 && transport.isPlaying() && playingRow == row)
    {
        stopPreview();
        setStatus ("Stopped");
        return;
    }

    previewRow (row);
}

void MainComponent::updatePreviewButton()
{
    const bool playing = playingRow >= 0 && transport.isPlaying() && ! pausedPlayback && ! inputRecording && ! recording;
    const bool take = (recording || inputRecording) && ! inputPaused;
    // A paused clip must not leave Pause lit while Record is running.
    // Pause lights for a held take, or for playback when nothing is recording.
    const bool paused = inputPaused || (pausedPlayback && ! inputRecording && ! recording);
    const auto idle = juce::Colour (0xff9197a1);
    const auto live = juce::Colour (0xffffffff);

    applyIcon (skipBackButton, "rewind.svg", true, idle);
    applyIcon (playButton, "play.svg", true, playing ? live : idle);
    applyIcon (pauseButton, "pause.svg", true, paused ? live : idle);
    applyIcon (stopButton, "square.svg", true, idle);
    updateRecordIcon();

    playButton.setToggleState (playing, juce::dontSendNotification);
    pauseButton.setToggleState (paused, juce::dontSendNotification);
    recordButton.setToggleState (take, juce::dontSendNotification);
}
