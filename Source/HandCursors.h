#pragma once

#include <JuceHeader.h>

// Open hand over something you can grab, closed hand while it is held.
// Drawn on a 24-unit grid. A dark stroke under a white fill leaves only the outer edge,
// and the small gaps between fingers stay dark so each finger reads on its own.
inline juce::MouseCursor makeHandCursor (bool closed)
{
    constexpr float scale = 2.0f;
    constexpr int side = 24;
    juce::Image image (juce::Image::ARGB, (int) (side * scale), (int) (side * scale), true);
    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::scale (scale));

    juce::Path hand;

    if (closed)
    {
        hand.addRoundedRectangle (6.0f, 9.5f, 12.5f, 10.5f, 3.5f);

        for (int finger = 0; finger < 4; ++finger)
            hand.addRoundedRectangle (6.3f + (float) finger * 3.05f, 7.5f, 2.7f, 5.0f, 1.35f);

        hand.addRoundedRectangle (3.6f, 12.0f, 7.0f, 2.8f, 1.4f);
    }
    else
    {
        hand.addRoundedRectangle (6.0f, 11.0f, 12.5f, 10.0f, 3.5f);
        const float tops[] = { 5.0f, 3.2f, 3.8f, 5.8f };

        for (int finger = 0; finger < 4; ++finger)
        {
            const float top = tops[finger];
            hand.addRoundedRectangle (6.3f + (float) finger * 3.05f, top, 2.7f, 14.0f - top, 1.35f);
        }

        juce::Path thumb;
        thumb.addRoundedRectangle (4.6f, 9.5f, 2.8f, 8.0f, 1.4f);
        thumb.applyTransform (juce::AffineTransform::rotation (-0.6f, 6.0f, 17.0f));
        hand.addPath (thumb);
    }

    hand.setUsingNonZeroWinding (true);
    g.setColour (juce::Colours::black);
    g.strokePath (hand, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colours::white);
    g.fillPath (hand);

    // JUCE reads the hotspot in the cursor's on-screen units, not the doubled image pixels.
    return juce::MouseCursor (image, 12, 12, scale);
}

inline const juce::MouseCursor& openHandCursor()
{
    static const juce::MouseCursor cursor = makeHandCursor (false);
    return cursor;
}

inline const juce::MouseCursor& closedHandCursor()
{
    static const juce::MouseCursor cursor = makeHandCursor (true);
    return cursor;
}

// Every knob and bar that is dragged: the open hand over it and the closed hand while it is
// held, the same hand as the volume bars. A member: KnobHand knobHand { *this };
class KnobHand : private juce::MouseListener
{
public:
    explicit KnobHand (juce::Component& ownerIn) : owner (ownerIn)
    {
        owner.setMouseCursor (openHandCursor());
        owner.addMouseListener (this, false);
    }

    ~KnobHand() override { owner.removeMouseListener (this); }

private:
    void mouseDown (const juce::MouseEvent&) override { owner.setMouseCursor (closedHandCursor()); }
    void mouseUp (const juce::MouseEvent&) override { owner.setMouseCursor (openHandCursor()); }

    juce::Component& owner;
};

// Note edges. "[" for a note's start, "]" for its end.
// The hotspot is the bracket's upright, so it sits right on the edge being moved.
inline juce::MouseCursor makeEdgeCursor (bool start)
{
    constexpr float scale = 2.0f;
    constexpr int side = 24;
    juce::Image image (juce::Image::ARGB, (int) (side * scale), (int) (side * scale), true);
    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::scale (scale));

    juce::Path shape;
    shape.startNewSubPath (16.0f, 5.0f);
    shape.lineTo (12.0f, 5.0f);
    shape.lineTo (12.0f, 19.0f);
    shape.lineTo (16.0f, 19.0f);

    if (! start)
        shape.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f).translated (24.0f, 0.0f));

    g.setColour (juce::Colours::black);
    g.strokePath (shape, juce::PathStrokeType (5.2f, juce::PathStrokeType::mitered, juce::PathStrokeType::square));
    g.setColour (juce::Colours::white);
    g.strokePath (shape, juce::PathStrokeType (2.8f, juce::PathStrokeType::mitered, juce::PathStrokeType::square));

    return juce::MouseCursor (image, 12, 12, scale);
}

inline const juce::MouseCursor& noteEdgeCursor (bool start)
{
    static const juce::MouseCursor startCursor = makeEdgeCursor (true);
    static const juce::MouseCursor endCursor = makeEdgeCursor (false);
    return start ? startCursor : endCursor;
}
