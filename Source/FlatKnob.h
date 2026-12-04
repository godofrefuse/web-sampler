#pragma once

#include <JuceHeader.h>
#include "HandCursors.h"
#include "GridMenu.h"
#include <cmath>

// One look for every knob in the app: a flat, Ableton-style dial. A thin track
// runs from 7 o'clock to 5 o'clock, the value fills along it, and a needle
// points from the centre. There is no shaded body or rim.
// A bipolar knob (pan, tune) fills from 12 o'clock toward its value.
struct FlatKnobLook
{
    bool hot = false;      // under the mouse or being dragged
    bool enabled = true;   // false draws only the track
    bool dimmed = false;   // drawn in the muted gray, e.g. a muted channel
    bool bipolar = false;  // fill from the centre instead of from the left
};

inline void paintFlatKnob (juce::Graphics& g, juce::Rectangle<float> area, float amount, FlatKnobLook look = {})
{
    const float side = juce::jmin (area.getWidth(), area.getHeight());

    if (side < 8.0f)
        return;

    const auto centre = area.getCentre();
    const float thickness = juce::jlimit (1.6f, 3.0f, side * 0.085f);
    const float radius = side * 0.5f - thickness * 0.5f - 0.5f;

    if (radius <= 1.0f)
        return;

    constexpr float start = 7.0f * juce::MathConstants<float>::pi / 6.0f;
    constexpr float sweep = 5.0f * juce::MathConstants<float>::pi / 3.0f;
    amount = juce::jlimit (0.0f, 1.0f, std::isfinite (amount) ? amount : 0.0f);
    const float angle = start + amount * sweep;

    const auto track = look.hot ? juce::Colour (0xff545d63) : juce::Colour (0xff3a4046);
    const auto fill = (! look.enabled || look.dimmed) ? juce::Colour (0xff6e7681) : juce::Colour (0xffe7e9ea);

    const auto arc = [&] (float from, float to, juce::Colour colour)
    {
        if (to < from)
            std::swap (from, to);

        if (to <= from + 0.001f)
            return;

        juce::Path path;
        path.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, from, to, true);
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    };

    arc (start, start + sweep, track);

    if (! look.enabled)
        return;

    const float origin = look.bipolar ? start + sweep * 0.5f : start;
    arc (origin, angle, fill);

    const auto tip = centre.getPointOnCircumference (radius, angle);
    const auto hub = centre.getPointOnCircumference (radius * 0.12f, angle);
    g.setColour (fill);
    g.drawLine (hub.x, hub.y, tip.x, tip.y, juce::jmax (1.4f, thickness * 0.75f));
}
