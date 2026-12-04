#include "MainComponent.h"

#if JUCE_MAC

#include "ChromiumApp.h"

#pragma push_macro("check")
#undef check

#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "include/cef_client.h"
#include "include/internal/cef_mac.h"
#include "include/wrapper/cef_helpers.h"
#include "include/wrapper/cef_message_router.h"

#pragma pop_macro("check")

// JuceHeader brings juce names into the global namespace. The macOS headers
// use Point, Component, and Nanoseconds for Carbon types.
#define Point CarbonDummyPointName
#define Component CarbonDummyComponentName
#define Nanoseconds CarbonDummyNanosecondsName
#import <AppKit/AppKit.h>
#undef Point
#undef Component
#undef Nanoseconds

#include <atomic>
#include <errno.h>
#include <fcntl.h>
#include <map>
#include <signal.h>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

namespace
{
std::atomic<int> pumpTicket { 0 };

void schedulePump (long long delayMs)
{
    const int ticket = ++pumpTicket;

    auto fire = [ticket]
    {
        if (pumpTicket.load() != ticket)
            return;

        bugCefDoWork();
    };

    if (delayMs <= 0)
    {
        juce::MessageManager::callAsync (std::move (fire));
        return;
    }

    const auto capped = (int) juce::jlimit ((long long) 1, (long long) 10000, delayMs);
    juce::Timer::callAfterDelay (capped, std::move (fire));
}

bool processAlive (int pid)
{
    if (pid <= 0)
        return false;

    if (::kill (pid, 0) == 0)
        return true;

    return errno == EPERM;
}

// The first live process keeps the shared Chromium folder. A second copy gets
// its own folder because Chromium locks the cache.
bool claimPrimary (const juce::File& ownerFile, int self)
{
    const auto path = ownerFile.getFullPathName().toStdString();

    for (int attempt = 0; attempt < 2; ++attempt)
    {
        const int fd = ::open (path.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0644);

        if (fd >= 0)
        {
            const auto text = std::to_string (self);
            const auto wrote = ::write (fd, text.data(), text.size());
            ::close (fd);
            juce::ignoreUnused (wrote);
            return true;
        }

        const int existing = ownerFile.loadFileAsString().trim().getIntValue();

        if (processAlive (existing) && existing != self)
            return false;

        ownerFile.deleteFile();
    }

    return false;
}

juce::WebBrowserComponent::EvaluationResult scriptError()
{
    using Error = juce::WebBrowserComponent::EvaluationResult::Error;
    return juce::WebBrowserComponent::EvaluationResult (Error { Error::Type::javascriptException,
                                                                "The page script failed." });
}

juce::WebBrowserComponent::EvaluationResult navigationError()
{
    using Error = juce::WebBrowserComponent::EvaluationResult::Error;
    return juce::WebBrowserComponent::EvaluationResult (Error { Error::Type::unknown,
                                                                "The page changed before the script finished." });
}
} // namespace

struct MainComponent::BugBrowser::Impl
{
    struct PendingEval
    {
        juce::String script;
        juce::WebBrowserComponent::EvaluationCallback callback;
    };

    class Client : public CefClient,
                   public CefLifeSpanHandler,
                   public CefLoadHandler,
                   public CefDisplayHandler,
                   public CefRequestHandler,
                   public CefMessageRouterBrowserSide::Handler
    {
    public:
        explicit Client (Impl& ownerIn)
            : impl (&ownerIn)
        {
            router = CefMessageRouterBrowserSide::Create (CefMessageRouterConfig());

            if (router != nullptr)
                router->AddHandler (this, false);
        }

        ~Client() override
        {
            if (router != nullptr)
            {
                router->RemoveHandler (this);
                router = nullptr;
            }
        }

        void detach()
        {
            impl = nullptr;
        }

        CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
        CefRefPtr<CefLoadHandler> GetLoadHandler() override { return this; }
        CefRefPtr<CefDisplayHandler> GetDisplayHandler() override { return this; }
        CefRefPtr<CefRequestHandler> GetRequestHandler() override { return this; }

        bool OnProcessMessageReceived (CefRefPtr<CefBrowser> browser,
                                       CefRefPtr<CefFrame> frame,
                                       CefProcessId source_process,
                                       CefRefPtr<CefProcessMessage> message) override
        {
            return router != nullptr
                && router->OnProcessMessageReceived (browser, frame, source_process, message);
        }

        void OnAfterCreated (CefRefPtr<CefBrowser> browser) override
        {
            bugCefNoteBrowser (true);

            if (impl != nullptr)
                impl->browserCreated (browser);
            else if (browser != nullptr)
                browser->GetHost()->CloseBrowser (true);
        }

        bool DoClose (CefRefPtr<CefBrowser>) override
        {
            return true;
        }

        void OnBeforeClose (CefRefPtr<CefBrowser> browser) override
        {
            if (router != nullptr)
                router->OnBeforeClose (browser);

            bugCefNoteBrowser (false);

            if (impl != nullptr)
                impl->browserClosed();
        }

        bool OnBeforePopup (CefRefPtr<CefBrowser> browser,
                            CefRefPtr<CefFrame>,
                            int,
                            const CefString& target_url,
                            const CefString&,
                            CefLifeSpanHandler::WindowOpenDisposition,
                            bool,
                            const CefPopupFeatures&,
                            CefWindowInfo&,
                            CefRefPtr<CefClient>&,
                            CefBrowserSettings&,
                            CefRefPtr<CefDictionaryValue>&,
                            bool*) override
        {
            if (impl != nullptr && ! impl->closing && browser != nullptr && ! target_url.empty())
                if (auto frame = browser->GetMainFrame())
                    frame->LoadURL (target_url);

            return true;
        }

        void OnLoadEnd (CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, int) override
        {
            if (impl == nullptr || impl->closing || frame == nullptr || ! frame->IsMain())
                return;

            impl->frameReady = true;
            impl->flushQueued();
            impl->arrived (juce::String::fromUTF8 (frame->GetURL().ToString().c_str()));
        }

        void OnAddressChange (CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, const CefString& url) override
        {
            if (impl == nullptr || impl->closing || frame == nullptr || ! frame->IsMain())
                return;

            impl->arrived (juce::String::fromUTF8 (url.ToString().c_str()));
        }

        bool OnBeforeBrowse (CefRefPtr<CefBrowser> browser,
                             CefRefPtr<CefFrame> frame,
                             CefRefPtr<CefRequest> request,
                             bool,
                             bool) override
        {
            const auto url = request != nullptr ? request->GetURL().ToString() : std::string();
            const bool main = frame != nullptr && frame->IsMain();

            if (main && url.rfind ("about:", 0) == 0)
            {
                if (browser != nullptr)
                    if (auto mainFrame = browser->GetMainFrame())
                        mainFrame->LoadURL (kBugCefShellUrl);

                return true;
            }

            if (router != nullptr)
                router->OnBeforeBrowse (browser, frame);

            if (main && impl != nullptr)
                impl->beganNavigation();

            return false;
        }

        void OnRenderProcessTerminated (CefRefPtr<CefBrowser> browser,
                                         CefRequestHandler::TerminationStatus,
                                         int,
                                         const CefString&) override
        {
            if (router != nullptr)
                router->OnRenderProcessTerminated (browser);

            if (impl != nullptr)
                impl->failInFlight();
        }

        bool OnQuery (CefRefPtr<CefBrowser>,
                      CefRefPtr<CefFrame>,
                      int64_t,
                      const CefString& request,
                      bool,
                      CefRefPtr<Callback> callback) override
        {
            const bool handled = impl != nullptr && impl->handleQuery (request.ToString());

            if (! handled)
                return false;

            if (callback != nullptr)
                callback->Success ("");

            return true;
        }

        bool OnQuery (CefRefPtr<CefBrowser>,
                      CefRefPtr<CefFrame>,
                      int64_t,
                      CefRefPtr<const CefBinaryBuffer>,
                      bool,
                      CefRefPtr<Callback>) override
        {
            return false;
        }

    private:
        Impl* impl = nullptr;
        CefRefPtr<CefMessageRouterBrowserSide> router;
        IMPLEMENT_REFCOUNTING (Client);
    };

    Impl (BugBrowser& ownerIn, const juce::WebBrowserComponent::Options& options, std::function<void (const juce::String&)> onPage)
        : owner (ownerIn),
          pageLoaded (std::move (onPage))
    {
        functions = options.getNativeFunctions();

        for (const auto& script : options.getUserScripts())
            scripts.push_back (script.toStdString());

        owner.addAndMakeVisible (viewHost);
        viewHost.setWantsKeyboardFocus (false);
        viewHost.setMouseClickGrabsKeyboardFocus (false);
        startEngine();
    }

    ~Impl()
    {
        closing = true;
        queued.clear();
        inFlight.clear();
        viewHost.setView (nullptr);

        if (browser != nullptr)
            browser->GetHost()->CloseBrowser (true);

        const auto deadline = juce::Time::getMillisecondCounter() + 2000;

        while ((browser != nullptr || pendingCreate) && juce::Time::getMillisecondCounter() < deadline)
        {
            bugCefDoWork();
            ::usleep (10000);
        }

        const bool closed = browser == nullptr && ! pendingCreate;

        if (client != nullptr)
            client->detach();

        if (! closed)
        {
            // Close did not finish. Leave these on the heap so their destructors do
            // not call into Chromium after shutdown. The process exit reclaims them.
            if (client != nullptr)
                juce::ignoreUnused (new CefRefPtr<Client> (client));

            if (browser != nullptr)
                juce::ignoreUnused (new CefRefPtr<CefBrowser> (browser));
        }

        browser = nullptr;
        pendingCreate = false;
        client = nullptr;
    }

    void startEngine()
    {
        const auto app = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
        const auto helper = app.getChildFile ("Contents/Frameworks/Web Sampler Helper.app/Contents/MacOS/Web Sampler Helper");
        const auto framework = app.getChildFile ("Contents/Frameworks/Chromium Embedded Framework.framework");
        const auto frameworkBinary = framework.getChildFile ("Chromium Embedded Framework");

        if (! helper.existsAsFile() || ! framework.isDirectory() || ! frameworkBinary.exists())
        {
            failed = true;
            return;
        }

        const auto root = samplerChromiumProfileFolder();
        const auto ownerFile = root.getChildFile ("owner.pid");
        const int self = (int) ::getpid();
        const bool primary = claimPrimary (ownerFile, self);
        auto cache = primary ? root : root.getChildFile ("instance-" + juce::String (self));
        cache.createDirectory();

        if (primary)
            bugCefNoteProfileOwner (ownerFile.getFullPathName().toStdString());

        bugCefSetPump (&schedulePump);

        if (! bugCefInitialise (cache.getFullPathName().toStdString(),
                                helper.getFullPathName().toStdString(),
                                framework.getFullPathName().toStdString()))
        {
            if (primary)
            {
                ownerFile.deleteFile();
                bugCefNoteProfileOwner ({});
            }

            failed = true;
            return;
        }

        client = new Client (*this);
    }

    void ensureBrowser()
    {
        if (browser != nullptr || pendingCreate || failed || client == nullptr || ! bugCefIsReady())
            return;

        auto* peer = owner.getPeer();

        if (peer == nullptr)
            return;

        auto* parent = static_cast<NSView*> (peer->getNativeHandle());

        if (parent == nil)
            return;

        const auto area = peer->getAreaCoveredBy (owner);
        CefWindowInfo info;
        info.SetAsChild (parent, CefRect (area.getX(), area.getY(),
                                           juce::jmax (0, area.getWidth()),
                                           juce::jmax (0, area.getHeight())));

        CefBrowserSettings settings;
        settings.background_color = 0xFF000000;

        auto extra = CefDictionaryValue::Create();
        auto list = CefListValue::Create();
        list->SetSize (scripts.size());

        for (size_t i = 0; i < scripts.size(); ++i)
            list->SetString (i, scripts[(size_t) i]);

        extra->SetList (kBugCefScriptListKey, list);

        if (pendingUrl.isEmpty())
            pendingUrl = kBugCefShellUrl;

        launchedUrl = pendingUrl;
        pendingCreate = true;

        if (! CefBrowserHost::CreateBrowser (info, client, pendingUrl.toStdString(), settings, extra, nullptr))
        {
            pendingCreate = false;
            failed = true;
            owner.repaint();
        }
    }

    void browserCreated (CefRefPtr<CefBrowser> created)
    {
        browser = created;
        pendingCreate = false;

        if (created == nullptr)
            return;

        if (closing)
        {
            created->GetHost()->CloseBrowser (true);
            return;
        }

        if (auto* view = static_cast<NSView*> (created->GetHost()->GetWindowHandle()))
        {
            [view setAutoresizingMask:NSViewNotSizable];
            [view setWantsLayer:YES];
            view.layer.backgroundColor = NSColor.blackColor.CGColor;
            viewHost.setView (view);
            viewHost.setBounds (owner.getLocalBounds());
            viewHost.resizeViewToFit();
        }

        if (pendingUrl.isNotEmpty() && pendingUrl != launchedUrl)
            if (auto frame = created->GetMainFrame())
                frame->LoadURL (pendingUrl.toStdString());

        created->GetHost()->WasHidden (! owner.isShowing());
    }

    void browserClosed()
    {
        browser = nullptr;
        pendingCreate = false;
        frameReady = false;
    }

    void goToURL (const juce::String& url)
    {
        auto target = url.trim();

        if (target.isEmpty() || target.startsWithIgnoreCase ("about:"))
            target = kBugCefShellUrl;

        pendingUrl = target;

        if (browser != nullptr)
        {
            if (auto frame = browser->GetMainFrame())
            {
                frame->LoadURL (target.toStdString());
                return;
            }
        }

        ensureBrowser();
    }

    void evaluateJavascript (const juce::String& script, juce::WebBrowserComponent::EvaluationCallback callback)
    {
        if (! frameReady || browser == nullptr)
        {
            queued.push_back ({ script, std::move (callback) });
            return;
        }

        sendEval (script, std::move (callback));
    }

    void beganNavigation()
    {
        if (closing)
            return;

        frameReady = false;
        notified = false;
        failInFlight();
    }

    void arrived (const juce::String& url)
    {
        if (closing || url.isEmpty())
            return;

        if (notified && url == lastUrl)
            return;

        notified = true;
        lastUrl = url;

        if (! pageLoaded)
            return;

        auto callback = pageLoaded;
        juce::MessageManager::callAsync ([callback, url, safe = juce::Component::SafePointer<BugBrowser> (&owner)]
        {
            if (safe != nullptr)
                callback (url);
        });
    }

    void failInFlight()
    {
        auto pending = std::move (inFlight);
        inFlight.clear();

        if (closing || pending.empty())
            return;

        juce::MessageManager::callAsync ([pending]
        {
            const auto result = navigationError();

            for (const auto& item : pending)
                if (item.second)
                    item.second (result);
        });
    }

    void flushQueued()
    {
        auto waiting = std::move (queued);
        queued.clear();

        for (auto& item : waiting)
            sendEval (item.script, std::move (item.callback));
    }

    void sendEval (const juce::String& script, juce::WebBrowserComponent::EvaluationCallback callback)
    {
        if (browser == nullptr || browser->GetMainFrame() == nullptr)
        {
            queued.push_back ({ script, std::move (callback) });
            return;
        }

        const int id = ++nextEvalId;

        if (callback)
            inFlight[id] = std::move (callback);

        const auto wrapped =
            "(function(){"
            "var ok=true,value=null;"
            "try{value=eval(" + juce::JSON::toString (juce::var (script)) + ");"
            "if(typeof value==='undefined')value=null;"
            "}catch(e){ok=false;}"
            "var json='null';"
            "try{if(ok)json=JSON.stringify(value);}catch(e2){json='null';}"
            "if(typeof window.cefQuery==='function')"
            "window.cefQuery({request:JSON.stringify({op:'eval',id:" + juce::String (id)
            + ",ok:ok,json:json}),onSuccess:function(){},onFailure:function(){}});"
            "})();";

        browser->GetMainFrame()->ExecuteJavaScript (wrapped.toStdString(), "", 0);
    }

    bool handleQuery (const std::string& request)
    {
        const auto parsed = juce::JSON::parse (juce::String::fromUTF8 (request.c_str()));
        auto* object = parsed.getDynamicObject();

        if (object == nullptr)
            return false;

        if (object->getProperty ("op").toString() == "eval")
        {
            completeEval ((int) object->getProperty ("id"),
                          (bool) object->getProperty ("ok"),
                          object->getProperty ("json").toString());
            return true;
        }

        if (object->hasProperty ("eventId"))
        {
            if (object->getProperty ("eventId").toString() == "__juce__invoke")
                invokeNative (object->getProperty ("payload"));

            return true;
        }

        return false;
    }

    void completeEval (int id, bool ok, const juce::String& json)
    {
        const auto found = inFlight.find (id);

        if (found == inFlight.end())
            return;

        auto callback = std::move (found->second);
        inFlight.erase (found);

        if (! callback || closing)
            return;

        auto result = ok ? juce::WebBrowserComponent::EvaluationResult (juce::JSON::fromString (json))
                         : scriptError();

        juce::MessageManager::callAsync ([callback, result]
        {
            callback (result);
        });
    }

    void invokeNative (const juce::var& payload)
    {
        auto* payloadObject = payload.getDynamicObject();

        if (payloadObject == nullptr || closing)
            return;

        const auto found = functions.find (juce::Identifier (payloadObject->getProperty ("name").toString()));

        if (found == functions.end())
            return;

        juce::Array<juce::var> args;

        if (auto* array = payloadObject->getProperty ("params").getArray())
            args = *array;

        auto function = found->second;

        auto run = [function, args]
        {
            function (args, [] (const juce::var&) {});
        };

        if (juce::MessageManager::getInstance()->isThisTheMessageThread())
            run();
        else
            juce::MessageManager::callAsync (std::move (run));
    }

    void hideIfNeeded()
    {
        if (browser != nullptr)
            browser->GetHost()->WasHidden (! owner.isShowing());
    }

    BugBrowser& owner;
    std::function<void (const juce::String&)> pageLoaded;
    std::map<juce::Identifier, juce::WebBrowserComponent::NativeFunction> functions;
    std::vector<std::string> scripts;
    std::vector<PendingEval> queued;
    std::map<int, juce::WebBrowserComponent::EvaluationCallback> inFlight;
    CefRefPtr<Client> client;
    CefRefPtr<CefBrowser> browser;
    juce::NSViewComponent viewHost;
    juce::String pendingUrl;
    juce::String launchedUrl;
    juce::String lastUrl;
    int nextEvalId = 0;
    bool frameReady = false;
    bool pendingCreate = false;
    bool notified = false;
    bool failed = false;
    bool closing = false;
};

MainComponent::BugBrowser::BugBrowser (const juce::WebBrowserComponent::Options& options,
                                       std::function<void (const juce::String&)> onPage)
    : impl (std::make_unique<Impl> (*this, options, std::move (onPage)))
{
    setOpaque (true);
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

MainComponent::BugBrowser::~BugBrowser() = default;

void MainComponent::BugBrowser::goToURL (const juce::String& url)
{
    if (impl != nullptr)
        impl->goToURL (url);
}

void MainComponent::BugBrowser::goBack()
{
    if (impl != nullptr && impl->browser != nullptr && impl->browser->CanGoBack())
        impl->browser->GoBack();
}

void MainComponent::BugBrowser::goForward()
{
    if (impl != nullptr && impl->browser != nullptr && impl->browser->CanGoForward())
        impl->browser->GoForward();
}

void MainComponent::BugBrowser::refresh()
{
    if (impl != nullptr && impl->browser != nullptr)
        impl->browser->Reload();
}

void MainComponent::BugBrowser::evaluateJavascript (const juce::String& script,
                                                   juce::WebBrowserComponent::EvaluationCallback callback)
{
    if (impl != nullptr)
        impl->evaluateJavascript (script, std::move (callback));
}

void MainComponent::BugBrowser::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    if (impl != nullptr && impl->failed)
    {
        g.setColour (juce::Colour (0xffe7e9ea));
        g.setFont (juce::FontOptions (16.0f));
        g.drawFittedText ("The page browser did not start.", getLocalBounds().reduced (24),
                          juce::Justification::centred, 3);
    }
}

void MainComponent::BugBrowser::resized()
{
    if (impl == nullptr)
        return;

    impl->viewHost.setBounds (getLocalBounds());
    impl->ensureBrowser();
}

void MainComponent::BugBrowser::moved()
{
    if (impl != nullptr)
        impl->ensureBrowser();
}

void MainComponent::BugBrowser::visibilityChanged()
{
    if (impl == nullptr)
        return;

    impl->ensureBrowser();
    impl->hideIfNeeded();
}

void MainComponent::BugBrowser::parentHierarchyChanged()
{
    if (impl != nullptr)
        impl->ensureBrowser();
}

#endif
