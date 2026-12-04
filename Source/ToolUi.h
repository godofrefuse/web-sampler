#pragma once

#include "MidiFx.h"
#include "FlatKnob.h"
#include <JuceHeader.h>
#include <cmath>
#include <functional>

// Small controls shared by the Looper, MIDI, Auto-Tune, Harmonizer, and Filter
// panels. They match the look of the other tool panels.

inline void styleToolUiButton (juce::TextButton& button, bool toggles = true)
{
    button.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0c0c0c));
    button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff22282a));
    button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    button.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    button.setMouseClickGrabsKeyboardFocus (false);
    button.setClickingTogglesState (toggles);
}

inline void styleToolUiLabel (juce::Label& label, float size = 12.5f, bool bright = false)
{
    label.setFont (juce::FontOptions (size));
    label.setColour (juce::Label::textColourId, bright ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff9197a1));
    label.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label.setJustificationType (juce::Justification::centredLeft);
    label.setInterceptsMouseClicks (false, false);
    label.setMinimumHorizontalScale (1.0f);
}

inline void styleToolUiCombo (juce::ComboBox& box)
{
    box.setMouseClickGrabsKeyboardFocus (false);
    box.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0c0c0c));
    box.setColour (juce::ComboBox::textColourId, juce::Colour (0xffe7e9ea));
    box.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff6e7681));
    box.setColour (juce::ComboBox::arrowColourId, juce::Colour (0xff9197a1));
}

// A round knob. Drag up or down, double-click resets. A MIDI control can move it.
class ToolKnob : public juce::Component,
                 public juce::SettableTooltipClient,
                 public MidiMappable
{
public:
    KnobHand knobHand { *this };
    ToolKnob()
    {
        setMouseClickGrabsKeyboardFocus (false);
        setRepaintsOnMouseActivity (true);
    }

    std::function<void (float)> onChange;
    std::function<void()> onBegin;
    std::function<void()> onCommit;
    std::function<juce::String (float)> format;

    void setNameText (const juce::String& text)
    {
        nameText = text;
        repaint();
    }

    void setRange (float minValue, float maxValue, float resetValue, float stepValue = 0.0f)
    {
        minimum = minValue;
        maximum = juce::jmax (minValue + 0.0001f, maxValue);
        step = stepValue;
        reset = juce::jlimit (minimum, maximum, resetValue);
        value = juce::jlimit (minimum, maximum, value);
    }

    void setValue (float next, bool notify)
    {
        if (step > 0.0f)
            next = minimum + std::round ((next - minimum) / step) * step;

        next = juce::jlimit (minimum, maximum, next);

        if (std::abs (next - value) <= 0.00001f)
            return;

        value = next;
        repaint();

        if (notify && onChange)
            onChange (value);
    }

    float getValue() const { return value; }

    float midiValue() const override { return (value - minimum) / (maximum - minimum); }
    void midiBegin() override { if (onBegin) onBegin(); }
    void midiMove (float normalised) override { setValue (minimum + juce::jlimit (0.0f, 1.0f, normalised) * (maximum - minimum), true); }
    void midiEnd() override { if (onCommit) onCommit(); }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        auto valueArea = bounds.removeFromBottom (14.0f);
        auto nameArea = bounds.removeFromBottom (13.0f);
        const float side = juce::jmin (32.0f, bounds.getWidth(), bounds.getHeight());
        const bool enabled = isEnabled();
        const bool hot = enabled && (isMouseOverOrDragging() || dragging);

        g.setFont (juce::FontOptions (11.0f));
        g.setColour (juce::Colour (0xff9197a1));
        g.drawFittedText (nameText, nameArea.getSmallestIntegerContainer(), juce::Justification::centred, 1, 0.7f);
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (enabled ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
        g.drawFittedText (format != nullptr ? format (value) : juce::String (value, 2),
                          valueArea.getSmallestIntegerContainer(), juce::Justification::centred, 1, 0.7f);

        if (side < 8.0f)
            return;

        auto circle = juce::Rectangle<float> (side, side).withCentre (bounds.getCentre());
        FlatKnobLook look;
        look.hot = hot;
        look.enabled = enabled;
        look.bipolar = minimum < 0.0f && maximum > 0.0f;
        paintFlatKnob (g, circle, midiValue(), look);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (! isEnabled())
            return;

        if (onBegin)
            onBegin();

        if (event.getNumberOfClicks() >= 2)
        {
            setValue (reset, true);
            doubled = true;
            return;
        }

        doubled = false;
        dragging = false;
        origin = value;
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (! isEnabled() || doubled)
            return;

        if (std::abs (event.getDistanceFromDragStartY()) >= 2)
            dragging = true;

        const float travel = event.mods.isShiftDown() ? 600.0f : 150.0f;
        setValue (origin - (float) event.getDistanceFromDragStartY() * (maximum - minimum) / travel, true);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (! isEnabled())
            return;

        dragging = false;
        doubled = false;
        repaint();

        if (onCommit)
            onCommit();
    }

private:
    juce::String nameText;
    float minimum = 0.0f;
    float maximum = 1.0f;
    float step = 0.0f;
    float reset = 0.0f;
    float value = 0.0f;
    float origin = 0.0f;
    bool dragging = false;
    bool doubled = false;
};

// The Rec button of the Looper and the Filter. It looks like the other buttons
// and shows pushed in while it records or waits to record.
class RecordDot : public juce::TextButton
{
public:
    explicit RecordDot (const juce::String& name = "Record") : juce::TextButton ("Rec")
    {
        setName (name);
        styleToolUiButton (*this, false);
    }

    void setArmed (bool on)
    {
        setToggleState (on, juce::dontSendNotification);
    }

    // Kept for callers; Rec does not blink.
    void setBlink (bool) {}
};
