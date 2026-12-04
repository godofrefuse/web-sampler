#pragma once

#include <JuceHeader.h>

// When a grid last opened its menu, so the same right-click does not open the device menu too.
inline juce::uint32& gridMenuOpenedMs()
{
    static juce::uint32 at = 0;
    return at;
}

inline bool gridMenuJustOpened()
{
    return juce::Time::getMillisecondCounter() - gridMenuOpenedMs() < 400;
}

// A grid's own right-click menu (piano roll, sequencer, arpeggio, stutter). It opens at the
// mouse, and while it is open the device area's blank-space menu stays away.
inline void showGridMenu (juce::Component& grid, const juce::String& clearText, std::function<void()> clear)
{
    gridMenuOpenedMs() = juce::Time::getMillisecondCounter();
    juce::PopupMenu menu;
    menu.addItem (1, clearText);
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [safe = juce::Component::SafePointer<juce::Component> (&grid), clear] (int result)
                        {
                            if (safe != nullptr && result == 1 && clear)
                                clear();
                        });
}
