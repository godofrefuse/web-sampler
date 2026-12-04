#pragma once

#include <JuceHeader.h>

// The app's name: Web Sampler. (It was NØKK - Shape Shifter for 1.1.16 and 1.1.17, and
// Chameleon Studio before that; MainShared.h and UpdateCheck.cpp still know those names.)
inline juce::String appTitle()
{
    return "Web Sampler";
}

// Who makes it, for About: Nøkk, with the Norwegian ø.
inline juce::String appMaker()
{
    return juce::String (juce::CharPointer_UTF8 ("N\xc3\xb8kk"));
}

// The name for the window's title, About, and the Windows volume mixer.
inline juce::String appFullTitle()
{
    return appTitle();
}
