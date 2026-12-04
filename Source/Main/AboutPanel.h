#pragma once

// Included by MainShared.h, which brings in what this needs first.

class AboutPanel : public juce::Component
{
public:
    AboutPanel()
    {
        setOpaque (true);
        setWantsKeyboardFocus (true);
        addAndMakeVisible (site);
        setSize (380, 118);
        placeSite();
    }

    std::function<void()> onClose;

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
        g.setColour (juce::Colour (0xffe7e9ea));
        g.setFont (juce::Font (juce::FontOptions (16.0f).withStyle ("Bold")));
        g.drawText (appFullTitle() + " " + shortBuildLabel() + " by " + appMaker(), 20, 18, getWidth() - 40, 24, juce::Justification::centredLeft);
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        g.setColour (juce::Colour (0xff9197a1));
        g.drawText ("Sample anything, then edit, record, master, and share it.", 20, 46, getWidth() - 40, 20, juce::Justification::centredLeft);
    }

    void resized() override
    {
        placeSite();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            if (onClose)
                onClose();

            return true;
        }

        return false;
    }

private:
    static constexpr const char* siteText = "nokk.cc";

    class SiteLink : public juce::Component
    {
    public:
        SiteLink()
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setRepaintsOnMouseActivity (true);
        }

        void paint (juce::Graphics& g) override
        {
            const auto font = juce::Font (juce::FontOptions (15.0f));
            const bool hot = isMouseOver();
            g.setColour (hot ? juce::Colours::white : juce::Colour (0xffe7e9ea));
            g.setFont (font);
            g.drawText (siteText, getLocalBounds(), juce::Justification::centredLeft);

            if (hot)
            {
                const int textW = juce::GlyphArrangement::getStringWidthInt (font, siteText);
                g.fillRect (0, getHeight() - 2, textW, 1);
            }
        }

        void mouseUp (const juce::MouseEvent& event) override
        {
            if (! event.mouseWasClicked())
                return;

            if (! getLocalBounds().contains (event.getPosition()))
                return;

            juce::URL (juce::String ("https://") + siteText).launchInDefaultBrowser();
        }
    };

    void placeSite()
    {
        const auto font = juce::Font (juce::FontOptions (15.0f));
        const int textW = juce::GlyphArrangement::getStringWidthInt (font, siteText);
        // Under the line about what it does.
        site.setBounds (20, 78, textW + 4, 24);
    }

    SiteLink site;
};

class AboutWindow : public juce::DocumentWindow
{
public:
    AboutWindow (MainComponent& ownerIn, AboutPanel* panel, juce::LookAndFeel* feel)
        : juce::DocumentWindow ("About", juce::Colours::black, juce::DocumentWindow::closeButton),
          owner (ownerIn)
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (32);
        setResizable (false, false);
        setLookAndFeel (feel);
        setColour (juce::DocumentWindow::backgroundColourId, juce::Colours::black);
        setColour (juce::DocumentWindow::textColourId, juce::Colour (0xffe7e9ea));

        if (panel != nullptr)
            panel->onClose = [this] { closeButtonPressed(); };

        setContentOwned (panel, true);
        centreAroundComponent (&owner, getWidth(), getHeight());
    }

    void closeButtonPressed() override
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (&owner)]
        {
            if (safe != nullptr)
                safe->closeAbout();
        });
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            closeButtonPressed();
            return true;
        }

        return juce::DocumentWindow::keyPressed (key);
    }

private:
    MainComponent& owner;
};

