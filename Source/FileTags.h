#pragma once

#include "Clip.h"
#include <vector>

// Text tags embedded in the file itself. A title that only repeats displayName
// is left out, and an encoder name is left out when it is the only tag.
// readerMeta may be null. The buffer is the whole file; only the ends are scanned.
std::vector<FileTag> readFileTags (const void* data, size_t size,
                                   const juce::StringPairArray* readerMeta,
                                   const juce::String& displayName);

// Reads the start and end of a file on disk. The whole file is not loaded.
std::vector<FileTag> readFileTags (const juce::File& file,
                                   const juce::StringPairArray& readerMeta,
                                   const juce::String& displayName);

juce::var fileTagsToVar (const std::vector<FileTag>& tags);
std::vector<FileTag> fileTagsFromVar (const juce::var& stored);
