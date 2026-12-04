#include "ChromiumApp.h"

#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "include/cef_command_line.h"
#include "include/cef_scheme.h"
#include "include/cef_v8.h"
#include "include/cef_values.h"
#include "include/wrapper/cef_helpers.h"
#include "include/wrapper/cef_library_loader.h"
#include "include/wrapper/cef_message_router.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <unistd.h>
#include <vector>

namespace
{
const char* const shellHtml =
    "<!DOCTYPE html><html style=\"background:#000;color-scheme:dark\">"
    "<head><meta name=\"color-scheme\" content=\"dark\">"
    "<style>html,body{margin:0;width:100%;height:100%;background:#000!important}</style>"
    "</head><body style=\"background:#000\"></body></html>";

const char* const bridgeScript = R"JS(
(function () {
  if (!window.__JUCE__) window.__JUCE__ = {};
  window.__JUCE__.postMessage = function (message) {
    try {
      var text = typeof message === "string" ? message : JSON.stringify(message);
      if (typeof window.cefQuery === "function")
        window.cefQuery({ request: text, onSuccess: function () {}, onFailure: function () {} });
    } catch (err) {}
  };
  if (!window.__JUCE__.initialisationData) window.__JUCE__.initialisationData = {};
  window.__JUCE__.backend = {
    addEventListener: function () { return 0; },
    removeEventListener: function () {},
    emitEvent: function (eventId, object) {
      window.__JUCE__.postMessage(JSON.stringify({ eventId: eventId, payload: object }));
    },
    emitByBackend: function () {}
  };
})();
)JS";

int g_argc = 0;
char** g_argv = nullptr;
bool g_loaded = false;
bool g_attempted = false;
std::atomic<bool> g_ready { false };
std::atomic<int> g_liveBrowsers { 0 };
std::atomic<std::uintptr_t> g_pumpBits { 0 };
std::string g_ownerFile;

using PumpFunction = void (*) (long long);

CefScopedLibraryLoader& libraryLoader()
{
    static CefScopedLibraryLoader loader;
    return loader;
}

bool shellRequest (const std::string& url)
{
    const std::string prefix = "juce://juce.backend";

    if (url.compare (0, prefix.size(), prefix) != 0)
        return false;

    auto path = url.substr (prefix.size());
    const auto cut = path.find_first_of ("?#");

    if (cut != std::string::npos)
        path.resize (cut);

    return path.empty() || path == "/" || path == "/index.html";
}

class ShellResource : public CefResourceHandler
{
public:
    bool Open (CefRefPtr<CefRequest> request, bool& handle_request, CefRefPtr<CefCallback>) override
    {
        handle_request = true;
        served = shellRequest (request->GetURL().ToString());
        offset = 0;
        return true;
    }

    void GetResponseHeaders (CefRefPtr<CefResponse> response, int64_t& response_length, CefString&) override
    {
        if (! served)
        {
            response->SetStatus (404);
            response->SetMimeType ("text/plain");
            response_length = 0;
            return;
        }

        response->SetStatus (200);
        response->SetMimeType ("text/html");
        response->SetCharset ("utf-8");
        response->SetHeaderByName ("Cache-Control", "no-store", true);
        response_length = (int64_t) std::strlen (shellHtml);
    }

    bool Skip (int64_t bytes_to_skip, int64_t& bytes_skipped, CefRefPtr<CefResourceSkipCallback>) override
    {
        if (! served || bytes_to_skip < 0)
        {
            bytes_skipped = -2;
            return false;
        }

        const auto size = (int64_t) std::strlen (shellHtml);
        const auto remaining = size - (int64_t) offset;
        const auto step = bytes_to_skip < remaining ? bytes_to_skip : remaining;
        offset += (size_t) (step > 0 ? step : 0);
        bytes_skipped = step > 0 ? step : 0;
        return true;
    }

    bool Read (void* data_out, int bytes_to_read, int& bytes_read, CefRefPtr<CefResourceReadCallback>) override
    {
        if (! served)
        {
            bytes_read = 0;
            return false;
        }

        const auto size = std::strlen (shellHtml);

        if (offset >= size || bytes_to_read <= 0)
        {
            bytes_read = 0;
            return false;
        }

        const auto step = std::min ((size_t) bytes_to_read, size - offset);
        std::memcpy (data_out, shellHtml + offset, step);
        offset += step;
        bytes_read = (int) step;
        return true;
    }

    void Cancel() override {}

private:
    bool served = false;
    size_t offset = 0;
    IMPLEMENT_REFCOUNTING (ShellResource);
};

class ShellFactory : public CefSchemeHandlerFactory
{
public:
    CefRefPtr<CefResourceHandler> Create (CefRefPtr<CefBrowser>,
                                          CefRefPtr<CefFrame>,
                                          const CefString&,
                                          CefRefPtr<CefRequest>) override
    {
        return new ShellResource();
    }

private:
    IMPLEMENT_REFCOUNTING (ShellFactory);
};

void evalScript (CefRefPtr<CefV8Context> context, const std::string& code)
{
    CefRefPtr<CefV8Value> value;
    CefRefPtr<CefV8Exception> exception;
    context->Eval (code, "", 1, value, exception);
}

class BugCefApp : public CefApp,
                  public CefBrowserProcessHandler,
                  public CefRenderProcessHandler
{
public:
    CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override { return this; }
    CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler() override { return this; }

    void OnBeforeCommandLineProcessing (const CefString& process_type,
                                         CefRefPtr<CefCommandLine> command_line) override
    {
        if (! process_type.empty() || command_line == nullptr)
            return;

        command_line->AppendSwitch ("no-sandbox");
        command_line->AppendSwitch ("disable-gpu-sandbox");
        command_line->AppendSwitch ("disable-breakpad");
        command_line->AppendSwitch ("use-mock-keychain");
        command_line->AppendSwitchWithValue ("autoplay-policy", "no-user-gesture-required");
    }

    void OnRegisterCustomSchemes (CefRawPtr<CefSchemeRegistrar> registrar) override
    {
        registrar->AddCustomScheme ("juce",
                                    CEF_SCHEME_OPTION_STANDARD | CEF_SCHEME_OPTION_SECURE
                                        | CEF_SCHEME_OPTION_CORS_ENABLED | CEF_SCHEME_OPTION_FETCH_ENABLED);
    }

    void OnContextInitialized() override
    {
        CefRegisterSchemeHandlerFactory ("juce", "juce.backend", new ShellFactory());
    }

    void OnScheduleMessagePumpWork (int64_t delay_ms) override
    {
        const auto bits = g_pumpBits.load();

        if (bits == 0)
            return;

        reinterpret_cast<PumpFunction> (bits) ((long long) delay_ms);
    }

    void OnWebKitInitialized() override
    {
        rendererRouter = CefMessageRouterRendererSide::Create (CefMessageRouterConfig());
    }

    void OnBrowserCreated (CefRefPtr<CefBrowser> browser, CefRefPtr<CefDictionaryValue> extra_info) override
    {
        if (browser == nullptr)
            return;

        // A cross-origin navigation creates the replacement browser before the
        // old one with the same id is destroyed. Replacing the entry here, and
        // not erasing it on destroy, keeps the new browser's scripts.
        std::vector<std::string> stored;

        if (extra_info != nullptr && extra_info->HasKey (kBugCefScriptListKey))
        {
            if (const auto list = extra_info->GetList (kBugCefScriptListKey))
            {
                const auto count = list->GetSize();
                stored.reserve (count);

                for (size_t i = 0; i < count; ++i)
                    stored.push_back (list->GetString (i).ToString());
            }
        }

        scripts[browser->GetIdentifier()] = std::move (stored);
    }

    void OnBrowserDestroyed (CefRefPtr<CefBrowser>) override {}

    void OnContextCreated (CefRefPtr<CefBrowser> browser,
                           CefRefPtr<CefFrame> frame,
                           CefRefPtr<CefV8Context> context) override
    {
        if (rendererRouter != nullptr)
            rendererRouter->OnContextCreated (browser, frame, context);

        if (context == nullptr)
            return;

        evalScript (context, bridgeScript);

        if (browser == nullptr)
            return;

        const auto found = scripts.find (browser->GetIdentifier());

        if (found == scripts.end())
            return;

        for (const auto& script : found->second)
            evalScript (context, script);
    }

    void OnContextReleased (CefRefPtr<CefBrowser> browser,
                            CefRefPtr<CefFrame> frame,
                            CefRefPtr<CefV8Context> context) override
    {
        if (rendererRouter != nullptr)
            rendererRouter->OnContextReleased (browser, frame, context);
    }

    bool OnProcessMessageReceived (CefRefPtr<CefBrowser> browser,
                                   CefRefPtr<CefFrame> frame,
                                   CefProcessId source_process,
                                   CefRefPtr<CefProcessMessage> message) override
    {
        return rendererRouter != nullptr
            && rendererRouter->OnProcessMessageReceived (browser, frame, source_process, message);
    }

private:
    CefRefPtr<CefMessageRouterRendererSide> rendererRouter;
    std::map<int, std::vector<std::string>> scripts;
    IMPLEMENT_REFCOUNTING (BugCefApp);
};

CefRefPtr<BugCefApp> app()
{
    static CefRefPtr<BugCefApp> instance = new BugCefApp();
    return instance;
}
} // namespace

int bugCefExecuteSubprocess (int argc, char* argv[])
{
    g_argc = argc;
    g_argv = argv;

    if (! libraryLoader().LoadInMain())
        return -2;

    g_loaded = true;
    return CefExecuteProcess (CefMainArgs (argc, argv), app(), nullptr);
}

int bugCefExecuteHelper (int argc, char* argv[])
{
    g_argc = argc;
    g_argv = argv;
    return CefExecuteProcess (CefMainArgs (argc, argv), app(), nullptr);
}

void bugCefSetPump (void (*pump) (long long delayMs))
{
    g_pumpBits.store (reinterpret_cast<std::uintptr_t> (pump));
}

bool bugCefInitialise (const std::string& cachePath,
                       const std::string& helperExecutable,
                       const std::string& frameworkPath)
{
    if (g_ready.load())
        return true;

    if (g_attempted || ! g_loaded || g_argv == nullptr || cachePath.empty()
        || helperExecutable.empty() || frameworkPath.empty())
        return false;

    g_attempted = true;

    CefSettings settings;
    settings.no_sandbox = 1;
    settings.external_message_pump = 1;
    settings.multi_threaded_message_loop = 0;
    settings.persist_session_cookies = 1;
    settings.log_severity = LOGSEVERITY_ERROR;
    CefString (&settings.root_cache_path).FromString (cachePath);
    CefString (&settings.cache_path).FromString (cachePath);
    CefString (&settings.browser_subprocess_path).FromString (helperExecutable);
    CefString (&settings.framework_dir_path).FromString (frameworkPath);

    if (! CefInitialize (CefMainArgs (g_argc, g_argv), settings, app(), nullptr))
        return false;

    g_ready = true;
    return true;
}

void bugCefNoteProfileOwner (const std::string& ownerFile)
{
    g_ownerFile = ownerFile;
}

void bugCefNoteBrowser (bool open)
{
    if (open)
        g_liveBrowsers.fetch_add (1);
    else
        g_liveBrowsers.fetch_sub (1);
}

void bugCefShutdown()
{
    if (! g_ready.load() || g_liveBrowsers.load() > 0)
        return;

    g_ready = false;
    CefShutdown();

    if (! g_ownerFile.empty())
    {
        ::unlink (g_ownerFile.c_str());
        g_ownerFile.clear();
    }
}

bool bugCefIsReady()
{
    return g_ready.load();
}

void bugCefDoWork()
{
    if (g_ready.load())
        CefDoMessageLoopWork();
}
