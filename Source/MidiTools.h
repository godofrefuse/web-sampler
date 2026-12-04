#pragma once

#include "MidiFx.h"
#include "ToolUi.h"
#include <JuceHeader.h>
#include <atomic>

// The MIDI section: Arp, Chord, Scale, Note Grabber, and Map. Arp is the existing
// arpeggio panel, handed in with adoptArp, and Note Grabber with adoptGrabber.
// Chord and Scale change how keys play, and Map links MIDI knobs, faders, and keys
// to the controls on screen.
class MidiToolsPanel : public juce::Component,
                       private juce::Timer
{
public:
    enum Page { arpPage = 0, chordPage, scalePage, grabPage, mapPage, pageCount };

    std::function<void (const MidiFxSettings&)> onSettings;
    std::function<void (bool)> onMapMode;
    std::function<void()> onClearMaps;
    std::function<void (int)> onKeysTarget;   // 0 synth, 1 sampler
    std::function<void (bool)> onRecordArp;   // the piano roll records what the arp plays
    std::function<void()> onLayout;

    MidiToolsPanel()
    {
        setOpaque (true);
        const char* names[] = { "Arp", "Chord", "Scale", "Note Grabber", "Map" };
        const char* tips[] = { "Arpeggio. Up, down, octaves, fifths, random, or a pattern you draw.",
                               "Chord. Each key you press plays a whole chord.",
                               "Scale. Every key you play lands inside the key and scale you pick.",
                               "Note Grabber. Drop a melodic sample to read its notes, key, and scale, then send them to the piano roll or save them as MIDI.",
                               "Map. Link MIDI knobs, faders, and keys to any knob or slider on screen." };

        for (int index = 0; index < pageCount; ++index)
        {
            auto& button = pageButtons[index];
            button.setButtonText (names[index]);
            styleToolUiButton (button, false);
            button.setTooltip (tips[index]);
            button.onClick = [this, index] { show (index); };
            addAndMakeVisible (button);
        }

        styleToolUiCombo (keysBox);
        keysBox.addItem ("Keys play Synth", 1);
        keysBox.addItem ("Keys play Sampler", 2);
        keysBox.setSelectedId (1, juce::dontSendNotification);
        keysBox.setTooltip ("Which instrument a MIDI keyboard plays. Chord and Scale work on either.");
        keysBox.onChange = [this] { if (! quiet && onKeysTarget) onKeysTarget (keysBox.getSelectedId() - 1); };
        addAndMakeVisible (keysBox);

        // Chord page.
        styleToolUiButton (chordOn);
        chordOn.setButtonText ("Off");
        chordOn.setTooltip ("Turn Chord on or off.");
        chordOn.onClick = [this] { settings.chordOn = chordOn.getToggleState(); emit(); };
        addChildComponent (chordOn);

        // The chord, its inversion, and the octave, each a drop-down.
        styleToolUiCombo (chordBox);

        for (int index = 0; index < midiChordCount; ++index)
            chordBox.addItem (midiChord (index).name, index + 1);

        chordBox.setTooltip ("The chord each key plays. In Scale and In Scale 7th stack thirds inside the Scale, so every chord stays in key.");
        chordBox.onChange = [this]
        {
            if (quiet)
                return;

            settings.chord = juce::jlimit (0, midiChordCount - 1, chordBox.getSelectedId() - 1);
            settings.chordOn = true;
            emit();
        };
        addChildComponent (chordBox);

        styleToolUiCombo (inversionBox);
        inversionBox.addItem ("Root position", 1);
        inversionBox.addItem ("1st inversion", 2);
        inversionBox.addItem ("2nd inversion", 3);
        inversionBox.addItem ("3rd inversion", 4);
        inversionBox.setTooltip ("Lifts the lowest notes up an octave, one at a time.");
        inversionBox.onChange = [this] { if (! quiet) { settings.inversion = juce::jlimit (0, 3, inversionBox.getSelectedId() - 1); emit(); } };
        addChildComponent (inversionBox);

        styleToolUiCombo (octaveBox);

        for (int octave = -2; octave <= 2; ++octave)
            octaveBox.addItem (octave == 0 ? juce::String ("Octave 0") : "Octave " + juce::String (octave > 0 ? "+" : "") + juce::String (octave), octave + 3);

        octaveBox.setTooltip ("Moves every key you play up or down by octaves, while Chord or Scale is on.");
        octaveBox.onChange = [this] { if (! quiet) { settings.octave = juce::jlimit (-2, 2, octaveBox.getSelectedId() - 3); emit(); } };
        addChildComponent (octaveBox);

        styleToolUiCombo (voicingBox);
        voicingBox.addItem ("Close", 1);
        voicingBox.addItem ("Open", 2);
        voicingBox.addItem ("Wide", 3);
        voicingBox.setTooltip ("Close keeps the chord tight. Open lifts the second note an octave. Wide drops the bottom note an octave.");
        voicingBox.onChange = [this] { if (! quiet) { settings.voicing = voicingBox.getSelectedId() - 1; emit(); } };
        addChildComponent (voicingBox);

        // Scale page.
        styleToolUiButton (scaleOn);
        scaleOn.setButtonText ("Off");
        scaleOn.setTooltip ("Turn Scale on or off.");
        scaleOn.onClick = [this] { settings.scaleOn = scaleOn.getToggleState(); emit(); };
        addChildComponent (scaleOn);

        styleToolUiCombo (keyBox);

        for (int key = 0; key < 12; ++key)
            keyBox.addItem (midiKeyName (key), key + 1);

        keyBox.setTooltip ("The key. The scale starts on this note.");
        keyBox.onChange = [this] { if (! quiet) { settings.key = keyBox.getSelectedId() - 1; emit(); } };
        addChildComponent (keyBox);

        styleToolUiCombo (scaleBox);

        for (int index = 0; index < midiScaleCount; ++index)
            scaleBox.addItem (midiScale (index).name, index + 1);

        scaleBox.setTooltip ("The scale or mode. Custom uses the notes you light below, or the notes you play while Learn is on.");
        scaleBox.onChange = [this] { if (! quiet) { settings.scale = scaleBox.getSelectedId() - 1; emit(); } };
        addChildComponent (scaleBox);

        styleToolUiCombo (snapBox);
        snapBox.addItem ("Nearest note", 1);
        snapBox.addItem ("Next note up", 2);
        snapBox.addItem ("Next note down", 3);
        snapBox.addItem ("Leave it out", 4);
        snapBox.setTooltip ("What happens to a key outside the scale: it moves to the nearest note, up, down, or makes no sound.");
        snapBox.onChange = [this] { if (! quiet) { settings.snap = snapBox.getSelectedId() - 1; emit(); } };
        addChildComponent (snapBox);

        for (int degree = 0; degree < 12; ++degree)
        {
            auto& button = noteButtons[degree];
            styleToolUiButton (button, false);
            button.setTooltip ("Light or clear this note of the scale. Changing a note switches the scale to Custom.");
            button.onClick = [this, degree] { toggleDegree (degree); };
            addChildComponent (button);
        }

        styleToolUiButton (learnButton);
        learnButton.setButtonText ("Learn");
        learnButton.setTooltip ("Play the notes of your own scale on any keyboard. Each note you play is added to Custom. Click again to stop.");
        learnButton.onClick = [this]
        {
            learning = learnButton.getToggleState();
            learningFlag.store (learning);

            for (auto& bits : heardNotes)
                bits.store (0);

            if (learning)
                startTimerHz (20);
            else
                stopTimer();

            if (learning)
            {
                learnedMask = 0;
                settings.scale = midiCustomScale;
                settings.scaleOn = true;
            }

            // Keys play as they are while Learn listens, then the new scale applies.
            emit();
        };
        addChildComponent (learnButton);

        // Map page.
        styleToolUiButton (mapButton);
        mapButton.setButtonText ("Map");
        mapButton.setTooltip ("Light every knob and slider. Click one, then move a knob, fader, or key on your MIDI device to link them. Right-click a lit control to unlink it. Click Map again, or press Escape, to finish.");
        mapButton.onClick = [this] { if (onMapMode) onMapMode (mapButton.getToggleState()); };
        addChildComponent (mapButton);

        styleToolUiButton (clearMapsButton, false);
        clearMapsButton.setButtonText ("Unmap all");
        clearMapsButton.setTooltip ("Remove every MIDI link.");
        clearMapsButton.onClick = [this] { if (onClearMaps) onClearMaps(); };
        addChildComponent (clearMapsButton);

        styleToolUiButton (recordArpButton);
        recordArpButton.setButtonText ("Record arp notes");
        recordArpButton.setTooltip ("On: when the piano roll records, it writes every note the arpeggio plays. Off: it writes only the keys you hold down, and the arp plays over them.");
        recordArpButton.onClick = [this] { if (onRecordArp) onRecordArp (recordArpButton.getToggleState()); };
        addAndMakeVisible (recordArpButton);

        styleToolUiLabel (mapNote, 12.5f);
        mapNote.setJustificationType (juce::Justification::topLeft);
        addChildComponent (mapNote);

        refresh();
        show (arpPage);
    }

    void adoptArp (juce::Component& arp)
    {
        arpComponent = &arp;
        addChildComponent (arp);
        show (page);
    }

    void adoptGrabber (juce::Component& grabber)
    {
        grabberComponent = &grabber;
        addChildComponent (grabber);
        show (page);
    }

    int shownPage() const { return page; }

    // The height of the shown page, not counting the Arp pattern creator.
    static constexpr int tabHeight = 32;

    void setSettings (const MidiFxSettings& next)
    {
        settings = next;
        refresh();
    }

    const MidiFxSettings& getSettings() const { return settings; }

    void setMapMode (bool on) { mapButton.setToggleState (on, juce::dontSendNotification); }

    // Devices off: Chord and Scale off, as their own buttons would.
    void switchOff()
    {
        if (chordOn.getToggleState())
            chordOn.triggerClick();

        if (scaleOn.getToggleState())
            scaleOn.triggerClick();
    }
    void setKeysTarget (int target)
    {
        quiet = true;
        keysBox.setSelectedId (target == 1 ? 2 : 1, juce::dontSendNotification);
        quiet = false;
    }
    void setRecordArp (bool on) { recordArpButton.setToggleState (on, juce::dontSendNotification); }

    void setMapSummary (const juce::String& text)
    {
        mapNote.setText (text, juce::dontSendNotification);
    }

    // Safe from any thread, the audio thread included: the note is only marked,
    // and the panel's timer adds it to the scale.
    void noteHeard (int note)
    {
        if (! learningFlag.load() || note < 0 || note > 127)
            return;

        heardNotes[note >> 5].fetch_or (1u << (note & 31));
    }

    // A note played anywhere while Learn is on adds it to the custom scale.
    void learnNote (int note)
    {
        if (! learning || note < 0 || note > 127)
            return;

        const int degree = (((note - settings.key) % 12) + 12) % 12;
        learnedMask |= 1 << degree;
        settings.customMask = learnedMask;
        settings.scale = midiCustomScale;
        emit();
    }

    bool isLearning() const { return learningFlag.load(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
        g.setColour (juce::Colour (0xff16181a));
        g.drawHorizontalLine (tabHeight - 2, 8.0f, (float) getWidth() - 8.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8, 0);
        auto tabs = area.removeFromTop (tabHeight).reduced (0, 3);

        for (auto& button : pageButtons)
        {
            button.setBounds (tabs.removeFromLeft (&button == &pageButtons[grabPage] ? 100 : 58));
            tabs.removeFromLeft (4);
        }

        // MIDI keys always play the Sampler now, so there is no choice to show.
        keysBox.setVisible (false);
        keysBox.setBounds ({});
        recordArpButton.setBounds (tabs.removeFromRight (juce::jmin (132, juce::jmax (0, tabs.getWidth()))));

        if (arpComponent != nullptr)
            arpComponent->setBounds (getLocalBounds().withTrimmedTop (tabHeight));

        if (grabberComponent != nullptr)
            grabberComponent->setBounds (getLocalBounds().withTrimmedTop (tabHeight));

        area.removeFromTop (4);

        // Chord
        {
            auto chord = area;
            auto top = chord.removeFromTop (26);
            chordOn.setBounds (top.removeFromLeft (44));
            top.removeFromLeft (8);
            chordBox.setBounds (top.removeFromLeft (130));
            top.removeFromLeft (8);
            voicingBox.setBounds (top.removeFromLeft (90));
            top.removeFromLeft (8);
            inversionBox.setBounds (top.removeFromLeft (130));
            top.removeFromLeft (8);
            octaveBox.setBounds (top.removeFromLeft (110));
        }

        // Scale
        {
            auto scale = area;
            auto top = scale.removeFromTop (26);
            scaleOn.setBounds (top.removeFromLeft (44));
            top.removeFromLeft (8);
            keyBox.setBounds (top.removeFromLeft (64));
            top.removeFromLeft (6);
            scaleBox.setBounds (top.removeFromLeft (170));
            top.removeFromLeft (6);
            snapBox.setBounds (top.removeFromLeft (140));
            scale.removeFromTop (8);
            auto notes = scale.removeFromTop (28);
            learnButton.setBounds (notes.removeFromRight (60));
            notes.removeFromRight (8);
            const int cellW = notes.getWidth() / 12;

            for (int degree = 0; degree < 12; ++degree)
                noteButtons[degree].setBounds (notes.getX() + degree * cellW, notes.getY(), cellW - 3, notes.getHeight());
        }

        // Map
        {
            auto map = area;
            auto top = map.removeFromTop (26);
            mapButton.setBounds (top.removeFromLeft (64));
            top.removeFromLeft (8);
            clearMapsButton.setBounds (top.removeFromLeft (84));
            map.removeFromTop (6);
            mapNote.setBounds (map);
        }
    }

    void show (int next)
    {
        page = juce::jlimit (0, pageCount - 1, next);

        for (int index = 0; index < pageCount; ++index)
            pageButtons[index].setToggleState (index == page, juce::dontSendNotification);

        if (arpComponent != nullptr)
            arpComponent->setVisible (page == arpPage);

        if (grabberComponent != nullptr)
            grabberComponent->setVisible (page == grabPage);

        chordOn.setVisible (page == chordPage);
        voicingBox.setVisible (page == chordPage);
        chordBox.setVisible (page == chordPage);
        inversionBox.setVisible (page == chordPage);
        octaveBox.setVisible (page == chordPage);

        for (auto* item : std::initializer_list<juce::Component*> { &scaleOn, &keyBox, &scaleBox, &snapBox, &learnButton })
            item->setVisible (page == scalePage);

        for (auto& button : noteButtons)
            button.setVisible (page == scalePage);

        // Only the arpeggio uses it, so it shows on the Arp page.
        recordArpButton.setVisible (page == arpPage);
        mapButton.setVisible (page == mapPage);
        clearMapsButton.setVisible (page == mapPage);
        mapNote.setVisible (page == mapPage);
        resized();

        if (onLayout)
            onLayout();
    }

private:
    void timerCallback() override
    {
        for (int word = 0; word < 4; ++word)
        {
            const auto bits = heardNotes[word].exchange (0);

            for (int bit = 0; bit < 32; ++bit)
                if ((bits & (1u << bit)) != 0)
                    learnNote (word * 32 + bit);
        }
    }

    void toggleDegree (int degree)
    {
        int mask = settings.scaleMask();
        mask ^= 1 << degree;
        settings.customMask = mask & 0xfff;
        settings.scale = midiCustomScale;
        settings.scaleOn = true;
        emit();
    }

    void emit()
    {
        refresh();

        if (onSettings)
            onSettings (settings);
    }

    void refresh()
    {
        quiet = true;
        chordOn.setToggleState (settings.chordOn, juce::dontSendNotification);
        chordOn.setButtonText (settings.chordOn ? "On" : "Off");

        chordBox.setSelectedId (settings.chord + 1, juce::dontSendNotification);
        inversionBox.setSelectedId (settings.inversion + 1, juce::dontSendNotification);
        octaveBox.setSelectedId (settings.octave + 3, juce::dontSendNotification);
        voicingBox.setSelectedId (settings.voicing + 1, juce::dontSendNotification);
        scaleOn.setToggleState (settings.scaleOn, juce::dontSendNotification);
        scaleOn.setButtonText (settings.scaleOn ? "On" : "Off");
        keyBox.setSelectedId (settings.key + 1, juce::dontSendNotification);
        scaleBox.setSelectedId (settings.scale + 1, juce::dontSendNotification);
        snapBox.setSelectedId (settings.snap + 1, juce::dontSendNotification);
        const int mask = settings.scaleMask();

        for (int degree = 0; degree < 12; ++degree)
        {
            noteButtons[degree].setButtonText (midiKeyName (settings.key + degree));
            noteButtons[degree].setToggleState ((mask & (1 << degree)) != 0, juce::dontSendNotification);
        }

        quiet = false;
    }

    MidiFxSettings settings;
    juce::Component* arpComponent = nullptr;
    juce::Component* grabberComponent = nullptr;
    int page = arpPage;
    bool quiet = false;
    bool learning = false;
    std::atomic<bool> learningFlag { false };
    std::atomic<juce::uint32> heardNotes[4] {};
    int learnedMask = 0;
    juce::TextButton pageButtons[pageCount];
    juce::ComboBox keysBox;
    juce::TextButton chordOn;
    juce::ComboBox chordBox, inversionBox, octaveBox;
    juce::ComboBox voicingBox;
    juce::TextButton scaleOn;
    juce::ComboBox keyBox, scaleBox, snapBox;
    juce::TextButton noteButtons[12];
    juce::TextButton learnButton;
    juce::TextButton mapButton, clearMapsButton, recordArpButton;
    juce::Label mapNote;
};
