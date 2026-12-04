#pragma once

#include "PitchFx.h"
#include "Accents.h"
#include "ToolUi.h"
#include <JuceHeader.h>

// Auto-Tune: the second page of the Tuner. It listens to the microphone and
// sings it back tuned to the key and scale.
class AutoTunePanel : public juce::Component,
                      private juce::Timer
{
public:
    std::function<void (const AutoTuneSettings&)> onChange;
    std::function<float()> readHeard;   // MIDI note with cents, or -1
    std::function<float()> readTuned;
    std::function<juce::String()> readMic; // the input it listens to

    // Devices off: turns Auto-Tune off as its own Off button would.
    void switchOff() { if (powerButton.getToggleState()) powerButton.triggerClick(); }

    AutoTunePanel()
    {
        setOpaque (true);
        styleToolUiButton (powerButton);
        powerButton.setButtonText ("Off");
        powerButton.setTooltip ("Turn Auto-Tune on. It opens the microphone you picked as the input and plays the tuned voice. Use headphones. Record prints the tuned voice.");
        powerButton.onClick = [this] { settings.on = powerButton.getToggleState(); emit(); };
        addAndMakeVisible (powerButton);

        styleToolUiCombo (keyBox);

        for (int key = 0; key < 12; ++key)
            keyBox.addItem (midiKeyName (key), key + 1);

        keyBox.setTooltip ("The key to tune to.");
        keyBox.onChange = [this] { if (! quiet) { settings.key = keyBox.getSelectedId() - 1; emit(); } };
        addAndMakeVisible (keyBox);

        styleToolUiCombo (scaleBox);

        for (int index = 0; index < midiScaleCount - 1; ++index)
            scaleBox.addItem (midiScale (index).name, index + 1);

        scaleBox.setTooltip ("The scale. Chromatic tunes to every note. A scale only allows its own notes, for the classic hard tune.");
        scaleBox.onChange = [this] { if (! quiet) { settings.scale = scaleBox.getSelectedId() - 1; emit(); } };
        addAndMakeVisible (scaleBox);

        styleToolUiButton (followButton);
        followButton.setButtonText ("Use MIDI Scale");
        followButton.setTooltip ("Tune to the key and scale set in MIDI > Scale, including a custom one.");
        followButton.onClick = [this] { settings.followMidi = followButton.getToggleState(); emit(); };
        addAndMakeVisible (followButton);

        const auto percent = [] (float shown) { return juce::String (juce::roundToInt (shown * 100.0f)) + "%"; };
        setupKnob (speedKnob, "Speed", "Retune speed. Left is the instant robot snap, right is slow and natural.", 0.0f, 1.0f, 0.1f,
                   [] (float shown) { return shown <= 0.005f ? juce::String ("Robot") : juce::String (juce::roundToInt (2.0f + shown * 300.0f)) + " ms"; });
        setupKnob (amountKnob, "Amount", "How much of the tuned voice you hear against the dry voice.", 0.0f, 1.0f, 1.0f, percent);
        setupKnob (humanKnob, "Humanize", "Lets long held notes keep some of their own movement.", 0.0f, 1.0f, 0.2f, percent);
        setupKnob (transposeKnob, "Pitch", "Moves the tuned voice up or down in semitones.", -12.0f, 12.0f, 0.0f,
                   [] (float shown) { const int value = juce::roundToInt (shown); return value > 0 ? "+" + juce::String (value) : juce::String (value); }, 1.0f);
        setupKnob (inputKnob, "Input", "Mic level going in, in dB.", -12.0f, 24.0f, 0.0f,
                   [] (float shown) { return (shown >= 0.0f ? "+" : "") + juce::String (shown, 1) + " dB"; });

        styleToolUiLabel (micLabel, 12.0f);
        addAndMakeVisible (micLabel);
        refresh();
    }

    void setSettings (const AutoTuneSettings& next)
    {
        settings = next;
        refresh();
    }

    const AutoTuneSettings& getSettings() const { return settings; }

    void visibilityChanged() override
    {
        if (isVisible())
            startTimerHz (24);
        else
            stopTimer();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);

        if (meterArea.isEmpty())
            return;

        auto box = meterArea.toFloat();
        g.setColour (juce::Colour (0xff0c0c0c));
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (juce::Colour (0xff22282a));
        g.drawRoundedRectangle (box.reduced (0.5f), 6.0f, 1.0f);

        const auto name = [] (float note)
        {
            if (note < 0.0f)
                return juce::String ("-");

            const int whole = (int) std::lround (note);
            return juce::String (midiKeyName (whole)) + juce::String (whole / 12 - 1);
        };

        auto top = box.reduced (10.0f, 6.0f);
        auto heardArea = top.removeFromLeft (top.getWidth() * 0.5f);
        g.setFont (juce::FontOptions (11.0f));
        g.setColour (juce::Colour (0xff9197a1));
        g.drawText ("Heard", heardArea.removeFromTop (14.0f), juce::Justification::centredLeft);
        g.drawText ("Tuned to", top.removeFromTop (14.0f), juce::Justification::centredLeft);
        g.setFont (juce::FontOptions (24.0f));
        g.setColour (juce::Colour (0xffe7e9ea));
        g.drawText (name (heard), heardArea.removeFromTop (30.0f), juce::Justification::centredLeft);
        g.setColour (settings.on ? Accents::get (Accents::tuner) : juce::Colour (0xff6e7681));
        g.drawText (name (tuned), top.removeFromTop (30.0f), juce::Justification::centredLeft);

        // Cents off the tuned note, -50 to +50.
        auto line = box.reduced (12.0f, 0.0f).removeFromBottom (18.0f).withTrimmedBottom (6.0f);
        g.setColour (juce::Colour (0xff22282a));
        g.fillRoundedRectangle (line, 3.0f);
        g.setColour (juce::Colour (0xff6e7681));
        g.drawVerticalLine ((int) line.getCentreX(), line.getY() - 2.0f, line.getBottom() + 2.0f);

        if (heard >= 0.0f && tuned >= 0.0f)
        {
            const float cents = juce::jlimit (-50.0f, 50.0f, (heard - (tuned - (float) settings.transpose)) * 100.0f);
            const float x = line.getCentreX() + line.getWidth() * 0.5f * cents / 50.0f;
            g.setColour (std::abs (cents) < 10.0f ? juce::Colour (0xff3ddc6a) : juce::Colour (0xffe6c14a));
            g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ x, line.getCentreY() }));
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8, 4);
        auto row = area.removeFromTop (26);
        powerButton.setBounds (row.removeFromLeft (48));
        row.removeFromLeft (8);
        keyBox.setBounds (row.removeFromLeft (64));
        row.removeFromLeft (6);
        scaleBox.setBounds (row.removeFromLeft (150));
        row.removeFromLeft (6);
        // Wide enough for its whole name.
        const int followW = juce::GlyphArrangement::getStringWidthInt (followButton.getLookAndFeel().getTextButtonFont (followButton, 26),
                                                                       followButton.getButtonText()) + 24;
        followButton.setBounds (row.removeFromLeft (juce::jmin (juce::jmax (110, followW), row.getWidth())));
        row.removeFromLeft (10);
        micLabel.setBounds (row);
        area.removeFromTop (6);
        meterArea = area.removeFromLeft (juce::jmin (210, area.getWidth() / 3));
        area.removeFromLeft (10);
        ToolKnob* knobs[] = { &speedKnob, &amountKnob, &humanKnob, &transposeKnob, &inputKnob };
        const int slotW = area.getWidth() / 5;

        for (int index = 0; index < 5; ++index)
            knobs[index]->setBounds (area.getX() + index * slotW, area.getY(), slotW, area.getHeight());
    }

private:
    void setupKnob (ToolKnob& knob, const juce::String& name, const juce::String& tip, float low, float high, float reset,
                    std::function<juce::String (float)> text, float step = 0.0f)
    {
        knob.setNameText (name);
        knob.setTooltip (tip);
        knob.setRange (low, high, reset, step);
        knob.setValue (reset, false);
        knob.format = std::move (text);
        knob.onChange = [this] (float) { if (! quiet) fromKnobs(); };
        addAndMakeVisible (knob);
    }

    void fromKnobs()
    {
        settings.speed = speedKnob.getValue();
        settings.amount = amountKnob.getValue();
        settings.humanize = humanKnob.getValue();
        settings.transpose = juce::roundToInt (transposeKnob.getValue());
        settings.inputDb = inputKnob.getValue();
        emit();
    }

    void emit()
    {
        refresh();

        if (onChange)
            onChange (settings);
    }

    void refresh()
    {
        quiet = true;
        powerButton.setToggleState (settings.on, juce::dontSendNotification);
        powerButton.setButtonText (settings.on ? "On" : "Off");
        keyBox.setSelectedId (settings.key + 1, juce::dontSendNotification);
        scaleBox.setSelectedId (juce::jmin (settings.scale, midiScaleCount - 2) + 1, juce::dontSendNotification);
        followButton.setToggleState (settings.followMidi, juce::dontSendNotification);
        keyBox.setEnabled (! settings.followMidi);
        scaleBox.setEnabled (! settings.followMidi);
        speedKnob.setValue (settings.speed, false);
        amountKnob.setValue (settings.amount, false);
        humanKnob.setValue (settings.humanize, false);
        transposeKnob.setValue ((float) settings.transpose, false);
        inputKnob.setValue (settings.inputDb, false);
        quiet = false;
    }

    void timerCallback() override
    {
        const float nextHeard = readHeard ? readHeard() : -1.0f;
        const float nextTuned = readTuned ? readTuned() : -1.0f;
        const auto mic = readMic ? readMic() : juce::String();

        if (micLabel.getText() != mic)
            micLabel.setText (mic, juce::dontSendNotification);

        if (std::abs (nextHeard - heard) > 0.01f || std::abs (nextTuned - tuned) > 0.01f)
        {
            heard = nextHeard;
            tuned = nextTuned;
            repaint (meterArea);
        }
    }

    AutoTuneSettings settings;
    juce::TextButton powerButton;
    juce::ComboBox keyBox, scaleBox;
    juce::TextButton followButton;
    ToolKnob speedKnob, amountKnob, humanKnob, transposeKnob, inputKnob;
    juce::Label micLabel;
    juce::Rectangle<int> meterArea;
    float heard = -1.0f;
    float tuned = -1.0f;
    bool quiet = false;
};

// The Harmonizer matrix. Each circle is one harmony voice: across is where it
// sits left to right, up and down is how far above or below the sound it is.
// The circle's size is its level: scroll over it to change it.
class HarmonyMatrix : public juce::Component,
                      public juce::SettableTooltipClient
{
public:
    std::function<void()> onBegin;
    std::function<void()> onChange;
    std::function<void()> onEnd;

    void setSettings (const HarmonySettings& next)
    {
        shown = next;
        repaint();
    }

    const HarmonySettings& getSettings() const { return shown; }

    static juce::Colour voiceColour (int voice)
    {
        // The first voice takes the Tuner colour from Options > Colors.
        static const juce::uint32 colours[] = { Accents::purple, 0xff4aa3ff, 0xff3ddc6a, 0xffe6c14a };
        const int index = juce::jlimit (0, harmonyVoiceCount - 1, voice);
        return index == 0 ? Accents::get (Accents::tuner) : juce::Colour (colours[index]);
    }

    void paint (juce::Graphics& g) override
    {
        auto area = plot();
        g.setColour (juce::Colour (0xff0c0c0c));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 6.0f);
        g.setFont (juce::FontOptions (10.0f));

        for (int semi = -12; semi <= 12; ++semi)
        {
            const float y = yFor ((float) semi);
            const bool major = semi % 12 == 0;
            g.setColour (major ? juce::Colour (0xff3a4046) : (semi % 2 == 0 ? juce::Colour (0xff16181a) : juce::Colour (0xff111315)));
            g.drawHorizontalLine ((int) y, area.getX(), area.getRight());

            if (semi % 3 == 0)
            {
                g.setColour (juce::Colour (0xff6e7681));
                const auto label = (semi > 0 ? "+" : "") + juce::String (semi);
                g.drawText (label, juce::Rectangle<float> (2.0f, y - 6.0f, area.getX() - 4.0f, 12.0f), juce::Justification::centredRight);
            }
        }

        g.setColour (juce::Colour (0xff22282a));
        g.drawVerticalLine ((int) area.getCentreX(), area.getY(), area.getBottom());
        g.setColour (juce::Colour (0xff6e7681));
        g.drawText ("L", juce::Rectangle<float> (area.getX(), area.getBottom() + 1.0f, 12.0f, 12.0f), juce::Justification::centredLeft);
        g.drawText ("R", juce::Rectangle<float> (area.getRight() - 12.0f, area.getBottom() + 1.0f, 12.0f, 12.0f), juce::Justification::centredRight);

        for (int voice = 0; voice < harmonyVoiceCount; ++voice)
        {
            const auto& item = shown.voice[voice];
            const auto centre = centreOf (voice);
            const float radius = 7.0f + item.level * 11.0f;
            auto colour = voiceColour (voice);

            if (! item.on)
                colour = colour.withSaturation (0.15f).withAlpha (0.5f);

            g.setColour (colour.withAlpha (item.on ? 0.25f : 0.1f));
            g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre));
            g.setColour (colour);
            g.drawEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre), voice == dragging ? 2.2f : 1.4f);
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (juce::String (voice + 1), juce::Rectangle<float> (16.0f, 14.0f).withCentre (centre), juce::Justification::centred);
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        dragging = voiceAt (event.position);

        if (dragging < 0)
            return;

        if (event.mods.isPopupMenu())
        {
            if (onBegin) onBegin();
            shown.voice[dragging].on = ! shown.voice[dragging].on;
            dragging = -1;
            repaint();
            if (onChange) onChange();
            if (onEnd) onEnd();
            return;
        }

        if (onBegin)
            onBegin();

        if (! shown.voice[dragging].on)
        {
            shown.voice[dragging].on = true;

            if (onChange)
                onChange();
        }

        repaint();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (dragging < 0)
            return;

        auto area = plot();
        auto& item = shown.voice[dragging];
        item.pan = juce::jlimit (-1.0f, 1.0f, (event.position.x - area.getCentreX()) / (area.getWidth() * 0.5f));
        const float semis = 12.0f - (event.position.y - area.getY()) / juce::jmax (1.0f, area.getHeight()) * 24.0f;
        item.semis = (float) juce::jlimit (-12, 12, juce::roundToInt (semis));
        repaint();

        if (onChange)
            onChange();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging >= 0 && onEnd)
            onEnd();

        dragging = -1;
        repaint();
    }

    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        const int voice = voiceAt (event.position);

        if (voice < 0)
            return;

        if (onBegin) onBegin();
        auto& item = shown.voice[voice];
        item.level = juce::jlimit (0.05f, 1.0f, item.level + wheel.deltaY * 0.25f);
        repaint();
        if (onChange) onChange();
        if (onEnd) onEnd();
    }

private:
    juce::Rectangle<float> plot() const
    {
        return getLocalBounds().toFloat().reduced (8.0f).withTrimmedLeft (28.0f).withTrimmedBottom (10.0f);
    }

    float yFor (float semis) const
    {
        auto area = plot();
        return area.getY() + (12.0f - semis) / 24.0f * area.getHeight();
    }

    juce::Point<float> centreOf (int voice) const
    {
        auto area = plot();
        const auto& item = shown.voice[voice];
        return { area.getCentreX() + item.pan * area.getWidth() * 0.5f, yFor (item.semis) };
    }

    int voiceAt (juce::Point<float> at) const
    {
        int best = -1;
        float bestDistance = 1.0e9f;

        for (int voice = 0; voice < harmonyVoiceCount; ++voice)
        {
            const float distance = centreOf (voice).getDistanceFrom (at);
            const float radius = 9.0f + shown.voice[voice].level * 11.0f;

            if (distance <= radius && distance < bestDistance)
            {
                best = voice;
                bestDistance = distance;
            }
        }

        return best;
    }

    HarmonySettings shown;
    int dragging = -1;
};

// The Harmonizer page of FX: power, in-key, mix, the voice switches, and the matrix.
class HarmonyEditor : public juce::Component
{
public:
    std::function<void()> onBegin;
    std::function<void()> onChange;
    std::function<void()> onEnd;

    HarmonyEditor()
    {
        styleToolUiButton (powerButton);
        powerButton.setTooltip ("Turn the Harmonizer on or off.");
        powerButton.onClick = [this]
        {
            if (onBegin) onBegin();
            settings.on = powerButton.getToggleState();
            emit (true);
        };
        addAndMakeVisible (powerButton);

        styleToolUiButton (keyButton);
        keyButton.setButtonText ("In key");
        keyButton.setTooltip ("Follow MIDI > Scale. The rows become steps of that scale, so every harmony stays in key.");
        keyButton.onClick = [this]
        {
            if (onBegin) onBegin();
            settings.inKey = keyButton.getToggleState();
            emit (true);
        };
        addAndMakeVisible (keyButton);

        for (int voice = 0; voice < harmonyVoiceCount; ++voice)
        {
            auto& button = voiceButtons[voice];
            button.setButtonText (juce::String (voice + 1));
            styleToolUiButton (button);
            button.setColour (juce::TextButton::textColourOnId, HarmonyMatrix::voiceColour (voice));
            button.setTooltip ("Turn harmony voice " + juce::String (voice + 1) + " on or off. Right-click its circle does the same.");
            button.onClick = [this, voice]
            {
                if (onBegin) onBegin();
                settings.voice[voice].on = voiceButtons[voice].getToggleState();
                emit (true);
            };
            addAndMakeVisible (button);
        }

        mixKnob.setNameText ("Dry/Wet");
        mixKnob.setTooltip ("How loud the harmony voices are next to the original.");
        mixKnob.setRange (0.0f, 1.0f, 0.6f);
        mixKnob.format = [] (float shown) { return juce::String (juce::roundToInt (shown * 100.0f)) + "%"; };
        mixKnob.onBegin = [this] { if (onBegin) onBegin(); };
        mixKnob.onChange = [this] (float shown) { if (! quiet) { settings.mix = shown; emit (false); } };
        mixKnob.onCommit = [this] { if (onEnd) onEnd(); };
        addAndMakeVisible (mixKnob);

        const auto extra = [this] (ToolKnob& knob, const juce::String& name, const juce::String& tip, float reset,
                                   std::function<juce::String (float)> text, std::function<void (float)> apply)
        {
            knob.setNameText (name);
            knob.setTooltip (tip);
            knob.setRange (0.0f, 1.0f, reset);
            knob.format = std::move (text);
            knob.onBegin = [this] { if (onBegin) onBegin(); };
            knob.onChange = [this, apply] (float shown) { if (! quiet) { apply (shown); emit (false); } };
            knob.onCommit = [this] { if (onEnd) onEnd(); };
            addAndMakeVisible (knob);
        };
        extra (toneKnob, "Tone", "Softens the harmony voices with a low-pass, which also smooths their grain. 100% leaves them open.", 1.0f,
               [] (float shown) { return shown >= 0.995f ? juce::String ("Open")
                                                         : juce::String (1.5 * std::pow (13.3, (double) shown), 1) + " kHz"; },
               [this] (float shown) { settings.tone = shown; });
        extra (detuneKnob, "Detune", "Spreads the voices a few cents apart, for a fuller, more natural blend. 0 keeps them exact.", 0.0f,
               [] (float shown) { return juce::String (juce::roundToInt (shown * 25.0f)) + " ct"; },
               [this] (float shown) { settings.detune = shown; });
        extra (glideKnob, "Glide", "How long a voice takes to slide to a new interval, as the note or the key changes.", 0.083f,
               [] (float shown) { return juce::String (juce::roundToInt (5.0f + shown * 300.0f)) + " ms"; },
               [this] (float shown) { settings.glide = shown; });

        matrix.setTooltip ("Drag a circle: across places it left or right, up and down sets the harmony interval. Scroll over a circle to change its level. Right-click turns it on or off.");
        matrix.onBegin = [this] { if (onBegin) onBegin(); };
        matrix.onChange = [this]
        {
            settings = withPower (matrix.getSettings());
            emit (false);
        };
        matrix.onEnd = [this] { if (onEnd) onEnd(); };
        addAndMakeVisible (matrix);
        refresh();
    }

    void setSettings (const HarmonySettings& next, bool enabled)
    {
        settings = next;
        setEnabled (enabled);
        refresh();
    }

    const HarmonySettings& getSettings() const { return settings; }

    void resized() override
    {
        auto area = getLocalBounds();
        auto side = area.removeFromLeft (120);
        auto row = side.removeFromTop (26);
        powerButton.setBounds (row.removeFromLeft (44));
        row.removeFromLeft (6);
        keyButton.setBounds (row);
        side.removeFromTop (6);
        auto voices = side.removeFromTop (24);
        const int cell = voices.getWidth() / harmonyVoiceCount;

        for (int voice = 0; voice < harmonyVoiceCount; ++voice)
            voiceButtons[voice].setBounds (voices.getX() + voice * cell, voices.getY(), cell - 3, voices.getHeight());

        // Dry/Wet, Tone, Detune, and Glide, two by two.
        side.removeFromTop (4);
        const int knobW = side.getWidth() / 2;
        const int knobH = side.getHeight() / 2;
        mixKnob.setBounds (side.getX(), side.getY(), knobW, knobH);
        toneKnob.setBounds (side.getX() + knobW, side.getY(), knobW, knobH);
        detuneKnob.setBounds (side.getX(), side.getY() + knobH, knobW, knobH);
        glideKnob.setBounds (side.getX() + knobW, side.getY() + knobH, knobW, knobH);
        area.removeFromLeft (8);
        matrix.setBounds (area);
    }

private:
    HarmonySettings withPower (HarmonySettings next) const
    {
        next.on = true;
        next.mix = settings.mix;
        next.inKey = settings.inKey;
        return next;
    }

    void emit (bool commit)
    {
        refresh();

        if (onChange)
            onChange();

        if (commit && onEnd)
            onEnd();
    }

    void refresh()
    {
        quiet = true;
        powerButton.setToggleState (settings.on, juce::dontSendNotification);
        powerButton.setButtonText (settings.on ? "On" : "Off");
        keyButton.setToggleState (settings.inKey, juce::dontSendNotification);

        for (int voice = 0; voice < harmonyVoiceCount; ++voice)
            voiceButtons[voice].setToggleState (settings.voice[voice].on, juce::dontSendNotification);

        mixKnob.setValue (settings.mix, false);
        toneKnob.setValue (settings.tone, false);
        detuneKnob.setValue (settings.detune, false);
        glideKnob.setValue (settings.glide, false);
        matrix.setSettings (settings);
        quiet = false;
    }

    HarmonySettings settings;
    juce::TextButton powerButton;
    juce::TextButton keyButton;
    juce::TextButton voiceButtons[harmonyVoiceCount];
    ToolKnob mixKnob, toneKnob, detuneKnob, glideKnob;
    HarmonyMatrix matrix;
    bool quiet = false;
};
