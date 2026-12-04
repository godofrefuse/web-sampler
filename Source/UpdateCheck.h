#pragma once

#include <JuceHeader.h>

struct UpdateOffer
{
    juce::String version;
    juce::String url;

    bool valid() const { return version.isNotEmpty() && url.isNotEmpty(); }
};

// Quiet when nothing newer is on nokk.cc (or j-n4.com, until the site has moved), or neither can be reached.
// Releases are the files on that site. No GitHub release and no token.
UpdateOffer findNewerRelease (const juce::String& currentVersion);

// Downloads the Windows build from the nokk.cc (or j-n4.com) URL in the offer.
bool downloadReleaseExe (const juce::String& fileUrl, const juce::File& destination, juce::String& error);

// Starts a helper that waits for this process to exit, copies the download
// over the running exe, and opens it again. Windows only.
bool stageWindowsUpdate (const juce::File& downloaded, juce::String& error);
