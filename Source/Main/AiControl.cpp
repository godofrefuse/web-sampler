#include "MainShared.h"

// MainComponent: AI control. Options > AI control (MCP) turns on a Model Context Protocol server
// (McpServer), so an AI app on this computer can see and drive Web Sampler: what is open, the clip list,
// playback, the shown areas, and the browser. It is off until turned on, listens
// only on this computer, and needs the secret key shown in that window.

namespace
{
constexpr int defaultMcpPort = 47110;

juce::var schema (std::initializer_list<std::pair<const char*, juce::var>> properties, juce::StringArray required = {})
{
    auto* props = new juce::DynamicObject();

    for (const auto& [name, type] : properties)
        props->setProperty (name, type);

    auto* made = new juce::DynamicObject();
    made->setProperty ("type", "object");
    made->setProperty ("properties", juce::var (props));

    if (! required.isEmpty())
    {
        juce::Array<juce::var> names;

        for (const auto& name : required)
            names.add (name);

        made->setProperty ("required", names);
    }

    return juce::var (made);
}

juce::var field (const char* type, const juce::String& description, juce::StringArray choices = {})
{
    auto* made = new juce::DynamicObject();
    made->setProperty ("type", type);
    made->setProperty ("description", description);

    if (! choices.isEmpty())
    {
        juce::Array<juce::var> list;

        for (const auto& choice : choices)
            list.add (choice);

        made->setProperty ("enum", list);
    }

    return juce::var (made);
}

juce::var integers (const juce::String& description)
{
    auto made = field ("array", description);
    auto* items = new juce::DynamicObject();
    items->setProperty ("type", "integer");
    made.getDynamicObject()->setProperty ("items", juce::var (items));
    return made;
}

juce::String yesNo (bool on)
{
    return on ? "on" : "off";
}
} // namespace

//==============================================================================
// The settings window's page: on or off, the port, the key, and the setup to copy.
class AiControlPanel : public juce::Component
{
public:
    explicit AiControlPanel (MainComponent& ownerIn) : owner (ownerIn)
    {
        for (auto* label : { &intro, &portLabel, &keyLabel, &status })
        {
            label->setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
            label->setFont (juce::FontOptions (14.0f));
            addAndMakeVisible (*label);
        }

        intro.setText ("Lets an AI app on this computer (Claude Code, Claude Desktop, or another that speaks MCP) see and "
                       "control Web Sampler: the clip list, playback, the shown areas, and the browser. "
                       "Only this computer can reach it, and only with the key.", juce::dontSendNotification);
        intro.setJustificationType (juce::Justification::topLeft);
        intro.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
        portLabel.setText ("Port", juce::dontSendNotification);
        keyLabel.setText ("Key", juce::dontSendNotification);

        addAndMakeVisible (enable);
        enable.setButtonText ("Let AI apps control Web Sampler");
        enable.onClick = [this] { owner.setAiControl (enable.getToggleState()); refresh(); };

        addAndMakeVisible (portBox);
        portBox.setInputRestrictions (5, "0123456789");
        portBox.onReturnKey = [this] { applyPort(); };
        portBox.onFocusLost = [this] { applyPort(); };

        addAndMakeVisible (keyBox);
        keyBox.setReadOnly (true);
        keyBox.setPasswordCharacter ((juce::juce_wchar) 0x2022);

        for (auto* button : { &copyKey, &newKey, &copySetup })
            addAndMakeVisible (*button);

        copyKey.onClick = [this]
        {
            juce::SystemClipboard::copyTextToClipboard (owner.aiControlKey());
            status.setText ("The key is copied.", juce::dontSendNotification);
        };
        newKey.onClick = [this]
        {
            owner.newAiControlKey();
            refresh();
            status.setText ("A new key. AI apps set up with the old one need the new one.", juce::dontSendNotification);
        };
        copySetup.onClick = [this]
        {
            juce::SystemClipboard::copyTextToClipboard (owner.aiControlSetupCommand());
            status.setText ("Copied. Paste it in a terminal to add Web Sampler to Claude Code.", juce::dontSendNotification);
        };
        copySetup.setTooltip ("The command that adds Web Sampler to Claude Code. Other MCP apps take the address "
                              "http://127.0.0.1:<port>/mcp and the header Authorization: Bearer <key>.");

        setSize (560, 300);
        refresh();
    }

    void refresh()
    {
        enable.setToggleState (owner.aiControlOn(), juce::dontSendNotification);
        portBox.setText (juce::String (owner.aiControlPort()), false);
        keyBox.setText (owner.aiControlKey(), false);
        status.setText (owner.aiControlStatus(), juce::dontSendNotification);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (18, 14);
        intro.setBounds (area.removeFromTop (64));
        area.removeFromTop (8);
        enable.setBounds (area.removeFromTop (28));
        area.removeFromTop (12);

        auto portRow = area.removeFromTop (28);
        portLabel.setBounds (portRow.removeFromLeft (50));
        portBox.setBounds (portRow.removeFromLeft (90));
        area.removeFromTop (8);

        auto keyRow = area.removeFromTop (28);
        keyLabel.setBounds (keyRow.removeFromLeft (50));
        newKey.setBounds (keyRow.removeFromRight (90));
        keyRow.removeFromRight (6);
        copyKey.setBounds (keyRow.removeFromRight (90));
        keyRow.removeFromRight (6);
        keyBox.setBounds (keyRow);
        area.removeFromTop (14);

        copySetup.setBounds (area.removeFromTop (30).removeFromLeft (260));
        area.removeFromTop (10);
        status.setBounds (area.removeFromTop (40));
    }

private:
    void applyPort()
    {
        const int port = portBox.getText().getIntValue();

        if (port != owner.aiControlPort())
            owner.setAiControlPort (port);

        refresh();
    }

    MainComponent& owner;
    juce::Label intro, portLabel, keyLabel, status;
    juce::ToggleButton enable;
    juce::TextEditor portBox, keyBox;
    juce::TextButton copyKey { "Copy key" }, newKey { "New key" }, copySetup { "Copy setup for Claude Code" };
};

class AiControlWindow : public juce::DocumentWindow
{
public:
    AiControlWindow (MainComponent& ownerIn, juce::LookAndFeel* feel)
        : juce::DocumentWindow ("AI control (MCP)", juce::Colours::black, juce::DocumentWindow::closeButton), owner (ownerIn)
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (32);
        setResizable (false, false);
        setLookAndFeel (feel);
        setColour (juce::DocumentWindow::backgroundColourId, juce::Colours::black);
        setColour (juce::DocumentWindow::textColourId, juce::Colour (0xffe7e9ea));
        setContentOwned (new AiControlPanel (owner), true);
        centreAroundComponent (&owner, getWidth(), getHeight());
    }

    ~AiControlWindow() override
    {
        setLookAndFeel (nullptr);
    }

    void closeButtonPressed() override
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (&owner)]
        {
            if (safe != nullptr)
                safe->aiWindow.reset();
        });
    }

private:
    MainComponent& owner;
};

//==============================================================================
void MainComponent::showAiControl()
{
    if (aiWindow == nullptr)
        aiWindow = std::make_unique<AiControlWindow> (*this, theme.get());

    aiWindow->setVisible (true);
    aiWindow->toFront (true);
}

bool MainComponent::aiControlOn() const
{
    return mcp != nullptr && mcp->isListening();
}

int MainComponent::aiControlPort() const
{
    const int saved = loadStringProperty ("mcpPort").getIntValue();
    return saved >= 1024 && saved <= 65535 ? saved : defaultMcpPort;
}

juce::String MainComponent::aiControlKey()
{
    auto key = loadStringProperty ("mcpKey");

    if (key.length() < 16)
    {
        key = McpServer::makeKey();
        storeStringProperty ("mcpKey", key);
    }

    return key;
}

void MainComponent::newAiControlKey()
{
    storeStringProperty ("mcpKey", McpServer::makeKey());

    if (aiControlOn())
        setAiControl (true);
}

void MainComponent::setAiControlPort (int port)
{
    storeStringProperty ("mcpPort", juce::String (juce::jlimit (1024, 65535, port)));

    if (aiControlOn())
        setAiControl (true);
}

juce::String MainComponent::aiControlSetupCommand()
{
    return "claude mcp add --transport http nokk http://127.0.0.1:" + juce::String (aiControlPort())
         + "/mcp --header \"Authorization: Bearer " + aiControlKey() + "\"";
}

juce::String MainComponent::aiControlStatus() const
{
    if (aiControlError.isNotEmpty())
        return "Not on: " + aiControlError;

    return aiControlOn() ? "On, at http://127.0.0.1:" + juce::String (mcp->getPort()) + "/mcp"
                         : "Off. Nothing can control Web Sampler.";
}

void MainComponent::setAiControl (bool on)
{
    if (mcp == nullptr)
        mcp = std::make_unique<McpServer>();

    aiControlError.clear();
    mcp->stop();

    if (on)
    {
        mcp->setServerInfo (appFullTitle(), shortBuildLabel());
        mcp->setTools (aiControlTools());
        aiControlError = mcp->start (aiControlPort(), aiControlKey());
    }

    storeFlag ("mcpOn", on && aiControlError.isEmpty());
    setStatus (aiControlError.isNotEmpty() ? "AI control could not start: " + aiControlError
               : on ? "AI control is on: AI apps with the key can control Web Sampler."
                    : "AI control is off.");
}

void MainComponent::setupAiControl()
{
    if (loadFlagProperty ("mcpOn"))
        setAiControl (true);
}

std::vector<McpServer::Tool> MainComponent::aiControlTools()
{
    // Each runs on the message thread, as a click would. A tool that outlives the app does nothing.
    const auto safe = juce::Component::SafePointer<MainComponent> (this);
    std::vector<McpServer::Tool> tools;
    const auto add = [&tools, safe] (const char* name, const char* description, juce::var inputSchema,
                                     std::function<juce::String (MainComponent&, const juce::var&, bool&)> run)
    {
        tools.push_back ({ name, description, inputSchema, [safe, run] (const juce::var& arguments, bool& failed)
        {
            if (safe == nullptr)
            {
                failed = true;
                return juce::String ("Web Sampler is closing.");
            }

            return run (*safe, arguments, failed);
        } });
    };

    add ("get_state", "What Web Sampler shows now: its areas, playback, the picked clip, and how many clips there are.",
         schema ({}), [] (MainComponent& app, const juce::var&, bool&)
    {
        const int row = app.activeRow();
        juce::String text;
        text << appFullTitle() << " " << shortBuildLabel() << "\n"
             << "Areas: browser " << yesNo (! app.browserHidden) << ", modular " << yesNo (app.modularMode) << "\n"
             << "Playing: " << (app.transport.isPlaying() ? "yes" : "no") << "\n"
             << "Clips: " << (int) app.clips.size() << "\n"
             << "Picked clip: " << (row >= 0 && row < (int) app.clips.size() ? juce::String (row) + " " + app.clips[(size_t) row].name
                                                                             : juce::String ("none"));
        return text;
    });

    add ("list_clips", "The clip list: each clip's index, name, and length.",
         schema ({ { "limit", field ("integer", "The most clips to list (default 200).") } }),
         [] (MainComponent& app, const juce::var& arguments, bool&)
    {
        const int limit = juce::jlimit (1, 5000, (int) arguments.getProperty ("limit", 200));
        juce::String text;

        for (int i = 0; i < (int) app.clips.size() && i < limit; ++i)
        {
            const auto& clip = app.clips[(size_t) i];
            text << i << ". " << clip.name << " (" << juce::String (clip.seconds, 2) << " s)\n";
        }

        return text.isEmpty() ? juce::String ("The clip list is empty.") : text;
    });

    add ("select_clip", "Picks a clip in the list by its index (from list_clips), as a click on it would.",
         schema ({ { "index", field ("integer", "The clip's index.") } }, { "index" }),
         [] (MainComponent& app, const juce::var& arguments, bool& failed)
    {
        const int index = (int) arguments.getProperty ("index", -1);

        if (! juce::isPositiveAndBelow (index, (int) app.clips.size()))
        {
            failed = true;
            return juce::String ("No clip ") + juce::String (index) + ". There are " + juce::String ((int) app.clips.size()) + ".";
        }

        app.table.selectRow (index);
        return "Picked " + app.clips[(size_t) index].name + ".";
    });

    add ("play", "Plays the picked clip.", schema ({}),
         [] (MainComponent& app, const juce::var&, bool&) { app.playClicked(); return juce::String ("Playing."); });

    add ("stop", "Stops playback.", schema ({}),
         [] (MainComponent& app, const juce::var&, bool&) { app.stopClicked(); return juce::String ("Stopped."); });

    add ("set_mode", "Turns one of Web Sampler's areas on or off, as its icon on the menu row does.",
         schema ({ { "mode", field ("string", "Which one.", { "browser", "modular", "clips", "devices", "export" }) },
                   { "on", field ("boolean", "On (true) or off (false).") } }, { "mode", "on" }),
         [] (MainComponent& app, const juce::var& arguments, bool& failed)
    {
        const auto mode = arguments.getProperty ("mode", {}).toString();
        const bool on = (bool) arguments.getProperty ("on", true);

        if (mode == "browser") app.setBrowserHidden (! on);
        else if (mode == "modular") app.setModularMode (on);
        else if (mode == "clips") app.setPartHidden (hideClips, ! on);
        else if (mode == "devices") app.setPartHidden (hideDevices, ! on);
        else if (mode == "export") app.setPartHidden (hideExport, ! on);
        else
        {
            failed = true;
            return "No mode named " + mode + ".";
        }

        return mode + " is " + yesNo (on) + ".";
    });

    add ("open_page", "Opens a web page in Web Sampler's browser, to play and sample from.",
         schema ({ { "url", field ("string", "The page's address.") } }, { "url" }),
         [] (MainComponent& app, const juce::var& arguments, bool& failed)
    {
        const auto url = arguments.getProperty ("url", {}).toString().trim();

        if (url.isEmpty())
        {
            failed = true;
            return juce::String ("No address.");
        }

        if (app.browserHidden)
            app.setBrowserHidden (false);

        app.address.setText (url, juce::dontSendNotification);
        app.goToAddress (false);
        return "Opening " + url + ".";
    });

    add ("export_clips", "Saves clips to the save folder in the chosen format, by their indexes.",
         schema ({ { "indexes", integers ("The clips' indexes.") } }, { "indexes" }),
         [] (MainComponent& app, const juce::var& arguments, bool& failed)
    {
        std::vector<juce::String> ids;

        if (auto* list = arguments.getProperty ("indexes", {}).getArray())
            for (const auto& each : *list)
                if (juce::isPositiveAndBelow ((int) each, (int) app.clips.size()))
                    ids.push_back (app.clips[(size_t) (int) each].id);

        if (ids.empty())
        {
            failed = true;
            return juce::String ("None of those indexes is a clip.");
        }

        app.saveClips (ids);
        return "Saving " + juce::String ((int) ids.size()) + (ids.size() == 1 ? " clip." : " clips.");
    });

    return tools;
}
