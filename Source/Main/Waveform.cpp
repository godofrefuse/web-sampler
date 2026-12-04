#include "MainShared.h"

// MainComponent: The waveform of the selected clip, its fades, crop, loop, and the edit history.

void MainComponent::stopCapture (const juce::String& id)
{
    if (id.startsWith ("in-"))
    {
        if (id == inputTakeId)
            finishInputRecording();

        return;
    }

    if (browser != nullptr)
        browser->evaluateJavascript ("window.__bugStop && window.__bugStop(" + juce::JSON::toString (juce::var (id)) + ");");

    if (recording && (id == recordingId || id.startsWith ("rec-")))
    {
        setRecordingUi (false);
        recordingId.clear();
    }

    updatePreviewButton();
    refresh();
}

void MainComponent::appendLivePeaks (const juce::String& id, const juce::MemoryBlock& block)
{
    if (! id.startsWith ("rec-") && ! id.startsWith ("play-"))
        return;

    const auto found = incoming.find (id);

    if (found == incoming.end() || found->second.format != "f32" || found->second.channels <= 0)
        return;

    const int index = indexOf (id);

    if (index < 0 || block.getSize() < sizeof (float))
        return;

    const int channels = juce::jlimit (1, 8, found->second.channels);
    const int frames = (int) (block.getSize() / sizeof (float)) / channels;

    if (frames <= 0)
        return;

    auto& clip = clips[(size_t) index];
    const auto* source = static_cast<const float*> (block.getData());
    constexpr int bucket = 256;
    float blockPeak = 0.0f;

    for (int frame = 0; frame < frames;)
    {
        const int count = juce::jmin (bucket, frames - frame);
        float peak = 0.0f;

        for (int i = 0; i < count; ++i)
            for (int channel = 0; channel < channels; ++channel)
                peak = juce::jmax (peak, std::abs (source[((size_t) frame + (size_t) i) * (size_t) channels + (size_t) channel]));

        blockPeak = juce::jmax (blockPeak, peak);
        clip.livePeaks.push_back (juce::jlimit (0.0f, 1.0f, peak));
        frame += count;
    }

    if (! transport.isPlaying())
        outputLevel.pushPeak (blockPeak);

    const size_t keep = (size_t) waveform.livePeakCount();

    if (clip.livePeaks.size() > keep)
        clip.livePeaks.erase (clip.livePeaks.begin(),
                              clip.livePeaks.begin() + (std::ptrdiff_t) (clip.livePeaks.size() - keep));

    if (found->second.sampleRate > 0.0)
    {
        clip.sampleRate = found->second.sampleRate;
        clip.channels = channels;
        clip.seconds += (double) frames / found->second.sampleRate;
    }

    updateWaveform();
    updateWorkBar();
    table.repaint();
}

void MainComponent::setWaveformHeight (int height)
{
    if (height == waveformHeight)
        return;

    waveformHeight = height;
    resized();
}

void MainComponent::updateWaveform()
{
    refreshClipShape();
    const Clip* live = nullptr;

    for (const auto& clip : clips)
    {
        if (clip.status == "capturing" && ! clip.livePeaks.empty()
            && (clip.id.startsWith ("rec-") || clip.id.startsWith ("play-") || clip.id.startsWith ("in-")))
            live = &clip;
    }

    if (live != nullptr)
    {
        wavePad = -1;
        waveformClipId.clear();
        waveform.setLive (live->livePeaks);
        setWaveformHeight (152);
        showTrimFields();
        return;
    }

    if (waveSampler && samplerOpen && sampler.isOn())
    {
        showSamplerWaveform();
        return;
    }

    if (waveBeat && beatOpen)
    {
        showBeatWaveform();
        return;
    }

    if (wavePad >= 0)
    {
        showPadWaveform();
        return;
    }

    const int row = activeRow();

    if (row >= 0 && row < (int) clips.size() && clips[(size_t) row].audio != nullptr
        && clips[(size_t) row].audio->getNumSamples() > 0)
    {
        auto& clip = clips[(size_t) row];
        const int total = clip.audio->getNumSamples();

        if (clip.cropEnd < 0 || clip.cropEnd > total)
            clip.cropEnd = total;

        clip.cropStart = juce::jlimit (0, total - 1, clip.cropStart);

        if (clip.overviewPeaks.size() != 480)
            clip.overviewPeaks = peaksFor (*clip.audio, 480);

        const bool keepPlayhead = playingRow == row
                                && (transport.isPlaying() || pausedPlayback || playheadDraining);

        if (! keepPlayhead)
            waveform.setPlayhead (-1.0f);

        const bool sameClip = waveformClipId == clip.id;
        waveformClipId = clip.id;
        waveform.setSource (clip.audio);
        waveform.setEditor (clip.overviewPeaks, total, keptStart (clip), keptEnd (clip), clip.loop,
                            cropCaption (clip), sameClip);
        waveform.setFades (clip.fadeIn, clip.fadeOut);

        if (waveform.isZoomed())
            refreshVisiblePeaks();

        if (keepPlayhead && pausedPlayback && playheadShown >= 0.0)
            showPlayhead (clip, playheadShown);

        setWaveformHeight (152);
        showTrimFields();
        refreshClipVolume();
        return;
    }

    waveformClipId.clear();
    waveform.clear();
    setWaveformHeight (152);
    showTrimFields();
    refreshClipVolume();
}

void MainComponent::showSamplerWaveform()
{
    std::shared_ptr<juce::AudioBuffer<float>> audio;
    double rate = 0.0;
    juce::String name;
    float start = 0.0f;

    if (! sampler.copySample (audio, rate, name, start) || audio == nullptr || audio->getNumSamples() < 2)
    {
        // No sample: the wave keeps showing the clip or pad, and its handles act on that.
        waveSampler = false;

        if (waveformClipId == "sampler")
        {
            waveformClipId.clear();
            updateWaveform();
        }

        return;
    }

    waveBeat = false;
    const bool same = waveformClipId == "sampler" && samplerShownAudio == audio;
    const float end = sampler.endPoint();

    if (same && std::abs (start - samplerShownStart) < 1.0e-6f && std::abs (end - samplerShownEnd) < 1.0e-6f
        && waveform.loopChecked() == sampler.loopOn())
    {
        waveform.setSlices (sampler.isSlicing() ? sampler.slicePoints() : std::vector<int>());
        return;
    }

    const int total = audio->getNumSamples();
    const int cropS = juce::jlimit (0, total - 1, (int) std::llround ((double) start * total));
    const int cropE = juce::jlimit (cropS + 1, total, (int) std::llround ((double) end * total));
    waveformClipId = "sampler";
    samplerShownAudio = audio;
    samplerShownStart = start;
    samplerShownEnd = end;
    waveAltAudio = audio;
    wavePad = -1;
    waveform.setPlayhead (-1.0f);
    shownSamplerHead = -2.0f;
    // The overview only changes with the sample, not with the start point.
    if (samplerPeaksFor != audio)
    {
        samplerPeaks = peaksFor (*audio, 480);
        samplerPeaksFor = audio;
    }

    auto peaks = samplerPeaks;
    waveform.setSource (audio);
    // The loop tick shows and sets the Sampler's own Loop while its sample is on the wave.
    waveform.setEditor (std::move (peaks), total, cropS, cropE, sampler.loopOn(),
                        name.isNotEmpty() ? "Sampler  " + name : juce::String ("Sampler"), same, true);
    waveform.setSlices (sampler.isSlicing() ? sampler.slicePoints() : std::vector<int>());
    waveform.setFades (0, 0);
    setWaveformHeight (152);
    refreshClipVolume();

    if (waveform.isZoomed())
        refreshVisiblePeaks();
}

// action: 0 play, 1 pause, 3 back to the start. Stop is handled in stopClicked.
bool MainComponent::transportOnPad (int action)
{
    if (wavePad >= 0)
    {
        if (action == 1)
        {
            padLooping = false;
            drumRack.stopPad (wavePad);
            setStatus ("Pad " + juce::String (wavePad + 1) + " stopped.");
        }
        else
        {
            drumRack.trigger (wavePad, 1.0f);
            padLooping = padLoopOn;
            padLoopPad = wavePad;
            padLoopTriggerMs = juce::Time::getMillisecondCounterHiRes();
            setStatus ((padLoopOn ? "Looping pad " : "Playing pad ") + juce::String (wavePad + 1) + ".");
        }

        return true;
    }

    if (waveBeat)
    {
        const bool playing = outputLevel.isBeatPlaying();

        if (action == 3)
        {
            publishBeat (true);

            if (! playing)
                toggleBeat();
        }
        else if ((action == 0 && ! playing) || (action == 1 && playing))
        {
            toggleBeat();
        }

        return true;
    }

    return false;
}

void MainComponent::showBeatWaveform()
{
    if (beatOriginal == nullptr || beatOriginal->getNumSamples() < 2 || beatOriginalRate < 1000.0)
    {
        waveBeat = false;

        if (waveformClipId == "beat")
        {
            waveformClipId.clear();
            updateWaveform();
        }

        return;
    }

    waveBeat = true;
    waveSampler = false;
    wavePad = -1;
    const int total = beatOriginal->getNumSamples();
    const bool same = waveformClipId == "beat" && waveAltAudio == beatOriginal;
    waveformClipId = "beat";
    waveAltAudio = beatOriginal;
    shownBeatHead = -2.0f;
    auto peaks = peaksFor (*beatOriginal, 480);
    waveform.setSource (beatOriginal);
    waveform.setEditor (std::move (peaks), total, 0, total, false,
                        beatName.isNotEmpty() ? "Looper beat  " + beatName : juce::String ("Looper beat"), same, false);
    waveform.setFades (0, 0);
    setWaveformHeight (152);

    if (waveform.isZoomed())
        refreshVisiblePeaks();
}

void MainComponent::showPadWaveform()
{
    // A pad's wave is never the Sampler's or the beat's, so its handles act on the pad.
    waveSampler = false;
    waveBeat = false;
    shownPadHead = -2.0f;

    juce::AudioBuffer<float> audio;
    double rate = 0.0;
    juce::String name;
    float start = 0.0f;
    float span = 1.0f;
    float attack = 0.0f;
    float release = 0.0f;

    if (! drumRack.copyPadAudio (wavePad, audio, rate, name, start, span, attack, release))
    {
        wavePad = -1;
        wavePadSamples = 0;
        updateWaveform();
        return;
    }

    const int total = audio.getNumSamples();
    wavePadSamples = total;
    wavePadRate = rate;
    const int cropS = juce::jlimit (0, total - 1, (int) std::llround ((double) start * total));
    const int cropE = juce::jlimit (cropS + 1, total, (int) std::llround ((double) (start + span) * total));
    const int room = juce::jmax (0, (cropE - cropS) / 2);
    const int fadeIn = juce::jlimit (0, room, (int) std::llround ((double) attack * rate));
    const int fadeOut = juce::jlimit (0, room, (int) std::llround ((double) release * rate));
    const auto id = "pad-" + juce::String (wavePad);
    const bool same = waveformClipId == id;
    waveformClipId = id;
    waveform.setPlayhead (-1.0f);
    const auto title = name.isNotEmpty() ? "Pad " + juce::String (wavePad + 1) + "  " + name
                                         : "Pad " + juce::String (wavePad + 1);
    auto peaks = peaksFor (audio, 480);
    waveAltAudio = std::make_shared<juce::AudioBuffer<float>> (std::move (audio));
    waveform.setSource (waveAltAudio);
    waveform.setEditor (std::move (peaks), total, cropS, cropE, padLoopOn, title, same, true);
    waveform.setFades (fadeIn, fadeOut);
    setWaveformHeight (152);
    refreshClipShape();

    if (waveform.isZoomed())
        refreshVisiblePeaks();
}

void MainComponent::applyWaveFades (int fadeInSamples, int fadeOutSamples)
{
    if (waveSampler || waveBeat)
        return;

    fadeInSamples = juce::jmax (0, fadeInSamples);
    fadeOutSamples = juce::jmax (0, fadeOutSamples);

    if (wavePad >= 0 && wavePadRate >= 1000.0)
    {
        if (! drumWaveEdit)
        {
            drumRack.beginEdit();
            drumWaveEdit = true;
        }

        drumRack.setFades (wavePad, (float) fadeInSamples / (float) wavePadRate,
                           (float) fadeOutSamples / (float) wavePadRate);
        return;
    }

    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size())
        return;

    auto& clip = clips[(size_t) row];
    clip.fadeIn = fadeInSamples;
    clip.fadeOut = fadeOutSamples;
    storeClipList();
    pushClipFades();
}

void MainComponent::pushClipFades()
{
    if (playingRow < 0 || playingRow >= (int) clips.size())
    {
        outputLevel.setClipFades (0, 0, 0);
        pushClipEnvelope();
        return;
    }

    outputLevel.setClipFades (clips[(size_t) playingRow].fadeIn, clips[(size_t) playingRow].fadeOut,
                              juce::jmax (1, playingLength));
    pushClipEnvelope();
}

void MainComponent::pushClipEnvelope()
{
    if (playingRow < 0 || playingRow >= (int) clips.size())
    {
        outputLevel.setClipEnvelope (0, 0, 1.0f, 0);
        return;
    }

    const auto& clip = clips[(size_t) playingRow];
    // Seconds as heard: the source runs faster when the clip is transposed up.
    const double perSecond = (clip.sampleRate > 0.0 ? clip.sampleRate : 48000.0) * (playingPitchRatio > 0.0 ? playingPitchRatio : 1.0);
    outputLevel.setClipEnvelope ((int) std::llround (clip.editAttack * perSecond), (int) std::llround (clip.editDecay * perSecond),
                                 clip.editSustain, (int) std::llround (clip.editRelease * perSecond));
}

void MainComponent::pushClipEditGain()
{
    if (playingRow < 0 || playingRow >= (int) clips.size())
    {
        outputLevel.setClipEditGain (1.0f);
        return;
    }

    outputLevel.setClipEditGain (clips[(size_t) playingRow].editVolume);
}

void MainComponent::pushClipPan()
{
    if (playingRow < 0 || playingRow >= (int) clips.size())
    {
        outputLevel.setClipPan (0.0f);
        outputLevel.setClipWidth (1.0f);
        return;
    }

    outputLevel.setClipPan (clips[(size_t) playingRow].editPan);
    outputLevel.setClipWidth (clips[(size_t) playingRow].editWidth);
}

void MainComponent::applyCrop (int start, int end)
{
    if (waveBeat)
        return;

    // On the Sampler's wave the left handle is the Sampler's start and the right one its end.
    if (waveSampler && samplerShownAudio != nullptr)
    {
        const int total = samplerShownAudio->getNumSamples();
        // Any slice, down to a few samples, so a tiny loop can be picked.
        const float point = juce::jlimit (0.0f, 0.999f, (float) start / (float) juce::jmax (1, total));
        const float least = 8.0f / (float) juce::jmax (1, total);
        const float last = juce::jlimit (juce::jmin (1.0f, point + least), 1.0f, (float) end / (float) juce::jmax (1, total));
        samplerWaveApplying = true;
        sampler.setStartPoint (point);
        sampler.setEndPoint (last);
        samplerWaveApplying = false;
        samplerShownStart = point;
        samplerShownEnd = last;
        return;
    }

    if (wavePad >= 0 && wavePadSamples > 0)
    {
        if (! drumWaveEdit)
        {
            drumRack.beginEdit();
            drumWaveEdit = true;
        }

        const float regionStart = (float) start / (float) wavePadSamples;
        const float span = (float) juce::jmax (1, end - start) / (float) wavePadSamples;
        drumRack.setRegion (wavePad, regionStart, span);
        return;
    }

    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].audio == nullptr || clips[(size_t) row].sampleRate <= 0.0)
        return;

    auto& clip = clips[(size_t) row];

    if (! applyingHistory && clip.status != "capturing")
    {
        if (historyArmed && historyBefore.id != clip.id)
            commitClipHistory (clip);

        if (! historyArmed)
            armClipHistory (clip);
    }

    const int total = clip.audio->getNumSamples();
    // A crop as short as 5 ms, for tiny loops.
    const int minKeep = juce::jmin (total, juce::jmax (16, (int) std::llround (clip.sampleRate * 0.005)));
    start = juce::jlimit (0, juce::jmax (0, total - minKeep), start);
    end = juce::jlimit (start + minKeep, total, end);
    clip.cropStart = start;
    clip.cropEnd = end;
    clip.seconds = (double) (end - start) / clip.sampleRate;

    if (! clip.kindEdited && clip.kind != "LINK")
        clip.kind = kindFor (clip.loop, clip.seconds);

    if (clip.lengthText.isNotEmpty())
        clip.lengthText.clear();

    syncFieldTags (clip);
    waveform.setCrop (start, end, cropCaption (clip));
    showTrimFields();
    table.repaint();
}

void MainComponent::applyLoop (bool on)
{
    if (waveSampler)
    {
        sampler.setLoop (on);
        return;
    }

    // A pad's wave: Loop plays the pad over and over from Play, until Stop.
    if (wavePad >= 0)
    {
        padLoopOn = on;

        if (! on)
            padLooping = false;
        else if (drumRack.padPosition (wavePad) >= 0.0f)
        {
            padLooping = true;
            padLoopPad = wavePad;
        }

        setStatus (on ? "Looping pad " + juce::String (wavePad + 1) + ": Play repeats it until Stop."
                      : "Pad " + juce::String (wavePad + 1) + " plays once.");
        return;
    }

    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size())
        return;

    auto& clip = clips[(size_t) row];

    if (! applyingHistory && historyArmed)
        commitClipHistory (clip);

    if (! applyingHistory && clip.status != "capturing")
        armClipHistory (clip);

    clip.loop = on;

    if (! clip.kindEdited && clip.kind != "LINK")
        clip.kind = on ? juce::String ("loop") : kindFor (false, clip.seconds);

    syncFieldTags (clip);

    if (! applyingHistory)
        commitClipHistory (clip);

    if (readerSource != nullptr && playingRow == row)
        readerSource->setLooping (on);

    table.repaint();
    storeClipList();
    setStatus (on ? "Looping the cropped section." : "The cropped section plays once.");
}

void MainComponent::armClipHistory (const Clip& clip)
{
    if (applyingHistory || historyArmed || clip.id.isEmpty())
        return;

    historyBefore = mementoOf (clip);
    historyArmed = true;
}

void MainComponent::commitClipHistory (const Clip& clip)
{
    if (! historyArmed || applyingHistory)
        return;

    const Clip* changed = &clip;

    if (historyBefore.id != clip.id)
    {
        const int pending = indexOf (historyBefore.id);
        historyArmed = false;

        if (pending < 0)
            return;

        changed = &clips[(size_t) pending];
    }
    else
    {
        historyArmed = false;
    }

    if (sameClipEdit (historyBefore, *changed))
        return;

    WorkEdit record;
    record.kind = WorkEdit::Kind::clip;
    record.clip = historyBefore;
    pushWork (std::move (record));
}

void MainComponent::flushClipHistory()
{
    if (! historyArmed)
        return;

    const int pending = indexOf (historyBefore.id);

    if (pending >= 0)
        commitClipHistory (clips[(size_t) pending]);
    else
        historyArmed = false;
}

MainComponent::ClipMemento MainComponent::mementoOf (const Clip& clip) const
{
    ClipMemento saved;
    saved.id = clip.id;
    saved.name = clip.name;
    saved.nameEdited = clip.nameEdited;
    saved.description = clip.description;
    saved.normalize = clip.normalize;
    saved.mono = clip.mono;
    saved.spread = clip.spread;
    saved.dither = clip.dither;
    saved.eqLowHz = clip.eqLowHz;
    saved.eqHighHz = clip.eqHighHz;
    saved.eqCurve = clip.eqCurve;
    saved.eqOn = clip.eqOn;
    saved.eqPointShown = clip.eqPointShown;
    saved.limitOn = clip.limitOn;
    saved.limitThreshold = clip.limitThreshold;
    saved.limitRelease = clip.limitRelease;
    saved.limitCeiling = clip.limitCeiling;
    saved.limitGain = clip.limitGain;
    saved.fxExtra = clip.fxExtra;
    saved.driveOn = clip.driveOn;
    saved.driveAmount = clip.driveAmount;
    saved.driveFilter = clip.driveFilter;
    saved.driveMix = clip.driveMix;
    saved.driveMode = clip.driveMode;
    saved.driveWave = clip.driveWave;
    saved.color = clip.color;

    for (int index = 0; index < eqPointCount; ++index)
    {
        saved.eqPointOn[index] = clip.eqPointOn[index];
        saved.eqPointType[index] = clip.eqPointType[index];
        saved.eqPointHz[index] = clip.eqPointHz[index];
        saved.eqPointDb[index] = clip.eqPointDb[index];
        saved.eqPointQ[index] = clip.eqPointQ[index];
        saved.eqPointSlope[index] = clip.eqPointSlope[index];
    }
    saved.fxKind = clip.fxKind;
    saved.fxType = clip.fxType;
    saved.fxMix = clip.fxMix;
    saved.fxA = clip.fxA;
    saved.fxB = clip.fxB;
    saved.fxOn = clip.fxOn;
    saved.fxShown = clip.fxShown;
    saved.fxReverbOn = clip.fxReverbOn;
    saved.fxReverbMix = clip.fxReverbMix;
    saved.fxReverbA = clip.fxReverbA;
    saved.fxReverbB = clip.fxReverbB;
    saved.fxDelayOn = clip.fxDelayOn;
    saved.fxDelayMix = clip.fxDelayMix;
    saved.fxDelayA = clip.fxDelayA;
    saved.fxDelayB = clip.fxDelayB;
    saved.fxChorusOn = clip.fxChorusOn;
    saved.fxChorusMix = clip.fxChorusMix;
    saved.fxChorusA = clip.fxChorusA;
    saved.fxChorusB = clip.fxChorusB;
    saved.glitchKind = clip.glitchKind;
    saved.glitchA = clip.glitchA;
    saved.glitchB = clip.glitchB;
    saved.glitchC = clip.glitchC;
    saved.glitchStyle = clip.glitchStyle;
    saved.glitchFilter = clip.glitchFilter;
    saved.glitchTone = clip.glitchTone;
    saved.glitchMix = clip.glitchMix;
    saved.glitchSteps = clip.glitchSteps;
    saved.glitchOn = clip.glitchOn;
    saved.compOn = clip.compOn;
    saved.compThreshold = clip.compThreshold;
    saved.compRatio = clip.compRatio;
    saved.compAttack = clip.compAttack;
    saved.compRelease = clip.compRelease;
    saved.compMakeup = clip.compMakeup;
    saved.deEssOn = clip.deEssOn;
    saved.deEssFreq = clip.deEssFreq;
    saved.deEssThreshold = clip.deEssThreshold;
    saved.deEssRange = clip.deEssRange;
    saved.kind = clip.kind;
    saved.kindEdited = clip.kindEdited;
    saved.loop = clip.loop;
    saved.cropStart = clip.cropStart;
    saved.cropEnd = clip.cropEnd;
    saved.fadeIn = clip.fadeIn;
    saved.fadeOut = clip.fadeOut;
    saved.pitch = clip.pitch;
    saved.fine = clip.fine;
    saved.editVolume = clip.editVolume;
    saved.editAttack = clip.editAttack;
    saved.editDecay = clip.editDecay;
    saved.editSustain = clip.editSustain;
    saved.editRelease = clip.editRelease;
    saved.editLength = clip.editLength;
    saved.editLow = clip.editLow;
    saved.editHigh = clip.editHigh;
    saved.editPan = clip.editPan;
    saved.editWidth = clip.editWidth;
    saved.editOff = clip.editOff;
    saved.editStash = clip.editStash;
    saved.editReverse = clip.editReverse;
    saved.seconds = clip.seconds;
    saved.lengthText = clip.lengthText;
    saved.rateText = clip.rateText;
    saved.bitText = clip.bitText;
    saved.bpm = clip.bpm;
    saved.bpmEdited = clip.bpmEdited;
    saved.key = clip.key;
    saved.keyEdited = clip.keyEdited;
    saved.analysisDetailed = clip.analysisDetailed;
    saved.fileTags = clip.fileTags;
    saved.audio = clip.audio;
    saved.originalMp3 = clip.originalMp3;
    return saved;
}

bool MainComponent::sameClipEdit (const ClipMemento& before, const Clip& clip) const
{
    const auto pointsMatch = [&]
    {
        if (before.eqPointShown != clip.eqPointShown)
            return false;

        for (int band = 0; band < eqPointCount; ++band)
            if (before.eqPointOn[band] != clip.eqPointOn[band]
                || before.eqPointType[band] != clip.eqPointType[band]
                || std::abs (before.eqPointHz[band] - clip.eqPointHz[band]) > 0.05f
                || std::abs (before.eqPointDb[band] - clip.eqPointDb[band]) > 0.01f
                || std::abs (before.eqPointQ[band] - clip.eqPointQ[band]) > 0.001f
                || before.eqPointSlope[band] != clip.eqPointSlope[band])
                return false;

        return true;
    };

    return before.id == clip.id
        && before.name == clip.name
        && before.nameEdited == clip.nameEdited
        && before.description == clip.description
        && before.normalize == clip.normalize
        && before.mono == clip.mono
        && before.spread == clip.spread
        && before.dither == clip.dither
        && before.eqLowHz == clip.eqLowHz
        && before.eqHighHz == clip.eqHighHz
        && before.eqCurve == clip.eqCurve
        && before.eqOn == clip.eqOn
        && pointsMatch()
        && before.limitOn == clip.limitOn
        && std::abs (before.limitThreshold - clip.limitThreshold) < 0.01f
        && std::abs (before.limitRelease - clip.limitRelease) < 0.01f
        && std::abs (before.limitCeiling - clip.limitCeiling) < 0.01f
        && std::abs (before.limitGain - clip.limitGain) < 0.01f
        && before.fxExtra == clip.fxExtra
        && before.driveOn == clip.driveOn
        && std::abs (before.driveAmount - clip.driveAmount) < 0.001f
        && std::abs (before.driveFilter - clip.driveFilter) < 0.001f
        && std::abs (before.driveMix - clip.driveMix) < 0.001f
        && before.driveMode == clip.driveMode
        && before.driveWave == clip.driveWave
        && before.color == clip.color
        && before.fxKind == clip.fxKind
        && before.fxType == clip.fxType
        && before.fxMix == clip.fxMix
        && before.fxA == clip.fxA
        && before.fxB == clip.fxB
        && before.fxOn == clip.fxOn
        && before.fxShown == clip.fxShown
        && before.fxReverbOn == clip.fxReverbOn
        && std::abs (before.fxReverbMix - clip.fxReverbMix) < 0.0001f
        && std::abs (before.fxReverbA - clip.fxReverbA) < 0.0001f
        && std::abs (before.fxReverbB - clip.fxReverbB) < 0.0001f
        && before.fxDelayOn == clip.fxDelayOn
        && std::abs (before.fxDelayMix - clip.fxDelayMix) < 0.0001f
        && std::abs (before.fxDelayA - clip.fxDelayA) < 0.0001f
        && std::abs (before.fxDelayB - clip.fxDelayB) < 0.0001f
        && before.fxChorusOn == clip.fxChorusOn
        && std::abs (before.fxChorusMix - clip.fxChorusMix) < 0.0001f
        && std::abs (before.fxChorusA - clip.fxChorusA) < 0.0001f
        && std::abs (before.fxChorusB - clip.fxChorusB) < 0.0001f
        && before.glitchKind == clip.glitchKind
        && before.glitchA == clip.glitchA
        && before.glitchB == clip.glitchB
        && before.glitchC == clip.glitchC
        && before.glitchStyle == clip.glitchStyle
        && before.glitchFilter == clip.glitchFilter
        && before.glitchTone == clip.glitchTone
        && before.glitchMix == clip.glitchMix
        && before.glitchSteps == clip.glitchSteps
        && before.glitchOn == clip.glitchOn
        && before.compOn == clip.compOn
        && before.compThreshold == clip.compThreshold
        && before.compRatio == clip.compRatio
        && before.compAttack == clip.compAttack
        && before.compRelease == clip.compRelease
        && before.compMakeup == clip.compMakeup
        && before.deEssOn == clip.deEssOn
        && before.deEssFreq == clip.deEssFreq
        && before.deEssThreshold == clip.deEssThreshold
        && before.deEssRange == clip.deEssRange
        && before.kind == clip.kind
        && before.kindEdited == clip.kindEdited
        && before.loop == clip.loop
        && before.cropStart == clip.cropStart
        && before.cropEnd == clip.cropEnd
        && before.fadeIn == clip.fadeIn
        && before.fadeOut == clip.fadeOut
        && before.pitch == clip.pitch
        && before.fine == clip.fine
        && std::abs (before.editVolume - clip.editVolume) < 0.0001f
        && std::abs (before.editAttack - clip.editAttack) < 0.0001f
        && std::abs (before.editRelease - clip.editRelease) < 0.0001f
        && std::abs (before.editDecay - clip.editDecay) < 0.0001f
        && std::abs (before.editSustain - clip.editSustain) < 0.0001f
        && std::abs (before.editLength - clip.editLength) < 0.0001f
        && std::abs (before.editLow - clip.editLow) < 0.0001f
        && std::abs (before.editHigh - clip.editHigh) < 0.0001f
        && std::abs (before.editPan - clip.editPan) < 0.0001f
        && std::abs (before.editWidth - clip.editWidth) < 0.0001f
        && before.editOff == clip.editOff
        && before.editStash == clip.editStash
        && before.editReverse == clip.editReverse
        && before.seconds == clip.seconds
        && before.lengthText == clip.lengthText
        && before.rateText == clip.rateText
        && before.bitText == clip.bitText
        && before.bpm == clip.bpm
        && before.bpmEdited == clip.bpmEdited
        && before.key == clip.key
        && before.keyEdited == clip.keyEdited
        && before.analysisDetailed == clip.analysisDetailed
        && sameFileTags (before.fileTags, clip.fileTags)
        && before.audio == clip.audio
        && before.originalMp3 == clip.originalMp3;
}

void MainComponent::restoreClip (Clip& clip, const ClipMemento& saved)
{
    clip.name = saved.name;
    clip.nameEdited = saved.nameEdited;
    clip.description = saved.description;
    clip.normalize = saved.normalize;
    clip.mono = saved.mono;
    clip.spread = saved.spread;
    clip.dither = saved.dither;
    clip.eqLowHz = saved.eqLowHz;
    clip.eqHighHz = saved.eqHighHz;
    clip.eqCurve = saved.eqCurve;
    clip.eqOn = saved.eqOn;
    clip.eqPointShown = saved.eqPointShown;
    clip.limitOn = saved.limitOn;
    clip.limitThreshold = saved.limitThreshold;
    clip.limitRelease = saved.limitRelease;
    clip.limitCeiling = saved.limitCeiling;
    clip.limitGain = saved.limitGain;
    clip.fxExtra = saved.fxExtra;
    clip.driveOn = saved.driveOn;
    clip.driveAmount = saved.driveAmount;
    clip.driveFilter = saved.driveFilter;
    clip.driveMix = saved.driveMix;
    clip.driveMode = saved.driveMode;
    clip.driveWave = saved.driveWave;
    clip.color = saved.color;

    for (int index = 0; index < eqPointCount; ++index)
    {
        clip.eqPointOn[index] = saved.eqPointOn[index];
        clip.eqPointType[index] = saved.eqPointType[index];
        clip.eqPointHz[index] = saved.eqPointHz[index];
        clip.eqPointDb[index] = saved.eqPointDb[index];
        clip.eqPointQ[index] = saved.eqPointQ[index];
        clip.eqPointSlope[index] = saved.eqPointSlope[index];
    }
    clip.fxKind = saved.fxKind;
    clip.fxType = saved.fxType;
    clip.fxMix = saved.fxMix;
    clip.fxA = saved.fxA;
    clip.fxB = saved.fxB;
    clip.fxOn = saved.fxOn;
    clip.fxShown = saved.fxShown;
    clip.fxReverbOn = saved.fxReverbOn;
    clip.fxReverbMix = saved.fxReverbMix;
    clip.fxReverbA = saved.fxReverbA;
    clip.fxReverbB = saved.fxReverbB;
    clip.fxDelayOn = saved.fxDelayOn;
    clip.fxDelayMix = saved.fxDelayMix;
    clip.fxDelayA = saved.fxDelayA;
    clip.fxDelayB = saved.fxDelayB;
    clip.fxChorusOn = saved.fxChorusOn;
    clip.fxChorusMix = saved.fxChorusMix;
    clip.fxChorusA = saved.fxChorusA;
    clip.fxChorusB = saved.fxChorusB;
    clip.glitchKind = saved.glitchKind;
    clip.glitchA = saved.glitchA;
    clip.glitchB = saved.glitchB;
    clip.glitchC = saved.glitchC;
    clip.glitchStyle = saved.glitchStyle;
    clip.glitchFilter = saved.glitchFilter;
    clip.glitchTone = saved.glitchTone;
    clip.glitchMix = saved.glitchMix;
    clip.glitchSteps = saved.glitchSteps;
    clip.glitchOn = saved.glitchOn;
    clip.compOn = saved.compOn;
    clip.compThreshold = saved.compThreshold;
    clip.compRatio = saved.compRatio;
    clip.compAttack = saved.compAttack;
    clip.compRelease = saved.compRelease;
    clip.compMakeup = saved.compMakeup;
    clip.deEssOn = saved.deEssOn;
    clip.deEssFreq = saved.deEssFreq;
    clip.deEssThreshold = saved.deEssThreshold;
    clip.deEssRange = saved.deEssRange;
    clip.kind = saved.kind;
    clip.kindEdited = saved.kindEdited;
    clip.loop = saved.loop;
    clip.cropStart = saved.cropStart;
    clip.cropEnd = saved.cropEnd;
    clip.fadeIn = saved.fadeIn;
    clip.fadeOut = saved.fadeOut;
    clip.pitch = saved.pitch;
    clip.fine = saved.fine;
    clip.editVolume = saved.editVolume;
    clip.editAttack = saved.editAttack;
    clip.editDecay = saved.editDecay;
    clip.editSustain = saved.editSustain;
    clip.editRelease = saved.editRelease;
    clip.editLength = saved.editLength;
    clip.editLow = saved.editLow;
    clip.editHigh = saved.editHigh;
    clip.editPan = saved.editPan;
    clip.editWidth = saved.editWidth;
    clip.editOff = saved.editOff;
    clip.editStash = saved.editStash;
    clip.editReverse = saved.editReverse;
    clip.seconds = saved.seconds;
    clip.lengthText = saved.lengthText;
    clip.rateText = saved.rateText;
    clip.bitText = saved.bitText;
    clip.bpm = saved.bpm;
    clip.bpmEdited = saved.bpmEdited;
    clip.key = saved.key;
    clip.keyEdited = saved.keyEdited;
    clip.analysisDetailed = saved.analysisDetailed;
    clip.fileTags = saved.fileTags;

    if (saved.audio != nullptr && saved.audio != clip.audio)
    {
        clip.audio = saved.audio;
        clip.overviewPeaks.clear();
        clip.livePeaks.clear();
        clip.sessionDirty = true;
        clip.channels = juce::jmax (1, clip.audio->getNumChannels());
    }

    clip.originalMp3 = saved.originalMp3;
    ++clip.analysisToken;
}

void MainComponent::showRestoredClip (int row, bool restartPlayback, const juce::String& statusText)
{
    storeClipList();
    refresh();

    if (row >= 0 && row < (int) clips.size() && table.getLastRowSelected() != row)
    {
        if (restartPlayback)
            selectionKeepsPlayback = true;

        table.selectRow (row);
        selectionKeepsPlayback = false;
    }

    updateWaveform();
    drumRack.refreshEdit();
    refreshEqPanel();
    refreshFxPanel();
        refreshGlitchPanel();
    refreshCompPanel();
    refreshLimitPanel();
    refreshDrivePanel();

    if (playingRow == row && ! restartPlayback)
    {
        publishRolloff (false);
        publishEqBands (false);
        publishFx (false);
        publishGlitch (false);
        publishComp (false);
        publishDrive (false);
        publishLimit (false);
    }

    if (restartPlayback)
        previewRow (row);

    setStatus (statusText);
}

void MainComponent::pushWork (WorkEdit record)
{
    undoStack.push_back (std::move (record));

    if ((int) undoStack.size() > 50)
        undoStack.erase (undoStack.begin());

    redoStack.clear();
}

void MainComponent::undoClipEdit()
{
    flushClipHistory();

    if (undoStack.empty())
    {
        setStatus ("Nothing to undo.");
        return;
    }

    const auto saved = undoStack.back();
    undoStack.pop_back();

    if (saved.kind == WorkEdit::Kind::drums)
    {
        WorkEdit current;
        current.kind = WorkEdit::Kind::drums;
        current.drums = drumRack.captureEdit();
        applyingHistory = true;
        drumRack.restoreEdit (saved.drums);
        applyingHistory = false;
        redoStack.push_back (std::move (current));
        setStatus ("Undid the drum change.");
        return;
    }

    if (saved.kind == WorkEdit::Kind::keys)
    {
        WorkEdit current;
        current.kind = WorkEdit::Kind::keys;
        current.keys = keyboard.captureEdit();
        applyingHistory = true;
        keyboard.restoreEdit (saved.keys);
        applyingHistory = false;
        redoStack.push_back (std::move (current));
        setStatus ("Undid the keyboard change.");
        return;
    }

    const int index = indexOf (saved.clip.id);

    if (index < 0)
    {
        undoStack.push_back (saved);
        setStatus (saved.clip.name + " is no longer in the list.");
        return;
    }

    auto& clip = clips[(size_t) index];
    WorkEdit current;
    current.kind = WorkEdit::Kind::clip;
    current.clip = mementoOf (clip);
    const bool restart = playingRow == index && transport.isPlaying();
    const auto previousName = clip.name;

    if (renamingId == clip.id)
        cancelRename();

    applyingHistory = true;
    restoreClip (clip, saved.clip);
    applyingHistory = false;
    redoStack.push_back (std::move (current));

    juce::String error;

    if (previousName != clip.name && ! moveSavedFile (clip, error) && error.isNotEmpty())
    {
        showRestoredClip (index, restart, error);
        return;
    }

    showRestoredClip (index, restart, "Undid the change to " + clip.name + ".");
}

void MainComponent::redoClipEdit()
{
    flushClipHistory();

    if (redoStack.empty())
    {
        setStatus ("Nothing to redo.");
        return;
    }

    const auto saved = redoStack.back();
    redoStack.pop_back();

    if (saved.kind == WorkEdit::Kind::drums)
    {
        WorkEdit current;
        current.kind = WorkEdit::Kind::drums;
        current.drums = drumRack.captureEdit();
        applyingHistory = true;
        drumRack.restoreEdit (saved.drums);
        applyingHistory = false;
        undoStack.push_back (std::move (current));
        setStatus ("Redid the drum change.");
        return;
    }

    if (saved.kind == WorkEdit::Kind::keys)
    {
        WorkEdit current;
        current.kind = WorkEdit::Kind::keys;
        current.keys = keyboard.captureEdit();
        applyingHistory = true;
        keyboard.restoreEdit (saved.keys);
        applyingHistory = false;
        undoStack.push_back (std::move (current));
        setStatus ("Redid the keyboard change.");
        return;
    }

    const int index = indexOf (saved.clip.id);

    if (index < 0)
    {
        redoStack.push_back (saved);
        setStatus (saved.clip.name + " is no longer in the list.");
        return;
    }

    auto& clip = clips[(size_t) index];
    WorkEdit current;
    current.kind = WorkEdit::Kind::clip;
    current.clip = mementoOf (clip);
    const bool restart = playingRow == index && transport.isPlaying();
    const auto previousName = clip.name;

    if (renamingId == clip.id)
        cancelRename();

    applyingHistory = true;
    restoreClip (clip, saved.clip);
    applyingHistory = false;
    undoStack.push_back (std::move (current));

    juce::String error;

    if (previousName != clip.name && ! moveSavedFile (clip, error) && error.isNotEmpty())
    {
        showRestoredClip (index, restart, error);
        return;
    }

    showRestoredClip (index, restart, "Redid the change to " + clip.name + ".");
}
