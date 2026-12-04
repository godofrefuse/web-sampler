#include "MainShared.h"

// MainComponent: Recording the page and taking downloads.

namespace
{
bool looksLikeMp3 (const juce::MemoryBlock& bytes)
{
    if (bytes.getSize() < 3)
        return false;

    const auto* data = static_cast<const juce::uint8*> (bytes.getData());
    if (data[0] == 'I' && data[1] == 'D' && data[2] == '3')
        return true;

    return data[0] == 0xff && (data[1] & 0xe0) == 0xe0;
}

// Moves the crop past silence at either end: 2 ms is kept before the first sound and
// 10 ms after the last. Quiet means 40 dB under the peak, and never louder than -50 dBFS.
void cropToSound (Clip& clip)
{
    if (clip.audio == nullptr || clip.sampleRate < 1000.0)
        return;

    const auto& audio = *clip.audio;
    const int total = audio.getNumSamples();
    const int channels = audio.getNumChannels();

    if (total < 64 || channels <= 0)
        return;

    float peak = 0.0f;

    for (int channel = 0; channel < channels; ++channel)
        peak = juce::jmax (peak, audio.getMagnitude (channel, 0, total));

    if (peak <= 0.0f)
        return;

    const float quiet = juce::jlimit (0.0003f, 0.003f, peak * 0.01f);
    const auto loud = [&] (int index)
    {
        for (int channel = 0; channel < channels; ++channel)
            if (std::abs (audio.getSample (channel, index)) > quiet)
                return true;

        return false;
    };

    int first = 0;

    while (first < total && ! loud (first))
        ++first;

    int last = total - 1;

    while (last > first && ! loud (last))
        --last;

    const int before = (int) std::lround (clip.sampleRate * 0.002);
    const int after = (int) std::lround (clip.sampleRate * 0.010);
    const int start = juce::jmax (0, first - before);
    const int end = juce::jmin (total, last + 1 + after);

    // Leave it alone unless at least 5 ms goes, and keep at least 10 ms of sound.
    const int skipped = start + (total - end);

    if (skipped < (int) std::lround (clip.sampleRate * 0.005) || end - start < (int) std::lround (clip.sampleRate * 0.010))
        return;

    clip.cropStart = start;
    clip.cropEnd = end;
}

void trimOneShot (juce::AudioBuffer<float>& buffer, double sampleRate)
{
    if (buffer.getNumSamples() < 32 || sampleRate <= 0.0)
        return;

    // Quiet enough that a decay or a room tail is kept (about -66 dB). The
    // silence before the hit keeps 20 ms; the end keeps 120 ms and fades out.
    constexpr float threshold = 0.0005f;
    const int pad = (int) std::round (sampleRate * 0.02);
    const int tailPad = (int) std::round (sampleRate * 0.12);
    int first = 0;
    int last = buffer.getNumSamples();

    auto loud = [&buffer, threshold] (int index)
    {
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            if (std::abs (buffer.getSample (channel, index)) >= threshold)
                return true;

        return false;
    };

    while (first < last && ! loud (first))
        ++first;

    while (last > first && ! loud (last - 1))
        --last;

    first = juce::jmax (0, first - pad);
    const bool cutEnd = last + tailPad < buffer.getNumSamples();
    last = juce::jmin (buffer.getNumSamples(), last + tailPad);

    if (last - first < 32 || (first == 0 && last == buffer.getNumSamples()))
        return;

    juce::AudioBuffer<float> trimmed (buffer.getNumChannels(), last - first);

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        trimmed.copyFrom (channel, 0, buffer, channel, first, last - first);

    if (cutEnd)
    {
        const int fade = juce::jmin (tailPad, trimmed.getNumSamples() / 2);
        trimmed.applyGainRamp (trimmed.getNumSamples() - fade, fade, 1.0f, 0.0f);
    }

    buffer.makeCopyOf (trimmed);
}

juce::String propertyText (const juce::DynamicObject& object, const char* name)
{
    return object.getProperty (name).toString();
}

// A play control's label is not part of the sample title.
juce::String sampleTitle (juce::String name)
{
    name = name.trim();
    const auto lower = name.toLowerCase();

    for (const char* word : { "play", "pause", "preview", "stop" })
    {
        const auto label = juce::String (word);

        if (! lower.startsWith (label) || name.length() <= label.length() + 1)
            continue;

        const auto next = name[label.length()];

        if (! juce::CharacterFunctions::isWhitespace (next)
            && juce::String (" :·•-|/").indexOfChar (next) < 0)
            continue;

        const auto rest = name.substring (label.length()).trimCharactersAtStart (" \t:·•-|/").trim();

        if (rest.length() >= 2)
            return rest;
    }

    return name;
}

} // namespace

// Mono, box-averaged down to about 8 kHz, at most the first two seconds.
// Enough to tell two different kicks apart, light enough to compare often.
static std::vector<float> waveformSketch (const juce::AudioBuffer<float>& audio, double rate)
{
    std::vector<float> out;
    const int total = audio.getNumSamples();
    const int channels = audio.getNumChannels();

    if (total <= 0 || channels <= 0 || rate <= 0.0)
        return out;

    const double step = juce::jmax (1.0, rate / 8000.0);
    const int count = juce::jmin ((int) ((double) total / step), 16000);
    out.resize ((size_t) juce::jmax (0, count), 0.0f);

    for (int i = 0; i < count; ++i)
    {
        const int first = (int) ((double) i * step);
        const int last = juce::jmin (total, juce::jmax (first + 1, (int) ((double) (i + 1) * step)));
        double sum = 0.0;

        for (int channel = 0; channel < channels; ++channel)
        {
            const float* data = audio.getReadPointer (channel);

            for (int sample = first; sample < last; ++sample)
                sum += (double) data[sample];
        }

        out[(size_t) i] = (float) (sum / (double) ((last - first) * channels));
    }

    return out;
}

// A file grab and the page's own player can deliver the same sound as two
// captures. Only a near-exact match in length and waveform drops the second,
// so two different short one-shots of the same length both get in.
static bool sameWaveform (const juce::AudioBuffer<float>& incoming, double incomingRate,
                          const juce::AudioBuffer<float>& have, double haveRate)
{
    if (incomingRate <= 0.0 || haveRate <= 0.0)
        return false;

    const double incomingSeconds = (double) incoming.getNumSamples() / incomingRate;
    const double haveSeconds = (double) have.getNumSamples() / haveRate;
    const double span = juce::jmax (incomingSeconds, haveSeconds);

    if (span <= 0.0 || std::abs (incomingSeconds - haveSeconds) > juce::jmax (0.03, span * 0.03))
        return false;

    const auto left = waveformSketch (incoming, incomingRate);
    const auto right = waveformSketch (have, haveRate);
    const int shortest = (int) juce::jmin (left.size(), right.size());

    if (shortest < 64)
        return false;

    const int maxShift = juce::jmin (240, shortest / 5); // up to 30 ms either way
    double best = 0.0;

    for (int shift = -maxShift; shift <= maxShift; ++shift)
    {
        const int leftStart = juce::jmax (0, -shift);
        const int rightStart = juce::jmax (0, shift);
        const int used = juce::jmin ((int) left.size() - leftStart, (int) right.size() - rightStart);

        if (used < shortest * 4 / 5)
            continue;

        double dot = 0.0, leftEnergy = 0.0, rightEnergy = 0.0;

        for (int i = 0; i < used; ++i)
        {
            const double x = left[(size_t) (leftStart + i)];
            const double y = right[(size_t) (rightStart + i)];
            dot += x * y;
            leftEnergy += x * x;
            rightEnergy += y * y;
        }

        if (leftEnergy < 1.0e-9 || rightEnergy < 1.0e-9)
            continue;

        best = juce::jmax (best, dot / std::sqrt (leftEnergy * rightEnergy));
    }

    return best >= 0.99;
}

void MainComponent::applySavePath()
{
    // The folder dialog takes focus, and that loss is delivered after the dialog
    // closes. Applying the old text then would put the path back.
    if (choosingFolder || choosingImport || choosingWork)
        return;

    auto text = savePath.getText().trim();

    if (text.startsWithChar ('"') && text.endsWithChar ('"') && text.length() > 1)
        text = text.substring (1, text.length() - 1).trim();

    if (text.isEmpty())
    {
        savePath.setText (outputFolder.getFullPathName(), juce::dontSendNotification);
        return;
    }

    const juce::File folder (text);
    if (folder == outputFolder)
        return;

    const auto created = folder.createDirectory();
    if (! created.wasOk() || ! folder.isDirectory())
    {
        savePath.setText (outputFolder.getFullPathName(), juce::dontSendNotification);
        setStatus ("Could not use that folder" + (created.getErrorMessage().isNotEmpty() ? ": " + created.getErrorMessage() : juce::String()));
        return;
    }

    outputFolder = folder;
    savePath.setText (outputFolder.getFullPathName(), juce::dontSendNotification);
    storeSaveFolder (outputFolder);
    setStatus ("Exporting clips to " + outputFolder.getFullPathName());
}

void MainComponent::setRecordingUi (bool on)
{
    recording = on;
    updatePreviewButton();
}

void MainComponent::toggleRecord()
{
    if (browser == nullptr)
    {
        setStatus ("The page is not ready to record yet");
        return;
    }

    if (recording)
    {
        setRecordingUi (false);
        recordingId.clear();
        browser->evaluateJavascript ("window.__bugSetRecord && window.__bugSetRecord(false, '');");
        updatePreviewButton();
        return;
    }

    setRecordingUi (true);
    setStatus (clipLengthLimit > 0.0 ? "Recording up to " + clipLengthName() + ". A waveform shows while audio is coming in."
                                     : "Recording. A waveform shows while audio is coming in.");

    const auto id = "rec-" + juce::Uuid().toDashedString();
    recordingId = id;
    const int seconds = clipLengthLimit > 0.0 ? (int) std::llround (clipLengthLimit) : 0;
    const auto script = "(function(){ if (typeof window.__bugSetRecord !== 'function') return 'missing';"
                        " if (typeof window.__bugSetMaxSeconds === 'function') window.__bugSetMaxSeconds(" + juce::String (seconds) + ");"
                        " window.__bugSetRecord(true, " + juce::JSON::toString (juce::var (id)) + "); return 'ok'; })()";

    browser->evaluateJavascript (script, [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::WebBrowserComponent::EvaluationResult& result)
    {
        if (safe == nullptr || ! safe->alive || ! safe->recording)
            return;

        const auto* value = result.getResult();

        if (value != nullptr && value->toString() == "ok")
            return;

        safe->setRecordingUi (false);
        safe->setStatus ("This page is not ready to record. Reload it and try again.");
    });
}

void MainComponent::handlePayload (const juce::var& payload)
{
    if (! alive)
        return;

    const juce::var* objectValue = &payload;
    juce::var parsed;

    if (payload.isString())
    {
        parsed = juce::JSON::parse (payload.toString());
        objectValue = &parsed;
    }

    auto* object = objectValue->getDynamicObject();
    if (object == nullptr)
        return;

    const auto op = propertyText (*object, "op");

    if (op == "begin" || op == "chunk")
    {
        if (op == "begin")
            noteBegin (*object);
        else
            noteChunk (*object);

        if (auto found = incoming.find (propertyText (*object, "id")); found != incoming.end())
            found->second.heardMs = juce::Time::getMillisecondCounter();
    }
    else if (op == "end")   noteEnd (*object);
    else if (op == "url")   noteUrl (*object);
    else if (op == "loading" || op == "loaded")
    {
        // The page downloads a sound before handing it over; the bar shows the whole wait.
        const auto id = propertyText (*object, "id");

        if (id.isEmpty())
            return;

        if (op == "loading")
            pageLoads[id] = sampleTitle (propertyText (*object, "name").trim());
        else
            pageLoads.erase (id);

        updateWorkBar();
    }
    else if (op == "info")  setStatus (propertyText (*object, "message"));
    else if (op == "screenshot") takeScreenshot();
    else if (op == "own")
    {
        const auto gainValue = object->getProperty ("gain");

        if (! gainValue.isDouble() && ! gainValue.isInt() && ! gainValue.isInt64())
            return;

        const auto value = (double) gainValue;

        if (value < 0.0 || value > 1.0)
            return;

        const bool playing = propertyBool (*object, "playing");

        // A frame with nothing playing must not cover a player that is.
        if (! playing && mediaOwnLive)
            return;

        mediaOwnGain = (float) value;
        mediaOwnLive = playing;

        if (matchPageVolume)
            applyClipGain();
    }
    else if (op == "find")  showFind();
    else if (op == "undo")  undoClipEdit();
    else if (op == "redo")  redoClipEdit();
    else if (op == "rename") quickRename();
    else if (op == "location") noteLiveLocation (propertyText (*object, "url"));
    else if (op == "direct")
    {
        if (! directTake())
            return;

        const auto page = propertyText (*object, "pageUrl").trim();
        const auto source = propertyText (*object, "sourceUrl").trim();
        const auto target = isFetchableLink (page) ? page : (isFetchableLink (source) ? source : juce::String());

        if (target.isNotEmpty())
            fetchLink (target, propertyText (*object, "description"));
    }
}

void MainComponent::noteBegin (const juce::DynamicObject& object)
{
    const auto id = propertyText (object, "id");
    if (id.isEmpty())
        return;

    auto& item = incoming[id];
    item.id = id;
    item.name = sampleTitle (propertyText (object, "name").trim());
    item.pageUrl = propertyText (object, "pageUrl");
    item.pageTitle = propertyText (object, "pageTitle");
    item.description = propertyText (object, "description").trim();
    item.sourceUrl = propertyText (object, "sourceUrl");
    item.format = propertyText (object, "format");
    item.mime = propertyText (object, "mime");
    item.sampleRate = (double) object.getProperty ("sampleRate");
    item.channels = (int) object.getProperty ("channels");
    item.frames = (juce::int64) object.getProperty ("frames");
    item.loop = propertyBool (object, "loop");

    if (item.name.isEmpty())
        item.name = "clip";

    if (indexOf (id) < 0)
    {
        Clip clip;
        clip.id = id;
        clip.name = item.name;
        clip.pageUrl = item.pageUrl;
        clip.pageTitle = item.pageTitle;
        clip.loop = item.loop;
        clip.status = "capturing";
        clip.sampleRate = item.sampleRate;
        clip.channels = item.channels;
        insertClip (0, std::move (clip));
        refresh();
        table.selectRow (0);
    }

    setStatus ("Capturing " + item.name);
    updateWorkBar();
}

void MainComponent::noteChunk (const juce::DynamicObject& object)
{
    const auto id = propertyText (object, "id");
    if (id.isEmpty())
        return;

    juce::MemoryOutputStream decoded;

    if (! juce::Base64::convertFromBase64 (decoded, propertyText (object, "b64")))
        return;

    auto& item = incoming[id];
    item.id = id;
    const auto seq = (int) object.getProperty ("seq");
    item.chunks[seq] = juce::MemoryBlock (decoded.getData(), decoded.getDataSize());
    appendLivePeaks (id, item.chunks[seq]);
    tryFinish (id);
}

void MainComponent::noteEnd (const juce::DynamicObject& object)
{
    const auto id = propertyText (object, "id");
    if (id.isEmpty())
        return;

    auto& item = incoming[id];
    item.id = id;
    item.ended = true;
    item.expected = (int) object.getProperty ("count");
    tryFinish (id);
}

void MainComponent::noteUrl (const juce::DynamicObject& object)
{
    Incoming meta;
    meta.id = propertyText (object, "id");
    meta.name = sampleTitle (propertyText (object, "name").trim());
    meta.pageUrl = propertyText (object, "pageUrl");
    meta.pageTitle = propertyText (object, "pageTitle");
    meta.description = propertyText (object, "description").trim();
    meta.sourceUrl = propertyText (object, "sourceUrl");
    meta.mime = propertyText (object, "mime");
    meta.loop = propertyBool (object, "loop");
    meta.format = "file";

    if (meta.id.isEmpty() || meta.sourceUrl.isEmpty())
        return;

    if (meta.name.isEmpty())
        meta.name = "clip";

    if (indexOf (meta.id) < 0)
    {
        Clip clip;
        clip.id = meta.id;
        clip.name = meta.name;
        clip.pageUrl = meta.pageUrl;
        clip.pageTitle = meta.pageTitle;
        clip.loop = meta.loop;
        clip.status = "downloading";
        insertClip (0, std::move (clip));
        refresh();
        table.selectRow (0);
    }

    setStatus ("Downloading " + meta.name);
    updateWorkBar();

    downloads.addJob (new FnJob ([safe = juce::Component::SafePointer<MainComponent> (this), meta]
    {
        juce::MemoryBlock bytes;
        juce::String error;
        juce::String headers = "User-Agent: Bug/0.1\r\n";

        if (meta.pageUrl.startsWith ("http"))
            headers += "Referer: " + meta.pageUrl + "\r\n";

        const auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                 .withConnectionTimeoutMs (20000)
                                 .withNumRedirectsToFollow (5)
                                 .withExtraHeaders (headers);
        auto stream = juce::URL (meta.sourceUrl).createInputStream (options);

        if (stream == nullptr)
            error = "Could not download the audio";
        else
            stream->readIntoMemoryBlock (bytes, 80 * 1024 * 1024);

        juce::MessageManager::callAsync ([safe, meta, bytes, error]
        {
            if (safe != nullptr)
                safe->finishDownload (meta, bytes, error);
        });
    }), true);
}

void MainComponent::cancelGrabs()
{
    // The page drops its own downloads; a link download is killed.
    if (browser != nullptr)
        browser->evaluateJavascript ("window.__bugCancelGrabs && window.__bugCancelGrabs();");

    pageLoads.clear();
    ++grabCancelCount;
    fetchInFlight = 0;
    fetchFraction = -1.0;
    fetchShownPercent = -1;
    directPendingUrl.clear();

    std::vector<juce::String> dropped;

    for (const auto& clip : clips)
    {
        const bool pageTake = clip.status == "capturing" && ! clip.id.startsWith ("in-");

        if (clip.status == "downloading" || pageTake)
            dropped.push_back (clip.id);

        if (pageTake)
            stopCapture (clip.id);
    }

    for (const auto& id : dropped)
        incoming.erase (id);

    if (! dropped.empty())
        removeClips (dropped);

    updateWorkBar();
    setStatus ("Stopped grabbing.");
}

void MainComponent::finishStalledTakes()
{
    const auto now = juce::Time::getMillisecondCounter();

    if (now - stallCheckMs < 1000)
        return;

    stallCheckMs = now;

    // A take sends chunks the whole time it plays and an end when it pauses. Fifteen
    // seconds of nothing means the page reloaded or moved on, so keep what arrived.
    juce::StringArray stalled;

    for (const auto& [id, item] : incoming)
        if (! item.done && ! item.ended && item.heardMs != 0 && now - item.heardMs > 15000)
            stalled.add (id);

    for (const auto& id : stalled)
    {
        auto& item = incoming[id];
        item.ended = true;
        item.expected = (int) item.chunks.size();
        tryFinish (id);
    }

    if (! stalled.isEmpty())
        updateWorkBar();
}

void MainComponent::tryFinish (const juce::String& id)
{
    auto found = incoming.find (id);
    if (found == incoming.end() || found->second.done || ! found->second.ended)
        return;

    auto& item = found->second;
    if (item.expected < 0 || (int) item.chunks.size() != item.expected)
        return;

    juce::MemoryBlock bytes;

    for (int seq = 0; seq < item.expected; ++seq)
    {
        const auto chunk = item.chunks.find (seq);
        if (chunk == item.chunks.end())
        {
            if (const int index = indexOf (id); index >= 0)
            {
                clips[(size_t) index].status = "incomplete capture";
                refresh();
            }
            item.done = true;
            return;
        }

        bytes.append (chunk->second.getData(), chunk->second.getSize());
    }

    item.done = true;
    item.chunks.clear();

    if (bytes.getSize() == 0)
    {
        if (const int index = indexOf (id); index >= 0)
        {
            clips[(size_t) index].status = "empty";
            refresh();
        }
        return;
    }

    if (item.format == "f32")
    {
        const int channels = juce::jlimit (0, 8, item.channels);
        const auto frameBytes = sizeof (float) * (size_t) channels;

        if (channels <= 0 || frameBytes == 0 || bytes.getSize() < frameBytes)
        {
            if (const int index = indexOf (id); index >= 0)
            {
                clips[(size_t) index].status = "could not read samples";
                refresh();
            }
            return;
        }

        const int frames = (int) (bytes.getSize() / frameBytes);
        auto audio = std::make_shared<juce::AudioBuffer<float>> (channels, frames);
        const auto* source = static_cast<const float*> (bytes.getData());

        for (int channel = 0; channel < channels; ++channel)
        {
            auto* dest = audio->getWritePointer (channel);
            for (int frame = 0; frame < frames; ++frame)
                dest[frame] = source[(size_t) frame * (size_t) channels + (size_t) channel];
        }

        item.bitDepth = 32;
        item.bitFloat = true;

        if (item.quality.isEmpty())
            item.quality = "Page audio " + shortSampleRate (item.sampleRate);

        publishAudio (item, std::move (audio), nullptr, {});
        return;
    }

    std::shared_ptr<juce::MemoryBlock> mp3;
    if (looksLikeMp3 (bytes) || item.mime.containsIgnoreCase ("mpeg") || item.mime.containsIgnoreCase ("mp3"))
        mp3 = std::make_shared<juce::MemoryBlock> (bytes);

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (
        std::make_unique<juce::MemoryInputStream> (bytes.getData(), (size_t) bytes.getSize(), true)));
    const int frameSamples = reader != nullptr && reader->getFormatName().containsIgnoreCase ("mp3")
                                 ? mp3FrameSamples (bytes.getData(), bytes.getSize())
                                 : 1152;
    const auto sampleCap = (juce::int64) 48000 * 60 * 60;
    auto audio = reader != nullptr ? readDecodedAudio (*reader, frameSamples, sampleCap) : nullptr;

    if (reader != nullptr && reader->getFormatName().containsIgnoreCase ("mp3"))
        trimMp3Gap (audio, bytes.getData(), bytes.getSize());

    if (reader == nullptr || audio == nullptr || reader->sampleRate <= 0.0)
    {
        if (const int index = indexOf (id); index >= 0)
        {
            clips[(size_t) index].status = "could not read audio";
            refresh();
        }
        return;
    }

    item.sampleRate = reader->sampleRate;
    item.bitDepth = (int) reader->bitsPerSample;
    item.bitFloat = reader->usesFloatingPointData;
    item.channels = audio->getNumChannels();
    item.quality = streamQuality (reader->getFormatName(), bytes.getSize(),
                                  (double) audio->getNumSamples() / reader->sampleRate,
                                  reader->sampleRate, item.bitDepth, item.bitFloat, item.sourceUrl);

    juce::String tagName = item.name;

    if (const int named = indexOf (item.id); named >= 0 && clips[(size_t) named].nameEdited)
        tagName = clips[(size_t) named].name;

    auto tags = readFileTags (bytes.getData(), bytes.getSize(), &reader->metadataValues, tagName);
    publishAudio (item, std::move (audio), std::move (mp3), std::move (tags));
}

void MainComponent::publishAudio (const Incoming& meta,
                                  std::shared_ptr<juce::AudioBuffer<float>> audio,
                                  std::shared_ptr<juce::MemoryBlock> mp3,
                                  std::vector<FileTag> fileTags)
{
    if (! alive || audio == nullptr || audio->getNumSamples() <= 0 || meta.sampleRate <= 0.0)
        return;

    auto trimmedToLimit = false;

    if (clipLengthLimit > 0.0 && meta.sampleRate > 0.0)
    {
        const int keep = juce::jlimit (1, audio->getNumSamples(), (int) std::llround (clipLengthLimit * meta.sampleRate));

        if (keep < audio->getNumSamples())
        {
            audio->setSize (audio->getNumChannels(), keep, true, true, true);
            mp3.reset();
            trimmedToLimit = true;
        }
    }

    double seconds = audio->getNumSamples() / meta.sampleRate;
    const bool fromLink = meta.id.startsWith ("fetch-");
    const auto kind = fromLink ? juce::String ("LINK") : kindFor (meta.loop, seconds);

    if (! fromLink && seconds > 0.0 && seconds <= 3.0)
    {
        trimOneShot (*audio, meta.sampleRate);
        seconds = audio->getNumSamples() / meta.sampleRate;
    }

    const int index = indexOf (meta.id);
    if (index < 0)
        return;

    const bool fromBrowser = meta.id.startsWith ("play-")
                          || meta.id.startsWith ("c")
                          || meta.id.startsWith ("u");

    if (fromBrowser)
    {
        juce::String keepId;

        for (int otherIndex = 0; otherIndex < (int) clips.size(); ++otherIndex)
        {
            if (otherIndex == index)
                continue;

            const auto& other = clips[(size_t) otherIndex];

            if (other.audio == nullptr || other.sampleRate <= 0.0)
                continue;

            if (! sameWaveform (*audio, meta.sampleRate, *other.audio, other.sampleRate))
                continue;

            keepId = other.id;
            break;
        }

        if (keepId.isNotEmpty())
        {
            clips.erase (clips.begin() + index);
            refresh();
            const int keep = indexOf (keepId);
            const auto keptName = keep >= 0 ? clips[(size_t) keep].name : juce::String();
            setStatus (keptName.isNotEmpty() ? "That sound is already in the list as \"" + keptName + "\". Play the next one."
                                             : juce::String ("That sound is already in the list. Play the next one."));

            if (keep >= 0)
                table.selectRow (keep);

            return;
        }
    }

    auto& clip = clips[(size_t) index];

    if (! clip.nameEdited && meta.name.isNotEmpty())
        clip.name = meta.name;
    clip.pageUrl = meta.pageUrl;
    clip.pageTitle = meta.pageTitle;
    clip.loop = meta.loop;
    clip.kind = kind;
    clip.sampleRate = meta.sampleRate;
    clip.bitDepth = meta.bitDepth;
    clip.bitFloat = meta.bitFloat;
    clip.quality = meta.quality.isNotEmpty() ? meta.quality
                 : meta.id.startsWith ("in-") ? "Recorded " + shortSampleRate (meta.sampleRate)
                                               : juce::String();
    clip.channels = audio->getNumChannels();
    clip.seconds = seconds;
    clip.audio = std::move (audio);
    clip.cropStart = 0;
    clip.cropEnd = clip.audio->getNumSamples();

    // A sound from a page or a download often carries silence from the encoder or the
    // site before and after it. The crop skips it so a loop starts on the sound.
    if (meta.pageUrl.isNotEmpty())
        cropToSound (clip);

    clip.overviewPeaks.clear();
    clip.originalMp3 = std::move (mp3);
    clip.fileTags = std::move (fileTags);

    // The page's description fills Description unless the file brought one.
    if (meta.description.isNotEmpty() && clipDescription (clip).isEmpty())
        upsertFieldTag (clip.fileTags, "Description", flattenTag (meta.description));

    clip.description = clip.name;
    measureBpm (clip);

    if (clip.pageTitle.isNotEmpty())
        clip.description += " | " + clip.pageTitle;
    if (clip.pageUrl.isNotEmpty())
        clip.description += " | " + clip.pageUrl;

    clip.status = "ready";
    refresh();

    const bool webSample = meta.id.startsWith ("play-")
                        || meta.id.startsWith ("c")
                        || meta.id.startsWith ("u");
    auto ready = (webSample ? "Sampling: " : "Ready: ")
               + clip.name + " (" + clip.kind + ", " + juce::String (clip.seconds, 2) + " s)";

    if (trimmedToLimit)
        ready += ". Kept the first " + clipLengthName() + ".";

    if (! storeClipList())
        ready += ". Could not store it for the next time you open " + appTitle() + ".";

    setStatus (ready);

    if (meta.id.startsWith ("rec-") || meta.id.startsWith ("play-") || meta.id.startsWith ("in-")
        || meta.id.startsWith ("u") || meta.id.startsWith ("c"))
        table.selectRow (index);
}

void MainComponent::finishDownload (Incoming meta, juce::MemoryBlock bytes, juce::String error)
{
    if (! alive)
        return;

    // Its row is gone: Stop or Remove dropped it while it downloaded.
    if (indexOf (meta.id) < 0)
        return;

    if (error.isNotEmpty() || bytes.getSize() == 0)
    {
        if (const int index = indexOf (meta.id); index >= 0)
        {
            clips[(size_t) index].status = error.isNotEmpty() ? error : "empty download";
            refresh();
        }
        setStatus (error.isNotEmpty() ? error : "Download was empty");
        return;
    }

    const auto id = meta.id;
    meta.format = "file";
    meta.ended = true;
    meta.expected = 1;
    meta.chunks[0] = std::move (bytes);
    incoming[id] = std::move (meta);
    tryFinish (id);
}
