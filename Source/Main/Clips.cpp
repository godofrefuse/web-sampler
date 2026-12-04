#include "MainShared.h"

// MainComponent: Saving, removing, duplicating, cropping, and renaming clips.

namespace
{
juce::File sessionClipFolder()
{
    auto folder = appDataFolder().getChildFile ("session-clips");
    folder.createDirectory();
    return folder;
}

juce::String sessionStem (const juce::String& id)
{
    juce::String stem;

    for (int i = 0; i < id.length(); ++i)
    {
        const auto c = id[i];

        if (juce::CharacterFunctions::isLetterOrDigit (c) || c == '-' || c == '_')
            stem += c;
        else
            stem += '_';
    }

    if (stem.isEmpty())
        stem = "clip";

    if (stem.length() > 60)
        stem = stem.substring (0, 60);

    return stem + "-" + juce::String::toHexString (id.hashCode64());
}

juce::String fieldDraft (const Clip& clip, int columnId)
{
    switch (columnId)
    {
        case 10: return clipDescription (clip);
        case 1: return clip.name;
        case 2: return clip.kind;
        case 3: return lengthFieldText (clip);
        case 4: return rateFieldText (clip);
        case 5: return clip.key;
        case 6: return bpmText (clip.bpm);
        case 8: return bitFieldText (clip);
        default: return {};
    }
}

bool fxIsDefault (const Clip& clip)
{
    const auto plain = [] (bool on, float mix, float a, float b)
    {
        return ! on
            && std::abs (mix - 0.28f) < 0.0001f
            && std::abs (a - 0.55f) < 0.0001f
            && std::abs (b - 0.35f) < 0.0001f;
    };

    return clip.fxType == 0
        && clip.fxExtra.isEmpty()
        && plain (clip.fxReverbOn, clip.fxReverbMix, clip.fxReverbA, clip.fxReverbB)
        && plain (clip.fxDelayOn, clip.fxDelayMix, clip.fxDelayA, clip.fxDelayB)
        && plain (clip.fxChorusOn, clip.fxChorusMix, clip.fxChorusA, clip.fxChorusB);
}

bool toneToolsAreDefault (const Clip& clip)
{
    if (clip.eqPointShown != 0 || clip.limitOn || clip.driveOn || clip.color != ColorSettings())
        return false;

    EqPoint freshPoint[eqPointCount];
    defaultEqPoints (freshPoint);

    for (int index = 0; index < eqPointCount; ++index)
        if (clip.eqPointOn[index]
            || clip.eqPointType[index] != freshPoint[index].type
            || std::abs (clip.eqPointHz[index] - freshPoint[index].hz) > 0.05f
            || std::abs (clip.eqPointDb[index]) > 0.01f
            || std::abs (clip.eqPointQ[index] - freshPoint[index].q) > 0.001f
            || clip.eqPointSlope[index] != freshPoint[index].slope)
            return false;

    return std::abs (clip.limitThreshold + 3.0f) < 0.0001f
        && std::abs (clip.limitRelease - 80.0f) < 0.0001f
        && std::abs (clip.limitCeiling + 0.3f) < 0.0001f
        && std::abs (clip.limitGain) < 0.0001f
        && std::abs (clip.driveAmount - 0.35f) < 0.0001f
        && std::abs (clip.driveFilter - 0.75f) < 0.0001f
        && std::abs (clip.driveMix - 0.8f) < 0.0001f
        && clip.driveMode == 0
        && clip.driveWave == 0;
}

} // namespace

int MainComponent::activeRow() const
{
    const int last = table.getLastRowSelected();
    return last >= 0 ? last : table.getSelectedRow();
}

std::vector<juce::String> MainComponent::selectedClipIds() const
{
    std::vector<juce::String> ids;
    const auto rows = table.getSelectedRows();

    for (int i = 0; i < rows.size(); ++i)
    {
        const int row = rows[i];

        if (row >= 0 && row < (int) clips.size())
            ids.push_back (clips[(size_t) row].id);
    }

    return ids;
}

void MainComponent::saveClips (const std::vector<juce::String>& ids)
{
    if (ids.empty())
    {
        setStatus (clips.empty() ? "No clips to export" : "Select a clip to export");
        return;
    }

    std::vector<juce::String> ready;

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index < 0)
            continue;

        const auto& clip = clips[(size_t) index];

        if (clip.audio == nullptr || clip.status == "saving")
            continue;

        ready.push_back (id);
    }

    if (ready.empty())
    {
        if (ids.size() == 1)
        {
            const int index = indexOf (ids.front());

            if (index >= 0 && clips[(size_t) index].status == "saving")
                setStatus ("Already exporting " + clips[(size_t) index].name);
            else
                setStatus ("That clip is not ready to export yet");
        }
        else
        {
            setStatus ("Those clips are not ready to export yet");
        }

        return;
    }

    if (ready.size() == 1)
    {
        const int index = indexOf (ready.front());
        setStatus ("Exporting " + (index >= 0 ? clips[(size_t) index].name : juce::String ("clip")));
    }
    else
    {
        setStatus ("Exporting " + juce::String ((int) ready.size()) + " clips");
    }

    for (const auto& id : ready)
        saveById (id);
}

// Every ready clip goes out in the format picked now, even one exported before in another.
void MainComponent::exportAll()
{
    std::vector<juce::String> ids;

    for (const auto& clip : clips)
        if (clip.audio != nullptr && clip.status != "saving")
            ids.push_back (clip.id);

    if (ids.empty())
    {
        setStatus (clips.empty() ? "No clips to export" : "No clips are ready to export");
        return;
    }

    setStatus ("Exporting " + juce::String ((int) ids.size()) + ((int) ids.size() == 1 ? " clip" : " clips"));
    exportingAll = true;

    for (const auto& id : ids)
        saveById (id);

    updateWorkBar();
}

void MainComponent::removeClip (const juce::String& id)
{
    removeClips ({ id });
}

void MainComponent::duplicateClips (const std::vector<juce::String>& ids)
{
    if (ids.empty())
    {
        setStatus ("Select a clip to duplicate.");
        return;
    }

    flushClipHistory();
    cancelRename();

    juce::String playingId;

    if (playingRow >= 0 && playingRow < (int) clips.size())
        playingId = clips[(size_t) playingRow].id;

    std::vector<int> rows;

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index >= 0)
            rows.push_back (index);
    }

    std::sort (rows.begin(), rows.end());
    rows.erase (std::unique (rows.begin(), rows.end()), rows.end());

    auto nameTaken = [this] (const juce::String& candidate)
    {
        for (const auto& clip : clips)
            if (clip.name == candidate)
                return true;

        return false;
    };

    std::vector<juce::String> createdIds;
    int made = 0;

    for (int n = (int) rows.size() - 1; n >= 0; --n)
    {
        const int index = rows[(size_t) n];

        if (index < 0 || index >= (int) clips.size())
            continue;

        const auto& source = clips[(size_t) index];

        if (source.audio == nullptr || source.audio->getNumSamples() <= 0
            || source.status == "capturing" || source.status == "saving")
            continue;

        juce::String base = source.name.isNotEmpty() ? source.name : juce::String ("Clip");
        int number = 2;
        const int space = base.lastIndexOfChar (' ');

        if (space > 0)
        {
            const auto tail = base.substring (space + 1);

            if (tail.isNotEmpty() && tail.containsOnly ("0123456789"))
            {
                number = juce::jmax (2, tail.getIntValue() + 1);
                base = base.substring (0, space);
            }
        }

        juce::String copyName;

        for (int attempt = 0; attempt < 1000; ++attempt)
        {
            const auto candidate = base + " " + juce::String (number + attempt);

            if (! nameTaken (candidate))
            {
                copyName = candidate;
                break;
            }
        }

        if (copyName.isEmpty())
            copyName = base + " copy";

        const auto newId = "copy-" + juce::Uuid().toDashedString();
        Clip copy = source;
        copy.id = newId;
        copy.name = copyName;
        copy.nameEdited = true;
        copy.audio = std::make_shared<juce::AudioBuffer<float>> (*source.audio);
        copy.savedFile = juce::File();
        copy.sessionAudio = juce::File();
        copy.sessionDirty = true;
        copy.status.clear();
        copy.livePeaks.clear();
        copy.analysisToken = 0;
        copy.overviewPeaks = peaksFor (*copy.audio, 480);
        insertClip (index + 1, std::move (copy));
        createdIds.push_back (newId);
        ++made;
    }

    if (made == 0)
    {
        setStatus ("Select a clip to duplicate.");
        return;
    }

    if (playingId.isNotEmpty())
        playingRow = indexOf (playingId);

    refresh();
    selectionKeepsPlayback = true;
    table.deselectAllRows();
    auto lead = true;

    for (int n = (int) createdIds.size() - 1; n >= 0; --n)
    {
        const int row = indexOf (createdIds[(size_t) n]);

        if (row < 0)
            continue;

        table.selectRow (row, false, lead);
        lead = false;
    }

    selectionKeepsPlayback = false;
    storeClipList();

    if (made == 1)
    {
        const int row = createdIds.empty() ? -1 : indexOf (createdIds.front());
        const auto name = row >= 0 ? clips[(size_t) row].name : juce::String ("clip");
        setStatus ("Duplicated " + name + ".");
    }
    else
    {
        setStatus ("Duplicated " + juce::String (made) + " clips.");
    }
}

void MainComponent::cropClips (const std::vector<juce::String>& ids)
{
    if (ids.empty())
    {
        setStatus ("Select a clip to crop.");
        return;
    }

    flushClipHistory();
    int cropped = 0;
    juce::String lastName;
    int restartRow = -1;
    auto stopPaused = false;

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index < 0)
            continue;

        auto& clip = clips[(size_t) index];

        if (clip.audio == nullptr || clip.status == "capturing" || clip.status == "saving")
            continue;

        const bool edits = editsPending (clip);
        auto request = clipRequest (clip);
        const bool devices = request.eqBands || request.drive || request.color.active() || request.comp || request.limit || request.fx || request.glitch;

        if (! cropIsActive (clip) && ! edits && ! devices)
            continue;

        if (historyArmed && historyBefore.id != clip.id)
            commitClipHistory (clip);

        if (! historyArmed)
            armClipHistory (clip);

        // The loop's audio with Edit's changes (pitch, length, fades, volume, pan) and the
        // clip's devices (EQ, Drive, Dynamics, FX, Glitch) written in, the same render an
        // export makes. Those then go back to plain, since their changes are in the sound now.
        // Normalize, Mono, Stereo, and dither stay as settings on the clip.
        std::shared_ptr<juce::AudioBuffer<float>> shortened;

        if (devices)
        {
            request.normalize = false;
            request.mono = false;
            request.spread = false;
            request.arp = false;
            shortened = std::make_shared<juce::AudioBuffer<float>> (renderClipAudio (request));
        }
        else
        {
            shortened = edits ? request.audio : std::make_shared<juce::AudioBuffer<float>> (croppedAudio (clip));
        }

        if (shortened == nullptr || shortened->getNumSamples() <= 0)
            continue;

        const int samples = juce::jmax (1, shortened->getNumSamples());
        const int keptFadeIn = edits ? 0 : juce::jlimit (0, samples, clip.fadeIn);
        int keptFadeOut = edits ? 0 : juce::jlimit (0, samples, clip.fadeOut);

        if (keptFadeIn + keptFadeOut > samples)
            keptFadeOut = juce::jmax (0, samples - keptFadeIn);

        clip.audio = std::move (shortened);
        clip.cropStart = 0;
        clip.cropEnd = -1;
        clip.fadeIn = keptFadeIn;
        clip.fadeOut = keptFadeOut;

        if (edits)
        {
            clip.pitch = 0;
            clip.fine = 0.0f;
            clip.editLength = 1.0f;
            clip.editVolume = 1.0f;
            clip.editPan = 0.0f;
            clip.editWidth = 1.0f;
            clip.editAttack = clip.editDecay = clip.editRelease = 0.0f;
            clip.editSustain = 1.0f;
        }

        if (request.eqBands)
            for (auto& on : clip.eqPointOn)
                on = false;

        if (request.drive)
            clip.driveOn = false;

        // Color's parts are in the sound now too.
        if (request.color.active())
        {
            clip.color.ampOn = false;
            clip.color.tapeOn = false;
            clip.color.exciterOn = false;
        }

        if (request.comp)
            clip.compOn = false;

        if (request.limit)
            clip.limitOn = false;

        if (request.glitch)
            clip.glitchOn = false;

        if (request.fx)
        {
            auto fx = fxSettingsFromClip (clip);
            fx.reverb.on = false;
            fx.delay.on = false;
            fx.chorus.on = false;
            fx.harmony.on = false;
            applyFxSettings (clip, fx, clip.fxShown);
        }

        clip.channels = juce::jmax (1, clip.audio->getNumChannels());

        if (clip.sampleRate > 0.0)
            clip.seconds = (double) samples / clip.sampleRate;

        if (! clip.kindEdited && clip.kind != "LINK")
            clip.kind = kindFor (clip.loop, clip.seconds);

        clip.lengthText.clear();
        clip.overviewPeaks = peaksFor (*clip.audio, 480);
        clip.livePeaks.clear();
        clip.originalMp3.reset();
        clip.savedFile = juce::File();
        clip.sessionDirty = true;
        syncFieldTags (clip);
        commitClipHistory (clip);

        if (playingRow == index)
        {
            if (transport.isPlaying())
                restartRow = index;
            else
                stopPaused = true;
        }

        ++cropped;
        lastName = clip.name;
    }

    if (cropped == 0)
    {
        setStatus ("Nothing to crop: no loop set, no Edit changes, and no devices on.");
        return;
    }

    drumRack.refreshEdit();
    refreshEqPanel();
    refreshFxPanel();
    refreshGlitchPanel();
    refreshCompPanel();
    refreshLimitPanel();
    refreshDynamicsGate();
    refreshDrivePanel();

    if (stopPaused)
        stopPreview();

    refresh();
    storeClipList();

    if (restartRow >= 0)
        previewRow (restartRow);

    if (cropped == 1)
        setStatus ("Cropped " + lastName + ": the loop, Edit, and its devices are in the sound now. Undo brings it back.");
    else
        setStatus ("Cropped " + juce::String (cropped) + " clips: each loop, Edit, and the devices are in the sound now. Undo brings them back.");
}

bool MainComponent::editsPending (const Clip& clip) const
{
    return clipRetuned (clip) || clip.editLength < 0.999f || clip.fadeIn > 0 || clip.fadeOut > 0
        || clip.editAttack > 0.0005f || clip.editRelease > 0.0005f || clip.editSustain < 0.999f
        || clip.editVolume < 0.999f || std::abs (clip.editPan) >= 0.0005f || std::abs (clip.editWidth - 1.0f) >= 0.001f;
}

bool MainComponent::devicesPending (const Clip& clip) const
{
    const auto request = clipRequest (clip);
    return request.eqBands || request.drive || request.color.active() || request.comp || request.limit || request.fx || request.glitch;
}

void MainComponent::removeClips (const std::vector<juce::String>& ids)
{
    if (ids.empty())
        return;

    cancelRename();

    const auto listed = [&ids] (const juce::String& id)
    {
        for (const auto& item : ids)
            if (item == id)
                return true;

        return false;
    };

    if (listed (inputTakeId))
        cancelInputTake();

    if (metadataWindow != nullptr)
        if (auto* panel = dynamic_cast<MetadataPanel*> (metadataWindow->getContentComponent()))
            if (listed (panel->clipId))
                discardMetadata();

    juce::String playingId;

    if (playingRow >= 0 && playingRow < (int) clips.size())
        playingId = clips[(size_t) playingRow].id;

    if (playingId.isNotEmpty() && listed (playingId))
    {
        stopPreview();
        playingId.clear();
    }

    std::vector<Clip> kept;
    kept.reserve (clips.size());
    int removed = 0;

    for (auto& clip : clips)
    {
        if (listed (clip.id))
        {
            if (clip.sessionAudio.existsAsFile())
                clip.sessionAudio.deleteFile();

            incoming.erase (clip.id);
            ++removed;
        }
        else
        {
            kept.push_back (std::move (clip));
        }
    }

    if (removed == 0)
        return;

    clips = std::move (kept);
    selectionKeepsPlayback = true;
    table.deselectAllRows();
    selectionKeepsPlayback = false;

    if (playingId.isNotEmpty())
        playingRow = indexOf (playingId);

    refresh();
    updateWaveform();
    storeClipList();
    setStatus (removed == 1 ? "Removed from the list"
                            : "Removed " + juce::String (removed) + " clips from the list");
}

void MainComponent::clearClips()
{
    if (clips.empty())
        return;

    cancelRename();
    discardMetadata();

    if (arrangeRecording)
        finishArrangeRecord (false);

    if (outputLevel.isArrangePlaying())
        stopArrange();

    cancelInputTake();
    stopPreview();
    incoming.clear();

    for (const auto& clip : clips)
        if (clip.sessionAudio.existsAsFile())
            clip.sessionAudio.deleteFile();

    clips.clear();
    selectionKeepsPlayback = true;
    table.deselectAllRows();
    selectionKeepsPlayback = false;
    refresh();
    storeClipList();
    setStatus ("Cleared the list. Saved files are still in the folder.");
}

void MainComponent::cellDoubleClicked (int row, int columnId, const juce::MouseEvent&)
{
    if (columnId == 9)
    {
        if (row >= 0 && row < (int) clips.size())
            showMetadata (clips[(size_t) row].id);

        return;
    }

    if (columnId == 1)
    {
        if (row < 0 || row >= (int) clips.size())
            return;

        if (clips[(size_t) row].status == "capturing" || recording || inputRecording)
            return;

        if (! table.isRowSelected (row) || table.getNumSelectedRows() != 1)
            table.selectRow (row);

        previewRow (row);
        return;
    }

    if ((columnId == 2 || columnId == 3 || columnId == 4 || columnId == 5 || columnId == 6 || columnId == 8 || columnId == 10)
        && row >= 0 && row < (int) clips.size() && clips[(size_t) row].status != "capturing")
    {
        beginFieldEdit (clips[(size_t) row].id, columnId);
        return;
    }

    if (row >= 0 && row < (int) clips.size() && clips[(size_t) row].status == "capturing")
    {
        const auto id = clips[(size_t) row].id;
        stopCapture (id);

        if (! id.startsWith ("in-"))
            setStatus ("Stopped");

        return;
    }

}

bool MainComponent::storeClipList()
{
    auto* object = new juce::DynamicObject();
    juce::Array<juce::var> items;
    auto failed = false;

    for (auto& clip : clips)
    {
        if (clip.audio == nullptr || clip.audio->getNumSamples() <= 0 || clip.sampleRate <= 0.0)
            continue;

        if (clip.sessionAudio == juce::File())
            clip.sessionAudio = sessionClipFolder().getChildFile (sessionStem (clip.id) + ".wav");

        if (clip.sessionDirty || ! clip.sessionAudio.existsAsFile())
        {
            juce::String error;
            juce::StringPairArray metadata;

            if (clip.name.isNotEmpty())
                metadata.set ("title", clip.name);

            if (! writeWavFile (clip.sessionAudio, *clip.audio, clip.sampleRate, 32, metadata, error))
            {
                failed = true;
                continue;
            }

            clip.sessionDirty = false;
        }

        auto* item = new juce::DynamicObject();
        item->setProperty ("id", clip.id);
        item->setProperty ("name", clip.name);
        item->setProperty ("nameEdited", clip.nameEdited);
        item->setProperty ("normalize", clip.normalize);
        item->setProperty ("mono", clip.mono);
        item->setProperty ("spread", clip.spread);
        item->setProperty ("dither", clip.dither);
        item->setProperty ("eqLow", clip.eqLowHz);
        item->setProperty ("eqHigh", clip.eqHighHz);
        item->setProperty ("eqCurve", clip.eqCurve);
        item->setProperty ("eqOn", clip.eqOn);
        writeToneTools (*item, clip);
        writeClipFx (*item, clip);
        item->setProperty ("glitchKind", clip.glitchKind);
        item->setProperty ("glitchA", clip.glitchA);
        item->setProperty ("glitchB", clip.glitchB);
        item->setProperty ("glitchC", clip.glitchC);
        item->setProperty ("glitchStyle", clip.glitchStyle);
        item->setProperty ("glitchFilter", clip.glitchFilter);
        item->setProperty ("glitchTone", clip.glitchTone);
        item->setProperty ("glitchMix", clip.glitchMix);
        item->setProperty ("glitchSteps", clip.glitchSteps);
        item->setProperty ("glitchOn", clip.glitchOn);
        item->setProperty ("compOn", clip.compOn);
        item->setProperty ("compThreshold", clip.compThreshold);
        item->setProperty ("compRatio", clip.compRatio);
        item->setProperty ("compAttack", clip.compAttack);
        item->setProperty ("compRelease", clip.compRelease);
        item->setProperty ("compMakeup", clip.compMakeup);
        item->setProperty ("deEssOn", clip.deEssOn);
        item->setProperty ("deEssFreq", clip.deEssFreq);
        item->setProperty ("deEssThreshold", clip.deEssThreshold);
        item->setProperty ("deEssRange", clip.deEssRange);
        item->setProperty ("loop", clip.loop);
        item->setProperty ("fadeIn", clip.fadeIn);
        item->setProperty ("fadeOut", clip.fadeOut);
        item->setProperty ("pitch", clip.pitch);
        item->setProperty ("fine", (double) clip.fine);
        item->setProperty ("editVolume", clip.editVolume);
        item->setProperty ("editAttack", clip.editAttack);
        item->setProperty ("editDecay", clip.editDecay);
        item->setProperty ("editRelease", clip.editRelease);
        item->setProperty ("editSustain", clip.editSustain);
        item->setProperty ("editLength", clip.editLength);
        item->setProperty ("editLow", clip.editLow);
        item->setProperty ("editHigh", clip.editHigh);
        item->setProperty ("editPan", clip.editPan);
        item->setProperty ("editWidth", clip.editWidth);

        if (clip.editOff)
        {
            item->setProperty ("editOff", true);
            item->setProperty ("editStash", clip.editStash);
        }
        item->setProperty ("editReverse", clip.editReverse);
        item->setProperty ("kind", clip.kind);
        saveFieldEdits (*item, clip);
        item->setProperty ("pageUrl", clip.pageUrl);
        item->setProperty ("pageTitle", clip.pageTitle);
        item->setProperty ("description", clip.description);
        item->setProperty ("fileTags", fileTagsToVar (clip.fileTags));
        item->setProperty ("savedFile", clip.savedFile.getFullPathName());
        item->setProperty ("cropStart", clip.cropStart);
        item->setProperty ("cropEnd", clip.cropEnd);
        item->setProperty ("bpm", clip.bpm);
        item->setProperty ("key", clip.key);
        item->setProperty ("analysisDetailed", clip.analysisDetailed);
        item->setProperty ("bitDepth", clip.bitDepth);
        item->setProperty ("bitFloat", clip.bitFloat);
        item->setProperty ("session", clip.sessionAudio.getFileName());
        items.add (juce::var (item));
    }

    object->setProperty ("version", 2);
    object->setProperty ("clips", juce::var (items));
    const auto json = juce::JSON::toString (juce::var (object));
    const auto target = clipListFile();
    const auto temp = target.getSiblingFile ("clip-list.json.tmp");
    const auto finish = [this] (bool ok)
    {
        if (ok && acceptWorkAutosave && ! writingWorkSnapshot && ! closing)
            scheduleWorkAutosave();

        return ok;
    };

    if (! temp.replaceWithText (json))
        return finish (target.replaceWithText (json) && ! failed);

    if (target.existsAsFile())
        target.deleteFile();

    if (! temp.moveFileTo (target))
    {
        target.replaceWithText (json);
        temp.deleteFile();
    }

    return finish (! failed);
}

void MainComponent::loadSavedClips()
{
    const auto listFile = clipListFile();
    const auto parsed = juce::JSON::parse (listFile);
    auto* object = parsed.getDynamicObject();

    if (object == nullptr)
    {
        if (! listFile.existsAsFile() || listFile.getSize() == 0)
            storeClipList();

        return;
    }

    auto takeAudio = [this] (Clip& clip, const juce::File& source) -> bool
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (source));
        const int frameSamples = reader != nullptr && reader->getFormatName().containsIgnoreCase ("mp3")
                                     ? mp3FrameSamples (source)
                                     : 1152;
        const auto sampleCap = (juce::int64) 48000 * 60 * 60;
        auto audio = reader != nullptr ? readDecodedAudio (*reader, frameSamples, sampleCap) : nullptr;

        if (reader == nullptr || audio == nullptr || reader->sampleRate <= 0.0)
            return false;

        clip.sampleRate = reader->sampleRate;
        clip.channels = audio->getNumChannels();
        clip.audio = std::move (audio);
        return true;
    };

    if ((int) object->getProperty ("version") >= 2)
    {
        const auto storedClips = object->getProperty ("clips");

        if (! storedClips.isArray())
            return;

        for (const auto& item : *storedClips.getArray())
        {
            auto* stored = item.getDynamicObject();

            if (stored == nullptr)
                continue;

            const auto sessionName = juce::File (stored->getProperty ("session").toString()).getFileName();
            const auto savedFile = juce::File (stored->getProperty ("savedFile").toString());
            const auto sessionFile = sessionName.isNotEmpty()
                                          ? sessionClipFolder().getChildFile (sessionName)
                                          : juce::File();

            // Picture clips came from Photo mode, now on the backup/full-app branch. The pictures stay on disk.
            if (stored->hasProperty ("image"))
                continue;

            Clip clip;
            clip.id = stored->getProperty ("id").toString();

            if (clip.id.isEmpty())
                clip.id = "disk-" + juce::String::toHexString (sessionFile.getFullPathName().hashCode64());

            const bool gotSession = sessionFile.existsAsFile() && takeAudio (clip, sessionFile);

            if (! gotSession)
            {
                if (! savedFile.existsAsFile() || ! takeAudio (clip, savedFile))
                    continue;

                clip.sessionDirty = true;
            }
            else
            {
                clip.sessionAudio = sessionFile;
                clip.sessionDirty = false;
            }

            clip.name = stored->getProperty ("name").toString().trim();

            if (clip.name.isEmpty())
                clip.name = "clip";

            clip.nameEdited = propertyBool (*stored, "nameEdited");
            clip.normalize = propertyBool (*stored, "normalize");
            clip.mono = propertyBool (*stored, "mono");
            clip.spread = propertyBool (*stored, "spread");
            clip.dither = juce::jlimit (0, 3, (int) stored->getProperty ("dither"));
            clip.eqLowHz = (float) juce::jlimit (0.0, 500.0, (double) stored->getProperty ("eqLow"));
            clip.eqHighHz = (float) juce::jlimit (0.0, 14000.0, (double) stored->getProperty ("eqHigh"));
            clip.eqCurve = stored->hasProperty ("eqCurve") ? juce::jlimit (0, 2, (int) stored->getProperty ("eqCurve")) : 1;
            clip.eqOn = stored->hasProperty ("eqOn") ? propertyBool (*stored, "eqOn") : true;
            readToneTools (clip, *stored);
            readClipFx (clip, *stored);
            clip.glitchKind = juce::jlimit (0, 4, (int) stored->getProperty ("glitchKind"));
            clip.glitchA = stored->hasProperty ("glitchA") ? (float) juce::jlimit (0.0, 1.0, (double) stored->getProperty ("glitchA")) : 0.2f;
            clip.glitchB = stored->hasProperty ("glitchB") ? (float) juce::jlimit (0.0, 1.0, (double) stored->getProperty ("glitchB")) : 0.7f;
            clip.glitchC = stored->hasProperty ("glitchC") ? (float) juce::jlimit (0.0, 1.0, (double) stored->getProperty ("glitchC")) : 0.3f;
            clip.glitchStyle = juce::jlimit (0, glitchCrushStyleCount - 1, (int) stored->getProperty ("glitchStyle"));
            clip.glitchFilter = juce::jlimit (0, glitchCrushFilterCount - 1, (int) stored->getProperty ("glitchFilter"));
            clip.glitchTone = stored->hasProperty ("glitchTone") ? (float) juce::jlimit (0.0, 1.0, (double) stored->getProperty ("glitchTone")) : 0.7f;
            clip.glitchMix = stored->hasProperty ("glitchMix") ? (float) juce::jlimit (0.0, 1.0, (double) stored->getProperty ("glitchMix")) : 1.0f;
            clip.glitchSteps = stored->hasProperty ("glitchSteps") ? (juce::int64) stored->getProperty ("glitchSteps") : 0;
            clip.glitchOn = propertyBool (*stored, "glitchOn");
            moveGlitchCrushToColor (clip);
            clip.compOn = propertyBool (*stored, "compOn");
            clip.compThreshold = stored->hasProperty ("compThreshold") ? (float) juce::jlimit (-48.0, 0.0, (double) stored->getProperty ("compThreshold")) : -18.0f;
            clip.compRatio = stored->hasProperty ("compRatio") ? (float) juce::jlimit (1.0, 20.0, (double) stored->getProperty ("compRatio")) : 4.0f;
            clip.compAttack = stored->hasProperty ("compAttack") ? (float) juce::jlimit (0.2, 80.0, (double) stored->getProperty ("compAttack")) : 12.0f;
            clip.compRelease = stored->hasProperty ("compRelease") ? (float) juce::jlimit (10.0, 500.0, (double) stored->getProperty ("compRelease")) : 140.0f;
            clip.compMakeup = stored->hasProperty ("compMakeup") ? (float) juce::jlimit (0.0, 24.0, (double) stored->getProperty ("compMakeup")) : 0.0f;
            clip.deEssOn = propertyBool (*stored, "deEssOn");
            clip.deEssFreq = stored->hasProperty ("deEssFreq") ? (float) juce::jlimit (2000.0, 16000.0, (double) stored->getProperty ("deEssFreq")) : 6000.0f;
            clip.deEssThreshold = stored->hasProperty ("deEssThreshold") ? (float) juce::jlimit (-60.0, 0.0, (double) stored->getProperty ("deEssThreshold")) : -30.0f;
            clip.deEssRange = stored->hasProperty ("deEssRange") ? (float) juce::jlimit (0.0, 24.0, (double) stored->getProperty ("deEssRange")) : 6.0f;
            clip.loop = propertyBool (*stored, "loop");
            clip.fadeIn = juce::jmax (0, (int) stored->getProperty ("fadeIn"));
            clip.fadeOut = juce::jmax (0, (int) stored->getProperty ("fadeOut"));
            clip.pitch = juce::jlimit (-24, 24, (int) stored->getProperty ("pitch"));
            clip.fine = juce::jlimit (-100.0f, 100.0f, (float) (double) stored->getProperty ("fine"));
            clip.editVolume = stored->hasProperty ("editVolume") ? (float) juce::jlimit (0.0, 1.0, (double) stored->getProperty ("editVolume")) : 1.0f;
            clip.editDecay = stored->hasProperty ("editDecay") ? (float) juce::jlimit (0.0, 2.0, (double) stored->getProperty ("editDecay")) : 0.0f;
            clip.editAttack = stored->hasProperty ("editAttack") ? (float) juce::jlimit (0.0, 2.0, (double) stored->getProperty ("editAttack")) : 0.0f;
            clip.editRelease = stored->hasProperty ("editRelease") ? (float) juce::jlimit (0.0, 2.0, (double) stored->getProperty ("editRelease")) : 0.0f;
            clip.editSustain = stored->hasProperty ("editSustain") ? (float) juce::jlimit (0.0, 1.0, (double) stored->getProperty ("editSustain")) : 1.0f;
            clip.editLength = stored->hasProperty ("editLength") ? (float) juce::jlimit (0.05, 1.0, (double) stored->getProperty ("editLength")) : 1.0f;
            clip.editLow = stored->hasProperty ("editLow") ? (float) juce::jlimit (0.0, 1.0, (double) stored->getProperty ("editLow")) : 0.0f;
            clip.editHigh = stored->hasProperty ("editHigh") ? (float) juce::jlimit (0.0, 1.0, (double) stored->getProperty ("editHigh")) : 0.0f;
            clip.editPan = stored->hasProperty ("editPan") ? (float) juce::jlimit (-1.0, 1.0, (double) stored->getProperty ("editPan")) : 0.0f;
            clip.editWidth = stored->hasProperty ("editWidth") ? (float) juce::jlimit (0.0, 2.0, (double) stored->getProperty ("editWidth")) : 1.0f;
            clip.editOff = stored->hasProperty ("editOff") && (bool) stored->getProperty ("editOff");
            clip.editStash = clip.editOff ? stored->getProperty ("editStash").toString() : juce::String();
            clip.editReverse = propertyBool (*stored, "editReverse");
            clip.kind = stored->getProperty ("kind").toString();
            loadFieldEdits (clip, *stored);
            clip.pageUrl = stored->getProperty ("pageUrl").toString();
            clip.pageTitle = stored->getProperty ("pageTitle").toString();
            clip.description = stored->getProperty ("description").toString();

            if (clip.description.isEmpty())
                clip.description = clip.name;

            clip.fileTags = fileTagsFromVar (stored->getProperty ("fileTags"));
            clip.savedFile = savedFile.existsAsFile() ? savedFile : juce::File();
            clip.status = clip.savedFile.existsAsFile() ? "saved" : "ready";

            const int total = clip.audio->getNumSamples();
            clip.cropStart = (int) stored->getProperty ("cropStart");
            clip.cropEnd = (int) stored->getProperty ("cropEnd");

            if (clip.cropStart < 0)
                clip.cropStart = 0;

            if (clip.cropEnd < 0 || clip.cropEnd > total)
                clip.cropEnd = total;

            if (clip.cropEnd - clip.cropStart < 1)
            {
                clip.cropStart = 0;
                clip.cropEnd = total;
            }

            clip.seconds = clip.sampleRate > 0.0
                               ? (double) (clip.cropEnd - clip.cropStart) / clip.sampleRate
                               : 0.0;

            if (! clip.kindEdited && clip.kind != "LINK")
                clip.kind = kindFor (clip.loop, clip.seconds);

            clip.bitDepth = (int) stored->getProperty ("bitDepth");
            clip.bitFloat = propertyBool (*stored, "bitFloat");

            if (propertyBool (*stored, "analysisDetailed"))
            {
                clip.analysisDetailed = true;
                clip.bpm = (double) stored->getProperty ("bpm");
                clip.key = stored->getProperty ("key").toString();

                if (clip.bpm < 40.0 || clip.bpm > 240.0)
                    clip.bpm = 0.0;

                syncFieldTags (clip);
            }
            else
            {
                measureBpm (clip);
            }

            clips.push_back (std::move (clip));
        }

        if (! clips.empty())
        {
            refresh();
            storeClipList();
        }

        return;
    }

    const auto files = object->getProperty ("files");

    if (! files.isArray())
        return;

    for (const auto& item : *files.getArray())
    {
        juce::String storedKind;
        juce::String storedPath = item.toString();

        if (auto* stored = item.getDynamicObject())
        {
            storedPath = stored->getProperty ("path").toString();
            storedKind = stored->getProperty ("kind").toString();
        }

        const auto file = juce::File (storedPath);

        if (! file.existsAsFile())
            continue;

        Clip clip;
        clip.id = "disk-" + juce::String::toHexString (file.getFullPathName().hashCode64());

        if (! takeAudio (clip, file))
            continue;

        clip.name = file.getFileNameWithoutExtension().replaceCharacter ('_', ' ');

        if (clip.name.isEmpty())
            clip.name = "clip";

        clip.savedFile = file;
        clip.status = "saved";
        clip.seconds = clip.audio->getNumSamples() / clip.sampleRate;
        clip.kind = storedKind == "LINK" ? juce::String ("LINK") : kindFor (false, clip.seconds);
        clip.cropStart = 0;
        clip.cropEnd = clip.audio->getNumSamples();
        clip.description = clip.name;
        clip.sessionDirty = true;
        measureBpm (clip);
        clips.push_back (std::move (clip));
    }

    storeClipList();

    if (! clips.empty())
        refresh();
}

void MainComponent::resetSampleEdits (const std::vector<juce::String>& ids)
{
    flushClipHistory();
    auto changed = 0;
    auto considered = 0;
    auto capturing = 0;
    juce::String onlyName;
    auto restartPlay = false;

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index < 0)
            continue;

        auto& clip = clips[(size_t) index];
        ++considered;

        if (clip.status == "capturing")
        {
            ++capturing;
            continue;
        }

        const int total = clip.audio == nullptr ? 0 : clip.audio->getNumSamples();
        const bool fullCrop = clip.cropStart == 0 && (clip.cropEnd < 0 || (total > 0 && clip.cropEnd >= total));
        const bool clean = ! clip.normalize && ! clip.mono && ! clip.spread && clip.dither == 0
                        && clip.eqLowHz == 0.0f && clip.eqHighHz == 0.0f && clip.eqCurve == 1 && clip.eqOn
                        && fxIsDefault (clip)
                        && toneToolsAreDefault (clip)
                        && clip.glitchKind == 0
                        && std::abs (clip.glitchA - 0.2f) < 0.0001f
                        && std::abs (clip.glitchB - 0.7f) < 0.0001f
                        && std::abs (clip.glitchC - 0.3f) < 0.0001f
                        && clip.glitchStyle == 0 && clip.glitchFilter == 0
                        && std::abs (clip.glitchTone - 0.7f) < 0.0001f
                        && std::abs (clip.glitchMix - 1.0f) < 0.0001f
                        && clip.glitchSteps == 0
                        && ! clip.glitchOn
                        && ! clip.compOn
                        && std::abs (clip.compThreshold + 18.0f) < 0.0001f
                        && std::abs (clip.compRatio - 4.0f) < 0.0001f
                        && std::abs (clip.compAttack - 12.0f) < 0.0001f
                        && std::abs (clip.compRelease - 140.0f) < 0.0001f
                        && std::abs (clip.compMakeup) < 0.0001f
                        && ! clip.deEssOn
                        && ! clip.loop && fullCrop && clip.fadeIn == 0 && clip.fadeOut == 0 && ! clipRetuned (clip)
                        && std::abs (clip.editVolume - 1.0f) < 0.0001f
                        && std::abs (clip.editDecay) < 0.0001f
                        && clip.editAttack < 0.0001f && clip.editRelease < 0.0001f
                        && std::abs (clip.editSustain - 1.0f) < 0.0001f
                        && std::abs (clip.editLength - 1.0f) < 0.0001f
                        && std::abs (clip.editLow) < 0.0001f
                        && std::abs (clip.editHigh) < 0.0001f
                        && std::abs (clip.editPan) < 0.0001f
                        && std::abs (clip.editWidth - 1.0f) < 0.0001f
                        && ! clip.editOff
                        && ! clip.editReverse
                        && clip.lengthText.isEmpty();
        const bool padReset = drumRack.resetEditsForClip (clip.id, clip.name);

        if (clean && ! padReset)
            continue;

        if (! clean)
        {
        if (historyArmed)
            commitClipHistory (clip);

        armClipHistory (clip);
        clip.normalize = false;
        clip.mono = false;
        clip.spread = false;
        clip.dither = 0;
        clip.eqLowHz = 0.0f;
        clip.eqHighHz = 0.0f;
        clip.eqCurve = 1;
        clip.eqOn = true;
        clip.eqPointShown = 0;
        {
            EqPoint freshPoint[eqPointCount];
            defaultEqPoints (freshPoint);

            for (int band = 0; band < eqPointCount; ++band)
            {
                clip.eqPointOn[band] = freshPoint[band].on;
                clip.eqPointType[band] = freshPoint[band].type;
                clip.eqPointHz[band] = freshPoint[band].hz;
                clip.eqPointDb[band] = freshPoint[band].gainDb;
                clip.eqPointQ[band] = freshPoint[band].q;
                clip.eqPointSlope[band] = freshPoint[band].slope;
            }
        }
        clip.limitOn = false;
        clip.limitThreshold = -3.0f;
        clip.limitRelease = 80.0f;
        clip.limitCeiling = -0.3f;
        clip.limitGain = 0.0f;
        clip.driveOn = false;
        clip.driveAmount = 0.35f;
        clip.driveFilter = 0.75f;
        clip.driveMix = 0.8f;
        clip.driveMode = 0;
        clip.driveWave = 0;
        clip.color = {};
        clip.fxKind = 0;
        clip.fxType = 0;
        clip.fxMix = 0.28f;
        clip.fxA = 0.55f;
        clip.fxB = 0.35f;
        clip.fxOn = false;
        clip.fxShown = 1;
        clip.fxReverbOn = false;
        clip.fxReverbMix = 0.28f;
        clip.fxReverbA = 0.55f;
        clip.fxReverbB = 0.35f;
        clip.fxDelayOn = false;
        clip.fxDelayMix = 0.28f;
        clip.fxDelayA = 0.55f;
        clip.fxDelayB = 0.35f;
        clip.fxChorusOn = false;
        clip.fxChorusMix = 0.28f;
        clip.fxChorusA = 0.55f;
        clip.fxChorusB = 0.35f;
        clip.fxExtra.clear();
        clip.glitchKind = 0;
        clip.glitchA = 0.2f;
        clip.glitchB = 0.7f;
        clip.glitchC = 0.3f;
        clip.glitchStyle = 0;
        clip.glitchFilter = 0;
        clip.glitchTone = 0.7f;
        clip.glitchMix = 1.0f;
        clip.glitchSteps = 0;
        clip.glitchOn = false;
        clip.compOn = false;
        clip.compThreshold = -18.0f;
        clip.compRatio = 4.0f;
        clip.compAttack = 12.0f;
        clip.compRelease = 140.0f;
        clip.compMakeup = 0.0f;
        clip.deEssOn = false;
        clip.deEssFreq = 6000.0f;
        clip.deEssThreshold = -30.0f;
        clip.deEssRange = 6.0f;
        clip.loop = false;
        clip.cropStart = 0;
        clip.cropEnd = -1;
        clip.fadeIn = 0;
        clip.fadeOut = 0;
        clip.pitch = 0;
        clip.fine = 0.0f;
        clip.editVolume = 1.0f;
        clip.editDecay = 0.0f;
        clip.editAttack = 0.0f;
        clip.editRelease = 0.0f;
        clip.editSustain = 1.0f;
        clip.editLength = 1.0f;
        clip.editLow = 0.0f;
        clip.editHigh = 0.0f;
        clip.editPan = 0.0f;
        clip.editWidth = 1.0f;
        clip.editReverse = false;
        clip.editOff = false;
        clip.editStash.clear();
        clip.lengthText.clear();

        if (total > 0 && clip.sampleRate > 0.0)
            clip.seconds = (double) total / clip.sampleRate;

        if (! clip.kindEdited && clip.kind != "LINK")
            clip.kind = kindFor (false, clip.seconds);

        syncFieldTags (clip);
        commitClipHistory (clip);
        }

        ++changed;
        onlyName = clip.name;

        if (playingRow == index && transport.isPlaying())
            restartPlay = true;
    }

    storeClipList();
    refresh();
    updateWaveform();
    drumRack.refreshEdit();
    refreshEqPanel();
    refreshFxPanel();
        refreshGlitchPanel();
    refreshCompPanel();
    refreshLimitPanel();
    refreshDrivePanel();
    pushClipFades();
    pushClipEditGain();
    pushClipPan();
    publishRolloff (false);
    publishEqBands (false);
    publishFx (false);
        publishGlitch (false);
    publishComp (false);
    publishDrive (false);
    publishLimit (false);

    if (restartPlay && playingRow >= 0 && playingRow < (int) clips.size())
        previewRow (playingRow);

    if (changed == 1)
        setStatus ("Reset sample " + onlyName + ".");
    else if (changed > 1)
        setStatus ("Reset " + juce::String (changed) + " samples.");
    else if (capturing > 0 && capturing == considered)
        setStatus (considered == 1 ? "That clip is still being captured."
                                   : "Those clips are still being captured.");
    else
        setStatus (considered <= 1 ? "That clip is already reset."
                                   : "Those clips are already reset.");
}

void MainComponent::setNormalize (const std::vector<juce::String>& ids, bool on)
{
    auto changed = 0;

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index < 0)
            continue;

        auto& clip = clips[(size_t) index];
        ++changed;

        if (clip.normalize == on)
            continue;

        if (! applyingHistory)
        {
            if (historyArmed)
                commitClipHistory (clip);

            if (clip.status != "capturing")
                armClipHistory (clip);
        }

        clip.normalize = on;

        if (! applyingHistory)
            commitClipHistory (clip);
    }

    refresh();
    storeClipList();

    if (changed == 1)
        setStatus (on ? "This clip will be normalized when you save it."
                      : "This clip will be saved without normalizing.");
    else if (changed > 1)
        setStatus (on ? juce::String (changed) + " clips will be normalized when you save them."
                      : juce::String (changed) + " clips will be saved without normalizing.");
}

void MainComponent::insertClip (int at, Clip clip)
{
    at = juce::jlimit (0, (int) clips.size(), at);
    clips.insert (clips.begin() + at, std::move (clip));

    if (playingRow >= at)
        ++playingRow;
}

void MainComponent::setMono (const std::vector<juce::String>& ids, bool on)
{
    auto changed = 0;
    // The Mono tick under the wave follows, however the change was made.
    const juce::ScopeGuard showTick { [this] { refreshClipShape(); } };

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index < 0)
            continue;

        auto& clip = clips[(size_t) index];
        ++changed;

        if (clip.mono == on)
            continue;

        if (! applyingHistory)
        {
            if (historyArmed)
                commitClipHistory (clip);

            if (clip.status != "capturing")
                armClipHistory (clip);
        }

        clip.mono = on;

        if (on)
            clip.spread = false;

        if (! applyingHistory)
            commitClipHistory (clip);
    }

    refresh();
    storeClipList();

    if (changed == 1)
        setStatus (on ? "This clip will be mixed to mono when you save it."
                      : "This clip will keep its channels when you save it.");
    else if (changed > 1)
        setStatus (on ? juce::String (changed) + " clips will be mixed to mono when you save them."
                      : juce::String (changed) + " clips will keep their channels when you save them.");
}

void MainComponent::setSpread (const std::vector<juce::String>& ids, bool on)
{
    auto changed = 0;

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index < 0)
            continue;

        auto& clip = clips[(size_t) index];
        ++changed;

        if (clip.spread == on && (! on || clip.audio == nullptr))
            continue;

        if (! applyingHistory)
        {
            if (historyArmed)
                commitClipHistory (clip);

            if (clip.status != "capturing")
                armClipHistory (clip);
        }

        clip.spread = on;

        if (on)
        {
            clip.mono = false;

            if (clip.audio != nullptr)
            {
                auto widened = widenClipChannels (*clip.audio);
                clip.audio = std::make_shared<juce::AudioBuffer<float>> (widened);
                clip.channels = clip.audio->getNumChannels();
                clip.sessionDirty = true;
                clip.overviewPeaks.clear();
            }
        }

        if (! applyingHistory)
            commitClipHistory (clip);
    }

    refresh();
    storeClipList();

    if (changed == 1)
        setStatus (on ? "This clip plays in both ears. A single input is copied to both channels."
                      : "This clip keeps the channels it was recorded with.");
    else if (changed > 1)
        setStatus (on ? juce::String (changed) + " clips play in both ears."
                      : juce::String (changed) + " clips keep the channels they were recorded with.");
}

void MainComponent::setDither (const std::vector<juce::String>& ids, int kind)
{
    kind = juce::jlimit (0, 3, kind);
    auto changed = 0;
    const char* name = "no dither";

    if (kind == 1)
        name = "rectangular dither";
    else if (kind == 2)
        name = "triangular dither";
    else if (kind == 3)
        name = "noise-shaped dither";

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index < 0)
            continue;

        auto& clip = clips[(size_t) index];
        ++changed;

        if (clip.dither == kind)
            continue;

        if (! applyingHistory)
        {
            if (historyArmed)
                commitClipHistory (clip);

            if (clip.status != "capturing")
                armClipHistory (clip);
        }

        clip.dither = kind;

        if (! applyingHistory)
            commitClipHistory (clip);
    }

    refresh();
    storeClipList();

    if (changed == 1)
        setStatus (kind == 0 ? "This clip will be saved without dither."
                             : "This clip will use " + juce::String (name) + " when you save it as 16-bit or 24-bit.");
    else if (changed > 1)
        setStatus (kind == 0 ? juce::String (changed) + " clips will be saved without dither."
                             : juce::String (changed) + " clips will use " + name + " when you save them as 16-bit or 24-bit.");
}

void MainComponent::quickRename()
{
    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size())
    {
        setStatus ("Select a clip to rename.");
        return;
    }

    beginRename (clips[(size_t) row].id);
}

void MainComponent::beginRename (const juce::String& id)
{
    beginFieldEdit (id, 1);
}

void MainComponent::beginFieldEdit (const juce::String& id, int columnId)
{
    if (id.isEmpty() || columnId <= 0 || indexOf (id) < 0)
        return;

    if (clips[(size_t) indexOf (id)].status == "capturing")
        return;

    if (renamingId == id && renamingColumn == columnId && nameEditor != nullptr)
    {
        nameEditor->grabKeyboardFocus();
        nameEditor->selectAll();
        return;
    }

    if (auto* editor = dynamic_cast<NameEditor*> (nameEditor.getComponent());
        editor != nullptr && ! editor->isFinished())
    {
        pendingRenameId = id;
        pendingRenameColumn = columnId;
        editor->commit();
        return;
    }

    renamingColumn = columnId;
    openRename (id);
}

void MainComponent::openRename (const juce::String& id)
{
    const int row = indexOf (id);

    if (row < 0)
        return;

    pendingRenameId.clear();
    pendingRenameColumn = 0;
    renamingId = id;
    renameDraft = fieldDraft (clips[(size_t) row], renamingColumn > 0 ? renamingColumn : 1);
    table.selectRow (row);
    refresh();

    if (nameEditor != nullptr)
    {
        nameEditor->grabKeyboardFocus();
        nameEditor->setScrollToShowCursor (false);
        nameEditor->selectAll();
        nameEditor->setScrollToShowCursor (true);
    }

    // The double-click that opened the editor also lands in it and would
    // drop the highlight to a caret. Select the name again after that click.
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), id]
    {
        if (safe == nullptr || safe->renamingId != id || safe->nameEditor == nullptr)
            return;

        safe->nameEditor->grabKeyboardFocus();
        safe->nameEditor->setScrollToShowCursor (false);
        safe->nameEditor->selectAll();
        safe->nameEditor->setScrollToShowCursor (true);
    });
}

void MainComponent::cancelRename()
{
    pendingRenameId.clear();
    pendingRenameColumn = 0;
    renamingId.clear();
    renamingColumn = 0;
    renameDraft.clear();

    if (auto* editor = dynamic_cast<NameEditor*> (nameEditor.getComponent()))
        editor->markFinished();

    nameEditor = nullptr;
}

juce::Component* MainComponent::refreshComponentForCell (int row, int columnId, bool, juce::Component* existing)
{
    const bool editing = renamingColumn > 0
                      && columnId == renamingColumn
                      && row >= 0
                      && row < (int) clips.size()
                      && renamingId.isNotEmpty()
                      && clips[(size_t) row].id == renamingId;

    if (! editing)
    {
        if (nameEditor.getComponent() == existing)
            nameEditor = nullptr;

        delete existing;
        return nullptr;
    }

    auto* editor = dynamic_cast<NameEditor*> (existing);

    if (editor == nullptr)
    {
        delete existing;
        auto* created = new NameEditor();
        const auto id = renamingId;
        const auto column = renamingColumn;
        created->setText (renameDraft, false);
        created->onTextChange = [safe = juce::Component::SafePointer<MainComponent> (this), created]
        {
            if (safe != nullptr && safe->nameEditor.getComponent() == created)
                safe->renameDraft = created->getText();
        };
        created->onCommit = [safe = juce::Component::SafePointer<MainComponent> (this), id, column] (juce::String name)
        {
            if (safe == nullptr)
                return;

            if (column == 1)
                safe->applyRename (id, name);
            else
                safe->applyFieldEdit (id, column, name);

            const auto next = safe->pendingRenameId;
            const auto nextColumn = safe->pendingRenameColumn;
            safe->pendingRenameId.clear();
            safe->pendingRenameColumn = 0;
            juce::MessageManager::callAsync ([safe, next, nextColumn]
            {
                if (safe == nullptr)
                    return;

                if (next.isNotEmpty())
                {
                    safe->renamingColumn = nextColumn > 0 ? nextColumn : 1;
                    safe->openRename (next);
                }
                else
                {
                    safe->renamingId.clear();
                    safe->renamingColumn = 0;
                    safe->renameDraft.clear();
                    safe->refresh();
                }
            });
        };
        created->onCancel = [safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            if (safe == nullptr)
                return;

            safe->pendingRenameId.clear();
            safe->pendingRenameColumn = 0;
            juce::MessageManager::callAsync ([safe]
            {
                if (safe == nullptr)
                    return;

                safe->renamingId.clear();
                safe->renamingColumn = 0;
                safe->renameDraft.clear();
                safe->refresh();
            });
        };
        editor = created;
    }

    editor->setNameIndent (columnId == 1 ? 6 + exportMarkAdvance (clips[(size_t) row]) : 6);
    nameEditor = editor;
    return editor;
}

void MainComponent::applyFieldEdit (const juce::String& id, int columnId, const juce::String& requested)
{
    auto index = indexOf (id);

    if (index < 0)
        return;

    if (metadataWindow != nullptr)
    {
        if (auto* panel = dynamic_cast<MetadataPanel*> (metadataWindow->getContentComponent()))
            if (panel->clipId == id)
                closeMetadata (false);
    }

    index = indexOf (id);

    if (index < 0)
        return;

    auto text = requested.trim();
    auto& clip = clips[(size_t) index];

    if (text == fieldDraft (clip, columnId))
        return;

    if (columnId == 6 && text.isNotEmpty())
    {
        double bpm = 0.0;

        if (! parseBpmField (text, bpm))
        {
            setStatus ("Type a tempo from 40 to 240.");
            return;
        }
    }

    if (! applyingHistory && historyArmed)
        commitClipHistory (clip);

    if (! applyingHistory)
        armClipHistory (clip);

    auto changedAudio = false;
    auto label = juce::String ("Field");

    switch (columnId)
    {
        case 2:
            text = text.substring (0, 32);
            label = "Type";

            if (text.isEmpty())
            {
                clip.kindEdited = false;

                if (clip.kind != "LINK")
                    clip.kind = kindFor (clip.loop, clip.seconds);
            }
            else
            {
                clip.kind = text;
                clip.kindEdited = true;

                if (text.equalsIgnoreCase ("loop"))
                    clip.loop = true;
            }

            break;

        case 3:
        {
            label = "Length";
            double seconds = 0.0;

            if (text.isEmpty())
            {
                clip.lengthText.clear();
            }
            else if (parseLengthField (text, seconds) && clip.audio != nullptr && clip.sampleRate > 0.0)
            {
                clip.lengthText.clear();
                const int start = keptStart (clip);
                const int total = clip.audio->getNumSamples();
                const int end = juce::jlimit (start + 1, total, start + (int) std::llround (seconds * clip.sampleRate));
                clip.cropStart = start;
                clip.cropEnd = end;
                clip.seconds = (double) (end - start) / clip.sampleRate;
                changedAudio = true;

                if (! clip.kindEdited && clip.kind != "LINK")
                    clip.kind = kindFor (clip.loop, clip.seconds);
            }
            else
            {
                clip.lengthText = text.substring (0, 32);
            }

            break;
        }

        case 4:
        {
            label = "Rate";
            double hz = 0.0;

            if (text.isEmpty())
            {
                clip.rateText.clear();
            }
            else if (parseRateField (text, hz) && clip.audio != nullptr && std::abs (hz - clip.sampleRate) >= 1.0)
            {
                if (playingRow == index)
                    stopPreview();

                if (auto rendered = renderBeat (*clip.audio, clip.sampleRate, hz))
                {
                    const double scale = hz / clip.sampleRate;
                    const int total = rendered->getNumSamples();
                    clip.cropStart = juce::jlimit (0, juce::jmax (0, total - 1), (int) std::llround ((double) clip.cropStart * scale));
                    clip.cropEnd = juce::jlimit (clip.cropStart + 1, total, (int) std::llround ((double) clip.cropEnd * scale));
                    clip.audio = std::move (rendered);
                    clip.sampleRate = hz;
                    clip.seconds = (double) (clip.cropEnd - clip.cropStart) / hz;
                    clip.rateText.clear();
                    clip.overviewPeaks.clear();
                    clip.sessionDirty = true;
                    changedAudio = true;

                    if (! clip.kindEdited && clip.kind != "LINK")
                        clip.kind = kindFor (clip.loop, clip.seconds);
                }
            }
            else if (parseRateField (text, hz))
            {
                clip.rateText.clear();
            }
            else
            {
                clip.rateText = text.substring (0, 32);
            }

            break;
        }

        case 5:
            label = "Key";
            clip.key = text.substring (0, 24);
            clip.keyEdited = true;
            break;

        case 6:
        {
            label = "BPM";
            double bpm = 0.0;

            if (text.isEmpty())
            {
                clip.bpm = 0.0;
                clip.bpmEdited = true;
            }
            else if (parseBpmField (text, bpm))
            {
                clip.bpm = bpm;
                clip.bpmEdited = true;
            }

            break;
        }

        case 8:
        {
            label = "Bit";
            int depth = 0;
            auto isFloat = false;

            if (text.isEmpty())
            {
                clip.bitText.clear();
            }
            else if (parseBitField (text, depth, isFloat))
            {
                clip.bitDepth = depth;
                clip.bitFloat = isFloat;
                clip.bitText.clear();
            }
            else
            {
                clip.bitText = text.substring (0, 32);
            }

            break;
        }

        case 10:
            label = "Description";
            upsertFieldTag (clip.fileTags, "Description", flattenTag (text));
            break;

        default:
            historyArmed = false;
            return;
    }

    syncFieldTags (clip);

    if (! applyingHistory)
        commitClipHistory (clip);

    storeClipList();
    refresh();

    if (changedAudio)
        updateWaveform();

    setStatus (label + " saved in metadata.");
}

bool MainComponent::moveSavedFile (Clip& clip, juce::String& error)
{
    if (clip.savedFile == juce::File() || ! clip.savedFile.existsAsFile())
        return true;

    const auto parent = clip.savedFile.getParentDirectory();
    const auto extension = clip.savedFile.getFileExtension();
    auto rateLabel = juce::String();
    const auto previous = clip.savedFile.getFileNameWithoutExtension();
    const int rateMark = previous.lastIndexOfChar ('_');

    if (rateMark > 0 && previous.substring (rateMark + 1).endsWithIgnoreCase ("khz"))
        rateLabel = previous.substring (rateMark + 1);

    if (rateLabel.isEmpty())
        rateLabel = shortSampleRate (clip.sampleRate);

    const auto stem = rateLabel.isEmpty() ? makeClipFileStem (clip.name)
                                           : makeClipFileStem (clip.name) + "_" + rateLabel;
    auto target = parent.getChildFile (stem + extension);

    if (target == clip.savedFile)
        return true;

    auto suffix = 2;

    while (target.existsAsFile())
        target = parent.getChildFile (stem + "_" + juce::String (suffix++) + extension);

    if (! clip.savedFile.moveFileTo (target))
    {
        error = "Could not rename the saved file";
        return false;
    }

    clip.savedFile = target;
    return true;
}

void MainComponent::applyRename (const juce::String& id, const juce::String& requested)
{
    const int index = indexOf (id);

    if (index < 0)
        return;

    auto name = requested.trim();

    if (name.isEmpty())
    {
        setStatus ("Type a name for the clip");
        return;
    }

    if (name.length() > 120)
        name = name.substring (0, 120);

    auto& clip = clips[(size_t) index];

    if (name == clip.name)
        return;

    if (! applyingHistory && historyArmed)
        commitClipHistory (clip);

    if (! applyingHistory)
        armClipHistory (clip);

    clip.name = name;
    clip.nameEdited = true;
    clip.description = clip.name;

    if (clip.pageTitle.isNotEmpty())
        clip.description += " | " + clip.pageTitle;

    if (clip.pageUrl.isNotEmpty())
        clip.description += " | " + clip.pageUrl;

    if (! applyingHistory)
        commitClipHistory (clip);

    if (clip.status == "saving")
    {
        setStatus ("Renamed to " + clip.name);
        return;
    }

    juce::String error;

    if (! moveSavedFile (clip, error))
    {
        setStatus (error);
        return;
    }

    storeClipList();
    refresh();
    updateWaveform();
    drumRack.refreshEdit();
    setStatus (clip.savedFile.existsAsFile() ? "Renamed to " + clip.savedFile.getFileName()
                                              : "Renamed to " + clip.name);
}
