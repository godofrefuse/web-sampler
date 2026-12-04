#include "MainShared.h"

// MainComponent: Waveform zoom, pan, trim, and the wave keys.

namespace
{
std::vector<float> peaksForRange (const juce::AudioBuffer<float>& audio, int start, int end, int bars)
{
    const int count = juce::jmax (1, bars);
    std::vector<float> peaks ((size_t) count, 0.0f);
    const int samples = audio.getNumSamples();
    start = juce::jlimit (0, samples, start);
    end = juce::jlimit (start, samples, end);
    const int total = juce::jmax (1, end - start);
    const int channels = audio.getNumChannels();

    for (int i = 0; i < count; ++i)
    {
        const int first = start + (int) ((juce::int64) i * total / count);
        const int last = start + juce::jmin (total, juce::jmax (1, (int) ((juce::int64) (i + 1) * total / count)));
        float peak = 0.0f;

        for (int channel = 0; channel < channels; ++channel)
        {
            const auto* data = audio.getReadPointer (channel);

            for (int sample = first; sample < last && sample < samples; ++sample)
                peak = juce::jmax (peak, std::abs (data[sample]));
        }

        peaks[(size_t) i] = juce::jlimit (0.0f, 1.0f, peak);
    }

    return peaks;
}

struct WaveBinding
{
    bool command = false;
    bool shift = false;
    bool alt = false;
    int button = 1;

    int wheel = 0;

    bool matches (const juce::MouseEvent& event) const
    {
        if (wheel != 0)
            return false;

        const bool down = (button == 1 && event.mods.isLeftButtonDown())
                       || (button == 2 && event.mods.isRightButtonDown())
                       || (button == 3 && event.mods.isMiddleButtonDown());

        if (! down)
            return false;

        return command == event.mods.isCommandDown()
            && shift == event.mods.isShiftDown()
            && alt == event.mods.isAltDown();
    }

    bool matchesWheel (const juce::ModifierKeys& mods, float wheelUp) const
    {
        if (wheel == 0 || std::abs (wheelUp) < 0.01f)
            return false;

        if ((wheel == 1 && wheelUp <= 0.0f) || (wheel == 2 && wheelUp >= 0.0f))
            return false;

        return command == mods.isCommandDown()
            && shift == mods.isShiftDown()
            && alt == mods.isAltDown();
    }

    bool modifiersHeld (const juce::ModifierKeys& mods) const
    {
        if (! command && ! shift && ! alt)
            return false;

        return command == mods.isCommandDown()
            && shift == mods.isShiftDown()
            && alt == mods.isAltDown();
    }

    juce::String stored() const
    {
        juce::StringArray parts;

        if (command)
            parts.add ("command");

        if (shift)
            parts.add ("shift");

        if (alt)
            parts.add ("alt");

        if (wheel == 1)
            parts.add ("wheelup");
        else if (wheel == 2)
            parts.add ("wheeldown");
        else
            parts.add (button == 2 ? "right" : button == 3 ? "middle" : "left");

        return parts.joinIntoString ("+");
    }

    juce::String label() const
    {
        juce::StringArray parts;

        if (command)
           #if JUCE_MAC
            parts.add ("Cmd");
           #else
            parts.add ("Ctrl");
           #endif

        if (shift)
            parts.add ("Shift");

        if (alt)
            parts.add ("Alt");

        if (wheel == 1)
            parts.add ("scroll up");
        else if (wheel == 2)
            parts.add ("scroll down");
        else
            parts.add (button == 2 ? "right click" : button == 3 ? "middle click" : "left click");

        return parts.joinIntoString (" + ");
    }

    static WaveBinding fromEvent (const juce::MouseEvent& event)
    {
        WaveBinding binding;
        binding.command = event.mods.isCommandDown();
        binding.shift = event.mods.isShiftDown();
        binding.alt = event.mods.isAltDown();
        binding.button = event.mods.isRightButtonDown() ? 2 : event.mods.isMiddleButtonDown() ? 3 : 1;
        return binding;
    }

    static WaveBinding parse (juce::String text, WaveBinding fallback)
    {
        text = text.trim().toLowerCase();

        if (text.isEmpty())
            return fallback;

        WaveBinding binding;
        binding.button = 0;

        for (const auto& token : juce::StringArray::fromTokens (text, "+", ""))
        {
            const auto part = token.trim();

            if (part == "command" || part == "ctrl" || part == "cmd")
                binding.command = true;
            else if (part == "shift")
                binding.shift = true;
            else if (part == "alt")
                binding.alt = true;
            else if (part == "left")
                binding.button = 1;
            else if (part == "right")
                binding.button = 2;
            else if (part == "middle")
                binding.button = 3;
            else if (part == "wheelup" || part == "scrollup")
                binding.wheel = 1;
            else if (part == "wheeldown" || part == "scrolldown")
                binding.wheel = 2;
            else
                return fallback;
        }

        return binding.button == 0 && binding.wheel == 0 ? fallback : binding;
    }
};

juce::String editTokenFrom (const juce::KeyPress& key)
{
    const int code = key.getKeyCode();

    if (code == juce::KeyPress::escapeKey)
        return {};

    if (code == juce::KeyPress::spaceKey)      return "space";
    if (code == juce::KeyPress::tabKey)        return "tab";
    if (code == juce::KeyPress::deleteKey)     return "delete";
    if (code == juce::KeyPress::backspaceKey)  return "backspace";
    if (code == juce::KeyPress::leftKey)       return "left";
    if (code == juce::KeyPress::rightKey)      return "right";
    if (code == juce::KeyPress::upKey)         return "up";
    if (code == juce::KeyPress::downKey)       return "down";
    if (code == juce::KeyPress::returnKey)     return "enter";
    if (code == juce::KeyPress::homeKey)       return "home";
    if (code == juce::KeyPress::endKey)        return "end";
    if (code == juce::KeyPress::pageUpKey)     return "pageup";
    if (code == juce::KeyPress::pageDownKey)   return "pagedown";

    for (int i = 0; i < 16; ++i)
        if (code == juce::KeyPress::F1Key + i)
            return "f" + juce::String (i + 1);

    for (int i = 0; i < 10; ++i)
        if (code == juce::KeyPress::numberPad0 + i)
            return juce::String (i);

    if (code >= 'A' && code <= 'Z')
        return juce::String::charToString ((juce::juce_wchar) (code - 'A' + 'a'));

    if (code >= 'a' && code <= 'z')
        return juce::String::charToString ((juce::juce_wchar) code);

    if (code >= '0' && code <= '9')
        return juce::String::charToString ((juce::juce_wchar) code);

    return {};
}

bool knownEditToken (juce::String part)
{
    part = part.trim().toLowerCase();

    if (part == "return")
        part = "enter";

    if (part.length() == 1)
    {
        const auto character = part[0];
        return (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9');
    }

    if (part == "space" || part == "tab" || part == "delete" || part == "backspace"
        || part == "left" || part == "right" || part == "up" || part == "down"
        || part == "enter" || part == "home" || part == "end"
        || part == "pageup" || part == "pagedown")
        return true;

    if (part.length() >= 2 && part.length() <= 3 && part[0] == 'f')
    {
        const auto number = part.substring (1).getIntValue();
        return number >= 1 && number <= 16 && part == "f" + juce::String (number);
    }

    return false;
}

juce::String normalizedEditToken (juce::String part)
{
    part = part.trim().toLowerCase();
    return part == "return" ? juce::String ("enter") : part;
}

juce::String editTokenLabel (const juce::String& token)
{
    if (token == "pageup")
        return "Page Up";

    if (token == "pagedown")
        return "Page Down";

    if (token.length() == 1 || (token.startsWith ("f") && token.substring (1).containsOnly ("0123456789")))
        return token.toUpperCase();

    return token.substring (0, 1).toUpperCase() + token.substring (1);
}

struct EditBinding
{
    bool command = false;
    bool shift = false;
    bool alt = false;
    juce::String token;

    bool matches (const juce::KeyPress& key) const
    {
        if (token.isEmpty() || editTokenFrom (key) != token)
            return false;

        const auto mods = key.getModifiers();
        return command == mods.isCommandDown()
            && shift == mods.isShiftDown()
            && alt == mods.isAltDown();
    }

    juce::String stored() const
    {
        juce::StringArray parts;

        if (command)
            parts.add ("command");

        if (shift)
            parts.add ("shift");

        if (alt)
            parts.add ("alt");

        parts.add (token);
        return parts.joinIntoString ("+");
    }

    juce::String label() const
    {
        juce::StringArray parts;

        if (command)
           #if JUCE_MAC
            parts.add ("Cmd");
           #else
            parts.add ("Ctrl");
           #endif

        if (shift)
            parts.add ("Shift");

        if (alt)
            parts.add ("Alt");

        parts.add (editTokenLabel (token));
        return parts.joinIntoString (" + ");
    }

    static EditBinding fromKey (const juce::KeyPress& key)
    {
        EditBinding binding;
        binding.token = editTokenFrom (key);

        if (binding.token.isEmpty())
            return binding;

        const auto mods = key.getModifiers();
        binding.command = mods.isCommandDown();
        binding.shift = mods.isShiftDown();
        binding.alt = mods.isAltDown();
        return binding;
    }

    static EditBinding parse (juce::String text, EditBinding fallback)
    {
        text = text.trim().toLowerCase();

        if (text.isEmpty())
            return fallback;

        EditBinding binding;

        for (const auto& piece : juce::StringArray::fromTokens (text, "+", ""))
        {
            const auto part = piece.trim();

            if (part.isEmpty())
                continue;

            if (part == "command" || part == "ctrl" || part == "cmd")
                binding.command = true;
            else if (part == "shift")
                binding.shift = true;
            else if (part == "alt" || part == "option")
                binding.alt = true;
            else if (binding.token.isEmpty() && knownEditToken (part))
                binding.token = normalizedEditToken (part);
            else
                return fallback;
        }

        return binding.token.isEmpty() ? fallback : binding;
    }
};

// Every keyboard shortcut: its saved name, where it works, what it does, and its default key.
// The order is MainComponent::HotkeyAction's.
const char* const hotkeyIds[] = { "play", "undo", "redo", "rename", "copy", "cut", "paste", "duplicate", "pen",
                                   "find", "back", "forward", "tap", "screenshot", "effectsOff" };
const char* const hotkeyGroups[] = { "Playback", "Editing", "Editing", "Editing", "Editing", "Editing", "Editing", "Editing",
                                      "Piano roll and Seq", "Browser", "Browser", "Browser", "Tempo", "App", "App" };
const char* const hotkeyNames[] = { "Play or pause", "Undo", "Redo", "Rename the clip", "Copy notes or steps",
                                     "Cut notes or steps", "Paste notes or steps", "Duplicate", "Pen on or off",
                                     "Find on the page", "Page back", "Page forward", "Tap tempo (with Tap lit)",
                                     "Screenshot", "All effects off" };
const char* const hotkeyDefaults[] = { "space", "command+z", "command+shift+z", "command+r", "command+c", "command+x",
                                        "command+v", "command+d", "b", "command+f", "alt+left", "alt+right", "", "f12", "" };
} // namespace

void MainComponent::zoomWaveform (int sample, bool inward)
{
    const int total = waveform.sampleCount();

    if (total <= 1)
        return;

    const int span = waveform.shownSpan();
    const int start = waveform.shownStart();
    const int floorSpan = juce::jmin (total, juce::jmax (256, waveform.getWidth()));

    if (inward && span <= floorSpan)
        return;

    if (! inward && span >= total)
        return;

    constexpr double stepRatio = 1.5;
    const auto widened = (juce::int64) std::ceil ((double) span * stepRatio);
    int next = inward ? juce::jmax (floorSpan, (int) std::floor ((double) span / stepRatio))
                      : (int) juce::jmin ((juce::int64) total, widened);

    // The last step out lands on the whole wave instead of a sliver short of it.
    if (! inward && (double) next * 1.15 >= (double) total)
        next = total;

    if (next >= total)
    {
        waveform.setView (0, total);
        const int row = activeRow();

        if ((waveSampler || wavePad >= 0) && waveAltAudio != nullptr)
            waveform.setPeaks (peaksFor (*waveAltAudio, 480));
        else if (row >= 0 && row < (int) clips.size() && clips[(size_t) row].audio != nullptr)
            waveform.setPeaks (clips[(size_t) row].overviewPeaks);

        setStatus ("The whole wave is visible.");
        return;
    }

    sample = juce::jlimit (0, total - 1, sample);
    const double anchor = span > 0 ? (double) (sample - start) / (double) span : 0.5;
    int origin = (int) std::llround ((double) sample - anchor * (double) next);
    origin = juce::jlimit (0, total - next, origin);
    waveform.setView (origin, next);
    refreshVisiblePeaks();
    setStatus (inward ? "Zoomed in." : "Zoomed out.");
}

void MainComponent::panWaveform (int sampleDelta)
{
    const int total = waveform.sampleCount();
    const int span = waveform.shownSpan();

    if (total <= 1 || span >= total)
        return;

    const auto origin64 = (juce::int64) waveform.shownStart() + (juce::int64) sampleDelta;
    const int origin = (int) juce::jlimit ((juce::int64) 0, (juce::int64) (total - span), origin64);

    if (origin == waveform.shownStart())
        return;

    waveform.setView (origin, span);
    refreshVisiblePeaks();
}

void MainComponent::refreshVisiblePeaks()
{
    if (! waveform.isZoomed())
        return;

    const int row = activeRow();
    const juce::AudioBuffer<float>* shown = nullptr;

    if ((waveSampler || wavePad >= 0) && waveAltAudio != nullptr)
        shown = waveAltAudio.get();
    else if (row >= 0 && row < (int) clips.size() && clips[(size_t) row].audio != nullptr)
        shown = clips[(size_t) row].audio.get();

    if (shown == nullptr)
        return;

    const int start = waveform.shownStart();
    const int span = waveform.shownSpan();
    const int width = juce::jmax (1, waveform.getWidth() - 16);
    int bars = juce::jmax (1, width / 4);
    bars = juce::jmin (bars, juce::jmax (1, span));
    bars = juce::jlimit (1, 960, bars);
    waveform.setPeaks (peaksForRange (*shown, start, start + span, bars));
}

void MainComponent::showTrimFields()
{
    if (updatingTrim)
        return;

    const int row = activeRow();
    const bool ready = row >= 0 && row < (int) clips.size()
                    && clips[(size_t) row].audio != nullptr
                    && clips[(size_t) row].sampleRate > 0.0
                    && clips[(size_t) row].audio->getNumSamples() > 0;
    const auto id = ready ? clips[(size_t) row].id : juce::String();
    const bool switched = id != trimClipId;

    updatingTrim = true;

    if (! ready)
    {
        if (switched || ! startBox.hasKeyboardFocus (true))
            startBox.setText ({}, juce::dontSendNotification);

        if (switched || ! endBox.hasKeyboardFocus (true))
            endBox.setText ({}, juce::dontSendNotification);
    }
    else
    {
        const auto& clip = clips[(size_t) row];
        const auto textFor = [&] (int sample)
        {
            return juce::String ((double) sample / clip.sampleRate, 2);
        };

        if (switched || ! startBox.hasKeyboardFocus (true))
            startBox.setText (textFor (keptStart (clip)), juce::dontSendNotification);

        if (switched || ! endBox.hasKeyboardFocus (true))
            endBox.setText (textFor (keptEnd (clip)), juce::dontSendNotification);
    }

    updatingTrim = false;
    trimClipId = id;
    startBox.setEnabled (ready);
    endBox.setEnabled (ready);
}

void MainComponent::applyTrimEdge (bool startEdge)
{
    if (updatingTrim)
        return;

    int row = trimClipId.isNotEmpty() ? indexOf (trimClipId) : -1;

    if (row < 0)
        row = activeRow();

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].audio == nullptr
        || clips[(size_t) row].sampleRate <= 0.0)
    {
        showTrimFields();
        return;
    }

    auto& clip = clips[(size_t) row];
    auto& box = startEdge ? startBox : endBox;
    double seconds = 0.0;

    if (! parseClipSeconds (box.getText(), seconds))
    {
        showTrimFields();
        setStatus ("Type a time, such as 1.25 or 1:30.");
        return;
    }

    const int total = clip.audio->getNumSamples();
    const int sample = juce::jlimit (0, total, (int) std::llround (seconds * clip.sampleRate));
    int start = keptStart (clip);
    int end = keptEnd (clip);

    if (startEdge)
        start = sample;
    else
        end = sample;

    if (end <= start)
    {
        showTrimFields();
        setStatus ("The end stays after the start.");
        return;
    }

    const int previousStart = keptStart (clip);
    const int previousEnd = keptEnd (clip);
    applyCrop (start, end);

    const auto textFor = [&] (int at)
    {
        return juce::String ((double) at / clip.sampleRate, 2);
    };

    updatingTrim = true;
    startBox.setText (textFor (keptStart (clip)), juce::dontSendNotification);
    endBox.setText (textFor (keptEnd (clip)), juce::dontSendNotification);
    updatingTrim = false;

    if (keptStart (clip) == previousStart && keptEnd (clip) == previousEnd)
    {
        commitClipHistory (clip);
        return;
    }

    measureBpm (clip);
    table.repaint();
    storeClipList();
    commitClipHistory (clip);
    setStatus (cropCaption (clip));
    refreshTuner();
    refreshSpectrum();

    if (playingRow == row && transport.isPlaying())
        previewRow (row);
}

void MainComponent::loadWaveKeys()
{
    for (int action = 0; action < hotkeyCount; ++action)
        hotkeys[action] = hotkeyDefault (action);

    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    WaveBinding none;
    none.button = 0;
    const auto zoomIn = WaveBinding::parse ("command+wheelup", none);
    const auto zoomOut = WaveBinding::parse ("command+wheeldown", none);
    const auto pan = WaveBinding::parse ("middle", none);

    if (object->hasProperty ("waveZoomIn"))
        waveZoomInKey = WaveBinding::parse (object->getProperty ("waveZoomIn").toString(), zoomIn).stored();

    if (object->hasProperty ("waveZoomOut"))
        waveZoomOutKey = WaveBinding::parse (object->getProperty ("waveZoomOut").toString(), zoomOut).stored();

    // The saved click zoom is the old default. Wheel replaces that pair.
    if (waveZoomInKey == "command+left")
        waveZoomInKey = "command+wheelup";

    if (waveZoomOutKey == "command+right")
        waveZoomOutKey = "command+wheeldown";

    if (object->hasProperty ("wavePan"))
        wavePanKey = WaveBinding::parse (object->getProperty ("wavePan").toString(), pan).stored();

    EditBinding undoFallback;
    undoFallback.command = true;
    undoFallback.token = "z";
    EditBinding redoFallback;
    redoFallback.command = true;
    redoFallback.shift = true;
    redoFallback.token = "z";

    if (object->hasProperty ("editUndo"))
        hotkeys[hkUndo] = EditBinding::parse (object->getProperty ("editUndo").toString(), undoFallback).stored();

    if (object->hasProperty ("editRedo"))
        hotkeys[hkRedo] = EditBinding::parse (object->getProperty ("editRedo").toString(), redoFallback).stored();

    // 0.0.0.111 stored Undo as Ctrl+Shift+Z and Redo as Ctrl+Y.
    // A custom binding that is not that pair is left as it was.
    if (hotkeys[hkUndo] == "command+shift+z" && hotkeys[hkRedo] == "command+y")
    {
        hotkeys[hkUndo] = "command+z";
        hotkeys[hkRedo] = "command+shift+z";
    }

    // Older builds stored Redo as Ctrl+R. Rename owns that key.
    if (hotkeys[hkRedo] == "command+r")
        hotkeys[hkRedo] = "command+shift+z";

    if (hotkeys[hkUndo] == "command+r" || hotkeys[hkUndo] == hotkeys[hkRedo] || hotkeys[hkRedo] == "command+r")
    {
        hotkeys[hkUndo] = "command+z";
        hotkeys[hkRedo] = "command+shift+z";
    }

    if (object->hasProperty ("tapTempo"))
    {
        const auto text = object->getProperty ("tapTempo").toString().trim();
        hotkeys[hkTap] = text.isEmpty() ? juce::String() : EditBinding::parse (text, {}).stored();
    }

    if (hotkeys[hkTap] == hotkeys[hkUndo] || hotkeys[hkTap] == hotkeys[hkRedo] || hotkeys[hkTap] == "command+r")
        hotkeys[hkTap].clear();

    // Every shortcut, as changed in Options > Hotkeys. One the table leaves out keeps its default.
    if (const auto* saved = object->getProperty ("hotkeys").getDynamicObject())
    {
        for (int action = 0; action < hotkeyCount; ++action)
        {
            const juce::Identifier id (hotkeyIds[action]);

            if (! saved->hasProperty (id))
                continue;

            const auto text = saved->getProperty (id).toString().trim();
            hotkeys[action] = text.isEmpty() ? juce::String() : EditBinding::parse (text, {}).stored();
        }
    }

    storeWaveKeys();
    pushEditKeys();
}

void MainComponent::storeWaveKeys()
{
    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    juce::DynamicObject::Ptr table = new juce::DynamicObject();

    for (int action = 0; action < hotkeyCount; ++action)
        table->setProperty (hotkeyIds[action], hotkeys[action]);

    const juce::var packed (table.get());

    if (object->getProperty ("waveZoomIn").toString() == waveZoomInKey
        && object->getProperty ("waveZoomOut").toString() == waveZoomOutKey
        && object->getProperty ("wavePan").toString() == wavePanKey
        && object->getProperty ("editUndo").toString() == hotkeys[hkUndo]
        && object->getProperty ("editRedo").toString() == hotkeys[hkRedo]
        && object->getProperty ("tapTempo").toString() == hotkeys[hkTap]
        && juce::JSON::toString (object->getProperty ("hotkeys"), true) == juce::JSON::toString (packed, true))
        return;

    object->setProperty ("hotkeys", packed);

    object->setProperty ("waveZoomIn", waveZoomInKey);
    object->setProperty ("waveZoomOut", waveZoomOutKey);
    object->setProperty ("wavePan", wavePanKey);
    object->setProperty ("editUndo", hotkeys[hkUndo]);
    object->setProperty ("editRedo", hotkeys[hkRedo]);
    object->setProperty ("tapTempo", hotkeys[hkTap]);
    storeSession (session);
}

juce::String MainComponent::waveKeyLabel (const juce::String& stored) const
{
    WaveBinding none;
    none.button = 0;
    const auto binding = WaveBinding::parse (stored, none);
    return binding.button == 0 && binding.wheel == 0 ? stored : binding.label();
}

void MainComponent::assignWaveKey (int which, const juce::MouseEvent& event)
{
    storeWaveBinding (which, WaveBinding::fromEvent (event).stored());
}

void MainComponent::assignWaveWheel (int which, const juce::MouseEvent& event, float wheelUp)
{
    if (std::abs (wheelUp) < 0.2f)
        return;

    WaveBinding binding;
    binding.command = event.mods.isCommandDown();
    binding.shift = event.mods.isShiftDown();
    binding.alt = event.mods.isAltDown();
    binding.wheel = wheelUp > 0.0f ? 1 : 2;
    storeWaveBinding (which, binding.stored());
}

void MainComponent::storeWaveBinding (int which, const juce::String& stored)
{
    juce::String* slots[] = { &waveZoomInKey, &waveZoomOutKey, &wavePanKey };
    which = juce::jlimit (0, 2, which);

    for (int i = 0; i < 3; ++i)
    {
        if (i != which && *slots[i] == stored)
        {
            setStatus ("That control is already used. Pick another.");

            if (hotkeysPanel != nullptr)
                hotkeysPanel->refresh();

            return;
        }
    }

    *slots[which] = stored;
    storeWaveKeys();
    const char* names[] = { "Zoom in", "Zoom out", "Move the view" };
    setStatus (juce::String (names[which]) + " is " + waveKeyLabel (stored) + ".");

    if (hotkeysPanel != nullptr)
        hotkeysPanel->refresh();
}

void MainComponent::resetWaveKeys()
{
    waveZoomInKey = "command+wheelup";
    waveZoomOutKey = "command+wheeldown";
    wavePanKey = "middle";
    for (int action = 0; action < hotkeyCount; ++action)
        hotkeys[action] = hotkeyDefault (action);

    storeWaveKeys();
    pushEditKeys();
    setStatus ("Hotkeys are back to the defaults.");

    if (hotkeysPanel != nullptr)
        hotkeysPanel->refresh();
}

juce::String MainComponent::editKeyLabel (const juce::String& stored) const
{
    EditBinding none;
    const auto binding = EditBinding::parse (stored, none);
    return binding.token.isEmpty() ? stored : binding.label();
}

void MainComponent::assignHotkey (int action, const juce::KeyPress& key)
{
    if (action < 0 || action >= hotkeyCount)
        return;

    const auto binding = EditBinding::fromKey (key);

    if (binding.token.isEmpty())
    {
        setStatus ("That key cannot be used. Pick another.");

        if (hotkeysPanel != nullptr)
            hotkeysPanel->refresh();

        return;
    }

    setHotkey (action, binding.stored());
}

void MainComponent::setHotkey (int action, const juce::String& stored)
{
    if (action < 0 || action >= hotkeyCount)
        return;

    for (int other = 0; other < hotkeyCount && stored.isNotEmpty(); ++other)
    {
        if (other != action && hotkeys[other] == stored)
        {
            setStatus (editKeyLabel (stored) + " is already " + hotkeyName (other) + ". Pick another, or change that one first.");

            if (hotkeysPanel != nullptr)
                hotkeysPanel->refresh();

            return;
        }
    }

    hotkeys[action] = stored;
    storeWaveKeys();
    pushEditKeys();
    setStatus (juce::String (hotkeyName (action)) + (stored.isEmpty() ? " has no key now." : " is " + editKeyLabel (stored) + "."));

    if (hotkeysPanel != nullptr)
        hotkeysPanel->refresh();
}

const char* MainComponent::hotkeyName (int action)
{
    return juce::isPositiveAndBelow (action, (int) hotkeyCount) ? hotkeyNames[action] : "";
}

const char* MainComponent::hotkeyGroup (int action)
{
    return juce::isPositiveAndBelow (action, (int) hotkeyCount) ? hotkeyGroups[action] : "";
}

juce::String MainComponent::hotkeyDefault (int action)
{
    return juce::isPositiveAndBelow (action, (int) hotkeyCount) ? juce::String (hotkeyDefaults[action]) : juce::String();
}

juce::String MainComponent::hotkeyLabel (int action) const
{
    if (! juce::isPositiveAndBelow (action, (int) hotkeyCount) || hotkeys[action].isEmpty())
        return "None";

    return editKeyLabel (hotkeys[action]);
}

bool MainComponent::hotkeyMatches (int action, const juce::KeyPress& key) const
{
    return juce::isPositiveAndBelow (action, (int) hotkeyCount) && hotkeys[action].isNotEmpty()
        && editKeyMatches (hotkeys[action], key);
}

bool MainComponent::hotkeyWhileTyping (int action) const
{
    if (! juce::isPositiveAndBelow (action, (int) hotkeyCount))
        return false;

    const auto binding = EditBinding::parse (hotkeys[action], {});
    const bool functionKey = binding.token.length() >= 2 && binding.token[0] == 'f'
                          && binding.token.substring (1).containsOnly ("0123456789");
    return binding.command || binding.alt || functionKey;
}

bool MainComponent::hotkeyHeld (int action) const
{
    if (! juce::isPositiveAndBelow (action, (int) hotkeyCount))
        return false;

    const auto token = EditBinding::parse (hotkeys[action], {}).token;

    if (token.isEmpty())
        return false;

    if (token.length() == 1)
        return juce::KeyPress::isKeyCurrentlyDown ((int) juce::CharacterFunctions::toUpperCase (token[0]))
            || juce::KeyPress::isKeyCurrentlyDown ((int) token[0]);

    const std::pair<const char*, int> named[] = {
        { "space", juce::KeyPress::spaceKey }, { "tab", juce::KeyPress::tabKey }, { "delete", juce::KeyPress::deleteKey },
        { "backspace", juce::KeyPress::backspaceKey }, { "left", juce::KeyPress::leftKey }, { "right", juce::KeyPress::rightKey },
        { "up", juce::KeyPress::upKey }, { "down", juce::KeyPress::downKey }, { "enter", juce::KeyPress::returnKey },
        { "home", juce::KeyPress::homeKey }, { "end", juce::KeyPress::endKey }, { "pageup", juce::KeyPress::pageUpKey },
        { "pagedown", juce::KeyPress::pageDownKey } };

    for (const auto& [name, code] : named)
        if (token == name)
            return juce::KeyPress::isKeyCurrentlyDown (code);

    if (token[0] == 'f')
        return juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::F1Key + token.substring (1).getIntValue() - 1);

    return false;
}

bool MainComponent::editKeyMatches (const juce::String& stored, const juce::KeyPress& key) const
{
    EditBinding none;
    return EditBinding::parse (stored, none).matches (key);
}

void MainComponent::pushEditKeys()
{
    if (browser == nullptr)
        return;

    // The shortcuts that work while the page has the keyboard: the page script forwards them.
    juce::DynamicObject::Ptr keys = new juce::DynamicObject();
    keys->setProperty ("undo", hotkeys[hkUndo]);
    keys->setProperty ("redo", hotkeys[hkRedo]);
    keys->setProperty ("rename", hotkeys[hkRename]);
    keys->setProperty ("find", hotkeys[hkFind]);
    keys->setProperty ("screenshot", hotkeys[hkScreenshot]);
    browser->evaluateJavascript ("window.__nokkKeys=" + juce::JSON::toString (juce::var (keys.get()), true) + ";");
}

bool MainComponent::waveKeyMatches (const juce::String& stored, const juce::MouseEvent& event) const
{
    WaveBinding none;
    none.button = 0;
    return WaveBinding::parse (stored, none).matches (event);
}

int MainComponent::wheelGesture (const juce::ModifierKeys& mods, float wheelUp) const
{
    WaveBinding none;
    none.button = 0;

    if (WaveBinding::parse (waveZoomInKey, none).matchesWheel (mods, wheelUp))
        return 1;

    if (WaveBinding::parse (waveZoomOutKey, none).matchesWheel (mods, wheelUp))
        return 2;

    return 0;
}

bool MainComponent::waveZoomHeld() const
{
    const auto mods = juce::ModifierKeys::getCurrentModifiers();
    WaveBinding none;
    none.button = 0;
    return WaveBinding::parse (waveZoomInKey, none).modifiersHeld (mods)
        || WaveBinding::parse (waveZoomOutKey, none).modifiersHeld (mods);
}
