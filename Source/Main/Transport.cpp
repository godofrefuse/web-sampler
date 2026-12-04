#include "MainShared.h"

// MainComponent: Play, stop, count-in, recording from inputs, the playhead, and the main timer.

void MainComponent::beginCountIn (int owner, std::function<void()> start)
{
    // Rec again while counting in stops the count-in.
    if (countInOwner >= 0)
    {
        const bool same = countInOwner == owner;
        outputLevel.cancelCountIn();
        countInOwner = -1;
        countInStart = nullptr;
        countInShown = -1;
        setStatus ("Count-in stopped.");

        if (same)
            return;
    }

    if (! countInEnabled)
    {
        start();
        return;
    }

    countInOwner = owner;
    countInStart = std::move (start);
    countInShown = -1;
    outputLevel.startCountIn();
    setStatus ("Count-in: one bar, then recording starts.");
}

void MainComponent::watchCountIn()
{
    // The click while recording needs to know whether anything records.
    const auto looperState = outputLevel.looper().state();
    outputLevel.setRecordingActive (keyboard.isRollRecording() || drumRack.isRecording()
                                    || looperState == LooperEngine::State::recording || looperState == LooperEngine::State::waiting);

    if (countInOwner < 0)
        return;

    if (outputLevel.takeCountInDone())
    {
        auto start = std::move (countInStart);
        countInStart = nullptr;
        countInOwner = -1;
        countInShown = -1;

        if (start)
            start();

        return;
    }

    const int left = outputLevel.countInBeatsLeft();

    if (outputLevel.countingIn() && left > 0 && left != countInShown)
    {
        countInShown = left;
        setStatus ("Count-in: " + juce::String (left) + "...");
    }
}

void MainComponent::setMetronomeOn (bool on)
{
    // A click turned on or off by hand stays that way when the roll's Rec stops.
    metronomeFromRollRecord = false;
    metronomeKnob.setOn (on);
    outputLevel.setMetronome (on, metronomeBpm);
    storeFlag ("metronomeOn", on);
    setStatus (on ? "Metronome at " + tempoLabel (metronomeBpm) + "."
                  : "Metronome off.");
}

void MainComponent::setMetronomeLevel (float level, bool store)
{
    metronomeLevel = juce::jlimit (0.0f, 1.0f, level);
    metronomeKnob.setLevel (metronomeLevel);
    outputLevel.setMetronomeLevel (metronomeLevel);

    if (store)
        storeUnitProperty ("metronomeLevel", metronomeLevel);

    setStatus ("Metronome level " + juce::String (juce::roundToInt (metronomeLevel * 100.0f)) + "%.");
}

void MainComponent::setTapEnabled (bool on)
{
    tapEnabled = on;
    tapTimes.clear();
    tapButton.setToggleState (on, juce::dontSendNotification);

    if (! on)
        setStatus ("Tap tempo off.");
}

void MainComponent::tapTempo()
{
    const double now = juce::Time::getMillisecondCounterHiRes();

    // Key repeat arrives much faster than a musical tap.
    if (! tapTimes.empty() && now - tapTimes.back() < 150.0)
        return;

    if (! tapTimes.empty() && now - tapTimes.back() > 2000.0)
        tapTimes.clear();

    tapTimes.push_back (now);

    while (tapTimes.size() > 6)
        tapTimes.erase (tapTimes.begin());

    if (tapTimes.size() < 2)
    {
        setStatus ("Tap again to set the tempo.");
        return;
    }

    double sum = 0.0;
    int gaps = 0;

    for (size_t i = 1; i < tapTimes.size(); ++i)
    {
        sum += tapTimes[i] - tapTimes[i - 1];
        ++gaps;
    }

    if (gaps < 1 || sum <= 0.0)
        return;

    const double bpm = clampTempo (60000.0 / (sum / (double) gaps));
    tempoBox.setText (tempoLabel (bpm), juce::dontSendNotification);
    applyMetronomeBpm();
    setStatus ("Tempo " + tempoLabel (bpm) + ".");
}

void MainComponent::stopClicked()
{
    // Stop always silences the pads, so a long loop on a pad can be stopped.
    padLooping = false;
    drumRack.stopAllPads();

    if (waveBeat && outputLevel.isBeatPlaying())
        toggleBeat();

    const bool hadInput = inputRecording;
    const bool hadArrangeRecord = arrangeRecording;
    const bool hadArrangePlay = outputLevel.isArrangePlaying();

    if (hadArrangeRecord || hadArrangePlay)
        stopArrange();

    if (inputRecording)
        finishInputRecording();

    juce::String captureId;

    for (const auto& clip : clips)
    {
        if (clip.status == "capturing" && ! clip.id.startsWith ("in-"))
        {
            captureId = clip.id;
            break;
        }
    }

    if (captureId.isNotEmpty())
        stopCapture (captureId);

    const bool hadPlayback = playingRow >= 0 || pausedPlayback;

    if (hadPlayback)
        stopPreview();

    if (hadArrangeRecord)
        return;

    if (! hadInput && captureId.isEmpty() && ! hadPlayback && ! hadArrangePlay)
        setStatus ("Nothing to stop");
    else if (! hadInput)
        setStatus ("Stopped");
}

void MainComponent::pauseClicked()
{
    if (! inputRecording && ! recording && transportOnPad (1))
        return;

    if (inputRecording)
    {
        inputPaused = ! inputPaused;
        inputTap.paused = inputPaused;
        setStatus (inputPaused ? "Recording paused." : "Recording.");
        updatePreviewButton();
        refresh();
        return;
    }

    if (recording)
    {
        setStatus ("Pause holds a microphone take. Press Stop to finish the page recording.");
        return;
    }

    const bool lineMoving = playingRow >= 0 && playingRow < (int) clips.size()
                         && (transport.isPlaying() || playheadClock || playheadDraining);

    if (lineMoving && ! pausedPlayback)
    {
        const int row = playingRow;
        const auto& clip = clips[(size_t) row];
        const double region = playingRegionSeconds (clip);

        if (playheadShown < 0.0)
            playheadShown = juce::jlimit (0.0, region, transport.getCurrentPosition() - outputLatencySeconds());
        else if (region > 0.0)
            playheadShown = juce::jlimit (0.0, region, playheadShown);

        pausedPlayback = true;
        playheadClock = false;
        playheadDraining = false;
        playheadWrapping = false;

        if (transport.isPlaying())
            transport.stop();

        if (! inputRecording && ! arrangeRecording)
            stopTimer();

        if (playheadShown >= 0.0)
            showPlayhead (clip, playheadShown);

        setStatus ("Paused");
        updatePreviewButton();
        refresh();

        if (pausedPlayback && playingRow == row && playheadShown >= 0.0)
            showPlayhead (clips[(size_t) row], playheadShown);

        return;
    }

    if (pausedPlayback && readerSource != nullptr)
    {
        pausedPlayback = false;
        transport.start();
        startTimerHz (60);
        const int row = playingRow;
        const auto name = row >= 0 && row < (int) clips.size() ? clips[(size_t) row].name : juce::String();
        setStatus (name.isNotEmpty() ? "Playing: " + name : "Playing");
        updatePreviewButton();
        refresh();
        return;
    }

    setStatus ("Nothing is playing");
}

void MainComponent::skipBackClicked()
{
    if (transportOnPad (3))
        return;

    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size())
    {
        setStatus (clips.empty() ? "No clips to preview" : "Select a clip to preview");
        return;
    }

    const auto& clip = clips[(size_t) row];

    if (clip.audio == nullptr || clip.sampleRate <= 0.0)
    {
        setStatus ("That clip is not ready to preview yet");
        return;
    }

    const bool sameSource = playingRow == row && readerSource != nullptr && playingLength > 0;

    if (! sameSource)
    {
        previewRow (row);
        return;
    }

    // Faded across while playing, like a click on the wave.
    if (transport.isPlaying())
        outputLevel.requestSeek (0.0);
    else
        transport.setPosition (0.0);

    pausedPlayback = false;
    playheadDraining = false;
    playheadWrapping = false;
    playheadShown = 0.0;
    playheadFrom = 0.0;
    playheadReported = 0.0;
    playheadSpeed = playingPitchRatio > 0.0 ? playingPitchRatio : 1.0;
    playheadFromMs = juce::Time::getMillisecondCounterHiRes();
    playheadUiMs = playheadFromMs;
    playheadClock = true;

    if (! transport.isPlaying())
        transport.start();

    if (! isTimerRunning())
        startTimerHz (60);

    setStatus ("Playing: " + clip.name + (clip.loop ? " (loop)" : ""));
    updatePreviewButton();
    refresh();
    showPlayhead (clips[(size_t) row], 0.0, true);
}

void MainComponent::playClicked()
{
    if (transportOnPad (0))
        return;

    const int row = activeRow();

    if (pausedPlayback && row == playingRow && readerSource != nullptr)
    {
        pausedPlayback = false;
        transport.start();
        startTimerHz (60);
        const auto name = row >= 0 && row < (int) clips.size() ? clips[(size_t) row].name : juce::String();
        setStatus (name.isNotEmpty() ? "Playing: " + name : "Playing");
        updatePreviewButton();
        refresh();
        return;
    }

    previewRow (row);
}

juce::String MainComponent::closeInputDevice()
{
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup (setup);

    if (setup.inputDeviceName.isEmpty() && ! setup.useDefaultInputChannels && setup.inputChannels.isZero())
        return {};

    const bool keepOutputs = asioActive();
    const auto outputName = setup.outputDeviceName;
    const auto outputChannels = setup.outputChannels;
    const bool defaultOutputs = setup.useDefaultOutputChannels;

    setup.inputDeviceName.clear();
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();

    if (keepOutputs)
    {
        setup.outputDeviceName = outputName;
        setup.outputChannels = outputChannels;
        setup.useDefaultOutputChannels = defaultOutputs;
    }
    else
    {
        setup.useDefaultOutputChannels = true;
        setup.outputChannels.clear();
    }

    return deviceManager.setAudioDeviceSetup (setup, true);
}

void MainComponent::cancelInputTake()
{
    filterPanel.setRecording (false);

    if (! inputRecording && ! inputTapAdded && ! desktopCapture)
        return;

    inputFinishing = true;
    stopResampleTap();
    inputTap.active = false;
    inputTap.paused = false;
    stopDesktopCapture();

    if (inputTapAdded)
    {
        deviceManager.removeAudioCallback (&inputTap);
        inputTapAdded = false;
    }

    inputRecording = false;
    setVolumeTarget (false);
    inputPaused = false;
    inputTakeId.clear();
    inputSamples = 0;
    inputFinishing = false;
    closeInputDevice();
    keepVocoderInput();
    updateRecordIcon();

    if (playingRow < 0 && ! pausedPlayback && ! arrangeRecording)
        stopTimer();
}

bool MainComponent::takeInputFrames (int start, int num)
{
    if (num <= 0 || inputTakeId.isEmpty())
        return false;

    const int index = indexOf (inputTakeId);

    if (index < 0)
        return false;

    const double limitSeconds = clipLengthLimit > 0.0 ? clipLengthLimit : 30.0 * 60.0;
    const int cap = juce::jmax (1, (int) std::llround (inputRate * limitSeconds));

    if (inputSamples >= cap)
        return true;

    if (inputSamples + num > cap)
        num = cap - inputSamples;

    auto& clip = clips[(size_t) index];
    const int ch = juce::jlimit (1, 2, inputChannels);

    if (clip.audio == nullptr)
        clip.audio = std::make_shared<juce::AudioBuffer<float>> (ch, 0);

    if (clip.audio->getNumChannels() != ch)
        clip.audio->setSize (ch, clip.audio->getNumSamples(), true, false, true);

    const int have = inputSamples;
    const int need = have + num;

    // Doubles as it grows, up to the length limit, so a long take is copied a handful of
    // times instead of once a second. Finishing the take trims it to what was recorded.
    if (clip.audio->getNumSamples() < need)
        clip.audio->setSize (ch, juce::jmax (need, juce::jmin (cap, need + juce::jmax ((int) std::llround (inputRate), have))),
                             true, false, true);

    for (int c = 0; c < ch; ++c)
        clip.audio->copyFrom (c, have, inputTap.ring, c, start, num);

    constexpr int bucket = 256;
    float blockPeak = 0.0f;

    for (int frame = 0; frame < num;)
    {
        const int count = juce::jmin (bucket, num - frame);
        float peak = 0.0f;

        for (int i = 0; i < count; ++i)
            for (int channel = 0; channel < ch; ++channel)
                peak = juce::jmax (peak, std::abs (inputTap.ring.getSample (channel, start + frame + i)));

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

    inputSamples = need;
    clip.sampleRate = inputRate;
    clip.channels = ch;
    clip.seconds = inputRate > 0.0 ? (double) need / inputRate : 0.0;
    return inputSamples >= cap;
}

void MainComponent::drainInput (bool allowFinish)
{
    if (inputTakeId.isEmpty())
        return;

    const int ready = inputTap.fifo.getNumReady();

    if (ready <= 0)
        return;

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    inputTap.fifo.prepareToRead (ready, start1, size1, start2, size2);
    const bool stopNow = takeInputFrames (start1, size1) | takeInputFrames (start2, size2);
    inputTap.fifo.finishedRead (size1 + size2);

    if (indexOf (inputTakeId) >= 0)
    {
        updateWaveform();
        table.repaint();
    }

    updateWorkBar();

    if (stopNow && allowFinish)
        finishInputRecording();
}

bool MainComponent::startDesktopCapture (juce::String& error, const juce::String& endpointHint, bool sideChain)
{
   #if JUCE_WINDOWS
    if (desktopLoopback == nullptr)
        desktopLoopback = std::make_unique<DesktopLoopback>();

    if (! sideChain)
    {
        inputTap.clearDesktopMix();
        inputTap.fifo.reset();
        inputTap.paused = false;
        inputTap.active = true;
    }

    juce::String metronomeDevice;

    if (deviceManager.getCurrentAudioDeviceType() == "Windows Audio")
        if (auto* device = deviceManager.getCurrentAudioDevice())
            metronomeDevice = device->getName();

    double deskRate = 0.0;
    int deskChannels = 0;
    DWORD browserProcess = 0;

    // Browser records only the built-in browser's process and those it starts.
    if (! sideChain && isBrowserInput (preferredInput))
    {
        browserProcess = browserProcessId();

        if (browserProcess == 0)
        {
            error = "Open a page in the browser, then Record.";
            inputTap.active = false;
            return false;
        }
    }

    if (! desktopLoopback->startCapture (inputTap, deskRate, deskChannels, error, endpointHint, metronomeDevice, sideChain, browserProcess))
    {
        if (! sideChain)
            inputTap.active = false;

        inputTap.clearDesktopMix();
        return false;
    }

    if (sideChain)
        inputTap.desktopRate.store (deskRate);
    else
    {
        if (deskRate > 0.0)
            inputRate = deskRate;

        inputChannels = juce::jlimit (1, 2, deskChannels);
    }

    desktopCapture = true;
    return true;
   #else
    juce::ignoreUnused (error, endpointHint, sideChain);
    error = "Desktop Audio is only available on Windows";
    return false;
   #endif
}

void MainComponent::stopDesktopCapture()
{
    desktopCapture = false;

    if (desktopLoopback != nullptr)
        desktopLoopback->stopCapture();

    inputTap.clearDesktopMix();
}

void MainComponent::stopResampleTap()
{
    outputLevel.setResampleSink (nullptr);
    inputTap.resample.store (false);
    inputTap.ignoreGain.store (false);
}

void MainComponent::startResampleRecording()
{
    double rate = outputLevel.getPlaybackRate();

    if (rate < 1000.0)
        rate = 48000.0;

    inputRate = rate;
    inputChannels = 2;
    inputSamples = 0;
    inputPaused = false;
    inputTap.clearDesktopMix();
    inputTap.fifo.reset();
    inputTap.channels = 2;
    inputTap.paused = false;
    inputTap.ignoreGain.store (true);
    inputTap.resample.store (true);
    inputTap.active = true;
    outputLevel.setResampleSink (&inputTap);

    Clip clip;
    clip.id = "in-" + juce::Uuid().toDashedString();
    clip.name = resampleLabel;
    clip.status = "capturing";
    clip.sampleRate = inputRate;
    clip.channels = inputChannels;
    inputTakeId = clip.id;
    insertClip (0, std::move (clip));
    refresh();
    selectionKeepsPlayback = true;
    table.selectRow (0);
    selectionKeepsPlayback = false;
    inputRecording = true;
    setVolumeTarget (true);
    updatePreviewButton();
    startTimerHz (30);
    setStatus (clipLengthLimit > 0.0
                   ? "Recording the output up to " + clipLengthName() + ". The metronome is left out."
                   : "Recording the output. The metronome is left out. Press Stop to finish.");
    updateWaveform();
}

void MainComponent::startInputRecording()
{
    const auto name = preferredInput;
    const bool named = name.isNotEmpty();

    if (named && isResample (name))
    {
        startResampleRecording();
        return;
    }

    const bool desktopChoice = named && (isDesktopAudio (name) || isHardwareLoopback (name));

    if (! named && ! recordDesktopAudio)
    {
        setStatus ("Pick a microphone or other input, then Record.");
        return;
    }

    // The new take is inserted at the top. Leaving a paused clip selected
    // kept Pause lit, because that row number now belongs to the take.
    // Clip preview stops. The beat player is separate and keeps going.
    if (playingRow >= 0 || pausedPlayback || transport.isPlaying() || playheadClock || playheadDraining)
        stopPreview();

    if (desktopChoice || ! named)
    {
        juce::String error;
        const auto hint = named && isHardwareLoopback (name) ? renderHintForInput (name) : juce::String();

        if (! startDesktopCapture (error, hint))
        {
            setStatus (error.isNotEmpty() ? error : "Could not open Desktop Audio");
            return;
        }

        if (inputRate <= 0.0)
            inputRate = 48000.0;

        inputSamples = 0;
        inputPaused = false;
        inputTap.channels = inputChannels;

        Clip clip;
        clip.id = "in-" + juce::Uuid().toDashedString();
        clip.name = named ? name : juce::String (desktopAudioLabel);
        clip.status = "capturing";
        clip.sampleRate = inputRate;
        clip.channels = inputChannels;
        inputTakeId = clip.id;
        insertClip (0, std::move (clip));
        refresh();
        table.selectRow (0);
        inputRecording = true;
        setVolumeTarget (true);
        updatePreviewButton();
        startTimerHz (30);
        const juce::String what = isBrowserInput (name) ? "the browser" : "Desktop Audio";
        setStatus (clipLengthLimit > 0.0 ? "Recording " + what + " up to " + clipLengthName() + "."
                                         : "Recording " + what + ". Press Stop to finish.");
        updateWaveform();
        return;
    }

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup (setup);

    if (asioActive())
    {
        if (inputChoices.empty())
            rebuildAsioChoices();

        const int index = matchingAsioInputIndex (name);

        if (! juce::isPositiveAndBelow (index, (int) inputChoices.size()))
        {
            setStatus ("Pick a microphone or other input, then Record.");
            return;
        }

        const auto& choice = inputChoices[(size_t) index];
        setup.inputDeviceName = setup.outputDeviceName;
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();

        for (int channel = 0; channel < choice.count; ++channel)
            setup.inputChannels.setBit (choice.start + channel);
    }
    else
    {
        setup.inputDeviceName = name;
        setup.useDefaultInputChannels = true;
        setup.inputChannels.clear();
        setup.useDefaultOutputChannels = true;
        setup.outputChannels.clear();
    }

    auto error = deviceManager.setAudioDeviceSetup (setup, true);
    auto* device = deviceManager.getCurrentAudioDevice();
    int channels = device != nullptr ? device->getActiveInputChannels().countNumberOfSetBits() : 0;

    if (device == nullptr || channels <= 0)
    {
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();
        setup.inputChannels.setBit (0);
        setup.inputChannels.setBit (1);
        setup.sampleRate = 0;
        setup.bufferSize = 0;
        error = deviceManager.setAudioDeviceSetup (setup, true);
        device = deviceManager.getCurrentAudioDevice();
        channels = device != nullptr ? device->getActiveInputChannels().countNumberOfSetBits() : 0;
    }

    if (error.isNotEmpty() || device == nullptr || channels <= 0)
    {
        closeInputDevice();
        setStatus (error.isNotEmpty() ? error : "Could not open " + name);
        return;
    }

    inputChannels = juce::jmin (2, channels);
    inputRate = device->getCurrentSampleRate();

    if (inputRate <= 0.0)
        inputRate = 48000.0;

    inputSamples = 0;
    inputPaused = false;
    inputTap.channels = inputChannels;
    inputTap.paused = false;
    inputTap.active = false;
    inputTap.clearDesktopMix();
    inputTap.fifo.reset();

    juce::String deskError;
    auto mixed = false;

    if (recordDesktopAudio)
    {
        inputTap.prepareDesktopMix (inputRate);
        inputTap.mixDesktop.store (true);

        if (startDesktopCapture (deskError, {}, true))
        {
            mixed = true;
            inputChannels = 2;
            inputTap.channels = 2;
        }
        else
            inputTap.clearDesktopMix();
    }

    const juce::String takeName = mixed ? name + " + Desktop" : name;
    Clip clip;
    clip.id = "in-" + juce::Uuid().toDashedString();
    clip.name = takeName;
    clip.status = "capturing";
    clip.sampleRate = inputRate;
    clip.channels = inputChannels;
    inputTakeId = clip.id;
    insertClip (0, std::move (clip));
    refresh();
    table.selectRow (0);

    inputRecording = true;
    inputTap.active = true;
    setVolumeTarget (true);
    updatePreviewButton();
    startTimerHz (30);

    if (vocoderOn && vocoderRoute == 1)
        setStatus (clipLengthLimit > 0.0
                       ? "Recording " + name + " through the vocoder, up to " + clipLengthName() + "."
                       : "Recording " + name + " through the vocoder. Press Stop to finish.");
    else if (mixed)
        setStatus (clipLengthLimit > 0.0 ? "Recording " + name + " and Desktop Audio up to " + clipLengthName() + "."
                                         : "Recording " + name + " and Desktop Audio. Press Stop to finish.");
    else if (recordDesktopAudio)
        setStatus ("Recording " + name + ". " + (deskError.isNotEmpty() ? deskError : juce::String ("Desktop Audio did not open.")));
    else
        setStatus (clipLengthLimit > 0.0 ? "Recording " + name + " up to " + clipLengthName() + "."
                                         : "Recording " + name + ". Press Stop to finish.");

    updateWaveform();
}

void MainComponent::finishInputRecording()
{
    filterPanel.setRecording (false);

    if (! inputRecording || inputFinishing)
        return;

    inputFinishing = true;
    stopResampleTap();
    inputTap.active = false;
    inputTap.paused = false;
    inputPaused = false;
    stopDesktopCapture();
    drainInput (false);

    const auto id = inputTakeId;
    const int samples = inputSamples;
    const double rate = inputRate;
    const int channels = juce::jlimit (1, 2, inputChannels);
    inputRecording = false;
    setVolumeTarget (false);
    inputTakeId.clear();
    inputSamples = 0;
    const auto closeError = closeInputDevice();
    inputFinishing = false;
    updatePreviewButton();

    if (playingRow < 0 && ! pausedPlayback && ! arrangeRecording)
        stopTimer();

    const int index = indexOf (id);

    if (index < 0)
        return;

    auto& clip = clips[(size_t) index];

    if (samples <= 0 || clip.audio == nullptr)
    {
        clips.erase (clips.begin() + (size_t) index);
        refresh();
        updateWaveform();
        setStatus ("Nothing was recorded");
        keepVocoderInput();
        return;
    }

    auto audio = std::make_shared<juce::AudioBuffer<float>> (channels, samples);

    for (int c = 0; c < channels; ++c)
        audio->copyFrom (c, 0, *clip.audio, juce::jmin (c, clip.audio->getNumChannels() - 1), 0, samples);

    auto widened = widenClipChannels (*audio);
    const bool spread = widened.getNumChannels() > audio->getNumChannels()
                     || (audio->getNumChannels() > 1 && widened.getNumChannels() == audio->getNumChannels()
                         && widened.getMagnitude (0, 0, samples) > 0.0f
                         && std::abs (widened.getMagnitude (1, 0, samples) - audio->getMagnitude (1, 0, samples)) > 0.0001f);
    audio = std::make_shared<juce::AudioBuffer<float>> (widened);
    const int storedChannels = audio->getNumChannels();
    clip.spread = spread;
    clip.audio.reset();

    Incoming meta;
    meta.id = id;
    meta.name = clip.name;
    meta.sampleRate = rate;
    meta.bitDepth = 32;
    meta.bitFloat = true;
    meta.channels = storedChannels;
    publishAudio (meta, std::move (audio), nullptr, {});

    if (closeError.isNotEmpty())
        setStatus (closeError);

    keepVocoderInput();
}

double MainComponent::playingRegionSeconds (const Clip& clip) const
{
    if (clip.sampleRate <= 0.0)
        return 0.0;

    if (playingLength > 0)
        return (double) playingLength / clip.sampleRate;

    return (double) juce::jmax (0, keptEnd (clip) - keptStart (clip)) / clip.sampleRate;
}

int MainComponent::playingOriginSample (const Clip& clip) const
{
    if (playingLength > 0)
        return playingOrigin;

    return keptStart (clip);
}

double MainComponent::outputLatencySeconds() const
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        const double rate = device->getCurrentSampleRate();

        if (rate > 0.0)
            return (double) device->getOutputLatencyInSamples() / rate;
    }

    return 0.0;
}

// How much of the gap to the audio's newest stamp the playhead clock closes, given the
// time since the last one. It closes about two thirds of it every 300 ms, whatever the buffer size.
double MainComponent::playheadPull (double sinceLastMs)
{
    return 1.0 - std::exp (-juce::jmax (0.0, sinceLastMs) / 300.0);
}

void MainComponent::advanceMovingPlayhead (double timestampMs)
{
    if (! alive || pausedPlayback || playingRow < 0 || playingRow >= (int) clips.size() || ! transport.isPlaying())
        return;

    playheadDraining = false;
    const auto& clip = clips[(size_t) playingRow];

    if (clip.audio == nullptr || clip.sampleRate <= 0.0 || clip.audio->getNumSamples() <= 0)
        return;

    const double region = playingRegionSeconds (clip);

    if (region <= 0.0)
        return;

    playheadWrapping = false;
    const double ratio = playingPitchRatio > 0.0 ? playingPitchRatio : 1.0;
    const double latency = outputLatencySeconds() * ratio;
    const double hiRes = juce::Time::getMillisecondCounterHiRes();
    // The refresh's own time when it is on the same clock as ours; otherwise now.
    const double now = timestampMs > 0.0 && std::abs (timestampMs - hiRes) < 50.0 ? timestampMs : hiRes;

    // The audio side stamps where the clip is after each block, and when. Those stamps come
    // a block at a time and a little unevenly, so the line does not follow them directly:
    // it follows a clock locked to them, which runs at the clip's speed and is pulled a
    // small share toward each new stamp. The line is then that clock read at this moment,
    // so every frame moves by exactly the time that passed, whatever the screen's rate.
    double stampSeconds = 0.0;
    double stampMs = 0.0;

    if (! outputLevel.clipStamp (stampSeconds, stampMs) || hiRes - stampMs > 250.0)
    {
        stampSeconds = transport.getCurrentPosition();
        stampMs = hiRes;
    }

    const double measured = stampSeconds * ratio;
    bool jumped = false;

    if (! playheadClock || playheadShown < 0.0)
    {
        playheadClock = true;
        playheadLockPos = measured;
        playheadLockMs = stampMs;
        playheadStampMs = stampMs;
        jumped = true;
    }
    else if (stampMs != playheadStampMs)
    {
        playheadStampMs = stampMs;
        const double predicted = playheadLockPos + (stampMs - playheadLockMs) / 1000.0 * ratio;
        double error = measured - predicted;

        // A looping clip comes round: the shorter way to the stamp is the true one.
        if (clip.loop)
        {
            error = std::fmod (error, region);

            if (error > region * 0.5)
                error -= region;
            else if (error < -region * 0.5)
                error += region;
        }

        // A seek or a restart moves the clock at once; anything smaller is eased in over
        // a set time, not a set share per stamp. With small audio buffers the stamps come
        // hundreds of times a second, and a share per stamp passed their timing jitter
        // straight to the line.
        if (std::abs (error) > 0.15)
        {
            playheadLockPos = measured;
            jumped = true;
        }
        else
            playheadLockPos = predicted + error * playheadPull (stampMs - playheadLockMs);

        playheadLockMs = stampMs;
    }

    double shown = playheadLockPos + (now - playheadLockMs) / 1000.0 * ratio - latency;

    // Easing can pull the clock back a little; the line holds still for that instead of
    // stepping backwards. It is compared before the loop wrap, so a loop still comes round.
    if (! jumped && playheadDrawn >= 0.0 && shown < playheadDrawn && playheadDrawn - shown < 0.15)
        shown = playheadDrawn;

    playheadDrawn = shown;

    if (clip.loop)
    {
        shown = std::fmod (shown, region);

        if (shown < 0.0)
            shown += region;
    }
    else
        shown = juce::jlimit (0.0, region, shown);

    playheadReported = measured;
    playheadUiMs = now;
    playheadSpeed = ratio;
    playheadLag = 0.0;
    playheadShown = shown;
    showPlayhead (clip, shown);
}

void MainComponent::showPlayhead (const Clip& clip, double secondsIntoKept, bool force)
{
    if (clip.audio == nullptr || clip.sampleRate <= 0.0 || clip.audio->getNumSamples() <= 0)
        return;

    const double span = (double) clip.audio->getNumSamples() / clip.sampleRate;

    if (span <= 0.0)
        return;

    if (wavePad >= 0 || waveSampler || waveBeat)
        return;

    const double at = juce::jlimit (0.0, span, (double) playingOriginSample (clip) / clip.sampleRate + secondsIntoKept);
    waveform.setPlayhead ((float) (at / span), force);
    followTuner();
}

void MainComponent::timerCallback()
{
    if (inputRecording)
        drainInput (true);

    if (arrangeRecording)
    {
        drainArrange();
        const double head = outputLevel.arrangePlayhead();
        const bool ranged = arrangeLoopTo > arrangeLoopFrom + 0.25;

        if (arrangeLoop && outputLevel.isArrangePlaying()
            && arrangeLastHead > (ranged ? arrangeLoopFrom : 0.0) + 0.2
            && head + 0.5 < arrangeLastHead)
        {
            const int placed = commitArrangeLayer();

            if (placed < 0)
            {
                finishArrangeRecord (false);
                setStatus ("Armed tracks are full.");
            }
            else
                arrangeRecordBeat = ranged ? arrangeLoopFrom : head;
        }

        arrangeLastHead = head;
        const double limitSeconds = clipLengthLimit > 0.0 ? clipLengthLimit : 30.0 * 60.0;

        if (arrangeRecording && inputRate > 1000.0
            && (double) arrangeTakeSamples / inputRate >= limitSeconds)
        {
            const int placed = commitArrangeLayer();
            finishArrangeRecord (false);

            if (placed > 0)
                setStatus ("Recorded the armed tracks.");
            else if (placed < 0)
                setStatus ("Armed tracks are full.");
        }
    }

    const bool rowOk = alive && playingRow >= 0 && playingRow < (int) clips.size();
    const bool transportPlaying = rowOk && transport.isPlaying();

    if (! transportPlaying)
    {
        if (pausedPlayback)
        {
            // Leave the line where the sound stopped. A running clock would
            // skip it forward by the whole pause.
            playheadClock = false;
            playheadDraining = false;
            playheadWrapping = false;

            if (rowOk && playheadShown >= 0.0)
                showPlayhead (clips[(size_t) playingRow], playheadShown);

            if (! inputRecording && ! arrangeRecording)
                stopTimer();

            return;
        }

        if (rowOk && playheadClock)
        {
            const auto& clip = clips[(size_t) playingRow];
            const double region = playingRegionSeconds (clip);
            const double now = juce::Time::getMillisecondCounterHiRes();

            if (! playheadDraining)
            {
                const double reported = transport.getCurrentPosition() * (playingPitchRatio > 0.0 ? playingPitchRatio : 1.0);

                if (reported > playheadFrom)
                    playheadFrom = reported;

                playheadDraining = true;
            }

            if (playheadShown < 0.0)
                playheadShown = juce::jlimit (0.0, region, playheadFrom - outputLatencySeconds());

            const double frame = juce::jlimit (0.0, 0.05, (now - playheadUiMs) / 1000.0);
            playheadUiMs = now;
            playheadShown = juce::jmin (region, playheadShown + frame * (playingPitchRatio > 0.0 ? playingPitchRatio : 1.0));

            if (region <= 0.0 || playheadShown >= region - 0.0005)
            {
                playheadDraining = false;
                playheadClock = false;
                playheadWrapping = false;
                playheadShown = -1.0;
                playingRow = -1;
                waveform.setPlayhead (-1.0f);
                updatePreviewButton();
                table.updateContent();

                if (! inputRecording && ! arrangeRecording)
                    stopTimer();

                return;
            }

            showPlayhead (clip, playheadShown);
            return;
        }

        playheadDraining = false;
        playheadClock = false;
        playheadWrapping = false;
        playheadShown = -1.0;
        waveform.setPlayhead (-1.0f);

        if (! inputRecording && ! arrangeRecording)
            stopTimer();

        return;
    }

    // The display refresh draws the line. This is only the fallback for when
    // that refresh is not arriving.
    if (juce::Time::getMillisecondCounterHiRes() - playheadVBlankMs > 40.0)
        advanceMovingPlayhead();
}

MainComponent::WaveformStrip::WaveformStrip()
{
    setOpaque (true);
    // Kept for the clip's loop state; the transport's Loop button shows and sets it.
    addChildComponent (loopButton);
    fadeButton.setMouseClickGrabsKeyboardFocus (false);
    fadeButton.setClickingTogglesState (true);
    fadeButton.setTooltip ("Check to drag the fade in and fade out. Trim drags the start and end.");
    fadeButton.onClick = [this]
    {
        fadeView = fadeButton.getToggleState();

        // Fade and Trim each take the edges, so one turns the other off.
        if (fadeView && trimOn)
        {
            trimOn = false;
            trimButton.setToggleState (false, juce::dontSendNotification);

            if (onTrim)
                onTrim (false);
        }

        touchWave();
        repaint();

        if (onFadeView)
            onFadeView (fadeView);
    };
    trimButton.setMouseClickGrabsKeyboardFocus (false);
    trimButton.setClickingTogglesState (true);
    trimButton.setToggleState (true, juce::dontSendNotification);
    trimButton.setTooltip ("Check to drag the edges to change where the clip starts and ends. Uncheck to keep them still.");
    trimButton.onClick = [this]
    {
        if (onTrim)
            onTrim (trimButton.getToggleState());
    };
    addAndMakeVisible (trimButton);
    addAndMakeVisible (fadeButton);
    monoButton.setMouseClickGrabsKeyboardFocus (false);
    monoButton.setClickingTogglesState (true);
    monoButton.setTooltip ("Check to play and export this clip in mono. Uncheck for stereo.");
    monoButton.onClick = [this]
    {
        if (onMono)
            onMono (monoButton.getToggleState());
    };
    addAndMakeVisible (monoButton);
    showIdleTicks();
}
