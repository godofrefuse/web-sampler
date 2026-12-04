#pragma once

#include <JuceHeader.h>

// Middle-mouse grab for a zoomed grid. Hold the middle button and drag: the
// grid follows the hand, one bar or one row at a time.
struct GridPan
{
    bool active = false;

    bool begin (const juce::MouseEvent& event)
    {
        if (! event.mods.isMiddleButtonDown())
            return false;

        active = true;
        last = event.position;
        carryX = 0.0f;
        carryY = 0.0f;
        return true;
    }

    // How many whole cells the hand has moved since the last call. Positive x
    // is a drag to the right, positive y a drag down.
    void drag (const juce::MouseEvent& event, float cellW, float cellH, int& stepsX, int& stepsY)
    {
        stepsX = 0;
        stepsY = 0;

        if (! active)
            return;

        const auto moved = event.position - last;
        last = event.position;
        carryX += moved.x;
        carryY += moved.y;

        if (cellW >= 1.0f)
        {
            stepsX = (int) (carryX / cellW);
            carryX -= (float) stepsX * cellW;
        }

        if (cellH >= 1.0f)
        {
            stepsY = (int) (carryY / cellH);
            carryY -= (float) stepsY * cellH;
        }
    }

    bool end()
    {
        if (! active)
            return false;

        active = false;
        return true;
    }

private:
    juce::Point<float> last;
    float carryX = 0.0f;
    float carryY = 0.0f;
};
