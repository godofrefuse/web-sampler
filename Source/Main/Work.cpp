#include "MainShared.h"

// MainComponent: Opening, saving, and autosaving work files.

namespace
{
// Projects open and save here: Saves in the zip build, otherwise beside the clips.
juce::File defaultProjectFolder()
{
    if (PortableLayout::active())
        return PortableLayout::saves();

    return defaultClipFolder();
}

void storeWorkFile (const juce::File& file)
{
    const auto path = file.getFullPathName().trim();

    if (path.isEmpty())
        return;

    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    if (object->getProperty ("workFile").toString() == path)
        return;

    object->setProperty ("workFile", path);
    storeSession (session);
}

} // namespace

struct LoadedWork
{
    bool ok = false;
    juce::String error;
    int skipped = 0;
    std::vector<Clip> clips;
};

bool copyZipEntry (juce::ZipFile& zip, int index, const juce::File& dest)
{
    std::unique_ptr<juce::InputStream> stream (zip.createStreamForEntry (index));

    if (stream == nullptr)
        return false;

    dest.deleteFile();
    juce::FileOutputStream out (dest);

    if (! out.openedOk())
        return false;

    char buffer[16384];

    for (;;)
    {
        const auto n = stream->read (buffer, (int) sizeof (buffer));

        if (n < 0)
            return false;

        if (n == 0)
            break;

        if (! out.write (buffer, (size_t) n))
            return false;
    }

    out.flush();
    return out.getStatus().wasOk();
}

juce::String zipEntryName (const juce::String& stored)
{
    auto name = stored.replaceCharacter ('\\', '/');

    while (name.startsWithChar ('/'))
        name = name.substring (1);

    return name;
}

void MainComponent::openWork()
{
    if (choosingFolder || choosingImport || choosingWork || workBusy)
    {
        if (workBusy)
            setStatus ("Still writing the work file");

        return;
    }

    const auto start = workFile.existsAsFile()
                           ? workFile
                           : defaultProjectFolder();
    choosingWork = true;
    chooser = std::make_shared<juce::FileChooser> ("Open work", start, "*.ws");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& dialog)
                          {
                              if (safe == nullptr)
                                  return;

                              safe->choosingWork = false;
                              const auto chosen = dialog.getResult();

                              if (chosen == juce::File())
                                  return;

                              if (safe->clips.empty())
                              {
                                  safe->readWorkFile (chosen);
                                  return;
                              }

                              juce::AlertWindow::showOkCancelBox (
                                  juce::AlertWindow::NoIcon,
                                  "Open work",
                                  "Opening this replaces the clips in the list. Save the current work first if you want a copy of it.",
                                  "Open",
                                  "Cancel",
                                  safe.getComponent(),
                                  juce::ModalCallbackFunction::create ([safe, chosen] (int result)
                                  {
                                      if (result == 1 && safe != nullptr)
                                          safe->readWorkFile (chosen);
                                  }));
                          });
}

void MainComponent::saveWork()
{
    if (workFile == juce::File())
    {
        saveWorkAs();
        return;
    }

    if (workBusy)
    {
        pendingWorkAnnounce = true;
        setStatus ("Still writing the work file");
        return;
    }

    writeWorkFile (workFile);
}

void MainComponent::scheduleWorkAutosave()
{
    if (! alive || closing || ! acceptWorkAutosave)
        return;

    workDirty = true;
    const auto generation = ++workAutosaveGeneration;
    juce::Timer::callAfterDelay (2000, [safe = juce::Component::SafePointer<MainComponent> (this), generation]
    {
        if (safe == nullptr || ! safe->alive || safe->closing || generation != safe->workAutosaveGeneration)
            return;

        safe->runWorkAutosave();
    });
}

void MainComponent::runWorkAutosave()
{
    if (! alive || closing || ! workDirty)
        return;

    if (workBusy || choosingWork || choosingFolder || choosingImport)
    {
        scheduleWorkAutosave();
        return;
    }

    const auto target = workAutosaveTarget();
    const bool named = workFile.getFullPathName().isNotEmpty() && ! workFile.isDirectory();

    if (! named && ! target.existsAsFile())
    {
        auto any = false;

        for (const auto& clip : clips)
        {
            if (clip.audio != nullptr && clip.audio->getNumSamples() > 0 && clip.sampleRate > 0.0)
            {
                any = true;
                break;
            }
        }

        if (! any)
        {
            workDirty = false;
            return;
        }
    }

    writeWorkFile (target, false);
}

juce::File MainComponent::workAutosaveTarget() const
{
    if (workFile.getFullPathName().isNotEmpty() && ! workFile.isDirectory())
        return workFile;

    return besideExecutableFolder().getChildFile ("Autosave.ws");
}

void MainComponent::offerCrashRestore()
{
    const auto mark = sessionOpenMark();
    const bool crashed = mark.existsAsFile();
    mark.getParentDirectory().createDirectory();
    mark.replaceWithText ("open");

    if (! crashed)
        return;

    auto recovery = workAutosaveTarget();

    if (! recovery.existsAsFile())
        recovery = besideExecutableFolder().getChildFile ("Autosave.ws");

    if (! recovery.existsAsFile())
        recovery = appDataFolder().getChildFile ("Autosave.ws");

    const auto listFile = clipListFile();
    const bool newer = recovery.existsAsFile()
                    && (! listFile.existsAsFile()
                        || recovery.getLastModificationTime()
                               > listFile.getLastModificationTime() + juce::RelativeTime::seconds (2.0));

    // The startup status line is written later in the constructor. Ask after
    // the window is up so that line does not cover the restore note.
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), recovery, newer]
    {
        if (safe == nullptr || ! safe->alive)
            return;

        if (! newer)
        {
            safe->setStatus ("The last session did not close cleanly. The saved list was kept.");
            return;
        }

        juce::AlertWindow::showOkCancelBox (
            juce::AlertWindow::NoIcon,
            "Restore work",
            appTitle() + " did not close cleanly. Restore the autosaved project?",
            "Restore",
            "Keep list",
            safe.getComponent(),
            juce::ModalCallbackFunction::create ([safe, recovery] (int result)
            {
                if (safe == nullptr)
                    return;

                if (result == 1)
                    safe->readWorkFile (recovery);
                else
                    safe->setStatus ("Kept the saved list.");
            }));
    });
}

void MainComponent::saveWorkAs()
{
    if (choosingFolder || choosingImport || choosingWork || workBusy)
    {
        if (workBusy)
            setStatus ("Still writing the work file");

        return;
    }

    auto start = workFile;

    if (start.getFileName().isEmpty())
        start = defaultProjectFolder().getChildFile ("Web Sampler.ws");

    choosingWork = true;
    chooser = std::make_shared<juce::FileChooser> ("Save work", start, "*.ws");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& dialog)
                          {
                              if (safe == nullptr)
                                  return;

                              safe->choosingWork = false;
                              auto chosen = dialog.getResult();

                              if (chosen == juce::File())
                                  return;

                              if (! chosen.hasFileExtension ("ws"))
                                  chosen = chosen.withFileExtension ("ws");

                              safe->writeWorkFile (chosen);
                          });
}

void MainComponent::writeWorkFile (const juce::File& destination, bool announce)
{
    if (workBusy)
    {
        if (announce)
        {
            pendingWorkAnnounce = true;
            setStatus ("Still writing the work file");
        }
        else
            scheduleWorkAutosave();

        return;
    }

    if (destination.getFileName().isEmpty() || destination.isDirectory())
    {
        setStatus ("Choose a .ws file");
        return;
    }

    const auto parent = destination.getParentDirectory();
    const auto created = parent.createDirectory();

    if (! created.wasOk() || ! parent.isDirectory())
    {
        setStatus ("Could not use that folder"
                   + (created.getErrorMessage().isNotEmpty() ? ": " + created.getErrorMessage() : juce::String()));
        return;
    }

    writingWorkSnapshot = true;
    const auto storedList = storeClipList();
    writingWorkSnapshot = false;
    workDirty = false;
    struct Piece
    {
        juce::File source;
        juce::String stored;
    };

    std::vector<Piece> pieces;
    juce::Array<juce::var> items;
    juce::StringArray used;
    auto ready = 0;
    auto missing = 0;

    for (const auto& clip : clips)
    {
        if (clip.audio == nullptr || clip.audio->getNumSamples() <= 0 || clip.sampleRate <= 0.0)
            continue;

        ++ready;

        if (! clip.sessionAudio.existsAsFile())
        {
            ++missing;
            continue;
        }

        auto storedName = clip.sessionAudio.getFileName();

        if (storedName.isEmpty())
            storedName = "clip.wav";

        auto unique = storedName;
        auto suffix = 2;

        while (used.contains (unique))
        {
            unique = juce::File (storedName).getFileNameWithoutExtension()
                   + "-" + juce::String (suffix++) + juce::File (storedName).getFileExtension();
        }

        used.add (unique);
        const auto stored = "audio/" + unique;
        pieces.push_back ({ clip.sessionAudio, stored });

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
        item->setProperty ("audio", stored);
        items.add (juce::var (item));
    }

    if (ready > 0 && pieces.empty())
    {
        setStatus ("Could not store the clips in the work file");
        workDirty = true;
        return;
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("format", "web-sampler-work");
    root->setProperty ("version", 1);
    root->setProperty ("clips", juce::var (items));
    const auto json = juce::JSON::toString (juce::var (root));

    workBusy = true;
    juce::String statusRestore;

    if (! closing)
    {
        if (announce)
            setStatus ("Saving " + destination.getFileName());
        else
        {
            statusRestore = statusMessage;
            setStatus ("Saving work");
            showingAutosaveStatus = true;
        }
    }

    jobs.addJob (new FnJob ([safe = juce::Component::SafePointer<MainComponent> (this),
                             pieces, json, destination, missing, storedList, announce, statusRestore]
    {
        juce::String error;
        const auto temp = destination.getSiblingFile (destination.getFileName() + ".tmp");
        temp.deleteFile();

        {
            juce::FileOutputStream output (temp);

            if (! output.openedOk())
            {
                error = "Could not write " + destination.getFileName();
            }
            else
            {
                juce::ZipFile::Builder builder;
                juce::MemoryBlock jsonBytes (json.toRawUTF8(), json.getNumBytesAsUTF8());
                builder.addEntry (std::make_unique<juce::MemoryInputStream> (std::move (jsonBytes)),
                                 0,
                                 "project.json",
                                 juce::Time::getCurrentTime());

                for (const auto& piece : pieces)
                    builder.addFile (piece.source, 0, piece.stored);

                if (! builder.writeToStream (output, nullptr))
                    error = "Could not write " + destination.getFileName();

                output.flush();

                if (error.isEmpty() && ! output.getStatus().wasOk())
                    error = "Could not write " + destination.getFileName();
            }
        }

        if (error.isNotEmpty())
        {
            temp.deleteFile();
        }
        else
        {
            const auto backup = destination.getSiblingFile (destination.getFileName() + ".bak");
            backup.deleteFile();
            auto backedUp = false;

            if (destination.existsAsFile())
            {
                if (! destination.moveFileTo (backup))
                    error = "Could not replace " + destination.getFileName();
                else
                    backedUp = true;
            }

            if (error.isEmpty() && ! temp.moveFileTo (destination))
            {
                error = "Could not replace " + destination.getFileName();

                if (backedUp)
                    backup.moveFileTo (destination);
            }
            else if (backedUp)
            {
                backup.deleteFile();
            }

            if (error.isNotEmpty())
                temp.deleteFile();
        }

        juce::MessageManager::callAsync ([safe, destination, error, missing, storedList, announce, statusRestore]
        {
            if (safe == nullptr || ! safe->alive)
                return;

            safe->workBusy = false;

            if (error.isNotEmpty())
            {
                safe->pendingWorkAnnounce = false;
                safe->workDirty = true;
                safe->setStatus (error);
                return;
            }

            const auto recovery = besideExecutableFolder().getChildFile ("Autosave.ws");
            const auto legacyRecovery = appDataFolder().getChildFile ("Autosave.ws");
            const bool adopt = announce || destination == safe->workFile;

            if (adopt)
            {
                safe->workFile = destination;
                storeWorkFile (destination);

                if (destination != recovery)
                    recovery.deleteFile();

                if (destination != legacyRecovery)
                    legacyRecovery.deleteFile();
            }

            const bool tell = announce || safe->pendingWorkAnnounce;
            safe->pendingWorkAnnounce = false;

            if (! tell && (safe->showingAutosaveStatus || safe->statusMessage == "Still writing the work file"))
                safe->setStatus (statusRestore);

            if (safe->workDirty)
            {
                if (tell)
                    safe->writeWorkFile (safe->workAutosaveTarget(), true);
                else
                    safe->scheduleWorkAutosave();

                return;
            }

            if (! tell)
                return;

            auto message = "Saved work to " + destination.getFullPathName();

            if (missing > 0)
                message += missing == 1 ? ". 1 clip was not ready and was left out"
                                        : ". " + juce::String (missing) + " clips were not ready and were left out";

            if (! storedList)
                message += ". Could not store every clip for the next time you open " + appTitle() + ".";

            safe->setStatus (message);
        });
    }), true);
}

void MainComponent::readWorkFile (const juce::File& file)
{
    if (workBusy)
    {
        setStatus ("Still writing the work file");
        return;
    }

    if (! file.existsAsFile())
    {
        setStatus ("Could not open " + file.getFileName());
        return;
    }

    workBusy = true;
    setStatus ("Opening " + file.getFileName());

    jobs.addJob (new FnJob ([safe = juce::Component::SafePointer<MainComponent> (this), file]
    {
        LoadedWork loaded;
        const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("ws-" + juce::Uuid().toString());
        struct TempCleanup
        {
            juce::File dir;
            ~TempCleanup()
            {
                if (dir != juce::File())
                    dir.deleteRecursively();
            }
        } cleanup;

        const auto finish = [safe, file] (LoadedWork loaded)
        {
            juce::MessageManager::callAsync ([safe, file, loaded = std::move (loaded)]() mutable
            {
                if (safe == nullptr || ! safe->alive)
                    return;

                safe->workBusy = false;

                if (! loaded.ok)
                {
                    safe->setStatus (loaded.error.isNotEmpty() ? loaded.error
                                                               : "That is not a " + appTitle() + " work file");
                    return;
                }

                safe->replaceWithWork (file, std::move (loaded.clips), loaded.skipped);
            });
        };

        if (! temp.createDirectory().wasOk())
        {
            loaded.error = "Could not open " + file.getFileName();
            finish (std::move (loaded));
            return;
        }

        cleanup.dir = temp;
        juce::ZipFile zip (file);
        auto jsonIndex = -1;
        std::map<juce::String, int> entries;

        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto* entry = zip.getEntry (i);

            if (entry == nullptr)
                continue;

            const auto name = zipEntryName (entry->filename);
            entries[name] = i;

            if (name.equalsIgnoreCase ("project.json"))
                jsonIndex = i;
        }

        if (jsonIndex < 0)
        {
            loaded.error = "That is not a " + appTitle() + " work file";
            finish (std::move (loaded));
            return;
        }

        const auto jsonFile = temp.getChildFile ("project.json");

        if (! copyZipEntry (zip, jsonIndex, jsonFile))
        {
            loaded.error = "Could not read " + file.getFileName();
            finish (std::move (loaded));
            return;
        }

        const auto parsed = juce::JSON::parse (jsonFile);
        auto* root = parsed.getDynamicObject();
        const auto format = root != nullptr ? root->getProperty ("format").toString() : juce::String();

        if (root == nullptr || format != "web-sampler-work" || ! root->getProperty ("clips").isArray())
        {
            loaded.error = "That is not a " + appTitle() + " work file";
            finish (std::move (loaded));
            return;
        }

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        juce::StringArray seen;
        auto listed = 0;

        for (const auto& item : *root->getProperty ("clips").getArray())
        {
            auto* stored = item.getDynamicObject();

            if (stored == nullptr)
            {
                ++loaded.skipped;
                continue;
            }

            ++listed;
            const auto audioName = juce::File (stored->getProperty ("audio").toString()).getFileName();
            const auto found = entries.find ("audio/" + audioName);

            if (audioName.isEmpty() || found == entries.end())
            {
                ++loaded.skipped;
                continue;
            }

            const auto wavFile = temp.getChildFile (audioName);

            if (! copyZipEntry (zip, found->second, wavFile))
            {
                ++loaded.skipped;
                continue;
            }

            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wavFile));

            if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0
                || reader->lengthInSamples > (juce::int64) 48000 * 60 * 60)
            {
                ++loaded.skipped;
                continue;
            }

            auto audio = std::make_shared<juce::AudioBuffer<float>> ((int) reader->numChannels,
                                                                      (int) reader->lengthInSamples);

            if (! reader->read (audio.get(), 0, audio->getNumSamples(), 0, true, true))
            {
                ++loaded.skipped;
                continue;
            }

            // Picture clips came from Photo mode, now on the backup/full-app branch. The pictures stay on disk.
            if (stored->hasProperty ("image"))
                continue;

            Clip clip;
            clip.id = stored->getProperty ("id").toString();

            if (clip.id.isEmpty() || seen.contains (clip.id))
                clip.id = "work-" + juce::Uuid().toString();

            seen.add (clip.id);
            clip.audio = std::move (audio);
            clip.sampleRate = reader->sampleRate;
            clip.bitDepth = (int) stored->getProperty ("bitDepth");
            clip.bitFloat = propertyBool (*stored, "bitFloat");
            clip.channels = clip.audio->getNumChannels();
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
            const auto savedFile = juce::File (stored->getProperty ("savedFile").toString());
            clip.savedFile = savedFile.existsAsFile() ? savedFile : juce::File();
            clip.status = clip.savedFile.existsAsFile() ? "saved" : "ready";
            clip.sessionDirty = true;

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

            if (propertyBool (*stored, "analysisDetailed"))
            {
                clip.analysisDetailed = true;
                clip.bpm = (double) stored->getProperty ("bpm");
                clip.key = stored->getProperty ("key").toString();

                if (clip.bpm < 40.0 || clip.bpm > 240.0)
                    clip.bpm = 0.0;
            }
            else
            {
                const int regionStart = keptStart (clip);
                const int regionEnd = keptEnd (clip);

                if (! clip.bpmEdited)
                    clip.bpm = detectBpm (*clip.audio, clip.sampleRate, regionStart, regionEnd);

                if (! clip.keyEdited)
                    clip.key = detectKey (*clip.audio, clip.sampleRate, regionStart, regionEnd);
            }

            syncFieldTags (clip);

            loaded.clips.push_back (std::move (clip));
        }

        if (listed > 0 && loaded.clips.empty())
            loaded.error = "Could not read the clips in " + file.getFileName();
        else
            loaded.ok = true;

        finish (std::move (loaded));
    }), true);
}

void MainComponent::replaceWithWork (const juce::File& file, std::vector<Clip> loaded, int skipped)
{
    cancelRename();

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

    clips = std::move (loaded);

    for (auto& clip : clips)
        if (! clip.analysisDetailed && (! clip.bpmEdited || ! clip.keyEdited))
            queueDetailedAnalysis (clip, 0);

    selectionKeepsPlayback = true;
    table.deselectAllRows();
    selectionKeepsPlayback = false;

    if (! clips.empty())
    {
        table.selectRow (0);
        revealClipRow (0);
    }

    refresh();
    updateWaveform();
    const auto stored = storeClipList();
    workFile = file;
    storeWorkFile (file);

    auto message = "Opened " + file.getFileName();

    if ((int) clips.size() == 1)
        message += ", 1 clip";
    else
        message += ", " + juce::String ((int) clips.size()) + " clips";

    if (skipped > 0)
        message += skipped == 1 ? ". 1 clip could not be read"
                                : ". " + juce::String (skipped) + " clips could not be read";

    if (! stored)
        message += ". Could not store it for the next time you open " + appTitle() + ".";

    setStatus (message);
}
