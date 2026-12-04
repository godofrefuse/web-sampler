#include "MainShared.h"
#include "FetchTools.h"

// MainComponent: Importing audio and reading its tempo and key.

namespace
{
// Closer key reading over more of the kept section. Otherwise blank.
juce::String detectKeyDetailed (const juce::AudioBuffer<float>& audio, double sampleRate, int regionStart, int regionEnd)
{
    return tkKey (audio, sampleRate, regionStart, regionEnd, 440.0, 400);
}

} // namespace

// Relative major/minor, or the same root with the mode flipped. Empty when
// the two names are unrelated or either one is not a key name.
juce::String keyRelation (const juce::String& beforeKey, const juce::String& key)
{
    bool beforeMinor = false;
    bool afterMinor = false;
    const int beforePc = keyPitchClass (beforeKey, beforeMinor);
    const int afterPc = keyPitchClass (key, afterMinor);

    if (beforePc < 0 || afterPc < 0 || beforeMinor == afterMinor)
        return {};

    if (afterPc == beforePc)
        return afterMinor ? "its parallel minor" : "its parallel major";

    if (beforeMinor && afterPc == (beforePc + 3) % 12)
        return "its relative major";

    if (! beforeMinor && afterPc == (beforePc + 9) % 12)
        return "its relative minor";

    return {};
}

juce::String analysisDetail (double beforeBpm, const juce::String& beforeKey, double bpm, const juce::String& key)
{
    const auto tempo = bpmText (bpm);
    const auto earlier = bpmText (beforeBpm);
    const bool hasTempo = tempo.isNotEmpty();
    const bool hadTempo = earlier.isNotEmpty();
    const bool hasKey = key.isNotEmpty();
    const bool hadKey = beforeKey.isNotEmpty();
    const bool keyNew = hasKey && ! hadKey;
    const bool keyChanged = hasKey && hadKey && key != beforeKey;
    const bool keyLost = ! hasKey && hadKey;
    const bool tempoNew = hasTempo && ! hadTempo;
    const bool tempoChanged = hasTempo && hadTempo && tempo != earlier;
    const bool tempoLost = ! hasTempo && hadTempo;
    const bool anyChange = keyNew || keyChanged || keyLost || tempoNew || tempoChanged || tempoLost;

    if (! anyChange)
    {
        if (hasKey && hasTempo)
            return key + " at " + tempo + " BPM. Nothing new";

        if (hasKey)
            return "Key stayed " + key + ". No tempo found";

        if (hasTempo)
            return tempo + " BPM. No key found";

        return "No tempo or key found";
    }

    juce::StringArray bits;

    if (keyNew)
        bits.add ("New key " + key);
    else if (keyChanged)
    {
        const auto relation = keyRelation (beforeKey, key);
        bits.add ("Key changed from " + beforeKey + " to " + key
                  + (relation.isNotEmpty() ? ", " + relation : juce::String()));
    }
    else if (keyLost)
        bits.add ("No key found. Cleared " + beforeKey);
    else if (hasKey)
        bits.add ("Key stayed " + key);
    else
        bits.add ("No key found");

    if (tempoNew)
        bits.add ("New tempo " + tempo + " BPM");
    else if (tempoChanged)
    {
        juce::String relation;

        if (beforeBpm > 0.0)
        {
            const double ratio = bpm / beforeBpm;

            if (std::abs (ratio - 2.0) <= 0.03)
                relation = ", double the earlier tempo";
            else if (std::abs (ratio - 0.5) <= 0.03)
                relation = ", half the earlier tempo";
        }

        bits.add ("Tempo changed from " + earlier + " to " + tempo + " BPM" + relation);
    }
    else if (tempoLost)
        bits.add ("No tempo found. Cleared " + earlier + " BPM");
    else if (hasTempo)
        bits.add ("Tempo stayed " + tempo + " BPM");
    else
        bits.add ("No tempo found");

    return bits.joinIntoString (". ");
}

void MainComponent::importAudio()
{
    if (choosingFolder || choosingImport || choosingWork)
        return;

    choosingImport = true;
    chooser = std::make_shared<juce::FileChooser> ("Import sounds",
                                                   outputFolder,
                                                   "*.wav;*.aiff;*.aif;*.flac;*.ogg;*.mp3;*.opus;"
                                                   "*.mp4;*.m4v;*.mov;*.webm;*.mkv;*.avi;*.wmv;*.flv;*.mpg;*.mpeg;*.ts;*.3gp");
    chooser->launchAsync (juce::FileBrowserComponent::openMode
                               | juce::FileBrowserComponent::canSelectFiles
                               | juce::FileBrowserComponent::canSelectMultipleItems,
                          [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& dialog)
                          {
                              if (safe == nullptr)
                                  return;

                              safe->choosingImport = false;
                              juce::Array<juce::File> sounds, videos;

                              for (const auto& file : dialog.getResults())
                                  (isVideoFile (file) ? videos : sounds).add (file);

                              safe->importFiles (sounds);

                              if (! videos.isEmpty())
                                  safe->importVideoFiles (videos);
                          });
}

void MainComponent::importFiles (const juce::Array<juce::File>& files)
{
    if (files.isEmpty())
        return;

    auto added = 0;
    auto skipped = 0;
    auto unreadable = 0;
    auto firstRow = -1;

    for (const auto& file : files)
    {
        if (! file.existsAsFile())
        {
            ++unreadable;
            continue;
        }

        const auto id = "import-" + juce::String::toHexString (file.getFullPathName().hashCode64());
        const int existing = indexOf (id);

        if (existing >= 0)
        {
            if (firstRow < 0)
                firstRow = existing;

            ++skipped;
            continue;
        }

        std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
        const int frameSamples = reader != nullptr && reader->getFormatName().containsIgnoreCase ("mp3")
                                     ? mp3FrameSamples (file)
                                     : 1152;
        const auto sampleCap = (juce::int64) 48000 * 60 * 60;
        auto audio = reader != nullptr ? readDecodedAudio (*reader, frameSamples, sampleCap) : nullptr;

        if (reader != nullptr && reader->getFormatName().containsIgnoreCase ("mp3"))
            trimMp3Gap (audio, file);

        if (reader == nullptr || audio == nullptr || reader->sampleRate <= 0.0)
        {
            ++unreadable;
            continue;
        }

        Clip clip;
        clip.id = id;
        clip.name = file.getFileNameWithoutExtension().replaceCharacter ('_', ' ');

        if (clip.name.isEmpty())
            clip.name = "clip";

        clip.status = "ready";
        clip.sampleRate = reader->sampleRate;
        clip.bitDepth = (int) reader->bitsPerSample;
        clip.bitFloat = reader->usesFloatingPointData;
        clip.channels = audio->getNumChannels();
        clip.seconds = audio->getNumSamples() / reader->sampleRate;
        clip.quality = streamQuality (reader->getFormatName(), (size_t) file.getSize(), clip.seconds,
                                      reader->sampleRate, clip.bitDepth, clip.bitFloat, file.getFileName());
        clip.kind = kindFor (false, clip.seconds);
        clip.audio = std::move (audio);
        clip.cropStart = 0;
        clip.cropEnd = clip.audio->getNumSamples();
        clip.description = clip.name;
        clip.fileTags = readFileTags (file, reader->metadataValues, clip.name);
        measureBpm (clip);

        if (firstRow < 0)
            firstRow = (int) clips.size();

        clips.push_back (std::move (clip));
        ++added;
    }

    if (added == 0 && skipped == 0)
    {
        setStatus (unreadable > 0 ? "Could not read those files" : "Nothing to import");
        return;
    }

    refresh();

    if (firstRow >= 0)
    {
        table.selectRow (firstRow);
        revealClipRow (firstRow);
    }

    juce::String message;

    if (added == 0)
        message = skipped == 1 ? "That sound is already in the list" : "Those sounds are already in the list";
    else
        message = added == 1 ? juce::String ("Imported 1 sound")
                             : "Imported " + juce::String (added) + " sounds";

    if (added > 0 && skipped > 0)
        message += skipped == 1 ? ". 1 was already in the list"
                                : ". " + juce::String (skipped) + " were already in the list";

    if (unreadable > 0)
        message += unreadable == 1 ? ". 1 file could not be read"
                                   : ". " + juce::String (unreadable) + " files could not be read";

    if (added > 0)
        storeClipList();

    setStatus (message);
}

void MainComponent::measureBpm (Clip& clip)
{
    clip.analysisDetailed = false;

    if (clip.audio == nullptr || clip.sampleRate <= 0.0 || clip.audio->getNumSamples() <= 0)
    {
        ++clip.analysisToken;

        if (! clip.bpmEdited)
            clip.bpm = 0.0;

        if (! clip.keyEdited)
            clip.key.clear();

        syncFieldTags (clip);
        return;
    }

    const int start = keptStart (clip);
    const int end = keptEnd (clip);

    if (! clip.bpmEdited)
        clip.bpm = detectBpm (*clip.audio, clip.sampleRate, start, end);

    if (! clip.keyEdited)
        clip.key = detectKey (*clip.audio, clip.sampleRate, start, end);

    syncFieldTags (clip);

    if (! clip.bpmEdited || ! clip.keyEdited)
        queueDetailedAnalysis (clip, 0);
}

void MainComponent::queueDetailedAnalysis (Clip& clip, juce::uint32 announceGeneration)
{
    if (clip.audio == nullptr || clip.audio->getNumSamples() <= 0 || clip.sampleRate <= 0.0)
    {
        ++clip.analysisToken;
        clip.analysisDetailed = false;

        if (announceGeneration != 0)
            finishAnalysis (announceGeneration, false, clip.name, clip.bpm, clip.key, 0.0, {});

        return;
    }

    const auto token = ++clip.analysisToken;
    const auto audio = clip.audio;
    const auto id = clip.id;
    const auto rate = clip.sampleRate;
    const auto start = keptStart (clip);
    const auto end = keptEnd (clip);

    analysis.addJob (new FnJob ([safe = juce::Component::SafePointer<MainComponent> (this),
                                 audio, id, token, rate, start, end, announceGeneration]
    {
        const auto bpm = detectBpmDetailed (*audio, rate, start, end);
        const auto key = detectKeyDetailed (*audio, rate, start, end);

        juce::MessageManager::callAsync ([safe, audio, id, token, start, end, announceGeneration, bpm, key]
        {
            if (safe == nullptr || ! safe->alive)
                return;

            const int index = safe->indexOf (id);

            if (index >= 0)
            {
                auto& current = safe->clips[(size_t) index];
                const auto name = current.name;
                const double beforeBpm = current.bpm;
                const auto beforeKey = current.key;

                if (current.analysisToken == token && current.audio == audio
                    && keptStart (current) == start && keptEnd (current) == end)
                {
                    if (! current.bpmEdited)
                        current.bpm = bpm;

                    if (! current.keyEdited)
                        current.key = key;

                    current.analysisDetailed = true;
                    syncFieldTags (current);
                    safe->table.repaint();
                    safe->storeClipList();

                    if (announceGeneration != 0)
                        safe->finishAnalysis (announceGeneration, true, name, beforeBpm, beforeKey, bpm, key);

                    return;
                }

                if (announceGeneration != 0)
                    safe->finishAnalysis (announceGeneration, false, name, beforeBpm, beforeKey, bpm, key);

                return;
            }

            if (announceGeneration != 0)
                safe->finishAnalysis (announceGeneration, false, {}, 0.0, {}, bpm, key);
        });
    }), true);
}

void MainComponent::analyzeClips (const std::vector<juce::String>& ids)
{
    std::vector<int> rows;

    for (const auto& id : ids)
    {
        const int index = indexOf (id);

        if (index < 0)
            continue;

        const auto& clip = clips[(size_t) index];

        if (clip.audio != nullptr && clip.audio->getNumSamples() > 0 && clip.sampleRate > 0.0)
        {
            clips[(size_t) index].bpmEdited = false;
            clips[(size_t) index].keyEdited = false;
            rows.push_back (index);
        }
    }

    if (rows.empty())
    {
        setStatus ("Nothing to analyze");
        return;
    }

    ++analysisGeneration;

    if (analysisGeneration == 0)
        ++analysisGeneration;

    analysisWaiting = (int) rows.size();
    analysisApplied = 0;
    analysisBatchCount = (int) rows.size();
    analysisFacts.clear();
    analysisNote.clear();
    ++analysisNoteTicket;

    if (rows.size() == 1)
        setStatus ("Analyzing " + clips[(size_t) rows.front()].name);
    else
        setStatus ("Analyzing " + juce::String ((int) rows.size()) + " clips");

    const auto generation = analysisGeneration;

    for (const int index : rows)
        queueDetailedAnalysis (clips[(size_t) index], generation);

    updateWorkBar();
}

void MainComponent::finishAnalysis (juce::uint32 generation, bool applied, const juce::String& name,
                                    double beforeBpm, const juce::String& beforeKey, double bpm, const juce::String& key)
{
    if (generation == 0 || generation != analysisGeneration || analysisWaiting <= 0)
        return;

    --analysisWaiting;

    if (applied)
        ++analysisApplied;

    AnalysisFact fact;
    fact.name = name;
    fact.beforeBpm = beforeBpm;
    fact.beforeKey = beforeKey;
    fact.bpm = bpm;
    fact.key = key;
    fact.applied = applied;
    analysisFacts.push_back (fact);

    if (analysisWaiting > 0)
    {
        updateWorkBar();
        return;
    }

    juce::StringArray lines;
    auto missed = 0;
    juce::String appliedName;

    for (const auto& item : analysisFacts)
    {
        if (! item.applied)
        {
            ++missed;
            continue;
        }

        if (appliedName.isEmpty())
            appliedName = item.name;

        const auto detail = analysisDetail (item.beforeBpm, item.beforeKey, item.bpm, item.key);
        lines.add (analysisFacts.size() == 1 ? detail : item.name + ": " + detail);
    }

    juce::String note;

    if (lines.isEmpty())
        note = "The clip changed before the reading finished";
    else if (lines.size() == 1)
        note = lines[0];
    else
        note = lines.joinIntoString (" · ");

    if (missed > 0 && ! lines.isEmpty())
        note += missed == 1 ? ". 1 clip changed before the reading finished"
                            : ". " + juce::String (missed) + " clips changed before the reading finished";

    juce::ignoreUnused (appliedName);
    analysisNote = note;
    ++analysisNoteTicket;
    updateWorkBar();
}
