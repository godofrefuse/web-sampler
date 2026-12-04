#include "MainShared.h"

// MainComponent: The beat panel and beat files.

namespace
{
juce::File firstDroppedBeat (const juce::StringArray& paths)
{
    juce::Array<juce::File> files;

    const auto addFile = [&files] (const juce::File& candidate)
    {
        if (! isImportableAudio (candidate))
            return;

        for (const auto& have : files)
            if (have == candidate)
                return;

        files.add (candidate);
    };

    for (const auto& path : paths)
    {
        const juce::File file (path);

        if (file.isDirectory())
        {
            auto inside = file.findChildFiles (juce::File::findFiles, false);

            struct NameOrder
            {
                static int compareElements (const juce::File& left, const juce::File& right)
                {
                    return left.getFileName().compareNatural (right.getFileName());
                }
            };

            NameOrder order;
            inside.sort (order);

            for (const auto& child : inside)
                addFile (child);
        }
        else
        {
            addFile (file);
        }

        if (! files.isEmpty())
            return files.getReference (0);
    }

    return {};
}

juce::String beatClock (double seconds)
{
    if (! std::isfinite (seconds) || seconds < 0.0)
        seconds = 0.0;

    const int total = (int) std::floor (seconds);
    const int minutes = total / 60;
    const int remain = total % 60;
    return juce::String (minutes) + ":" + juce::String (remain).paddedLeft ('0', 2);
}

} // namespace

void MainComponent::BeatPanel::setLoaded (const juce::String& name, bool hasAudio)
{
    hasBeat = hasAudio;
    nameLabel.setText (hasAudio ? name : "Drop a beat or a clip to loop", juce::dontSendNotification);
    nameLabel.setJustificationType (hasAudio ? juce::Justification::centredLeft : juce::Justification::centred);
    nameLabel.setColour (juce::Label::textColourId, hasAudio ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff9197a1));
    playButton.setEnabled (hasAudio);
    loopButton.setEnabled (hasAudio);
    timeLabel.setVisible (hasAudio);

    if (! hasAudio)
        timeLabel.setText ({}, juce::dontSendNotification);

    resized();
    repaint();
}

void MainComponent::BeatPanel::setPlaying (bool on)
{
    if (playing == on)
        return;

    playing = on;
    playButton.setButtonText (on ? "Pause" : "Play");
    playButton.setToggleState (on, juce::dontSendNotification);
}

void MainComponent::BeatPanel::setLoop (bool on)
{
    quiet = true;
    loopButton.setToggleState (on, juce::dontSendNotification);
    quiet = false;
}

void MainComponent::BeatPanel::setClock (double seconds, double length)
{
    const auto text = beatClock (seconds) + " / " + beatClock (length);

    if (timeLabel.getText() != text)
        timeLabel.setText (text, juce::dontSendNotification);
}

void MainComponent::BeatPanel::setStrip (juce::Component* next)
{
    if (strip == next)
        return;

    if (strip != nullptr)
        removeChildComponent (strip);

    strip = next;

    if (strip != nullptr)
        addAndMakeVisible (strip);

    resized();
}

void MainComponent::BeatPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);

    if (strip != nullptr)
    {
        auto full = getLocalBounds();
        strip->setBounds (full.removeFromBottom (juce::jmin (100, juce::jmax (0, full.getHeight() - 38))));
        area = full.reduced (8, 6);
    }

    // The drop box sits on the button row, one button tall.
    auto buttons = area.removeFromTop (26);
    powerButton.setBounds (buttons.removeFromLeft (44));
    buttons.removeFromLeft (8);
    playButton.setBounds (buttons.removeFromLeft (58));
    buttons.removeFromLeft (6);
    loopButton.setBounds (buttons.removeFromLeft (52));
    buttons.removeFromLeft (8);
    // As wide as the Sampler's drop box, not the whole row.
    dropBox = buttons.withWidth (juce::jmin (buttons.getWidth(), 360));
    auto inner = dropBox.reduced (10, 0);

    if (hasBeat)
    {
        const int clockW = juce::jmin (118, juce::jmax (72, inner.getWidth() / 3));
        timeLabel.setBounds (inner.removeFromRight (clockW));
        inner.removeFromRight (juce::jmin (8, inner.getWidth()));
        nameLabel.setBounds (inner);
    }
    else
    {
        timeLabel.setBounds ({});
        nameLabel.setBounds (inner);
    }
}

void MainComponent::BeatPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    if (dropBox.isEmpty())
        return;

    auto box = dropBox.toFloat();
    g.setColour (dragOver ? juce::Colour (0xff16181a) : juce::Colour (0xff0c0c0c));
    g.fillRoundedRectangle (box, 4.0f);
    g.setColour (dragOver ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
    g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, dragOver ? 1.5f : 1.0f);
}

void MainComponent::BeatPanel::showDrag (bool on)
{
    dragOver = on;

    if (! hasBeat)
        nameLabel.setColour (juce::Label::textColourId,
                             on ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff9197a1));

    repaint();
}

bool MainComponent::BeatPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& path : files)
    {
        const juce::File file (path);

        if (file.isDirectory() || isImportableAudio (file))
            return true;
    }

    return false;
}

void MainComponent::BeatPanel::fileDragEnter (const juce::StringArray&, int, int)
{
    showDrag (true);
}

void MainComponent::BeatPanel::fileDragExit (const juce::StringArray&)
{
    showDrag (false);
}

void MainComponent::BeatPanel::filesDropped (const juce::StringArray& files, int, int)
{
    showDrag (false);

    if (onFile)
        onFile (firstDroppedBeat (files));
}

bool MainComponent::BeatPanel::isInterestedInDragSource (const juce::DragAndDropTarget::SourceDetails& details)
{
    return details.description.toString().startsWith ("clip:");
}

void MainComponent::BeatPanel::itemDragEnter (const juce::DragAndDropTarget::SourceDetails&)
{
    showDrag (true);
}

void MainComponent::BeatPanel::itemDragExit (const juce::DragAndDropTarget::SourceDetails&)
{
    showDrag (false);
}

void MainComponent::BeatPanel::itemDropped (const juce::DragAndDropTarget::SourceDetails& details)
{
    showDrag (false);
    const auto id = details.description.toString().fromFirstOccurrenceOf ("clip:", false, false);

    if (onClip)
        onClip (id);
}

void MainComponent::BeatPanel::timerCallback()
{
    if (onTick)
        onTick();
}

void MainComponent::loadSavedBeat()
{
    beatLevel = loadUnitProperty ("beatLevel", 0.8f, mixerMaxGain);
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object != nullptr && object->hasProperty ("beatLoop"))
        beatLoop = loadFlagProperty ("beatLoop");

    beatPanel.setLoop (beatLoop);
    beatSourceBpm = loadIntProperty ("beatSourceBpm", (int) std::lround (metronomeBpm), 20, 300);
    outputLevel.setBeatSourceBpm (beatSourceBpm);
    const auto path = loadStringProperty ("beatPath");
    const juce::File file (path);

    if (file.existsAsFile())
    {
        loadBeatFile (file, false);
        const auto title = loadStringProperty ("beatTitle");

        if (title.isNotEmpty())
        {
            beatName = title;
            beatPanel.setLoaded (beatName, beatOriginal != nullptr);
        }
    }
    else
        beatPanel.setLoaded ({}, false);

    refreshBeatButton();
}

void MainComponent::loadBeatFile (const juce::File& file, bool announce)
{
    if (! file.existsAsFile())
    {
        if (announce)
            setStatus ("Drop a sound file for the beat.");

        return;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    const int frameSamples = reader != nullptr && reader->getFormatName().containsIgnoreCase ("mp3")
                                 ? mp3FrameSamples (file)
                                 : 1152;
    const auto decodedLength = reader != nullptr ? correctedMp3Length (*reader, frameSamples) : (juce::int64) 0;

    if (reader == nullptr || decodedLength <= 0 || reader->sampleRate < 1000.0 || reader->numChannels <= 0)
    {
        if (announce)
            setStatus ("That beat could not be read.");

        return;
    }

    const auto limit = (juce::int64) std::llround (reader->sampleRate * 60.0 * 15.0);

    if (decodedLength > limit)
    {
        if (announce)
            setStatus ("That beat is longer than 15 minutes.");

        return;
    }

    auto buffer = readDecodedAudio (*reader, frameSamples, limit);

    if (buffer == nullptr)
    {
        if (announce)
            setStatus ("That beat could not be read.");

        return;
    }

    beatOriginal = std::move (buffer);
    beatOriginalRate = reader->sampleRate;
    beatName = file.getFileNameWithoutExtension();
    storeStringProperty ("beatPath", file.getFullPathName());

    if (announce)
        rememberBeatTempo ((int) std::lround (metronomeBpm));

    if (announce)
        storeStringProperty ("beatTitle", {});
    publishBeat (true);
    beatPanel.setLoaded (beatName, true);

    if (beatOpen)
        showBeatWaveform();

    if (announce)
        setStatus ("Beat: " + beatName + ".");
}

void MainComponent::loadBeatClip (const juce::String& id)
{
    const int row = indexOf (id);

    if (row < 0 || clips[(size_t) row].audio == nullptr || clips[(size_t) row].sampleRate < 1000.0)
    {
        setStatus ("That clip has no audio for the beat.");
        return;
    }

    const auto& clip = clips[(size_t) row];
    const int start = keptStart (clip);
    const int end = keptEnd (clip);
    const int samples = end - start;

    if (samples <= 0)
    {
        setStatus ("That clip has no audio for the beat.");
        return;
    }

    const auto limit = (juce::int64) std::llround (clip.sampleRate * 60.0 * 15.0);

    if ((juce::int64) samples > limit)
    {
        setStatus ("That beat is longer than 15 minutes.");
        return;
    }

    auto buffer = std::make_shared<juce::AudioBuffer<float>> (clip.audio->getNumChannels(), samples);

    for (int channel = 0; channel < buffer->getNumChannels(); ++channel)
        buffer->copyFrom (channel, 0, *clip.audio, channel, start, samples);

    beatOriginal = std::move (buffer);
    beatOriginalRate = clip.sampleRate;
    beatName = clip.name;
    const int sourceTempo = clip.bpm >= 40.0 && clip.bpm <= 240.0 ? (int) std::lround (clip.bpm) : (int) std::lround (metronomeBpm);
    rememberBeatTempo (sourceTempo);
    juce::String error;
    const auto saved = appDataFolder().getChildFile ("beat.wav");

    if (writeWavFile (saved, *beatOriginal, beatOriginalRate, 24, {}, error))
    {
        storeStringProperty ("beatPath", saved.getFullPathName());
        storeStringProperty ("beatTitle", beatName);
    }
    else
    {
        storeStringProperty ("beatPath", {});
        storeStringProperty ("beatTitle", {});
    }

    publishBeat (true);
    beatPanel.setLoaded (beatName, true);

    if (beatOpen)
        showBeatWaveform();
    setStatus ("Beat: " + beatName + ".");
}

void MainComponent::rememberBeatTempo (int bpm)
{
    beatSourceBpm = juce::jlimit (20, 300, bpm);
    outputLevel.setBeatSourceBpm (beatSourceBpm);
    storeIntProperty ("beatSourceBpm", beatSourceBpm);
}

void MainComponent::publishBeat (bool resetPosition)
{
    const bool playing = outputLevel.isBeatPlaying();
    std::shared_ptr<juce::AudioBuffer<float>> playback;

    const double rate = juce::jmax (1000.0, outputLevel.getPlaybackRate());

    if (beatOriginal != nullptr && beatOriginalRate >= 1000.0)
        playback = renderBeat (*beatOriginal, beatOriginalRate, rate);

    beatRenderedRate = rate;
    outputLevel.setBeat (std::move (playback), playing, beatLoop, heardBeatLevel(), resetPosition);

    if (beatOriginal != nullptr)
        beatPanel.setClock (outputLevel.getBeatPosition() / rate, outputLevel.getBeatLength() / rate);
}

void MainComponent::toggleBeat()
{
    if (beatOriginal == nullptr)
    {
        setStatus ("Drop a beat first.");
        return;
    }

    const bool on = ! outputLevel.isBeatPlaying();
    const double rate = juce::jmax (1000.0, outputLevel.getPlaybackRate());

    if (outputLevel.getBeatLength() <= 0 || std::abs (rate - beatRenderedRate) > 1.0)
        publishBeat (false);

    outputLevel.setBeatPlaying (on);
    const bool playing = outputLevel.isBeatPlaying();
    beatPanel.setPlaying (playing);
    refreshBeatButton();

    if (playing)
        setStatus (beatLoop ? "Looper beat playing." : "Looper beat playing once. Loop repeats it.");
    else if (! on)
        setStatus ("Looper beat paused.");
    else
        setStatus ("That beat could not be played.");
}

void MainComponent::refreshBeatButton()
{
    beatButton.setToggleState (beatOpen || outputLevel.isBeatPlaying(), juce::dontSendNotification);
}

void MainComponent::refreshDrumButtons()
{
    drumButton.setToggleState (drumOpen, juce::dontSendNotification);
    seqButton.setToggleState (seqOpen, juce::dontSendNotification);
}

void MainComponent::mouseDown (const juce::MouseEvent& event)
{
    // A right-click on the window's own background, around the transport and tool
    // buttons or the input and output row, opens the hide menu.
    if (event.mods.isPopupMenu() && event.eventComponent == this)
        showHideMenu();
}

// One Hide submenu for every part that can be tucked away; a tick means hidden.
void MainComponent::addHideItems (juce::PopupMenu& menu)
{
    juce::PopupMenu hide;
    hide.setLookAndFeel (theme.get());
    hide.addItem (hideBrowser, "Browser", true, browserHidden);
    hide.addItem (hideWave, "Waveform", true, waveHidden);
    hide.addItem (hideDevices, "Device buttons", true, devicesHidden);
    hide.addItem (hideClips, "Clip area", true, clipsHidden);
    hide.addItem (hideIo, "Inputs/outputs", true, ioHidden);
    hide.addItem (hideExport, "Export settings", true, exportHidden);
    hide.addItem (hideTransport, "Playback controls", true, transportHidden);
    hide.addItem (hidePlayhead, "Playhead", true, playheadHidden);
    hide.addItem (hideTicks, "Menu row icons", true, ticksHidden);
    menu.addSubMenu ("Hide", hide);
}

bool MainComponent::handleHideCommand (int id)
{
    if (id == hideBrowser)
        setBrowserHidden (! browserHidden);
    else if (id == hideWave)
        setPartHidden (id, ! waveHidden);
    else if (id == hideDevices)
        setPartHidden (id, ! devicesHidden);
    else if (id == hideClips)
        setPartHidden (id, ! clipsHidden);
    else if (id == hideIo)
        setPartHidden (id, ! ioHidden);
    else if (id == hideExport)
        setPartHidden (id, ! exportHidden);
    else if (id == hideTransport)
        setPartHidden (id, ! transportHidden);
    else if (id == hideTicks)
        setPartHidden (id, ! ticksHidden);
    else if (id == hidePlayhead)
    {
        playheadHidden = ! playheadHidden;
        storeFlag ("playheadHidden", playheadHidden);
        waveform.setPlayheadHidden (playheadHidden);
        waveform.setPlayhead (-1.0f, true);
        setStatus (playheadHidden ? "The moving playhead is hidden. Right-click the window or use Edit to show it again."
                                  : "The moving playhead is shown.");
    }
    else
        return false;

    return true;
}

bool MainComponent::isDeviceBackground (const juce::Component* component)
{
    if (component == nullptr)
        return false;

    // The blank black below and beside the devices in the work column counts too.
    if (component == &listBody || component == &listViewport || component == &focusLeft || component == &focusRight)
        return true;

    for (int section = 0; section < sectionCount; ++section)
        if (component == sectionPanel (section))
            return true;

    for (auto& zone : zoneView)
        if (zone != nullptr && (component == &zone->body || component == &zone->view
                                || component == zone->view.getViewedComponent()))
            return true;

    return false;
}
