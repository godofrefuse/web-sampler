#pragma once

#include <JuceHeader.h>
#include "BugIcons.h"

// A tick drawn as an icon, where a check box would be: grey while off, white while on.
// The on picture can be the icon filled in. Its name shows under it while the mouse rests on it.
class IconTick : public juce::Button,
                 private juce::Timer
{
public:
    IconTick (const juce::String& name, const juce::String& file, bool fillOn)
        : juce::Button (name)
    {
        off = drawable (file, juce::Colour (0xff9197a1), false);
        offHot = drawable (file, juce::Colour (0xffe7e9ea), false);
        on = drawable (file, juce::Colours::white, fillOn);
        setClickingTogglesState (true);
        setMouseClickGrabsKeyboardFocus (false);
    }

    ~IconTick() override { hideName(); }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        auto* art = getToggleState() ? on.get() : (highlighted ? offHot.get() : off.get());

        if (art == nullptr)
            return;

        const float side = juce::jmin ((float) getHeight(), (float) getWidth()) - 4.0f;
        art->drawWithin (g, juce::Rectangle<float> (side, side).withCentre (getLocalBounds().toFloat().getCentre()),
                         juce::RectanglePlacement::centred, isEnabled() ? 1.0f : 0.4f);
    }

    void buttonStateChanged() override
    {
        // Resting on it shows the name a moment later; leaving or clicking puts it away.
        if (getState() == buttonOver)
        {
            if (nameBubble == nullptr)
                startTimer (350);
        }
        else
        {
            hideName();
        }
    }

private:
    static std::unique_ptr<juce::Drawable> drawable (const juce::String& file, juce::Colour colour, bool solid)
    {
        juce::String text;

        for (int i = 0; i < BugIcons::namedResourceListSize; ++i)
        {
            if (file != juce::String (BugIcons::originalFilenames[i]))
                continue;

            int size = 0;

            if (const auto* data = BugIcons::getNamedResource (BugIcons::namedResourceList[i], size))
                text = juce::String::fromUTF8 (data, size);
        }

        if (text.isEmpty())
            return {};

        const auto hex = "#" + colour.toDisplayString (false);
        text = text.replace ("currentColor", hex);

        if (solid)
            text = text.replace ("fill=\"none\"", "fill=\"" + hex + "\"");

        return juce::Drawable::createFromSVGString (text);
    }

    void hideName()
    {
        stopTimer();
        nameBubble.reset();
    }

    void timerCallback() override
    {
        stopTimer();
        auto* top = getTopLevelComponent();

        if (top == nullptr || top == this || ! isShowing())
            return;

        struct Bubble : juce::Component
        {
            void paint (juce::Graphics& g) override
            {
                const auto box = getLocalBounds().toFloat().reduced (0.5f);
                g.setColour (juce::Colour (0xf02a2d33));
                g.fillRoundedRectangle (box, 5.0f);
                g.setColour (juce::Colour (0xff4a4f58));
                g.drawRoundedRectangle (box, 5.0f, 1.0f);
                g.setColour (juce::Colour (0xffe7e9ea));
                g.setFont (juce::FontOptions (13.0f));
                g.drawText (getName(), getLocalBounds(), juce::Justification::centred, false);
            }
        };

        auto bubble = std::make_unique<Bubble>();
        bubble->setName (getName());
        bubble->setInterceptsMouseClicks (false, false);
        const int width = juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (13.0f)), getName()) + 16;
        const auto icon = top->getLocalArea (this, getLocalBounds());
        auto bounds = juce::Rectangle<int> (width, 22).withCentre ({ icon.getCentreX(), icon.getBottom() + 15 });
        bounds = bounds.constrainedWithin (top->getLocalBounds().reduced (4));
        top->addAndMakeVisible (*bubble);
        bubble->setBounds (bounds);
        bubble->setAlwaysOnTop (true);
        bubble->toFront (false);
        nameBubble = std::move (bubble);
    }

    std::unique_ptr<juce::Drawable> off, on, offHot;
    std::unique_ptr<juce::Component> nameBubble;
};
