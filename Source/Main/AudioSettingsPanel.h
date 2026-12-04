#pragma once

// Included by MainShared.h, which brings in what this needs first.

class AudioSettingsPanel : public juce::Component,
                           private juce::ChangeListener
{
public:
    explicit AudioSettingsPanel (MainComponent& ownerIn)
        : owner (ownerIn)
    {
        owner.audioSettingsPanel = this;
        owner.deviceManager.addChangeListener (this);

        const auto addLabel = [] (juce::Label& label, const juce::String& text)
        {
            label.setText (text, juce::dontSendNotification);
            label.setFont (juce::FontOptions (14.5f));
            label.setJustificationType (juce::Justification::centredLeft);
            label.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
            label.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        };

        addLabel (driverLabel, "Driver");
        addLabel (outputLabel, "Output");
        addLabel (inputLabel, "Input");
        addLabel (rateLabel, "Sample rate");
        addLabel (bufferLabel, "Buffer");

        for (auto* box : { &driverBox, &outputBox, &rateBox, &bufferBox })
            addAndMakeVisible (*box);

        addAndMakeVisible (inputBox);

        for (auto* label : { &driverLabel, &outputLabel, &inputLabel, &rateLabel, &bufferLabel })
            addAndMakeVisible (*label);

        driverBox.onChange = [this]
        {
            if (updating)
                return;

            owner.applyAudioDriver (driverBox.getText());
            refresh();
        };
        outputBox.onChange = [this]
        {
            if (updating)
                return;

            if (owner.asioActive())
                owner.applyAsioOutput (outputBox.getSelectedId() - 1);
            else
            {
                const auto name = outputBox.getSelectedId() <= 1 ? juce::String() : outputBox.getText();
                owner.restartPlayback (true, name, false, 0.0, false, 0);
            }

            refresh();
        };
        inputBox.onChange = [this]
        {
            if (updating)
                return;

            owner.setPreferredInput (inputBox.getSelectedId() <= 1 ? juce::String() : inputBox.getText());
        };
        inputBox.onBeforeShow = [this] { refresh(); };
        owner.wireInputMenu (inputBox);
        rateBox.onChange = [this]
        {
            if (updating)
                return;

            const int index = rateBox.getSelectedId() - 1;

            if (juce::isPositiveAndBelow (index, (int) rates.size()))
                owner.restartPlayback (false, {}, true, rates[(size_t) index], false, 0);

            refresh();
        };
        bufferBox.onChange = [this]
        {
            if (updating)
                return;

            const int index = bufferBox.getSelectedId() - 1;

            if (juce::isPositiveAndBelow (index, (int) buffers.size()))
                owner.restartPlayback (false, {}, false, 0.0, true, buffers[(size_t) index]);

            refresh();
        };

        setSize (540, 440);
        setWantsKeyboardFocus (true);
        refresh();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (&owner)]
            {
                if (safe != nullptr)
                    safe->closeAudioSettings();
            });
            return true;
        }

        return false;
    }

    ~AudioSettingsPanel() override
    {
        owner.deviceManager.removeChangeListener (this);

        if (owner.audioSettingsPanel == this)
            owner.audioSettingsPanel = nullptr;
    }

    void refresh()
    {
        updating = true;
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        owner.deviceManager.getAudioDeviceSetup (setup);

        driverBox.clear (juce::dontSendNotification);
        auto driverId = 1;
        auto driverSelected = 1;
        const auto currentType = owner.deviceManager.getCurrentAudioDeviceType();

        for (auto* type : owner.deviceManager.getAvailableDeviceTypes())
        {
            if (type == nullptr)
                continue;

            driverBox.addItem (type->getTypeName(), driverId);

            if (type->getTypeName() == currentType)
                driverSelected = driverId;

            ++driverId;
        }

        driverBox.setSelectedId (driverSelected, juce::dontSendNotification);

        auto* deviceType = owner.deviceManager.getCurrentDeviceTypeObject();
        juce::StringArray outputs;

        if (deviceType != nullptr)
        {
            deviceType->scanForDevices();
            outputs = deviceType->getDeviceNames (false);
        }

        const auto addNames = [] (juce::ComboBox& box, const juce::StringArray& names, const juce::String& first, const juce::String& selectedName)
        {
            box.clear (juce::dontSendNotification);
            box.addItem (first, 1);
            auto id = 2;
            auto selected = selectedName.isEmpty() ? 1 : 0;

            for (const auto& name : names)
            {
                box.addItem (name, id);

                if (name == selectedName)
                    selected = id;

                ++id;
            }

            if (selected == 0 && selectedName.isNotEmpty())
            {
                box.addItem (selectedName, id);
                selected = id;
            }

            if (selected <= 0)
                selected = 1;

            box.setSelectedId (selected, juce::dontSendNotification);
        };

        if (owner.asioActive())
        {
            owner.rebuildAsioChoices();
            outputBox.clear (juce::dontSendNotification);

            for (int i = 0; i < (int) owner.outputChoices.size(); ++i)
                outputBox.addItem (owner.outputChoices[(size_t) i].label, i + 1);

            const int outputIndex = owner.activeAsioOutputIndex();

            if (outputIndex >= 0)
                outputBox.setSelectedId (outputIndex + 1, juce::dontSendNotification);
        }
        else
            addNames (outputBox, outputs, "Windows default", setup.outputDeviceName);

        owner.fillInputBox (inputBox);

        auto* device = owner.deviceManager.getCurrentAudioDevice();
        rates.clear();
        buffers.clear();
        rateBox.clear (juce::dontSendNotification);
        bufferBox.clear (juce::dontSendNotification);

        if (device != nullptr)
        {
            const auto availableRates = device->getAvailableSampleRates();
            const auto availableBuffers = device->getAvailableBufferSizes();

            for (int i = 0; i < availableRates.size(); ++i)
                rates.push_back (availableRates[i]);

            for (int i = 0; i < availableBuffers.size(); ++i)
                buffers.push_back (availableBuffers[i]);
        }

        const auto currentRate = device != nullptr ? device->getCurrentSampleRate() : setup.sampleRate;
        const auto currentBuffer = device != nullptr ? device->getCurrentBufferSizeSamples() : setup.bufferSize;

        if (rates.empty() && currentRate > 0.0)
            rates.push_back (currentRate);

        if (buffers.empty() && currentBuffer > 0)
            buffers.push_back (currentBuffer);

        auto bestRate = 0;
        auto bestDiff = 1.0e12;

        for (int i = 0; i < (int) rates.size(); ++i)
        {
            rateBox.addItem (juce::String (juce::roundToInt (rates[(size_t) i])) + " Hz", i + 1);
            const auto diff = std::abs (rates[(size_t) i] - currentRate);

            if (bestRate == 0 || diff < bestDiff)
            {
                bestDiff = diff;
                bestRate = i + 1;
            }
        }

        if (bestRate > 0)
            rateBox.setSelectedId (bestRate, juce::dontSendNotification);

        auto bestBuffer = 0;
        auto bufferDiff = 1000000;

        for (int i = 0; i < (int) buffers.size(); ++i)
        {
            bufferBox.addItem (juce::String (buffers[(size_t) i]) + " samples", i + 1);
            const auto diff = std::abs (buffers[(size_t) i] - currentBuffer);

            if (bestBuffer == 0 || diff < bufferDiff)
            {
                bufferDiff = diff;
                bestBuffer = i + 1;
            }
        }

        if (bestBuffer > 0)
            bufferBox.setSelectedId (bestBuffer, juce::dontSendNotification);

        updating = false;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (14.5f));
        g.drawFittedText ("Windows Audio shares the card with other programs. Use it to listen while other apps play.\n\n"
                          "ASIO, or Windows Audio exclusive, gives this app the interface. That is the steadier clock for a microphone or line recording. DirectSound is the older DirectX path.\n\n"
                          "A web page is captured in the browser, before it reaches the card. The page still plays through the Windows default device. Exclusive and ASIO can take the card from the browser when Windows is using that same card. Windows Audio lists each pair, such as Out 1-2 (MOTU M Series). ASIO lists that interface's own inputs and outputs with the interface name on each one. A driver whose hardware is not connected stays off the list.",
                          noteArea, juce::Justification::topLeft, 12);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16, 14);
        noteArea = area.removeFromBottom (188);
        area.removeFromBottom (10);

        const auto row = [&area] (juce::Label& label, juce::ComboBox& box)
        {
            auto line = area.removeFromTop (32);
            label.setBounds (line.removeFromLeft (108));
            line.removeFromLeft (8);
            box.setBounds (line);
            area.removeFromTop (8);
        };

        row (driverLabel, driverBox);
        row (outputLabel, outputBox);
        row (inputLabel, inputBox);
        row (rateLabel, rateBox);
        row (bufferLabel, bufferBox);
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        refresh();
    }

    MainComponent& owner;
    juce::Label driverLabel, outputLabel, inputLabel, rateLabel, bufferLabel;
    juce::ComboBox driverBox, outputBox, rateBox, bufferBox;
    MainComponent::PlaybackCombo inputBox;
    std::vector<double> rates;
    std::vector<int> buffers;
    juce::Rectangle<int> noteArea;
    bool updating = false;
};

class AudioSettingsWindow : public juce::DocumentWindow
{
public:
    AudioSettingsWindow (MainComponent& ownerIn, AudioSettingsPanel* panel, juce::LookAndFeel* feel)
        : juce::DocumentWindow ("Audio settings", juce::Colours::black, juce::DocumentWindow::closeButton),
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
                safe->closeAudioSettings();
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

