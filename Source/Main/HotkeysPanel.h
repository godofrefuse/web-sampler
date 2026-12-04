#pragma once

// Included by MainShared.h, which brings in what this needs first.

// Options > Hotkeys: every shortcut, each one changeable. The wave's mouse controls first
// (zoom and move the view), then the keyboard shortcuts by where they work. Click a row and
// press the key (or click or scroll, for the mouse ones); right-click a row for its default or
// for no key. "Ctrl" is "Cmd" on a Mac.
class HotkeysPanel : public juce::Component
{
public:
    explicit HotkeysPanel (MainComponent& ownerIn)
        : owner (ownerIn), rows (*this)
    {
        owner.hotkeysPanel = this;
        setOpaque (true);
        setWantsKeyboardFocus (true);

        addAndMakeVisible (resetButton);
        resetButton.setColour (juce::TextButton::buttonColourId, juce::Colours::black);
        resetButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe7e9ea));
        resetButton.setTooltip ("Every shortcut back to its default.");
        resetButton.onClick = [this]
        {
            disarm();
            owner.resetWaveKeys();
            refresh();
        };

        // The rows: a heading wherever the group changes.
        entries.push_back ({ headingRow, -1, "The wave (mouse)" });

        for (int which = 0; which < 3; ++which)
            entries.push_back ({ mouseRow, which, {} });

        juce::String group;

        for (int action = 0; action < MainComponent::hotkeyCount; ++action)
        {
            if (group != MainComponent::hotkeyGroup (action))
            {
                group = MainComponent::hotkeyGroup (action);
                entries.push_back ({ headingRow, -1, group });
            }

            entries.push_back ({ keyRow, action, {} });
        }

        rows.setSize (520, (int) entries.size() * rowH + 8);
        view.setViewedComponent (&rows, false);
        view.setScrollBarsShown (true, false);
        view.setScrollBarThickness (8);
        addAndMakeVisible (view);

        setSize (560, 720);
    }

    ~HotkeysPanel() override
    {
        if (owner.hotkeysPanel == this)
            owner.hotkeysPanel = nullptr;
    }

    void refresh()
    {
        repaint();
        rows.repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (14.5f));
        const auto prompt = armedKey >= 0  ? juce::String ("Press the key to use, with Ctrl, Shift, or Alt if you like. Escape cancels.")
                          : armedMouse >= 2 ? juce::String ("Click the mouse button to use, with Ctrl, Shift, or Alt if you like. Escape cancels.")
                          : armedMouse >= 0 ? juce::String ("Scroll the mouse wheel or click a button, with Ctrl, Shift, or Alt if you like. Escape cancels.")
                                            : juce::String ("Click a shortcut to change it. Right-click it for its default, or for no key.");
        g.drawFittedText (prompt, 16, 10, getWidth() - 32, 40, juce::Justification::topLeft, 2);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        area.removeFromTop (52);
        resetButton.setBounds (area.removeFromBottom (44).withTrimmedLeft (16).withTrimmedBottom (10).withWidth (88));
        view.setBounds (area);
        rows.setSize (view.getMaximumVisibleWidth(), rows.getHeight());
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (armedKey < 0 && armedMouse < 0)
            return false;

        if (key == juce::KeyPress::escapeKey)
        {
            disarm();
            refresh();
            return true;
        }

        if (armedKey >= 0)
        {
            const int action = armedKey;
            disarm();
            owner.assignHotkey (action, key);
            refresh();
        }

        return true;
    }

private:
    enum RowKind { headingRow, mouseRow, keyRow };

    struct Entry
    {
        RowKind kind;
        int index;
        juce::String title;
    };

    static constexpr int rowH = 32;

    // The scrolled list. Its clicks and wheel go to the panel while a mouse control is being set.
    struct Rows : public juce::Component
    {
        explicit Rows (HotkeysPanel& panelIn) : panel (panelIn) {}

        void paint (juce::Graphics& g) override { panel.paintRows (g); }
        void mouseMove (const juce::MouseEvent& event) override { panel.hoverAt (event.getPosition()); }
        void mouseExit (const juce::MouseEvent&) override { panel.hoverAt ({ -1, -1 }); }
        void mouseDown (const juce::MouseEvent& event) override { panel.rowsClicked (event); }

        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            if (! panel.rowsWheel (event, wheel))
                juce::Component::mouseWheelMove (event, wheel);
        }

        HotkeysPanel& panel;
    };

    juce::Rectangle<int> keyBox (int entry) const
    {
        return { 270, entry * rowH + 3, rows.getWidth() - 286, rowH - 6 };
    }

    int entryAt (juce::Point<int> position) const
    {
        const int entry = position.y / rowH;

        if (position.y < 0 || ! juce::isPositiveAndBelow (entry, (int) entries.size()))
            return -1;

        return entries[(size_t) entry].kind == headingRow ? -1 : entry;
    }

    juce::String nameOf (const Entry& entry) const
    {
        if (entry.kind == mouseRow)
        {
            static const char* const names[] = { "Zoom in", "Zoom out", "Move the view" };
            return names[juce::jlimit (0, 2, entry.index)];
        }

        return MainComponent::hotkeyName (entry.index);
    }

    juce::String keyOf (const Entry& entry) const
    {
        if (entry.kind == mouseRow)
        {
            const juce::String* keys[] = { &owner.waveZoomInKey, &owner.waveZoomOutKey, &owner.wavePanKey };
            return owner.waveKeyLabel (*keys[juce::jlimit (0, 2, entry.index)]);
        }

        return owner.hotkeyLabel (entry.index);
    }

    bool isArmed (const Entry& entry) const
    {
        return (entry.kind == mouseRow && armedMouse == entry.index) || (entry.kind == keyRow && armedKey == entry.index);
    }

    void paintRows (juce::Graphics& g)
    {
        g.fillAll (juce::Colours::black);

        for (int i = 0; i < (int) entries.size(); ++i)
        {
            const auto& entry = entries[(size_t) i];
            const int y = i * rowH;

            if (entry.kind == headingRow)
            {
                g.setColour (juce::Colour (0xffe7e9ea));
                g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
                g.drawText (entry.title, 16, y + 8, rows.getWidth() - 32, rowH - 8, juce::Justification::centredLeft);
                continue;
            }

            const auto box = keyBox (i);
            const bool listening = isArmed (entry);

            if (listening || hover == i)
            {
                g.setColour (juce::Colour (0xff1a1a1a));
                g.fillRect (box);
            }

            if (listening)
            {
                g.setColour (juce::Colour (0xffe7e9ea));
                g.drawRect (box, 1);
            }

            g.setFont (juce::FontOptions (14.5f));
            g.setColour (juce::Colour (0xff9197a1));
            g.drawText (nameOf (entry), 24, y, 240, rowH, juce::Justification::centredLeft, true);
            const auto key = listening ? juce::String ("...") : keyOf (entry);
            g.setColour (key == "None" ? juce::Colour (0xff6e7681) : juce::Colour (0xffe7e9ea));
            g.drawText (key, box.getX() + 8, y, box.getWidth() - 16, rowH, juce::Justification::centredLeft, true);
        }
    }

    void hoverAt (juce::Point<int> position)
    {
        const int next = entryAt (position);

        if (next == hover)
            return;

        hover = next;
        rows.setMouseCursor (hover >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        rows.repaint();
    }

    void rowsClicked (const juce::MouseEvent& event)
    {
        // A mouse control waiting: this click is it.
        if (armedMouse >= 0 && ! event.mods.isPopupMenu())
        {
            const int which = armedMouse;
            disarm();
            owner.assignWaveKey (which, event);
            refresh();
            return;
        }

        const int entry = entryAt (event.getPosition());

        if (entry < 0)
        {
            disarm();
            refresh();
            return;
        }

        const auto& picked = entries[(size_t) entry];

        if (event.mods.isPopupMenu())
        {
            disarm();
            showRowMenu (picked);
            return;
        }

        disarm();

        if (picked.kind == mouseRow)
            armedMouse = picked.index;
        else
            armedKey = picked.index;

        grabKeyboardFocus();
        refresh();
    }

    bool rowsWheel (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
    {
        // Only Zoom in and Zoom out take the wheel; otherwise it scrolls the list.
        if (wheel.isInertial || armedMouse < 0 || armedMouse > 1)
            return false;

        const float up = wheel.isReversed ? -wheel.deltaY : wheel.deltaY;

        if (std::abs (up) < 0.2f)
            return true;

        const int which = armedMouse;
        disarm();
        owner.assignWaveWheel (which, event, up);
        refresh();
        return true;
    }

    void showRowMenu (const Entry& entry)
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel (&getLookAndFeel());

        if (entry.kind == mouseRow)
        {
            menu.addItem (1, "Back to the default");
        }
        else
        {
            const auto fallback = MainComponent::hotkeyDefault (entry.index);
            menu.addItem (1, fallback.isEmpty() ? juce::String ("Back to the default (none)")
                                                : "Back to the default (" + owner.editKeyLabel (fallback) + ")");
            menu.addItem (2, "No key", owner.hotkeys[entry.index].isNotEmpty());
        }

        menu.showMenuAsync (juce::PopupMenu::Options(),
                            [safe = juce::Component::SafePointer<HotkeysPanel> (this), entry] (int result)
        {
            if (safe == nullptr || result <= 0)
                return;

            if (entry.kind == mouseRow)
            {
                static const char* const defaults[] = { "command+wheelup", "command+wheeldown", "middle" };
                safe->owner.storeWaveBinding (entry.index, defaults[juce::jlimit (0, 2, entry.index)]);
            }
            else
            {
                safe->owner.setHotkey (entry.index, result == 1 ? MainComponent::hotkeyDefault (entry.index) : juce::String());
            }

            safe->refresh();
        });
    }

    void disarm()
    {
        armedKey = -1;
        armedMouse = -1;
    }

    MainComponent& owner;
    Rows rows;
    juce::Viewport view;
    juce::TextButton resetButton { "Reset all" };
    std::vector<Entry> entries;
    int armedKey = -1;
    int armedMouse = -1;
    int hover = -1;
};

class HotkeysWindow : public juce::DocumentWindow
{
public:
    HotkeysWindow (MainComponent& ownerIn, HotkeysPanel* panel, juce::LookAndFeel* feel)
        : juce::DocumentWindow ("Hotkeys", juce::Colours::black, juce::DocumentWindow::closeButton),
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
                safe->closeHotkeys();
        });
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey && owner.hotkeysPanel != nullptr)
        {
            owner.hotkeysPanel->refresh();
        }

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

