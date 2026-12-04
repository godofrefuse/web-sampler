#include "MainShared.h"

// MainComponent: Effect routing, buses, bouncing, and the arrange view and its tracks.

int MainComponent::effectClipRow (int which) const
{
    if (which < 0 || which >= routeCount)
        return -1;

    const auto& route = effectRoute[which];

    if (route.bus >= 0)
        return -1;

    if (route.clipId.isNotEmpty())
    {
        for (int row = 0; row < (int) clips.size(); ++row)
            if (clips[(size_t) row].id == route.clipId)
                return row;

        return -1;
    }

    return activeRow();
}

bool MainComponent::effectFollowsClip (int which) const
{
    if (which < 0 || which >= routeCount)
        return true;

    return effectRoute[which].bus < 0 && effectRoute[which].clipId.isEmpty();
}

bool MainComponent::effectRoutesShare (int left, int right) const
{
    if (left < 0 || right < 0 || left >= routeCount || right >= routeCount)
        return false;

    const auto targetOf = [this] (const EffectRoute& route)
    {
        if (route.bus >= 0)
            return juce::String ("bus:") + juce::String (route.bus);

        if (route.clipId.isNotEmpty())
            return juce::String ("clip:") + route.clipId;

        const int row = activeRow();

        if (row >= 0 && row < (int) clips.size())
            return juce::String ("clip:") + clips[(size_t) row].id;

        return juce::String();
    };

    const auto leftId = targetOf (effectRoute[left]);
    const auto rightId = targetOf (effectRoute[right]);
    return leftId.isNotEmpty() && leftId == rightId;
}

void MainComponent::rememberRoute (int which)
{
    if (which < 0 || which >= routeCount)
        return;

    static const char* routeKey[] = { "routeEq", "routeFx", "routeDrive", "routeGlitch", "routeDyn", "routeArp" };
    static const char* pinKey[] = { "routeEqClips", "routeFxClips", "routeDriveClips", "routeGlitchClips", "routeDynClips", "routeArpClips" };
    const auto& route = effectRoute[which];
    juce::String stored;

    if (route.bus >= 0)
        stored = "bus:" + juce::String (route.bus);
    else if (route.clipId.isNotEmpty())
        stored = "clip:" + route.clipId;

    storeStringProperty (routeKey[which], stored);
    storeStringProperty (pinKey[which], route.pinned.joinIntoString ("|"));
}

void MainComponent::refreshRoutedPanel (int which)
{
    if (which == routeEq)
        refreshEqPanel();
    else if (which == routeFx)
        refreshFxPanel();
    else if (which == routeDrive)
        refreshDrivePanel();
    else if (which == routeGlitch)
        refreshGlitchPanel();
    else if (which == routeDyn)
    {
        refreshCompPanel();
        refreshLimitPanel();
        refreshDynamicsGate();
    }
    else if (which == routeArp)
        refreshArpPanel();
}

void MainComponent::refreshFollowingEffects()
{
    if (effectFollowsClip (routeEq))
        refreshEqPanel();

    if (effectFollowsClip (routeFx))
        refreshFxPanel();

    if (effectFollowsClip (routeGlitch))
        refreshGlitchPanel();

    if (effectFollowsClip (routeDyn))
    {
        refreshCompPanel();
        refreshLimitPanel();
        refreshDynamicsGate();
    }

    if (effectFollowsClip (routeDrive))
        refreshDrivePanel();

    if (effectFollowsClip (routeArp))
        refreshArpPanel();

    refreshClipTargets();
}

void MainComponent::pickEffectTarget (int which, const juce::String& id)
{
    if (which < 0 || which >= routeCount)
        return;

    auto& route = effectRoute[which];

    if (id.startsWith ("bus:"))
    {
        route.bus = juce::jlimit (0, effectBusCount - 1, id.fromFirstOccurrenceOf ("bus:", false, false).getIntValue());
        route.clipId.clear();
    }
    else if (id == "follow" || id.startsWith ("clip:"))
    {
        // The device works on the clip picked in the list; a clip named here is picked there.
        route.bus = -1;
        route.clipId.clear();
        route.pinned.clear();

        if (const auto clipId = id.fromFirstOccurrenceOf ("clip:", false, false); clipId.isNotEmpty())
            chooseClipById (clipId);
    }
    else
        return;

    rememberRoute (which);
    refreshRoutedPanel (which);
    refreshClipTargets();
}

// A clip dropped on a device: it is picked in the list, and the device works on it.
void MainComponent::pinEffectClip (int which, const juce::String& id)
{
    if (id.isEmpty())
        return;

    pickEffectTarget (which, "clip:" + id);
    chooseClipById (id, true);
}

void MainComponent::publishBus (int channel, bool reset)
{
    if (channel < 0 || channel >= effectBusCount)
        return;

    outputLevel.setBusRack (channel, busRack[channel], reset);
}

// One mixer channel's effects and Arp off. Their settings stay for On.
void MainComponent::busEffectsOff (int channel)
{
    auto& rack = busRack[channel];
    rack.eq.on = false;
    rack.fx.on = false;
    rack.fx.reverb.on = rack.fx.delay.on = rack.fx.chorus.on = false;
    rack.fx.harmony.on = false;
    rack.drive.on = false;
    rack.drive.color.ampOn = rack.drive.color.tapeOn = rack.drive.color.exciterOn = rack.drive.color.crushOn = false;
    rack.glitch.on = false;
    rack.comp.on = rack.comp.deEssOn = false;
    rack.limit.on = false;
    rack.arp.on = false;
    storeRack (channel);
    publishBus (channel, true);
}

void MainComponent::storeRack (int channel)
{
    if (channel < 0 || channel >= effectBusCount)
        return;

    const auto key = "rack" + juce::String (channel);
    storeStringProperty (key.toRawUTF8(), packBusRack (busRack[channel]));
}

void MainComponent::storeClipArps()
{
    juce::StringArray parts;

    for (const auto& entry : clipArps)
    {
        if (entry.id.isEmpty())
            continue;

        parts.add (entry.id + "="
                   + juce::String (entry.settings.on ? 1 : 0) + ","
                   + juce::String (entry.settings.pattern) + ","
                   + juce::String (entry.settings.rate) + ","
                   + juce::String (entry.settings.octaves) + ","
                   + juce::String (entry.settings.gate, 3));
    }

    storeStringProperty ("clipArps", parts.joinIntoString ("|"));
}

ArpSettings* MainComponent::findClipArp (const juce::String& id)
{
    for (auto& entry : clipArps)
        if (entry.id == id)
            return &entry.settings;

    return nullptr;
}

void MainComponent::loadBuses()
{
    clipArps = unpackClipArps (loadStringProperty ("clipArps"));

    for (int channel = 0; channel < effectBusCount; ++channel)
    {
        const auto key = "rack" + juce::String (channel);
        const auto packed = loadStringProperty (key.toRawUTF8());

        if (packed.isNotEmpty())
            unpackBusRack (packed, busRack[channel]);
    }

    const auto rack2 = loadStringProperty ("rack2");
    const auto rack4 = loadStringProperty ("rack4");

    if (rack2.isEmpty() && arpSettings.synth)
    {
        busRack[2].arp = arpSettings;
        busRack[2].arp.on = true;
        busRack[2].arp.sample = false;
        busRack[2].arp.synth = false;
        busRack[2].arp.sampler = false;
    }

    if (rack4.isEmpty() && arpSettings.sampler)
    {
        busRack[4].arp = arpSettings;
        busRack[4].arp.on = true;
        busRack[4].arp.sample = false;
        busRack[4].arp.synth = false;
        busRack[4].arp.sampler = false;
    }

    legacyArp = arpSettings;
    legacyArp.on = true;
    legacyArp.sample = true;
    legacySampleArp = arpSettings.sample && ! arpSettings.synth && ! arpSettings.sampler;
}

void MainComponent::loadRoutes()
{
    static const char* routeKey[] = { "routeEq", "routeFx", "routeDrive", "routeGlitch", "routeDyn", "routeArp" };
    static const char* pinKey[] = { "routeEqClips", "routeFxClips", "routeDriveClips", "routeGlitchClips", "routeDynClips", "routeArpClips" };

    for (int which = 0; which < routeCount; ++which)
    {
        auto& route = effectRoute[which];
        route.bus = -1;
        route.clipId.clear();
        route.pinned.clear();
        const auto stored = loadStringProperty (routeKey[which]);

        if (stored.startsWith ("bus:"))
            route.bus = juce::jlimit (0, effectBusCount - 1, stored.fromFirstOccurrenceOf ("bus:", false, false).getIntValue());

        // Effects that were on the Synth go to the Sampler, which plays in its place.
        if (route.bus == synthBus)
            route.bus = samplerBus;

        // A device once pinned to one clip now follows the clip picked in the list.
        juce::ignoreUnused (pinKey);
    }
}

void MainComponent::refreshArpPanel()
{
    const int bus = effectRoute[routeArp].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        arpPanel.setReading (busRack[bus].arp);
        return;
    }

    const int row = effectClipRow (routeArp);

    if (row >= 0 && row < (int) clips.size())
    {
        if (auto* found = findClipArp (clips[(size_t) row].id))
        {
            arpPanel.setReading (*found);
            return;
        }

        if (effectFollowsClip (routeArp) && legacySampleArp)
        {
            arpPanel.setReading (legacyArp);
            return;
        }
    }

    ArpSettings idle;
    idle.on = false;
    idle.sample = false;
    arpPanel.setReading (idle);
}

void MainComponent::beginGateEdit()
{
    if (applyingHistory || updatingGlitch || effectRoute[routeDyn].bus >= 0)
        return;

    const int row = effectClipRow (routeDyn);

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    auto& clip = clips[(size_t) row];

    if (historyArmed)
        commitClipHistory (clip);

    armClipHistory (clip);
}

void MainComponent::endGateEdit()
{
    const int bus = effectRoute[routeDyn].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        storeRack (bus);
        const auto& glitch = busRack[bus].glitch;
        setStatus (glitch.on && glitch.kind == 4 ? "Gate on " + juce::String (effectBusName (bus)) + "."
                                                 : "Gate off on " + juce::String (effectBusName (bus)) + ".");
        return;
    }

    const int row = effectClipRow (routeDyn);

    if (row < 0 || row >= (int) clips.size())
    {
        historyArmed = false;
        return;
    }

    auto& clip = clips[(size_t) row];
    commitClipHistory (clip);
    storeClipList();
    setStatus (clip.glitchOn && clip.glitchKind == 4 ? "Gate on." : "Gate off.");
}

void MainComponent::publishArp (bool resetState)
{
    ArpSettings sampleSettings;
    sampleSettings.on = false;
    sampleSettings.sample = false;

    if (playingRow >= 0 && playingRow < (int) clips.size())
    {
        if (auto* found = findClipArp (clips[(size_t) playingRow].id))
        {
            sampleSettings = *found;
            sampleSettings.sample = sampleSettings.on;
        }
        else if (legacySampleArp)
        {
            sampleSettings = legacyArp;
            sampleSettings.on = true;
            sampleSettings.sample = true;
        }
    }

    outputLevel.setArp (sampleSettings, resetState);

    const auto& synthArp = busRack[2].arp;
    const auto& pianoArp = busRack[3].arp;

    if (synthArp.on)
        keyboard.setArp (true, synthArp.pattern, synthArp.rate, synthArp.octaves, synthArp.gate);
    else
        keyboard.setArp (pianoArp.on, pianoArp.pattern, pianoArp.rate, pianoArp.octaves, pianoArp.gate);

    // The piano roll plays through the Sampler, so the Piano roll's arp runs there when the
    // Sampler has none of its own.
    // The Sampler's own arp takes the keys played on it; the Piano roll's takes only the roll's notes.
    const auto& samplerArp = busRack[4].arp.on ? busRack[4].arp : pianoArp;
    sampler.setArp (busRack[4].arp.on || pianoArp.on, samplerArp.pattern, samplerArp.rate, samplerArp.octaves, samplerArp.gate,
                    busRack[4].arp.on, pianoArp.on);

    // Drums, Seq, Looper, and Vocoder: the arp runs on what their bus plays.
    for (int channel : { 0, 1, 5, 6 })
        publishBus (channel, false);
}

void MainComponent::applyArpFromPanel (bool store)
{
    const auto shown = arpPanel.settings();
    const int bus = effectRoute[routeArp].bus;

    if (bus >= 0 && bus < effectBusCount)
    {
        auto& arp = busRack[bus].arp;
        arp.on = shown.on;
        arp.pattern = shown.pattern;
        arp.rate = shown.rate;
        arp.octaves = shown.octaves;
        arp.gate = shown.gate;
        arp.sample = false;
        arp.synth = false;
        arp.sampler = false;
    }
    else
    {
        const int row = effectClipRow (routeArp);

        if (row < 0 || row >= (int) clips.size())
            return;

        const auto id = clips[(size_t) row].id;
        ArpSettings* slot = findClipArp (id);

        if (slot == nullptr)
        {
            ClipArpState entry;
            entry.id = id;
            clipArps.push_back (entry);
            slot = &clipArps.back().settings;
        }

        *slot = shown;
        slot->on = shown.on;
        slot->sample = shown.on;
        slot->synth = false;
        slot->sampler = false;
    }

    publishArp (store);

    if (! store)
        return;

    if (bus >= 0)
        storeRack (bus);
    else
        storeClipArps();

    if (bus == 2 || bus == 3 || bus == 4 || bus < 0)
        setStatus (shown.on ? "Arp on." : "Arp off.");
    else
        setStatus ("Arp settings stay on " + juce::String (effectBusName (bus)) + ". Arp plays on the Sampler and a clip.");
}

juce::String MainComponent::addBouncedClip (const juce::String& baseName, juce::AudioBuffer<float> audio, double rate, bool announce)
{
    if (audio.getNumSamples() <= 0 || rate < 1000.0)
    {
        if (announce)
            setStatus ("Nothing to bounce.");

        return {};
    }

    const auto taken = [this] (const juce::String& candidate)
    {
        for (const auto& clip : clips)
            if (clip.name == candidate)
                return true;

        return false;
    };

    juce::String name = baseName;

    if (taken (name))
    {
        for (int suffix = 2; suffix < 100; ++suffix)
        {
            const auto next = baseName + " " + juce::String (suffix);

            if (! taken (next))
            {
                name = next;
                break;
            }
        }
    }

    Clip clip;
    clip.id = "bounce-" + juce::Uuid().toString();
    clip.name = name;
    clip.status = "ready";
    clip.sampleRate = rate;
    clip.bitDepth = 32;
    clip.bitFloat = true;
    clip.channels = juce::jmax (1, audio.getNumChannels());
    clip.seconds = (double) audio.getNumSamples() / rate;
    clip.kind = kindFor (false, clip.seconds);
    clip.audio = std::make_shared<juce::AudioBuffer<float>> (std::move (audio));
    clip.cropStart = 0;
    clip.cropEnd = clip.audio->getNumSamples();
    clip.description = name;
    measureBpm (clip);
    const int row = (int) clips.size();
    const auto id = clip.id;
    clips.push_back (std::move (clip));
    storeClipList();
    refresh();

    if (announce)
    {
        table.selectRow (row);
        revealClipRow (row);
        setStatus ("Bounced " + name + " to the clip list.");
    }

    return id;
}

void MainComponent::bounceSequenceClip()
{
    juce::AudioBuffer<float> audio;

    if (! drumRack.renderSequence (audio, metronomeBpm))
    {
        setStatus ("The sequence is empty.");
        return;
    }

    addBouncedClip ("Sequence", std::move (audio), 48000.0);
}

void MainComponent::bounceSequencePads()
{
    int made = 0;
    int silent = 0;
    int firstRow = -1;

    for (int pad = 0; pad < DrumRack::padCount; ++pad)
    {
        const int state = drumRack.sequencePadState (pad);

        if (state == 1)
        {
            ++silent;
            continue;
        }

        if (state != 2)
            continue;

        juce::AudioBuffer<float> audio;

        if (! drumRack.renderSequence (audio, metronomeBpm, pad))
            continue;

        const auto id = addBouncedClip (drumRack.sequencePadName (pad), std::move (audio), 48000.0, false);

        if (firstRow < 0)
            firstRow = indexOf (id);

        ++made;
    }

    if (made == 0 && silent == 0)
    {
        setStatus ("The sequence is empty.");
        return;
    }

    if (firstRow >= 0)
    {
        table.selectRow (firstRow);
        revealClipRow (firstRow);
    }

    if (made == 0)
        setStatus ("Those pads have steps and no sample.");
    else if (silent > 0)
        setStatus ("Bounced " + juce::String (made) + " pads. "
                   + juce::String (silent) + (silent == 1 ? " pad has" : " pads have")
                   + " steps and no sample.");
    else
        setStatus ("Bounced " + juce::String (made) + (made == 1 ? " pad" : " pads") + " to the clip list.");
}

void MainComponent::bounceSequenceMidi()
{
    if (! drumRack.hasSequence())
    {
        setStatus ("The sequence is empty.");
        return;
    }

    auto folder = outputFolder;

    if (! folder.isDirectory())
        folder = defaultClipFolder();

    if (! folder.createDirectory())
    {
        setStatus ("Could not create " + folder.getFullPathName());
        return;
    }

    juce::File file = folder.getChildFile ("Sequence.mid");

    for (int suffix = 2; file.existsAsFile() && suffix < 100; ++suffix)
        file = folder.getChildFile ("Sequence " + juce::String (suffix) + ".mid");

    juce::String error;

    if (! drumRack.exportSequenceMidi (file, (double) metronomeBpm, midiDrumBase.load(), error))
    {
        setStatus (error.isNotEmpty() ? error : "Could not write the sequence.");
        return;
    }

    setStatus ("Bounced MIDI to " + file.getFullPathName() + ".");
}

void MainComponent::bounceRollClip()
{
    juce::AudioBuffer<float> audio;

    if (! keyboard.bounceRoll (audio, 48000.0, metronomeBpm))
    {
        if (! keyboard.rollPlaysSampler() || ! keyboard.hasRollNotes())
            setStatus ("The piano roll is empty.");

        return;
    }

    addBouncedClip ("Piano Roll", std::move (audio), 48000.0);
}

void MainComponent::bounceRollMidi()
{
    if (! keyboard.hasRollNotes())
    {
        setStatus ("The piano roll is empty.");
        return;
    }

    auto folder = outputFolder;

    if (! folder.isDirectory())
        folder = defaultClipFolder();

    if (! folder.createDirectory())
    {
        setStatus ("Could not create " + folder.getFullPathName());
        return;
    }

    juce::File file = folder.getChildFile ("Piano Roll.mid");

    for (int suffix = 2; file.existsAsFile() && suffix < 100; ++suffix)
        file = folder.getChildFile ("Piano Roll " + juce::String (suffix) + ".mid");

    juce::String error;

    if (! keyboard.exportRollMidi (file, (double) metronomeBpm, error))
    {
        setStatus (error.isNotEmpty() ? error : "Could not write the piano roll.");
        return;
    }

    setStatus ("Bounced MIDI to " + file.getFullPathName() + ".");
}

void MainComponent::publishArrange()
{
    ArrangeSlot slots[arrangeVoiceCap];
    int count = 0;
    int perTrack[arrangeTracks] {};

    for (const auto& region : arrangeRegions)
    {
        if (count >= arrangeVoiceCap)
            break;

        const int row = indexOf (region.clipId);

        if (row < 0)
            continue;

        const auto& clip = clips[(size_t) row];

        if (clip.audio == nullptr || clip.sampleRate < 1000.0)
            continue;

        const int track = juce::jlimit (0, arrangeTracks - 1, region.track);

        if (perTrack[track] >= arrangePerTrack)
            continue;

        ++perTrack[track];
        const int start = keptStart (clip);
        const int end = keptEnd (clip);
        auto& slot = slots[count++];
        slot.used = true;
        slot.audio = clip.audio;
        slot.rate = clip.sampleRate;
        slot.startBeat = juce::jmax (0.0, region.startBeat);
        slot.cropStart = start;
        slot.cropEnd = end;
        slot.track = track;
        slot.durationSeconds = (double) juce::jmax (0, end - start) / clip.sampleRate;
    }

    outputLevel.setArrange (slots, count);
    outputLevel.setArrangeGains (trackGain);
    outputLevel.setArrangeLoop (arrangeLoop);
    outputLevel.setArrangeLoopRange (arrangeLoopFrom, arrangeLoopTo);

    bool anySolo = false;

    for (int track = 0; track < arrangeTracks; ++track)
        if (trackSolo[track])
            anySolo = true;

    bool audible[arrangeTracks];

    for (int track = 0; track < arrangeTracks; ++track)
        audible[track] = ! trackMute[track] && (! anySolo || trackSolo[track]);

    outputLevel.setArrangeAudible (audible);
    outputLevel.setArrangeMono (trackMono);
    outputLevel.setArrangeInserts (trackInsert);
}

void MainComponent::readArrangeRegions (const juce::Array<juce::var>* rows)
{
    if (rows == nullptr)
        return;

    for (const auto& item : *rows)
    {
        auto* object = item.getDynamicObject();

        if (object == nullptr)
            continue;

        ArrangeRegion region;
        region.id = object->getProperty ("id").toString();
        region.clipId = object->getProperty ("clip").toString();
        region.name = object->getProperty ("name").toString();
        region.track = juce::jlimit (0, arrangeTracks - 1, (int) object->getProperty ("track"));
        region.startBeat = juce::jmax (0.0, (double) object->getProperty ("beat"));

        if (region.id.isEmpty() || region.clipId.isEmpty())
            continue;

        if (region.name.isEmpty())
            region.name = "clip";

        arrangeRegions.push_back (region);
    }
}

void MainComponent::loadArrange()
{
    arrangeRegions.clear();
    const auto stored = loadStringProperty ("arrange");

    if (stored.isEmpty())
        return;

    const auto parsed = juce::JSON::parse (stored);
    const auto readFlags = [this] (const juce::Array<juce::var>* rows, bool* dest)
    {
        if (rows == nullptr)
            return;

        for (int track = 0; track < arrangeTracks && track < rows->size(); ++track)
            dest[track] = (bool) (*rows)[track];
    };

    if (auto* rows = parsed.getArray())
    {
        readArrangeRegions (rows);
        return;
    }

    auto* root = parsed.getDynamicObject();

    if (root == nullptr)
        return;

    if (auto* rows = root->getProperty ("regions").getArray())
        readArrangeRegions (rows);

    readFlags (root->getProperty ("mute").getArray(), trackMute);
    readFlags (root->getProperty ("solo").getArray(), trackSolo);
    readFlags (root->getProperty ("mono").getArray(), trackMono);
    readFlags (root->getProperty ("arm").getArray(), trackArm);
    arrangeLoopFrom = juce::jmax (0.0, (double) root->getProperty ("loopFrom"));
    arrangeLoopTo = juce::jmax (0.0, (double) root->getProperty ("loopTo"));

    const auto readLayer = [] (const juce::var& value, FxLayer& layer)
    {
        auto* object = value.getDynamicObject();

        if (object == nullptr)
            return;

        layer.on = (bool) object->getProperty ("on");
        layer.type = (int) object->getProperty ("type");
        layer.mix = (float) (double) object->getProperty ("mix");
        layer.a = (float) (double) object->getProperty ("a");
        layer.b = (float) (double) object->getProperty ("b");

        if (object->hasProperty ("more"))
            layer.unpackMore (object->getProperty ("more").toString());
    };

    if (auto* tools = root->getProperty ("tools").getArray())
    {
        for (int track = 0; track < arrangeTracks && track < tools->size(); ++track)
        {
            auto* object = (*tools)[track].getDynamicObject();

            if (object == nullptr)
                continue;

            auto& item = trackInsert[track];

            if (auto* eq = object->getProperty ("eq").getDynamicObject())
            {
                item.eq.on = (bool) eq->getProperty ("on");

                if (auto* points = eq->getProperty ("points").getArray())
                {
                    for (int band = 0; band < eqPointCount && band < points->size(); ++band)
                    {
                        auto* point = (*points)[band].getDynamicObject();

                        if (point == nullptr)
                            continue;

                        item.eq.point[band].on = (bool) point->getProperty ("on");
                        item.eq.point[band].type = juce::jlimit (0, 5, (int) point->getProperty ("type"));
                        item.eq.point[band].hz = (float) (double) point->getProperty ("hz");
                        item.eq.point[band].gainDb = juce::jlimit (-eqMaxGainDb, eqMaxGainDb, (float) (double) point->getProperty ("gain"));
                        item.eq.point[band].q = (float) (double) point->getProperty ("q");
                    }
                }
            }

            readLayer (object->getProperty ("reverb"), item.fx.reverb);
            readLayer (object->getProperty ("delay"), item.fx.delay);
            readLayer (object->getProperty ("chorus"), item.fx.chorus);

            if (auto* fx = object->getProperty ("fx").getDynamicObject())
            {
                readLayer (fx->getProperty ("reverb"), item.fx.reverb);
                readLayer (fx->getProperty ("delay"), item.fx.delay);
                readLayer (fx->getProperty ("chorus"), item.fx.chorus);
            }

            if (auto* glitch = object->getProperty ("glitch").getDynamicObject())
            {
                item.glitch.on = (bool) glitch->getProperty ("on");
                item.glitch.kind = (int) glitch->getProperty ("kind");
                item.glitch.a = (float) (double) glitch->getProperty ("a");
                item.glitch.b = (float) (double) glitch->getProperty ("b");

                if (glitch->hasProperty ("c"))
                    item.glitch.c = juce::jlimit (0.0f, 1.0f, (float) (double) glitch->getProperty ("c"));

                if (glitch->hasProperty ("style"))
                {
                    item.glitch.style = juce::jlimit (0, glitchCrushStyleCount - 1, (int) glitch->getProperty ("style"));
                    item.glitch.filter = juce::jlimit (0, glitchCrushFilterCount - 1, (int) glitch->getProperty ("filter"));
                    item.glitch.tone = juce::jlimit (0.0f, 1.0f, (float) (double) glitch->getProperty ("tone"));
                    item.glitch.mix = juce::jlimit (0.0f, 1.0f, (float) (double) glitch->getProperty ("mix"));
                }

                if (glitch->hasProperty ("steps"))
                    item.glitch.steps = (juce::int64) glitch->getProperty ("steps");
            }

            if (auto* comp = object->getProperty ("comp").getDynamicObject())
            {
                item.comp.on = (bool) comp->getProperty ("on");
                item.comp.thresholdDb = (float) (double) comp->getProperty ("threshold");
                item.comp.ratio = (float) (double) comp->getProperty ("ratio");
                item.comp.attackMs = (float) (double) comp->getProperty ("attack");
                item.comp.releaseMs = (float) (double) comp->getProperty ("release");
                item.comp.makeupDb = (float) (double) comp->getProperty ("gain");
            }

            if (auto* limit = object->getProperty ("limit").getDynamicObject())
            {
                item.limit.on = (bool) limit->getProperty ("on");
                item.limit.thresholdDb = (float) (double) limit->getProperty ("threshold");
                item.limit.releaseMs = (float) (double) limit->getProperty ("release");
                item.limit.ceilingDb = (float) (double) limit->getProperty ("ceiling");
            }

            if (auto* drive = object->getProperty ("drive").getDynamicObject())
            {
                item.drive.on = (bool) drive->getProperty ("on");
                item.drive.drive = (float) (double) drive->getProperty ("drive");
                item.drive.filter = (float) (double) drive->getProperty ("filter");
                item.drive.mix = (float) (double) drive->getProperty ("mix");
            }

            if (auto* arp = object->getProperty ("arp").getDynamicObject())
            {
                item.arp.on = (bool) arp->getProperty ("on");
                item.arp.pattern = juce::jlimit (0, arpPatternCount - 1, (int) arp->getProperty ("pattern"));
                item.arp.rate = juce::jlimit (0, arpRateCount - 1, (int) arp->getProperty ("rate"));
                item.arp.octaves = juce::jlimit (1, 4, arp->hasProperty ("octaves") ? (int) arp->getProperty ("octaves") : 2);
                item.arp.gate = arp->hasProperty ("gate") ? (float) juce::jlimit (0.15, 1.0, (double) arp->getProperty ("gate")) : 0.7f;
            }
        }
    }
}

void MainComponent::storeArrange()
{
    juce::Array<juce::var> rows;

    for (const auto& region : arrangeRegions)
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("id", region.id);
        object->setProperty ("clip", region.clipId);
        object->setProperty ("name", region.name);
        object->setProperty ("track", region.track);
        object->setProperty ("beat", region.startBeat);
        rows.add (juce::var (object));
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("regions", rows);
    juce::Array<juce::var> mute, solo, mono, arm;

    for (int track = 0; track < arrangeTracks; ++track)
    {
        mute.add (trackMute[track]);
        solo.add (trackSolo[track]);
        mono.add (trackMono[track]);
        arm.add (trackArm[track]);
    }

    root->setProperty ("mute", mute);
    root->setProperty ("solo", solo);
    root->setProperty ("mono", mono);
    root->setProperty ("arm", arm);
    root->setProperty ("loopFrom", arrangeLoopFrom);
    root->setProperty ("loopTo", arrangeLoopTo);
    juce::Array<juce::var> tools;

    for (int track = 0; track < arrangeTracks; ++track)
    {
        const auto& item = trackInsert[track];
        auto* one = new juce::DynamicObject();
        auto* eq = new juce::DynamicObject();
        eq->setProperty ("on", item.eq.on);
        juce::Array<juce::var> points;

        for (int band = 0; band < eqPointCount; ++band)
        {
            const auto& point = item.eq.point[band];
            auto* storedPoint = new juce::DynamicObject();
            storedPoint->setProperty ("on", point.on);
            storedPoint->setProperty ("type", point.type);
            storedPoint->setProperty ("hz", point.hz);
            storedPoint->setProperty ("gain", point.gainDb);
            storedPoint->setProperty ("q", point.q);
            points.add (juce::var (storedPoint));
        }

        eq->setProperty ("points", points);
        one->setProperty ("eq", juce::var (eq));
        const auto writeLayer = [] (const FxLayer& layer)
        {
            auto* stored = new juce::DynamicObject();
            stored->setProperty ("on", layer.on);
            stored->setProperty ("type", layer.type);
            stored->setProperty ("mix", layer.mix);
            stored->setProperty ("a", layer.a);
            stored->setProperty ("b", layer.b);
            stored->setProperty ("more", layer.packMore());
            return juce::var (stored);
        };
        auto* fx = new juce::DynamicObject();
        fx->setProperty ("reverb", writeLayer (item.fx.reverb));
        fx->setProperty ("delay", writeLayer (item.fx.delay));
        fx->setProperty ("chorus", writeLayer (item.fx.chorus));
        one->setProperty ("fx", juce::var (fx));
        auto* glitch = new juce::DynamicObject();
        glitch->setProperty ("on", item.glitch.on);
        glitch->setProperty ("kind", item.glitch.kind);
        glitch->setProperty ("a", item.glitch.a);
        glitch->setProperty ("b", item.glitch.b);
        glitch->setProperty ("c", item.glitch.c);
        glitch->setProperty ("style", item.glitch.style);
        glitch->setProperty ("filter", item.glitch.filter);
        glitch->setProperty ("tone", item.glitch.tone);
        glitch->setProperty ("mix", item.glitch.mix);
        glitch->setProperty ("steps", item.glitch.steps);
        one->setProperty ("glitch", juce::var (glitch));
        auto* comp = new juce::DynamicObject();
        comp->setProperty ("on", item.comp.on);
        comp->setProperty ("threshold", item.comp.thresholdDb);
        comp->setProperty ("ratio", item.comp.ratio);
        comp->setProperty ("attack", item.comp.attackMs);
        comp->setProperty ("release", item.comp.releaseMs);
        comp->setProperty ("gain", item.comp.makeupDb);
        one->setProperty ("comp", juce::var (comp));
        auto* limit = new juce::DynamicObject();
        limit->setProperty ("on", item.limit.on);
        limit->setProperty ("threshold", item.limit.thresholdDb);
        limit->setProperty ("release", item.limit.releaseMs);
        limit->setProperty ("ceiling", item.limit.ceilingDb);
        one->setProperty ("limit", juce::var (limit));
        auto* drive = new juce::DynamicObject();
        drive->setProperty ("on", item.drive.on);
        drive->setProperty ("drive", item.drive.drive);
        drive->setProperty ("filter", item.drive.filter);
        drive->setProperty ("mix", item.drive.mix);
        one->setProperty ("drive", juce::var (drive));
        auto* arp = new juce::DynamicObject();
        arp->setProperty ("on", item.arp.on);
        arp->setProperty ("pattern", item.arp.pattern);
        arp->setProperty ("rate", item.arp.rate);
        arp->setProperty ("octaves", item.arp.octaves);
        arp->setProperty ("gate", item.arp.gate);
        one->setProperty ("arp", juce::var (arp));
        tools.add (juce::var (one));
    }

    root->setProperty ("tools", tools);
    storeStringProperty ("arrange", juce::JSON::toString (juce::var (root)));
}

void MainComponent::toggleArrange()
{
    if (outputLevel.isArrangePlaying())
        outputLevel.stopArrange();
    else
    {
        publishArrange();
        outputLevel.setArrangeLoop (arrangeLoop);
        outputLevel.setArrangePlaying (true);
    }

    refreshArrangeButton();

    if (arrangeView != nullptr)
        arrangeView->repaint();
}

void MainComponent::stopArrange()
{
    if (arrangeRecording)
        finishArrangeRecord();

    outputLevel.stopArrange();
    refreshArrangeButton();

    if (arrangeView != nullptr)
        arrangeView->repaint();
}

void MainComponent::toggleTrackArm (int track)
{
    if (track < 0 || track >= arrangeTracks)
        return;

    trackArm[track] = ! trackArm[track];
    storeArrange();
}

void MainComponent::toggleTrackMute (int track)
{
    if (track < 0 || track >= arrangeTracks)
        return;

    trackMute[track] = ! trackMute[track];
    storeArrange();
    publishArrange();
}

void MainComponent::toggleTrackSolo (int track)
{
    if (track < 0 || track >= arrangeTracks)
        return;

    trackSolo[track] = ! trackSolo[track];
    storeArrange();
    publishArrange();
}

void MainComponent::toggleTrackMono (int track)
{
    if (track < 0 || track >= arrangeTracks)
        return;

    trackMono[track] = ! trackMono[track];
    storeArrange();
    publishArrange();
}

void MainComponent::openTrackTool (int track, int tool)
{
    if (track < 0 || track >= arrangeTracks || tool < 0 || tool >= arrangeToolCount)
        return;

    const bool editing = arrangeEditTrack == track && arrangeEditTool == tool;

    if (! trackInsert[track].toolOn (tool))
        setTrackTool (track, tool, true);
    else if (editing)
        setTrackTool (track, tool, false);
    else
    {
        arrangeEditTrack = track;
        arrangeEditTool = tool;

        if (arrangeView != nullptr)
            arrangeView->refreshTools();
    }
}

void MainComponent::setTrackTool (int track, int tool, bool on)
{
    if (track < 0 || track >= arrangeTracks || tool < 0 || tool >= arrangeToolCount)
        return;

    auto& item = trackInsert[track];

    switch (tool)
    {
        case 0:
            item.eq.on = on;

            if (on)
            {
                bool anyPoint = false;

                for (int band = 0; band < eqPointCount; ++band)
                    if (item.eq.point[band].on)
                        anyPoint = true;

                if (! anyPoint)
                    item.eq.point[3].on = true;
            }
            break;

        case 1:
            if (! on)
            {
                item.fx.reverb.on = false;
                item.fx.delay.on = false;
                item.fx.chorus.on = false;
            }
            else if (! item.fx.reverb.on && ! item.fx.delay.on && ! item.fx.chorus.on)
            {
                item.fx.reverb.on = true;
                item.fx.reverb.mix = 0.28f;
                item.fx.reverb.a = 0.55f;
                item.fx.reverb.b = 0.35f;
                item.fx.reverb.type = 0;
            }
            break;

        case 2:
            item.glitch.on = on;

            if (on && (item.glitch.kind < 1 || item.glitch.kind > 4))
                item.glitch.kind = 1;
            break;

        case 3:
            item.comp.on = on;
            break;

        case 4:
            item.limit.on = on;
            break;

        case 5:
            item.drive.on = on;
            break;

        case 6:
            item.arp.on = on;

            if (on)
            {
                item.arp.pattern = juce::jlimit (0, arpPatternCount - 1, item.arp.pattern);
                item.arp.rate = juce::jlimit (0, arpRateCount - 1, item.arp.rate);
                item.arp.octaves = juce::jlimit (1, 4, item.arp.octaves);
                item.arp.gate = juce::jlimit (0.15f, 1.0f, item.arp.gate);
            }
            break;

        default:
            return;
    }

    arrangeEditTrack = track;
    arrangeEditTool = on ? tool : -1;
    storeArrange();
    publishArrange();

    if (arrangeView != nullptr)
        arrangeView->refreshTools();

    const char* names[] = { "EQ", "FX", "Glitch", "Comp", "Limit", "Drive", "Arp" };
    setStatus ("Track " + juce::String (track + 1) + " " + names[tool]
               + (item.toolOn (tool) ? " on." : " off."));
}

void MainComponent::editTrackKnob (int knob, float value)
{
    if (arrangeEditTrack < 0 || arrangeEditTrack >= arrangeTracks)
        return;

    auto& item = trackInsert[arrangeEditTrack];

    if (arrangeEditTool == 0)
    {
        const int band = juce::jlimit (0, eqPointCount - 1, arrangeEqPoint);
        auto& point = item.eq.point[band];

        if (knob == 0)
            point.hz = trackHzFromNorm (value);
        else if (knob == 1)
            point.gainDb = value;
        else if (knob == 2)
            point.q = value;
    }
    else if (arrangeEditTool == 1)
    {
        const int layer = juce::jlimit (0, 2, arrangeFxLayer);
        FxLayer* chosen = layer == 1 ? &item.fx.delay : layer == 2 ? &item.fx.chorus : &item.fx.reverb;

        if (knob == 0)
            chosen->mix = value;
        else if (knob == 1)
            chosen->a = value;
        else if (knob == 2)
            chosen->b = value;
    }
    else if (arrangeEditTool == 2)
    {
        if (knob == 0)
            item.glitch.a = value;
        else if (knob == 1)
            item.glitch.b = value;
    }
    else if (arrangeEditTool == 3)
    {
        if (knob == 0)
            item.comp.thresholdDb = value;
        else if (knob == 1)
            item.comp.ratio = value;
        else if (knob == 2)
            item.comp.attackMs = value;
        else if (knob == 3)
            item.comp.releaseMs = value;
        else if (knob == 4)
            item.comp.makeupDb = value;
    }
    else if (arrangeEditTool == 4)
    {
        if (knob == 0)
            item.limit.thresholdDb = value;
        else if (knob == 1)
            item.limit.releaseMs = value;
        else if (knob == 2)
            item.limit.ceilingDb = value;
    }
    else if (arrangeEditTool == 5)
    {
        if (knob == 0)
            item.drive.drive = value;
        else if (knob == 1)
            item.drive.filter = value;
        else if (knob == 2)
            item.drive.mix = value;
    }
    else if (arrangeEditTool == 6)
    {
        if (knob == 0)
            item.arp.pattern = juce::jlimit (0, arpPatternCount - 1, juce::roundToInt (value));
        else if (knob == 1)
            item.arp.rate = juce::jlimit (0, arpRateCount - 1, juce::roundToInt (value));
        else if (knob == 2)
            item.arp.octaves = juce::jlimit (1, 4, juce::roundToInt (value));
        else if (knob == 3)
            item.arp.gate = juce::jlimit (0.15f, 1.0f, value);
    }

    publishArrange();
}

void MainComponent::commitTrackTools()
{
    storeArrange();
}

void MainComponent::setArrangeLoopRange (double from, double to, bool store)
{
    arrangeLoopFrom = juce::jmax (0.0, juce::jmin (from, to));
    arrangeLoopTo = juce::jmax (arrangeLoopFrom, juce::jmax (from, to));
    arrangeLoop = true;
    outputLevel.setArrangeLoop (true);
    outputLevel.setArrangeLoopRange (arrangeLoopFrom, arrangeLoopTo);

    if (! store)
        return;

    storeFlag ("arrangeLoop", true);
    storeArrange();
}

bool MainComponent::arrangeTrackHasAudio (int track) const
{
    for (const auto& region : arrangeRegions)
    {
        if (track >= 0 && region.track != track)
            continue;

        const int row = indexOf (region.clipId);

        if (row >= 0 && clips[(size_t) row].audio != nullptr)
            return true;
    }

    return false;
}

void MainComponent::drainArrange()
{
    if (! arrangeRecording)
        return;

    const int ready = inputTap.fifo.getNumReady();

    if (ready <= 0)
        return;

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    inputTap.fifo.prepareToRead (ready, start1, size1, start2, size2);

    const int ch = juce::jlimit (1, 2, inputChannels);
    const auto take = [&] (int start, int size)
    {
        if (size <= 0)
            return;

        const int have = arrangeTakeSamples;
        const int need = have + size;

        // Doubles as it grows, so a long take is copied a handful of times, not every few ticks.
        if (arrangeTake.getNumSamples() < need || arrangeTake.getNumChannels() < ch)
            arrangeTake.setSize (ch, need + juce::jmax (4096, have), true, true, true);

        for (int channel = 0; channel < ch; ++channel)
            arrangeTake.copyFrom (channel, have, inputTap.ring, channel, start, size);

        arrangeTakeSamples = need;
    };

    take (start1, size1);
    take (start2, size2);
    inputTap.fifo.finishedRead (size1 + size2);
}

int MainComponent::commitArrangeLayer()
{
    drainArrange();

    if (arrangeTakeSamples <= 0 || inputRate < 1000.0)
    {
        arrangeTakeSamples = 0;
        return 0;
    }

    bool room = false;

    for (int track = 0; track < arrangeTracks; ++track)
    {
        if (! trackArm[track])
            continue;

        int onTrack = 0;

        for (const auto& region : arrangeRegions)
            if (region.track == track)
                ++onTrack;

        if (onTrack < arrangePerTrack)
            room = true;
    }

    if (! room)
    {
        arrangeTakeSamples = 0;
        return -1;
    }

    const int ch = juce::jlimit (1, 2, inputChannels);
    juce::AudioBuffer<float> audio (ch, arrangeTakeSamples);

    for (int channel = 0; channel < ch; ++channel)
        audio.copyFrom (channel, 0, arrangeTake, channel, 0, arrangeTakeSamples);

    arrangeTakeSamples = 0;
    const auto id = addBouncedClip ("Track", std::move (audio), inputRate, false);

    if (id.isEmpty())
        return 0;

    const int row = indexOf (id);
    const auto name = row >= 0 ? clips[(size_t) row].name : juce::String ("Track");
    int placed = 0;

    for (int track = 0; track < arrangeTracks; ++track)
    {
        if (! trackArm[track])
            continue;

        int onTrack = 0;

        for (const auto& region : arrangeRegions)
            if (region.track == track)
                ++onTrack;

        if (onTrack >= arrangePerTrack)
            continue;

        ArrangeRegion region;
        region.id = "arr-" + juce::Uuid().toString();
        region.clipId = id;
        region.name = name;
        region.track = track;
        region.startBeat = arrangeRecordBeat;
        arrangeRegions.push_back (region);
        ++placed;
    }

    storeArrange();
    publishArrange();

    if (arrangeView != nullptr)
        arrangeView->repaint();

    return placed > 0 ? placed : 0;
}

void MainComponent::beginArrangeRecord()
{
    if (arrangeRecording)
    {
        finishArrangeRecord();
        return;
    }

    if (inputRecording || recording)
    {
        setStatus ("Already recording. Press Stop to finish.");
        return;
    }

    bool armed = false;

    for (int track = 0; track < arrangeTracks; ++track)
        if (trackArm[track])
            armed = true;

    if (! armed)
    {
        setStatus ("Arm a track with R, then Rec.");
        return;
    }

    if (isResample (preferredInput) || (preferredInput.isEmpty() && ! recordDesktopAudio))
    {
        setStatus ("Pick a microphone or Desktop Audio, arm a track, then Rec.");
        return;
    }

    startInputRecording();

    if (! inputRecording)
        return;

    const auto discarded = inputTakeId;
    inputTakeId.clear();
    inputRecording = false;
    inputSamples = 0;

    if (playingRow >= 0 && playingRow < (int) clips.size()
        && clips[(size_t) playingRow].id == discarded)
        stopPreview();

    selectionKeepsPlayback = true;
    const int leftover = indexOf (discarded);

    if (leftover >= 0 && clips[(size_t) leftover].status == "capturing")
    {
        clips.erase (clips.begin() + (size_t) leftover);
        refresh();
        updateWaveform();
    }

    selectionKeepsPlayback = false;
    arrangeTake.setSize (juce::jmax (1, inputChannels), 0);
    arrangeTakeSamples = 0;
    arrangeRecording = true;
    const bool ranged = arrangeLoopTo > arrangeLoopFrom + 0.25;
    arrangeRecordBeat = ranged ? arrangeLoopFrom : outputLevel.arrangePlayhead();
    outputLevel.locateArrange (arrangeRecordBeat);
    publishArrange();
    outputLevel.setArrangeLoop (arrangeLoop);
    outputLevel.setArrangePlaying (true);
    arrangeLastHead = arrangeRecordBeat;
    startTimerHz (30);
    setStatus ("Recording into the armed tracks. Press Rec or Stop to keep the take.");
    refreshArrangeButton();

    if (arrangeView != nullptr)
        arrangeView->repaint();
}

void MainComponent::finishArrangeRecord (bool keep)
{
    if (! arrangeRecording)
        return;

    const int placed = keep ? commitArrangeLayer() : 0;
    arrangeRecording = false;
    arrangeTakeSamples = 0;
    inputTap.active = false;
    inputTap.paused = false;
    stopDesktopCapture();
    const auto closeError = closeInputDevice();
    setVolumeTarget (false);
    keepVocoderInput();
    updatePreviewButton();

    if (keep)
    {
        if (closeError.isNotEmpty())
            setStatus (closeError);
        else if (placed > 0)
            setStatus ("Recorded the armed tracks.");
        else if (placed < 0)
            setStatus ("Armed tracks are full.");
        else
            setStatus ("Nothing was recorded.");
    }

    refreshArrangeButton();

    if (arrangeView != nullptr)
        arrangeView->repaint();
}

void MainComponent::toggleArrangeRecord()
{
    if (arrangeRecording)
        finishArrangeRecord();
    else
        beginArrangeRecord();
}

bool MainComponent::handleExportCommand (int result)
{
    if (result == 48)
    {
        exportArrange (-1);
        return true;
    }

    if (result == 49)
    {
        exportArrange (-2);
        return true;
    }

    if (result >= 50 && result < 50 + arrangeTracks)
    {
        exportArrange (result - 50);
        return true;
    }

    return false;
}

void MainComponent::refreshArrangeButton()
{
    arrangeButton.setToggleState (arrangeOpen || outputLevel.isArrangePlaying(), juce::dontSendNotification);
}

juce::AudioBuffer<float> MainComponent::renderArrangeBuffer (int onlyTrack) const
{
    const double tempo = juce::jlimit (20.0, 300.0, metronomeBpm);
    const double secondsPerBeat = 60.0 / tempo;
    double from = 0.0;
    double to = (double) juce::jmax (1, meterBeats) * 4.0 / (double) juce::jmax (1, meterUnit) * 4.0;

    for (const auto& region : arrangeRegions)
    {
        const int row = indexOf (region.clipId);

        if (row < 0 || clips[(size_t) row].audio == nullptr || clips[(size_t) row].sampleRate < 1000.0)
            continue;

        const auto& clip = clips[(size_t) row];
        const double seconds = (double) juce::jmax (0, keptEnd (clip) - keptStart (clip)) / clip.sampleRate;
        to = juce::jmax (to, region.startBeat + seconds / secondsPerBeat);
    }

    if (arrangeLoop && arrangeLoopTo > arrangeLoopFrom + 0.25)
    {
        from = arrangeLoopFrom;
        to = arrangeLoopTo;
    }

    const int total = juce::jmax (1, (int) std::llround ((to - from) * secondsPerBeat * 48000.0));
    const bool oneTrack = onlyTrack >= 0 && onlyTrack < arrangeTracks;
    const bool monoFile = oneTrack && trackMono[onlyTrack];
    juce::AudioBuffer<float> mixed (monoFile ? 1 : 2, total);
    mixed.clear();
    bool anySolo = false;

    for (int track = 0; track < arrangeTracks; ++track)
        if (trackSolo[track])
            anySolo = true;

    const auto shapeTrack = [&] (juce::AudioBuffer<float>& audio, int track)
    {
        const auto& insert = trackInsert[track];
        applyArpBuffer (audio, 48000.0, insert.arp, tempo);
        applyEqBuffer (audio, 48000.0, insert.eq);
        applyDriveBuffer (audio, 48000.0, insert.drive);
        applyCompBuffer (audio, 48000.0, insert.comp);
        applyFxBuffer (audio, 48000.0, insert.fx, tempo);
        applyGlitchBuffer (audio, 48000.0, insert.glitch, tempo);
        applyLimitBuffer (audio, 48000.0, insert.limit);

        if (trackMono[track] && audio.getNumChannels() > 1)
        {
            float* left = audio.getWritePointer (0);
            float* right = audio.getWritePointer (1);

            for (int sample = 0; sample < audio.getNumSamples(); ++sample)
            {
                const float mid = 0.5f * (left[sample] + right[sample]);
                left[sample] = mid;
                right[sample] = mid;
            }
        }

        const float amount = trackGain[track];

        if (std::abs (amount - 1.0f) > 0.0005f)
            audio.applyGain (amount);
    };

    for (int track = 0; track < arrangeTracks; ++track)
    {
        if (oneTrack && track != onlyTrack)
            continue;

        const bool audible = ! trackMute[track] && (! anySolo || trackSolo[track]);

        if (! oneTrack && ! audible)
            continue;

        if (trackGain[track] <= 0.0005f)
            continue;

        juce::AudioBuffer<float> dry (2, total);
        dry.clear();
        bool heard = false;

        for (const auto& region : arrangeRegions)
        {
            if (region.track != track)
                continue;

            const int row = indexOf (region.clipId);

            if (row < 0 || clips[(size_t) row].audio == nullptr)
                continue;

            const auto& clip = clips[(size_t) row];
            const int cropA = keptStart (clip);
            const int cropB = keptEnd (clip);
            heard = true;

            for (int sample = 0; sample < total; ++sample)
            {
                const double beat = from + (double) sample / 48000.0 / secondsPerBeat;
                const double into = (beat - region.startBeat) * secondsPerBeat;

                if (into < 0.0)
                    continue;

                const int readAt = cropA + (int) (into * clip.sampleRate);

                if (readAt < cropA || readAt >= cropB || readAt >= clip.audio->getNumSamples())
                    continue;

                const float left = clip.audio->getSample (0, readAt);
                const float right = clip.audio->getNumChannels() > 1 ? clip.audio->getSample (1, readAt) : left;
                const float sampleL = trackMono[track] ? 0.5f * (left + right) : left;
                const float sampleR = trackMono[track] ? sampleL : right;
                dry.addSample (0, sample, sampleL);
                dry.addSample (1, sample, sampleR);
            }
        }

        if (! heard)
            continue;

        shapeTrack (dry, track);

        for (int sample = 0; sample < total; ++sample)
        {
            if (monoFile)
                mixed.addSample (0, sample, dry.getSample (0, sample));
            else
            {
                mixed.addSample (0, sample, dry.getSample (0, sample));
                mixed.addSample (1, sample, dry.getSample (1, sample));
            }
        }
    }

    return mixed;
}

void MainComponent::exportArrange (int mode)
{
    if (choosingDrum || choosingFolder || choosingImport || choosingWork)
        return;

    if (! arrangeTrackHasAudio (mode >= 0 ? mode : -1))
    {
        setStatus (mode >= 0 ? "That track is empty." : "The arrangement is empty.");
        return;
    }

    choosingDrum = true;
    const auto title = mode >= 0 ? "Export track " + juce::String (mode + 1)
                                  : (mode == -2 ? juce::String ("Export arrange tracks") : juce::String ("Export arrangement"));
    chooser = std::make_shared<juce::FileChooser> (title, outputFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<MainComponent> (this), mode] (const juce::FileChooser& dialog)
                          {
                              if (safe == nullptr)
                                  return;

                              safe->choosingDrum = false;
                              const auto folder = dialog.getResult();

                              if (folder == juce::File() || ! folder.createDirectory())
                                  return;

                              const auto writeOne = [&] (int track, const juce::String& fileName)
                              {
                                  auto audio = safe->renderArrangeBuffer (track);
                                  auto file = folder.getChildFile (fileName);
                                  juce::String error;

                                  if (! writeWavFile (file, audio, 48000.0, 24, {}, error))
                                  {
                                      safe->setStatus (error.isNotEmpty() ? error : "Could not write " + fileName);
                                      return false;
                                  }

                                  return true;
                              };

                              if (mode >= 0)
                              {
                                  if (writeOne (mode, "Track " + juce::String (mode + 1) + ".wav"))
                                      safe->setStatus ("Exported track " + juce::String (mode + 1) + ".");

                                  return;
                              }

                              if (mode == -2)
                              {
                                  int written = 0;

                                  for (int track = 0; track < arrangeTracks; ++track)
                                  {
                                      if (! safe->arrangeTrackHasAudio (track))
                                          continue;

                                      if (writeOne (track, "Track " + juce::String (track + 1) + ".wav"))
                                          ++written;
                                  }

                                  if (written > 0)
                                      safe->setStatus ("Exported " + juce::String (written) + " tracks.");

                                  return;
                              }

                              if (writeOne (-1, "Arrange.wav"))
                              {
                                  const bool ranged = safe->arrangeLoop && safe->arrangeLoopTo > safe->arrangeLoopFrom + 0.25;
                                  safe->setStatus (ranged ? "Exported the looped arrangement."
                                                         : "Exported the arrangement.");
                              }
                          });
}

int MainComponent::mixerStripHeight() const
{
    return mixerTracks ? 530 : 318;
}

MainComponent::BeatPanel::BeatPanel()
{
    setOpaque (true);
    styleMetaButton (powerButton);
    powerButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    powerButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    powerButton.setMouseClickGrabsKeyboardFocus (false);
    powerButton.setClickingTogglesState (true);
    powerButton.setToggleState (true, juce::dontSendNotification);
    powerButton.onClick = [this]
    {
        powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");

        if (onPower)
            onPower (powerButton.getToggleState());
    };
    addAndMakeVisible (powerButton);
    powerButton.setTooltip ("Turn the Looper on or off. Off, it is silent; the beat and its layers stay.");
    styleMetaButton (playButton);
    styleMetaButton (loopButton);
    playButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    playButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    loopButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    loopButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    playButton.setMouseClickGrabsKeyboardFocus (false);
    loopButton.setMouseClickGrabsKeyboardFocus (false);
    loopButton.setClickingTogglesState (true);
    loopButton.setToggleState (true, juce::dontSendNotification);
    playButton.setEnabled (false);
    loopButton.setEnabled (false);
    playButton.onClick = [this] { if (onPlay) onPlay(); };
    loopButton.onClick = [this] { if (onLoop) onLoop (loopButton.getToggleState()); };
    addAndMakeVisible (playButton);
    addAndMakeVisible (loopButton);

    nameLabel.setText ("Drop a beat or a clip to loop", juce::dontSendNotification);
    nameLabel.setFont (juce::FontOptions (14.5f));
    nameLabel.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
    nameLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    nameLabel.setJustificationType (juce::Justification::centred);
    nameLabel.setMinimumHorizontalScale (1.0f);
    nameLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (nameLabel);

    timeLabel.setFont (juce::FontOptions (14.5f));
    timeLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
    timeLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    timeLabel.setJustificationType (juce::Justification::centredLeft);
    timeLabel.setInterceptsMouseClicks (false, false);
    timeLabel.setVisible (false);
    addAndMakeVisible (timeLabel);
    startTimerHz (10);
}
