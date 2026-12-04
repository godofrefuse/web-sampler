#pragma once

#include <JuceHeader.h>
#include <functional>

// yt-dlp and ffmpeg live in the app's fetch folder. Defined in Browser.cpp.
juce::File fetchToolDirectory();
juce::String fetchProgramName (bool ffmpegTool);

// Downloads the tools the first time. Returns an error, or nothing when they are ready.
juce::String ensureFetchTools (const std::function<void (juce::String)>& report);

// Reads a tool's output line by line while it runs. False when it timed out or Stop was pressed.
bool pumpChild (juce::ChildProcess& process, int timeoutMs,
                const std::function<void (const juce::String&)>& onLine,
                juce::String& output);

inline juce::String ffmpegPath()
{
    return fetchToolDirectory().getChildFile (fetchProgramName (true)).getFullPathName();
}

// What ffmpeg says about a video: its length, picture size, frame rate, and whether it has
// sound (MenuRow.cpp). A video's sound is what comes into the clip list.
struct VideoProbe
{
    double seconds = 0.0;
    int width = 0;
    int height = 0;
    double fps = 0.0;
    bool hasAudio = false;
    bool ok() const { return seconds > 0.0 && width > 0 && height > 0; }
};

VideoProbe probeVideo (const juce::File& file);
bool isVideoFile (const juce::File& file);
