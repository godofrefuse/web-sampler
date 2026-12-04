#pragma once

#include <JuceHeader.h>

// The zip build: Web Sampler.exe sits in a folder with Clips, Downloads, Logs, and
// Saves. When Clips and Saves are beside the exe, the app keeps its work in those
// folders. Any other exe keeps the usual places.
namespace PortableLayout
{
inline juce::File appFolder()
{
    return juce::File::getSpecialLocation (juce::File::currentApplicationFile).getParentDirectory();
}

inline bool active()
{
    static const bool found = appFolder().getChildFile ("Clips").isDirectory()
                           && appFolder().getChildFile ("Saves").isDirectory();
    return found;
}

inline juce::File folder (const char* name)
{
    auto result = appFolder().getChildFile (name);
    result.createDirectory();
    return result;
}

inline juce::File clips()     { return folder ("Clips"); }
inline juce::File downloads() { return folder ("Downloads"); }
inline juce::File logs()      { return folder ("Logs"); }
inline juce::File saves()     { return folder ("Saves"); }

// Settings, the clip list, the autosave, and the browser profile. A line in
// %APPDATA%\Bug\data-folders.txt of the form "<exe path>|<folder>" puts them in
// that folder, so a work copy keeps them out of its folder. Otherwise they go in
// Data beside the exe, which the app hides.
inline juce::File dataFolderFor (const juce::File& app)
{
    const auto map = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                         .getChildFile ("Bug")
                         .getChildFile ("data-folders.txt");

    if (map.existsAsFile())
    {
        for (const auto& line : juce::StringArray::fromLines (map.loadFileAsString()))
        {
            const auto exe = line.upToFirstOccurrenceOf ("|", false, false).trim();
            const auto target = line.fromFirstOccurrenceOf ("|", false, false).trim();

            if (exe.isNotEmpty() && juce::File::isAbsolutePath (target) && juce::File (exe) == app)
                return juce::File (target);
        }
    }

    return app.getParentDirectory().getChildFile ("Data");
}

inline juce::File data()
{
    static const juce::File chosen = dataFolderFor (juce::File::getSpecialLocation (juce::File::currentApplicationFile));
    chosen.createDirectory();
    return chosen;
}

inline bool dataIsBesideApp()
{
    return data().getParentDirectory() == appFolder();
}
} // namespace PortableLayout
