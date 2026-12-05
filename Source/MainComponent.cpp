#include "Main/MainShared.h"

// The main window: building it and taking it down. The rest of MainComponent is
// in Source/Main/, one file per part of the window.

#if JUCE_MAC
// Declared in MainComponent.h for the Chromium browser code.
juce::File samplerChromiumProfileFolder()
{
    return chromiumProfileFolderImpl();
}
#endif

namespace
{
// Empty browser surface. WebView2's about:blank document is bright white, and that
// white is what shows before a real site loads. This page stays out of the address bar.
const char* const shellHtml =
    "<!DOCTYPE html><html style=\"background:#000;color-scheme:dark\">"
    "<head><meta name=\"color-scheme\" content=\"dark\">"
    "<style>html,body{margin:0;width:100%;height:100%;background:#000!important}</style>"
    "</head><body style=\"background:#000\"></body></html>";

void styleToolButton (juce::TextButton& button)
{
    styleMetaButton (button);
    button.getProperties().set ("darkEdge", true);
}

juce::File webViewProfileFolder()
{
    const auto shared = sharedLibraryFolder();
    auto folder = appDataFolder().getChildFile ("WebView2");

    if (folder.getParentDirectory() == shared)
    {
        const auto legacy = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("BugWebView2");

        if (! folder.isDirectory() && legacy.isDirectory())
        {
            if (! legacy.moveFileTo (folder))
                legacy.copyDirectoryTo (folder);
        }
    }

    folder.createDirectory();
    return folder;
}

juce::File loadSaveFolder()
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr)
        return {};

    const auto path = object->getProperty ("saveFolder").toString().trim();
    return path.isEmpty() ? juce::File() : juce::File (path);
}

juce::File loadWorkFile()
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr)
        return {};

    const auto path = object->getProperty ("workFile").toString().trim();
    return path.isEmpty() ? juce::File() : juce::File (path);
}

juce::String loadInputDevice()
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr)
        return {};

    return object->getProperty ("inputDevice").toString();
}

double loadPreviewVolume()
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr || ! object->hasProperty ("previewVolume"))
        return 1.0;

    return juce::jlimit (0.0, 1.0, (double) object->getProperty ("previewVolume"));
}

double loadDoubleProperty (const char* name, double fallback, double minValue, double maxValue)
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr || ! object->hasProperty (name))
        return fallback;

    const double value = (double) object->getProperty (name);

    if (! std::isfinite (value))
        return fallback;

    return juce::jlimit (minValue, maxValue, value);
}

juce::String tempoDraftFrom (const juce::String& text)
{
    juce::String filtered;
    bool sawDot = false;
    int before = 0;
    int after = 0;

    for (int i = 0; i < text.length(); ++i)
    {
        const auto character = text[i];

        if (character == '.' && ! sawDot && filtered.isNotEmpty())
        {
            sawDot = true;
            filtered += '.';
        }
        else if (character >= '0' && character <= '9')
        {
            if (sawDot)
            {
                if (after >= 1)
                    continue;

                ++after;
            }
            else
            {
                if (before >= 3)
                    continue;

                ++before;
            }

            filtered += character;
        }

        if (filtered.length() >= 5)
            break;
    }

    return filtered;
}

bool loadDirectTake()
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();
    return object != nullptr && object->getProperty ("takeMode").toString() == "direct";
}

bool loadVideoTake()
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();
    return object != nullptr && object->getProperty ("takeKind").toString() == "video";
}

void storeTakeChoice (bool direct, bool video)
{
    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    const auto mode = direct ? juce::String ("direct") : juce::String ("web");
    const auto kind = video ? juce::String ("video") : juce::String ("audio");

    if (object->getProperty ("takeMode").toString() == mode
        && object->getProperty ("takeKind").toString() == kind)
        return;

    object->setProperty ("takeMode", mode);
    object->setProperty ("takeKind", kind);
    storeSession (session);
}

// Empty means the container the link already uses.
juce::String loadVideoFormat()
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();
    return object != nullptr ? object->getProperty ("videoFormat").toString() : juce::String();
}

void storeVideoFormat (const juce::String& format)
{
    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr || object->getProperty ("videoFormat").toString() == format)
        return;

    object->setProperty ("videoFormat", format);
    storeSession (session);
}

const char* const pageCropBootScript = R"JS(
(function () {
  if (window.top !== window) return;
  var href = "";
  try { href = String(location.href || ""); } catch (e) { return; }
  if (href.indexOf("about:") === 0 || href.indexOf("https://juce.backend") === 0)
    return;
  var stored = 0;
  try {
    var host = String(location.hostname || "").toLowerCase();
    var raw = localStorage.getItem("m0th5TopCrop");
    if (raw && host) {
      var map = JSON.parse(raw) || {};
      stored = map[host] | 0;
    }
  } catch (e) { stored = 0; }
  var apply = function () {
    var px = typeof window.__m0th5CropPx === "number" ? window.__m0th5CropPx : stored;
    if (window.__m0th5ApplyCrop) window.__m0th5ApplyCrop(px | 0);
  };
  apply();
  document.addEventListener("DOMContentLoaded", apply);
})();
)JS";

// Undo, Redo, Rename, Find, and Screenshot inside the page, with the keys set in Options > Hotkeys
// (window.__nokkKeys). WebView2 keeps those keys, so the page asks the host.
const char* const pageEditBootScript = R"JS(
(function () {
  if (window.__m0th5EditKeys) return;
  window.__m0th5EditKeys = true;
  function token(e) {
    var pressed = (e.key || "").toLowerCase();
    if (pressed === " ") return "space";
    if (pressed === "arrowleft") return "left";
    if (pressed === "arrowright") return "right";
    if (pressed === "arrowup") return "up";
    if (pressed === "arrowdown") return "down";
    if (pressed === "escape") return "";
    return pressed;
  }
  function match(spec, e) {
    var parts = String(spec || "").toLowerCase().split("+");
    var wantCommand = false, wantShift = false, wantAlt = false, key = "";
    for (var i = 0; i < parts.length; i++) {
      var part = parts[i].replace(/^\s+|\s+$/g, "");
      if (!part) continue;
      if (part === "command" || part === "ctrl" || part === "cmd") wantCommand = true;
      else if (part === "shift") wantShift = true;
      else if (part === "alt") wantAlt = true;
      else key = part;
    }
    if (!key || token(e) !== key) return false;
    if (wantCommand !== !!(e.ctrlKey || e.metaKey)) return false;
    if (wantShift !== !!e.shiftKey) return false;
    if (wantAlt !== !!e.altKey) return false;
    return true;
  }
  function typing(e) {
    var t = e.target;
    if (!t || !t.tagName) return false;
    var tag = String(t.tagName).toLowerCase();
    return tag === "input" || tag === "textarea" || tag === "select" || !!t.isContentEditable;
  }
  function send(op) {
    try {
      if (!window.__JUCE__ || !window.__JUCE__.backend) return;
      window.__bugResult = (window.__bugResult || 0) + 1;
      window.__JUCE__.backend.emitEvent("__juce__invoke", {
        name: "bugPush",
        params: [{ op: op }],
        resultId: window.__bugResult
      });
    } catch (err) {}
  }
  var defaults = { undo: "command+z", redo: "command+shift+z", rename: "command+r", find: "command+f", screenshot: "f12" };
  document.addEventListener("keydown", function (e) {
    if (e.repeat) return;
    var keys = window.__nokkKeys || defaults;
    var ops = ["screenshot", "find", "rename", "undo", "redo"];
    for (var i = 0; i < ops.length; i++) {
      var op = ops[i];
      if (!match(keys[op], e)) continue;
      // Typing in the page's own boxes keeps its undo; Find and Screenshot work anywhere.
      if (typing(e) && op !== "find" && op !== "screenshot") return;
      e.preventDefault();
      e.stopPropagation();
      send(op);
      return;
    }
  }, true);
})();
)JS";

// YouTube and other sites change the address with history.pushState, so the
// document never finishes loading again. Watch the live location and report it.
const char* const pageLocationScript = R"JS(
(function () {
  if (window.top !== window || window.__bugLocationWatch) return;
  window.__bugLocationWatch = true;
  var last = "";
  function send() {
    var href = "";
    try { href = String(location.href || ""); } catch (e) { return; }
    if (!href || href === last) return;
    if (href.indexOf("about:") === 0 || href.indexOf("https://juce.backend") === 0) return;
    try {
      if (!window.__JUCE__ || !window.__JUCE__.backend) return;
      window.__bugResult = (window.__bugResult || 0) + 1;
      window.__JUCE__.backend.emitEvent("__juce__invoke", {
        name: "bugPush",
        params: [{ op: "location", url: href }],
        resultId: window.__bugResult
      });
      last = href;
    } catch (e) {}
  }
  var push = history.pushState;
  var replace = history.replaceState;
  if (typeof push === "function") {
    history.pushState = function () {
      var result = push.apply(this, arguments);
      send();
      return result;
    };
  }
  if (typeof replace === "function") {
    history.replaceState = function () {
      var result = replace.apply(this, arguments);
      send();
      return result;
    };
  }
  window.addEventListener("popstate", send);
  window.addEventListener("hashchange", send);
  window.addEventListener("yt-navigate-finish", send);
  if (window.navigation && window.navigation.addEventListener)
    window.navigation.addEventListener("navigatesuccess", send);
  setInterval(send, 400);
  send();
})();
)JS";

std::optional<juce::WebBrowserComponent::Resource> shellResource (const juce::String& path)
{
    if (path != "/" && path != "/index.html")
        return std::nullopt;

    juce::WebBrowserComponent::Resource resource;
    resource.mimeType = "text/html";
    resource.data.resize (std::strlen (shellHtml));
    std::memcpy (resource.data.data(), shellHtml, resource.data.size());
    return resource;
}

const char* const shellBackgroundScript = R"JS(
(function () {
  try {
    var paint = function () {
      var href = "";
      try { href = String(location.href || ""); } catch (e) { return; }
      if (href.indexOf("about:") !== 0
          && href.indexOf("https://juce.backend") !== 0
          && href.indexOf("juce:") !== 0
          && href.indexOf("data:text/html") !== 0)
        return;
      var node = document.documentElement;
      if (node) {
        node.style.backgroundColor = "#000000";
        node.style.colorScheme = "dark";
      }
      if (document.body) {
        document.body.style.backgroundColor = "#000000";
        document.body.style.colorScheme = "dark";
      }
      var style = document.getElementById("bug-shell-bg");
      if (!style && (document.head || node)) {
        style = document.createElement("style");
        style.id = "bug-shell-bg";
        (document.head || node).appendChild(style);
      }
      if (style)
        style.textContent = "html,body{background:#000!important;color-scheme:dark}";
    };
    paint();
    addEventListener("DOMContentLoaded", paint);
    addEventListener("pageshow", paint);
  } catch (err) {}
})();
)JS";

juce::Image appIconImage()
{
    auto drawable = loadIcon ("nokk-mark.svg", juce::Colour (0xffe7e9ea), false);

    if (drawable == nullptr)
        return {};

    constexpr int size = 256;
    juce::Image image (juce::Image::ARGB, size, size, true);
    juce::Graphics g (image);
    drawable->drawWithin (g, image.getBounds().toFloat().reduced (8.0f), juce::RectanglePlacement::centred, 1.0f);
    return image;
}

class HomePanel : public juce::Component
{
public:
    HomePanel()
    {
        setOpaque (true);
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&body, false);
        viewport.setScrollBarsShown (true, false);
        viewport.setOpaque (false);

        auto& bar = viewport.getVerticalScrollBar();
        bar.setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff6e7681));
        bar.setColour (juce::ScrollBar::trackColourId, juce::Colour (0xff000000));
        bar.setColour (juce::ScrollBar::backgroundColourId, juce::Colour (0xff000000));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff000000));
    }

    void resized() override
    {
        viewport.setBounds (getLocalBounds());
        const int viewHeight = juce::jmax (1, getHeight());
        int width = juce::jmax (1, getWidth());
        int height = body.preferredHeight (width);

        if (height > viewHeight)
        {
            width = juce::jmax (1, getWidth() - viewport.getScrollBarThickness());
            height = body.preferredHeight (width);
        }

        body.setSize (width, juce::jmax (height, viewHeight));
    }

private:
    class Body : public juce::Component
    {
    public:
        Body()
        {
            setOpaque (true);
        }

        int preferredHeight (int width) const
        {
            return layout (nullptr, width);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff000000));
            layout (&g, getWidth());
        }

    private:
        int layout (juce::Graphics* g, int width) const
        {
            if (width < 1)
                return 0;

            const int pad = width < 480 ? 18 : 32;
            const int inner = juce::jmax (40, width - pad * 2);
            const auto subFont = juce::Font (juce::FontOptions (14.5f));
            const auto headFont = juce::Font (juce::FontOptions (16.0f).withStyle ("Bold"));
            const auto text = juce::Colour (0xffe7e9ea);
            const auto sub = juce::Colour (0xff9197a1);
            int y = pad;

            auto measure = [] (const juce::String& copy, const juce::Font& font, int maxWidth)
            {
                juce::AttributedString styled;
                styled.setJustification (juce::Justification::topLeft);
                styled.append (copy, font, juce::Colours::white);
                juce::TextLayout laid;
                laid.createLayout (styled, (float) juce::jmax (1, maxWidth));
                return juce::jmax (1, (int) std::ceil (laid.getHeight()));
            };

            auto block = [&] (const juce::String& copy, const juce::Font& font, juce::Colour colour, int x, int maxWidth)
            {
                const int h = measure (copy, font, maxWidth);

                if (g != nullptr)
                {
                    juce::AttributedString styled;
                    styled.setJustification (juce::Justification::topLeft);
                    styled.append (copy, font, colour);
                    juce::TextLayout laid;
                    laid.createLayout (styled, (float) juce::jmax (1, maxWidth));
                    laid.draw (*g, juce::Rectangle<float> ((float) x, (float) y, (float) juce::jmax (1, maxWidth), (float) h + 1.0f));
                }

                return h;
            };

            const int titleX = pad;
            const int titleW = inner;
            const auto productFont = juce::Font (juce::FontOptions (22.0f).withStyle ("Bold"));
            const int titleH = (int) std::ceil (productFont.getHeight());

            if (g != nullptr)
            {
                g->setColour (text);
                g->setFont (productFont);
                g->drawText (appFullTitle(), titleX, y, titleW, titleH, juce::Justification::centredLeft);
            }

            y += titleH + 4;
            y += block (shortBuildLabel(), headFont, text, titleX, titleW);
            y += 4;
            y += block ("Sounds from the page you are on.", subFont, sub, titleX, titleW);
            return y + pad;
        }
    };

    Body body;
    juce::Viewport viewport;
};

} // namespace

namespace
{
// The work area's scroll bars, as the web page draws its own: a dark track, a wide grey thumb
// that lightens under the mouse, and an arrow button at each end.
class ChunkyScrollLook : public juce::LookAndFeel_V4
{
public:
    bool areScrollbarButtonsVisible() override { return true; }

    int getScrollbarButtonSize (juce::ScrollBar& bar) override
    {
        return bar.isVertical() ? bar.getWidth() : bar.getHeight();
    }

    void drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height, bool vertical,
                        int thumbStart, int thumbSize, bool over, bool down) override
    {
        g.setColour (track);
        g.fillRect (x, y, width, height);

        if (thumbSize <= 0)
            return;

        auto thumb = vertical ? juce::Rectangle<int> (x, thumbStart, width, thumbSize)
                              : juce::Rectangle<int> (thumbStart, y, thumbSize, height);
        g.setColour (down ? juce::Colour (0xff8c9096) : over ? juce::Colour (0xff74787e) : juce::Colour (0xff5a5e64));
        g.fillRoundedRectangle (thumb.toFloat().reduced (vertical ? 3.0f : 1.0f, vertical ? 1.0f : 3.0f), 2.0f);
    }

    void drawScrollbarButton (juce::Graphics& g, juce::ScrollBar&, int width, int height, int direction, bool,
                              bool over, bool down) override
    {
        g.setColour (track);
        g.fillRect (0, 0, width, height);

        // A small filled triangle pointing up (0), right (1), down (2), or left (3).
        const auto centre = juce::Rectangle<float> ((float) width, (float) height).getCentre();
        const float half = (float) juce::jmin (width, height) * 0.2f;
        juce::Path arrow;
        arrow.addTriangle (centre.x - half, centre.y + half * 0.6f, centre.x + half, centre.y + half * 0.6f, centre.x, centre.y - half * 0.7f);
        arrow.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi * (float) direction, centre.x, centre.y));
        g.setColour (down ? juce::Colour (0xffe7e9ea) : over ? juce::Colour (0xffc4c8cc) : juce::Colour (0xff9197a1));
        g.fillPath (arrow);
    }

private:
    const juce::Colour track { 0xff1c1e21 };
};
} // namespace

MainComponent::MainComponent()
    : paneSplitter (*this),
      focusLeft (*this, -1),
      focusRight (*this, 1),
      pageCropper (*this)
{
    for (int section = 0; section < sectionCount; ++section)
    {
        sectionGrip[section] = std::make_unique<SectionGrip> (*this, section);
        listBody.addChildComponent (sectionGrip[section].get());
        sectionHeight[section] = loadIntProperty (sectionKey (section), 0, 0, 1600);
        moduleHandle[section] = std::make_unique<ModuleHandle> (*this, section);
        listBody.addChildComponent (moduleHandle[section].get());
        sectionZone[section] = loadIntProperty (("moduleZone" + juce::String (section)).toRawUTF8(), zoneMiddle, 0, zoneCount - 1);

        sectionFolded[section] = loadFlagProperty (("moduleFold" + juce::String (section)).toRawUTF8());
    }

    for (int zone = 0; zone < zoneCount; ++zone)
    {
        zoneView[zone] = std::make_unique<ZoneView>();
        auto& view = zoneView[zone]->view;
        view.setViewedComponent (&zoneView[zone]->body, false);
        view.setScrollBarsShown (true, false);
        view.setScrollBarThickness (8);
        // The browser's bars and page are laid over its slot, so a scroll lays them out again.
        view.onScroll = [this, zone]
        {
            if (! placingZones && browserInZone() && browserSlot.getParentComponent() == &zoneView[zone]->body)
                resized();
        };
        addChildComponent (view);
    }

    for (int which = 0; which < 4; ++which)
    {
        zoneEdge[which] = std::make_unique<ZoneEdge> (*this, which);
        addChildComponent (zoneEdge[which].get());
        zoneSize[which] = loadIntProperty (("zoneSize" + juce::String (which)).toRawUTF8(), zoneSize[which], 120, 4000);
        zoneSide[which] = std::make_unique<SideGrip> (*this, which % 2 == 0 ? -1 : 1, which / 2);
        addChildComponent (zoneSide[which].get());
    }

    for (int which = 0; which < 2; ++which)
        zoneWidth[which] = loadIntProperty (("zoneWidth" + juce::String (which)).toRawUTF8(), 0, 0, 8000);

    zoneDrop = std::make_unique<ZoneDrop> (*this);
    addChildComponent (zoneDrop.get());
    modularMode = loadFlagProperty ("modularMode");

    updateLife = std::make_shared<std::atomic<bool>> (true);
    theme = std::make_unique<Theme>();
    setLookAndFeel (theme.get());
    // Pop-up menus are windows of their own, outside this component, so the theme is the
    // default too: every drop-down, in every panel, gets the same dark menu.
    juce::LookAndFeel::setDefaultLookAndFeel (theme.get());
    setOpaque (true);
    menuBar.setModel (this);
    menuBar.setOpaque (true);
    addAndMakeVisible (menuBar);

    formatManager.registerBasicFormats();

    const auto savedAudio = appDataFolder().getChildFile ("audio-device.xml");
    const std::unique_ptr<juce::XmlElement> savedAudioState = savedAudio.existsAsFile()
                                                                  ? juce::XmlDocument::parse (savedAudio)
                                                                  : nullptr;
    auto audioError = deviceManager.initialise (0, 2, savedAudioState.get(), true);
    outputLevel.setSource (&transport);
    outputLevel.setTransport (&transport);
    sourcePlayer.setSource (&outputLevel);
    levelMeter.setTap (&outputLevel);
    deviceOutput.owner = this;
    deviceManager.addAudioCallback (&deviceOutput);
    deviceManager.addChangeListener (this);
    addMouseListener (&deviceBackgroundClicks, true);
    mixerLink = std::make_unique<MixerLink> (
        [this]
        {
            const auto type = deviceManager.getCurrentAudioDeviceType();
            return type == "ASIO" || type == "Windows Audio (Exclusive Mode)";
        },
        [safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            if (safe != nullptr && safe->alive)
                safe->applyClipGain();
        });
    mixerLink->prepareForOutput (deviceManager.getCurrentAudioDeviceType() == "Windows Audio (Exclusive Mode)");
    transport.addChangeListener (this);

    const auto legacyClips = juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("Bug Clips");
    outputFolder = defaultClipFolder();

    // A folder whose place is gone (the app's folder was moved or renamed) is not made again
    // there; the default takes over. One that was only deleted, in a place still there, is.
    if (const auto savedFolder = loadSaveFolder();
        savedFolder.getFullPathName().isNotEmpty() && (savedFolder.isDirectory() || savedFolder.getParentDirectory().isDirectory()))
    {
        const auto created = savedFolder.createDirectory();
        // The old default sat beside the exe, so it was stored without being chosen. Move off it.
        const bool legacy = savedFolder.getFullPathName().equalsIgnoreCase (legacyClips.getFullPathName())
                         || savedFolder == besideExecutableFolder();

        if (! legacy && created.wasOk() && savedFolder.isDirectory())
            outputFolder = savedFolder;
    }

    if (outputFolder == defaultClipFolder())
        storeSaveFolder (outputFolder);

    const double savedPageVolume = loadUnitProperty ("pageVolume", 1.0);
    pageMuted = loadFlagProperty ("pageMuted");
    pageVolumeHeld = savedPageVolume > 0.0005 ? savedPageVolume : 1.0;
    const double pageBootGain = pageMuted ? 0.0 : savedPageVolume;
    const juce::String pageVolumeBoot =
        "window.__bugPageGain=" + juce::String (pageBootGain, 4)
        + ";window.__bugPageLevel=" + juce::String (savedPageVolume, 4)
        + ";window.__bugPageMuted=" + juce::String (pageMuted ? "true" : "false") + ";";

    auto pageEpoch = std::make_shared<int> (0);
    auto pageTries = std::make_shared<int> (0);
    auto options = juce::WebBrowserComponent::Options{}
                       .withKeepPageLoadedWhenBrowserIsHidden()
                      #if JUCE_WINDOWS
                       .withBackend (juce::WebBrowserComponent::Options::Backend::webview2)
                       .withWinWebView2Options (juce::WebBrowserComponent::Options::WinWebView2{}
                                                    .withUserDataFolder (webViewProfileFolder())
                                                    .withBackgroundColour (juce::Colour (0xff000000)))
                      #endif
                       .withNativeIntegrationEnabled()
                       .withResourceProvider (shellResource)
                       .withUserScript (shellBackgroundScript)
                       .withUserScript (juce::String (pageCropInstall) + pageCropBootScript)
                       .withUserScript (pageEditBootScript)
                       .withUserScript (pageLocationScript)
                       .withUserScript (pageVolumeBoot)
                       .withUserScript (getCaptureScript())
                       .withNativeFunction ("bugPush", [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::Array<juce::var>& args, auto complete)
                                            {
                                                const juce::var payload = args.isEmpty() ? juce::var() : args[0];
                                                complete (juce::var());
                                                juce::MessageManager::callAsync ([safe, payload]
                                                {
                                                    if (safe != nullptr)
                                                        safe->handlePayload (payload);
                                                });
                                            });

    browser = std::make_unique<BugBrowser> (options, [this, pageEpoch, pageTries] (const juce::String& url)
    {
        // WebView reports some failed loads as a data page titled "Error code".
        // Leave the address alone. pageFailed tries the real address once.
        if (url.startsWithIgnoreCase ("data:") && url.containsIgnoreCase ("Error code:"))
            return;

        ++*pageEpoch;
        *pageTries = 0;
        injectCapture();

        if (recording)
        {
            setRecordingUi (false);
            recordingId.clear();
            auto dropped = false;

            for (auto& clip : clips)
            {
                if (clip.status == "capturing")
                {
                    clip.status = "incomplete capture";
                    dropped = true;
                }
            }

            if (dropped)
                refresh();

            setStatus ("Recording stopped because the page changed");
        }

        if (url.startsWithIgnoreCase ("about:"))
        {
            browser->evaluateJavascript (shellBackgroundScript);
            browser->goToURL (shellPageUrl());
            return;
        }

        if (isShellPage (url))
        {
            if (address.getText().trim().isEmpty())
            {
                address.setText (defaultSiteUrl, juce::dontSendNotification);
                address.showFromStart();
                hideHome();

                if (browser != nullptr)
                    browser->goToURL (defaultSiteUrl);
            }
        }
        else if (url.isNotEmpty())
        {
            address.setText (url, juce::dontSendNotification);
            address.showFromStart();
            pendingLiveUrl = url;
            rememberPage (url);
            hideHome();
            revealBrowser();
        }

        updateStar();
        restorePageCrop();
    });

    browser->setOpaque (true);
    addChildComponent (*browser);
   #if ! JUCE_MAC
    browser->pageFailed = [safe = juce::Component::SafePointer<MainComponent> (this), pageEpoch, pageTries]
    {
        if (safe == nullptr || *pageTries >= 1)
            return;

        const auto again = safe->address.getText().trim();

        if (! again.startsWithIgnoreCase ("http://") && ! again.startsWithIgnoreCase ("https://"))
            return;

        ++*pageTries;
        const int seen = *pageEpoch;
        juce::Timer::callAfterDelay (800, [safe, pageEpoch, pageTries, again, seen]
        {
            if (safe == nullptr || safe->browser == nullptr)
                return;

            if (*pageEpoch != seen)
            {
                *pageTries = 0;
                return;
            }

            safe->browser->goToURL (again);
        });
    };
   #endif
    homePanel = std::make_unique<HomePanel>();
    addChildComponent (*homePanel);
    addAndMakeVisible (address);
    addAndMakeVisible (findBox);
    addAndMakeVisible (findPrev);
    addAndMakeVisible (findNext);
    addAndMakeVisible (findClose);
    findBox.setVisible (false);
    findPrev.setVisible (false);
    findNext.setVisible (false);
    findClose.setVisible (false);
    addChildComponent (mothButton);
    addChildComponent (logoWord);
    addAndMakeVisible (appName);
    addAndMakeVisible (backButton);
    addAndMakeVisible (forwardButton);
    addAndMakeVisible (refreshButton);
    addAndMakeVisible (starButton);
    addAndMakeVisible (menuButton);
    addChildComponent (minimiseButton);
    addChildComponent (maximiseButton);
    addChildComponent (closeButton);
    addAndMakeVisible (formatBox);
    addAndMakeVisible (depthBox);
    addAndMakeVisible (matchPageButton);
    matchPageButton.setMouseClickGrabsKeyboardFocus (false);
    addAndMakeVisible (rateBox);

    addAndMakeVisible (playbackBox);
    addAndMakeVisible (sourceBox);
    addAndMakeVisible (lengthBox);
    addAndMakeVisible (startBox);
    addAndMakeVisible (endBox);
    addAndMakeVisible (folderButton);
    addAndMakeVisible (takeModeBox);
    addAndMakeVisible (takeKindBox);
    addChildComponent (videoFormatBox);
    addAndMakeVisible (downloadButton);
    addAndMakeVisible (pageVolumeButton);
    addAndMakeVisible (pageVolumeDial);
    addChildComponent (pageVolumePercent);
    addAndMakeVisible (openFolderButton);
    addAndMakeVisible (savePath);
    addAndMakeVisible (skipBackButton);
    addAndMakeVisible (playButton);
    addAndMakeVisible (pauseButton);
    addAndMakeVisible (recordButton);
    addAndMakeVisible (stopButton);
    addAndMakeVisible (tempoButton);
    addChildComponent (tempoPanel);
    tempoPanel.addAndMakeVisible (tempoBox);
    tempoPanel.addAndMakeVisible (tapButton);
    tempoPanel.addAndMakeVisible (metronomeKnob);
    tempoPanel.addAndMakeVisible (beatsBox);
    tempoPanel.addAndMakeVisible (meterSlash);
    tempoPanel.addAndMakeVisible (unitBox);

    tempoPanel.addAndMakeVisible (countInToggle);
    tempoPanel.addAndMakeVisible (recordClickToggle);

    countInEnabled = loadFlagProperty ("countIn");
    countInToggle.setToggleState (countInEnabled, juce::dontSendNotification);
    countInToggle.setTooltip ("4-count: when Rec is pressed on the sequencer, the piano roll, or the Looper, one bar of clicks "
                              "plays first and recording starts on the next downbeat. Press Rec again to stop the count-in.");
    countInToggle.onClick = [this]
    {
        countInEnabled = countInToggle.getToggleState();
        storeFlag ("countIn", countInEnabled);
        setStatus (countInEnabled ? "Recording starts after a bar of clicks." : "Recording starts at once.");
    };
    recordClickToggle.setToggleState (loadFlagProperty ("metronomeWhenRecording"), juce::dontSendNotification);
    outputLevel.setMetronomeWhenRecording (recordClickToggle.getToggleState());
    recordClickToggle.setTooltip ("The metronome clicks only while the sequencer, the piano roll, or the Looper records "
                                  "(and through a count-in), whether the metronome is on or off.");
    recordClickToggle.onClick = [this]
    {
        const bool on = recordClickToggle.getToggleState();
        outputLevel.setMetronomeWhenRecording (on);
        storeFlag ("metronomeWhenRecording", on);
        setStatus (on ? "The metronome clicks only while recording." : "The metronome follows its switch.");
    };
    addAndMakeVisible (tuneButton);
    addChildComponent (tunerPanel);
    addAndMakeVisible (spectrumButton);
    addChildComponent (spectrumPanel);
    spectrumPanel.setOpaque (true);
    addAndMakeVisible (eqButton);
    addChildComponent (eqPanel);
    addAndMakeVisible (fxButton);
    addAndMakeVisible (glitchButton);
    addAndMakeVisible (samplerButton);
    addAndMakeVisible (vocoderButton);
    addChildComponent (fxPanel);
    addChildComponent (glitchPanel);
    addChildComponent (vocoderPanel);
    addAndMakeVisible (dynamicsButton);
    addAndMakeVisible (masterButton);
    addChildComponent (dynamicsPanel);
    dynamicsPanel.adopt (compPanel, limitPanel);
    dynamicsPanel.onRoute = [this] { publishEffectRoutes(); };
    {
        static const char* insertKey[7][3] = {
            { "insDrum0", "insDrum1", "insDrum2" },
            { "insSeq0", "insSeq1", "insSeq2" },
            { "insSynth0", "insSynth1", "insSynth2" },
            { "insPiano0", "insPiano1", "insPiano2" },
            { "insSampler0", "insSampler1", "insSampler2" },
            { "insBeat0", "insBeat1", "insBeat2" },
            { "insVoc0", "insVoc1", "insVoc2" }
        };
        bool sawInsert = false;

        for (int channel = 0; channel < 7; ++channel)
            for (int slot = 0; slot < 3; ++slot)
            {
                const int stored = loadIntProperty (insertKey[channel][slot], -1, -1, 5);

                if (stored >= 0)
                {
                    mixInsert[channel][slot] = stored;
                    sawInsert = true;
                }
            }

        driveRoute = loadIntProperty ("driveRoute", 0, 0, 4);
        glitchRoute = loadIntProperty ("glitchRoute", 0, 0, 4);
        dynamicsRoute = loadIntProperty ("dynamicsRoute", 0, 0, 4);

        if (! sawInsert)
        {
            const auto placeOld = [this] (int effect, int oldRoute)
            {
                int channel = -1;

                if (oldRoute == 1)
                    channel = 2;
                else if (oldRoute == 2)
                    channel = 4;
                else if (oldRoute == 3)
                    channel = 1;
                else if (oldRoute == 4)
                    channel = 3;

                if (channel < 0)
                    return;

                for (int slot = 0; slot < 3; ++slot)
                    if (mixInsert[channel][slot] == 0)
                    {
                        mixInsert[channel][slot] = effect;
                        break;
                    }
            };
            placeOld (4, driveRoute);
            placeOld (3, dynamicsRoute);
            placeOld (5, glitchRoute);
        }

        for (int channel = 0; channel < 7; ++channel)
            for (int kind = 0; kind < 3; ++kind)
                channelStripMix[channel][kind] = 1.0f;

        static const char* stripKey[7][3] = {
            { "stDrumEq", "stDrumFx", "stDrumDyn" },
            { "stSeqEq", "stSeqFx", "stSeqDyn" },
            { "stSynthEq", "stSynthFx", "stSynthDyn" },
            { "stPianoEq", "stPianoFx", "stPianoDyn" },
            { "stSamplerEq", "stSamplerFx", "stSamplerDyn" },
            { "stBeatEq", "stBeatFx", "stBeatDyn" },
            { "stVocEq", "stVocFx", "stVocDyn" }
        };
        static const char* mixKey[7][3] = {
            { "stDrumEqMix", "stDrumFxMix", "stDrumDynMix" },
            { "stSeqEqMix", "stSeqFxMix", "stSeqDynMix" },
            { "stSynthEqMix", "stSynthFxMix", "stSynthDynMix" },
            { "stPianoEqMix", "stPianoFxMix", "stPianoDynMix" },
            { "stSamplerEqMix", "stSamplerFxMix", "stSamplerDynMix" },
            { "stBeatEqMix", "stBeatFxMix", "stBeatDynMix" },
            { "stVocEqMix", "stVocFxMix", "stVocDynMix" }
        };
        bool sawStrip = false;

        for (int channel = 0; channel < 7; ++channel)
            for (int kind = 0; kind < 3; ++kind)
            {
                const int stored = loadIntProperty (stripKey[channel][kind], -1, -1, 1);

                if (stored >= 0)
                {
                    channelStripOn[channel][kind] = stored != 0;
                    sawStrip = true;
                }

                channelStripMix[channel][kind] = (float) loadDoubleProperty (mixKey[channel][kind], 1.0, 0.0, 1.0);
            }

        if (! sawStrip)
        {
            for (int channel = 0; channel < 7; ++channel)
                for (int slot = 0; slot < 3; ++slot)
                {
                    const int effect = mixInsert[channel][slot];
                    int kind = -1;

                    if (effect == 1)
                        kind = 0;
                    else if (effect == 2)
                        kind = 1;
                    else if (effect == 3)
                        kind = 2;

                    if (kind >= 0)
                        channelStripOn[channel][kind] = true;
                }
        }

        for (int channel = 0; channel < 7; ++channel)
            for (int slot = 0; slot < 3; ++slot)
                mixInsert[channel][slot] = 0;

        mixerChannel = loadIntProperty ("mixerStrip", 0, 0, 6);
        publishChannelStrip();
        publishEffectRoutes();
    }
    addAndMakeVisible (driveButton);
    addChildComponent (drivePanel);
    addAndMakeVisible (arpButton);
    addChildComponent (arpPanel);
    addAndMakeVisible (filterButton);
    addAndMakeVisible (beatButton);
    addAndMakeVisible (arrangeButton);
    addAndMakeVisible (mixerButton);
    addChildComponent (beatPanel);
    beatPanel.setOpaque (true);
    addAndMakeVisible (drumButton);
    addAndMakeVisible (editButton);
    addAndMakeVisible (seqButton);
    addAndMakeVisible (keysButton);
    addAndMakeVisible (rollButton);
    addChildComponent (keyboard.panel());
    addChildComponent (keyboard.rollPanel());
    addChildComponent (drumRack.rackPanel());
    addChildComponent (drumRack.sequencePanel());
    addChildComponent (drumRack.editPanel());
    table.addMouseListener (this, true);
    addAndMakeVisible (listViewport);
    listViewport.setViewedComponent (&listBody, false);
    listViewport.setScrollBarsShown (false, false, true, false);
    listViewport.setScrollBarThickness (8);
    listViewport.getVerticalScrollBar().addListener (this);
    chunkyScrollLook = std::make_unique<ChunkyScrollLook>();
    clipYBar.setLookAndFeel (chunkyScrollLook.get());
    workXBar.setLookAndFeel (chunkyScrollLook.get());
    addChildComponent (workXBar);
    workXBar.setAutoHide (false);
    workXBar.addListener (this);
    listViewport.getHorizontalScrollBar().addListener (this);
    addChildComponent (clipXBar);
    clipXBar.setAutoHide (false);
    clipXBar.addListener (this);
    addChildComponent (clipYBar);
    clipYBar.setAutoHide (false);
    clipYBar.addListener (this);
    listBody.addChildComponent (tempoPanel);
    listBody.addChildComponent (tunerPanel);
    listBody.addChildComponent (spectrumPanel);
    listBody.addChildComponent (eqPanel);
    listBody.addChildComponent (fxPanel);
    listBody.addChildComponent (glitchPanel);
    listBody.addChildComponent (sampler);
    listBody.addChildComponent (vocoderPanel);
    listBody.addChildComponent (dynamicsPanel);
    listBody.addChildComponent (masterPanel);
    listBody.addChildComponent (drivePanel);
    listBody.addChildComponent (arpPanel);
    listBody.addChildComponent (midiTools);
    midiTools.adoptArp (arpPanel);
    midiTools.adoptGrabber (noteGrabber);
    listBody.addChildComponent (filterPanel);
    listBody.addChildComponent (beatPanel);
    // The arrange view is created after the saved tracks load.
    listBody.addChildComponent (drumRack.rackPanel());
    listBody.addChildComponent (drumRack.editPanel());
    listBody.addChildComponent (drumRack.sequencePanel());
    listBody.addChildComponent (keyboard.panel());
    listBody.addChildComponent (keyboard.rollPanel());
    listBody.addAndMakeVisible (table);
    listBody.addMouseListener (this, true);
    if (auto* clipScroll = table.getViewport())
    {
        // The list scrolls inside its own window, with slim bars like a device's.
        clipScroll->setScrollBarThickness (10);
        clipScroll->getHorizontalScrollBar().addListener (this);
    }
    addAndMakeVisible (outDial);
    addAndMakeVisible (inDial);
    addAndMakeVisible (clipVolumeDial);
    addAndMakeVisible (waveform);
    setupModes();
    addAndMakeVisible (paneSplitter);
    addAndMakeVisible (focusLeft);
    addAndMakeVisible (focusRight);
    addAndMakeVisible (pageCropper);
    focusLeft.setVisible (false);
    focusRight.setVisible (false);
    waveform.onCrop = [this] (int start, int end) { applyCrop (start, end); };
    waveform.onCropFinished = [this]
    {
        if (waveSampler)
        {
            // The handles are the Sampler's Start and End knobs.
            samplerShownStart = -1.0f;
            showSamplerWaveform();
            setStatus ("Sampler start " + juce::String (juce::roundToInt (samplerShownStart * 100.0f)) + "%, end "
                       + juce::String (juce::roundToInt (sampler.endPoint() * 100.0f)) + "%.");
            return;
        }

        const bool padWave = drumWaveEdit;

        if (drumWaveEdit)
        {
            drumWaveEdit = false;
            drumRack.endEdit();
        }

        if (padWave)
            return;

        const int row = activeRow();

        if (row < 0 || row >= (int) clips.size())
        {
            historyArmed = false;
            return;
        }

        auto& clip = clips[(size_t) row];
        const bool unchanged = historyArmed && sameClipEdit (historyBefore, clip);

        if (! unchanged)
            measureBpm (clip);

        table.repaint();
        storeClipList();
        commitClipHistory (clip);
        setStatus (cropCaption (clip));
        refreshTuner();
        refreshSpectrum();

        if (playingRow == row && transport.isPlaying())
            previewRow (row);
    };
    waveform.onLoop = [this] (bool on) { applyLoop (on); };
    waveform.onFades = [this] (int fadeInSamples, int fadeOutSamples) { applyWaveFades (fadeInSamples, fadeOutSamples); };
    waveform.onFadeFinished = [this]
    {
        if (! drumWaveEdit)
            return;

        drumWaveEdit = false;
        drumRack.endEdit();
    };
    waveform.onSeek = [this] (int sample) { seekWaveform (sample); };
    waveform.onGesture = [this] (const juce::MouseEvent& event)
    {
        if (waveKeyMatches (waveZoomInKey, event))
            return 1;

        if (waveKeyMatches (waveZoomOutKey, event))
            return 2;

        if (waveKeyMatches (wavePanKey, event))
            return 3;

        return 0;
    };
    waveform.onWheel = [this] (const juce::ModifierKeys& mods, float wheelUp)
    {
        return wheelGesture (mods, wheelUp);
    };
    waveform.onZoom = [this] (int sample, bool inward) { zoomWaveform (sample, inward); };
    waveform.onPan = [this] (int sampleDelta) { panWaveform (sampleDelta); };
    waveform.onZoomHeld = [this] { return waveZoomHeld(); };
    waveform.onMenu = [this] { showWaveMenu(); };
    loadWaveKeys();
    addChildComponent (workBar);
    workBar.setVisible (false);
    workBar.onHover = [this] (bool over)
    {
        if (over)
            showHint (workText.isNotEmpty() ? workText + "." : juce::String ("Working."));
        else
            clearHint();
    };
    addChildComponent (analysisNoteLabel);
    addChildComponent (workStop);
    styleToolButton (workStop);
    workStop.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe7e9ea));
    workStop.setMouseClickGrabsKeyboardFocus (false);
    workStop.onClick = [this] { cancelGrabs(); };
    hintOnHover (workStop, "Stop grabbing. Every sound still downloading or being taken from the page is dropped.");
    addChildComponent (workLabel);
    workLabel.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
    workLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    workLabel.setFont (juce::FontOptions (13.0f));
    workLabel.setJustificationType (juce::Justification::centredRight);
    workLabel.setBorderSize ({});
    workLabel.setMinimumHorizontalScale (1.0f);
    workLabel.setInterceptsMouseClicks (false, false);
    analysisNoteLabel.setVisible (false);
    analysisNoteLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
    analysisNoteLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    analysisNoteLabel.setFont (juce::FontOptions (13.5f));
    analysisNoteLabel.setJustificationType (juce::Justification::centredLeft);
    analysisNoteLabel.setBorderSize ({});
    analysisNoteLabel.setMinimumHorizontalScale (1.0f);
    analysisNoteLabel.setInterceptsMouseClicks (true, false);
    addAndMakeVisible (levelMeter);
    levelMeter.setMouseClickGrabsKeyboardFocus (false);
    addAndMakeVisible (status);
    addChildComponent (statusMark);
    statusMark.setInterceptsMouseClicks (false, false);
    statusMark.setDrawable (loadIcon ("info.svg", juce::Colour (0xff9197a1), false));

    findBox.setFont (juce::FontOptions (14.5f));
    findBox.setJustification (juce::Justification::centredLeft);
    findBox.setIndents (8, 0);
    findBox.setScrollbarsShown (false);
    findBox.setTextToShowWhenEmpty ("Find on page", juce::Colour (0xff9197a1));
    hintOnHover (findBox, "Enter finds the next match. Shift+Enter finds the previous. Escape closes find.");
    findBox.onNext = [this] { findOnPage (false); };
    findBox.onPrevious = [this] { findOnPage (true); };
    findBox.onDismiss = [this] { hideFind(); };
    findBox.isFindKey = [this] (const juce::KeyPress& key) { return hotkeyMatches (hkFind, key); };
    findPrev.onClick = [this] { findOnPage (true); };
    findNext.onClick = [this] { findOnPage (false); };
    findClose.onClick = [this] { hideFind(); };

    address.setTextToShowWhenEmpty ("Search Google or a site", juce::Colour (0xff9197a1));
    address.setFont (juce::FontOptions (16.5f));
    address.setMultiLine (false);
    address.setReturnKeyStartsNewLine (false);
    address.setJustification (juce::Justification::centredLeft);
    address.setIndents (8, 0);
    address.setScrollbarsShown (false);
    address.onReturnKey = [this] { goToAddress (true); };
    address.onTextChange = [this] { updateStar(); };
    address.onFocusLeft = [this] { applyLiveLocation(); };

    backButton.onClick = [this] { goBack(); };
    forwardButton.onClick = [this] { goForward(); };
    refreshButton.onClick = [this] { reloadPage(); };
    starButton.onClick = [this] { saveOrForgetPage(); };
    menuButton.onClick = [this] { showBookmarks(); };
    hintOnHover (menuButton, "Saved pages, folders, and Report a bug.");
    minimiseButton.onClick = [this] { windowMinimise(); };
    maximiseButton.onClick = [this] { windowMaximise(); };
    closeButton.onClick = [this] { windowClose(); };
    logoWord.setFont (juce::FontOptions (15.0f).withStyle ("Bold"));
    logoWord.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
    logoWord.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    logoWord.setJustificationType (juce::Justification::centredLeft);
    logoWord.setBorderSize ({});
    logoWord.onClick = [this] { returnHome(); };
    mothButton.onClick = [this] { returnHome(); };
    mothButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    mothButton.setFittedDrawables (loadIcon ("nokk-mark.svg", juce::Colour (0xffe7e9ea), false),
                                    loadIcon ("nokk-mark.svg", juce::Colours::white, false));
    appName.setFont (juce::FontOptions (15.0f).withStyle ("Bold"));
    appName.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
    appName.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    appName.setJustificationType (juce::Justification::centredLeft);
    appName.setBorderSize ({});
    appName.onClick = [this] { returnHome(); };
    folderButton.onClick = [this] { chooseFolder(); };
    openFolderButton.onClick = [this] { openSaveFolder(); };
    skipBackButton.onClick = [this] { skipBackClicked(); };
    skipBackButton.setOpaque (false);
    hintOnHover (skipBackButton, "Rewind. The selected clip plays again from the beginning.");
    playButton.onClick = [this] { playClicked(); };
    playButton.setOpaque (false);
    pauseButton.setOpaque (false);
    stopButton.setOpaque (false);
    recordButton.setOpaque (false);
    pauseButton.onClick = [this] { pauseClicked(); };
    recordButton.onClick = [this] { recordClicked(); };
    loopTransportButton.setOpaque (false);
    loopTransportButton.setClickingTogglesState (false);
    loopTransportButton.onClick = [this] { loopTransportClicked(); };
    hintOnHover (loopTransportButton, "Loop: the picked clip, or the video in Video mode, plays over and over.");
    addAndMakeVisible (loopTransportButton);
    stopButton.onClick = [this] { stopClicked(); };
    styleToolButton (tempoButton);
    tempoButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    tempoButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    tempoButton.setMouseClickGrabsKeyboardFocus (false);
    tempoButton.setClickingTogglesState (true);
    tempoButton.onClick = [this]
    {
        tempoOpen = tempoButton.getToggleState();

        if (! tempoOpen)
            if (auto* focused = juce::Component::getCurrentlyFocusedComponent())
                if (focused == &tempoBox || focused == &beatsBox || focused == &unitBox)
                    focused->giveAwayKeyboardFocus();

        resized();
    };
    hintOnHover (tempoButton, "Tempo for the sequencer, the piano roll, and the metronome. Opens the speed, tap, click level, and time signature.");
    auto styleNumber = [] (juce::TextEditor& box)
    {
        box.setMultiLine (false);
        box.setReturnKeyStartsNewLine (false);
        box.setScrollbarsShown (false);
        box.setJustification (juce::Justification::centred);
        box.setBorder (juce::BorderSize<int> (1));
        box.setIndents (4, 0);
        box.setFont (juce::FontOptions (13.0f));
        box.setSelectAllWhenFocused (true);
        box.setColour (juce::TextEditor::backgroundColourId, juce::Colours::black);
        box.setColour (juce::TextEditor::textColourId, juce::Colour (0xffe7e9ea));
        box.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff6e7681));
        box.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff9197a1));
    };
    styleNumber (tempoBox);
    tempoBox.setIndents (2, 0);
    tempoBox.setInputRestrictions (5, "0123456789.");
    metronomeBpm = clampTempo (loadDoubleProperty ("metronomeBpm", 120.0, 20.0, 300.0));
    // The metronome, the looper, and everything else timed by the audio side start at the saved
    // tempo too. Only the sequencer and roll got it before, so the click ran at 120 until the tempo was touched.
    outputLevel.setDrumBpm (metronomeBpm);
    outputLevel.setMetronomeBpm (metronomeBpm);
    tempoBox.shown = metronomeBpm;
    tempoBox.setText (tempoLabel (metronomeBpm), juce::dontSendNotification);
    tempoBox.setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    hintOnHover (tempoBox, "Tempo for the sequencer, the piano roll, and the metronome, from 20 to 300. Drag up or down, or type a number. One decimal, such as 88.5, is fine.");
    tempoBox.onScrub = [this] (double bpm, bool store) { setMetronomeTempo (bpm, store); };
    styleNumber (beatsBox);
    styleNumber (unitBox);
    beatsBox.setInputRestrictions (2, "0123456789");
    unitBox.setInputRestrictions (2, "0123456789");
    meterBeats = loadIntProperty ("meterBeats", 4, 1, 12);
    meterUnit = nearestMeterUnit (loadIntProperty ("meterUnit", 4, 2, 16));
    gridDivision = loadIntProperty ("gridDivision", 16, 1, DrumRack::noGrid);
    rollGridDivision = loadIntProperty ("rollGrid", gridDivision, 1, KeyboardSynth::noGrid);
    gridDivision = gridThatFits (meterBeats, meterUnit, gridDivision);
    rollGridDivision = gridThatFits (meterBeats, meterUnit, rollGridDivision);

    if (gridDivision == 0 || rollGridDivision == 0)
    {
        meterBeats = 4;
        meterUnit = 4;
        gridDivision = 16;
        rollGridDivision = 16;
    }

    beatsBox.setText (juce::String (meterBeats), juce::dontSendNotification);
    unitBox.setText (juce::String (meterUnit), juce::dontSendNotification);
    beatsBox.onReturnKey = [this] { applyMeter(); };
    beatsBox.onFocusLost = [this] { applyMeter(); };
    unitBox.onReturnKey = [this] { applyMeter(); };
    unitBox.onFocusLost = [this] { applyMeter(); };
    hintOnHover (beatsBox, "Beats in a bar, from 1 to 12.");
    hintOnHover (unitBox, "The beat is a half, quarter, eighth, or sixteenth note: 2, 4, 8, or 16.");
    meterSlash.setFont (juce::FontOptions (13.0f));
    meterSlash.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
    meterSlash.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    meterSlash.setJustificationType (juce::Justification::centred);
    meterSlash.setInterceptsMouseClicks (false, false);
    outputLevel.setMeter (meterBeats, meterUnit);
    drumRack.setMeter (meterBeats, meterUnit, gridDivision);
    keyboard.setMeter (meterBeats, meterUnit, rollGridDivision);
    drumRack.onGrid = [this] (int grid) { applyDrumGrid (grid); };
    keyboard.onGrid = [this] (int grid) { applyRollGrid (grid); };
    drumRack.onGridRestored = [this] (int grid)
    {
        gridDivision = grid;
        storeIntProperty ("gridDivision", grid);
    };
    keyboard.onGridRestored = [this] (int grid)
    {
        rollGridDivision = grid;
        storeIntProperty ("rollGrid", grid);
    };
    tempoBox.onTextChange = [this]
    {
        const auto text = tempoBox.getText();
        const auto filtered = tempoDraftFrom (text);

        if (filtered == text)
            return;

        const int caret = tempoBox.getCaretPosition();
        tempoBox.setText (filtered, juce::dontSendNotification);
        tempoBox.setCaretPosition (juce::jmin (caret, filtered.length()));
    };
    tempoBox.onReturnKey = [this] { applyMetronomeBpm(); };
    tempoBox.onFocusLost = [this] { applyMetronomeBpm(); };
    metronomeLevel = loadUnitProperty ("metronomeLevel", metronomeLevel);
    // The app always opens silent: a click left on when it closed does not start again.
    const bool metronomeWasOn = false;
    metronomeKnob.setLevel (metronomeLevel);
    metronomeKnob.setOn (metronomeWasOn);
    metronomeKnob.setMouseClickGrabsKeyboardFocus (false);
    metronomeKnob.setRepaintsOnMouseActivity (true);
    outputLevel.setMetronome (metronomeWasOn, metronomeBpm);
    outputLevel.setMetronomeLevel (metronomeLevel);
    metronomeKnob.onToggle = [this] (bool on) { setMetronomeOn (on); };
    metronomeKnob.onLevel = [this] (float level) { setMetronomeLevel (level, false); };
    metronomeKnob.onCommit = [this] { storeUnitProperty ("metronomeLevel", metronomeLevel); };
    hintOnHover (metronomeKnob, "Metronome level. Drag up or down. Click to turn the click on or off. Double-click returns to the usual level.");
    styleMetaButton (tapButton);
    tapButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    tapButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    tapButton.setMouseClickGrabsKeyboardFocus (false);
    tapButton.onPressed = [this] (bool rightClick)
    {
        if (rightClick)
        {
            setTapEnabled (false);
            return;
        }

        if (! tapEnabled)
            setTapEnabled (true);

        tapTempo();
    };
    hintOnHover (tapButton, "Tap a steady tempo. The hotkey works while the label is bright. Right-click to turn tap off.");
    styleToolButton (tuneButton);
    tuneButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    tuneButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    tuneButton.setMouseClickGrabsKeyboardFocus (false);
    tuneButton.setClickingTogglesState (true);
    concertA = loadIntProperty ("concertA", 440, 432, 448);

    if (tunerPanel.pitchBox.indexOfItemId (concertA) < 0)
        concertA = 440;

    updatingConcert = true;
    tunerPanel.pitchBox.setSelectedId (concertA, juce::dontSendNotification);
    updatingConcert = false;
    spectrumPanel.setConcert (concertA);
    tunerPanel.pitchBox.onChange = [this]
    {
        if (updatingConcert)
            return;

        const int hz = tunerPanel.pitchBox.getSelectedId();

        if (hz < 400)
            return;

        concertA = hz;
        storeIntProperty ("concertA", concertA);
        spectrumPanel.setConcert (concertA);
        applyAutoTune (autoTune, false);
        tunerKey.clear();
        tunerKeyTag.clear();
        ++tunerKeyGeneration;
        refreshTuner();
    };
    tuneButton.onClick = [this]
    {
        tunerOpen = tuneButton.getToggleState();
        tunerLiveSource = -1;

        if (tunerOpen)
        {
            tunerClipId.clear();
            refreshTuner();
        }

        refreshTunerMic();
        resized();
    };
    tunerPanel.sourceBox.onChange = [this]
    {
        tunerLiveSource = -1;
        tunerClipId.clear();
        refreshTunerMic();
        tickTuner();
    };
    spectrumPanel.onModeChange = [this]
    {
        spectrumSmooth.clear();
        refreshTunerMic();

        if (! spectrumPanel.isLive())
            refreshSpectrum();
    };
    liveTicker.onTick = [this] { tickLive(); };
    liveTicker.startTimerHz (30);
    hintOnHover (tuneButton, "Tuner for the selected clip. It opens on A, then moves to the note it hears. The line shows sharp or flat. 440 is the usual A. Auto-Tune tunes your microphone to a key and scale as you sing.");
    styleToolButton (spectrumButton);
    spectrumButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    spectrumButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    spectrumButton.setMouseClickGrabsKeyboardFocus (false);
    spectrumButton.setClickingTogglesState (true);
    spectrumButton.onClick = [this]
    {
        spectrumOpen = spectrumButton.getToggleState();

        if (spectrumOpen)
            refreshSpectrum();

        refreshTunerMic();
        resized();
    };
    hintOnHover (spectrumButton, "Frequency spectrum. Clip shows the selected clip standing still; Live shows what is playing as it moves. The peak shows its note.");
    styleToolButton (eqButton);
    eqButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    eqButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    eqButton.setMouseClickGrabsKeyboardFocus (false);
    eqButton.setClickingTogglesState (true);
    eqPanel.onBegin = [this] { beginEqEdit(); };
    eqPanel.onChange = [this] { applyEqFromPanel(); };
    eqPanel.onClipDrop = [this] (const juce::String& id) { pinEffectClip (routeEq, id); };
    fxPanel.onClipDrop = [this] (const juce::String& id) { pinEffectClip (routeFx, id); };
    drivePanel.onClipDrop = [this] (const juce::String& id) { pinEffectClip (routeDrive, id); };
    glitchPanel.onClipDrop = [this] (const juce::String& id) { pinEffectClip (routeGlitch, id); };
    dynamicsPanel.onClipDrop = [this] (const juce::String& id) { pinEffectClip (routeDyn, id); };
    arpPanel.onClipDrop = [this] (const juce::String& id) { pinEffectClip (routeArp, id); };
    eqPanel.onPick = [this] (const juce::String& id) { pickEffectTarget (routeEq, id); };
    fxPanel.onPick = [this] (const juce::String& id) { pickEffectTarget (routeFx, id); };
    drivePanel.onPick = [this] (const juce::String& id) { pickEffectTarget (routeDrive, id); };
    glitchPanel.onPick = [this] (const juce::String& id) { pickEffectTarget (routeGlitch, id); };
    dynamicsPanel.onPick = [this] (const juce::String& id) { pickEffectTarget (routeDyn, id); };
    arpPanel.onPick = [this] (const juce::String& id) { pickEffectTarget (routeArp, id); };
    eqPanel.onEnd = [this] { endEqEdit(); };
    eqButton.onClick = [this]
    {
        eqOpen = eqButton.getToggleState();

        if (eqOpen)
            refreshEqPanel();

        resized();
    };
    hintOnHover (eqButton, "EQ for the selected clip. Click a number to turn that filter on. With every number off, EQ is off. A dot shows only while it is on. Drag the dot to move frequency and gain. Filter chooses the shape. Slope is 12, 24, or 96 dB per octave for a low cut or high cut. 96 dB is a steep drop and does not raise the level. On a cut, gain is the level you keep, and Q only sharpens the corner. The name chooses Drums, Seq, Synth, Piano, Sampler, Looper, Vocoder, or a clip. Each one keeps its own EQ.");
    styleToolButton (fxButton);
    fxButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    fxButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    fxButton.setMouseClickGrabsKeyboardFocus (false);
    fxButton.setClickingTogglesState (true);
    fxPanel.onBegin = [this] { beginFxEdit(); };
    fxPanel.onChange = [this] { applyFxFromPanel(); };
    fxPanel.onEnd = [this] { endFxEdit(); };
    fxPanel.onLayout = [this] { resized(); };
    fxButton.onClick = [this]
    {
        fxOpen = fxButton.getToggleState();

        if (fxOpen)
            refreshFxPanel();

        resized();
    };
    hintOnHover (fxButton, "Reverb, delay, and chorus for the selected clip. Each one can be on or off. Mix, size, time, and the other settings are circular knobs. Drag up or down. Reverb can be a room, hall, plate, or spring. Delay time is a note at the current tempo. Opens under the tempo row. The name chooses Drums, Seq, Synth, Piano, Sampler, Looper, Vocoder, or a clip. Each one keeps its own FX.");
    styleToolButton (glitchButton);
    glitchButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    glitchButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    glitchButton.setMouseClickGrabsKeyboardFocus (false);
    glitchButton.setClickingTogglesState (true);
    glitchPanel.onBegin = [this] { beginGlitchEdit(); };
    glitchPanel.onChange = [this] { applyGlitchFromPanel(); };
    glitchPanel.onEnd = [this] { endGlitchEdit(); };
    glitchButton.onClick = [this]
    {
        glitchOpen = glitchButton.getToggleState();

        if (glitchOpen)
            refreshGlitchPanel();

        resized();
    };
    hintOnHover (glitchButton, "Glitch. Stutter, Reverse, and Crush. Drag a clip onto the name, or open the name to choose Drums, Seq, Synth, Piano, Sampler, Looper, Vocoder, or a clip. Each one keeps its own settings. Gate and Glitch share settings when they point at the same target. The saved clip stays dry until you right-click it and choose Crop.");
    styleToolButton (samplerButton);
    samplerButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    samplerButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    samplerButton.setMouseClickGrabsKeyboardFocus (false);
    samplerButton.setClickingTogglesState (true);
    samplerButton.onClick = [this]
    {
        samplerOpen = samplerButton.getToggleState();

        if (samplerOpen && sampler.isOn())
        {
            waveSampler = true;
            samplerShownStart = -1.0f;
            showSamplerWaveform();
        }
        else if (waveSampler)
        {
            waveSampler = false;
            waveformClipId.clear();
            updateWaveform();
        }

        resized();
    };
    sampler.onSampleChanged = [this]
    {
        if (! samplerOpen || samplerWaveApplying || ! sampler.isOn())
            return;

        waveSampler = true;
        showSamplerWaveform();
    };
    // Slice: its cuts show on the main wave, which shows the Sampler's sample while it slices.
    sampler.sliceTempo = [this] { return metronomeBpm; };
    sampler.onSlicesChanged = [this]
    {
        if (sampler.isSlicing() && sampler.isOn())
        {
            waveSampler = true;
            samplerShownStart = -1.0f;
            showSamplerWaveform();
        }
        else if (waveformClipId == "sampler")
        {
            waveform.setSlices ({});
        }
    };
    waveform.onSlices = [this] (std::vector<int> cuts)
    {
        if (waveformClipId == "sampler")
        {
            sampler.setSlicePoints (std::move (cuts));
            setStatus (juce::String ((int) sampler.slicePoints().size()) + " slices. To Drums puts them on the pads.");
        }
    };
    sampler.onSliceToDrums = [this] (std::shared_ptr<juce::AudioBuffer<float>> sample, double rate, const juce::String& name,
                                     const std::vector<int>& cuts, int end)
    {
        slicesToDrums (std::move (sample), rate, name, cuts, end);
    };
    sampler.onPower = [this] (bool on)
    {
        if (on && samplerOpen)
        {
            waveSampler = true;
            samplerShownStart = -1.0f;
            showSamplerWaveform();
        }
        else if (! on && waveSampler)
        {
            waveSampler = false;
            waveformClipId.clear();
            updateWaveform();
        }

        resized();
        setStatus (on ? "Sampler on." : "Sampler off. The wave shows the clip.");
    };
    hintOnHover (samplerButton, "Sampler. Drop a sample in the box, or press Load. The piano plays it at different pitches. Level, start, tune, the envelope, cutoff, and filter angle shape it. Reverse plays it backwards. The piano roll can play this sample.");
    sampler.onStatus = [this] (const juce::String& text) { setStatus (text); };
    styleToolButton (vocoderButton);
    vocoderButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    vocoderButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    vocoderButton.setMouseClickGrabsKeyboardFocus (false);
    vocoderButton.setClickingTogglesState (true);
    vocoderPanel.onChange = [this] { applyVocoderFromPanel(); };
    vocoderButton.onClick = [this]
    {
        vocoderOpen = vocoderButton.getToggleState();
        resized();
    };
    hintOnHover (vocoderButton, "Vocoder. The mic, the sequencer, or the piano roll speaks through the synth or the Sampler as you play it. The synth sits on C4 until you hold a note. Record prints Mic. Use headphones with a mic.");
    styleToolButton (dynamicsButton);
    dynamicsButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    dynamicsButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    dynamicsButton.setMouseClickGrabsKeyboardFocus (false);
    dynamicsButton.setClickingTogglesState (true);
    compPanel.readReduction = [this]
    {
        const int bus = effectRoute[routeDyn].bus;
        return bus >= 0 ? outputLevel.busGainReductionDb (bus) : outputLevel.gainReductionDb();
    };
    compPanel.onBegin = [this] { beginCompEdit(); };
    compPanel.onChange = [this] { applyCompFromPanel(); };
    compPanel.onEnd = [this] { endCompEdit(); };
    limitPanel.readReduction = [this]
    {
        const int bus = effectRoute[routeDyn].bus;
        return bus >= 0 ? outputLevel.busLimitReductionDb (bus) : outputLevel.limitReductionDb();
    };
    limitPanel.onBegin = [this] { beginLimitEdit(); };
    limitPanel.onChange = [this] { applyLimitFromPanel(); };
    limitPanel.onEnd = [this] { endLimitEdit(); };
    dynamicsPanel.onGateBegin = [this] { beginGateEdit(); };
    dynamicsPanel.onGateChange = [this] { applyGateFromDynamics(); };
    dynamicsPanel.onGateEnd = [this] { endGateEdit(); };
    dynamicsPanel.readGateInput = [this]
    {
        const int bus = effectRoute[routeDyn].bus;
        return bus >= 0 ? outputLevel.busGateInput (bus) : outputLevel.gateInputPeak();
    };
    dynamicsPanel.readGateClosed = [this]
    {
        const int bus = effectRoute[routeDyn].bus;
        return bus >= 0 ? outputLevel.busGateClosed (bus) : outputLevel.gateClosed();
    };
    dynamicsButton.onClick = [this]
    {
        dynamicsOpen = dynamicsButton.getToggleState();
        resized();

        if (dynamicsOpen)
        {
            refreshCompPanel();
            refreshLimitPanel();
            refreshDynamicsGate();
        }
    };
    // Chain, LUFS, and Scope: the finished mix's last stage, under the Mixer.
    // Master: Chain, LUFS, and Scope, the finished mix's last stage, under the Mixer.
    styleToolButton (masterButton);
    masterButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    masterButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    masterButton.setMouseClickGrabsKeyboardFocus (false);
    masterButton.setClickingTogglesState (true);
    masterButton.onClick = [this] { masterOpen = masterButton.getToggleState(); resized(); };
    hintOnHover (masterButton, "Master: the finished mix's last stage. Chain puts EQ, Dynamics, Color, Width, and a Limiter on the whole mix "
                               "in the order you drag them; LUFS measures the loudness; Scope shows the stereo.");
    chainPanel.setChain (&outputLevel.masterChain());
    lufsPanel.setChain (&outputLevel.masterChain());
    scopePanel.setChain (&outputLevel.masterChain());
    chainPanel.setSettings (MasterSettings::unpack (loadStringProperty ("masterChain")));
    lufsPanel.setTarget (chainPanel.settings().targetLufs);
    outputLevel.masterChain().set (chainPanel.settings());
    scopePanel.setImager (chainPanel.settings().imager);
    scopePanel.onImager = [this] (const ImagerSettings& next) { chainPanel.setImager (next); };
    chainPanel.onChange = [this] (const MasterSettings& next)
    {
        applyMasterSettings (next);
        lufsPanel.setTarget (next.targetLufs);
        scopePanel.setImager (next.imager);
    };
    lufsPanel.onTarget = [this] (float lufs) { chainPanel.setTarget (lufs); };
    lufsPanel.onMatch = [this] (float moreDb)
    {
        chainPanel.pushLimiter (moreDb);
        setStatus ("Match: the Chain's Limiter pushed " + juce::String (moreDb, 1) + " dB toward the target.");
    };
    hintOnHover (dynamicsButton, "Dynamics. Comp, Limit, and Gate share this button. Click one to turn it on. Click it again while it is showing to turn it off. None selected means Dynamics is off. Drag a clip onto the name, or open the name to choose Drums, Seq, Synth, Piano, Sampler, Looper, Vocoder, or a clip. Each one keeps its own settings. Gate and Glitch share settings when they point at the same target. The saved clip stays dry until you right-click it and choose Crop.");
    styleToolButton (driveButton);
    driveButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    driveButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    driveButton.setMouseClickGrabsKeyboardFocus (false);
    driveButton.setClickingTogglesState (true);
    drivePanel.onBegin = [this] { beginDriveEdit(); };
    drivePanel.onChange = [this] { applyDriveFromPanel(); };
    drivePanel.onEnd = [this] { endDriveEdit(); };
    driveButton.onClick = [this]
    {
        driveOpen = driveButton.getToggleState();
        resized();

        if (driveOpen)
            refreshDrivePanel();
    };
    hintOnHover (driveButton, "Color: Drive, Amp, Tape, and Exciter, each with its own On, in that order. The name chooses Drums, Seq, Synth, Piano, Sampler, Looper, Vocoder, or a clip. Each one keeps its own settings.");
    styleToolButton (arpButton);
    arpButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    arpButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    arpButton.setMouseClickGrabsKeyboardFocus (false);
    arpButton.setClickingTogglesState (true);
    arpPanel.onChange = [this] { applyArpFromPanel (false); };
    arpPanel.onCommit = [this] { applyArpFromPanel (true); };
    arpPanel.onLayout = [this] { resized(); };
    arpPanel.onPatternEdited = [this]
    {
        storeStringProperty ("arpCustom", arpCustom().toText());
        storeStringProperty ("arpSlots", arpPanel.slotsText());
    };
    arpButton.onClick = [this]
    {
        arpOpen = arpButton.getToggleState();
        resized();

        if (arpOpen)
            refreshArpPanel();
    };
    hintOnHover (arpButton, "MIDI. Arp plays the keys you hold as an arpeggio. Chord turns each key into a chord. Scale keeps every key in a key and scale, including the modes and your own. Map links the knobs, faders, and keys on a MIDI device to any knob or slider here.");

    styleToolButton (beatButton);
    beatButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    beatButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    beatButton.setMouseClickGrabsKeyboardFocus (false);
    beatButton.onClick = [this]
    {
        beatOpen = ! beatOpen;
        refreshBeatButton();

        if (beatOpen && beatOriginal != nullptr)
            showBeatWaveform();
        else if (! beatOpen && waveBeat)
        {
            waveBeat = false;
            waveformClipId.clear();
            updateWaveform();
        }

        resized();
    };
    hintOnHover (beatButton, "Looper. Pick 4, 8, 16, or 32 bars, then Rec records what you play into a layer. Each new Rec adds a layer on top, and every layer plays together. You can still drop a beat or a clip into the box to loop under your layers. The level is the Looper fader in Mixer.");
    styleMetaButton (arrangeButton);
    arrangeButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    arrangeButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    arrangeButton.setMouseClickGrabsKeyboardFocus (false);
    arrangeButton.onClick = [this]
    {
        arrangeOpen = ! arrangeOpen;
        refreshArrangeButton();
        resized();
    };
    hintOnHover (arrangeButton, "Arrange. Eight tracks. Drop a clip on a track, then play. The levels are the track faders in Mixer.");
    styleToolButton (mixerButton);
    mixerButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    mixerButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    mixerButton.setMouseClickGrabsKeyboardFocus (false);
    mixerButton.setClickingTogglesState (true);
    mixerButton.onClick = [this]
    {
        mixerOpen = mixerButton.getToggleState();

        if (mixerOpen && mixerPanel != nullptr)
            mixerPanel->syncFromOwner();

        resized();
    };
    hintOnHover (mixerButton, "Mixer. Out, In, browser, drums, sequencer, synth, piano, sampler, looper, vocoder, and the master. Desktop audio and Match browser volume are here.");
    styleToolButton (filterButton);
    filterButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    filterButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    filterButton.setMouseClickGrabsKeyboardFocus (false);
    filterButton.setClickingTogglesState (true);
    filterButton.onClick = [this]
    {
        filterOpen = filterButton.getToggleState();
        resized();
    };
    hintOnHover (filterButton, "Filter. Drag the dot on the grid: across is the cutoff, up is the resonance. Low, high, band, or notch, from 6 to 24 dB. It can change everything you hear, the playing clip, or one instrument. Load a clip to play through it, and the record button records the output while you play with it.");
    beatPanel.onPlay = [this]
    {
        // The beat being played is the one on the wave.
        if (beatOriginal != nullptr && ! waveBeat)
            showBeatWaveform();

        if (beatPanel.loopIsOn())
        {
            beatLoop = true;
            outputLevel.setBeatLoop (true);
        }

        toggleBeat();
    };
    beatPanel.onLoop = [this] (bool on)
    {
        beatLoop = on;
        outputLevel.setBeatLoop (on);
        storeFlag ("beatLoop", on);
    };
    beatPanel.onFile = [this] (const juce::File& file) { loadBeatFile (file, true); };
    beatPanel.onClip = [this] (const juce::String& id) { loadBeatClip (id); };
    beatPanel.onTick = [this]
    {
        const bool playing = outputLevel.isBeatPlaying();
        beatPanel.setPlaying (playing);

        if (beatOriginal != nullptr)
        {
            const double rate = juce::jmax (1000.0, outputLevel.getPlaybackRate());

            if (std::abs (rate - beatRenderedRate) > 1.0)
                publishBeat (false);

            beatPanel.setClock (outputLevel.getBeatPosition() / rate, outputLevel.getBeatLength() / rate);
        }

        refreshBeatButton();
    };
    loadSavedBeat();
    styleToolButton (drumButton);
    drumButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    drumButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    drumButton.setMouseClickGrabsKeyboardFocus (false);
    drumButton.onClick = [this]
    {
        drumOpen = ! drumOpen;
        refreshDrumButtons();
        resized();
    };
    hintOnHover (drumButton, "Drum rack. Drag a clip or drop a file onto a pad. Drag a loaded pad onto another pad to move the sample. The pad you left is empty. Left-click a pad to work on that sample. Right-click it, then Edit, opens Edit.");
    styleToolButton (editButton);
    editButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    editButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    editButton.setMouseClickGrabsKeyboardFocus (false);
    editButton.setClickingTogglesState (true);
    editButton.onClick = [this]
    {
        editOpen = editButton.getToggleState();
        resized();
    };
    hintOnHover (editButton, "Edit the sample you are working on. A drum pad, or a clip in the list. Dropping a clip on a pad leaves this closed. Right-click a pad, then Edit, opens it. The envelope has a dot for attack, decay, sustain, and release. Attack fades the start, Release fades the end, then Decay, Sustain, Length, and Pan. Volume and Transpose are spelled out. Start, end, and fades for a clip are on the wave.");
    drumRack.pitchEditsClip = [this]
    {
        const int row = activeRow();
        return wavePad < 0 && row >= 0 && row < (int) clips.size()
            && clips[(size_t) row].audio != nullptr
            && clips[(size_t) row].status != "capturing";
    };
    drumRack.shownPitch = [this]
    {
        if (wavePad < 0)
        {
            const int row = activeRow();

            if (row >= 0 && row < (int) clips.size())
                return clips[(size_t) row].pitch;
        }

        return drumRack.pitchOf (drumRack.getSelectedPad());
    };
    drumRack.onClipPitchBegin = [this] { beginClipPitchEdit(); };
    drumRack.onClipPitch = [this] (int semis) { setClipPitch (semis); };
    drumRack.onClipPitchCommit = [this] { commitClipPitchEdit(); };
    drumRack.clipEdit = [this]
    {
        DrumRack::SampleEdit edit;
        const int row = activeRow();

        if (row < 0 || row >= (int) clips.size())
            return edit;

        const auto& clip = clips[(size_t) row];

        // With Edit off the knobs show the edits waiting to come back.
        if (clip.editOff && clip.editStash.isNotEmpty())
            return sampleEditFromText (clip.editStash);

        const double rate = clip.sampleRate;
        edit.volume = clip.editVolume;
        edit.attack = clip.editAttack;
        edit.decay = clip.editDecay;
        edit.sustain = clip.editSustain;
        edit.release = clip.editRelease;
        edit.pitch = clip.pitch;
        edit.fine = clip.fine;
        edit.length = clip.editLength;
        edit.low = clip.editLow;
        edit.high = clip.editHigh;
        edit.pan = clip.editPan;
        edit.width = clip.editWidth;
        edit.reverse = clip.editReverse;
        return edit;
    };
    drumRack.onClipEditBegin = [this] { beginClipPitchEdit(); };
    drumRack.onClipEdit = [this] (DrumRack::SampleEdit edit) { applySampleEdit (edit); refreshClipShape(); };
    drumRack.onClipEditCommit = [this] { commitSampleEdit(); };
    drumRack.clipEditOn = [this]
    {
        const int row = activeRow();
        return row < 0 || row >= (int) clips.size() || ! clips[(size_t) row].editOff;
    };
    drumRack.onClipEditPower = [this] (bool on) { setClipEditOn (on); };
    drumRack.editTitle = [this]
    {
        if (wavePad >= 0)
            return juce::String();

        const int row = activeRow();

        if (row < 0 || row >= (int) clips.size())
            return juce::String();

        const auto shown = clips[(size_t) row].name;
        return shown.isEmpty() ? juce::String() : shown;
    };
    drumRack.onListClip = [this] (const juce::String& id) { chooseClipById (id); };
    drumRack.onPadSelected = [this] (int pad)
    {
        wavePad = pad;
        showPadWaveform();
        const auto sourceId = drumRack.sourceOf (pad);

        if (sourceId.isNotEmpty() && indexOf (sourceId) >= 0)
        {
            // Picking a pad selects its clip in the list but leaves the view where it is.
            // Scrolling to the clip pulled the work area down to the list on every pad click.
            selectionKeepsPad = true;
            chooseClipById (sourceId, false);
            selectionKeepsPad = false;
        }

        refreshClipVolume();
    };
    drumRack.onPadEdit = [this] (int pad)
    {
        wavePad = pad;
        waveSampler = false;

        if (! editOpen)
        {
            editOpen = true;
            editButton.setToggleState (true, juce::dontSendNotification);
            resized();
        }

        showPadWaveform();
        drumRack.refreshEdit();
        refreshClipVolume();
    };
    drumRack.onRegion = [this]
    {
        if (wavePad == drumRack.getSelectedPad())
            showPadWaveform();
    };
    drumRack.onEdited = [this] (const DrumRack::Snapshot& before)
    {
        if (! clipVolumeEditing)
            refreshClipVolume();

        if (applyingHistory)
            return;

        WorkEdit record;
        record.kind = WorkEdit::Kind::drums;
        record.drums = before;
        pushWork (std::move (record));
    };
    keyboard.onEdited = [this] (const KeyboardSynth::Snapshot& before)
    {
        if (applyingHistory)
            return;

        WorkEdit record;
        record.kind = WorkEdit::Kind::keys;
        record.keys = before;
        pushWork (std::move (record));
    };
    styleToolButton (seqButton);
    seqButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    seqButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    seqButton.setMouseClickGrabsKeyboardFocus (false);
    seqButton.onClick = [this]
    {
        seqOpen = ! seqOpen;
        refreshDrumButtons();
        resized();
    };
    hintOnHover (seqButton, "32-bar sequencer for the drum rack. The pen after the bar draws steps. Drag paints them on, or paints them off if you start on a lit step. Click the pen, or press B, for the normal cursor. The bars box sets how many bars are on screen, from 1 to 32. Each step is the same size. The first step of a bar is dark and the other steps are lighter. A hit is grey. Tempo sets the speed. The grid is separate from the piano roll. Rec writes pad hits onto the step that is playing. Bounce can mix every pad, bounce each pad, or write MIDI.");
    drumRack.setFormatManager (&formatManager);
    drumRack.setStorage (appDataFolder().getChildFile ("drum-rack"));
    drumRack.onStatus = [this] (const juce::String& text) { setStatus (text); };
    drumRack.onClipDrop = [this] (int pad, const juce::String& id)
    {
        const int row = indexOf (id);

        if (row < 0 || clips[(size_t) row].audio == nullptr)
            return;

        const auto& clip = clips[(size_t) row];
        const int start = keptStart (clip);
        const int end = keptEnd (clip);
        const int samples = juce::jmax (0, end - start);

        if (samples <= 0 || clip.sampleRate < 1000.0)
            return;

        juce::AudioBuffer<float> slice (clip.audio->getNumChannels(), samples);

        for (int channel = 0; channel < slice.getNumChannels(); ++channel)
            slice.copyFrom (channel, 0, *clip.audio, channel, start, samples);

        drumRack.assignAudio (pad, slice, clip.sampleRate, clip.name, clip.id);
        setStatus ("Pad " + juce::String (pad + 1) + ": " + clip.name + ".");
    };

    drumRack.onSequence = [this] (bool) { refreshDrumButtons(); };
    drumRack.onSequenceBounce = [this] (int mode)
    {
        if (mode == 2)
            bounceSequencePads();
        else if (mode == 3)
            bounceSequenceMidi();
        else
            bounceSequenceClip();
    };
    drumRack.load();
    outputLevel.setDrums (&drumRack);
    // Set before the instruments reach the audio thread, which calls them.
    sampler.onLiveNote = [this] (int note, float velocity, bool down)
    {
        keyboard.recordLiveNote (note, velocity, down);

        if (down)
            liveNotePlayed (note);
    };
    keyboard.onKeyPlayed = [this] (int note) { liveNotePlayed (note); };
    outputLevel.setKeys (&keyboard);
    outputLevel.setSampler (&sampler);
    refreshDrumButtons();
    styleToolButton (keysButton);
    keysButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    keysButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    keysButton.setMouseClickGrabsKeyboardFocus (false);
    keysButton.onClick = [this]
    {
        keysOpen = ! keysOpen;
        keysButton.setToggleState (keysOpen, juce::dontSendNotification);
        resized();
    };
    hintOnHover (keysButton, "Synth. One oscillator with saw, pulse, sub, and noise into a resonant 24 dB filter, with an envelope, LFO, portamento, and Mono or Poly voices. The pitch and mod wheels sit left of the keys. Presets include classic mono sounds and the ones you save. The piano roll can play this sound. The level is the Synth fader in Mixer.");
    styleToolButton (rollButton);
    rollButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    rollButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    rollButton.setMouseClickGrabsKeyboardFocus (false);
    rollButton.onClick = [this]
    {
        rollOpen = ! rollOpen;
        rollButton.setToggleState (rollOpen || keyboard.isRollPlaying(), juce::dontSendNotification);
        resized();
    };
    hintOnHover (rollButton, "Piano. Synth or Sampler on the roll chooses the sound. The keys on the left and Play use that sound. The pen after the bar draws one step. Click it again, or press B, then drag either edge of a note to resize it. Right-click removes a note. Headphones play a new note. Rec writes onto the piano while it plays. It shows 4 bars, and the bars box can show more, up to 32. The grid uses the same blocks as the sequencer: the first step of a bar is dark, the other steps are lighter, and a note is grey. Tempo sets the speed. The level is the Piano fader in Mixer. Bounce opens Bounce > Audio or Bounce > Midi.");
    keyboard.setFormatManager (&formatManager);
    noteGrabber.setFormatManager (&formatManager);
    noteGrabber.getTempo = [this] { return metronomeBpm; };
    noteGrabber.onStatus = [this] (const juce::String& text) { setStatus (text); };
    noteGrabber.onClipDrop = [this] (const juce::String& id)
    {
        const int row = indexOf (id);

        if (row < 0 || clips[(size_t) row].audio == nullptr)
            return;

        const auto& clip = clips[(size_t) row];
        const int start = keptStart (clip);
        const int samples = juce::jmax (0, keptEnd (clip) - start);

        if (samples <= 0 || clip.sampleRate < 1000.0)
            return;

        juce::AudioBuffer<float> slice (clip.audio->getNumChannels(), samples);

        for (int channel = 0; channel < slice.getNumChannels(); ++channel)
            slice.copyFrom (channel, 0, *clip.audio, channel, start, samples);

        // The BPM column's tempo, as read or as typed in.
        noteGrabber.setAudio (slice, clip.sampleRate, clip.name, clip.bpm);
    };
    noteGrabber.readTempo = [] (const juce::AudioBuffer<float>& audio, double rate)
    {
        return detectBpmDetailed (audio, rate, 0, audio.getNumSamples());
    };
    // A note clicked in Note Grabber plays on the instrument the keys play: Synth or Sampler.
    noteGrabber.onAudition = [this] (int pitch, bool down)
    {
        const bool samplerKeys = midiKeysTarget.load() == 1;

        if (down)
        {
            if (samplerKeys)
                sampler.noteOn (pitch, 0.85f);
            else
                keyboard.noteOn (pitch, 0.85f);
        }
        else
        {
            keyboard.noteOff (pitch);
            sampler.noteOff (pitch);
        }
    };
    noteGrabber.onToRoll = [this] (const std::vector<NoteGrab::Note>& notes, double sampleBpm)
    {
        std::vector<KeyboardSynth::TimedNote> timed;

        for (const auto& note : notes)
            timed.push_back ({ note.start, note.length, note.pitch, note.velocity });

        // Counted in the sample's beats, so they land on the roll's bars at any tempo.
        if (keyboard.pasteTimedNotes (timed, sampleBpm > 0.0 ? sampleBpm : metronomeBpm) && ! rollOpen)
        {
            rollOpen = true;
            rollButton.setToggleState (true, juce::dontSendNotification);
            resized();
        }
    };
    noteGrabber.onUseScale = [this] (int key, int scaleIndex, int customMask)
    {
        auto next = midiTools.getSettings();
        next.key = juce::jlimit (0, 11, key);

        if (scaleIndex >= 0)
            next.scale = scaleIndex;
        else
        {
            next.scale = midiCustomScale;
            next.customMask = customMask & 0xfff;
        }

        midiTools.setSettings (next);
        applyMidiFx (next, true);
        setStatus ("MIDI Scale is now " + juce::String (midiKeyName (next.key)) + " " + midiScale (next.scale).name
                   + (next.scaleOn ? "." : ". Turn Scale on to keep the keys in it."));
    };
    sampler.setFormatManager (&formatManager);
    keyboard.setStorage (appDataFolder().getChildFile ("keyboard"));
    sampler.setStorage (appDataFolder().getChildFile ("sampler"));
    keyboard.onStatus = [this] (const juce::String& text) { setStatus (text); };
    keyboard.onRoll = [this] (bool)
    {
        rollButton.setToggleState (rollOpen || keyboard.isRollPlaying(), juce::dontSendNotification);
    };
    keyboard.onCountIn = [this] (std::function<void()> start) { beginCountIn (1, std::move (start)); };
    drumRack.onCountIn = [this] (std::function<void()> start) { beginCountIn (2, std::move (start)); };
    // Rec on the roll starts the click with the take, from beat one at the roll's tempo.
    keyboard.onRollRecord = [this] (bool recording)
    {
        if (recording)
        {
            metronomeFromRollRecord = ! metronomeKnob.isOn();
            metronomeKnob.setOn (true);
            outputLevel.setMetronome (true, metronomeBpm);
        }
        else if (metronomeFromRollRecord)
        {
            metronomeFromRollRecord = false;
            metronomeKnob.setOn (false);
            outputLevel.setMetronome (false, metronomeBpm);
        }
    };
    keyboard.onRollBounce = [this] (int mode)
    {
        if (mode == 2)
            bounceRollMidi();
        else
            bounceRollClip();
    };
    // One pen for the piano roll and the sequencer: turning it on or off in
    // either turns it on or off in both. The pen shows only over their grids.
    keyboard.onPencil = [this] (bool armed)
    {
        if (drumRack.isPencil() != armed)
            drumRack.setPencil (armed);

        setStatus (armed ? "Pencil. Draw on the roll and the sequencer. Click the pen, or press B, to put the cursor back."
                         : "Pencil off.");
    };
    drumRack.onPencil = [this] (bool armed)
    {
        if (keyboard.isPencil() != armed)
            keyboard.setPencil (armed);

        setStatus (armed ? "Pencil. Draw on the roll and the sequencer. Click the pen, or press B, to put the cursor back."
                         : "Pencil off.");
    };

    if (drumRack.isPencil() != keyboard.isPencil())
        drumRack.setPencil (keyboard.isPencil());
    keyboard.onClipDrop = [this] (const juce::String& id)
    {
        const int row = indexOf (id);

        if (row < 0 || clips[(size_t) row].audio == nullptr)
            return;

        const auto& clip = clips[(size_t) row];
        const int start = keptStart (clip);
        const int end = keptEnd (clip);
        const int samples = juce::jmax (0, end - start);

        if (samples <= 0 || clip.sampleRate < 1000.0)
            return;

        juce::AudioBuffer<float> slice (clip.audio->getNumChannels(), samples);

        for (int channel = 0; channel < slice.getNumChannels(); ++channel)
            slice.copyFrom (channel, 0, *clip.audio, channel, start, samples);

        sampler.assignAudio (slice, clip.sampleRate, clip.name);
    };
    sampler.onClip = [this] (const juce::String& id)
    {
        if (keyboard.onClipDrop)
            keyboard.onClipDrop (id);
    };
    keyboard.setRollPiano (&sampler);
    keyboard.load();
    sampler.load();
    const auto toolIcon = [] (const juce::String& file, bool solid = false)
    {
        juce::Image image (juce::Image::ARGB, 18, 18, true);

        if (auto drawable = loadIcon (file, juce::Colour (0xffe7e9ea), solid))
        {
            juce::Graphics g (image);
            drawable->drawWithin (g, image.getBounds().toFloat().reduced (1.0f),
                                  juce::RectanglePlacement::centred, 1.0f);
        }

        return image;
    };
    keyboard.setToolIcons (toolIcon ("pencil.svg", true), toolIcon ("headphones.svg"));
    drumRack.setAuditionIcon (toolIcon ("headphones.svg"));
    sampler.setDirectionIcons (toolIcon ("arrow-right-to-line.svg"), toolIcon ("arrow-left-to-line.svg"),
                               toolIcon ("arrow-left-right.svg"));
    midiTapNote.store (loadIntProperty ("midiTap", -1, -1, 127));
    midiDrumBase.store (loadIntProperty ("midiDrum", 36, 0, 127));
    drumRack.setPadNotesText (loadStringProperty ("midiPadNotes"));
    drumRack.onPadNotesChanged = [this] { storeMidi(); };
    drumRack.onLearnPadNote = [this] (int pad)
    {
        midiLearnPad.store (pad);
        midiLearn.store (3);
        setStatus (midiInput != nullptr ? "Play a key or pad on your MIDI device for pad " + juce::String (pad + 1) + "."
                                        : "Choose a MIDI device in Options > MIDI, then play a key for pad " + juce::String (pad + 1) + ".");
    };
    {
        const auto session = loadSession();
        const auto* object = session.getDynamicObject();

        if (object != nullptr && object->hasProperty ("midiDrums"))
            midiDrumsOn.store (loadFlagProperty ("midiDrums"));

        if (object != nullptr && object->hasProperty ("midiKeys"))
            midiKeysOn.store (loadFlagProperty ("midiKeys"));
    }
    // MIDI tools: Chord and Scale change what keys play, Map links MIDI controls.
    loadAccents();
    applyPenColour();
    midiFx.unpack (loadStringProperty ("midiFx"));
    synthNoteMap.setSettings (midiFx);
    samplerNoteMap.setSettings (midiFx);
    sharedHarmonyScale().set (midiFx);
    keyboard.setLiveNoteMap (&synthNoteMap);
    sampler.setLiveNoteMap (&samplerNoteMap);
    // A MIDI keyboard plays the Sampler: the Synth is set aside.
    midiKeysTarget.store (1);
    {
        // On unless turned off: with the arp on, the roll writes what was heard.
        const auto session = loadSession();
        const auto* stored = session.getDynamicObject();
        const bool recordArp = stored == nullptr || ! stored->hasProperty ("rollRecordsArp") || loadFlagProperty ("rollRecordsArp");
        keyboard.setRecordArp (recordArp);
        sampler.setRecordArp (recordArp);
        midiTools.setRecordArp (recordArp);
    }
    midiTools.setSettings (midiFx);
    midiTools.setKeysTarget (midiKeysTarget.load());
    midiTools.onSettings = [this] (const MidiFxSettings& next) { applyMidiFx (next, true); };
    midiTools.onMapMode = [this] (bool on) { setMapMode (on); };
    midiTools.onClearMaps = [this] { if (midiMap != nullptr) midiMap->clearAll(); };
    midiTools.onKeysTarget = [this] (int target)
    {
        midiKeysTarget.store (target == 1 ? 1 : 0);
        storeIntProperty ("midiKeysTarget", midiKeysTarget.load());
        setStatus (target == 1 ? "A MIDI keyboard plays the Sampler." : "A MIDI keyboard plays the synth.");
    };
    midiTools.onRecordArp = [this] (bool on)
    {
        keyboard.setRecordArp (on);
        sampler.setRecordArp (on);
        storeFlag ("rollRecordsArp", on);
        setStatus (on ? "While the piano roll records, it writes the notes the arp plays."
                      : "While the piano roll records, it writes the keys you hold.");
    };
    midiTools.onLayout = [this] { if (arpOpen) resized(); };
    midiMap = std::make_unique<MidiMapOverlay> (*this);
    addChildComponent (*midiMap);
    midiMap->unpack (loadStringProperty ("midiLinks"));
    midiMap->onStatus = [this] (const juce::String& text) { setStatus (text); };
    midiMap->onStore = [] (const juce::String& packed) { storeStringProperty ("midiLinks", packed); };
    midiMap->onLinksChanged = [this] { midiTools.setMapSummary (midiMap->summary() + "\n\nClick Map, click a lit knob or slider, then move a knob, fader, or key on your MIDI device. Right-click a lit control to unlink it. A key flips the control between its lowest and highest setting."); };
    midiMap->onLinksChanged();

    // Auto-Tune lives on the Tuner's second page.
    autoTune.unpack (loadStringProperty ("autoTune"));
    autoTune.on = false;
    autoTunePanel.setSettings (autoTune);
    tunerPanel.setAutoPage (&autoTunePanel, false);
    tunerPanel.tunerMode.onClick = [this] { showAutoTune (false); };
    tunerPanel.setPower (! loadFlagProperty ("tunerOff"));
    tunerPanel.onPower = [this] (bool on)
    {
        storeFlag ("tunerOff", ! on);

        if (on)
            refreshTuner();
        else
            tunerPanel.setReading ({}, 0, {}, -1.0);

        refreshTunerMic();
        setStatus (on ? "Tuner on." : "Tuner off.");
    };
    spectrumPanel.setPower (! loadFlagProperty ("spectrumOff"));
    spectrumPanel.onPower = [this] (bool on)
    {
        storeFlag ("spectrumOff", ! on);
        refreshSpectrum();
        refreshTunerMic();
        setStatus (on ? "Spectrum on." : "Spectrum off.");
    };
    beatPanel.setPower (! loadFlagProperty ("looperOff"));
    beatPanel.onPower = [this] (bool on)
    {
        storeFlag ("looperOff", ! on);
        outputLevel.setBeatGain (heardBeatLevel());
        setStatus (on ? "Looper on." : "Looper off. The beat and its layers stay.");
    };
    tunerPanel.autoMode.onClick = [this] { showAutoTune (true); };
    autoTunePanel.onChange = [this] (const AutoTuneSettings& next) { applyAutoTune (next, true); };
    autoTunePanel.readHeard = [this] { return outputLevel.autoTuner().heard(); };
    autoTunePanel.readTuned = [this] { return outputLevel.autoTuner().tunedTo(); };
    autoTunePanel.readMic = [this]
    {
        if (! autoTune.on)
            return juce::String ("Turn it on to listen to the microphone.");

        return preferredMicIsOpen() ? "Listening to " + preferredInput + "."
                                    : juce::String ("Pick a microphone as the input to sing into.");
    };
    applyAutoTune (autoTune, false);

    // Looper.
    looperStrip = std::make_unique<LooperStrip> (outputLevel.looper());
    beatPanel.setStrip (looperStrip.get());
    looperBars = loadIntProperty ("looperBars", 4, 4, 32);

    if (looperBars != 4 && looperBars != 8 && looperBars != 16 && looperBars != 32)
        looperBars = 4;

    looperStrip->setBars (looperBars);
    outputLevel.looper().setSource (loadIntProperty ("looperSource", 0, 0, 2));
    looperStrip->setSource (outputLevel.looper().getSource());
    {
        const auto session = loadSession();
        const auto* object = session.getDynamicObject();
        const bool wait = object == nullptr || ! object->hasProperty ("looperWait") || loadFlagProperty ("looperWait");
        outputLevel.looper().setWaitForSound (wait);
        looperStrip->setWait (wait);
    }
    looperStrip->onRecord = [this] { looperRecord(); };
    looperStrip->onPlay = [this] { looperPlay(); };
    looperStrip->onUndo = [this] { looperUndo(); };
    looperStrip->onClear = [this] { looperClear(); };
    looperStrip->onPrint = [this] { looperPrint(); };
    looperStrip->onBars = [this] (int bars)
    {
        if (outputLevel.looper().layers_() > 0)
        {
            setStatus ("The loop length is set by the first layer. Clear the looper to pick another length.");
            looperStrip->setBars (looperBars);
            return;
        }

        looperBars = bars;
        looperStrip->setBars (bars);
        storeIntProperty ("looperBars", bars);
        setStatus ("Looper: " + juce::String (bars) + " bars.");
    };
    looperStrip->onSource = [this] (int source)
    {
        outputLevel.looper().setSource (source);
        storeIntProperty ("looperSource", source);
        outputLevel.setLooperMic (source != 0);

        if (source != 0)
            keepVocoderInput();
    };
    looperStrip->onWait = [this] (bool on)
    {
        outputLevel.looper().setWaitForSound (on);
        storeFlag ("looperWait", on);
    };
    looperStrip->onRecordingDone = [this]
    {
        // A mic layer is done: let the input go unless something else listens.
        if (outputLevel.looper().getSource() != 0 && ! micWanted())
            releaseVocoderInput();
    };
    looperStrip->onLayerClick = [this] (int layer)
    {
        auto& looper = outputLevel.looper();
        looper.setLayerMuted (layer, ! looper.isLayerMuted (layer));
        setStatus ("Layer " + juce::String (layer + 1) + (looper.isLayerMuted (layer) ? " muted." : " playing."));
    };
    outputLevel.setLooperMic (outputLevel.looper().getSource() != 0);

    // Filter.
    filterSettings.unpack (loadStringProperty ("xyFilter"));
    filterSettings.on = false;
    filterPanel.setSettings (filterSettings);
    filterPanel.onChange = [this] { applyFilter (false); };
    filterPanel.onCommit = [this] { applyFilter (true); };
    filterPanel.onRecord = [this] { filterRecord(); };
    filterPanel.onClipDrop = [this] (const juce::String& id) { filterPlayClip (id); };
    filterPanel.listClips = [this] (juce::StringArray& ids, juce::StringArray& names)
    {
        for (const auto& clip : clips)
            if (clip.audio != nullptr && clip.status != "capturing")
            {
                ids.add (clip.id);
                names.add (clip.name.isNotEmpty() ? clip.name : juce::String ("Clip"));
            }
    };
    applyFilter (false);

    midiCatch = std::make_unique<MidiCatch> (*this);
    openMidiDevice (loadStringProperty ("midiDevice"), false);
    const double savedPreview = loadPreviewVolume();
    previewMuted = loadFlagProperty ("previewMuted");
    previewHeld = savedPreview > 0.0005 ? savedPreview : 1.0;
    outputVolume = savedPreview;
    inputLevel = loadUnitProperty ("inputVolume", 0.0);
    inputMuted = loadFlagProperty ("inputMuted");
    inputHeld = inputLevel;
    // Desktop audio starts at 0. Turning it up mixes the computer's sound into
    // takes, which doubles what the page plays. Older settings are set to 0 once.
    desktopLevel = loadUnitProperty ("desktopVolume", 0.0);

    if (! loadFlagProperty ("desktopStartsSilent"))
    {
        desktopLevel = 0.0;
        storeFlag ("desktopStartsSilent", true);
        storeLevel ("desktopVolume", desktopLevel, "desktopMuted", false);
    }

    desktopMuted = loadFlagProperty ("desktopMuted");
    desktopHeld = desktopLevel > 0.0005 ? desktopLevel : 1.0;
    publishInputGain();
    publishDesktopGain();
    outDial.setBar (true);
    inDial.setBar (true);
    pageVolumeDial.setBar (true, false);
    outDial.setValue (savedPreview, juce::dontSendNotification);
    outDial.setDimmed (previewMuted);
    outDial.onChange = [this]
    {
        if (matchPageVolume)
            setMatchTrim (outDial.getValue(), ! outDial.isMouseButtonDown());

        outputVolume = outDial.getValue();

        if (outputVolume > 0.0005)
        {
            previewMuted = false;
            previewHeld = outputVolume;
            outDial.setDimmed (false);
        }

        applyClipGain();
        refreshClipVolume();

        if (! outDial.isMouseButtonDown())
            storeLevel ("previewVolume", outputVolume, "previewMuted", previewMuted);
    };
    outDial.onCommit = [this]
    {
        if (matchPageVolume)
            storeDoubleProperty ("matchTrim", matchTrim);

        storeLevel ("previewVolume", outputVolume, "previewMuted", previewMuted);
    };
    outDial.onMute = [this] { toggleOutputMute(); };
    hintOnHover (outDial, "Out. How loud a clip plays. Drag the bar. Click the speaker to mute.");
    // The bar under the wave is how loud every clip plays: the same level as Out in the
    // Mixer. Each clip's own volume is Volume in Edit.
    clipVolumeDial.setAccent (juce::Colour (0xff9197a1));
    clipVolumeDial.onChange = [this]
    {
        setMasterVolume (clipVolumeDial.getValue(), false);
    };
    clipPanBar.setTooltip ("Pan of the selected clip. Drag up for right, down for left. Double-click returns to the centre. The same as Pan in Edit.");
    clipPanBar.onBegin = [this] { beginClipPitchEdit(); };
    clipPanBar.onChange = [this] (float amount)
    {
        auto edit = drumRack.clipEdit();
        edit.pan = amount;
        applySampleEdit (edit);
        drumRack.refreshEdit();
    };
    clipPanBar.onCommit = [this] { commitSampleEdit(); };
    addAndMakeVisible (clipPanBar);
    clipWidthBar.widthMode = true;
    clipWidthBar.setValue (1.0f);
    clipWidthBar.setTooltip ("Width of the Mono clip: 100 % stays mono, up to 200 % opens it back out into stereo. "
                             "Drag up or down. Double-click returns to 100 %. The same as Width in Edit.");
    clipWidthBar.onBegin = [this] { beginClipPitchEdit(); };
    clipWidthBar.onChange = [this] (float amount)
    {
        auto edit = drumRack.clipEdit();
        edit.width = amount;
        applySampleEdit (edit);
        drumRack.refreshEdit();
    };
    clipWidthBar.onCommit = [this] { commitSampleEdit(); };
    addChildComponent (clipWidthBar);
    waveform.onMono = [this] (bool mono)
    {
        if (wavePad >= 0 && ! waveSampler && ! waveBeat)
        {
            drumRack.setPadMono (wavePad, mono);
            refreshClipShape();
            setStatus ("Pad " + juce::String (wavePad + 1) + (mono ? " plays in mono." : " plays as it was recorded."));
            return;
        }

        const int row = activeRow();

        if (row < 0 || row >= (int) clips.size())
            return;

        setMono ({ clips[(size_t) row].id }, mono);
        refreshClipShape();
    };
    clipVolumeDial.onCommit = [this]
    {
        storeUnitProperty ("masterVolume", (float) masterVolume, mixerMaxGain);
    };
    clipVolumeDial.onMute = [this]
    {
        // The speaker mutes everything; a second click brings the level back.
        if (masterVolume > 0.0005)
        {
            masterHeld = masterVolume;
            setMasterVolume (0.0, true);
        }
        else
        {
            setMasterVolume (masterHeld > 0.0005 ? masterHeld : 1.0, true);
        }
    };
    hintOnHover (clipVolumeDial, "Output volume: everything you hear, the same as Master in the Mixer, up to 0 dB. "
                                 "Master in the Mixer can push it 6 dB further. A clip's own volume is Volume in Edit. "
                                 "Click the speaker to mute.");
    refreshClipVolume();
    inDial.setValue (inputLevel, juce::dontSendNotification);
    inDial.setDimmed (inputMuted || inputLevel <= 0.0005);
    inDial.onChange = [this]
    {
        inputLevel = inDial.getValue();

        if (inputLevel > 0.0005)
        {
            inputMuted = false;
            inputHeld = inputLevel;
            inDial.setDimmed (false);
        }
        else
            inDial.setDimmed (true);

        publishInputGain();

        if (! inDial.isMouseButtonDown())
            storeLevel ("inputVolume", inputLevel, "inputMuted", inputMuted);
    };
    inDial.onCommit = [this]
    {
        storeLevel ("inputVolume", inputLevel, "inputMuted", inputMuted);
    };
    inDial.onMute = [this] { toggleInputMute(); };
    hintOnHover (inDial, "In. The line level written into a recording. It starts off. Drag the bar up to turn it on. Click the speaker to mute.");
    pageVolumeDial.setValue (savedPageVolume, juce::dontSendNotification);
    pageVolumeDial.setDimmed (pageMuted);
    pageVolumeButton.onClick = [this] { togglePageMute(); };
    pageVolumeDial.onMute = [this] { togglePageMute(); };
    hintOnHover (pageVolumeButton, "Page volume. Click to mute the page. A sample stays at its original level.");
    hintOnHover (pageVolumeDial, "How loud the page is. Drag the bar. Click the speaker to mute. A sample is still captured at its original level.");
    pageVolumePercent.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
    pageVolumePercent.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    pageVolumePercent.setFont (juce::FontOptions (13.5f));
    pageVolumePercent.setJustificationType (juce::Justification::centred);
    pageVolumePercent.setBorderSize ({});
    pageVolumePercent.setInterceptsMouseClicks (false, false);
    pageVolumePercent.setVisible (false);
    pageVolumeDial.onChange = [this]
    {
        if (pageVolumeDial.getValue() > 0.0005)
        {
            pageMuted = false;
            pageVolumeHeld = pageVolumeDial.getValue();
            pageVolumeDial.setDimmed (false);
        }

        refreshVolumeIcons();
        pushPageVolume();
        applyClipGain();

        const auto percent = juce::String (juce::roundToInt (pageVolumeDial.getValue() * 100.0)) + "%";
        pageVolumePercent.setText (percent, juce::dontSendNotification);
        const bool was = pageVolumePercentLive;
        pageVolumePercentLive = true;
        pageVolumeDial.repaint();

        if (! was)
            placePageVolume();

        if (! pageVolumeDial.isMouseButtonDown())
        {
            storeLevel ("pageVolume", pageVolumeDial.getValue(), "pageMuted", pageMuted);
            armPageVolumePercentHide();
        }
    };
    pageVolumeDial.onCommit = [this]
    {
        storeLevel ("pageVolume", pageVolumeDial.getValue(), "pageMuted", pageMuted);
        armPageVolumePercentHide();
    };
    const bool arpWasOn = loadFlagProperty ("arpOn");
    arpSettings.sample = arpWasOn && ! loadFlagProperty ("arpSampleOff");
    arpSettings.synth = arpWasOn && loadFlagProperty ("arpSynth");
    arpSettings.sampler = arpWasOn && loadFlagProperty ("arpSampler");
    arpSettings.on = arpSettings.sample || arpSettings.synth || arpSettings.sampler;
    arpSettings.pattern = loadIntProperty ("arpPattern", 0, 0, arpPatternCount - 1);
    arpCustom().fromText (loadStringProperty ("arpCustom"));
    arpPanel.setSlotsText (loadStringProperty ("arpSlots"));
    arpSettings.rate = loadIntProperty ("arpRate", 2, 0, arpRateCount - 1);
    arpSettings.octaves = loadIntProperty ("arpOctaves", 2, 1, 4);
    arpSettings.gate = (float) loadDoubleProperty ("arpGate", 0.7, 0.15, 1.0);
    loadBuses();
    loadRoutes();

    for (int channel = 0; channel < effectBusCount; ++channel)
        publishBus (channel, true);

    publishArp (true);
    refreshArpPanel();
    matchPageVolume = loadFlagProperty ("matchPageVolume");
    matchTrim = loadDoubleProperty ("matchTrim", 1.0, 0.0, 64.0);
    matchPageButton.setToggleState (matchPageVolume, juce::dontSendNotification);
    matchPageButton.onClick = [this]
    {
        matchPageVolume = matchPageButton.getToggleState();
        storeFlag ("matchPageVolume", matchPageVolume);

        if (matchPageVolume)
        {
            matchTrim = 1.0;
            storeDoubleProperty ("matchTrim", matchTrim);
            requestPlayerVolume();
        }

        applyClipGain();

        if (matchPageVolume)
            storeLevel ("previewVolume", outputVolume, "previewMuted", previewMuted);
    };
    hintOnHover (matchPageButton, "Playback only. Drops Out to the level you hear in the browser, including the page's own player and the Windows volume, so you can check the sample. Raise Out to play louder than the browser. Muting the browser does not mute the list. The saved clip is unchanged.");
    meterHidden = loadFlagProperty ("meterHidden");
    meterVertical = loadFlagProperty ("meterVertical");
    browserHidden = loadFlagProperty ("browserHidden");
    waveHidden = loadFlagProperty ("waveHidden");
    devicesHidden = loadFlagProperty ("devicesHidden");
    clipsHidden = loadFlagProperty ("clipsHidden");
    ioHidden = loadFlagProperty ("ioHidden");
    exportHidden = loadFlagProperty ("exportHidden");
    ticksHidden = loadFlagProperty ("ticksHidden");
    transportHidden = loadFlagProperty ("transportHidden");
    playheadHidden = loadFlagProperty ("playheadHidden");
    waveform.setPlayheadHidden (playheadHidden);
    // Center view used the same hidden page. A saved center flag becomes Hide
    // browser. A side drag still restores the width of that column.
    if (loadFlagProperty ("listCentered"))
    {
        browserHidden = true;
        storeFlag ("browserHidden", true);
        storeFlag ("listCentered", false);
    }

    focusWidth = loadIntProperty ("focusWidth", 0, 0, 8000);

    tooltipsOn = loadFlagProperty ("tooltipsOn");
    levelMeter.onHide = [this] { setLevelMeterHidden (true); };
    levelMeter.onSide = [this] { setLevelMeterVertical (! meterVertical); };
    status.addMouseListener (this, false);
    statusMark.addMouseListener (this, false);
    hintOnHover (levelMeter, "Peak level in dBFS. 0 is full scale, and a positive number is clipping. The number holds that peak while the top lamp is red. Green is safe and yellow is hot. Each block is one decibel when the window is wide. There is no peak line. Right-click stands this meter on the right of the list, under the wave. Right-click again puts it back. Double-click hides it.");
    masterVolume = (double) loadUnitProperty ("masterVolume", 1.0f, mixerMaxGain);
    drumVolume = (double) loadUnitProperty ("drumVolume", 1.0f, mixerMaxGain);
    sequenceVolume = (double) loadUnitProperty ("sequenceVolume", 1.0f, mixerMaxGain);
    samplerVolume = (double) loadUnitProperty ("samplerVolume", 1.0f, mixerMaxGain);
    outputLevel.setMasterGain ((float) masterVolume);
    drumRack.setBusGain ((float) drumVolume);
    drumRack.setSequenceGain ((float) sequenceVolume);
    sampler.setBusGain ((float) samplerVolume);
    for (int track = 0; track < arrangeTracks; ++track)
    {
        const auto key = "trackVolume" + juce::String (track);
        trackGain[track] = loadUnitProperty (key.toRawUTF8(), 1.0f, mixerMaxGain);
    }

    vocoderLevel = loadUnitProperty ("vocoderLevel", 1.0f, mixerMaxGain);
    outputLevel.setVocoderLevel (vocoderLevel);
    outputLevel.setArrangeGains (trackGain);
    mixerTracks = false;

    {
        const auto savedSession = loadSession();

        if (const auto* savedObject = savedSession.getDynamicObject())
            if (savedObject->hasProperty ("arrangeLoop"))
                arrangeLoop = loadFlagProperty ("arrangeLoop");
    }

    outputLevel.setArrangeLoop (arrangeLoop);
    mixerPanel = std::make_unique<MixerPanel> (*this);
    arrangeView = std::make_unique<ArrangeView> (*this);
    addChildComponent (arrangeView.get());
    listBody.addChildComponent (arrangeView.get());
    listBody.addChildComponent (mixerPanel.get());
    browserSlot.setInterceptsMouseClicks (false, false);
    listBody.addChildComponent (browserSlot);
    mixerPanel->syncFromOwner();
    applyClipGain();
    refreshVolumeIcons();

    formatBox.addItem ("WAV", 1);
    formatBox.addItem ("AIFF", 2);
    formatBox.addItem ("FLAC", 3);
    formatBox.addItem ("Ogg", 4);
   #if JUCE_WINDOWS
    formatBox.addItem ("MP3", 5);
   #endif
    formatBox.addItem ("Opus", 6);
    formatBox.setSelectedId (1, juce::dontSendNotification);
    formatBox.onChange = [this] { updateExportControls(); };
    takeModeBox.addItem ("Web", 1);
    takeModeBox.addItem ("Direct", 2);
    takeKindBox.addItem ("Audio", 1);
    takeKindBox.addItem ("Video", 2);
    updatingTake = true;
    takeModeBox.setSelectedId (loadDirectTake() ? 2 : 1, juce::dontSendNotification);
    takeKindBox.setSelectedId (loadVideoTake() ? 2 : 1, juce::dontSendNotification);

    for (int i = 0; i < (int) std::size (videoFormatNames); ++i)
        videoFormatBox.addItem (videoFormatNames[i], i + 1);

    videoFormatBox.setSelectedId (1, juce::dontSendNotification);

    for (int i = 0; i < (int) std::size (videoFormatNames); ++i)
        if (loadVideoFormat() == juce::String (videoFormatNames[i]).toLowerCase())
            videoFormatBox.setSelectedId (i + 1, juce::dontSendNotification);

    updatingTake = false;
    takeModeBox.onChange = [this]
    {
        if (updatingTake)
            return;

        storeTakeChoice (directTake(), videoTake());
        pushTakeMode();
        setStatus (directTake() ? "Direct downloads the address instead of sampling it."
                                : "Web samples a sound while it plays.");

        if (getWidth() > 0)
            resized();
    };
    takeKindBox.onChange = [this]
    {
        if (updatingTake)
            return;

        storeTakeChoice (directTake(), videoTake());
        setStatus (videoTake() ? "Video saves the video file in the format chosen next to it, and its sound goes into the list."
                               : "Audio puts the whole sound in the list. The save format shows under it.");

        if (getWidth() > 0)
            resized();
    };
    videoFormatBox.onChange = [this]
    {
        if (updatingTake)
            return;

        storeVideoFormat (videoFormat());
        setStatus (videoFormat().isEmpty() ? "Video saves the file in the format it already uses."
                                           : "Video saves " + videoFormatBox.getText() + " files.");
    };
    hintOnHover (takeModeBox, "Web samples a sound while it plays. Direct downloads the address instead.");
    hintOnHover (takeKindBox, "Audio puts the whole sound in the list, and the save format under it is the sound's. "
                              "Video saves the video file in the format chosen next to it, and its sound goes into the list.");
    hintOnHover (videoFormatBox, "Original keeps the format the link uses. MP4 and MOV play almost anywhere. A link in another format is converted.");
    downloadButton.onClick = [this] { downloadCurrentPage(); };
    hintOnHover (downloadButton, "Download this page. Audio goes into the list. Video is saved in the chosen format, and its sound goes into the list.");

    depthBox.addItem ("16-bit", 16);
    depthBox.addItem ("24-bit", 24);
    depthBox.addItem ("32-bit float", 32);
    depthBox.setSelectedId (24, juce::dontSendNotification);

    rateBox.addItem ("Original", 1);
    rateBox.addItem ("44100 Hz", 44100);
    rateBox.addItem ("48000 Hz", 48000);
    rateBox.addItem ("96000 Hz", 96000);
    rateBox.setSelectedId (1, juce::dontSendNotification);

    updateExportControls();

    if (deviceManager.getCurrentAudioDeviceType() == "ASIO")
        ensureConnectedAsioDevice();

    playbackBox.onBeforeShow = [this] { refreshPlaybackDevices(); };
    playbackBox.onChange = [this] { choosePlaybackDevice(); };
   #if JUCE_MAC
    hintOnHover (playbackBox, "Output for " + appTitle() + ". Pick an output pair on this interface, or another interface. The page still plays through the macOS sound output.");
   #else
    hintOnHover (playbackBox, "Playback device for clip preview. The page still uses the Windows default device.");
   #endif
    refreshPlaybackDevices();

    sourceBox.onBeforeShow = [this] { refreshInputDevices(); };
    sourceBox.onChange = [this] { chooseInputSource(); };
    wireInputMenu (sourceBox);
    hintOnHover (sourceBox, "Microphone, line, Desktop Audio, or Resample. Mic in Vocoder uses the microphone. Resample records what " + appTitle() + " is playing. The metronome is left out.");
   #if JUCE_WINDOWS
    recordDesktopAudio = loadFlagProperty ("recordDesktopAudio");
   #endif
    preferredInput = loadInputDevice();
    refreshInputDevices();
    vocoderOn = loadFlagProperty ("vocoderOn");
    {
        const auto savedRoute = loadStringProperty ("vocoderRoute");

        // Older sessions saved "sample" for the clip input, which no longer exists, and "talk", which is now Mic.
        if (savedRoute == "sample" || savedRoute.isEmpty())
            vocoderOn = false;

        vocoderRoute = savedRoute == "roll" ? 3 : savedRoute == "seq" ? 4 : 1;
        // The Sampler is the carrier. Sessions that chose the synth follow it there.
        vocoderSource = 1;
    }
    vocoderMix = loadUnitProperty ("vocoderMix", 0.8f);
    vocoderSharp = loadUnitProperty ("vocoderSharp", 0.35f);
    vocoderSustain = loadUnitProperty ("vocoderSustain", 0.8f);
    vocoderFill = loadUnitProperty ("vocoderFill", 0.25f);
    // Saved as 0 to 1 with the centre at 0.5.
    vocoderFormant = loadUnitProperty ("vocoderFormant", 0.5f) * 2.0f - 1.0f;
    updatingVocoder = true;
    vocoderPanel.setReading (vocoderOn ? vocoderRoute : -1, vocoderSource, vocoderMix, vocoderSharp);
    vocoderPanel.rememberRoute (vocoderRoute);
    vocoderPanel.setTone (vocoderSustain, vocoderFill, vocoderFormant);
    updatingVocoder = false;
    publishVocoder (true);

    if (vocoderOn && vocoderRoute == 1)
        armVocoderInput (false);

    const auto lengthFont = juce::FontOptions (14.5f);
    const auto styleLengthLabel = [&] (juce::Label& label, juce::Colour colour)
    {
        label.setColour (juce::Label::textColourId, colour);
        label.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        label.setFont (lengthFont);
        label.setJustificationType (juce::Justification::centredLeft);
        label.setInterceptsMouseClicks (false, false);
    };
    styleLengthLabel (lengthLabel, juce::Colour (0xff9197a1));

    lengthBox.setMultiLine (false);
    lengthBox.setReturnKeyStartsNewLine (false);
    lengthBox.setScrollbarsShown (false);
    lengthBox.setJustification (juce::Justification::centred);
    lengthBox.setBorder (juce::BorderSize<int> (1));
    lengthBox.setIndents (0, 0);
    lengthBox.setFont (juce::FontOptions (13.0f));
    lengthBox.setTextToShowWhenEmpty ("max", juce::Colour (0xff9197a1));
    lengthBox.setText ({}, juce::dontSendNotification);
    lengthBox.setSelectAllWhenFocused (true);
    hintOnHover (lengthBox, "How many seconds to keep. Type 12, 90, or 1:30. Empty keeps the whole clip.");
    lengthBox.onReturnKey = [this] { chooseClipLength(); };
    lengthBox.onFocusLost = [this] { chooseClipLength(); };
    const auto styleTimeBox = [&] (juce::TextEditor& box, const juce::String& empty, const juce::String& hint)
    {
        box.setMultiLine (false);
        box.setReturnKeyStartsNewLine (false);
        box.setScrollbarsShown (false);
        box.setJustification (juce::Justification::centred);
        box.setBorder (juce::BorderSize<int> (1));
        box.setIndents (0, 0);
        box.setFont (juce::FontOptions (13.0f));
        box.setTextToShowWhenEmpty (empty, juce::Colour (0xff9197a1));
        box.setSelectAllWhenFocused (true);
        box.setEnabled (false);
        hintOnHover (box, hint);
    };
    styleTimeBox (startBox, "start", "Start of the section this clip keeps. Type 1.25 or 1:30.");
    styleTimeBox (endBox, "end", "End of the section this clip keeps. Type 1.25 or 1:30.");
    startBox.onReturnKey = [this] { applyTrimEdge (true); };
    startBox.onFocusLost = [this] { applyTrimEdge (true); };
    endBox.onReturnKey = [this] { applyTrimEdge (false); };
    endBox.onFocusLost = [this] { applyTrimEdge (false); };

    // The browser, Direct, and folder buttons share the transport's quieter grey, white on hover.
    const auto quietIcon = juce::Colour (0xff9197a1);
    applyIcon (backButton, "chevron-left.svg", false, quietIcon);
    applyIcon (forwardButton, "chevron-right.svg", false, quietIcon);
    applyIcon (refreshButton, "rotate-cw.svg", false, quietIcon);
    applyIcon (downloadButton, "arrow-down-to-line.svg", false, quietIcon);
    applyIcon (folderButton, "plus.svg", false, quietIcon);
    applyIcon (openFolderButton, "folder-open.svg", true, quietIcon);
    applyIcon (menuButton, "menu.svg", false, quietIcon);
    updatePreviewButton();
    loadBookmarks();
    updateStar();
    hintOnHover (folderButton, "Choose the folder clips are saved to.");
    hintOnHover (openFolderButton, "Open the save folder.");

    savePath.setText (outputFolder.getFullPathName(), juce::dontSendNotification);
    savePath.setFont (juce::FontOptions (14.5f));
    savePath.setJustification (juce::Justification::centredLeft);
    savePath.setIndents (8, 0);
    savePath.setScrollbarsShown (false);
    savePath.onReturnKey = [this] { applySavePath(); };
    savePath.onFocusLost = [this] { applySavePath(); };

    table.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff000000));
    table.setColour (juce::ListBox::outlineColourId, juce::Colour (0xff22282a));
    table.setOutlineThickness (1);
    table.setMultipleSelectionEnabled (true);
    {
        auto header = std::make_unique<ClipHeader>();
        header->onReset = [this]
        {
            resetClipColumns();
            setStatus ("The clip list columns are back to the usual order and widths.");
        };
        table.setHeader (std::move (header));
    }

    // # and Name stay put and are always shown. The rest can be dragged and hidden.
    const int fixedFlags = juce::TableHeaderComponent::defaultFlags
                         & ~juce::TableHeaderComponent::sortable
                         & ~juce::TableHeaderComponent::draggable
                         & ~juce::TableHeaderComponent::appearsOnColumnMenu;
    const int columnFlags = juce::TableHeaderComponent::defaultFlags
                          & ~juce::TableHeaderComponent::sortable;
    table.getHeader().addColumn ("#", 7, 44, 36, 72, fixedFlags);
    table.getHeader().addColumn ("Name", 1, 190, 90, 4000, fixedFlags);
    table.getHeader().addColumn ("Quality", 11, 132, 70, 260, columnFlags);
    table.getHeader().addColumn ("Type", 2, 72, 60, 100, columnFlags);
    table.getHeader().addColumn ("Length", 3, 68, 56, 90, columnFlags);
    table.getHeader().addColumn ("BPM", 6, 58, 48, 90, columnFlags);
    table.getHeader().addColumn ("Key", 5, 54, 46, 80, columnFlags);
    table.getHeader().addColumn ("Rate", 4, 68, 56, 90, columnFlags);
    table.getHeader().addColumn ("Bit", 8, 52, 44, 72, columnFlags);
    table.getHeader().addColumn ("Metadata", 9, 86, 70, 120, columnFlags);
    table.getHeader().addColumn ("Description", 10, 200, 90, 4000, columnFlags);
    table.getHeader().setPopupMenuActive (true);

    if (const auto savedColumns = loadStringProperty ("clipColumns"); savedColumns.isNotEmpty())
        table.getHeader().restoreFromString (savedColumns);

    pinClipColumns();
    storedColumns = table.getHeader().toString();
    columnWatch.onChange = [this] (bool moved) { clipColumnsChanged (moved); };
    table.getHeader().addListener (&columnWatch);
    hintOnHover (table.getHeader(), "Drag a column after Name to move it. Right-click the header to show or hide columns, or Reset columns.");
    table.setRowHeight (32);
    table.getHeader().setColour (juce::TableHeaderComponent::backgroundColourId, juce::Colour (0xff000000));
    table.getHeader().setColour (juce::TableHeaderComponent::textColourId, juce::Colour (0xffd4d6dc));
    table.getHeader().setColour (juce::TableHeaderComponent::outlineColourId, juce::Colour (0xff22282a));
    table.getHeader().setColour (juce::TableHeaderComponent::highlightColourId, juce::Colour (0xff22282a));

    status.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
    status.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    status.setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    status.setFont (juce::FontOptions (14.5f));
    status.setJustificationType (juce::Justification::topLeft);
    status.setBorderSize ({});
    status.setMinimumHorizontalScale (1.0f);
    addChildComponent (updateLabel);
    addChildComponent (updateButton);
    updateLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
    updateLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    updateLabel.setFont (juce::FontOptions (14.5f));
    updateLabel.setJustificationType (juce::Justification::centredLeft);
    updateLabel.setBorderSize ({});
    updateLabel.setInterceptsMouseClicks (false, false);
    updateButton.onClick = [this] { installUpdate(); };
    hintOnHover (updateButton, "Download this patch and restart " + appTitle() + ".");

    const auto styleScrollBar = [] (juce::ScrollBar& bar)
    {
        bar.setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff6e7681));
        bar.setColour (juce::ScrollBar::trackColourId, juce::Colour (0xff000000));
        bar.setColour (juce::ScrollBar::backgroundColourId, juce::Colour (0xff000000));
    };
    styleScrollBar (table.getVerticalScrollBar());
    styleScrollBar (table.getHorizontalScrollBar());
    styleScrollBar (clipXBar);
    styleScrollBar (clipYBar);
    loadSavedClips();
    refreshClipTargets();
    publishArp (false);
    loadArrange();
    publishArrange();
    workFile = loadWorkFile();
    acceptWorkAutosave = true;
    offerCrashRestore();

    // An ASIO driver for an interface that is not plugged in fails to open, then ensureConnectedAsioDevice
    // above moves to one that is: only a failure that is still there is news.
    if (audioError.isNotEmpty() && deviceManager.getCurrentAudioDevice() == nullptr)
        setStatus ("Audio output: " + audioError);
    else
        setStatus ("Play a sound on the page and it is captured. Record is for a microphone or other input.");

    // Every launch opens the start page. Options > Browser > Start Page changes it.
    auto openPage = startPageUrl();

    if (isShellPage (openPage))
        openPage = defaultSiteUrl;

    address.setText (openPage, juce::dontSendNotification);
    address.showFromStart();
    browser->goToURL (openPage);
    browser->evaluateJavascript (shellBackgroundScript);
    juce::Timer::callAfterDelay (1500, [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
            safe->revealBrowser();
    });
    checkForUpdate();

    // The exe icon is the moth. Windows can keep an older taskbar
    // picture. Set the window icon from the text colour so this window matches.
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe == nullptr)
            return;

        const auto image = appIconImage();

        if (image.isValid())
            if (auto* peer = safe->getPeer())
            {
                peer->setIcon (image);
            }
    });

    // Draw the moving line on the display refresh. A free-running timer
    // lands between frames and the line looks like it shakes.
    playheadVBlank = juce::VBlankAttachment (this, [this] (double timestampSec)
    {
        // The time of the screen refresh itself, taken on JUCE's refresh thread. The
        // moment this callback runs drifts by a few milliseconds with whatever else the
        // app is doing, and stepping the line by that drift made it judder.
        playheadVBlankMs = timestampSec > 0.0 ? timestampSec * 1000.0 : juce::Time::getMillisecondCounterHiRes();

        if (! alive)
            return;

        watchCountIn();

        // A pad or the Looper's beat on the wave: the line follows where it is playing.
        if (wavePad >= 0 || waveBeat)
        {
            float head = -1.0f;

            if (wavePad >= 0)
            {
                head = drumRack.padPosition (wavePad);

                // Looping the pad from Play: it starts again as soon as it ends. A moment is
                // left after each start, before the sound is heard, so it is not started twice.
                const double nowMs = juce::Time::getMillisecondCounterHiRes();

                if (padLooping && wavePad == padLoopPad && head < 0.0f && nowMs - padLoopTriggerMs > 60.0)
                {
                    drumRack.trigger (wavePad, 1.0f);
                    padLoopTriggerMs = nowMs;
                }
            }
            else if (outputLevel.isBeatPlaying() && outputLevel.getBeatLength() > 0)
                head = juce::jlimit (0.0f, 1.0f, (float) outputLevel.getBeatPosition() / (float) outputLevel.getBeatLength());

            auto& last = wavePad >= 0 ? shownPadHead : shownBeatHead;

            if (head != last)
            {
                last = head;
                waveform.setPlayhead (head);
            }

            return;
        }

        // The Sampler's sample on the wave: the line follows the newest note playing it.
        if (waveSampler && waveformClipId == "sampler")
        {
            float head = -1.0f;
            float position = 0.0f;
            double perSecond = 0.0;
            double stampMs = 0.0;
            const double hiRes = juce::Time::getMillisecondCounterHiRes();

            // The newest note's place, stamped by the audio side after each block with its
            // speed. The line runs on a clock locked to those stamps, read at this moment.
            if (sampler.playClock (position, perSecond, stampMs) && hiRes - stampMs < 250.0)
            {
                const double now = playheadVBlankMs > 0.0 && std::abs (playheadVBlankMs - hiRes) < 50.0 ? playheadVBlankMs : hiRes;

                bool jumped = false;

                if (samplerLockMs <= 0.0 || shownSamplerHead < 0.0)
                {
                    samplerLockPos = position;
                    samplerLockMs = stampMs;
                    samplerStampMs = stampMs;
                    jumped = true;
                }
                else if (stampMs != samplerStampMs)
                {
                    samplerStampMs = stampMs;
                    const double predicted = samplerLockPos + (stampMs - samplerLockMs) / 1000.0 * perSecond;
                    const double error = (double) position - predicted;
                    // Positions here are shares of the sample, so the snap is measured in time:
                    // a new note or a jump of more than 150 ms. Anything less is eased in.
                    jumped = std::abs (error) > 0.15 * juce::jmax (1.0e-6, std::abs (perSecond));
                    samplerLockPos = jumped ? (double) position
                                            : predicted + error * playheadPull (stampMs - samplerLockMs);
                    samplerLockMs = stampMs;
                }

                const double latency = outputLatencySeconds();
                double raw = samplerLockPos + ((now - samplerLockMs) / 1000.0 - latency) * perSecond;

                if (! jumped && samplerDrawn >= 0.0 && raw < samplerDrawn && perSecond > 0.0)
                    raw = samplerDrawn;

                samplerDrawn = raw;
                head = (float) juce::jlimit (0.0, 1.0, raw);
            }
            else
            {
                samplerLockMs = 0.0;
                samplerDrawn = -1.0;
            }

            if (head != shownSamplerHead)
            {
                shownSamplerHead = head;
                waveform.setPlayhead (head);
            }

            return;
        }

        if (! pausedPlayback && playingRow >= 0 && transport.isPlaying())
            advanceMovingPlayhead (playheadVBlankMs);
    });
}

MainComponent::~MainComponent()
{
    // AI control stops first, so no tool reaches a half-closed app.
    if (mcp != nullptr)
        mcp->stop();

    aiWindow.reset();
    listViewport.getVerticalScrollBar().removeListener (this);
    clipYBar.removeListener (this);
    clipXBar.removeListener (this);
    clipYBar.setLookAndFeel (nullptr);
    workXBar.removeListener (this);
    workXBar.setLookAndFeel (nullptr);
    listViewport.getHorizontalScrollBar().removeListener (this);

    if (auto* clipScroll = table.getViewport())
        clipScroll->getHorizontalScrollBar().removeListener (this);

    status.removeMouseListener (this);
    removeMouseListener (&deviceBackgroundClicks);
    outputLevel.setDrums (nullptr);
    outputLevel.setKeys (nullptr);
    outputLevel.setSampler (nullptr);
    keyboard.setRollPiano (nullptr);

    if (midiInput != nullptr)
        midiInput->stop();

    midiInput.reset();
    mixerLink.reset();
    playheadVBlank = {};
    closeAbout();
    closeHotkeys();
    closeColors();
    closeMidi();
    closeAudioSettings();
    menuBar.setModel (nullptr);

    if (updateLife != nullptr)
        updateLife->store (false);

    closing = true;
    closeMetadata (false);
    const bool flushWork = workDirty || workBusy;
    storeClipList();
    alive = false;
    analysis.removeAllJobs (false, 0);
    // A link download still running is killed so closing does not wait on it.
    ++grabCancelCount;
    downloads.removeAllJobs (true, 4000);
    inputTap.active = false;
    stopDesktopCapture();

    if (inputTapAdded)
        deviceManager.removeAudioCallback (&inputTap);

    if (bookmarkPop != nullptr)
    {
        for (int i = bookmarkPop->getNumChildComponents(); --i >= 0;)
            bookmarkPop->getChildComponent (i)->setLookAndFeel (nullptr);

        bookmarkPop->setLookAndFeel (nullptr);
        bookmarkPop->dismiss();
    }

    if (auto* editor = dynamic_cast<NameEditor*> (nameEditor.getComponent()))
        editor->markFinished();

    renamingId.clear();
    pendingRenameId.clear();
    juce::PopupMenu::dismissAllActiveMenus();
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
    transport.removeChangeListener (this);
    deviceManager.removeChangeListener (this);
    browser.reset();

    if (workBusy)
        jobs.removeAllJobs (true, 8000);

    workBusy = false;

    if (flushWork)
        writeWorkFile (workAutosaveTarget(), false);

    jobs.removeAllJobs (true, 8000);
    sessionOpenMark().deleteFile();
    transport.stop();
    setClipSource (nullptr, 0.0);
    readerSource.reset();
    deviceManager.removeAudioCallback (&deviceOutput);
    sourcePlayer.setSource (nullptr);
    outputLevel.setSource (nullptr);
}
