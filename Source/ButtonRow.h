#pragma once

#include <JuceHeader.h>
#include <functional>
#include <vector>

// The piano roll's and the sequencer's button row. Buttons run left to right and move to
// a new line when the panel is too narrow, so in a narrow Modular slot none is cut off.
// The bar arrows, the pen, and the headphones stay together at the right of the first
// line, and the buttons on the left wrap before they would push them onto a line of
// their own.
namespace ButtonRow
{
struct Item
{
    juce::Component* component = nullptr;
    int width = 0;
};

constexpr int rowHeight = 24;
constexpr int rowPitch = 30;

// The header's height for this many lines: 32 for one, 62 for two, and so on.
inline int headerFor (int rows) { return 2 + juce::jmax (1, rows) * rowPitch; }

// Lays out the row inside area (8 px in from the panel's sides, 4 px from its top) and
// returns how many lines it took.
inline int flow (juce::Rectangle<int> area, const std::vector<Item>& left, const std::vector<Item>& right)
{
    constexpr int gap = 4;
    const int startX = area.getX();
    const int edge = area.getRight();
    int groupW = 0;

    for (const auto& item : right)
        groupW += item.width + gap;

    groupW = juce::jmax (0, groupW - gap);
    int x = startX;
    int row = 0;

    const auto place = [&] (juce::Component* component, int at, int width)
    {
        if (component != nullptr)
            component->setBounds (at, area.getY() + row * rowPitch, width, rowHeight);
    };

    for (const auto& item : left)
    {
        // The first line ends where the right-hand group starts.
        const int lineEdge = row == 0 ? edge - groupW - 8 : edge;

        if (x > startX && x + item.width > lineEdge)
        {
            ++row;
            x = startX;
        }

        place (item.component, x, item.width);
        x += item.width + gap;
    }

    const int lines = row + 1;
    row = 0;
    int at = juce::jmax (startX, edge - groupW);

    for (const auto& item : right)
    {
        place (item.component, at, item.width);
        at += item.width + gap;
    }

    return lines;
}

// The bar counts the Bars and Length menus offer.
inline const std::vector<int> barChoices { 1, 2, 4, 8, 12, 16, 20, 24, 32 };
inline const std::vector<int> lengthChoices { 1, 2, 4, 8, 12, 16, 20, 24, 32 };

// The Length button's text: the song length in measures, "1 m" or "8 mm".
inline juce::String measures (int bars)
{
    return juce::String (bars) + (bars == 1 ? " m" : " mm");
}

// A menu of bar counts with the current one ticked. The Length menu names them as its
// button does ("1 m", "8 mm").
inline void showBarCount (juce::Component& target, int current, const std::vector<int>& choices, bool asMeasures,
                          std::function<void (int)> chosen)
{
    juce::PopupMenu menu;

    for (const int bars : choices)
        menu.addItem (bars, asMeasures ? measures (bars) : juce::String (bars), true, bars == current);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target),
                        [safe = juce::Component::SafePointer<juce::Component> (&target), chosen] (int result)
    {
        if (safe != nullptr && result > 0 && chosen)
            chosen (result);
    });
}
}
