#pragma once

#include "Accents.h"
#include "ToolUi.h"
#include <JuceHeader.h>
#include <array>
#include <functional>
#include <memory>

// Options > Colors. One row per colour: the colour now, the quick picks,
// Custom for any colour, and Default. Changes show at once and are kept.
class ColorsPanel : public juce::Component
{
public:
    // Called after a colour changes, so the app can keep it and repaint.
    std::function<void (Accents::Slot)> onChanged;

    ColorsPanel()
    {
        for (int index = 0; index < Accents::slotCount; ++index)
        {
            // The pen keeps the buttons' own colour; it has no row.
            if (index == Accents::pen)
                continue;

            auto row = std::make_unique<Row>();
            const auto slot = (Accents::Slot) index;
            styleToolUiLabel (row->name, 13.5f, true);
            row->name.setText (Accents::names[index], juce::dontSendNotification);
            addAndMakeVisible (row->name);
            addAndMakeVisible (row->shown);

            for (const auto& choice : Accents::choices)
            {
                auto* pick = row->picks.add (new Swatch (juce::Colour (choice.argb), choice.name));
                pick->onClick = [this, slot, colour = juce::Colour (choice.argb)] { choose (slot, colour); };
                addAndMakeVisible (pick);
            }

            styleToolUiButton (row->custom, false);
            row->custom.setTooltip ("Pick any colour.");
            row->custom.onClick = [this, slot, button = &row->custom] { openPicker (slot, *button); };
            addAndMakeVisible (row->custom);
            styleToolUiButton (row->reset, false);
            row->reset.setTooltip ("Back to this colour's default.");
            row->reset.onClick = [this, slot] { choose (slot, juce::Colour (Accents::defaults[slot])); };
            addAndMakeVisible (row->reset);
            rows[(size_t) index] = std::move (row);
        }

        styleToolUiLabel (hint, 12.5f, false);
        hint.setText ("Seq Hits is the sequencer's steps; piano notes stay grey. Playhead is the line over the wave. "
                      "EQ / Spectrum is the live analyzer. Tuner also colours Auto-Tune and the first Harmonizer voice.",
                      juce::dontSendNotification);
        hint.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (hint);
        styleToolUiButton (resetAll, false);
        resetAll.onClick = [this]
        {
            for (int index = 0; index < Accents::slotCount; ++index)
                if (index != Accents::pen)
                    choose ((Accents::Slot) index, juce::Colour (Accents::defaults[index]));
        };
        addAndMakeVisible (resetAll);
        refresh();
        setSize (600, 44 + (Accents::slotCount - 1) * 40 + 56 + 40);
    }

    void refresh()
    {
        for (int index = 0; index < Accents::slotCount; ++index)
        {
            if (rows[(size_t) index] == nullptr)
                continue;

            auto& row = *rows[(size_t) index];
            const auto colour = Accents::get ((Accents::Slot) index);
            row.shown.colour = colour;
            row.shown.repaint();
            row.reset.setEnabled (colour.getARGB() != Accents::defaults[index]);

            for (auto* pick : row.picks)
                pick->setToggleState (pick->colour.getARGB() == colour.getARGB(), juce::dontSendNotification);
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16, 14);

        for (auto& row : rows)
        {
            if (row == nullptr)
                continue;

            auto line = area.removeFromTop (30);
            area.removeFromTop (10);
            row->name.setBounds (line.removeFromLeft (130));
            row->shown.setBounds (line.removeFromLeft (44).reduced (2));
            line.removeFromLeft (14);

            for (auto* pick : row->picks)
            {
                pick->setBounds (line.removeFromLeft (30).reduced (2));
                line.removeFromLeft (6);
            }

            line.removeFromLeft (8);
            row->custom.setBounds (line.removeFromLeft (86));
            line.removeFromLeft (6);
            row->reset.setBounds (line.removeFromLeft (76));
        }

        area.removeFromTop (4);
        hint.setBounds (area.removeFromTop (44));
        area.removeFromTop (8);
        resetAll.setBounds (area.removeFromTop (28).removeFromRight (96));
    }

private:
    // The colour a row has now, as a filled box.
    struct Shown : public juce::Component
    {
        juce::Colour colour;

        void paint (juce::Graphics& g) override
        {
            auto box = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (colour);
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (juce::Colour (0xff3a4046));
            g.drawRoundedRectangle (box, 4.0f, 1.0f);
        }
    };

    // A quick pick. A ring marks the one in use.
    struct Swatch : public juce::Button
    {
        Swatch (juce::Colour colourIn, const juce::String& name) : juce::Button (name), colour (colourIn)
        {
            setTooltip (name);
            setMouseClickGrabsKeyboardFocus (false);
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto box = getLocalBounds().toFloat().reduced (2.0f);
            g.setColour (colour.withMultipliedBrightness (down ? 0.8f : 1.0f));
            g.fillEllipse (box);

            if (getToggleState() || over)
            {
                g.setColour (getToggleState() ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff9197a1));
                g.drawEllipse (getLocalBounds().toFloat().reduced (0.75f), 1.5f);
            }
        }

        juce::Colour colour;
    };

    struct Row
    {
        juce::Label name;
        Shown shown;
        juce::OwnedArray<Swatch> picks;
        juce::TextButton custom { "Custom" };
        juce::TextButton reset { "Default" };
    };

    // Any colour, from a colour square and hue strip under the Custom button.
    struct Picker : public juce::ColourSelector,
                    private juce::ChangeListener
    {
        Picker (juce::Colour start, std::function<void (juce::Colour)> pickedIn)
            : juce::ColourSelector (juce::ColourSelector::showColourAtTop | juce::ColourSelector::showColourspace
                                    | juce::ColourSelector::editableColour),
              picked (std::move (pickedIn))
        {
            setCurrentColour (start.withAlpha (1.0f), juce::dontSendNotification);
            setColour (juce::ColourSelector::backgroundColourId, juce::Colours::black);
            setColour (juce::ColourSelector::labelTextColourId, juce::Colour (0xffe7e9ea));
            addChangeListener (this);
            setSize (280, 300);
        }

        ~Picker() override
        {
            removeChangeListener (this);
        }

        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            if (picked)
                picked (getCurrentColour().withAlpha (1.0f));
        }

        std::function<void (juce::Colour)> picked;
    };

    void choose (Accents::Slot slot, juce::Colour colour)
    {
        Accents::current[slot] = colour.withAlpha (1.0f).getARGB();
        refresh();

        if (onChanged)
            onChanged (slot);
    }

    void openPicker (Accents::Slot slot, juce::Component& anchor)
    {
        auto picker = std::make_unique<Picker> (Accents::get (slot),
                                                [safe = juce::Component::SafePointer<ColorsPanel> (this), slot] (juce::Colour colour)
        {
            if (safe != nullptr)
                safe->choose (slot, colour);
        });
        juce::CallOutBox::launchAsynchronously (std::move (picker), anchor.getScreenBounds(), nullptr);
    }

    std::array<std::unique_ptr<Row>, Accents::slotCount> rows;
    juce::Label hint;
    juce::TextButton resetAll { "Reset all" };
};

// The window around the panel, dark like Hotkeys.
class ColorsWindow : public juce::DocumentWindow
{
public:
    ColorsWindow (ColorsPanel* panel, juce::LookAndFeel* feel, juce::Component& centreOn, std::function<void()> closedIn)
        : juce::DocumentWindow ("Colors", juce::Colours::black, juce::DocumentWindow::closeButton),
          closed (std::move (closedIn))
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (32);
        setResizable (false, false);
        setLookAndFeel (feel);
        setColour (juce::DocumentWindow::backgroundColourId, juce::Colours::black);
        setColour (juce::DocumentWindow::textColourId, juce::Colour (0xffe7e9ea));
        setContentOwned (panel, true);
        centreAroundComponent (&centreOn, getWidth(), getHeight());
    }

    void closeButtonPressed() override
    {
        if (closed)
            closed();
    }

private:
    std::function<void()> closed;
};
