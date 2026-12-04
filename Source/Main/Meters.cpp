#include "MainShared.h"

// MainComponent: Output level, the level meter, and the work bar.

void MainComponent::OutputLevel::setSource (juce::AudioSource* next)
{
    source = next;
}

void MainComponent::OutputLevel::setMasterGain (float gain)
{
    masterGain.store (juce::jlimit (0.0f, mixerMaxGain, gain));
}

void MainComponent::OutputLevel::setVocoderLevel (float level)
{
    vocoderBus.store (juce::jlimit (0.0f, mixerMaxGain, level));
}

void MainComponent::OutputLevel::setArrange (const ArrangeSlot* slots, int count)
{
    arrangeEngine.setVoices (slots, count);
}

void MainComponent::OutputLevel::setArrangeGains (const float* values)
{
    arrangeEngine.setGains (values);
}

void MainComponent::OutputLevel::setArrangePlaying (bool on)
{
    arrangeEngine.setPlaying (on);
}

void MainComponent::OutputLevel::setArrangeLoop (bool on)
{
    arrangeEngine.setLoop (on);
}

void MainComponent::OutputLevel::setArrangeLoopRange (double from, double to)
{
    arrangeEngine.setLoopRange (from, to);
}

void MainComponent::OutputLevel::setArrangeAudible (const bool* values)
{
    arrangeEngine.setAudible (values);
}

void MainComponent::OutputLevel::setArrangeMono (const bool* values)
{
    arrangeEngine.setMono (values);
}

void MainComponent::OutputLevel::setArrangeInserts (const TrackInsert* values)
{
    arrangeEngine.setInserts (values);
}

void MainComponent::OutputLevel::locateArrange (double atBeat)
{
    arrangeEngine.locate (atBeat);
}

void MainComponent::OutputLevel::stopArrange()
{
    arrangeEngine.stop();
}

void MainComponent::OutputLevel::pushInPeak (float value)
{
    if (! std::isfinite (value))
        return;

    inBlock.store (juce::jmax (0.0f, value));
}

void MainComponent::OutputLevel::pushPeak (float value)
{
    if (! std::isfinite (value))
        return;

    lastBlock.store (juce::jmax (0.0f, value), std::memory_order_relaxed);

    if (value <= 0.0f)
        return;

    float prev = peak.load (std::memory_order_relaxed);

    while (value > prev
           && ! peak.compare_exchange_weak (prev, value, std::memory_order_relaxed))
    {
    }

    if (value >= 0.999f)
        clipped.store (1, std::memory_order_relaxed);
}

float MainComponent::OutputLevel::consumePeak()
{
    return peak.exchange (0.0f, std::memory_order_relaxed);
}

bool MainComponent::OutputLevel::consumeClip()
{
    return clipped.exchange (0, std::memory_order_relaxed) != 0;
}

void MainComponent::OutputLevel::setMetronome (bool on, double bpm)
{
    metronomeBpm.store (clampTempo (bpm));
    metronomeOn.store (on);

    if (on)
        metronomeArm.store (1);
}

void MainComponent::OutputLevel::setMetronomeBpm (double bpm)
{
    metronomeBpm.store (clampTempo (bpm));
}

void MainComponent::OutputLevel::setMetronomeLevel (float level)
{
    metronomeLevel.store (juce::jlimit (0.0f, 1.0f, level));
}

void MainComponent::OutputLevel::setClipFades (int fadeIn, int fadeOut, int region)
{
    clipFadeIn.store (juce::jmax (0, fadeIn));
    clipFadeOut.store (juce::jmax (0, fadeOut));
    clipFadeRegion.store (juce::jmax (0, region));
}

void MainComponent::OutputLevel::setClipEnvelope (int attack, int decay, float sustain, int release)
{
    clipEnvAttack.store (juce::jmax (0, attack));
    clipEnvDecay.store (juce::jmax (0, decay));
    clipEnvSustain.store (juce::jlimit (0.0f, 1.0f, sustain));
    clipEnvRelease.store (juce::jmax (0, release));
}

void MainComponent::OutputLevel::setClipEditGain (float gain)
{
    clipEditGain.store (juce::jlimit (0.0f, 1.0f, gain));
}

void MainComponent::OutputLevel::setClipPan (float pan)
{
    clipPan.store (juce::jlimit (-1.0f, 1.0f, pan));
}

void MainComponent::OutputLevel::setClipWidth (float width)
{
    clipWidth.store (juce::jlimit (0.0f, 2.0f, width));
}

void MainComponent::OutputLevel::setTransport (juce::AudioTransportSource* next)
{
    clipTransport = next;
}

void MainComponent::OutputLevel::setMeter (int beats, int unit)
{
    if (unit != 2 && unit != 8 && unit != 16)
        unit = 4;

    metronomeBeats.store (juce::jlimit (1, 12, beats));
    metronomeUnit.store (unit);
    metronomeArm.store (1);
}

void MainComponent::OutputLevel::rebuildRolloff()
{
    const bool wasGentle = rolloff.gentle;
    const int oldLow = rolloff.lowStages;
    const int oldHigh = rolloff.highStages;
    const bool wasLow = rolloff.lowOn;
    const bool wasHigh = rolloff.highOn;
    rolloff = makeRolloff (metronomeRate, rolloffLowHz, rolloffHighHz, rolloffCurve);

    if (rolloff.gentle != wasGentle || rolloff.lowStages != oldLow || rolloff.highStages != oldHigh
        || rolloff.lowOn != wasLow || rolloff.highOn != wasHigh)
    {
        for (auto& state : rolloffState)
            state = {};
    }
}

void MainComponent::OutputLevel::setComp (const CompSettings& settings, bool resetState)
{
    compOn.store (settings.on);
    compThreshold.store (juce::jlimit (-48.0f, 0.0f, settings.thresholdDb));
    compRatio.store (juce::jlimit (1.0f, 20.0f, settings.ratio));
    compAttack.store (juce::jlimit (0.2f, 80.0f, settings.attackMs));
    compRelease.store (juce::jlimit (10.0f, 500.0f, settings.releaseMs));
    compMakeup.store (juce::jlimit (0.0f, 24.0f, settings.makeupDb));
    deEssOn.store (settings.deEssOn);
    deEssFreq.store (juce::jlimit (2000.0f, 16000.0f, settings.deEssFreq));
    deEssThreshold.store (juce::jlimit (-60.0f, 0.0f, settings.deEssThresholdDb));
    deEssRange.store (juce::jlimit (0.0f, 24.0f, settings.deEssRangeDb));

    if (! settings.deEssOn)
        deEssDb.store (0.0f);

    if (! settings.on)
        grDb.store (0.0f);

    if (resetState)
        compReset.store (1);
}

void MainComponent::OutputLevel::setGlitch (const GlitchSettings& settings, bool resetState)
{
    glitchKind.store (juce::jlimit (0, 4, settings.kind));
    glitchA.store (juce::jlimit (0.0f, 1.0f, settings.a));
    glitchB.store (juce::jlimit (0.0f, 1.0f, settings.b));
    glitchC.store (juce::jlimit (0.0f, 1.0f, settings.c));
    glitchStyle.store (juce::jlimit (0, glitchCrushStyleCount - 1, settings.style));
    glitchFilter.store (juce::jlimit (0, glitchCrushFilterCount - 1, settings.filter));
    glitchTone.store (juce::jlimit (0.0f, 1.0f, settings.tone));
    glitchMix.store (juce::jlimit (0.0f, 1.0f, settings.mix));
    glitchSteps.store (settings.steps);
    glitchOn.store (settings.on);

    if (resetState)
        glitchReset.store (1);
}

void MainComponent::OutputLevel::setArp (const ArpSettings& settings, bool resetState)
{
    arpOn.store (settings.on);
    arpSample.store (settings.sample);
    arpPattern.store (juce::jlimit (0, arpPatternCount - 1, settings.pattern));
    arpRate.store (juce::jlimit (0, arpRateCount - 1, settings.rate));
    arpOctaves.store (juce::jlimit (1, 4, settings.octaves));
    arpGate.store (juce::jlimit (0.15f, 1.0f, settings.gate));

    if (resetState)
        arpReset.store (1);
}

void MainComponent::OutputLevel::setArpSource (std::shared_ptr<juce::AudioBuffer<float>> audio, double fileRate,
                                               int cropStart, int cropEnd, float baseRatio)
{
    juce::SpinLock::ScopedLockType guard (arpLock);
    arpAudio = std::move (audio);
    arpFileRate = fileRate > 1000.0 ? fileRate : 48000.0;
    arpCropStart = juce::jmax (0, cropStart);
    arpCropEnd = juce::jmax (arpCropStart, cropEnd);

    if (arpAudio != nullptr)
        arpCropEnd = juce::jmin (arpCropEnd, arpAudio->getNumSamples());
    arpBaseRatio = baseRatio > 0.0f ? baseRatio : 1.0f;
}

void MainComponent::OutputLevel::setVocoderTone (float sustain, float fill, float formant)
{
    vocoderSustain.store (juce::jlimit (0.0f, 1.0f, sustain));
    vocoderFill.store (juce::jlimit (0.0f, 1.0f, fill));
    vocoderFormant.store (juce::jlimit (-1.0f, 1.0f, formant));
}

void MainComponent::OutputLevel::setVocoder (int route, int source, float mix, float sharp, bool on, bool resetState)
{
    vocoderRoute.store (route == 3 || route == 4 ? route : 1);
    vocoderSource.store (source == 1 ? 1 : 0);
    vocoderMix.store (juce::jlimit (0.0f, 1.0f, mix));
    vocoderSharp.store (juce::jlimit (0.0f, 1.0f, sharp));
    vocoderOn.store (on);

    if (resetState)
        vocoderReset.store (1);
}

void MainComponent::OutputLevel::captureInput (const float* const* data, int channels, int numSamples)
{
    vocoderCaptured = 0;

    if (data == nullptr || channels <= 0 || numSamples <= 0
        || ! (micCarrier() || autoTuneActive.load() || looperMic.load() || tunerMic.load()))
        return;

    if (vocoderCapture.getNumChannels() < 2 || vocoderCapture.getNumSamples() <= 0)
        return;

    const int count = juce::jmin (numSamples, vocoderCapture.getNumSamples());
    const int have = juce::jmin (2, channels);

    for (int channel = 0; channel < 2; ++channel)
    {
        const int sourceChannel = channel < have ? channel : 0;

        if (data[sourceChannel] != nullptr)
            vocoderCapture.copyFrom (channel, 0, data[sourceChannel], count);
        else
            vocoderCapture.clear (channel, 0, count);
    }

    vocoderCaptured = count;
    taps.push (LiveTaps::mic, vocoderCapture, 0, count);
}

bool MainComponent::OutputLevel::micCarrier() const
{
    return vocoderOn.load() && vocoderRoute.load() == 1;
}

bool MainComponent::OutputLevel::takeVocoderPrint (const float** pointers, int& numSamples) const
{
    if (pointers == nullptr || vocoderPrintCount <= 0 || vocoderCapture.getNumSamples() < vocoderPrintCount)
        return false;

    pointers[0] = vocoderCapture.getReadPointer (0);
    pointers[1] = vocoderCapture.getReadPointer (1);
    numSamples = vocoderPrintCount;
    return true;
}

void MainComponent::OutputLevel::setXyFilter (const XyFilterSettings& settings)
{
    juce::SpinLock::ScopedLockType guard (xyLock);
    xySettings = settings;
}

void MainComponent::OutputLevel::setAutoTune (const AutoTuneSettings& settings, const MidiFxSettings& scale)
{
    {
        juce::SpinLock::ScopedLockType guard (autoTuneLock);
        const bool turnedOn = settings.on && ! autoTuneSettings.on;
        autoTuneSettings = settings;
        autoTuneScale = scale;

        if (turnedOn)
            autoTuneEngine.reset();
    }

    autoTuneActive.store (settings.on);
}

bool MainComponent::OutputLevel::takeAutoTunePrint (const float** pointers, int& numSamples) const
{
    if (pointers == nullptr || autoTunePrintCount <= 0 || autoTuneOut.getNumSamples() < autoTunePrintCount)
        return false;

    pointers[0] = autoTuneOut.getReadPointer (0);
    pointers[1] = autoTuneOut.getReadPointer (1);
    numSamples = autoTunePrintCount;
    return true;
}

void MainComponent::OutputLevel::setFx (const FxSettings& settings, bool resetState)
{
    fxReverbOn.store (settings.reverb.on);
    fxType.store (juce::jlimit (0, 3, settings.reverb.type));
    fxReverbMix.store (juce::jlimit (0.0f, 1.0f, settings.reverb.mix));
    fxReverbA.store (juce::jlimit (0.0f, 1.0f, settings.reverb.a));
    fxReverbB.store (juce::jlimit (0.0f, 1.0f, settings.reverb.b));
    fxDelayOn.store (settings.delay.on);
    fxDelayMix.store (juce::jlimit (0.0f, 1.0f, settings.delay.mix));
    fxDelayA.store (juce::jlimit (0.0f, 1.0f, settings.delay.a));
    fxDelayB.store (juce::jlimit (0.0f, 1.0f, settings.delay.b));
    fxChorusOn.store (settings.chorus.on);
    fxChorusMix.store (juce::jlimit (0.0f, 1.0f, settings.chorus.mix));
    fxChorusA.store (juce::jlimit (0.0f, 1.0f, settings.chorus.a));
    fxChorusB.store (juce::jlimit (0.0f, 1.0f, settings.chorus.b));
    fxDelayType.store (juce::jlimit (0, 3, settings.delay.type));
    fxChorusType.store (juce::jlimit (0, 2, settings.chorus.type));

    {
        juce::SpinLock::ScopedLockType guard (fxHarmonyLock);
        fxHarmony = settings.harmony;
        fxReverbMore = settings.reverb;
        fxDelayMore = settings.delay;
        fxChorusMore = settings.chorus;
    }

    if (resetState)
        fxReset.store (1);
}

void MainComponent::OutputLevel::setRolloff (float lowHz, float highHz, int curve, bool resetState)
{
    juce::SpinLock::ScopedLockType lock (rolloffLock);
    rolloffLowHz = lowHz;
    rolloffHighHz = highHz;
    rolloffCurve = juce::jlimit (0, 2, curve);
    rebuildRolloff();

    if (resetState)
        for (auto& state : rolloffState)
            state = {};
}

void MainComponent::OutputLevel::setEqBands (const EqSettings& settings, bool resetState)
{
    juce::SpinLock::ScopedLockType lock (eqLock);
    eqSettings = settings;

    if (resetState)
        eqReset.store (1);
}

void MainComponent::OutputLevel::setDrive (const DriveSettings& settings, bool resetState)
{
    driveOn.store (settings.on);
    driveAmount.store (juce::jlimit (0.0f, 1.0f, settings.drive));
    driveFilter.store (juce::jlimit (0.0f, 1.0f, settings.filter));
    driveMix.store (juce::jlimit (0.0f, 1.0f, settings.mix));
    driveMode.store (juce::jlimit (0, driveFilterCount - 1, settings.mode));
    driveWave.store (juce::jlimit (0, driveWaveCount - 1, settings.wave));

    {
        const juce::SpinLock::ScopedLockType hold (colorLock);
        colorPending = settings.color;
    }

    if (resetState)
        driveReset.store (1);
}

void MainComponent::OutputLevel::setInsertMap (const int busIn[5], const int slotIn[5])
{
    for (int index = 0; index < 5; ++index)
    {
        const int bus = juce::jlimit (0, 7, busIn[index]);
        const int slot = juce::jlimit (0, 2, slotIn[index]);
        const int previous = effectBus[index].exchange (bus);
        effectSlot[index].store (slot);

        if (previous == bus)
            continue;

        if (index == 0)
            eqReset.store (1);
        else if (index == 1)
            fxReset.store (1);
        else if (index == 2)
        {
            compReset.store (1);
            limitReset.store (1);
        }
        else if (index == 3)
            driveReset.store (1);
        else
            glitchReset.store (1);
    }
}

void MainComponent::OutputLevel::setStrip (int channel, int kind, bool on, float mix)
{
    if (channel < 0 || channel >= 7 || kind < 0 || kind >= 3)
        return;

    const int next = on ? 1 : 0;

    if (stripOn[channel][kind].exchange (next) != next)
        stripReset[channel][kind].store (1);

    stripMix[channel][kind].store (juce::jlimit (0.0f, 1.0f, mix));
}

void MainComponent::OutputLevel::setBusRack (int channel, const BusRack& rack, bool reset)
{
    if (channel < 0 || channel >= 7)
        return;

    const int active = rack.audioActive() ? 1 : 0;

    {
        juce::SpinLock::ScopedLockType guard (busLock);
        busLive[channel] = rack;
    }

    const int previous = busActive[channel].exchange (active);

    if (reset || previous != active)
        busReset[channel].store (1);

    if (active == 0)
    {
        busGr[channel].store (0.0f);
        busLimitGr[channel].store (0.0f);
        busGateIn[channel].store (0.0f);
        busGateAmt[channel].store (0.0f);
    }
}

float MainComponent::OutputLevel::busGainReductionDb (int channel) const
{
    if (channel < 0 || channel >= 7)
        return 0.0f;

    return busGr[channel].load();
}

float MainComponent::OutputLevel::busLimitReductionDb (int channel) const
{
    if (channel < 0 || channel >= 7)
        return 0.0f;

    return busLimitGr[channel].load();
}

float MainComponent::OutputLevel::busGateInput (int channel) const
{
    if (channel < 0 || channel >= 7)
        return 0.0f;

    return busGateIn[channel].load();
}

float MainComponent::OutputLevel::busGateClosed (int channel) const
{
    if (channel < 0 || channel >= 7)
        return 0.0f;

    return busGateAmt[channel].load();
}

void MainComponent::OutputLevel::applyStrip (juce::AudioBuffer<float>& bus, int channel, int num)
{
    if (channel < 0 || channel >= 7 || num <= 0 || bus.getNumChannels() <= 0)
        return;

    if (busActive[channel].load() == 0)
    {
        busGateIn[channel].store (0.0f);
        busGateAmt[channel].store (0.0f);
        return;
    }

    BusRack rack;

    {
        juce::SpinLock::ScopedLockType guard (busLock);
        rack = busLive[channel];
    }

    if (busReset[channel].exchange (0) != 0)
    {
        stripEqEngine[channel].reset();
        busDrive[channel].reset();
        stripCompEngine[channel].reset();
        busFx[channel].reset();
        busGlitch[channel].reset();
        busLimit[channel].reset();
        busArp[channel].reset();
    }

    // The arp pitches what the bus plays, step by step, first, as on an arrange track. The Synth,
    // the Piano roll, and the Sampler play notes, so their arp steps through the held notes instead.
    if (rack.arp.on && channel != 2 && channel != 3 && channel != 4)
        busArp[channel].process (bus, 0, num, rack.arp, drumBpm.load());
    else if (busArpWasOn[channel])
        busArp[channel].reset();

    busArpWasOn[channel] = rack.arp.on;

    if (rack.eq.active())
        stripEqEngine[channel].process (bus, 0, num, rack.eq, metronomeRate);

    if (rack.drive.active())
        busDrive[channel].process (bus, 0, num, rack.drive);

    {
        auto comp = rack.comp;
        comp.deEssListen = comp.deEssOn && deEssListen.load();
        busGr[channel].store (stripCompEngine[channel].process (bus, 0, num, comp));
        busDeEssDb[channel].store (stripCompEngine[channel].deEssReduction());
    }

    if (rack.fx.active())
        busFx[channel].process (bus, 0, num, rack.fx, drumBpm.load());

    busGlitch[channel].process (bus, 0, num, rack.glitch, drumBpm.load());
    busGateIn[channel].store (busGlitch[channel].inputPeak());
    busGateAmt[channel].store (busGlitch[channel].closedAmount());
    busLimitGr[channel].store (busLimit[channel].process (bus, 0, num, rack.limit));
}

void MainComponent::OutputLevel::setLimit (const LimitSettings& settings, bool resetState)
{
    limitOn.store (settings.on);
    limitThreshold.store (juce::jlimit (-24.0f, 0.0f, settings.thresholdDb));
    limitRelease.store (juce::jlimit (10.0f, 500.0f, settings.releaseMs));
    limitCeiling.store (juce::jlimit (-12.0f, 0.0f, settings.ceilingDb));
    limitGain.store (juce::jlimit (0.0f, 24.0f, settings.gainDb));

    if (resetState)
        limitReset.store (1);
}

void MainComponent::OutputLevel::setBeat (std::shared_ptr<juce::AudioBuffer<float>> audio, bool playing, bool loop, float gain, bool resetPosition)
{
    juce::SpinLock::ScopedLockType lock (beatLock);
    const int oldLength = beatAudio != nullptr ? beatAudio->getNumSamples() : 0;
    const double oldCursor = beatReadCursor;
    beatAudio = std::move (audio);
    ++beatGeneration;
    beatVoiceLoop = loop;
    beatVoiceGain = juce::jlimit (0.0f, mixerMaxGain, gain);
    const int length = beatAudio != nullptr ? beatAudio->getNumSamples() : 0;

    if (resetPosition || oldLength <= 0 || length <= 0)
        beatReadCursor = 0.0;
    else
        beatReadCursor = juce::jlimit (0.0, (double) juce::jmax (0, length - 1),
                                       oldCursor / (double) oldLength * (double) length);

    beatReadPosition = (int) beatReadCursor;
    beatVoiceOn = playing && length > 0;
    beatAudible.store (beatVoiceOn);
    beatCursor.store (beatReadPosition);
    beatSamples.store (length);
}

void MainComponent::OutputLevel::setBeatSourceBpm (int bpm)
{
    beatSourceBpm.store (juce::jlimit (20, 300, bpm));
}

void MainComponent::OutputLevel::setBeatPlaying (bool on)
{
    juce::SpinLock::ScopedLockType lock (beatLock);

    if (beatAudio == nullptr || beatAudio->getNumSamples() <= 0)
        beatVoiceOn = false;
    else
    {
        if (on && beatReadCursor >= (double) beatAudio->getNumSamples())
            beatReadCursor = 0.0;

        beatReadPosition = (int) beatReadCursor;

        beatVoiceOn = on;
    }

    beatAudible.store (beatVoiceOn);
    beatCursor.store (beatReadPosition);
}

void MainComponent::OutputLevel::setBeatLoop (bool loop)
{
    juce::SpinLock::ScopedLockType lock (beatLock);
    beatVoiceLoop = loop;
}

void MainComponent::OutputLevel::setBeatGain (float gain)
{
    juce::SpinLock::ScopedLockType lock (beatLock);
    beatVoiceGain = juce::jlimit (0.0f, mixerMaxGain, gain);
}

void MainComponent::OutputLevel::mixBeat (juce::AudioBuffer<float>& buffer, int start, int num)
{
    if (num <= 0)
        return;

    std::shared_ptr<juce::AudioBuffer<float>> audio;
    double readCursor = 0.0;
    int generation = 0;
    bool loop = true;
    float gain = 0.0f;
    const double bpm = juce::jlimit (20.0, 300.0, metronomeBpm.load());
    const int sourceBpm = beatSourceBpm.load();
    const double step = sourceBpm >= 20 ? bpm / (double) sourceBpm : 1.0;

    {
        juce::SpinLock::ScopedLockType lock (beatLock);

        if (! beatVoiceOn || beatAudio == nullptr || beatAudio->getNumSamples() <= 0)
        {
            beatBlock.store (0.0f);
            return;
        }

        audio = beatAudio;
        readCursor = beatReadCursor;
        generation = beatGeneration;
        loop = beatVoiceLoop;
        gain = beatVoiceGain;
    }

    juce::ScopedNoDenormals noDenormals;
    const int length = audio->getNumSamples();
    const int srcChannels = juce::jmax (1, audio->getNumChannels());
    const int dstChannels = juce::jmin (8, buffer.getNumChannels());
    const float* src[8] = {};
    float* dst[8] = {};

    for (int channel = 0; channel < dstChannels; ++channel)
    {
        src[channel] = audio->getReadPointer (channel < srcChannels ? channel : channel % srcChannels);
        dst[channel] = buffer.getWritePointer (channel, start);
    }

    bool ended = false;
    float loudest = 0.0f;

    for (int index = 0; index < num; ++index)
    {
        if (readCursor >= (double) length)
        {
            if (! loop)
            {
                ended = true;
                break;
            }

            readCursor = std::fmod (readCursor, (double) length);
        }

        const int left = juce::jlimit (0, length - 1, (int) readCursor);
        int right = left + 1;

        if (right >= length)
            right = loop ? 0 : length - 1;

        const float fraction = (float) (readCursor - (double) left);

        for (int channel = 0; channel < dstChannels; ++channel)
        {
            const float amp = (src[channel][left] + (src[channel][right] - src[channel][left]) * fraction) * gain;
            dst[channel][index] += amp;
            loudest = juce::jmax (loudest, std::abs (amp));
        }

        readCursor += step;
    }

    beatBlock.store (loudest);

    {
        juce::SpinLock::ScopedLockType lock (beatLock);

        if (beatGeneration == generation)
        {
            beatReadCursor = readCursor;
            beatReadPosition = juce::jlimit (0, juce::jmax (0, length - 1), (int) readCursor);
            beatCursor.store (beatReadPosition);

            if (ended)
                beatVoiceOn = false;

            beatAudible.store (beatVoiceOn);
        }
    }
}

void MainComponent::OutputLevel::mixMetronome (juce::AudioBuffer<float>& buffer, int start, int num)
{
    if (countInArm.exchange (0) != 0)
    {
        countInActive.store (true);
        countInStarting = true;
        metronomeArm.store (1);
    }

    // The click sounds with the metronome on, or with Metronome when recording only while
    // something records, and always through a count-in. It keeps time on the shared clock.
    const bool wanted = (metronomeWhenRecording.load() ? recordingActive.load() : metronomeOn.load()) || countInActive.load();

    if (wanted != clickWasOn)
    {
        clickWasOn = wanted;
        TempoClock::setRunning (TempoClock::metronome, wanted);

        if (wanted)
            metronomeArm.store (1);
    }

    const bool on = wanted && metronomeRate > 0.0 && num > 0;
    auto writer = metronomeFeedBegin (metronomeRate, on);
    int endedClick = 0;

    if (! on)
    {
        for (int i = 0; i < num; ++i)
            metronomeFeedStore (writer, 0.0f);

        metronomeFeedFinish (writer, 0);
        return;
    }

    const double bpm = juce::jlimit (20.0, 300.0, metronomeBpm.load());
    const float gain = juce::jlimit (0.0f, 1.0f, metronomeLevel.load());
    const int beatsInBar = juce::jmax (1, metronomeBeats.load());
    const int unit = metronomeUnit.load() == 2 || metronomeUnit.load() == 8 || metronomeUnit.load() == 16
                         ? metronomeUnit.load() : 4;

    // Turned on while the sequencer or the roll plays: the click lands on their beat, with
    // the accent on their bar's first beat. Alone, the shared clock starts with the click.
    if (metronomeArm.exchange (0) != 0)
    {
        clickLeft = 0;
        const long long bar = beatsInBar;

        if (TempoClock::othersRunning (TempoClock::metronome))
        {
            long long index = 0;
            double wait = 0.0;
            TempoClock::join (4.0 / (double) unit, metronomeRate, bpm, index, wait);
            samplesUntilClick = wait;
            beat = index;

            // A count-in over parts already playing: a full bar, then the take starts on
            // the next bar line.
            if (countInStarting)
                countInTarget = (index % bar == 0) ? index + bar : (index / bar + 2) * bar;
        }
        else if (countInStarting)
        {
            // A count-in alone: the shared clock is set a bar back, so the take's downbeat
            // is its beat one and every part starts there at its first step.
            TempoClock::beats.store (-(double) bar * 4.0 / (double) unit);
            samplesUntilClick = 0.0;
            beat = -bar;
            countInTarget = 0;
        }
        else
        {
            TempoClock::restart();
            samplesUntilClick = 0.0;
            beat = 0;
        }

        countInStarting = false;
    }
    const double interval = metronomeRate * 60.0 / bpm * (4.0 / (double) unit);
    const int clickLength = juce::jmax (1, (int) std::llround (metronomeRate * 0.018));

    if (samplesUntilClick > interval)
        samplesUntilClick = interval;
    auto done = 0;

    while (done < num)
    {
        if (clickLeft > 0)
        {
            const int count = juce::jmin (clickLeft, num - done);

            for (int i = 0; i < count; ++i)
            {
                const float env = 1.0f - (float) clickAt / (float) clickLength;
                const float sample = std::sin (clickPhase) * (0.35f * gain) * env * env;
                clickPhase += juce::MathConstants<float>::twoPi * clickHz / (float) metronomeRate;

                for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                    buffer.addSample (channel, start + done + i, sample);

                metronomeFeedStore (writer, sample);
                ++clickAt;
            }

            clickLeft -= count;
            done += count;

            if (clickLeft == 0)
                endedClick = clickLength;

            continue;
        }

        if (samplesUntilClick <= 0.0)
        {
            clickLeft = clickLength;
            clickAt = 0;
            clickPhase = 0.0f;
            clickHz = (((beat % beatsInBar) + beatsInBar) % beatsInBar == 0) ? 1568.0f : 880.0f;

            // The count-in hands over on the take's downbeat, which still clicks as its first beat.
            if (countInActive.load())
            {
                countInLeft.store ((int) juce::jmax (0LL, countInTarget - beat));

                if (beat >= countInTarget)
                {
                    countInActive.store (false);
                    countInDone.store (true);
                }
            }

            ++beat;
            samplesUntilClick += interval;
            continue;
        }

        const int skip = juce::jmin (num - done, juce::jmax (1, (int) std::floor (samplesUntilClick)));

        for (int i = 0; i < skip; ++i)
            metronomeFeedStore (writer, 0.0f);

        samplesUntilClick -= skip;
        done += skip;
    }

    metronomeFeedFinish (writer, endedClick);
}

void MainComponent::OutputLevel::prepareToPlay (int samplesPerBlockExpected, double sampleRate)
{
    metronomeRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    playbackRate.store (metronomeRate);
    clipWidener.prepare (metronomeRate);
    taps.setRate (metronomeRate);
    samplesUntilClick = 0.0;
    clickLeft = 0;
    beat = 0;

    if (source != nullptr)
        source->prepareToPlay (samplesPerBlockExpected, sampleRate);

    juce::SpinLock::ScopedLockType lock (rolloffLock);
    rebuildRolloff();

    for (auto& state : rolloffState)
        state = {};

    fx.prepare (metronomeRate);
    glitch.prepare (metronomeRate);
    vocoder.prepare (metronomeRate);
    vocoderDroneGain = 1.0f;
    const int vocoderBlockSize = juce::jmax (samplesPerBlockExpected, 8192);
    vocoderCapture.setSize (2, vocoderBlockSize, false, false, true);
    vocoderInput.setSize (2, vocoderBlockSize, false, false, true);
    vocoderCarrierBus.setSize (2, vocoderBlockSize, false, false, true);
    vocoderWet.setSize (2, vocoderBlockSize, false, false, true);
    clickScratch.setSize (2, vocoderBlockSize, false, false, true);
    vocoderDrone.setSize (1, vocoderBlockSize, false, false, true);
    vocoderCaptured = 0;
    vocoderPrintCount = 0;
    comp.prepare (metronomeRate);
    drive.prepare (metronomeRate);
    limit.prepare (metronomeRate);
    master.prepare (metronomeRate);
    master.prepareBands (juce::jmax (samplesPerBlockExpected, 8192));
    arrangeEngine.prepare (metronomeRate, juce::jmax (samplesPerBlockExpected, 8192));
    eqBands.reset();

    for (int channel = 0; channel < 7; ++channel)
    {
        stripCompEngine[channel].prepare (metronomeRate);
        stripReverb[channel].setSampleRate (metronomeRate);
        stripReverb[channel].reset();
        stripEqEngine[channel].reset();
        busFx[channel].prepare (metronomeRate);
        busArp[channel].prepare (metronomeRate);
        busDrive[channel].prepare (metronomeRate);
        busGlitch[channel].prepare (metronomeRate);
        busLimit[channel].prepare (metronomeRate);
    }

    resampleScratch.setSize (2, juce::jmax (samplesPerBlockExpected, 8192), false, false, true);
    seekScratch.setSize (8, juce::jmax (samplesPerBlockExpected, 8192), false, false, true);
    looperInput.setSize (2, juce::jmax (samplesPerBlockExpected, 8192), false, false, true);
    autoTuneOut.setSize (2, juce::jmax (samplesPerBlockExpected, 8192), false, false, true);
    autoTunePrintCount = 0;
    xyFilter.prepare (metronomeRate);

    {
        juce::SpinLock::ScopedLockType guard (autoTuneLock);
        autoTuneEngine.prepare (metronomeRate);
    }

    for (int channel = 0; channel < 7; ++channel)
        busGlitch[channel].setLiveReverse (true);
}

void MainComponent::OutputLevel::releaseResources()
{
    if (source != nullptr)
        source->releaseResources();
}

void MainComponent::OutputLevel::getNextAudioBlock (const juce::AudioSourceChannelInfo& buffer)
{
    vocoderPrintCount = 0;
    autoTunePrintCount = 0;

    if (source != nullptr)
        source->getNextAudioBlock (buffer);
    else
        buffer.clearActiveBufferRegion();

    if (buffer.buffer == nullptr || buffer.numSamples <= 0)
        return;

    // A skip while the clip plays: this block came from the old place. It is read again
    // from the new place, and the first few milliseconds fade from one to the other.
    // Jumping straight there cut the wave mid-swing, and that step was the pop.
    // The skip is taken under seekLock, which a source change also holds, so it never
    // lands on a source being swapped out. Busy: it waits for the next block.
    if (clipTransport != nullptr && seekTo.load() >= 0.0)
    {
        const juce::SpinLock::ScopedTryLockType guard (seekLock);

        if (guard.isLocked())
        {
            if (const double jump = seekTo.exchange (-1.0); jump >= 0.0)
            {
                const int channels = buffer.buffer->getNumChannels();

                if (clipTransport->isPlaying() && source != nullptr && channels <= seekScratch.getNumChannels()
                    && buffer.numSamples <= seekScratch.getNumSamples())
                {
                    for (int channel = 0; channel < channels; ++channel)
                        seekScratch.copyFrom (channel, 0, *buffer.buffer, channel, buffer.startSample, buffer.numSamples);

                    clipTransport->setPosition (jump);
                    source->getNextAudioBlock (buffer);
                    const int fade = juce::jlimit (1, buffer.numSamples, (int) (metronomeRate * 0.008));

                    for (int channel = 0; channel < channels; ++channel)
                    {
                        float* data = buffer.buffer->getWritePointer (channel, buffer.startSample);
                        const float* old = seekScratch.getReadPointer (channel);

                        for (int index = 0; index < fade; ++index)
                        {
                            const float in = (float) (index + 1) / (float) fade;
                            data[index] = old[index] * (1.0f - in) + data[index] * in;
                        }
                    }
                }
                else
                {
                    clipTransport->setPosition (jump);
                }
            }
        }
    }

    const int fadeIn = clipFadeIn.load();
    const int fadeOut = clipFadeOut.load();
    const int region = clipFadeRegion.load();
    const int envAttack = clipEnvAttack.load();
    const int envDecay = clipEnvDecay.load();
    const float envSustain = clipEnvSustain.load();
    const int envRelease = clipEnvRelease.load();
    const bool shaped = envAttack > 0 || envRelease > 0 || envSustain < 0.999f;

    if (clipTransport != nullptr && region > 1 && (fadeIn > 0 || fadeOut > 0 || shaped))
    {
        const juce::int64 blockStart = clipTransport->getNextReadPosition() - buffer.numSamples;
        const int channels = buffer.buffer->getNumChannels();

        for (int index = 0; index < buffer.numSamples; ++index)
        {
            const juce::int64 pos = blockStart + index;
            float gain = 1.0f;

            if (fadeIn > 0 && pos >= 0 && pos < fadeIn)
                gain = (float) (pos + 1) / (float) fadeIn;

            if (fadeOut > 0 && pos >= 0)
            {
                const juce::int64 remain = (juce::int64) region - pos;

                if (remain < fadeOut)
                    gain = juce::jmin (gain, juce::jmax (0.0f, (float) remain / (float) fadeOut));
            }

            // Edit's envelope multiplies the fades: up over Attack, down to Sustain over Decay,
            // and out over Release at the end.
            if (shaped && pos >= 0)
                gain *= clipEnvelopeGain (pos, region, envAttack, envDecay, envSustain, envRelease);

            if (gain >= 0.999f)
                continue;

            for (int channel = 0; channel < channels; ++channel)
            {
                float* data = buffer.buffer->getWritePointer (channel, buffer.startSample);
                data[index] *= gain;
            }
        }
    }

    if (clipTransport != nullptr && clipTransport->isPlaying())
    {
        // The clock for the playhead: the position after this block, at this moment.
        stampSeq.fetch_add (1, std::memory_order_acq_rel);
        stampSeconds.store (clipTransport->getCurrentPosition(), std::memory_order_relaxed);
        stampMs.store (juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
        stampSeq.fetch_add (1, std::memory_order_acq_rel);
        const float editGain = clipEditGain.load();

        if (editGain < 0.999f)
            buffer.buffer->applyGain (buffer.startSample, buffer.numSamples, editGain);
    }

    if (arpReset.exchange (0) != 0)
        arpVoice.reset();

    if (arpOn.load() && arpSample.load() && clipTransport != nullptr && clipTransport->isPlaying())
    {
        std::shared_ptr<juce::AudioBuffer<float>> audio;
        int cropStart = 0;
        int cropEnd = 0;
        double fileRate = 48000.0;
        float baseRatio = 1.0f;

        {
            juce::SpinLock::ScopedLockType guard (arpLock);
            audio = arpAudio;
            cropStart = arpCropStart;
            cropEnd = arpCropEnd;
            fileRate = arpFileRate;
            baseRatio = arpBaseRatio;
        }

        if (audio != nullptr && audio->getNumSamples() > 1 && audio->getNumChannels() > 0 && cropEnd > cropStart + 1)
        {
            ArpSettings settings;
            settings.on = true;
            settings.sample = true;
            settings.pattern = arpPattern.load();
            settings.rate = arpRate.load();
            settings.octaves = arpOctaves.load();
            settings.gate = arpGate.load();
            buffer.buffer->clear (buffer.startSample, buffer.numSamples);
            const float* in[2] = { audio->getReadPointer (0),
                                   audio->getNumChannels() > 1 ? audio->getReadPointer (1) : audio->getReadPointer (0) };
            float* out[2] {};
            const int channels = juce::jmin (2, buffer.buffer->getNumChannels());

            for (int channel = 0; channel < channels; ++channel)
                out[channel] = buffer.buffer->getWritePointer (channel, buffer.startSample);

            arpVoice.render (out, channels, buffer.numSamples, metronomeRate, drumBpm.load(), settings,
                             in, 2, cropStart, cropEnd, fileRate, baseRatio);
            const float editGain = clipEditGain.load();

            if (editGain < 0.999f)
                buffer.buffer->applyGain (buffer.startSample, buffer.numSamples, editGain);
        }
    }

    if (clipTransport != nullptr && clipTransport->isPlaying() && buffer.buffer->getNumChannels() >= 2)
    {
        const float width = clipWidth.load();

        if (std::abs (width - 1.0f) >= 0.001f)
            clipWidener.process (buffer.buffer->getWritePointer (0, buffer.startSample),
                                 buffer.buffer->getWritePointer (1, buffer.startSample), buffer.numSamples, width);

        const float pan = clipPan.load();

        if (std::abs (pan) >= 0.0005f)
        {
            buffer.buffer->applyGain (0, buffer.startSample, buffer.numSamples, juce::jmin (1.0f, 1.0f - pan));
            buffer.buffer->applyGain (1, buffer.startSample, buffer.numSamples, juce::jmin (1.0f, 1.0f + pan));
        }
    }

    {
        // The click stays full range. Only the clip is rolled off.
        juce::SpinLock::ScopedLockType lock (rolloffLock);

        if (rolloff.lowOn || rolloff.highOn)
        {
            juce::ScopedNoDenormals noDenormals;
            const int channels = juce::jmin (8, buffer.buffer->getNumChannels());

            for (int channel = 0; channel < channels; ++channel)
            {
                float* data = buffer.buffer->getWritePointer (channel, buffer.startSample);
                auto& state = rolloffState[(size_t) channel];

                for (int index = 0; index < buffer.numSamples; ++index)
                    data[index] = processRolloffSample (rolloff, state, data[index]);
            }
        }
    }

    EqSettings liveEq;
    {
        {
            juce::SpinLock::ScopedLockType lock (eqLock);
            liveEq = eqSettings;
        }

        if (eqReset.exchange (0) != 0)
            eqBands.reset();

        if (effectBus[0].load() == 0 && liveEq.active())
            eqBands.process (*buffer.buffer, buffer.startSample, buffer.numSamples, liveEq, metronomeRate);
    }

    if (driveReset.exchange (0) != 0)
        drive.reset();

    DriveSettings driveSettings;
    driveSettings.on = driveOn.load();
    driveSettings.drive = driveAmount.load();
    driveSettings.filter = driveFilter.load();
    driveSettings.mix = driveMix.load();
    driveSettings.mode = driveMode.load();
    driveSettings.wave = driveWave.load();

    {
        const juce::SpinLock::ScopedTryLockType hold (colorLock);

        if (hold.isLocked())
            colorNow = colorPending;
    }

    driveSettings.color = colorNow;

    if (effectBus[3].load() == 0 && driveSettings.active())
        drive.process (*buffer.buffer, buffer.startSample, buffer.numSamples, driveSettings);

    if (compReset.exchange (0) != 0)
        comp.reset();

    CompSettings compSettings;
    compSettings.on = compOn.load();
    compSettings.thresholdDb = compThreshold.load();
    compSettings.ratio = compRatio.load();
    compSettings.attackMs = compAttack.load();
    compSettings.releaseMs = compRelease.load();
    compSettings.makeupDb = compMakeup.load();
    compSettings.deEssOn = deEssOn.load();
    compSettings.deEssFreq = deEssFreq.load();
    compSettings.deEssThresholdDb = deEssThreshold.load();
    compSettings.deEssRangeDb = deEssRange.load();
    compSettings.deEssListen = deEssListen.load();
    if (effectBus[2].load() == 0)
    {
        grDb.store (comp.process (*buffer.buffer, buffer.startSample, buffer.numSamples, compSettings));
        deEssDb.store (comp.deEssReduction());
    }

    if (fxReset.exchange (0) != 0)
        fx.reset();

    FxSettings fxSettings;
    fxSettings.reverb.on = fxReverbOn.load();
    fxSettings.reverb.type = fxType.load();
    fxSettings.reverb.mix = fxReverbMix.load();
    fxSettings.reverb.a = fxReverbA.load();
    fxSettings.reverb.b = fxReverbB.load();
    fxSettings.delay.on = fxDelayOn.load();
    fxSettings.delay.mix = fxDelayMix.load();
    fxSettings.delay.a = fxDelayA.load();
    fxSettings.delay.b = fxDelayB.load();
    fxSettings.chorus.on = fxChorusOn.load();
    fxSettings.chorus.mix = fxChorusMix.load();
    fxSettings.chorus.a = fxChorusA.load();
    fxSettings.chorus.b = fxChorusB.load();
    fxSettings.delay.type = fxDelayType.load();
    fxSettings.chorus.type = fxChorusType.load();

    {
        juce::SpinLock::ScopedLockType guard (fxHarmonyLock);
        fxSettings.harmony = fxHarmony;
        fxSettings.reverb.takeMore (fxReverbMore);
        fxSettings.delay.takeMore (fxDelayMore);
        fxSettings.chorus.takeMore (fxChorusMore);
    }
    fxSettings.on = fxSettings.layered();

    if (effectBus[1].load() == 0 && fxSettings.active())
        fx.process (*buffer.buffer, buffer.startSample, buffer.numSamples, fxSettings, drumBpm.load());

    if (glitchReset.exchange (0) != 0)
        glitch.reset();

    GlitchSettings glitchSettings;
    glitchSettings.kind = glitchKind.load();
    glitchSettings.a = glitchA.load();
    glitchSettings.b = glitchB.load();
    glitchSettings.c = glitchC.load();
    glitchSettings.style = glitchStyle.load();
    glitchSettings.filter = glitchFilter.load();
    glitchSettings.tone = glitchTone.load();
    glitchSettings.mix = glitchMix.load();
    glitchSettings.steps = glitchSteps.load();
    glitchSettings.on = glitchOn.load();

    if (effectBus[4].load() == 0)
        glitch.process (*buffer.buffer, buffer.startSample, buffer.numSamples, glitchSettings, drumBpm.load());

    if (vocoderReset.exchange (0) != 0)
    {
        vocoder.reset();
        vocoderDroneGain = 1.0f;
    }

    // The input (mic, sequencer, or piano roll) and the carrier (synth or sampler keys) are
    // collected into their own buffers below, and the vocoder replaces both dry signals.
    const int vocoderInputRoute = vocoderOn.load() ? vocoderRoute.load() : 0;
    const bool vocoding = vocoderInputRoute == 1 || vocoderInputRoute == 3 || vocoderInputRoute == 4;
    const bool carrierSampler = vocoderSource.load() == 1;

    if (vocoding)
    {
        for (auto* bus : { &vocoderInput, &vocoderCarrierBus })
        {
            if (bus->getNumChannels() < 2 || bus->getNumSamples() < buffer.numSamples)
                bus->setSize (2, juce::jmax (buffer.numSamples, bus->getNumSamples()), false, false, true);

            bus->clear (0, buffer.numSamples);
        }
    }

    // The Filter tool: the playing clip, one instrument, or everything.
    XyFilterSettings xy;

    {
        juce::SpinLock::ScopedLockType guard (xyLock);
        xy = xySettings;
        xy.bpm = (double) drumBpm.load();
    }

    // Each Filter target's bus, in the order of its menu after Everything and Playing clip.
    static constexpr int xyBusFor[] = { -1, -1, 5, 3, 1, 4, 2, 6, 7 };
    const int xyBus = xyBusFor[juce::jlimit (0, 8, xy.target)];

    const bool holdVocoder = busActive[6].load() != 0
                          || effectBus[0].load() == 7 || effectBus[1].load() == 7 || effectBus[2].load() == 7
                          || effectBus[3].load() == 7 || effectBus[4].load() == 7
                          || xy.target == 8;

    if (holdVocoder)
    {
        if (routeBusC.getNumChannels() < 2 || routeBusC.getNumSamples() < buffer.numSamples)
            routeBusC.setSize (2, juce::jmax (buffer.numSamples, routeBusC.getNumSamples()), false, false, true);

        routeBusC.clear (0, buffer.numSamples);
    }

    if (limitReset.exchange (0) != 0)
        limit.reset();

    LimitSettings limitSettings;
    limitSettings.on = limitOn.load();
    limitSettings.thresholdDb = limitThreshold.load();
    limitSettings.releaseMs = limitRelease.load();
    limitSettings.ceilingDb = limitCeiling.load();
    limitSettings.gainDb = limitGain.load();
    if (effectBus[2].load() == 0)
        limitGr.store (limit.process (*buffer.buffer, buffer.startSample, buffer.numSamples, limitSettings));

    // A new target starts the filter from rest, so the old state does not ring into it.
    if (xy.target != xyLastTarget)
    {
        xyLastTarget = xy.target;
        xyFilter.reset();
    }

    if (xy.target == 1)
        xyFilter.process (*buffer.buffer, buffer.startSample, buffer.numSamples, xy);

    float clipPeak = 0.0f;
    const int clipChannels = buffer.buffer->getNumChannels();

    for (int channel = 0; channel < clipChannels; ++channel)
        clipPeak = juce::jmax (clipPeak, buffer.buffer->getMagnitude (channel, buffer.startSample, buffer.numSamples));

    outBlock.store (clipPeak);
    clipMeter.raise (*buffer.buffer, buffer.startSample, buffer.numSamples);
    taps.push (LiveTaps::clip, *buffer.buffer, buffer.startSample, buffer.numSamples);

    const auto busUsed = [this] (int bus)
    {
        for (int effect = 0; effect < 5; ++effect)
            if (effectBus[effect].load() == bus)
                return true;

        return false;
    };
    const auto stripChannelForBus = [] (int bus)
    {
        switch (bus)
        {
            case 5: return 0;
            case 3: return 1;
            case 1: return 2;
            case 4: return 3;
            case 2: return 4;
            case 6: return 5;
            case 7: return 6;
            default: return -1;
        }
    };
    const auto sideBus = [&] (int bus)
    {
        if (busUsed (bus))
            return true;

        const int channel = stripChannelForBus (bus);

        if (channel < 0)
            return false;

        return busActive[channel].load() != 0;
    };
    const auto prepareRoute = [this, &buffer] (juce::AudioBuffer<float>& bus)
    {
        if (bus.getNumChannels() < 2 || bus.getNumSamples() < buffer.numSamples)
            bus.setSize (2, juce::jmax (buffer.numSamples, bus.getNumSamples()), false, false, true);

        bus.clear (0, buffer.numSamples);
    };
    const auto addRoute = [this, &buffer] (const juce::AudioBuffer<float>& bus)
    {
        const int count = juce::jmin (2, buffer.buffer->getNumChannels());

        for (int channel = 0; channel < count; ++channel)
            buffer.buffer->addFrom (channel, buffer.startSample, bus, channel, 0, buffer.numSamples);
    };
    const auto shapeBus = [&] (juce::AudioBuffer<float>& bus, int busId)
    {
        const int count = buffer.numSamples;

        for (int slot = 0; slot < 3; ++slot)
            for (int effect = 0; effect < 5; ++effect)
            {
                if (effectBus[effect].load() != busId || effectSlot[effect].load() != slot)
                    continue;

                if (effect == 0 && liveEq.active())
                    eqBands.process (bus, 0, count, liveEq, metronomeRate);
                else if (effect == 1 && fxSettings.active())
                    fx.process (bus, 0, count, fxSettings, drumBpm.load());
                else if (effect == 2)
                {
                    grDb.store (comp.process (bus, 0, count, compSettings));
                    limitGr.store (limit.process (bus, 0, count, limitSettings));
                }
                else if (effect == 3 && driveSettings.active())
                    drive.process (bus, 0, count, driveSettings);
                else if (effect == 4)
                    glitch.process (bus, 0, count, glitchSettings, drumBpm.load());
            }
    };

    // Every channel renders into its own bus so its meter reads left and right after its effects.
    // The rack and strip only run when that channel has an effect.
    const auto finishRoute = [&] (juce::AudioBuffer<float>& bus, int busId, int strip, ChannelMeter& meter)
    {
        if (sideBus (busId))
        {
            shapeBus (bus, busId);
            applyStrip (bus, strip, buffer.numSamples);
        }

        if (busId == xyBus)
            xyFilter.process (bus, 0, buffer.numSamples, xy);

        meter.raise (bus, 0, buffer.numSamples);
        taps.push (busId, bus, 0, buffer.numSamples);
        addRoute (bus);
    };

    if (auto* rack = drumMix.load())
    {
        juce::AudioBuffer<float>* sequenceSink = &vocoderInput;

        if (vocoderInputRoute != 4)
        {
            prepareRoute (routeBus);
            sequenceSink = &routeBus;
        }

        prepareRoute (routeBusB);
        rack->mix (*buffer.buffer, buffer.startSample, buffer.numSamples, metronomeRate, drumBpm.load(), sequenceSink, &routeBusB);

        if (sequenceSink == &routeBus)
            finishRoute (routeBus, 3, 1, seqMeter);
        else
        {
            seqMeter.raise (vocoderInput, 0, buffer.numSamples);
            taps.push (LiveTaps::sequencer, vocoderInput, 0, buffer.numSamples);
        }

        finishRoute (routeBusB, 5, 0, drumMeter);
    }

    juce::AudioBuffer<float>* synthSink = &routeBus;
    juce::AudioBuffer<float>* pianoSink = &routeBusB;

    if (vocoding && ! carrierSampler)
        synthSink = &vocoderCarrierBus;
    else
        prepareRoute (routeBus);

    if (vocoderInputRoute == 3)
        pianoSink = &vocoderInput;
    else
        prepareRoute (routeBusB);

    // The roll's notes on the Sampler stay on the roll's own channel (the Piano roll fader
    // and its own effects), so Dynamics and the rest can work on the roll apart from the keys.
    if (auto* synth = keyMix.load())
        synth->mix (*buffer.buffer, buffer.startSample, buffer.numSamples, metronomeRate, drumBpm.load(),
                    true, synthSink, pianoSink, nullptr);

    if (synthSink == &routeBus)
        finishRoute (routeBus, 1, 2, synthMeter);
    else
    {
        synthMeter.raise (vocoderCarrierBus, 0, buffer.numSamples);
        taps.push (LiveTaps::synth, vocoderCarrierBus, 0, buffer.numSamples);
    }

    if (pianoSink == &routeBusB)
        finishRoute (routeBusB, 4, 3, rollMeter);
    else
    {
        rollMeter.raise (vocoderInput, 0, buffer.numSamples);
        taps.push (LiveTaps::roll, vocoderInput, 0, buffer.numSamples);
    }

    if (auto* piano = samplerMix.load())
    {
        if (vocoding && carrierSampler)
        {
            piano->mix (vocoderCarrierBus, 0, buffer.numSamples, metronomeRate, drumBpm.load());

            samplerMeter.raise (vocoderCarrierBus, 0, buffer.numSamples);
            taps.push (LiveTaps::sampler, vocoderCarrierBus, 0, buffer.numSamples);
        }
        else
        {
            prepareRoute (routeBus);
            piano->mix (routeBus, 0, buffer.numSamples, metronomeRate, drumBpm.load());
            finishRoute (routeBus, 2, 4, samplerMeter);
        }
    }

    // Auto-Tune: the microphone, tuned to the key. With the vocoder on Mic, the
    // vocoder hears the tuned voice. Otherwise the tuned voice is heard here, and
    // a mic take prints it.
    bool micMonitored = false;
    const float* micHeard[2] {};
    int micHeardCount = 0;

    if (autoTuneActive.load() && vocoderCaptured > 0)
    {
        AutoTuneSettings tune;
        MidiFxSettings scale;

        {
            juce::SpinLock::ScopedLockType guard (autoTuneLock);
            tune = autoTuneSettings;
            scale = autoTuneScale;
        }

        const int count = juce::jmin (vocoderCaptured, autoTuneOut.getNumSamples(), buffer.numSamples);
        autoTuneEngine.process (vocoderCapture.getReadPointer (0), vocoderCapture.getReadPointer (1),
                                autoTuneOut.getWritePointer (0), autoTuneOut.getWritePointer (1), count, tune, scale);

        if (vocoderInputRoute == 1)
        {
            for (int channel = 0; channel < 2; ++channel)
                vocoderCapture.copyFrom (channel, 0, autoTuneOut, channel, 0, count);
        }
        else
        {
            const int channels = juce::jmin (2, buffer.buffer->getNumChannels());

            for (int channel = 0; channel < channels; ++channel)
                buffer.buffer->addFrom (channel, buffer.startSample, autoTuneOut, channel, 0, count);

            autoTunePrintCount = count;
            micMonitored = true;
            micHeard[0] = autoTuneOut.getReadPointer (0);
            micHeard[1] = autoTuneOut.getReadPointer (1);
            micHeardCount = count;
        }
    }

    // The vocoder is added before the resample tap, at the same level a mic take prints.
    if (vocoding)
    {
        const int num = buffer.numSamples;
        const bool fromMic = vocoderInputRoute == 1;

        if (fromMic)
        {
            const int count = juce::jmin (num, vocoderCaptured);

            for (int channel = 0; channel < 2 && count > 0; ++channel)
                vocoderInput.copyFrom (channel, 0, vocoderCapture, channel, 0, count);
        }

        if (vocoderWet.getNumChannels() < 2 || vocoderWet.getNumSamples() < num)
            vocoderWet.setSize (2, juce::jmax (num, vocoderWet.getNumSamples()), false, false, true);

        if (vocoderDrone.getNumSamples() < num)
            vocoderDrone.setSize (1, juce::jmax (num, vocoderDrone.getNumSamples()), false, false, true);

        float* wet = vocoderWet.getWritePointer (0);
        float* carrier = vocoderWet.getWritePointer (1);
        const float* carrierL = vocoderCarrierBus.getReadPointer (0);
        const float* carrierR = vocoderCarrierBus.getReadPointer (1);

        for (int index = 0; index < num; ++index)
            carrier[index] = 0.5f * (carrierL[index] + carrierR[index]);

        // With no synth key sounding, the synth oscillators hold C4 so the vocoder is heard at once.
        if (! carrierSampler)
        {
            auto* synth = keyMix.load();
            juce::uint64 held[2] {};
            float drone = 0.0f;

            if (synth != nullptr)
            {
                synth->copyHeld (held);
                drone = 0.35f * synth->getLevel();
            }

            const bool playing = held[0] != 0 || held[1] != 0
                              || juce::FloatVectorOperations::findMaximum (carrier, num) > 0.0005f
                              || -juce::FloatVectorOperations::findMinimum (carrier, num) > 0.0005f;
            const float target = playing || synth == nullptr ? 0.0f : 1.0f;

            if (synth != nullptr && (target > 0.0f || vocoderDroneGain > 0.0001f))
            {
                float* tone = vocoderDrone.getWritePointer (0);
                synth->fillCarrier (tone, num, metronomeRate);
                const float glide = (float) (1.0 - std::exp (-1.0 / (0.04 * metronomeRate)));

                for (int index = 0; index < num; ++index)
                {
                    vocoderDroneGain += (target - vocoderDroneGain) * glide;
                    carrier[index] += tone[index] * drone * vocoderDroneGain;
                }
            }
        }

        vocoder.process (vocoderInput.getReadPointer (0), vocoderInput.getReadPointer (1), carrier, wet, num,
                         vocoderSharp.load(), vocoderSustain.load(), vocoderFill.load(), vocoderFormant.load());

        const float amount = juce::jlimit (0.0f, 1.0f, vocoderMix.load()) * juce::jlimit (0.0f, 1.0f, vocoderBus.load());
        const float dryGain = fromMic ? 0.0f : 1.0f - amount;
        auto& destination = holdVocoder ? routeBusC : *buffer.buffer;
        const int destStart = holdVocoder ? 0 : buffer.startSample;
        const int channels = juce::jmin (2, destination.getNumChannels());
        float vocoderNow = 0.0f;
        float sidePeak[2] {};

        for (int channel = 0; channel < channels; ++channel)
        {
            float* out = destination.getWritePointer (channel, destStart);
            const float* dry = vocoderInput.getReadPointer (channel);

            for (int index = 0; index < num; ++index)
            {
                const float voiced = wet[index] * amount;
                const float sent = voiced + dry[index] * dryGain;
                out[index] += sent;
                vocoderNow = juce::jmax (vocoderNow, std::abs (voiced));
                sidePeak[channel & 1] = juce::jmax (sidePeak[channel & 1], std::abs (sent));
            }
        }

        // The vocoded sound is mono, so the sides only differ when a stereo dry input is mixed in.
        vocoderMeter.raise (&sidePeak[0], channels > 1 ? &sidePeak[1] : &sidePeak[0], 1);

        if (fromMic)
        {
            const int count = juce::jmin (num, vocoderCaptured, vocoderCapture.getNumSamples());

            for (int channel = 0; channel < 2; ++channel)
            {
                float* print = vocoderCapture.getWritePointer (channel);

                for (int index = 0; index < count; ++index)
                    print[index] = wet[index] * amount;
            }

            vocoderPrintCount = count;
        }

        vocoderBlock.store (vocoderNow);
    }
    else
        vocoderBlock.store (0.0f);

    if (holdVocoder)
    {
        shapeBus (routeBusC, 7);
        applyStrip (routeBusC, 6, buffer.numSamples);

        if (xyBus == 7)
            xyFilter.process (routeBusC, 0, buffer.numSamples, xy);

        taps.push (LiveTaps::vocoder, routeBusC, 0, buffer.numSamples);
        addRoute (routeBusC);
    }

    // The Looper records what is playing up to here: the clip, the instruments,
    // and the vocoder. Its own sound, the beat, and the metronome stay out.
    if (vocoding && vocoderInputRoute == 1 && vocoderPrintCount > 0)
    {
        micMonitored = true;
        micHeard[0] = vocoderCapture.getReadPointer (0);
        micHeard[1] = vocoderCapture.getReadPointer (1);
        micHeardCount = vocoderPrintCount;
    }
    else if (! micMonitored && vocoderCaptured > 0)
    {
        micHeard[0] = vocoderCapture.getReadPointer (0);
        micHeard[1] = vocoderCapture.getReadPointer (1);
        micHeardCount = vocoderCaptured;
    }

    {
        const int num = buffer.numSamples;

        if (looperInput.getNumChannels() < 2 || looperInput.getNumSamples() < num)
            looperInput.setSize (2, num, false, false, true);

        const int available = buffer.buffer->getNumChannels();

        for (int channel = 0; channel < 2; ++channel)
        {
            if (available > 0)
                looperInput.copyFrom (channel, 0, *buffer.buffer, juce::jmin (channel, available - 1), buffer.startSample, num);
            else
                looperInput.clear (channel, 0, num);
        }

        // "Both" already hears a tuned or vocoded mic in the mix, so it is not added twice.
        const int source = looperEngine.getSource();
        const float* const* mic = micHeardCount > 0 && (source == 1 || ! micMonitored) ? micHeard : nullptr;
        prepareRoute (routeBus);
        mixBeat (routeBus, 0, num);
        looperEngine.process (looperInput, mic, micHeardCount, routeBus, num);
        finishRoute (routeBus, 6, 5, beatMeter);
    }

    if (xy.target == 0)
        xyFilter.process (*buffer.buffer, buffer.startSample, buffer.numSamples, xy);

    // Resample hears the mix before the metronome and before the master. The master
    // turns the new clip down again when it plays, so a take that already had it was
    // quieter than what was heard by the master level a second time.
    if (auto* tap = resampleSink.load())
    {
        if (tap->active.load() && ! tap->paused.load() && resampleScratch.getNumSamples() > 0)
        {
            const int available = buffer.buffer->getNumChannels();
            int done = 0;

            while (done < buffer.numSamples)
            {
                const int count = juce::jmin (resampleScratch.getNumSamples(), buffer.numSamples - done);

                for (int channel = 0; channel < 2; ++channel)
                {
                    if (channel < available)
                        resampleScratch.copyFrom (channel, 0, *buffer.buffer, channel,
                                                  buffer.startSample + done, count);
                    else
                        resampleScratch.clear (channel, 0, count);
                }

                const float* pointers[2] = { resampleScratch.getReadPointer (0),
                                             resampleScratch.getReadPointer (1) };
                tap->push (pointers, 2, count);
                done += count;
            }
        }
    }

    const float master = juce::jlimit (0.0f, mixerMaxGain, masterGain.load());

    if (std::abs (master - 1.0f) >= 0.0005f)
        buffer.buffer->applyGain (buffer.startSample, buffer.numSamples, master);

    // The Master device, after the fader, and what it measures. The meters below hear it.
    this->master.process (*buffer.buffer, buffer.startSample, buffer.numSamples, drumBpm.load());

    float heardPeak = 0.0f;
    const int channels = buffer.buffer->getNumChannels();

    for (int channel = 0; channel < channels; ++channel)
        heardPeak = juce::jmax (heardPeak, buffer.buffer->getMagnitude (channel, buffer.startSample, buffer.numSamples));

    pushPeak (heardPeak);
    masterMeter.raise (*buffer.buffer, buffer.startSample, buffer.numSamples);
    taps.push (LiveTaps::output, *buffer.buffer, buffer.startSample, buffer.numSamples);

    // The click goes in last, at the output level, so the meters, the spectrum, the tuner, and
    // every recording and resample never hear it.
    if (clickScratch.getNumChannels() >= 2 && clickScratch.getNumSamples() >= buffer.numSamples)
    {
        clickScratch.clear (0, buffer.numSamples);
        mixMetronome (clickScratch, 0, buffer.numSamples);
        const int clickChannels = juce::jmin (2, buffer.buffer->getNumChannels());

        for (int channel = 0; channel < clickChannels; ++channel)
            buffer.buffer->addFrom (channel, buffer.startSample, clickScratch, channel, 0, buffer.numSamples, master);
    }
    else
    {
        mixMetronome (*buffer.buffer, buffer.startSample, buffer.numSamples);
    }

    // The shared beat clock moves on by this block, so the next block's parts read where it is.
    TempoClock::advance (buffer.numSamples, metronomeRate, drumBpm.load());
}

MainComponent::LevelMeter::LevelMeter()
{
    startTimerHz (30);
}

void MainComponent::LevelMeter::setTap (OutputLevel* next)
{
    tap = next;
}

void MainComponent::LevelMeter::timerCallback()
{
    float blockLevel = 0.0f;
    bool hit = false;

    if (tap != nullptr)
    {
        blockLevel = tap->consumePeak();
        hit = tap->consumeClip();
    }

    shown = juce::jmax (blockLevel, shown * 0.80f);

    if (shown < 0.001f)
        shown = 0.0f;

    if (hit)
        clipHold = 36;
    else if (clipHold > 0)
        --clipHold;

    // The number is the same peak the bar is showing. It used to average the
    // quieter blocks, so a clip could still be red while the text sat near -24.
    // Above 0 dBFS is over full scale. The text holds that peak while the top
    // lamp is red, then stays readable for about two seconds after the sound stops.
    constexpr float gate = 0.001f;
    constexpr int holdFrames = 60;
    const float peakLinear = juce::jmax (blockLevel, shown);
    float db = peakLinear > 1.0e-6f ? 20.0f * std::log10 (peakLinear) : -96.0f;

    if (peakLinear >= 0.999f && db < 0.05f)
        db = 0.0f;

    if (hit || peakLinear >= 0.999f)
    {
        clipPeakDb = juce::jmax (clipPeakDb, db);
        db = clipPeakDb;
    }
    else if (clipHold > 0)
    {
        db = juce::jmax (db, clipPeakDb);
    }
    else
    {
        clipPeakDb = -96.0f;
    }

    if (peakLinear >= gate || clipHold > 0)
    {
        numberDb = db;
        numberHold = holdFrames;
    }
    else if (numberHold > 0)
    {
        --numberHold;
    }

    if (numberHold <= 0 && clipHold <= 0)
        readout = "-inf dBFS";
    else
    {
        const float shownDb = juce::jlimit (-96.0f, 24.0f, numberDb);
        const juce::String digits = juce::String (std::abs (shownDb), 1);
        readout = (shownDb > 0.05f ? "+" + digits : juce::String (shownDb, 1)) + " dBFS";
    }

    repaint();
}

void MainComponent::LevelMeter::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds();

    // Taller than it is wide: the meter stands on the right of the list.
    // The bar is locked to the left of the dBFS readout. 0 is at the top.
    if (bounds.getHeight() > bounds.getWidth() && bounds.getWidth() >= 48 && bounds.getHeight() >= 80)
    {
        const auto font = juce::Font (juce::FontOptions (12.5f));
        const auto scaleFont = juce::Font (juce::FontOptions (11.0f));
        juce::String number = readout;

        if (readout.endsWith (" dBFS"))
            number = readout.dropLastCharacters (5);

        const int textW = juce::jmax (juce::GlyphArrangement::getStringWidthInt (font, "-00.0"),
                                       juce::GlyphArrangement::getStringWidthInt (scaleFont, "dBFS"))
                        + 8;
        auto textCol = bounds.removeFromRight (juce::jmin (textW, juce::jmax (0, bounds.getWidth())));
        auto textBlock = textCol.withSizeKeepingCentre (textCol.getWidth(), 32);

        g.setColour (clipHold > 0 ? juce::Colour (0xffff4d3a) : juce::Colour (0xffe7e9ea));
        g.setFont (font);
        g.drawText (number, textBlock.removeFromTop (16).toFloat(), juce::Justification::centred, false);
        g.setFont (scaleFont);
        g.drawText ("dBFS", textBlock.toFloat(), juce::Justification::centred, false);

        if (bounds.getWidth() > 0)
            bounds.removeFromRight (juce::jmin (8, bounds.getWidth()));

        constexpr float floorDb = -48.0f;
        auto column = bounds.reduced (2, 6);
        const auto bar = column.getWidth() > 16
                             ? column.withSizeKeepingCentre (16, column.getHeight())
                             : column;

        if (bar.getHeight() < 24)
            return;

        int count = 48;
        float gap = 1.5f;
        float cellH = ((float) bar.getHeight() - gap * (float) (count - 1)) / (float) count;

        if (cellH < 3.0f)
        {
            count = 24;
            cellH = ((float) bar.getHeight() - gap * (float) (count - 1)) / (float) count;
        }

        if (cellH < 1.0f)
            return;

        const float db = shown <= 1.0e-6f ? floorDb : juce::jmax (floorDb, 20.0f * std::log10 (shown));
        const float norm = juce::jlimit (0.0f, 1.0f, (db - floorDb) / -floorDb);
        const int lit = juce::jlimit (0, count, (int) std::floor (norm * (float) count + 1.0e-3f));
        const bool full = shown >= 0.999f || clipHold > 0;

        for (int index = 0; index < count; ++index)
        {
            const float segDb = floorDb + ((float) index + 0.5f) / (float) count * -floorDb;
            const int zone = segDb >= -1.5f ? 2 : (segDb >= -12.0f ? 1 : 0);
            const bool on = index < lit || (full && index == count - 1);
            juce::Colour colour;

            if (zone == 2)
                colour = on ? juce::Colour (0xffff4d3a) : juce::Colour (0xff3a1816);
            else if (zone == 1)
                colour = on ? juce::Colour (0xffe6c14a) : juce::Colour (0xff2c2612);
            else
                colour = on ? juce::Colour (0xff3cce6e) : juce::Colour (0xff14261a);

            const float y = (float) bar.getBottom() - (float) (index + 1) * cellH - (float) index * gap;
            g.setColour (colour);
            g.fillRect (juce::Rectangle<float> ((float) bar.getX(), y, (float) bar.getWidth(), cellH));
        }

        return;
    }

    if (bounds.getWidth() < 80 || bounds.getHeight() < 24)
        return;

    const auto font = juce::Font (juce::FontOptions (12.5f));
    const int textW = juce::jmax (juce::GlyphArrangement::getStringWidthInt (font, "-00.0 dBFS"),
                                   juce::GlyphArrangement::getStringWidthInt (font, "-inf dBFS"))
                    + 10;
    auto textArea = bounds.removeFromRight (juce::jmin (textW, juce::jmax (0, bounds.getWidth())));

    if (bounds.getWidth() > 0)
        bounds.removeFromRight (juce::jmin (12, bounds.getWidth()));

    g.setColour (clipHold > 0 ? juce::Colour (0xffff4d3a) : juce::Colour (0xffe7e9ea));
    g.setFont (font);
    g.drawText (readout, textArea.toFloat().withTrimmedRight (2.0f), juce::Justification::centred, false);

    auto bar = bounds;

    if (bar.getHeight() > 16)
        bar = bar.withSizeKeepingCentre (bar.getWidth(), 16);

    constexpr float floorDb = -48.0f;

    int count = 48;
    float gap = 1.5f;
    float cellW = ((float) bar.getWidth() - gap * (float) (count - 1)) / (float) count;

    if (cellW < 3.0f)
    {
        count = 24;
        cellW = ((float) bar.getWidth() - gap * (float) (count - 1)) / (float) count;
    }

    if (cellW < 1.0f)
        return;

    const float db = shown <= 1.0e-6f ? floorDb : juce::jmax (floorDb, 20.0f * std::log10 (shown));
    const float norm = juce::jlimit (0.0f, 1.0f, (db - floorDb) / -floorDb);
    const int lit = juce::jlimit (0, count, (int) std::floor (norm * (float) count + 1.0e-3f));
    const bool full = shown >= 0.999f || clipHold > 0;

    for (int index = 0; index < count; ++index)
    {
        const float segDb = floorDb + ((float) index + 0.5f) / (float) count * -floorDb;
        const int zone = segDb >= -1.5f ? 2 : (segDb >= -12.0f ? 1 : 0);
        const bool on = index < lit || (full && index == count - 1);
        juce::Colour colour;

        if (zone == 2)
            colour = on ? juce::Colour (0xffff4d3a) : juce::Colour (0xff3a1816);
        else if (zone == 1)
            colour = on ? juce::Colour (0xffe6c14a) : juce::Colour (0xff2c2612);
        else
            colour = on ? juce::Colour (0xff3cce6e) : juce::Colour (0xff14261a);

        g.setColour (colour);
        g.fillRect (juce::Rectangle<float> ((float) bar.getX() + (float) index * (cellW + gap),
                                            (float) bar.getY(), cellW, (float) bar.getHeight()));
    }
}

void MainComponent::WorkBar::setWork (double nextFraction, juce::Colour nextColour)
{
    fraction = nextFraction;
    colour = nextColour;

    const bool spin = fraction < 0.0 || fraction > 1.0;

    if (spin)
    {
        if (! isTimerRunning())
            startTimerHz (30);
    }
    else if (isTimerRunning())
    {
        stopTimer();
    }

    repaint();
}

void MainComponent::WorkBar::visibilityChanged()
{
    if (! isVisible())
        stopTimer();
}

void MainComponent::WorkBar::timerCallback()
{
    phase += 0.02f;

    if (phase >= 1.0f)
        phase -= 1.0f;

    repaint();
}

void MainComponent::WorkBar::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    if (bounds.isEmpty())
        return;

    const float radius = bounds.getHeight() * 0.5f;
    juce::Path track;
    track.addRoundedRectangle (bounds, radius);

    g.setColour (juce::Colour (0xff2e3438));
    g.fillPath (track);

    const bool known = fraction >= 0.0 && fraction <= 1.0;
    auto fill = bounds;

    if (known)
    {
        if (fraction <= 0.0)
            return;

        fill.setWidth (juce::jmax (radius * 2.0f, bounds.getWidth() * (float) fraction));
    }
    else
    {
        const float block = juce::jmin (bounds.getWidth() * 0.42f, juce::jmax (28.0f, bounds.getWidth() * 0.22f));
        const float travel = bounds.getWidth() + block;
        fill.setX (bounds.getX() + phase * travel - block);
        fill.setWidth (block);
    }

    g.saveState();
    g.reduceClipRegion (track);
    g.setColour (colour);
    g.fillRoundedRectangle (fill, radius);
    g.restoreState();
}
