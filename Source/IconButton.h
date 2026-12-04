#pragma once

#include <JuceHeader.h>
#include "BugIcons.h"

// A text button that draws one of the app's SVG icons in place of its words. It keeps
// the button's look, toggle state, tooltip, and click, so it drops in where a word was.
// The icon follows the toggle state: one icon and colour off, another on.
class IconButton : public juce::TextButton
{
public:
    struct Look
    {
        juce::String file;
        juce::Colour colour;
        juce::Colour over;
    };

    // solid fills the icon's outline, as the main transport's play and record do.
    void setIcons (const Look& offLook, const Look& onLook, bool solid)
    {
        off = { make (offLook.file, offLook.colour, solid), make (offLook.file, offLook.over, solid) };
        on = { make (onLook.file, onLook.colour, solid), make (onLook.file, onLook.over, solid) };
        repaint();
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        getLookAndFeel().drawButtonBackground (g, *this,
                                               findColour (getToggleState() ? buttonOnColourId : buttonColourId),
                                               highlighted, down);
        const auto& art = getToggleState() ? on : off;
        auto* drawable = highlighted && art.hot != nullptr ? art.hot.get() : art.normal.get();

        if (drawable == nullptr)
            return;

        const float side = juce::jmin ((float) getHeight() - 10.0f, (float) getWidth() - 10.0f);

        if (side > 2.0f)
            drawable->drawWithin (g, juce::Rectangle<float> (side, side).withCentre (getLocalBounds().toFloat().getCentre()),
                                  juce::RectanglePlacement::centred, 1.0f);
    }

    // One icon as a picture, for drawing it somewhere other than a button.
    static std::unique_ptr<juce::Drawable> icon (const juce::String& filename, juce::Colour colour)
    {
        return make (filename, colour, false);
    }

private:
    struct Art
    {
        std::unique_ptr<juce::Drawable> normal, hot;
    };

    static std::unique_ptr<juce::Drawable> make (const juce::String& filename, juce::Colour colour, bool solid)
    {
        juce::String text;

        for (int i = 0; i < BugIcons::namedResourceListSize; ++i)
        {
            if (filename != juce::String (BugIcons::originalFilenames[i]))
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
        {
            text = text.replace ("fill=\"none\"", "fill=\"" + hex + "\"");
            text = text.replace ("stroke=\"" + hex + "\"", "stroke=\"none\"");
        }

        return juce::Drawable::createFromSVGString (text);
    }

    Art off, on;
};

// The transport's icons: play, or a square to stop while playing; a circle, red while
// recording; and the repeat arrows, bright while Loop is on.
inline void setTransportIcons (IconButton& play, IconButton& record, IconButton& loop)
{
    const auto idle = juce::Colour (0xff9197a1);
    const auto lit = juce::Colour (0xffe7e9ea);
    const auto white = juce::Colours::white;
    play.setIcons ({ "play.svg", idle, white }, { "square.svg", lit, white }, true);
    record.setIcons ({ "circle.svg", idle, white }, { "circle.svg", juce::Colour (0xffef0101), juce::Colour (0xffff5a5a) }, true);
    loop.setIcons ({ "repeat.svg", idle, white }, { "repeat.svg", lit, white }, false);
}

// Rewind, as on the main transport, beside a play button.
inline void setRewindIcon (IconButton& rewind)
{
    const auto idle = juce::Colour (0xff9197a1);
    rewind.setIcons ({ "rewind.svg", idle, juce::Colours::white }, { "rewind.svg", idle, juce::Colours::white }, true);
}
