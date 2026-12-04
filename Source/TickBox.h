#pragma once

#include <JuceHeader.h>

// A checkbox in the app's look: a box with a tick, and its words beside it on one line at
// a readable size. idealWidth is wide enough for the words, so a row can give each its room.
class TickBox : public juce::Button
{
public:
    explicit TickBox (const juce::String& text) : juce::Button (text)
    {
        setClickingTogglesState (true);
        setMouseClickGrabsKeyboardFocus (false);
    }

    int idealWidth() const
    {
        return boxSize + gap + juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (fontSize), getButtonText()) + 6;
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto area = getLocalBounds().toFloat();
        const auto box = area.removeFromLeft ((float) boxSize).withSizeKeepingCentre ((float) boxSize, (float) boxSize);
        const bool on = getToggleState();
        g.setColour (on ? juce::Colour (0xff22282a) : juce::Colour (0xff0c0c0c));
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (over || down ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff9197a1));
        g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.2f);

        if (on)
        {
            juce::Path tick;
            tick.startNewSubPath (box.getX() + 4.5f, box.getCentreY() + 0.5f);
            tick.lineTo (box.getX() + 8.0f, box.getBottom() - 5.0f);
            tick.lineTo (box.getRight() - 4.5f, box.getY() + 5.0f);
            g.setColour (juce::Colour (0xffe7e9ea));
            g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        area.removeFromLeft ((float) gap);
        g.setColour (juce::Colour (0xffe7e9ea));
        g.setFont (juce::FontOptions (fontSize));
        g.drawText (getButtonText(), area, juce::Justification::centredLeft, true);
    }

private:
    static constexpr int boxSize = 18;
    static constexpr int gap = 8;
    static constexpr float fontSize = 14.0f;
};
