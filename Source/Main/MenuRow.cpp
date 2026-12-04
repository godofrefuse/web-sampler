#include "MainShared.h"
#include "FetchTools.h"
#include <regex>

// MainComponent: the menu row's ticks, Trim, Loop, and the sound of a video file. A video
// taken from a link (or dropped in) stays a file; its sound comes in as a clip to sample.

namespace
{
double clockSeconds (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text.trim(), ":", "");

    if (parts.size() != 3 || ! parts[0].trim().containsOnly ("0123456789"))
        return -1.0;

    return parts[0].getIntValue() * 3600.0 + parts[1].getIntValue() * 60.0 + parts[2].getDoubleValue();
}
} // namespace

bool isVideoFile (const juce::File& file)
{
    const auto ext = file.getFileExtension().toLowerCase();

    for (const auto* known : { ".mp4", ".m4v", ".mov", ".webm", ".mkv", ".avi", ".wmv", ".flv", ".mpg", ".mpeg", ".ts", ".3gp" })
        if (ext == known)
            return true;

    return false;
}

VideoProbe probeVideo (const juce::File& file)
{
    VideoProbe probe;
    juce::ChildProcess process;
    juce::String output;

    // With no output file ffmpeg only describes the input, then exits.
    if (! process.start (juce::StringArray { ffmpegPath(), "-hide_banner", "-nostdin", "-i", file.getFullPathName() })
        || ! pumpChild (process, 30 * 1000, nullptr, output))
        return probe;

    probe.seconds = clockSeconds (output.fromFirstOccurrenceOf ("Duration:", false, false).upToFirstOccurrenceOf (",", false, false));
    auto rotated = false;

    for (const auto& line : juce::StringArray::fromLines (output))
    {
        if (line.contains ("Audio:"))
            probe.hasAudio = true;

        if (line.contains ("rotation of -90") || line.contains ("rotation of 90")
            || line.contains ("rotation of -270") || line.contains ("rotation of 270"))
            rotated = true;

        if (! line.contains ("Video:") || probe.width > 0)
            continue;

        const auto text = line.toStdString();
        std::smatch match;

        if (std::regex_search (text, match, std::regex (R"(\b(\d{2,5})x(\d{2,5})\b)")))
        {
            probe.width = std::stoi (match[1].str());
            probe.height = std::stoi (match[2].str());
        }

        if (std::regex_search (text, match, std::regex (R"(([\d.]+) fps)"))
            || std::regex_search (text, match, std::regex (R"(([\d.]+) tbr)")))
            probe.fps = std::stod (match[1].str());
    }

    // ffmpeg turns a phone video upright as it decodes, so the frames come out the other way round.
    if (rotated)
        std::swap (probe.width, probe.height);

    if (probe.fps <= 0.0 || probe.fps > 240.0)
        probe.fps = 30.0;

    return probe;
}

void MainComponent::setupModes()
{
    trimEdges = ! loadFlagProperty ("trimOff");
    waveform.setTrim (trimEdges);
    waveform.onTrim = [this] (bool on) { setTrimEdges (on); };

    waveDock.setInterceptsMouseClicks (false, true);
    transportDock.setInterceptsMouseClicks (false, true);
    ioDock.setInterceptsMouseClicks (false, true);
    exportDock.setInterceptsMouseClicks (false, true);
    waveDock.onResize = [this] { placeWaveParts (waveDock.getLocalBounds()); };

    setupModeTicks();
    setupAiControl();
    syncLoopButton();
}

void MainComponent::setTrimEdges (bool on)
{
    trimEdges = on;
    storeFlag ("trimOff", ! on);
    waveform.setTrim (on);
    setStatus (on ? "Trim: drag the edges to change where a clip starts and ends."
                  : "Trim off: the edges stay where they are.");
}

void MainComponent::syncLoopButton()
{
    const bool on = waveform.loopChecked();

    if (loopTransportButton.getToggleState() == on && loopTransportButton.getNormalImage() != nullptr)
        return;

    loopTransportButton.setToggleState (on, juce::dontSendNotification);

    // The other transport icons are filled shapes; the repeat arrows are lines, drawn
    // heavier so they weigh the same. Grey at rest and white while on, as Play is.
    const auto heavy = [] (juce::Colour colour) -> std::unique_ptr<juce::Drawable>
    {
        auto text = iconSvgText ("repeat.svg");

        if (text.isEmpty())
            return {};

        text = text.replace ("currentColor", "#" + colour.toDisplayString (false)).replace ("stroke-width=\"2\"", "stroke-width=\"3.4\"");
        return juce::Drawable::createFromSVGString (text);
    };
    const auto normal = heavy (on ? juce::Colours::white : juce::Colour (0xff9197a1));
    const auto hot = heavy (juce::Colours::white);

    if (normal != nullptr)
        loopTransportButton.setImages (normal.get(), hot != nullptr ? hot.get() : normal.get());
}

void MainComponent::loopTransportClicked()
{
    // The wave's clip, or the Sampler's sample while it is on the wave.
    const bool on = ! waveform.loopChecked();
    waveform.setLoopState (on);
    applyLoop (on);

    if (on && ! waveform.loopChecked())
        setStatus ("Pick a clip to loop it.");

    syncLoopButton();
}

void MainComponent::syncModeTicks()
{
    devicesTick.setToggleState (! devicesHidden, juce::dontSendNotification);
    ioTick.setToggleState (! ioHidden, juce::dontSendNotification);
    clipsTick.setToggleState (! clipsHidden, juce::dontSendNotification);
    exportTick.setToggleState (! exportHidden, juce::dontSendNotification);
    modularTick.setToggleState (modularMode, juce::dontSendNotification);
    browserTick.setToggleState (! browserHidden, juce::dontSendNotification);
}

void MainComponent::setupModeTicks()
{
    devicesTick.setTooltip ("The device buttons (Mixer, EQ, Dynamics, and the rest): show or hide them.");
    ioTick.setTooltip ("Inputs and outputs: show or hide where sound comes in and goes out.");
    devicesTick.onClick = [this] { setPartHidden (hideDevices, ! devicesTick.getToggleState()); };
    ioTick.onClick = [this] { setPartHidden (hideIo, ! ioTick.getToggleState()); };
    clipsTick.setTooltip ("The clip list: show or hide it, to give the work the room.");
    clipsTick.onClick = [this] { setPartHidden (hideClips, ! clipsTick.getToggleState()); };
    exportTick.setTooltip ("Export settings: show or hide Web / Direct, Audio / Video, and the save format.");
    exportTick.onClick = [this] { setPartHidden (hideExport, ! exportTick.getToggleState()); };
    modularTick.setTooltip ("Modular mode: drag devices by their title bars into zones around the window.");
    browserTick.setTooltip ("The browser: the web page to sample from, beside the work area.");
    modularTick.onClick = [this] { setModularMode (modularTick.getToggleState()); };
    browserTick.onClick = [this] { setBrowserHidden (! browserTick.getToggleState()); };

    for (auto* tick : { &devicesTick, &clipsTick, &ioTick, &exportTick, &modularTick, &browserTick })
        addAndMakeVisible (*tick);

    syncModeTicks();
}

void MainComponent::importVideoFiles (const juce::Array<juce::File>& files)
{
    for (const auto& file : files)
    {
        const auto id = "video-" + juce::String::toHexString (file.getFullPathName().hashCode64());

        if (const int existing = indexOf (id); existing >= 0)
        {
            table.selectRow (existing);
            revealClipRow (existing);
            setStatus ("That video's sound is already in the list.");
            continue;
        }

        setStatus ("Reading the sound of " + file.getFileName() + ".");

        downloads.addJob (new FnJob ([safe = juce::Component::SafePointer<MainComponent> (this), file, id]
        {
            const auto report = [safe] (juce::String message)
            {
                juce::MessageManager::callAsync ([safe, message]
                {
                    if (safe != nullptr)
                        safe->setStatus (message);
                });
            };

            juce::String error = ensureFetchTools (report);
            VideoProbe probe;
            std::shared_ptr<juce::AudioBuffer<float>> audio;
            double rate = 48000.0;

            if (error.isEmpty())
            {
                probe = probeVideo (file);

                if (! probe.ok())
                    error = "Could not read that video";
                else if (! probe.hasAudio)
                    error = "That video has no sound";
                else if (probe.seconds > 60.0 * 60.0)
                    error = "The sound of videos up to an hour long can be taken";
            }

            if (error.isEmpty())
            {
                // The sound comes out as a float WAV and becomes the clip's audio.
                const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                     .getChildFile ("BugFetch").getChildFile (juce::Uuid().toString() + ".wav");
                wav.getParentDirectory().createDirectory();
                juce::ChildProcess process;
                juce::String output;
                const juce::StringArray args { ffmpegPath(), "-hide_banner", "-nostdin", "-y", "-i", file.getFullPathName(),
                                               "-vn", "-sn", "-ac", "2", "-c:a", "pcm_f32le", wav.getFullPathName() };

                if (process.start (args) && pumpChild (process, 30 * 60 * 1000, nullptr, output) && process.getExitCode() == 0)
                {
                    juce::WavAudioFormat format;
                    std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (new juce::FileInputStream (wav), true));

                    if (reader != nullptr && reader->lengthInSamples > 0 && reader->sampleRate > 0.0)
                    {
                        rate = reader->sampleRate;
                        audio = std::make_shared<juce::AudioBuffer<float>> ((int) reader->numChannels, (int) reader->lengthInSamples);
                        reader->read (audio.get(), 0, (int) reader->lengthInSamples, 0, true, true);
                    }
                }

                wav.deleteFile();

                if (audio == nullptr)
                    error = "Could not read the video's sound";
            }

            juce::MessageManager::callAsync ([safe, file, id, probe, audio, rate, error]
            {
                if (safe == nullptr || ! safe->alive)
                    return;

                if (error.isNotEmpty())
                {
                    safe->setStatus (error + ": " + file.getFileName());
                    return;
                }

                if (safe->indexOf (id) >= 0)
                    return;

                Clip clip;
                clip.id = id;
                clip.name = file.getFileNameWithoutExtension().replaceCharacter ('_', ' ');

                if (clip.name.isEmpty())
                    clip.name = "video";

                clip.status = "ready";
                clip.sampleRate = rate;
                clip.bitDepth = 32;
                clip.bitFloat = true;
                clip.channels = audio->getNumChannels();
                clip.seconds = audio->getNumSamples() / rate;
                clip.quality = "From video " + juce::String (probe.width) + "x" + juce::String (probe.height);
                clip.kind = kindFor (false, clip.seconds);
                clip.audio = audio;
                clip.cropStart = 0;
                clip.cropEnd = audio->getNumSamples();
                clip.description = clip.name;


                const int row = (int) safe->clips.size();
                safe->clips.push_back (std::move (clip));
                safe->refresh();
                safe->table.selectRow (row);
                safe->revealClipRow (row);
                safe->storeClipList();
                safe->setStatus ("Added the sound of " + file.getFileName() + ". The video file stays in "
                                 + file.getParentDirectory().getFileName() + ".");
            });
        }), true);
    }
}
