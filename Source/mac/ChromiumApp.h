#pragma once

// Shared by the Mac app and the Chromium helper processes. No JUCE types.

#include <string>

// Browser process, after the framework is loaded. Returns -1 for the app
// process, a non-negative exit code for a helper that was launched as this
// executable, and -2 when the framework could not be loaded.
int bugCefExecuteSubprocess(int argc, char* argv[]);

// Helper executable. The framework is already loaded.
int bugCefExecuteHelper(int argc, char* argv[]);

void bugCefSetPump(void (*pump)(long long delayMs));

// Absolute cache, helper executable, and framework bundle paths.
bool bugCefInitialise(const std::string& cachePath,
                      const std::string& helperExecutable,
                      const std::string& frameworkPath);

void bugCefNoteProfileOwner(const std::string& ownerFile);
void bugCefNoteBrowser(bool open);
void bugCefShutdown();
bool bugCefIsReady();
void bugCefDoWork();

inline constexpr const char* kBugCefScriptListKey = "scripts";
inline constexpr const char* kBugCefShellUrl = "juce://juce.backend/";
