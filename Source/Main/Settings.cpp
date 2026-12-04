#include "MainShared.h"

// MainComponent: Colours, hotkeys, clip length, volumes, and mutes.

namespace
{
juce::String secondsNumber (double seconds)
{
    const auto rounded = std::round (seconds * 100.0) / 100.0;

    if (std::abs (rounded - std::round (rounded)) < 0.001)
        return juce::String ((int) std::llround (rounded));

    auto text = juce::String (rounded, 2);

    while (text.endsWithChar ('0'))
        text = text.dropLastCharacters (1);

    if (text.endsWithChar ('.'))
        text = text.dropLastCharacters (1);

    return text;
}

} // namespace

void MainComponent::loadAccents()
{
    for (int index = 0; index < Accents::slotCount; ++index)
    {
        const auto stored = loadStringProperty (Accents::storeKeys[index]).trim();

        if (stored.length() >= 6 && stored.containsOnly ("0123456789abcdefABCDEF"))
            Accents::current[index] = juce::Colour::fromString (stored).withAlpha (1.0f).getARGB();

        // The pen has no colour of its own any more: it is drawn like the other buttons.
        if (index == Accents::pen)
            Accents::current[index] = Accents::penWhite;

        // Purple picked before it was made lighter comes back as the lighter one.
        if (Accents::current[index] == Accents::oldPurple)
            Accents::current[index] = Accents::purple;
    }
}

void MainComponent::showColors()
{
    if (colorsWindow != nullptr)
    {
        colorsWindow->toFront (true);
        return;
    }

    auto* panel = new ColorsPanel();
    panel->onChanged = [this] (Accents::Slot slot)
    {
        const auto colour = Accents::get (slot);
        storeStringProperty (Accents::storeKeys[slot], colour.toString());

        if (slot == Accents::pen)
            applyPenColour();

        // Every panel reads its colour when it paints, so one repaint shows it everywhere.
        repaint();
        setStatus (juce::String (Accents::names[slot]) + " colour is #" + colour.toDisplayString (false) + ".");
    };
    colorsWindow = std::make_unique<ColorsWindow> (panel, theme.get(), *this, [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->closeColors(); });
    });
    colorsWindow->setVisible (true);
}

// The pen's button icon and its cursor in the piano roll and Seq, in the buttons' own colour.
void MainComponent::applyPenColour()
{
    const auto colour = juce::Colour (Accents::penWhite);

    if (auto pencilIcon = loadIcon ("pencil.svg", colour, true))
    {
        // The same size the pen reads at on its button, so the cursor matches the icon.
        juce::Image pencilImage (juce::Image::ARGB, 22, 22, true);
        juce::Graphics pencilGraphics (pencilImage);
        pencilIcon->drawWithin (pencilGraphics, pencilImage.getBounds().toFloat(),
                                juce::RectanglePlacement::centred, 1.0f);
        keyboard.setPencilImage (pencilImage);
        drumRack.setPencilImage (pencilImage);
    }

    juce::Image icon (juce::Image::ARGB, 18, 18, true);

    if (auto drawable = loadIcon ("pencil.svg", colour, true))
    {
        juce::Graphics g (icon);
        drawable->drawWithin (g, icon.getBounds().toFloat().reduced (1.0f), juce::RectanglePlacement::centred, 1.0f);
    }

    keyboard.setPencilIcon (icon);
    drumRack.setPencilIcon (icon);
}

void MainComponent::closeColors()
{
    if (colorsWindow == nullptr)
        return;

    colorsWindow->setLookAndFeel (nullptr);
    colorsWindow.reset();
}

void MainComponent::closeHotkeys()
{
    if (hotkeysWindow == nullptr)
        return;

    hotkeysWindow->setLookAndFeel (nullptr);
    hotkeysWindow.reset();
}

void MainComponent::chooseClipLength()
{
    auto text = lengthBox.getText().trim().toLowerCase();
    double seconds = 0.0;
    auto ok = false;

    if (text.isEmpty() || text == "max" || text == "whole" || text == "all")
        ok = true;
    else
        ok = parseClipSeconds (text, seconds);

    if (! ok || seconds < 0.0)
    {
        lengthBox.setText (clipLengthLimit <= 0.0 ? juce::String() : secondsNumber (clipLengthLimit), juce::dontSendNotification);
        setStatus ("Type seconds, such as 12 or 1:30. Leave it empty for the whole clip.");
        return;
    }

    const auto capped = seconds > 30.0 * 60.0;

    if (capped)
        seconds = 30.0 * 60.0;

    lengthBox.setText (seconds <= 0.0 ? juce::String() : secondsNumber (seconds), juce::dontSendNotification);

    if (std::abs (seconds - clipLengthLimit) < 0.001 && ! capped)
        return;

    clipLengthLimit = seconds;
    pushMaxLength();
    setStatus (capped ? "Max length is capped at 30 minutes."
                      : seconds <= 0.0 ? "Max length is the whole clip."
                                       : "Max length is " + clipLengthName() + ".");
}

void MainComponent::pushMaxLength()
{
    if (browser == nullptr)
        return;

    const auto seconds = clipLengthLimit > 0.0 ? secondsNumber (clipLengthLimit) : juce::String ("0");
    browser->evaluateJavascript ("window.__bugSetMaxSeconds && window.__bugSetMaxSeconds(" + seconds + ");");
}

void MainComponent::pushPageVolume()
{
    if (browser == nullptr)
        return;

    const auto level = juce::String (pageVolumeDial.getValue(), 4);
    const auto muted = pageMuted ? juce::String ("true") : juce::String ("false");
    browser->evaluateJavascript ("window.__bugSetPageVolume && window.__bugSetPageVolume(" + level + "," + muted + ");");
}

void MainComponent::refreshVolumeIcons()
{
    const auto pageFile = volumeIconFile (pageVolumeDial.getValue(), pageMuted);

    if (pageFile != pageVolumeIcon)
    {
        pageVolumeIcon = pageFile;
        applyIcon (pageVolumeButton, pageFile, false, juce::Colour (0xffe7e9ea));
    }
}

void MainComponent::togglePageMute()
{
    const bool silent = pageMuted || pageVolumeDial.getValue() <= 0.0005;

    if (silent)
    {
        pageMuted = false;
        pageVolumeDial.setDimmed (false);

        if (pageVolumeDial.getValue() <= 0.0005)
        {
            pageVolumeDial.setValue (pageVolumeHeld > 0.0005 ? pageVolumeHeld : 1.0, juce::sendNotificationSync);
            return;
        }
    }
    else
    {
        pageVolumeHeld = pageVolumeDial.getValue();
        pageMuted = true;
        pageVolumeDial.setDimmed (true);
    }

    refreshVolumeIcons();
    storeLevel ("pageVolume", pageVolumeDial.getValue(), "pageMuted", pageMuted);
    pushPageVolume();
    applyClipGain();
}

void MainComponent::applyClipGain()
{
    if (matchPageVolume)
    {
        outputVolume = juce::jlimit (0.0, 1.0, matchedLevel() * matchTrim);
        outDial.setValue (outputVolume, juce::dontSendNotification);
    }

    const double clipLevel = outputVolume;
    const float gain = previewMuted || clipLevel <= 0.0005 ? 0.0f : (float) clipLevel;
    // Shared Windows Audio already follows the mixer session. ASIO and exclusive
    // have no session slider, so the WebView mixer level is applied here.
    // Either way the saved sample stays dry.
    const float follow = mixerLink != nullptr ? mixerLink->playbackScale() : 1.0f;
    transport.setGain (juce::jlimit (0.0f, 1.0f, gain * follow));
}

double MainComponent::matchedLevel() const
{
    float site = mediaOwnGain;

    // Record and microphone takes already include the level that was heard.
    // A sampled file is the dry sound, so follow the page player's own gain too.
    if (playingRow >= 0 && playingRow < (int) clips.size())
    {
        const auto& id = clips[(size_t) playingRow].id;

        if (id.startsWith ("rec-") || id.startsWith ("in-"))
            site = 1.0f;
    }

    // ASIO and exclusive skip the Windows volume the page is heard through, so Out takes it instead.
    const double windows = mixerLink != nullptr ? (double) mixerLink->outputScale() : 1.0;

    return juce::jlimit (0.0, 1.0, pageVolumeDial.getValue() * (double) site * windows);
}

void MainComponent::setMatchTrim (double outGain, bool store)
{
    const double level = matchedLevel();

    // With the browser near silent there is no level to measure the push against.
    if (level > 0.001)
        matchTrim = juce::jlimit (0.0, 64.0, outGain / level);

    if (store)
        storeDoubleProperty ("matchTrim", matchTrim);
}

// One line per Play in Help > Logs, so a level or tone report can be checked against real numbers.
void MainComponent::logPlayback (const Clip& clip, double previewRate)
{
    const auto decibels = [] (double gain)
    {
        return gain <= 0.00001 ? juce::String ("off") : juce::String (juce::Decibels::gainToDecibels (gain), 1) + " dB";
    };

    juce::StringArray effects;

    if (eqSettingsFromClip (clip).active()) effects.add ("EQ");
    if (fxSettingsFromClip (clip).active()) effects.add ("FX");
    if (clip.driveOn) effects.add ("Drive");
    if (clip.compOn) effects.add ("Comp");
    if (clip.limitOn) effects.add ("Limit");
    if (clip.glitchOn) effects.add ("Glitch");
    if (clip.normalize) effects.add ("Normalize");
    if (clip.mono) effects.add ("Mono");
    if (clip.pitch != 0) effects.add ("Pitch " + juce::String (clip.pitch));
    if (std::abs (clip.fine) >= 0.5f) effects.add ("Fine " + juce::String (juce::roundToInt (clip.fine)) + " ct");
    if (clip.editVolume < 0.999f) effects.add ("Volume " + decibels (clip.editVolume));
    if (clip.fadeIn > 0 || clip.fadeOut > 0) effects.add ("Fades");

    juce::String device = "none";

    if (auto* current = deviceManager.getCurrentAudioDevice())
        device = deviceManager.getCurrentAudioDeviceType() + " / " + current->getName() + " / "
               + juce::String (current->getCurrentSampleRate(), 0) + " Hz / "
               + juce::String (current->getCurrentBufferSizeSamples()) + " samples";

    AppLog::info ("Play \"" + clip.name + "\": file " + juce::String (clip.sampleRate, 0) + " Hz "
                  + juce::String (clip.bitDepth) + (clip.bitFloat ? "-bit float " : "-bit ")
                  + juce::String (clip.channels) + " ch, played at " + juce::String (previewRate, 0) + " Hz. "
                  + "Output " + device + ". "
                  + "Match " + (matchPageVolume ? "on" : "off")
                  + ", browser " + decibels (pageVolumeDial.getValue())
                  + ", site player " + decibels (mediaOwnGain) + (mediaOwnLive ? " (live)" : "")
                  + ", Out " + decibels (outputVolume) + (previewMuted ? " muted" : "")
                  + ", boost " + decibels (matchTrim)
                  + ", session " + decibels (mixerLink != nullptr ? mixerLink->playbackScale() : 1.0f)
                  + ", Windows " + decibels (mixerLink != nullptr ? mixerLink->outputScale() : 1.0f)
                  + ", clip gain " + decibels (transport.getGain())
                  + ", master " + decibels (masterVolume) + ". "
                  + "Clip effects: " + (effects.isEmpty() ? juce::String ("none") : effects.joinIntoString (", ")) + ".");
}

void MainComponent::requestPlayerVolume()
{
    if (browser == nullptr)
        return;

    browser->evaluateJavascript (
        "(function(){function w(win,d){if(!win||d>4)return;"
        "try{if(win.__bugReportOwn)win.__bugReportOwn();}catch(e){}"
        "var n=0;try{n=win.frames.length;}catch(e2){return;}"
        "for(var i=0;i<n;i++){try{w(win.frames[i],d+1);}catch(e3){}}}"
        "w(window,0);})();");
}

void MainComponent::setVolumeTarget (bool)
{
}

void MainComponent::publishInputGain()
{
    const float level = inputMuted || inputLevel <= 0.0005f ? 0.0f : (float) juce::jlimit (0.0, 1.0, inputLevel);
    inputTap.gain.store (level);
}

void MainComponent::publishDesktopGain()
{
    const float level = desktopMuted || desktopLevel <= 0.0005 ? 0.0f : (float) juce::jlimit (0.0, 1.0, desktopLevel);
    inputTap.deskGain.store (level);
}

void MainComponent::toggleDesktopMute()
{
    if (desktopMuted || desktopLevel <= 0.0005)
    {
        desktopMuted = false;
        desktopLevel = desktopHeld > 0.0005 ? desktopHeld : 1.0;
    }
    else
    {
        desktopHeld = desktopLevel;
        desktopMuted = true;
    }

    publishDesktopGain();
    storeLevel ("desktopVolume", desktopLevel, "desktopMuted", desktopMuted);
}

void MainComponent::toggleInputMute()
{
    const bool silent = inputMuted || inDial.getValue() <= 0.0005;

    if (silent)
    {
        inputMuted = false;

        if (inDial.getValue() <= 0.0005)
        {
            inputLevel = 0.0;
            inDial.setDimmed (true);
            publishInputGain();
            storeLevel ("inputVolume", inputLevel, "inputMuted", inputMuted);
            return;
        }

        inDial.setDimmed (false);
    }
    else
    {
        inputHeld = inDial.getValue();
        inputMuted = true;
        inDial.setDimmed (true);
    }

    inputLevel = inDial.getValue();
    publishInputGain();
    storeLevel ("inputVolume", inputLevel, "inputMuted", inputMuted);
}

void MainComponent::toggleOutputMute()
{
    const bool silent = previewMuted || outDial.getValue() <= 0.0005;

    if (silent)
    {
        previewMuted = false;
        outDial.setDimmed (false);

        if (outDial.getValue() <= 0.0005)
        {
            outDial.setValue (previewHeld > 0.0005 ? previewHeld : 1.0, juce::sendNotificationSync);
            return;
        }
    }
    else
    {
        previewHeld = outDial.getValue();
        previewMuted = true;
        outDial.setDimmed (true);
    }

    outputVolume = outDial.getValue();
    applyClipGain();
    storeLevel ("previewVolume", outputVolume, "previewMuted", previewMuted);
}

juce::String MainComponent::clipLengthName() const
{
    if (clipLengthLimit <= 0.0)
        return "the whole clip";

    const auto number = secondsNumber (clipLengthLimit);
    return number + (number == "1" ? " second" : " seconds");
}

void MainComponent::revealBrowser()
{
    if (browser == nullptr)
        return;

    pushEditKeys();
    browserReady = true;

    if (homeOpen || browser->isVisible())
        return;

    browser->setVisible (true);
    resized();
}

void MainComponent::showHome()
{
    homeOpen = true;

    if (browser != nullptr)
        browser->setVisible (false);

    if (homePanel != nullptr)
    {
        homePanel->setVisible (true);
        homePanel->toFront (false);
    }

    resized();
}

void MainComponent::hideHome()
{
    if (! homeOpen)
        return;

    homeOpen = false;

    if (homePanel != nullptr)
        homePanel->setVisible (false);

    if (browserReady && browser != nullptr)
        browser->setVisible (true);

    resized();
}
