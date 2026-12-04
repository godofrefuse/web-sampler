#include "MainShared.h"

// MainComponent: Pitch, sample edits, clip volume, playback requests, and the looper and filter.

juce::AudioBuffer<float> pitchShiftBuffer (const juce::AudioBuffer<float>& input, double ratio)
{
    if (input.getNumSamples() < 2 || input.getNumChannels() < 1 || std::abs (ratio - 1.0) < 1.0e-4)
        return input;

    const int inSamples = input.getNumSamples();
    const int outSamples = juce::jmax (1, (int) std::llround ((double) inSamples / ratio));
    juce::AudioBuffer<float> out (input.getNumChannels(), outSamples);

    for (int channel = 0; channel < input.getNumChannels(); ++channel)
    {
        const float* source = input.getReadPointer (channel);
        float* dest = out.getWritePointer (channel);

        for (int index = 0; index < outSamples; ++index)
        {
            const double at = (double) index * ratio;
            const int left = juce::jlimit (0, inSamples - 1, (int) at);
            const int right = juce::jmin (left + 1, inSamples - 1);
            const float mix = (float) (at - (double) left);
            dest[index] = source[left] + (source[right] - source[left]) * mix;
        }
    }

    return out;
}

void applySamplePan (juce::AudioBuffer<float>& audio, float pan)
{
    pan = juce::jlimit (-1.0f, 1.0f, pan);

    if (std::abs (pan) < 0.0005f || audio.getNumSamples() <= 0 || audio.getNumChannels() <= 0)
        return;

    if (audio.getNumChannels() == 1)
    {
        const int count = audio.getNumSamples();
        audio.setSize (2, count, true, true, true);
        audio.copyFrom (1, 0, audio, 0, 0, count);
    }

    audio.applyGain (0, 0, audio.getNumSamples(), juce::jmin (1.0f, 1.0f - pan));

    if (audio.getNumChannels() > 1)
        audio.applyGain (1, 0, audio.getNumSamples(), juce::jmin (1.0f, 1.0f + pan));
}

// Brings a clip up to the output rate before Play, the way the browser resamples.
// Without it the transport steps between samples with a straight line, which
// leaves a gritty edge on transients. Only upsampling: this filter does not
// remove the top end a lower rate cannot hold, and the transport's own does.
// Long clips skip it so Play still starts at once.
static juce::AudioBuffer<float> resampleForPlayback (const juce::AudioBuffer<float>& input, double inputRate, double outputRate)
{
    // Up or down, so the clip plays exactly as the browser would. A very long
    // clip keeps the player's own converter so Play stays quick.
    if (input.getNumSamples() < 2 || inputRate < 1000.0 || outputRate < 1000.0 || std::abs (inputRate - outputRate) < 1.0
        || input.getNumSamples() > (int) (inputRate * 180.0))
        return input;

    return resampleHq (input, inputRate, outputRate);
}

void MainComponent::beginClipPitchEdit()
{
    if (applyingHistory)
        return;

    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].status == "capturing")
        return;

    if (historyArmed)
        commitClipHistory (clips[(size_t) row]);

    armClipHistory (clips[(size_t) row]);
}

void MainComponent::setClipPitch (int semis)
{
    if (applyingHistory)
        return;

    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size())
        return;

    auto& clip = clips[(size_t) row];

    if (clip.audio == nullptr || clip.status == "capturing")
        return;

    semis = juce::jlimit (-24, 24, semis);

    if (clip.pitch == semis)
        return;

    clip.pitch = semis;

    if (playingRow == row)
        retunePlayingClip();

    refreshTuner();
}

void MainComponent::commitClipPitchEdit()
{
    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size())
    {
        historyArmed = false;
        return;
    }

    auto& clip = clips[(size_t) row];
    commitClipHistory (clip);
    storeClipList();
    juce::String text = "Pitch ";

    if (clip.pitch > 0)
        text += "+";

    text += juce::String (clip.pitch) + " st.";
    setStatus (text);
}

void MainComponent::applySampleEdit (DrumRack::SampleEdit edit)
{
    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size())
        return;

    auto& clip = clips[(size_t) row];

    if (clip.audio == nullptr || clip.status == "capturing")
        return;

    edit.pitch = juce::jlimit (-24, 24, edit.pitch);
    edit.fine = juce::jlimit (-100.0f, 100.0f, edit.fine);
    edit.volume = juce::jlimit (0.0f, 1.0f, edit.volume);
    edit.attack = juce::jlimit (0.0f, 2.0f, edit.attack);
    edit.decay = juce::jlimit (0.0f, 2.0f, edit.decay);
    edit.sustain = juce::jlimit (0.0f, 1.0f, edit.sustain);
    edit.release = juce::jlimit (0.0f, 2.0f, edit.release);
    edit.length = juce::jlimit (0.05f, 1.0f, edit.length);
    edit.low = juce::jlimit (0.0f, 1.0f, edit.low);
    edit.high = juce::jlimit (0.0f, 1.0f, edit.high);
    edit.pan = juce::jlimit (-1.0f, 1.0f, edit.pan);
    edit.width = juce::jlimit (0.0f, 2.0f, edit.width);

    // Any edit made while Edit is off turns it back on.
    clip.editOff = false;
    clip.editStash.clear();

    const bool pitchChanged = clip.pitch != edit.pitch || clip.fine != edit.fine;
    clip.editVolume = edit.volume;
    clip.editAttack = edit.attack;
    clip.editDecay = edit.decay;
    clip.editSustain = edit.sustain;
    clip.editRelease = edit.release;
    clip.editLength = edit.length;
    clip.editLow = edit.low;
    clip.editHigh = edit.high;
    clip.editPan = edit.pan;
    clip.editWidth = edit.width;
    clip.editReverse = edit.reverse;
    clip.pitch = edit.pitch;
    clip.fine = edit.fine;
    refreshClipVolume();

    if (playingRow != row)
        return;

    const int full = juce::jmax (1, keptEnd (clip) - playingOrigin);
    playingLength = juce::jmax (1, (int) std::llround ((double) full * (double) clip.editLength));
    pushClipFades();
    pushClipEditGain();
    pushClipPan();

    if (pitchChanged)
        retunePlayingClip();
    else
        pushClipEnvelope();
}

void MainComponent::setClipEditOn (bool on)
{
    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].audio == nullptr
        || clips[(size_t) row].status == "capturing" || clips[(size_t) row].editOff == ! on)
        return;

    beginClipPitchEdit();

    if (on)
    {
        const auto kept = sampleEditFromText (clips[(size_t) row].editStash);
        applySampleEdit (kept);
    }
    else
    {
        const auto kept = sampleEditText (drumRack.clipEdit());
        applySampleEdit (DrumRack::SampleEdit {});
        clips[(size_t) row].editOff = true;
        clips[(size_t) row].editStash = kept;
    }

    commitSampleEdit();
    refreshClipShape();
    drumRack.refreshEdit();
    setStatus (on ? "Edit on." : "Edit off: the clip plays as it was. On brings the edits back.");
}

void MainComponent::commitSampleEdit()
{
    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size())
    {
        historyArmed = false;
        return;
    }

    commitClipHistory (clips[(size_t) row]);
    storeClipList();
    updateWaveform();
    drumRack.refreshEdit();
}

int MainComponent::clipVolumeRow() const
{
    const auto usable = [this] (int row)
    {
        return row >= 0 && row < (int) clips.size() && clips[(size_t) row].audio != nullptr
            && clips[(size_t) row].status != "capturing";
    };

    // The list selection first; with nothing selected, the clip in the wave, then the one playing.
    if (usable (activeRow()))
        return activeRow();

    if (waveformClipId.isNotEmpty() && ! waveformClipId.startsWith ("pad-") && usable (indexOf (waveformClipId)))
        return indexOf (waveformClipId);

    return usable (playingRow) ? playingRow : -1;
}

void MainComponent::refreshClipShape()
{
    // A pad's sample on the wave: the Mono tick is that pad's.
    if (wavePad >= 0 && ! waveSampler && ! waveBeat)
    {
        clipPanBar.setEnabled (false);
        clipPanBar.setValue (0.0f);
        waveform.setMono (drumRack.padMono (wavePad), true);
        showClipWidth (false, 1.0f);
        return;
    }

    const int row = activeRow();
    const bool ready = row >= 0 && row < (int) clips.size() && clips[(size_t) row].audio != nullptr
                       && clips[(size_t) row].status != "capturing" && ! waveSampler && ! waveBeat && wavePad < 0;
    clipPanBar.setEnabled (ready);
    clipPanBar.setValue (ready ? clips[(size_t) row].editPan : 0.0f);
    waveform.setMono (ready && clips[(size_t) row].mono, ready);
    showClipWidth (ready && clips[(size_t) row].mono, ready ? juce::jmax (1.0f, clips[(size_t) row].editWidth) : 1.0f);
}

void MainComponent::showClipWidth (bool wanted, float width)
{
    clipWidthBar.setValue (width);

    if (wanted == clipWidthWanted)
        return;

    clipWidthWanted = wanted;
    resized();
}

void MainComponent::refreshClipVolume()
{
    // The bar is the output (Master). Past 0 dB, from the Mixer, it shows full.
    clipVolumeDial.setValue (juce::jmin (1.0, masterVolume), juce::dontSendNotification);
    clipVolumeDial.setDimmed (masterVolume <= 0.0005);
}

void MainComponent::setMasterVolume (double gain, bool store)
{
    masterVolume = juce::jlimit (0.0, (double) mixerMaxGain, gain);
    outputLevel.setMasterGain ((float) masterVolume);

    if (mixerPanel != nullptr)
        mixerPanel->syncFromOwner();

    refreshClipVolume();

    if (store)
        storeUnitProperty ("masterVolume", (float) masterVolume, mixerMaxGain);
}

void MainComponent::setClipVolume (float volume)
{
    volume = juce::jlimit (0.0f, 1.0f, volume);

    if (wavePad >= 0)
    {
        if (! clipVolumeEditing)
        {
            clipVolumeEditing = true;
            clipVolumeOnPad = true;
            drumRack.beginEdit();
        }

        if (volume > 0.0005f)
            clipVolumeHeld = volume;

        drumRack.setVolume (wavePad, volume);
        drumRack.refreshEdit();
        refreshClipVolume();
        return;
    }

    // The wave shows the Sampler's sample, so the bar is the Sampler's Level.
    if (waveSampler)
    {
        if (volume > 0.0005f)
            clipVolumeHeld = volume;

        sampler.setLevel (volume);
        refreshClipVolume();
        return;
    }

    const int row = clipVolumeRow();

    if (row < 0)
    {
        refreshClipVolume();
        return;
    }

    auto& clip = clips[(size_t) row];

    if (! clipVolumeEditing)
    {
        clipVolumeEditing = true;
        clipVolumeOnPad = false;
        clipVolumeId = clip.id;

        if (historyArmed)
            commitClipHistory (clip);

        armClipHistory (clip);
    }

    if (volume > 0.0005f)
        clipVolumeHeld = volume;

    clip.editVolume = volume;

    if (playingRow == row)
        pushClipEditGain();

    drumRack.refreshEdit();
    refreshClipVolume();
}

void MainComponent::finishClipVolume()
{
    if (! clipVolumeEditing)
        return;

    clipVolumeEditing = false;

    if (clipVolumeOnPad)
    {
        drumRack.endEdit();
        return;
    }

    const int row = indexOf (clipVolumeId);
    clipVolumeId.clear();

    if (row < 0)
    {
        historyArmed = false;
        return;
    }

    commitClipHistory (clips[(size_t) row]);
    storeClipList();
    drumRack.refreshEdit();
}

void MainComponent::toggleClipVolumeMute()
{
    const float now = (float) clipVolumeDial.getValue();

    if (now > 0.0005f)
        clipVolumeHeld = now;

    setClipVolume (now > 0.0005f ? 0.0f : (clipVolumeHeld > 0.0005f ? clipVolumeHeld : 1.0f));
    finishClipVolume();
}

void MainComponent::retunePlayingClip()
{
    if (playingRow < 0 || playingRow >= (int) clips.size() || readerSource == nullptr)
        return;

    const auto& clip = clips[(size_t) playingRow];

    if (clip.sampleRate < 1000.0)
        return;

    const double ratio = clipPitchRatio (clip);
    const double next = ratio > 0.0 ? ratio : 1.0;
    const double previous = playingPitchRatio > 0.0 ? playingPitchRatio : 1.0;
    const bool playing = transport.isPlaying();
    const double pos = transport.getCurrentPosition() * previous / next;
    const auto* reader = readerSource->getAudioFormatReader();
    const double sourceRate = reader != nullptr && reader->sampleRate > 0.0 ? reader->sampleRate : clip.sampleRate;
    setClipSource (readerSource.get(), sourceRate * next);
    transport.setPosition (juce::jmax (0.0, pos));
    playingPitchRatio = next;
    outputLevel.setArpSource (clip.audio, clip.sampleRate, keptStart (clip), keptEnd (clip), (float) next);
    pushClipEnvelope();

    if (playing)
        transport.start();
}

ExportRequest MainComponent::clipRequest (const Clip& clip) const
{
    ExportRequest request;

    auto exported = croppedAudio (clip);

    if (clipRetuned (clip))
        exported = pitchShiftBuffer (exported, clipPitchRatio (clip));

    if (clip.editLength < 0.999f)
    {
        const int kept = juce::jmax (1, (int) std::llround ((double) exported.getNumSamples()
                                                           * (double) juce::jlimit (0.05f, 1.0f, clip.editLength)));

        if (kept < exported.getNumSamples())
            exported.setSize (exported.getNumChannels(), kept, true, true, true);
    }

    // The same straight fades the preview plays, over the length that is heard.
    {
        const double ratio = clipRetuned (clip) ? clipPitchRatio (clip) : 1.0;
        const int total = exported.getNumSamples();
        const int fadeIn = juce::jlimit (0, total, (int) std::llround ((double) clip.fadeIn / ratio));
        const int fadeOut = juce::jlimit (0, total, (int) std::llround ((double) clip.fadeOut / ratio));

        for (int index = 0; index < total && (fadeIn > 0 || fadeOut > 0); ++index)
        {
            float gain = 1.0f;

            if (index < fadeIn)
                gain = (float) (index + 1) / (float) fadeIn;

            if (total - index <= fadeOut)
                gain = juce::jmin (gain, (float) (total - index) / (float) fadeOut);

            if (gain < 1.0f)
                for (int channel = 0; channel < exported.getNumChannels(); ++channel)
                    exported.setSample (channel, index, exported.getSample (channel, index) * gain);
        }
    }

    // Edit's envelope on top of the fades, in seconds of what is heard.
    if (clip.editAttack > 0.0005f || clip.editRelease > 0.0005f || clip.editSustain < 0.999f)
    {
        const double rate = clip.sampleRate > 0.0 ? clip.sampleRate : 48000.0;
        const int total = exported.getNumSamples();
        const int attack = (int) std::llround (clip.editAttack * rate);
        const int decay = (int) std::llround (clip.editDecay * rate);
        const int release = (int) std::llround (clip.editRelease * rate);

        for (int index = 0; index < total; ++index)
        {
            const float gain = clipEnvelopeGain (index, total, attack, decay, clip.editSustain, release);

            if (gain < 0.9999f)
                for (int channel = 0; channel < exported.getNumChannels(); ++channel)
                    exported.setSample (channel, index, exported.getSample (channel, index) * gain);
        }
    }

    if (clip.editVolume < 0.999f)
        exported.applyGain (clip.editVolume);

    // Width: a Mono clip is made mono first, so Width can open it back out; then it stays stereo.
    if (std::abs (clip.editWidth - 1.0f) >= 0.001f)
    {
        if (clip.mono && exported.getNumChannels() > 1)
        {
            const int samples = exported.getNumSamples();
            exported.addFrom (0, 0, exported, 1, 0, samples);
            exported.applyGain (0, 0, samples, 0.5f);
            exported.copyFrom (1, 0, exported, 0, 0, samples);
        }

        applyStereoWidth (exported, clip.sampleRate, clip.editWidth);
    }

    applySamplePan (exported, clip.editPan);

    bool eqBandsOn = false;

    for (int band = 0; band < eqPointCount; ++band)
        if (clip.eqOn && clip.eqPointOn[band])
            eqBandsOn = true;

    const bool driveActive = (clip.driveOn && clip.driveAmount > 0.001f && clip.driveMix > 0.001f) || clip.color.active();
    request.audio = std::make_shared<juce::AudioBuffer<float>> (std::move (exported));
    request.originalMp3 = (cropIsActive (clip) || clipRetuned (clip) || clip.editVolume < 0.999f || clip.editLength < 0.999f
                              || std::abs (clip.editPan) >= 0.0005f || std::abs (clip.editWidth - 1.0f) >= 0.001f
                              || clip.fadeIn > 0 || clip.fadeOut > 0
                              || clip.editAttack > 0.0005f || clip.editRelease > 0.0005f || clip.editSustain < 0.999f
                              || clip.fxReverbOn || clip.fxDelayOn || clip.fxChorusOn
                              || (clip.glitchOn && clip.glitchKind >= 1) || clip.compOn
                              || eqBandsOn || driveActive || clip.limitOn
                              || (arpSettings.on && arpSettings.sample)
                              || (clip.eqOn && (clip.eqLowHz >= 20.0f || clip.eqHighHz >= 1000.0f)))
                              ? std::shared_ptr<juce::MemoryBlock>()
                              : clip.originalMp3;
    request.sampleRate = clip.sampleRate;
    request.name = clip.name;
    request.description = clip.description;
    request.pageUrl = clip.pageUrl;
    request.format = currentFormat();
    const int bits = depthBox.getSelectedId();
    request.bitsPerSample = bits == 16 || bits == 32 ? bits : 24;
    const int rateId = rateBox.getSelectedId();
    request.outputSampleRate = rateId <= 1 ? 0.0 : (double) rateId;
    request.normalize = clip.normalize;
    // A Mono clip widened past 1 keeps the stereo Width made of it.
    request.mono = clip.mono && clip.editWidth <= 1.001f;
    request.spread = clip.spread;
    request.dither = (ExportDither) juce::jlimit (0, 3, clip.dither);
    request.rolloffLow = 0.0f;
    request.rolloffHigh = 0.0f;
    request.rolloffCurve = clip.eqCurve;
    request.eqBands = false;

    for (int band = 0; band < eqPointCount; ++band)
    {
        request.eqPointOn[band] = clip.eqPointOn[band];
        request.eqPointType[band] = clip.eqPointType[band];
        request.eqPointHz[band] = clip.eqPointHz[band];
        request.eqPointDb[band] = clip.eqPointDb[band];
        request.eqPointQ[band] = clip.eqPointQ[band];
        request.eqPointSlope[band] = clip.eqPointSlope[band];

        if (effectOnClip (1) && clip.eqOn && clip.eqPointOn[band])
            request.eqBands = true;
    }

    request.drive = effectOnClip (4) && clip.driveOn && clip.driveAmount > 0.001f && clip.driveMix > 0.001f;
    request.driveAmount = clip.driveAmount;
    request.driveFilter = clip.driveFilter;
    request.driveMix = clip.driveMix;
    request.driveMode = clip.driveMode;
    request.driveWave = clip.driveWave;

    if (effectOnClip (4))
        request.color = clip.color;
    request.limit = effectOnClip (3) && clip.limitOn;
    request.limitThreshold = clip.limitThreshold;
    request.limitRelease = clip.limitRelease;
    request.limitCeiling = clip.limitCeiling;
    request.limitGain = clip.limitGain;
    request.fx = effectOnClip (2) && fxSettingsFromClip (clip).active();
    request.fxExtra = clip.fxExtra;
    request.fxKind = clip.fxKind;
    request.fxType = clip.fxType;
    request.fxMix = clip.fxMix;
    request.fxA = clip.fxA;
    request.fxB = clip.fxB;
    request.fxReverbOn = clip.fxReverbOn;
    request.fxReverbMix = clip.fxReverbMix;
    request.fxReverbA = clip.fxReverbA;
    request.fxReverbB = clip.fxReverbB;
    request.fxDelayOn = clip.fxDelayOn;
    request.fxDelayMix = clip.fxDelayMix;
    request.fxDelayA = clip.fxDelayA;
    request.fxDelayB = clip.fxDelayB;
    request.fxChorusOn = clip.fxChorusOn;
    request.fxChorusMix = clip.fxChorusMix;
    request.fxChorusA = clip.fxChorusA;
    request.fxChorusB = clip.fxChorusB;
    request.glitch = effectOnClip (5) && clip.glitchOn && clip.glitchKind >= 1;
    request.arp = arpSettings.on && arpSettings.sample;
    request.arpPattern = arpSettings.pattern;
    request.arpRate = arpSettings.rate;
    request.arpOctaves = arpSettings.octaves;
    request.arpGate = arpSettings.gate;
    request.glitchKind = clip.glitchKind;
    request.glitchA = clip.glitchA;
    request.glitchB = clip.glitchB;
    request.glitchC = clip.glitchC;
    request.glitchStyle = clip.glitchStyle;
    request.glitchFilter = clip.glitchFilter;
    request.glitchTone = clip.glitchTone;
    request.glitchMix = clip.glitchMix;
    request.glitchSteps = clip.glitchSteps;
    request.bpm = metronomeBpm;
    request.comp = effectOnClip (3) && clip.compOn;
    request.compThreshold = clip.compThreshold;
    request.compRatio = clip.compRatio;
    request.compAttack = clip.compAttack;
    request.compRelease = clip.compRelease;
    request.compMakeup = clip.compMakeup;
    request.deEss = effectOnClip (3) && clip.deEssOn;
    request.deEssFreq = clip.deEssFreq;
    request.deEssThreshold = clip.deEssThreshold;
    request.deEssRange = clip.deEssRange;
    request.directory = outputFolder;

    return request;
}

void MainComponent::saveById (const juce::String& id)
{
    const int index = indexOf (id);
    if (index < 0)
        return;

    auto& clip = clips[(size_t) index];
    if (clip.audio == nullptr || clip.status == "saving")
        return;

    if (saveInFlight == 0)
    {
        saveBatchDone = 0;
        saveBatchTotal = 0;
    }

    ++saveInFlight;
    ++saveBatchTotal;
    clip.status = "saving";
    refresh();

    auto request = clipRequest (clip);
    request.master = chainPanel.settings();

    jobs.addJob (new FnJob ([safe = juce::Component::SafePointer<MainComponent> (this), request, id]
    {
        const auto result = exportClip (request);
        juce::MessageManager::callAsync ([safe, id, result]
        {
            if (safe != nullptr)
                safe->onExported (id, result.file, result.ok ? juce::String() : result.error, result.note);
        });
    }), true);
}

void MainComponent::onExported (const juce::String& id, const juce::File& file, const juce::String& error, const juce::String& note)
{
    if (saveInFlight > 0)
    {
        --saveInFlight;
        ++saveBatchDone;
    }

    const int index = indexOf (id);
    if (index < 0)
    {
        updateWorkBar();
        return;
    }

    auto& clip = clips[(size_t) index];

    if (error.isNotEmpty())
    {
        clip.status = error;
        setStatus (error);
    }
    else
    {
        clip.savedFile = file;
        clip.status = "saved";

        if (clip.nameEdited)
        {
            juce::String renameError;

            if (! moveSavedFile (clip, renameError))
                setStatus (renameError);
            else
                setStatus ("Renamed to " + clip.savedFile.getFileName());
        }
        else
        {
            setStatus (note.isNotEmpty() ? note + " Exported " + file.getFullPathName()
                                         : "Exported " + file.getFullPathName());
        }
    }

    refresh();
    storeClipList();
}

// Swaps the clip under the transport. A skip still waiting on the audio thread was meant
// for the old clip, so it is dropped, under the lock the audio thread takes to skip.
void MainComponent::setClipSource (juce::PositionableAudioSource* next, double rate)
{
    const juce::SpinLock::ScopedLockType guard (outputLevel.seekLock);
    outputLevel.dropSeek();
    transport.setSource (next, 0, nullptr, rate);
}

void MainComponent::seekWaveform (int sample)
{
    if (waveSampler || waveBeat)
        return;

    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size())
        return;

    const auto& clip = clips[(size_t) row];

    if (clip.audio == nullptr || clip.sampleRate <= 0.0 || clip.audio->getNumSamples() <= 0)
    {
        setStatus ("That clip is not ready to preview yet");
        return;
    }

    const bool sameSource = playingRow == row && readerSource != nullptr && playingLength > 0;
    const int origin = sameSource ? playingOrigin : keptStart (clip);
    const int length = sameSource ? playingLength : juce::jmax (1, keptEnd (clip) - origin);
    sample = juce::jlimit (origin, juce::jmax (origin, origin + length - 1), sample);
    const double into = (double) (sample - origin) / clip.sampleRate;

    if (! sameSource)
    {
        previewRow (row, into);
        return;
    }

    // Playing: the audio thread makes the jump and fades across it. Stopped, nothing
    // sounds, so the transport moves straight there.
    const double target = into / (playingPitchRatio > 0.0 ? playingPitchRatio : 1.0);

    if (transport.isPlaying())
        outputLevel.requestSeek (target);
    else
        transport.setPosition (target);

    pausedPlayback = false;
    playheadDraining = false;
    playheadWrapping = false;
    playheadShown = into;
    playheadFrom = into;
    playheadReported = playheadFrom;
    playheadSpeed = playingPitchRatio > 0.0 ? playingPitchRatio : 1.0;
    playheadFromMs = juce::Time::getMillisecondCounterHiRes();
    playheadUiMs = playheadFromMs;
    playheadClock = true;
    showPlayhead (clip, into, true);

    if (! transport.isPlaying())
        transport.start();

    if (! isTimerRunning())
        startTimerHz (60);

    updatePreviewButton();
}

void MainComponent::previewRow (int row, double startSeconds)
{
    if (row < 0 || row >= (int) clips.size())
    {
        setStatus (clips.empty() ? "No clips to preview" : "Select a clip to preview");
        return;
    }

    auto& clip = clips[(size_t) row];
    if (clip.audio == nullptr)
    {
        setStatus ("That clip is not ready to preview yet");
        return;
    }

    // A checked loop must survive Play. The refresh below writes the checkbox
    // from this flag, and a pad wave used to clear it.
    wavePad = -1;

    // Playing a clip shows its wave, so the playhead has somewhere to run, even while the
    // Sampler or the Looper had the wave. Picking the row did this, but replaying the row
    // already picked did not.
    if (waveSampler || waveBeat)
    {
        waveSampler = false;
        waveBeat = false;
        waveformClipId.clear();
        updateWaveform();
    }

    if (waveform.loopChecked())
        clip.loop = true;

    pausedPlayback = false;
    playingRow = -1;
    playingOrigin = 0;
    playingLength = 0;
    playheadClock = false;
    playheadDraining = false;
    playheadWrapping = false;
    playheadShown = -1.0;
    if (! inputRecording && ! arrangeRecording)
        stopTimer();
    waveform.setPlayhead (-1.0f);
    transport.stop();
    setClipSource (nullptr, 0.0);
    readerSource.reset();

    const auto preview = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Bug").getChildFile ("preview.wav");
    preview.getParentDirectory().createDirectory();
    juce::String error;
    auto cropped = croppedAudio (clip);

    if (clip.mono && cropped.getNumChannels() > 1)
    {
        juce::AudioBuffer<float> mixed (1, cropped.getNumSamples());
        mixed.clear();
        const float gain = 1.0f / (float) cropped.getNumChannels();

        for (int channel = 0; channel < cropped.getNumChannels(); ++channel)
            mixed.addFrom (0, 0, cropped, channel, 0, cropped.getNumSamples(), gain);

        cropped = std::move (mixed);
    }

    if (cropped.getNumChannels() == 1)
    {
        const int samples = cropped.getNumSamples();
        cropped.setSize (2, samples, true, true, true);
        cropped.copyFrom (1, 0, cropped, 0, 0, samples);
    }

    if (clip.glitchOn && clip.glitchKind == 2)
        reverseMixBuffer (cropped, clip.glitchB);

    // A crop that starts or ends in the middle of the wave would click. A 1.5 ms
    // fade at that edge hides it. The clip itself is not changed.
    {
        const int samples = cropped.getNumSamples();
        const int fade = juce::jmin (samples / 4, juce::jmax (1, (int) std::lround (clip.sampleRate * 0.0015)));
        float headLevel = 0.0f;
        float tailLevel = 0.0f;

        for (int channel = 0; channel < cropped.getNumChannels() && samples > 0; ++channel)
        {
            headLevel = juce::jmax (headLevel, std::abs (cropped.getSample (channel, 0)));
            tailLevel = juce::jmax (tailLevel, std::abs (cropped.getSample (channel, samples - 1)));
        }

        if (fade > 1 && headLevel > 0.01f && ! clip.loop)
            cropped.applyGainRamp (0, fade, 0.0f, 1.0f);

        if (fade > 1 && tailLevel > 0.01f && ! clip.loop)
            cropped.applyGainRamp (samples - fade, fade, 1.0f, 0.0f);
    }

    double previewRate = clip.sampleRate;

    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        const double outputRate = device->getCurrentSampleRate();
        auto resampled = resampleForPlayback (cropped, clip.sampleRate, outputRate);

        if (resampled.getNumSamples() != cropped.getNumSamples())
        {
            cropped = std::move (resampled);
            previewRate = outputRate;
        }
    }

    // Float keeps the quiet tail and anything over full scale exactly as the clip holds it.
    if (! writeWavFile (preview, cropped, previewRate, 32, {}, error))
    {
        setStatus (error);
        return;
    }

    auto* reader = formatManager.createReaderFor (preview);
    if (reader == nullptr)
    {
        setStatus ("Could not open the preview");
        return;
    }

    readerSource = std::make_unique<juce::AudioFormatReaderSource> (reader, true);
    readerSource->setLooping (clip.loop);
    const double pitchRatio = clipPitchRatio (clip);
    playingPitchRatio = pitchRatio > 0.0 ? pitchRatio : 1.0;
    outputLevel.setArpSource (clip.audio, clip.sampleRate, keptStart (clip), keptEnd (clip), (float) playingPitchRatio);
    setClipSource (readerSource.get(), reader->sampleRate * playingPitchRatio);
    playingRow = row;
    publishArp (false);
    // This file is the crop from the moment Play started. Moving a loop point
    // edits the next play, and the line stays with the audio already running.
    playingOrigin = keptStart (clip);
    const int fullLength = juce::jmax (1, keptEnd (clip) - playingOrigin);
    playingLength = juce::jmax (1, (int) std::llround ((double) fullLength * (double) juce::jlimit (0.05f, 1.0f, clip.editLength)));
    pushClipFades();
    pushClipEditGain();
    pushClipPan();

    if (startSeconds > 0.0)
    {
        transport.setPosition (startSeconds / playingPitchRatio);
        playheadShown = startSeconds;
        playheadFrom = transport.getCurrentPosition() * playingPitchRatio;
        playheadReported = playheadFrom;
        playheadSpeed = playingPitchRatio;
        playheadFromMs = juce::Time::getMillisecondCounterHiRes();
        playheadUiMs = playheadFromMs;
        playheadClock = true;
    }

    applyClipGain();
    publishRolloff (true);
    publishEqBands (true);
    publishDrive (true);
    publishLimit (true);
    publishFx (true);
    publishGlitch (true);
    publishComp (true);
    previewReversed = clip.glitchOn && clip.glitchKind == 2;
    transport.start();
    startTimerHz (60);
    logPlayback (clip, previewRate);

    if (startSeconds > 0.0 && playingRow >= 0 && playingRow < (int) clips.size())
        showPlayhead (clips[(size_t) playingRow], startSeconds, true);
    table.selectRow (row);
    setStatus ("Playing: " + clip.name + (clip.loop ? " (loop)" : ""));
    updatePreviewButton();
    refresh();
}

//==============================================================================
// MIDI tools

void MainComponent::applyMidiFx (const MidiFxSettings& next, bool store)
{
    const bool chordChanged = next.chordOn != midiFx.chordOn || next.chord != midiFx.chord;
    const bool scaleChanged = next.scaleOn != midiFx.scaleOn || next.key != midiFx.key || next.scale != midiFx.scale;
    midiFx = next;
    auto playing = next;

    // While Learn listens, keys play exactly as pressed.
    if (midiTools.isLearning())
        playing.scaleOn = false;

    synthNoteMap.setSettings (playing);
    samplerNoteMap.setSettings (playing);
    sharedHarmonyScale().set (next);

    if (store)
        storeStringProperty ("midiFx", next.pack());

    if (autoTune.followMidi)
        applyAutoTune (autoTune, false);

    if (midiTools.isLearning())
        setStatus ("Learn: play the notes of your scale on any keyboard. Click Learn again when you are done.");
    else if (chordChanged)
        setStatus (next.chordOn ? juce::String ("Chord: ") + midiChord (next.chord).name + ". Each key plays the chord."
                                : juce::String ("Chord off."));
    else if (scaleChanged)
        setStatus (next.scaleOn ? juce::String ("Scale: ") + midiKeyName (next.key) + " " + midiScale (next.scale).name + "."
                                : juce::String ("Scale off."));
}

void MainComponent::setMapMode (bool on)
{
    if (midiMap == nullptr)
        return;

    if (on && midiInput == nullptr)
        setStatus ("Pick a MIDI device in the MIDI settings first, then click a lit control and move a knob on it.");

    midiMap->setBounds (getLocalBounds());
    midiMap->setMapMode (on);
    midiTools.setMapMode (on);

    if (on)
        midiMap->toFront (false);
}

void MainComponent::liveNotePlayed (int note)
{
    // Any thread. Learn only marks the note; its timer reads it.
    midiTools.noteHeard (note);
}

//==============================================================================
// Auto-Tune

void MainComponent::applyAutoTune (const AutoTuneSettings& next, bool store)
{
    const bool wasOn = autoTune.on;
    autoTune = next;
    autoTune.concertHz = (float) concertA;
    MidiFxSettings scale;

    if (next.followMidi)
        scale = midiFx;
    else
    {
        scale.key = next.key;
        scale.scale = next.scale;
        scale.customMask = next.customMask;
    }

    scale.scaleOn = true;
    outputLevel.setAutoTune (autoTune, scale);

    if (store)
        storeStringProperty ("autoTune", next.pack());

    if (next.on && ! wasOn)
    {
        armVocoderInput (true);

        if (! preferredMicIsOpen())
            setStatus ("Auto-Tune is on. Pick a microphone as the input to sing into, and use headphones.");
    }
    else if (! next.on && wasOn)
    {
        releaseVocoderInput();
        setStatus ("Auto-Tune off.");
    }
}

void MainComponent::showAutoTune (bool on)
{
    tunerPanel.setAutoPage (&autoTunePanel, on);
    tunerLiveSource = -1;
    refreshTunerMic();

    if (! on)
    {
        tunerClipId.clear();
        refreshTuner();
    }

    resized();
}

//==============================================================================
// Looper

void MainComponent::retireLooperBuffer (std::shared_ptr<juce::AudioBuffer<float>> buffer)
{
    // The audio thread may still hold a layer for the rest of its block, so a
    // removed layer is let go a little later, here on the message thread.
    const auto now = juce::Time::getMillisecondCounter();
    looperRetired.erase (std::remove_if (looperRetired.begin(), looperRetired.end(),
                                         [now] (const auto& item) { return now - item.first > 2000; }),
                         looperRetired.end());

    if (buffer != nullptr)
        looperRetired.emplace_back (now, std::move (buffer));
}

void MainComponent::looperRecord()
{
    auto& looper = outputLevel.looper();
    const auto state = looper.state();
    retireLooperBuffer (nullptr);

    if (state == LooperEngine::State::waiting || state == LooperEngine::State::recording)
    {
        looper.cancelRecording();
        setStatus (state == LooperEngine::State::recording ? "That layer was not kept." : "Looper is not waiting any more.");

        return;
    }

    // With 4-count on, a bar of clicks first; then this runs again and arms the layer.
    if (! looperCountedIn && (countInEnabled || countInOwner >= 0))
    {
        beginCountIn (3, [this]
        {
            looperCountedIn = true;
            looperRecord();
            looperCountedIn = false;
        });
        return;
    }

    const double quartersPerBar = (double) meterBeats * 4.0 / (double) juce::jmax (1, meterUnit);
    const double seconds = (double) looperBars * quartersPerBar * 60.0 / juce::jlimit (20.0, 300.0, metronomeBpm);

    if (looper.layers_() == 0 && seconds > 240.0)
    {
        setStatus ("That loop would be over 4 minutes. Pick fewer bars or a faster tempo.");
        return;
    }

    // The microphone opens first: opening it can change the device rate, and
    // the loop length in samples comes from that rate.
    if (looper.getSource() != 0)
    {
        looperArming = true;
        armVocoderInput (true);
        looperArming = false;
    }

    const double rate = juce::jmax (1000.0, outputLevel.getPlaybackRate());
    const int length = (int) std::llround (seconds * rate);
    bool armed = false;

    try
    {
        armed = looper.armLayer (length);
    }
    catch (const std::bad_alloc&)
    {
        setStatus ("There is not enough memory for another layer. Undo or Clear one first.");
        return;
    }

    if (! armed)
    {
        setStatus (looper.layers_() >= LooperEngine::maxLayers ? "The looper holds 8 layers. Undo or Clear one to record another."
                                                               : "The looper is busy. Try again.");
        return;
    }

    if (! beatOpen)
    {
        beatOpen = true;
        refreshBeatButton();
        resized();
    }

    if (looper.layers_() == 0)
        setStatus (looper.getWaitForSound() ? "Looper: play, and recording starts on your first sound. "
                                                  + juce::String (looperBars) + " bars."
                                            : "Looper: recording " + juce::String (looperBars) + " bars.");
    else
        setStatus ("Layer " + juce::String (looper.layers_() + 1) + " starts at the top of the loop.");
}

void MainComponent::looperPlay()
{
    auto& looper = outputLevel.looper();

    if (looper.layers_() == 0)
    {
        setStatus ("Record a layer first.");
        return;
    }

    const auto state = looper.state();
    const bool running = state == LooperEngine::State::playing || state == LooperEngine::State::recording
                      || state == LooperEngine::State::waiting;
    looper.setPlaying (! running);
    setStatus (running ? "Looper stopped." : "Looper playing.");
}

void MainComponent::looperUndo()
{
    auto& looper = outputLevel.looper();
    const auto state = looper.state();

    if (state == LooperEngine::State::waiting || state == LooperEngine::State::recording)
        looper.cancelRecording();

    if (looper.layers_() == 0)
        return;

    retireLooperBuffer (looper.undoLayer());
    setStatus (looper.layers_() == 0 ? "Looper is empty." : "Took away the newest layer.");
}

void MainComponent::looperClear()
{
    for (auto& buffer : outputLevel.looper().clear())
        retireLooperBuffer (std::move (buffer));

    looperStrip->setBars (looperBars);
    setStatus ("Looper cleared.");
}

void MainComponent::looperPrint()
{
    juce::AudioBuffer<float> mix;

    if (! outputLevel.looper().mixDown (mix))
    {
        setStatus ("Record a layer first.");
        return;
    }

    addBouncedClip ("Loop " + juce::String (looperBars) + " bars", std::move (mix), juce::jmax (1000.0, outputLevel.getPlaybackRate()));
}

//==============================================================================
// Filter

void MainComponent::applyFilter (bool store)
{
    filterSettings = filterPanel.getSettings();
    outputLevel.setXyFilter (filterSettings);

    if (store)
        storeStringProperty ("xyFilter", filterSettings.pack());
}

void MainComponent::filterRecord()
{
    if (inputRecording)
    {
        if (inputTap.resample.load())
        {
            finishInputRecording();
            filterPanel.setRecording (false);
        }
        else
            setStatus ("A recording is already running. Press Stop to finish it first.");

        return;
    }

    if (recording || arrangeRecording)
    {
        setStatus ("A recording is already running. Press Stop to finish it first.");
        return;
    }

    startResampleRecording();
    filterPanel.setRecording (inputRecording);

    if (inputRecording)
        setStatus ("Recording the output. Move the filter, or anything else, while it plays. Click the record button again to finish.");
}

void MainComponent::filterPlayClip (const juce::String& id)
{
    const int row = indexOf (id);

    if (row < 0 || clips[(size_t) row].audio == nullptr || clips[(size_t) row].status == "capturing")
    {
        setStatus ("That clip has no audio to play through the filter.");
        return;
    }

    auto next = filterPanel.getSettings();

    if (next.target != 0 && next.target != 1)
        next.target = 1;

    next.on = true;
    filterPanel.setSettings (next);
    applyFilter (true);
    table.selectRow (row);
    previewRow (row);

    // It loops while you play with the filter. The clip's own Loop setting is unchanged.
    if (readerSource != nullptr)
        readerSource->setLooping (true);

    setStatus ("Playing " + clips[(size_t) row].name + " through the filter, on a loop. Drag the dot.");
}
