#pragma once

#include <JuceHeader.h>
#include "Glitch.h"
#include "GridMenu.h"

// Stutter's pattern grid: 16 steps across, and a row for each kind of step (Hold, x2, x4,
// x8, Rev, Mute). Click or drag to draw; clicking a lit cell clears that step, so the
// sound passes there. The step playing is not tracked here; the grid only edits.
class StutterGrid : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    std::function<void()> onBegin;
    std::function<void()> onEdited;
    std::function<void()> onClear;

    StutterGrid()
    {
        setTooltip ("Draw the stutter. Each column is one step of Size; each row what that step does: Hold repeats the step before, "
                    "x2 to x8 retrigger the start of the step, Rev plays the step before backwards, Mute is silent. "
                    "An empty column lets the sound through. Click a lit cell to clear it.");
    }

    void setSteps (juce::int64 next)
    {
        if (steps == next)
            return;

        steps = next;
        repaint();
    }

    juce::int64 getSteps() const { return steps; }

    void paint (juce::Graphics& g) override
    {
        const auto area = cells();
        g.setColour (juce::Colour (0xff0c0c0c));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
        const float cellW = (float) area.getWidth() / (float) glitchStepCount;
        const float cellH = (float) area.getHeight() / (float) glitchStepKinds;
        g.setFont (juce::FontOptions (10.5f));

        for (int row = 0; row < glitchStepKinds; ++row)
        {
            g.setColour (juce::Colour (0xff6e7681));
            g.drawText (glitchStepNames[row + 1], juce::Rectangle<float> (2.0f, (float) area.getY() + cellH * (float) row,
                                                                          (float) labelW - 6.0f, cellH),
                        juce::Justification::centredRight, false);
        }

        for (int column = 0; column < glitchStepCount; ++column)
        {
            const int kind = glitchStep (steps, column);

            for (int row = 0; row < glitchStepKinds; ++row)
            {
                auto cell = juce::Rectangle<float> ((float) area.getX() + cellW * (float) column, (float) area.getY() + cellH * (float) row,
                                                    cellW, cellH).reduced (1.5f);
                // Every fourth step a shade lighter, so the beats are easy to count.
                g.setColour (column % 4 == 0 ? juce::Colour (0xff22282a) : juce::Colour (0xff181c1e));
                g.fillRoundedRectangle (cell, 2.0f);

                if (kind == row + 1)
                {
                    g.setColour (juce::Colour (0xffe7e9ea));
                    g.fillRoundedRectangle (cell.reduced (1.0f), 2.0f);
                }
            }
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu())
        {
            showGridMenu (*this, "Clear pattern", onClear);
            return;
        }

        int column = 0, row = 0;

        if (! cellAt (event.getPosition(), column, row))
            return;

        if (onBegin)
            onBegin();

        // Pressing a lit cell clears, and a drag then clears; otherwise it draws that row.
        erasing = glitchStep (steps, column) == row + 1;
        paintRow = row;
        place (column);
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        int column = 0, row = 0;

        if (paintRow >= 0 && cellAt (event.getPosition(), column, row))
            place (column);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        paintRow = -1;
    }

private:
    static constexpr int labelW = 40;

    juce::Rectangle<int> cells() const { return getLocalBounds().reduced (3).withTrimmedLeft (labelW); }

    bool cellAt (juce::Point<int> at, int& column, int& row) const
    {
        const auto area = cells();

        if (area.isEmpty() || at.x < area.getX() || at.x >= area.getRight())
            return false;

        column = juce::jlimit (0, glitchStepCount - 1, (at.x - area.getX()) * glitchStepCount / juce::jmax (1, area.getWidth()));
        row = juce::jlimit (0, glitchStepKinds - 1, (at.y - area.getY()) * glitchStepKinds / juce::jmax (1, area.getHeight()));
        return true;
    }

    void place (int column)
    {
        const auto next = glitchWithStep (steps, column, erasing ? 0 : paintRow + 1);

        if (next == steps)
            return;

        steps = next;
        repaint();

        if (onEdited)
            onEdited();
    }

    juce::int64 steps = 0;
    int paintRow = -1;
    bool erasing = false;
};
