#include <JuceHeader.h>
#include "MainComponent.h"
#include "AppLog.h"
#include <cerrno>
#include <csignal>
#include <exception>

#if JUCE_MAC
 #include "mac/ChromiumApp.h"
 #include <signal.h>
 #include <unistd.h>
#endif

#if JUCE_WINDOWS
 #include <dwmapi.h>
 #ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
  #define DWMWA_USE_IMMERSIVE_DARK_MODE 20
 #endif
 #ifndef DWMWA_BORDER_COLOR
  #define DWMWA_BORDER_COLOR 34
 #endif
 #ifndef DWMWA_CAPTION_COLOR
  #define DWMWA_CAPTION_COLOR 35
 #endif
 #ifndef DWMWA_TEXT_COLOR
  #define DWMWA_TEXT_COLOR 36
 #endif
#endif

namespace
{
std::unique_ptr<juce::FileLogger> sessionLogger;
juce::File sessionMarker;
bool lastSessionClosedBadly = false;

int currentProcessId()
{
   #if JUCE_WINDOWS
    return (int) ::GetCurrentProcessId();
   #else
    return (int) ::getpid();
   #endif
}

bool processRunning (int pid)
{
    if (pid <= 0)
        return false;

   #if JUCE_WINDOWS
    auto handle = ::OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD) pid);

    if (handle == nullptr)
        return false;

    DWORD code = 0;
    const bool running = ::GetExitCodeProcess (handle, &code) && code == STILL_ACTIVE;
    ::CloseHandle (handle);
    return running;
   #else
    return ::kill ((pid_t) pid, 0) == 0 || errno == EPERM;
   #endif
}

// Written straight to the file: the logger's lock may be held by the thread that crashed.
void appendCrash (const juce::String& text)
{
    juce::FileOutputStream out (AppLog::file());

    if (out.openedOk())
    {
        out << "\r\n" << AppLog::stamp() << "  CRASH  " << text
            << "\r\n  Stack:\r\n" << juce::SystemStats::getStackBacktrace() << "\r\n";
        out.flush();
    }
}

#if JUCE_WINDOWS
juce::String exceptionName (DWORD code)
{
    switch (code)
    {
        case EXCEPTION_ACCESS_VIOLATION:      return "access violation";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array bounds exceeded";
        case EXCEPTION_ILLEGAL_INSTRUCTION:   return "illegal instruction";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:    return "divide by zero";
        case EXCEPTION_STACK_OVERFLOW:        return "stack overflow";
        case EXCEPTION_IN_PAGE_ERROR:         return "in-page error";
        case 0xe06d7363:                      return "unhandled C++ exception";
        default:                              return "exception";
    }
}
#endif

void crashed (void* details)
{
    juce::String text (appTitle() + " stopped unexpectedly");

   #if JUCE_WINDOWS
    if (auto* pointers = static_cast<EXCEPTION_POINTERS*> (details))
    {
        if (auto* record = pointers->ExceptionRecord)
        {
            const auto address = (juce::pointer_sized_uint) record->ExceptionAddress;
            text << " (" << exceptionName (record->ExceptionCode)
                 << ", code 0x" << juce::String::toHexString ((int) record->ExceptionCode) << ")";

            HMODULE module = nullptr;

            if (::GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                      (LPCWSTR) record->ExceptionAddress, &module))
            {
                wchar_t name[MAX_PATH] {};
                ::GetModuleFileNameW (module, name, MAX_PATH);
                text << "\r\n  Where: " << juce::File (juce::String (name)).getFileName()
                     << " + 0x" << juce::String::toHexString ((juce::int64) (address - (juce::pointer_sized_uint) module));
            }

            if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
                text << "\r\n  Tried to " << (record->ExceptionInformation[0] == 1 ? "write" : "read")
                     << " address 0x" << juce::String::toHexString ((juce::int64) record->ExceptionInformation[1]);
        }
    }
   #else
    text << " (signal " << (int) (juce::pointer_sized_int) details << ")";
   #endif

    appendCrash (text);
}

void terminated()
{
    juce::String text ("Unhandled error");

    if (auto pending = std::current_exception())
    {
        try { std::rethrow_exception (pending); }
        catch (const std::exception& e) { text << ": " << e.what(); }
        catch (...) {}
    }

    appendCrash (text);
    std::abort();
}

#if JUCE_WINDOWS
void aborted (int)
{
    appendCrash (appTitle() + " was aborted");
}
#endif

void startSessionLog (const juce::String& version)
{
    const auto folder = AppLog::folder();
    folder.createDirectory();

    for (const auto& old : folder.findChildFiles (juce::File::findFiles, false, "running-*.txt"))
    {
        const auto pid = old.getFileNameWithoutExtension().fromFirstOccurrenceOf ("running-", false, false).getIntValue();

        if (processRunning (pid))
            continue;

        lastSessionClosedBadly = true;
        old.deleteFile();
    }

    const auto header = appTitle() + " " + version
                      + "  |  " + juce::SystemStats::getOperatingSystemName()
                      + "  |  " + juce::String (juce::SystemStats::getNumCpus()) + " CPUs"
                      + "  |  " + juce::String (juce::SystemStats::getMemorySizeInMegabytes()) + " MB RAM";

    sessionLogger = std::make_unique<juce::FileLogger> (AppLog::file(), header, 1024 * 1024);
    juce::Logger::setCurrentLogger (sessionLogger.get());

    if (lastSessionClosedBadly)
        AppLog::error ("The last session did not close normally. Any crash it caught is written above.");

    sessionMarker = folder.getChildFile ("running-" + juce::String (currentProcessId()) + ".txt");
    sessionMarker.replaceWithText (AppLog::stamp());

    juce::SystemStats::setApplicationCrashHandler (crashed);
    std::set_terminate (terminated);
   #if JUCE_WINDOWS
    std::signal (SIGABRT, aborted);
   #endif
}

void stopSessionLog()
{
    AppLog::info ("Closed normally");
    juce::Logger::setCurrentLogger (nullptr);
    sessionLogger = nullptr;
    sessionMarker.deleteFile();
}
}

class BugApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return appFullTitle(); }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String&) override
    {
        startSessionLog (getApplicationVersion());
        // The title bar reads "Nøkk - Web Sampler v1.1.19", like Nøkk's other apps.
        mainWindow.reset (new MainWindow (appMaker() + " - " + getApplicationName() + " " + shortBuildLabel()));

        if (lastSessionClosedBadly)
        {
            juce::Component::SafePointer<juce::Component> content (mainWindow->getContentComponent());

            juce::Timer::callAfterDelay (1500, [content]
            {
                if (auto* main = dynamic_cast<MainComponent*> (content.getComponent()))
                    main->showNotice (appTitle() + " closed unexpectedly last time. Help > Logs has the details.");
            });
        }
    }

    void shutdown() override
    {
        mainWindow = nullptr;

       #if JUCE_MAC
        bugCefShutdown();
       #endif

        stopSessionLog();
    }

    void unhandledException (const std::exception* e, const juce::String& sourceFile, int lineNumber) override
    {
        AppLog::error ("Unhandled error" + (e != nullptr ? juce::String (": ") + e->what() : juce::String())
                       + (sourceFile.isNotEmpty() ? " at " + sourceFile + ":" + juce::String (lineNumber) : juce::String()));
    }

    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (juce::String name)
            : DocumentWindow (name,
                              juce::Colour (0xff000000),
                              DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (980, 680, 4000, 4000);
            centreWithSize (1280, 800);
            setVisible (true);
            applyCaptionColour();
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

        // With nothing in the app focused, keys come to the window: its shortcuts (F12 and the
        // rest) still answer.
        bool keyPressed (const juce::KeyPress& key) override
        {
            if (auto* content = getContentComponent(); content != nullptr && content->keyPressed (key))
                return true;

            return DocumentWindow::keyPressed (key);
        }

        void activeWindowStatusChanged() override
        {
            DocumentWindow::activeWindowStatusChanged();
            applyCaptionColour();
        }

        juce::BorderSize<int> getBorderThickness() const override
        {
            return {};
        }

        WindowControlKind findControlAtPoint (juce::Point<float> pt) const override
        {
            if (pt.y <= 5.0f)
            {
                if (pt.x <= 8.0f)
                    return WindowControlKind::sizeTopLeft;

                if (pt.x >= (float) getWidth() - 8.0f)
                    return WindowControlKind::sizeTopRight;

                return WindowControlKind::sizeTop;
            }

            if (pt.x <= 5.0f)
                return pt.y >= (float) getHeight() - 8.0f ? WindowControlKind::sizeBottomLeft
                                                           : WindowControlKind::sizeLeft;

            if (pt.x >= (float) getWidth() - 5.0f)
                return pt.y >= (float) getHeight() - 8.0f ? WindowControlKind::sizeBottomRight
                                                           : WindowControlKind::sizeRight;

            if (pt.y >= (float) getHeight() - 5.0f)
                return WindowControlKind::sizeBottom;

            if (auto* main = dynamic_cast<MainComponent*> (getContentComponent()))
                if (main->isWindowDragPoint (main->getLocalPoint (this, pt).toInt()))
                    return WindowControlKind::caption;

            return WindowControlKind::client;
        }

    private:
        void applyCaptionColour()
        {
           #if JUCE_WINDOWS
            auto* peer = getPeer();

            if (peer == nullptr)
                return;

            auto hwnd = static_cast<HWND> (peer->getNativeHandle());

            if (hwnd == nullptr)
                return;

            const BOOL dark = TRUE;
            ::DwmSetWindowAttribute (hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof (dark));

            const COLORREF caption = RGB (0x00, 0x00, 0x00);
            const COLORREF text = RGB (0xE7, 0xE9, 0xEA);
            ::DwmSetWindowAttribute (hwnd, DWMWA_CAPTION_COLOR, &caption, sizeof (caption));
            ::DwmSetWindowAttribute (hwnd, DWMWA_TEXT_COLOR, &text, sizeof (text));
            ::DwmSetWindowAttribute (hwnd, DWMWA_BORDER_COLOR, &caption, sizeof (caption));
           #endif
        }
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

#if JUCE_MAC
 JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wmissing-prototypes")
 JUCE_CREATE_APPLICATION_DEFINE (BugApplication)
 JUCE_END_IGNORE_WARNINGS_GCC_LIKE

 int main (int argc, char* argv[])
 {
     const int child = bugCefExecuteSubprocess (argc, argv);

     if (child >= 0)
         return child;

     juce::JUCEApplicationBase::createInstance = &juce_CreateApplication;
     return juce::JUCEApplicationBase::main (argc, (const char**) argv);
 }
#else
 START_JUCE_APPLICATION (BugApplication)
#endif
