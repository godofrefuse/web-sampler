#pragma once

// Included by MainShared.h, which brings in what this needs first.

class MidiCatch : public juce::MidiInputCallback
{
public:
    explicit MidiCatch (MainComponent& ownerIn) : owner (ownerIn) {}

    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message) override
    {
        owner.handleMidi (message);
    }

private:
    MainComponent& owner;
};

class MidiPanel : public juce::Component
{
public:
    explicit MidiPanel (MainComponent& ownerIn) : owner (ownerIn)
    {
        owner.midiPanel = this;
        setOpaque (true);
        setWantsKeyboardFocus (true);

        auto caption = [] (juce::Label& label, const juce::String& text)
        {
            label.setText (text, juce::dontSendNotification);
            label.setFont (juce::FontOptions (14.5f));
            label.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
            label.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
            label.setJustificationType (juce::Justification::centredLeft);
        };

        caption (deviceCaption, "Device");
        caption (tapCaption, "Tap tempo");
        caption (drumCaption, "Drum rack");
        caption (keysCaption, "Keyboard");
        addAndMakeVisible (deviceCaption);
        addAndMakeVisible (tapCaption);
        addAndMakeVisible (drumCaption);
        addAndMakeVisible (keysCaption);

        deviceBox.onChange = [this]
        {
            if (updating)
                return;

            const int id = deviceBox.getSelectedId();
            owner.openMidiDevice (id <= 1 || id - 2 >= (int) devices.size() ? juce::String() : devices[(size_t) (id - 2)].identifier, true);
        };
        addAndMakeVisible (deviceBox);

        tapNote.setFont (juce::FontOptions (14.5f));
        tapNote.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
        tapNote.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        drumNote.setFont (juce::FontOptions (14.5f));
        drumNote.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
        drumNote.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (tapNote);
        addAndMakeVisible (drumNote);

        auto style = [] (juce::TextButton& button)
        {
            button.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0c0c0c));
            button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff22282a));
            button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe7e9ea));
            button.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
            button.setMouseClickGrabsKeyboardFocus (false);
            button.setClickingTogglesState (true);
        };

        style (tapLearn);
        style (drumLearn);
        tapLearn.onClick = [this] { owner.armMidiLearn (tapLearn.getToggleState() ? 1 : 0); refresh(); };
        drumLearn.onClick = [this] { owner.armMidiLearn (drumLearn.getToggleState() ? 2 : 0); refresh(); };
        addAndMakeVisible (tapLearn);
        addAndMakeVisible (drumLearn);

        drums.setButtonText ("On");
        keys.setButtonText ("On");
        drums.setClickingTogglesState (true);
        keys.setClickingTogglesState (true);
        drums.setMouseClickGrabsKeyboardFocus (false);
        keys.setMouseClickGrabsKeyboardFocus (false);
        drums.onClick = [this] { owner.midiDrumsOn.store (drums.getToggleState()); owner.storeMidi(); };
        keys.onClick = [this] { owner.midiKeysOn.store (keys.getToggleState()); owner.storeMidi(); };
        addAndMakeVisible (drums);
        addAndMakeVisible (keys);

        hint.setText ("Tap uses one key. The drum rack uses that key and the next 15. Other notes play the keyboard.", juce::dontSendNotification);
        hint.setFont (juce::FontOptions (13.5f));
        hint.setColour (juce::Label::textColourId, juce::Colour (0xff6e7681));
        hint.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        hint.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (hint);
        setSize (460, 248);
        refresh();
    }

    ~MidiPanel() override
    {
        if (owner.midiPanel == this)
            owner.midiPanel = nullptr;
    }

    void refresh()
    {
        updating = true;
        devices = juce::MidiInput::getAvailableDevices();
        deviceBox.clear (juce::dontSendNotification);
        deviceBox.addItem ("None", 1);
        int selected = 1;

        for (int index = 0; index < devices.size(); ++index)
        {
            deviceBox.addItem (devices[(size_t) index].name, index + 2);

            if (devices[(size_t) index].identifier == owner.midiDeviceId)
                selected = index + 2;
        }

        deviceBox.setSelectedId (selected, juce::dontSendNotification);
        tapNote.setText (owner.keyboard.midiNoteName (owner.midiTapNote.load()), juce::dontSendNotification);
        const int base = owner.midiDrumBase.load();
        drumNote.setText (owner.keyboard.midiNoteName (base) + "  to  " + owner.keyboard.midiNoteName (juce::jmin (127, base + 15)),
                          juce::dontSendNotification);
        const int learn = owner.midiLearn.load();
        tapLearn.setButtonText (learn == 1 ? "Listening" : "Learn");
        drumLearn.setButtonText (learn == 2 ? "Listening" : "Learn");
        tapLearn.setToggleState (learn == 1, juce::dontSendNotification);
        drumLearn.setToggleState (learn == 2, juce::dontSendNotification);
        drums.setToggleState (owner.midiDrumsOn.load(), juce::dontSendNotification);
        keys.setToggleState (owner.midiKeysOn.load(), juce::dontSendNotification);
        updating = false;
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16, 14);
        auto row = area.removeFromTop (28);
        deviceCaption.setBounds (row.removeFromLeft (88));
        deviceBox.setBounds (row);
        area.removeFromTop (12);
        row = area.removeFromTop (28);
        tapCaption.setBounds (row.removeFromLeft (88));
        tapLearn.setBounds (row.removeFromRight (96));
        row.removeFromRight (8);
        tapNote.setBounds (row);
        area.removeFromTop (8);
        row = area.removeFromTop (28);
        drumCaption.setBounds (row.removeFromLeft (88));
        drumLearn.setBounds (row.removeFromRight (96));
        row.removeFromRight (8);
        drums.setBounds (row.removeFromRight (52));
        row.removeFromRight (8);
        drumNote.setBounds (row);
        area.removeFromTop (8);
        row = area.removeFromTop (28);
        keysCaption.setBounds (row.removeFromLeft (88));
        keys.setBounds (row.removeFromLeft (52));
        area.removeFromTop (16);
        hint.setBounds (area);
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            owner.closeMidi();
            return true;
        }

        return false;
    }

private:
    MainComponent& owner;
    juce::Array<juce::MidiDeviceInfo> devices;
    juce::Label deviceCaption, tapCaption, drumCaption, keysCaption, tapNote, drumNote, hint;
    juce::ComboBox deviceBox;
    juce::TextButton tapLearn { "Learn" }, drumLearn { "Learn" };
    juce::ToggleButton drums { "On" }, keys { "On" };
    bool updating = false;
};

class MidiWindow : public juce::DocumentWindow
{
public:
    MidiWindow (MainComponent& ownerIn, MidiPanel* panel, juce::LookAndFeel* feel)
        : juce::DocumentWindow ("MIDI", juce::Colours::black, juce::DocumentWindow::closeButton),
          owner (ownerIn)
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (32);
        setResizable (false, false);
        setLookAndFeel (feel);
        setColour (juce::DocumentWindow::backgroundColourId, juce::Colours::black);
        setColour (juce::DocumentWindow::textColourId, juce::Colour (0xffe7e9ea));
        setContentOwned (panel, true);
        centreAroundComponent (&owner, getWidth(), getHeight());
    }

    void closeButtonPressed() override
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (&owner)]
        {
            if (safe != nullptr)
                safe->closeMidi();
        });
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            closeButtonPressed();
            return true;
        }

        return juce::DocumentWindow::keyPressed (key);
    }

private:
    MainComponent& owner;
};

