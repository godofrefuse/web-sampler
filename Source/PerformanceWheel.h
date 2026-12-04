#pragma once

#include "MidiFx.h"
#include <JuceHeader.h>
#include <functional>

// A performance wheel beside the keys. The pitch wheel springs back to the middle
// when let go; the mod wheel stays where it is left. A MIDI keyboard's own wheels
// move them, and like the other controls they can be mapped in the MIDI map.
class PerformanceWheel : public juce::Component,
                         public juce::SettableTooltipClient,
                         public MidiMappable
{
public:
    std::function<float()> get;            // 0 to 1
    std::function<void (float)> set;
    bool springs = false;

    explicit PerformanceWheel (const juce::String& nameIn) : name (nameIn)
    {
        setMouseClickGrabsKeyboardFocus (false);
        setRepaintsOnMouseActivity (true);
    }

    float midiValue() const override { return value(); }
    void midiBegin() override {}
    void midiMove (float normalised) override { if (set) set (juce::jlimit (0.0f, 1.0f, normalised)); repaint(); }
    void midiEnd() override {}

    // Repaints only when the value moved, so the keys' timer can call it freely.
    void follow()
    {
        const float now = value();

        if (std::abs (now - shown) > 0.001f)
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const float now = value();
        shown = now;
        auto area = getLocalBounds().toFloat();
        auto caption = area.removeFromBottom (14.0f);
        auto slot = area.reduced (2.0f, 2.0f);
        g.setColour (juce::Colour (0xff0c0c0c));
        g.fillRoundedRectangle (slot, 4.0f);
        g.setColour (juce::Colour (isMouseOver() || dragging ? 0xff3a4046 : 0xff22282a));
        g.drawRoundedRectangle (slot, 4.0f, 1.0f);

        // The wheel: ridges that roll with the value, and a lit line where it stands.
        auto wheel = slot.reduced (4.0f, 6.0f);
        g.setColour (juce::Colour (0xff1c2126));
        g.fillRoundedRectangle (wheel, 3.0f);
        const float roll = now * wheel.getHeight() * 1.5f;
        const float spacing = 6.0f;
        g.setColour (juce::Colour (0xff2c3238));

        for (float y = std::fmod (roll, spacing); y < wheel.getHeight(); y += spacing)
            g.fillRect (juce::Rectangle<float> (wheel.getX() + 2.0f, wheel.getY() + y, wheel.getWidth() - 4.0f, 1.0f));

        const float markY = wheel.getBottom() - now * wheel.getHeight();
        g.setColour (juce::Colour (0xffe7e9ea));
        g.fillRect (juce::Rectangle<float> (wheel.getX(), juce::jlimit (wheel.getY(), wheel.getBottom() - 2.0f, markY - 1.0f),
                                            wheel.getWidth(), 2.0f));

        if (springs)
        {
            g.setColour (juce::Colour (0xff6e7681));
            g.fillRect (juce::Rectangle<float> (slot.getX(), wheel.getCentreY() - 0.5f, 3.0f, 1.0f));
            g.fillRect (juce::Rectangle<float> (slot.getRight() - 3.0f, wheel.getCentreY() - 0.5f, 3.0f, 1.0f));
        }

        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText (name, caption.toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.getNumberOfClicks() >= 2)
        {
            if (set) set (springs ? 0.5f : 0.0f);
            repaint();
            return;
        }

        dragging = true;
        startValue = value();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (! dragging || ! set)
            return;

        const float span = juce::jmax (20.0f, (float) getHeight() - 26.0f);
        set (juce::jlimit (0.0f, 1.0f, startValue - (float) event.getDistanceFromDragStartY() / span));
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        dragging = false;

        if (springs && set)
            set (0.5f);

        repaint();
    }

private:
    float value() const { return get ? juce::jlimit (0.0f, 1.0f, get()) : 0.0f; }

    juce::String name;
    bool dragging = false;
    float startValue = 0.0f;
    float shown = -1.0f;
};
