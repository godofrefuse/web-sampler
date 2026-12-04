#pragma once

#include "Accents.h"
#include "NoteGrab.h"
#include "ToolUi.h"
#include <JuceHeader.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

// The Note Grabber page in MIDI: drop a sample, read its notes, key, and scale,
// see them on a piano roll, and send them on as MIDI.
class NoteGrabberPanel : public juce::Component,
                         public juce::FileDragAndDropTarget,
                         public juce::DragAndDropTarget
{
public:
    // A clip dragged from the list: the owner looks it up and calls setAudio.
    std::function<void (const juce::String& clipId)> onClipDrop;
    // The notes, and the sample's tempo they are counted in.
    std::function<void (const std::vector<NoteGrab::Note>&, double bpm)> onToRoll;
    // Reads a sample's tempo, off the message thread; 0 for no clear beat.
    std::function<double (const juce::AudioBuffer<float>&, double rate)> readTempo;
    std::function<void (int key, int scaleIndex, int customMask)> onUseScale;
    std::function<void (int pitch, bool down)> onAudition;
    std::function<double()> getTempo;
    std::function<void (const juce::String&)> onStatus;

    NoteGrabberPanel()
    {
        setOpaque (true);

        for (auto* button : { &loadButton, &grabButton, &toRollButton, &exportButton, &scaleButton })
        {
            styleToolUiButton (*button, false);
            addAndMakeVisible (*button);
        }

        styleToolUiButton (modeButton, false);
        addAndMakeVisible (modeButton);
        loadButton.setTooltip ("Load a sound file to read. You can also drop a file or a clip from the list here.");
        grabButton.setTooltip ("Read the notes again, after changing Sensitivity or the mode.");
        modeButton.setTooltip ("Click to change how it reads. Poly writes down every note, for a clean instrument. "
                               "Mono keeps one note at a time, for a melody or a bass. Chords names the chords, "
                               "for a full mix, and writes each one as a block with its bass.");
        toRollButton.setTooltip ("Put the notes on the piano roll at the playhead, on its grid. They keep their place in the "
                                 "sample's beat, so a sample at another tempo still lines up with the bars.");
        exportButton.setTooltip ("Save the notes as a MIDI file at the sample's tempo.");
        scaleButton.setTooltip ("Set MIDI > Scale to Custom with the notes found here, starting on the key found.");
        loadButton.onClick = [this] { chooseFile(); };
        grabButton.onClick = [this] { start(); };
        modeButton.onClick = [this]
        {
            mode = (mode + 1) % 3;
            refreshButtons();
            start();
        };
        toRollButton.onClick = [this] { if (onToRoll && ! result.notes.empty()) onToRoll (result.notes, tempo()); };
        exportButton.onClick = [this] { exportMidi(); };
        scaleButton.onClick = [this]
        {
            if (onUseScale && result.ok && ! result.keys.empty())
                onUseScale (result.keys.front().tonic, -1, relativeMask());
        };

        sensitivity.setNameText ("Sensitivity");
        sensitivity.setRange (0.0f, 1.0f, 0.5f);
        sensitivity.setValue (0.5f, false);
        sensitivity.format = [] (float shown) { return juce::String (juce::roundToInt (shown * 100.0f)) + "%"; };
        sensitivity.setTooltip ("Higher keeps quieter notes; lower keeps only the clear ones. In Chords, higher follows "
                                "quicker changes. Grab reads again.");
        sensitivity.onCommit = [this] { start(); };
        addAndMakeVisible (sensitivity);

        styleToolUiLabel (keyLabel, 13.0f, true);
        styleToolUiLabel (detailLabel, 12.0f);
        addAndMakeVisible (keyLabel);
        addAndMakeVisible (detailLabel);
        addAndMakeVisible (view);
        view.owner = this;
        refreshButtons();
    }

    ~NoteGrabberPanel() override { stopWorker(); }

    void setFormatManager (juce::AudioFormatManager* next) { formats = next; }

    // The sound to read. It is copied, and reading starts at once. bpm is its tempo when
    // already known, as a clip's BPM column; 0 reads it.
    void setAudio (const juce::AudioBuffer<float>& audio, double rate, const juce::String& name, double bpm = 0.0)
    {
        source = std::make_shared<juce::AudioBuffer<float>> (audio);
        sourceRate = rate;
        sourceName = name;
        sourceBpm = bpm;
        start();
    }

    // The tempo the notes are counted in: the sample's own, else the app's.
    double tempo() const
    {
        if (result.bpm > 0.0)
            return result.bpm;

        return getTempo ? getTempo() : 120.0;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
        auto box = dropBox.toFloat();
        g.setColour (dragOver ? juce::Colour (0xff16181a) : juce::Colour (0xff0c0c0c));
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (dragOver ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
        g.drawRoundedRectangle (box.reduced (0.5f), 6.0f, dragOver ? 1.5f : 1.0f);
        g.setFont (juce::FontOptions (12.5f));
        g.setColour (source != nullptr ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff9197a1));
        const auto caption = working ? "Reading " + sourceName + "..."
                                     : source != nullptr ? sourceName : juce::String ("Drop a melodic sample or a clip");
        g.drawFittedText (caption, dropBox.reduced (10, 0), juce::Justification::centredLeft, 1, 1.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8, 6);
        auto top = area.removeFromTop (26);
        loadButton.setBounds (top.removeFromLeft (52));
        top.removeFromLeft (6);
        auto right = top.removeFromRight (juce::jmin (top.getWidth(), 92 + 6 + 84 + 6 + 96));
        scaleButton.setBounds (right.removeFromRight (96));
        right.removeFromRight (6);
        exportButton.setBounds (right.removeFromRight (84));
        right.removeFromRight (6);
        toRollButton.setBounds (right.removeFromRight (juce::jmin (92, right.getWidth())));
        top.removeFromRight (8);
        grabButton.setBounds (top.removeFromRight (52));
        top.removeFromRight (6);
        modeButton.setBounds (top.removeFromRight (60));
        top.removeFromRight (6);
        dropBox = top;

        area.removeFromTop (6);
        auto info = area.removeFromTop (50);
        sensitivity.setBounds (info.removeFromRight (64));
        info.removeFromRight (8);
        keyLabel.setBounds (info.removeFromTop (24));
        detailLabel.setBounds (info);
        area.removeFromTop (6);
        view.setBounds (area);
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        for (const auto& path : files)
            if (isSoundFile (juce::File (path)))
                return true;

        return false;
    }

    // Right-click on the drop box does the same as on the notes.
    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu())
            showMenu();
    }

    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }

    void filesDropped (const juce::StringArray& files, int, int) override
    {
        dragOver = false;
        repaint();

        for (const auto& path : files)
            if (isSoundFile (juce::File (path)))
            {
                loadFile (juce::File (path));
                return;
            }
    }

    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        return details.description.toString().startsWith ("clip:");
    }

    void itemDragEnter (const SourceDetails&) override { dragOver = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dragOver = false; repaint(); }

    void itemDropped (const SourceDetails& details) override
    {
        dragOver = false;
        repaint();

        if (onClipDrop)
            onClipDrop (details.description.toString().fromFirstOccurrenceOf ("clip:", false, false));
    }

private:
    // The notes on a small piano roll: a vertical keyboard on the left, time across.
    // Click a note to hear it on the synth.
    struct NoteView : public juce::Component,
                      public juce::SettableTooltipClient
    {
        NoteGrabberPanel* owner = nullptr;
        int lowPitch = 48;
        int highPitch = 72;
        int heldPitch = -1;

        NoteView() { setTooltip ("The notes found, and in Chords the chord names along the top. Click a row to hear that note; "
                                 "right-click to clear. The grey lines are bars at the current tempo."); }

        const std::vector<NoteGrab::Note>& notes() const { return owner->result.notes; }

        juce::Rectangle<float> grid() const { return getLocalBounds().toFloat().withTrimmedLeft (44.0f); }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff2c3238));
            const auto area = grid();
            const int rows = juce::jmax (1, highPitch - lowPitch + 1);
            const float rowH = (float) getHeight() / (float) rows;
            const double seconds = juce::jmax (0.5, owner->result.seconds);

            for (int row = 0; row < rows; ++row)
            {
                const int pitch = highPitch - row;
                const bool black = juce::MidiMessage::isMidiNoteBlack (pitch);
                const float y = rowH * (float) row;
                g.setColour (black ? juce::Colour (0xff969696) : juce::Colour (0xffa3a3a3));
                g.fillRect (area.getX(), y, area.getWidth(), rowH);
                g.setColour (juce::Colour (0xff8c8c8c));
                g.fillRect (area.getX(), y + rowH - 1.0f, area.getWidth(), 1.0f);
                auto key = juce::Rectangle<float> (0.0f, y, 44.0f, juce::jmax (1.0f, rowH - 1.0f));
                // Pressed keys as on the Sampler's keyboard: white goes bright, black goes grey.
                const bool held = pitch == heldPitch;
                g.setColour (black ? juce::Colour (held ? 0xff6e7681 : 0xff0c0c0c) : juce::Colour (held ? 0xffe7e9ea : 0xffc5cacf));
                g.fillRect (black ? key.withWidth (28.0f) : key);

                if (black)
                {
                    g.setColour (juce::Colour (0xffc5cacf));
                    g.fillRect (key.withTrimmedLeft (28.0f));
                }

                if (pitch % 12 == 0 && rowH >= 8.0f)
                {
                    g.setColour (juce::Colour (0xff14181c));
                    g.setFont (juce::FontOptions (juce::jmin (11.0f, rowH)));
                    g.drawText (NoteGrab::noteName (pitch), key.reduced (3.0f, 0.0f), juce::Justification::centredLeft, false);
                }
            }

            // Bars at the sample's tempo, so the notes can be read against the beat.
            const double bar = 240.0 / juce::jlimit (20.0, 300.0, owner->tempo());
            g.setColour (juce::Colour (0xff6e7681));

            for (double t = bar; t < seconds; t += bar)
                g.fillRect ((float) (area.getX() + area.getWidth() * t / seconds), 0.0f, 1.0f, (float) getHeight());

            for (const auto& note : notes())
            {
                if (note.pitch < lowPitch || note.pitch > highPitch)
                    continue;

                const float x = (float) (area.getX() + area.getWidth() * note.start / seconds);
                const float w = juce::jmax (2.0f, (float) (area.getWidth() * note.length / seconds));
                const float y = rowH * (float) (highPitch - note.pitch);
                auto block = juce::Rectangle<float> (x, y, w, juce::jmax (1.0f, rowH - 1.0f));
                g.setColour (Accents::pianoNote());
                g.fillRect (block);
                g.setColour (note.pitch == heldPitch ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff2c3238));
                g.drawRect (block, 1.0f);
            }

            // Chords mode: each chord's name in a strip along the top.
            if (! owner->result.chords.empty())
            {
                const auto strip = area.withHeight (18.0f);
                g.setColour (juce::Colour (0xe00c0c0c));
                g.fillRect (strip);
                g.setFont (juce::FontOptions (12.0f, juce::Font::bold));

                for (const auto& chord : owner->result.chords)
                {
                    const float x = (float) (area.getX() + area.getWidth() * chord.start / seconds);
                    const float w = (float) (area.getWidth() * chord.length / seconds);
                    g.setColour (juce::Colour (0xff6e7681));
                    g.fillRect (x, strip.getY(), 1.0f, strip.getHeight());
                    g.setColour (juce::Colour (0xffe7e9ea));
                    g.drawFittedText (NoteGrab::chordName (chord), juce::Rectangle<float> (x + 3.0f, strip.getY(), juce::jmax (0.0f, w - 4.0f), strip.getHeight()).toNearestInt(),
                                      juce::Justification::centredLeft, 1, 0.8f);
                }
            }

            if (notes().empty())
            {
                g.setColour (juce::Colour (0xff14181c));
                g.setFont (juce::FontOptions (13.0f));
                g.drawText (owner->working ? (owner->mode == chordsMode ? "Listening for chords..." : "Listening for notes...")
                                           : "The notes will show here.", area, juce::Justification::centred, false);
            }
        }

        int pitchAt (juce::Point<float> at) const
        {
            const int rows = juce::jmax (1, highPitch - lowPitch + 1);
            const int row = juce::jlimit (0, rows - 1, (int) (at.y / ((float) getHeight() / (float) rows)));
            return highPitch - row;
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            // Right-click opens the menu and plays nothing.
            if (event.mods.isPopupMenu())
            {
                owner->showMenu();
                return;
            }

            heldPitch = pitchAt (event.position);

            if (owner->onAudition)
                owner->onAudition (heldPitch, true);

            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (heldPitch >= 0 && owner->onAudition)
                owner->onAudition (heldPitch, false);

            heldPitch = -1;
            repaint();
        }

        void fitPitches()
        {
            int low = 127, high = 0;

            for (const auto& note : notes())
            {
                low = juce::jmin (low, note.pitch);
                high = juce::jmax (high, note.pitch);
            }

            if (high < low)
            {
                low = 48;
                high = 72;
            }

            // At least two octaves on screen, centred on the notes.
            const int span = juce::jmax (24, high - low + 4);
            const int middle = (low + high) / 2;
            lowPitch = juce::jlimit (0, 127 - span, middle - span / 2);
            highPitch = lowPitch + span;
            repaint();
        }
    };

    class Worker : public juce::Thread
    {
    public:
        Worker (std::shared_ptr<juce::AudioBuffer<float>> audioIn, double rateIn, float sensitivityIn, int modeIn,
                double bpmIn, std::function<double (const juce::AudioBuffer<float>&, double)> tempoIn,
                std::function<void (NoteGrab::Result)> doneIn)
            : juce::Thread ("Note Grabber"), audio (std::move (audioIn)), rate (rateIn),
              sensitivityValue (sensitivityIn), readMode (modeIn), bpm (bpmIn), readTempo (std::move (tempoIn)),
              done (std::move (doneIn)) {}

        void run() override
        {
            auto found = readMode == chordsMode ? NoteGrab::analyseChords (*audio, rate, sensitivityValue, cancel)
                                                : NoteGrab::analyse (*audio, rate, sensitivityValue, readMode == monoMode, cancel);
            found.bpm = bpm > 0.0 || ! readTempo || cancel.load() ? bpm : readTempo (*audio, rate);

            if (! cancel.load() && done)
                done (std::move (found));
        }

        std::atomic<bool> cancel { false };

    private:
        std::shared_ptr<juce::AudioBuffer<float>> audio;
        double rate;
        float sensitivityValue;
        int readMode;
        double bpm;
        std::function<double (const juce::AudioBuffer<float>&, double)> readTempo;
        std::function<void (NoteGrab::Result)> done;
    };

    void showMenu()
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel (&getLookAndFeel());
        menu.addItem (1, "Clear notes", ! result.notes.empty() || working);
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                            [safe = juce::Component::SafePointer<NoteGrabberPanel> (this)] (int chosen)
        {
            if (safe != nullptr && chosen == 1)
                safe->clear();
        });
    }

    // Clears the notes and keeps the sample, so it can be grabbed again, say in Mono
    // after Poly.
    void clear()
    {
        stopWorker();
        working = false;
        result = {};
        refreshResult();
    }

    static bool isSoundFile (const juce::File& file)
    {
        return file.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;opus");
    }

    void stopWorker()
    {
        if (worker != nullptr)
        {
            worker->cancel.store (true);
            worker->stopThread (4000);
            worker.reset();
        }
    }

    void start()
    {
        if (source == nullptr)
            return;

        stopWorker();
        working = true;
        result = {};
        refreshResult();
        juce::Component::SafePointer<NoteGrabberPanel> safe (this);
        worker = std::make_unique<Worker> (source, sourceRate, sensitivity.getValue(), mode, sourceBpm, readTempo,
                                           [safe] (NoteGrab::Result found)
        {
            juce::MessageManager::callAsync ([safe, found = std::move (found)]() mutable
            {
                if (safe == nullptr)
                    return;

                safe->working = false;
                safe->sourceBpm = found.bpm;   // read once; Grab again keeps it
                safe->result = std::move (found);
                safe->refreshResult();

                if (safe->onStatus)
                    safe->onStatus ("Note Grabber: " + safe->result.message);
            });
        });
        worker->startThread();
    }

    void chooseFile()
    {
        chooser = std::make_shared<juce::FileChooser> ("Choose a melodic sample", juce::File(),
                                                       "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.opus");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<NoteGrabberPanel> (this), holder = chooser] (const juce::FileChooser& dialog)
        {
            juce::ignoreUnused (holder);

            if (safe != nullptr && dialog.getResult().existsAsFile())
                safe->loadFile (dialog.getResult());
        });
    }

    void loadFile (const juce::File& file)
    {
        if (formats == nullptr)
            return;

        std::unique_ptr<juce::AudioFormatReader> reader (formats->createReaderFor (file));

        if (reader == nullptr || reader->lengthInSamples <= 0)
        {
            if (onStatus)
                onStatus ("Note Grabber could not read " + file.getFileName() + ".");

            return;
        }

        const int length = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 600.0));
        juce::AudioBuffer<float> audio ((int) juce::jlimit (1u, 2u, reader->numChannels), length);
        reader->read (&audio, 0, length, 0, true, audio.getNumChannels() > 1);
        setAudio (audio, reader->sampleRate, file.getFileNameWithoutExtension());
    }

    void exportMidi()
    {
        if (result.notes.empty())
            return;

        chooser = std::make_shared<juce::FileChooser> ("Save the notes as MIDI",
                                                       juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                           .getChildFile ((sourceName.isNotEmpty() ? sourceName : juce::String ("Notes")) + ".mid"),
                                                       "*.mid");
        const auto notes = result.notes;
        const double tempo = this->tempo();
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe = juce::Component::SafePointer<NoteGrabberPanel> (this), holder = chooser, notes, tempo] (const juce::FileChooser& dialog)
        {
            juce::ignoreUnused (holder);
            auto file = dialog.getResult();

            if (safe == nullptr || file == juce::File())
                return;

            file = file.withFileExtension ("mid");
            auto midi = NoteGrab::toMidi (notes, tempo);
            file.deleteFile();
            juce::FileOutputStream stream (file);
            const bool saved = stream.openedOk() && midi.writeTo (stream);

            if (safe->onStatus)
                safe->onStatus (saved ? "Saved " + file.getFileName() + "." : "Could not save " + file.getFileName() + ".");
        });
    }

    // The scale's notes counted from the key, for a Custom scale.
    int relativeMask() const
    {
        if (result.keys.empty())
            return 0xfff;

        int mask = 0;

        for (int pc = 0; pc < 12; ++pc)
            if ((result.usedMask & (1 << pc)) != 0)
                mask |= 1 << ((pc - result.keys.front().tonic + 12) % 12);

        return mask;
    }

    void refreshResult()
    {

        if (result.ok && ! result.keys.empty())
        {
            const auto& best = result.keys.front();
            juce::String scaleName = result.scaleIndex >= 0 ? juce::String (midiScale (result.scaleIndex).name) : juce::String();
            const auto bpmText = result.bpm > 0.0 ? "   |   Tempo: " + juce::String (result.bpm, result.bpm == std::round (result.bpm) ? 0 : 1) + " BPM"
                                                  : juce::String ("   |   Tempo: none found, using the app's");
            keyLabel.setText ("Key: " + NoteGrab::keyText (best) + (scaleName.isNotEmpty() ? "   |   Scale: " + juce::String (midiKeyName (best.tonic)) + " " + scaleName : juce::String())
                                  + bpmText,
                              juce::dontSendNotification);
            juce::StringArray heard;

            for (int degree = 0; degree < 12; ++degree)
            {
                const int pc = (best.tonic + degree) % 12;

                if ((result.usedMask & (1 << pc)) != 0)
                    heard.add (midiKeyName (pc));
            }

            juce::StringArray others;

            for (size_t index = 1; index < result.keys.size(); ++index)
                others.add (NoteGrab::keyText (result.keys[index]));

            // Off A440 by more than a few cents: say so, since the notes were read that way.
            const int cents = (int) std::lround (result.cents);
            const auto tuning = std::abs (cents) >= 5 ? "   |   Tuned " + juce::String (cents > 0 ? "+" : "") + juce::String (cents) + " cents"
                                                      : juce::String();
            // Chords mode lists the chords in order, a repeat of the one before left out.
            if (! result.chords.empty())
            {
                juce::StringArray names;

                for (const auto& chord : result.chords)
                    if (names.isEmpty() || names[names.size() - 1] != NoteGrab::chordName (chord))
                        names.add (NoteGrab::chordName (chord));

                const bool more = names.size() > 16;
                names.removeRange (16, names.size());
                detailLabel.setText ("Chords: " + names.joinIntoString (" ") + (more ? " ..." : "") + tuning
                                         + "   |   Also could be " + others.joinIntoString (" or "),
                                     juce::dontSendNotification);
            }
            else
                detailLabel.setText ("Notes: " + heard.joinIntoString (" ") + "   |   " + juce::String ((int) result.notes.size())
                                         + " notes" + tuning + "   |   Also could be " + others.joinIntoString (" or "),
                                     juce::dontSendNotification);
        }
        else
        {
            keyLabel.setText (working ? "Listening..." : "Key: -", juce::dontSendNotification);
            detailLabel.setText (working ? juce::String() : result.message, juce::dontSendNotification);
        }

        view.fitPitches();
        refreshButtons();
        repaint();
    }

    void refreshButtons()
    {
        const bool has = result.ok && ! result.notes.empty();
        toRollButton.setEnabled (has);
        exportButton.setEnabled (has);
        scaleButton.setEnabled (has);
        grabButton.setEnabled (source != nullptr);
        modeButton.setButtonText (mode == chordsMode ? "Chords" : mode == monoMode ? "Mono" : "Poly");
        modeButton.setToggleState (mode != polyMode, juce::dontSendNotification);
    }

    juce::TextButton loadButton { "Load" };
    juce::TextButton grabButton { "Grab" };
    // How the sample is read: every note, one line, or the chords.
    static constexpr int polyMode = 0, monoMode = 1, chordsMode = 2;
    int mode = polyMode;
    juce::TextButton modeButton { "Poly" };
    juce::TextButton toRollButton { "To Roll" };
    juce::TextButton exportButton { "Export MIDI" };
    juce::TextButton scaleButton { "Use in Scale" };
    ToolKnob sensitivity;
    juce::Label keyLabel, detailLabel;
    NoteView view;
    juce::Rectangle<int> dropBox;
    bool dragOver = false;
    bool working = false;
    std::shared_ptr<juce::AudioBuffer<float>> source;
    double sourceRate = 44100.0;
    juce::String sourceName;
    double sourceBpm = 0.0;
    NoteGrab::Result result;
    std::unique_ptr<Worker> worker;
    std::shared_ptr<juce::FileChooser> chooser;
    juce::AudioFormatManager* formats = nullptr;
};
