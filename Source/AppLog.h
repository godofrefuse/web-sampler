#pragma once

#include <JuceHeader.h>
#include "PortableLayout.h"
#include "AppName.h"

namespace AppLog
{
inline juce::File folder()
{
    // The zip build writes its log into its own Logs folder.
    if (PortableLayout::active())
        return PortableLayout::logs();

    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("Bug")
               .getChildFile ("Logs");
}

inline juce::File file()
{
    return folder().getChildFile ("Web Sampler.log");
}

inline juce::String stamp()
{
    return juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S");
}

inline void write (const juce::String& level, const juce::String& text)
{
    juce::Logger::writeToLog (stamp() + "  " + level.paddedRight (' ', 5) + "  " + text);
}

inline void info (const juce::String& text)  { write ("INFO", text); }
inline void error (const juce::String& text) { write ("ERROR", text); }

// Status messages are the only place most failures reach the user, so the
// failing ones are copied into the log.
inline bool looksLikeError (const juce::String& text)
{
    static const char* const words[] { "could not", "couldn't", "cannot", "can't", "failed", "error",
                                       "unable", "did not open", "not found", "invalid", "audio output:" };

    for (auto* word : words)
        if (text.containsIgnoreCase (word))
            return true;

    return false;
}
}
