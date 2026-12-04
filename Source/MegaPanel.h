#pragma once

#include "MidiFx.h"
#include "Mega.h"
#include <JuceHeader.h>
#include <functional>
#include <memory>
#include <vector>

// Mega's front panel. Simple shows a few plain controls (wave, brightness, bite, pluck,
// a layer, and the envelope) that set the four operators for you. Advanced shows the
// operators themselves, laid out like a small modular. The four operators are modules on
// a grid, placed by the algorithm: an operator sits above or beside the one it feeds,
// cables show the wiring, and the ones that are heard run down to the output. Changing
// the algorithm moves the modules. Empty slots of the grid stay faintly drawn.
//
// Each module has its level, its envelope drawn, the envelope knobs, and its tuning.
// Envelope knobs read as times (higher is slower) and levels as loudness (higher is
// louder), rather than the chip's own rates and attenuations. Its "More" button holds
// velocity, key level, key speed and tremolo.
class MegaPanel : public juce::Component
{
public:
    std::function<void()> onBegin;
    std::function<void (const Mega::Settings&)> onChange;
    std::function<void()> onEnd;

    MegaPanel()
    {
        setOpaque (true);
        using S = Mega::Settings;
        using O = Mega::Operator;

        // Patch.
        for (auto* button : { &algoPrev, &algoNext })
        {
            styleButton (*button);
            button->setClickingTogglesState (false);
            addAndMakeVisible (*button);
        }

        algoPrev.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x80")));
        algoNext.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6")));
        algoPrev.setTooltip ("The algorithm before: how the four operators connect.");
        algoNext.setTooltip ("The next algorithm: how the four operators connect.");
        algoPrev.onClick = [this] { stepAlgorithm (-1); };
        algoNext.onClick = [this] { stepAlgorithm (1); };

        lfoKnob = &knob ("LFO speed", 0, 8, 0, [] (const S& s) { return s.lfo; }, [] (S& s, int v) { s.lfo = v; },
                         [] (int v) { return juce::String (Mega::lfoNames[juce::jlimit (0, 8, v)]); },
                         "The chip's LFO, shared by every note: off, or one of its eight speeds.");
        vibratoKnob = &knob ("Vibrato", 0, 7, 0, [] (const S& s) { return s.fms; }, [] (S& s, int v) { s.fms = v; },
                             nullptr, "How far the LFO moves the pitch.");
        tremoloKnob = &knob ("Tremolo", 0, 3, 0, [] (const S& s) { return s.ams; }, [] (S& s, int v) { s.ams = v; },
                             nullptr, "How far the LFO moves the level of operators with Tremolo on (in each module's More). "
                                      "On a heard operator it is a tremolo; on one that shapes the tone, a wah.");

        // Operator modules.
        for (int k = 0; k < 4; ++k)
        {
            auto& tile = tiles[(size_t) k];
            tile.knobs.push_back (&opKnob (k, "Attack", 0, 31, 31, &O::ar, true, "Attack time. 0 starts at once; each 2 steps doubles it. 31 never starts."));
            tile.knobs.push_back (&opKnob (k, "Decay", 0, 31, 0, &O::d1r, true, "Decay time from the peak down to the sustain level."));
            tile.knobs.push_back (&opKnob (k, "Sustain", 0, 15, 0, &O::sl, true, "Sustain level, where the decay stops. 15 holds full level; 0 falls to silence."));
            tile.knobs.push_back (&opKnob (k, "Decay 2", 0, 31, 0, &O::d2r, true, "Time to fade from the sustain level while the key is held. 31 holds it for good."));
            tile.knobs.push_back (&opKnob (k, "Release", 0, 15, 7, &O::rr, true, "Release time after the key is let go. 0 stops at once."));
            tile.knobs.push_back (&opKnob (k, "Ratio", 0, 15, 1, &O::mul, false, "Frequency to the note: one half, 1 the note, 2 an octave up, 3 an octave and a fifth, and so on. "
                                                                               "A modulator at 1 over a carrier at 1 gives a saw; 2 over 1 a square; 3 over 1 a pulse."));
            tile.knobs.push_back (&opKnob (k, "Detune", -3, 3, 0, &O::dt, false, "A few cents up or down. Operators detuned apart beat slowly, like a chorus."));

            // Operator 1 is the one that feeds back into itself.
            if (k == 0)
                tile.knobs.push_back (&knob ("Feedback", 0, 7, 0, [] (const S& s) { return s.feedback; }, [] (S& s, int v) { s.feedback = v; },
                                             nullptr, "Operator 1 fed back into itself: higher is brighter and more like a saw, then noise. "
                                                      "At 7 keep its Level at 103 or below (111 at 6, 119 at 5), or it squeals."));

            tile.level = std::make_unique<Slider>();
            tile.level->name = "Level";
            tile.level->steps = 128;
            tile.level->reset = 1.0f;
            tile.level->setTooltip ("Level. On a heard operator it is the loudness; on one that shapes the tone, how bright it makes "
                                    "the sound. Every 8 steps doubles it. Double-click resets it.");
            tile.level->get = [this, k] { return 1.0f - (float) settings.op[(size_t) k].tl / 127.0f; };
            tile.level->set = [this, k] (float v) { settings.op[(size_t) k].tl = 127 - juce::roundToInt (v * 127.0f); changed(); };
            tile.level->text = [] (float v) { return juce::String (juce::roundToInt (v * 127.0f)); };
            tile.level->begin = [this] { if (onBegin) onBegin(); };
            tile.level->end = [this] { if (onEnd) onEnd(); };
            addAndMakeVisible (*tile.level);

            tile.env = std::make_unique<EnvView> (*this, k);
            addAndMakeVisible (*tile.env);

            tile.more.setButtonText ("More");
            tile.more.setTooltip ("Velocity, key level, key speed and tremolo for this operator.");
            tile.more.onClick = [this, k] { showMore (k); };
            styleButton (tile.more);
            addAndMakeVisible (tile.more);
        }

        // Voices.
        voicesKnob = &knob ("Voices", 1, 12, 6, [] (const S& s) { return s.voices; }, [] (S& s, int v) { s.voices = v; },
                            nullptr, "Notes at once. One chip plays six; above six a second chip joins. 1 plays one note at a time.");
        glideKnob = &realKnob ("Glide", 0.0f, [] (const S& s) { return s.glide; }, [] (S& s, float v) { s.glide = v; },
                               [] (float v) { const float seconds = 2.0f * v * v; return v <= 0.0005f ? juce::String ("Off")
                                                    : seconds < 1.0f ? juce::String (juce::roundToInt (seconds * 1000.0f)) + " ms"
                                                                     : juce::String (seconds, 2) + " s"; },
                               "Glide: each note slides from the last one played.");
        octaveKnob = &knob ("Octave", -2, 2, 0, [] (const S& s) { return s.octave; }, [] (S& s, int v) { s.octave = v; },
                            [] (int v) { return (v > 0 ? "+" : "") + juce::String (v); }, "Moves every note by whole octaves.");
        velocityKnob = &realKnob ("Velocity", 0.5f, [] (const S& s) { return s.velocity; }, [] (S& s, float v) { s.velocity = v; },
                                  nullptr, "How strongly every operator's Velocity works. 50% plays them as set.");
        bendKnob = &realKnob ("Bend range", 0.17f, [] (const S& s) { return s.bend; }, [] (S& s, float v) { s.bend = v; },
                              [] (float v) { return juce::String (12.0f * v, 1) + " st"; }, "How far the pitch wheel bends, up to an octave each way.");
        wheelKnob = &realKnob ("Mod wheel", 0.3f, [] (const S& s) { return s.vibrato; }, [] (S& s, float v) { s.vibrato = v; },
                               nullptr, "How much vibrato the mod wheel adds at full.");
        levelKnob = &realKnob ("Level", 0.8f, [] (const S& s) { return s.level; }, [] (S& s, float v) { s.level = v; },
                               nullptr, "The synth's level before the volume dial.");

        tone = std::make_unique<Switch>();
        tone->name = "Tone";
        tone->options = { "Clean", "Warm", "Gritty" };
        tone->setTooltip ("Clean reads the chip at full resolution. Warm adds the gentle low-pass of the first consoles' output. "
                          "Gritty is the chip's own 9-bit output, with its hiss and crunch on quiet notes, as on the first consoles.");
        tone->get = [this] { return settings.tone; };
        tone->set = [this] (int v) { edit ([this, v] { settings.tone = v; }); };
        addAndMakeVisible (*tone);

        retrig.setButtonText ("Retrigger");
        retrig.setClickingTogglesState (true);
        retrig.setTooltip ("With one voice: on, every note starts its envelope again; off, overlapping notes slide on legato.");
        retrig.onClick = [this]
        {
            const bool on = retrig.getToggleState();
            edit ([this, on] { settings.retrig = on; });
        };
        styleButton (retrig);
        addAndMakeVisible (retrig);

        // Simple mode.
        for (int index = 0; index < 6; ++index)
        {
            auto& button = waveButtons[(size_t) index];
            button.setButtonText (Mega::waveNames[index]);
            styleButton (button);
            button.onClick = [this, index] { setMacro ([index] (S& s) { s.wave = index; }); };
            addChildComponent (button);
            simpleParts.push_back (&button);
        }

        waveButtons[0].setTooltip ("Saw: bright and full, like a classic synth lead or brass.");
        waveButtons[1].setTooltip ("Square: hollow and woody, like a clarinet or a chiptune lead.");
        waveButtons[2].setTooltip ("Pulse: thinner and nasal.");
        waveButtons[3].setTooltip ("Hollow: soft and airy, with the low end scooped out.");
        waveButtons[4].setTooltip ("Bell: ringing, not quite in tune with itself, like bells and electric pianos.");
        waveButtons[5].setTooltip ("Metal: clangy and harsh, for effects and percussion.");

        for (int index = 0; index < 5; ++index)
        {
            auto& button = layerButtons[(size_t) index];
            button.setButtonText (Mega::layerNames[index]);
            styleButton (button);
            button.onClick = [this, index] { setMacro ([index] (S& s) { s.layer = index; }); };
            addChildComponent (button);
            simpleParts.push_back (&button);
        }

        layerButtons[0].setTooltip ("One sound.");
        layerButtons[1].setTooltip ("A second copy, tuned slightly apart, for a thick chorused sound.");
        layerButtons[2].setTooltip ("A second copy an octave up.");
        layerButtons[3].setTooltip ("A second copy an octave down, for weight.");
        layerButtons[4].setTooltip ("A second copy an octave and a fifth up, like an organ's stops.");

        const auto macro = [this] (const juce::String& name, float reset, float S::* member, const juce::String& tip,
                                   std::function<juce::String (float)> text = nullptr) -> Knob&
        {
            auto& dial = realKnob (name, reset, [member] (const S& s) { return s.*member; },
                                   [member] (S& s, float v) { s.*member = v; Mega::applyMacros (s); }, std::move (text), tip);
            dial.setVisible (false);
            simpleParts.push_back (&dial);
            return dial;
        };

        brightKnob = &macro ("Brightness", 0.55f, &S::bright, "How bright the sound is: from a pure, soft tone to a bright, buzzy one.");
        biteKnob = &macro ("Bite", 0.3f, &S::bite, "Grit and edge. High settings turn into noise.");
        pluckKnob = &macro ("Pluck", 0.0f, &S::pluck, "How much the brightness falls away after each note starts, for plucked and struck sounds.");
        wobbleKnob = &macro ("Vibrato", 0.0f, &S::wobble, "A steady vibrato on every note.");
        attackKnob = &macro ("Attack", 0.0f, &S::attack, "How slowly each note fades in.");
        decayKnob = &macro ("Decay", 0.45f, &S::decay, "How long the note takes to fall to the sustain level.");
        sustainKnob = &macro ("Sustain", 0.8f, &S::sustain, "The level a held note stays at.");
        releaseKnob = &macro ("Release", 0.3f, &S::release, "How long a note rings after the key is let go.");

        simpleEnv = std::make_unique<EnvView> (*this, 1);
        simpleEnv->plain = true;
        simpleEnv->setInterceptsMouseClicks (false, false);
        addChildComponent (*simpleEnv);
        simpleParts.push_back (simpleEnv.get());

        // Everything Advanced shows.
        for (auto* part : { (juce::Component*) &algoPrev, (juce::Component*) &algoNext, (juce::Component*) lfoKnob,
                            (juce::Component*) vibratoKnob, (juce::Component*) tremoloKnob })
            advancedParts.push_back (part);

        for (auto& tile : tiles)
        {
            advancedParts.push_back (tile.level.get());
            advancedParts.push_back (tile.env.get());
            advancedParts.push_back (&tile.more);

            for (auto* dial : tile.knobs)
                advancedParts.push_back (dial);
        }

        modeButton.setTooltip ("Simple: a few plain controls. Advanced: the four operators, one by one.");
        modeButton.onClick = [this]
        {
            const bool toSimple = ! settings.simple;
            edit ([this, toSimple]
            {
                if (toSimple)
                    Mega::applyMacros (settings);
                else
                    settings.simple = false;
            });
            refreshControls();
            resized();
            repaint();
        };
        styleButton (modeButton);
        addAndMakeVisible (modeButton);

        refreshControls();
    }

    void setSettings (const Mega::Settings& next)
    {
        const bool moved = next.algorithm != settings.algorithm || next.simple != settings.simple;
        settings = next;
        refreshControls();

        if (moved)
            resized();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
        drawBox (g, voicesBox, "Voices");

        if (settings.simple)
        {
            drawBox (g, soundBox, "Sound");
            drawBox (g, layerBox, "Layer");
            drawBox (g, envBox, "Envelope");
            return;
        }

        drawBox (g, patchBox, "Patch");

        // Patch: the algorithm's number between its arrows, and what it suits.
        g.setColour (juce::Colour (0xffe7e9ea));
        g.setFont (juce::FontOptions (15.0f).withStyle ("Bold"));
        g.drawText ("Algorithm " + juce::String (settings.algorithm + 1), algoLabel, juce::Justification::centred, false);
        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText (algorithmUse (settings.algorithm), hintArea, juce::Justification::centredTop, 3, 1.0f);

        // The grid's empty slots.
        for (const auto& slot : emptySlots)
        {
            g.setColour (juce::Colour (0xff080909));
            g.fillRoundedRectangle (slot.toFloat(), 6.0f);
            g.setColour (juce::Colour (0xff15181a));
            g.drawRoundedRectangle (slot.toFloat().reduced (0.5f), 6.0f, 1.0f);
        }

        drawCables (g);

        for (int k = 0; k < 4; ++k)
        {
            const auto& tile = tiles[(size_t) k];

            if (tile.bounds.isEmpty())
                continue;

            const bool heard = Mega::isCarrier (settings.algorithm, k);
            auto box = tile.bounds.toFloat().reduced (0.5f);
            g.setColour (juce::Colour (0xff0c0c0c));
            g.fillRoundedRectangle (box, 6.0f);
            g.setColour (juce::Colour (heard ? 0xff4a5158 : 0xff2c3238));
            g.drawRoundedRectangle (box, 6.0f, heard ? 1.4f : 1.0f);
            auto title = tile.bounds.withHeight (titleH).reduced (8, 0);
            g.setColour (juce::Colour (0xffe7e9ea));
            g.setFont (juce::FontOptions (12.0f).withStyle ("Bold"));
            const juce::String name = "Operator " + juce::String (k + 1);
            g.drawText (name, title, juce::Justification::centredLeft, false);
            title.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (12.0f).withStyle ("Bold"), name) + 8);
            g.setColour (juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (heard ? "heard" : "shapes the tone", title.withTrimmedRight (tile.more.getWidth() + 4),
                        juce::Justification::centredLeft, true);
            g.setColour (juce::Colour (0xff22282a));
            g.fillRect (tile.bounds.getX() + 1, tile.bounds.getY() + titleH, tile.bounds.getWidth() - 2, 1);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (4, 2);
        constexpr int gap = 6;
        const int sideW = juce::jlimit (176, 204, area.getWidth() / 7);

        voicesBox = area.removeFromRight (juce::jmin (sideW, area.getWidth()));
        area.removeFromRight (gap);
        modeButton.setButtonText (settings.simple ? "Advanced" : "Simple");
        modeButton.setBounds (voicesBox.withHeight (titleH).reduced (4, 2).removeFromRight (72));

        for (auto* part : advancedParts)
            part->setVisible (! settings.simple);

        for (auto* part : simpleParts)
            part->setVisible (settings.simple);

        if (settings.simple)
        {
            layoutSimple (area);
            layoutVoices();
            return;
        }

        for (auto& tile : tiles)
            tile.env->setVisible (true);

        patchBox = area.removeFromLeft (juce::jmin (sideW, area.getWidth()));
        area.removeFromLeft (gap);
        layoutGrid (area);

        // Patch: the algorithm between its arrows, what it suits, then the LFO.
        {
            auto inside = patchBox.reduced (6, 4);
            inside.removeFromTop (titleH);
            auto stepper = inside.removeFromTop (28);
            algoPrev.setBounds (stepper.removeFromLeft (26).withSizeKeepingCentre (26, 22));
            algoNext.setBounds (stepper.removeFromRight (26).withSizeKeepingCentre (26, 22));
            algoLabel = stepper;
            hintArea = inside.removeFromTop (46).withTrimmedTop (4);
            const int knobH = juce::jlimit (minRowH, 96, inside.getHeight());
            layoutKnobRow (inside.removeFromTop (knobH), { lfoKnob, vibratoKnob, tremoloKnob });
        }

        layoutVoices();
    }

    // Voices: three rows of knobs and switches.
    void layoutVoices()
    {
        {
            auto inside = voicesBox.reduced (6, 4);
            inside.removeFromTop (titleH);
            const int rowH = juce::jlimit (minRowH, 96, inside.getHeight() / 3);
            layoutKnobRow (inside.removeFromTop (rowH), { voicesKnob, glideKnob, octaveKnob });
            layoutKnobRow (inside.removeFromTop (rowH), { velocityKnob, bendKnob, wheelKnob });
            auto last = inside.removeFromTop (rowH);
            const int third = last.getWidth() / 3;
            levelKnob->setBounds (last.removeFromLeft (third));
            tone->setBounds (last.removeFromLeft (third).withSizeKeepingCentre (third, juce::jmin (last.getHeight(), 70)));
            retrig.setBounds (last.withSizeKeepingCentre (last.getWidth() - 4, 22));
        }
    }

private:
    // Simple: Sound, Layer, and Envelope side by side.
    void layoutSimple (juce::Rectangle<int> area)
    {
        constexpr int gap = 6;
        const int width = area.getWidth() - gap * 2;
        soundBox = area.removeFromLeft (width * 42 / 100);
        area.removeFromLeft (gap);
        layerBox = area.removeFromLeft (width * 22 / 100);
        area.removeFromLeft (gap);
        envBox = area;

        {
            auto inside = soundBox.reduced (8, 6);
            inside.removeFromTop (titleH);
            auto waves = inside.removeFromTop (56);
            const int cellW = waves.getWidth() / 3;

            for (int index = 0; index < 6; ++index)
                waveButtons[(size_t) index].setBounds (juce::Rectangle<int> (waves.getX() + (index % 3) * cellW, waves.getY() + (index / 3) * 28,
                                                                             cellW, 28).reduced (2, 2));

            inside.removeFromTop (6);
            layoutKnobRow (inside.removeFromTop (juce::jlimit (minRowH, 110, inside.getHeight())), { brightKnob, biteKnob, pluckKnob });
        }

        {
            auto inside = layerBox.reduced (8, 6);
            inside.removeFromTop (titleH);

            for (auto& button : layerButtons)
                button.setBounds (inside.removeFromTop (26).reduced (2, 2));

            inside.removeFromTop (4);
            layoutKnobRow (inside.removeFromTop (juce::jlimit (minRowH, 110, inside.getHeight())), { wobbleKnob });
        }

        {
            auto inside = envBox.reduced (8, 6);
            inside.removeFromTop (titleH);
            const int knobsH = juce::jlimit (minRowH, 104, inside.getHeight() / 2);
            auto knobsRow = inside.removeFromBottom (knobsH);
            inside.removeFromBottom (6);
            simpleEnv->setBounds (inside);
            layoutKnobRow (knobsRow, { attackKnob, decayKnob, sustainKnob, releaseKnob });
        }
    }

    template <typename Change>
    void setMacro (Change change)
    {
        edit ([this, change]
        {
            change (settings);
            Mega::applyMacros (settings);
        });
        refreshControls();
    }

    static constexpr int titleH = 20;
    static constexpr int minKnobW = 46;
    static constexpr int minRowH = 70;
    static constexpr int busH = 16;

    // Where each operator sits for each algorithm, as column and row. An operator sits
    // above, or to the left of, the one it feeds; the heard ones are on the bottom row.
    static constexpr int placement[8][4][2] = {
        { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 1, 2 } },   // 1 > 2 > 3 > 4
        { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 1, 2 } },   // 1 and 2 > 3 > 4
        { { 0, 1 }, { 1, 0 }, { 1, 1 }, { 1, 2 } },   // 2 > 3, then 1 and 3 > 4
        { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 1, 2 } },   // 1 > 2, then 2 and 3 > 4
        { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 } },   // 1 > 2 and 3 > 4
        { { 1, 0 }, { 0, 1 }, { 1, 1 }, { 2, 1 } },   // 1 > 2, 3 and 4
        { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 2, 1 } },   // 1 > 2, with 3 and 4
        { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 0 } },   // all four heard
    };

    // Which operator feeds which.
    static std::vector<std::pair<int, int>> wiresFor (int algorithm)
    {
        switch (algorithm)
        {
            case 0: return { { 0, 1 }, { 1, 2 }, { 2, 3 } };
            case 1: return { { 0, 2 }, { 1, 2 }, { 2, 3 } };
            case 2: return { { 1, 2 }, { 0, 3 }, { 2, 3 } };
            case 3: return { { 0, 1 }, { 1, 3 }, { 2, 3 } };
            case 4: return { { 0, 1 }, { 2, 3 } };
            case 5: return { { 0, 1 }, { 0, 2 }, { 0, 3 } };
            case 6: return { { 0, 1 } };
            default: return {};
        }
    }

    // What each algorithm suits, from how its operators connect.
    static juce::String algorithmUse (int algorithm)
    {
        static const char* const uses[] = {
            "A chain of four. Guitar, bass, gritty distorted tones; keep the modulators' levels low.",
            "Two operators into one chain. Clav, bright bass and leads, gritty tones.",
            "Clav, bass, brass, strings, and buzzy tones with operator 1's feedback high.",
            "Clav, bass, piano, guitar, synth leads.",
            "Two pairs. Electric piano, organ, mallets, bass, brass: sounds made of two parts.",
            "One operator shaping three. Brass, strings, voices, buzzy tones.",
            "One pair and two plain sines. Organ, mallets, flute, sub-bass.",
            "Four plain sines, all heard. Organ, and anything stacked from sines."
        };
        return uses[juce::jlimit (0, 7, algorithm)];
    }

    static void styleButton (juce::TextButton& button)
    {
        button.setMouseClickGrabsKeyboardFocus (false);
        button.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0c0c0c));
        button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2c3238));
        button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
        button.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    }

    static void drawBox (juce::Graphics& g, juce::Rectangle<int> bounds, const juce::String& name)
    {
        if (bounds.isEmpty())
            return;

        auto box = bounds.toFloat().reduced (0.5f);
        g.setColour (juce::Colour (0xff0c0c0c));
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (juce::Colour (0xff22282a));
        g.drawRoundedRectangle (box, 6.0f, 1.0f);
        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (11.0f).withStyle ("Bold"));
        g.drawText (name.toUpperCase(), bounds.withHeight (titleH).reduced (8, 0), juce::Justification::centredLeft, false);
        g.setColour (juce::Colour (0xff22282a));
        g.fillRect (bounds.getX() + 1, bounds.getY() + titleH, bounds.getWidth() - 2, 1);
    }

    // Name and value under a control: whole words, never squeezed; a long name wraps.
    static void drawLabels (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& name, const juce::String& value, bool hot)
    {
        g.setColour (juce::Colour (0xffc5cacf));
        g.setFont (juce::FontOptions (11.0f));
        const bool wraps = juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (11.0f), name) > area.getWidth();
        g.drawFittedText (name, area.removeFromTop (wraps ? 24 : 13), juce::Justification::centredTop, 2, 1.0f);
        g.setColour (hot ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText (value, area, juce::Justification::centredTop, 1, 1.0f);
    }

    struct Control : public juce::Component,
                     public juce::SettableTooltipClient,
                     public MidiMappable
    {
        std::function<float()> get;
        std::function<void (float)> set;
        std::function<juce::String (float)> text;
        std::function<void()> begin, end;
        juce::String name;
        float reset = 0.0f;
        int steps = 0;
        bool dragging = false;
        float startValue = 0.0f;

        Control()
        {
            setRepaintsOnMouseActivity (true);
            setMouseClickGrabsKeyboardFocus (false);
        }

        float midiValue() const override { return get ? get() : 0.0f; }
        void midiBegin() override { if (begin) begin(); }
        void midiMove (float normalised) override { if (set) set (snap (normalised)); repaint(); }
        void midiEnd() override { if (end) end(); }

        float snap (float value) const
        {
            value = juce::jlimit (0.0f, 1.0f, value);

            if (steps > 1)
                value = std::round (value * (float) (steps - 1)) / (float) (steps - 1);

            return value;
        }

        virtual float dragSpan() const { return 160.0f; }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (event.getNumberOfClicks() >= 2)
            {
                if (begin) begin();
                if (set) set (reset);
                if (end) end();
                repaint();
                return;
            }

            dragging = true;
            startValue = get ? get() : 0.0f;

            if (begin)
                begin();
        }

        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (! dragging || ! set)
                return;

            const float span = dragSpan() * (event.mods.isShiftDown() ? 4.0f : 1.0f);
            set (snap (startValue - (float) event.getDistanceFromDragStartY() / span));
            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (! dragging)
                return;

            dragging = false;

            if (end)
                end();

            repaint();
        }

        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
        {
            if (! set || std::abs (wheel.deltaY) < 0.001f)
                return;

            const float step = steps > 1 ? 1.0f / (float) (steps - 1) : 0.02f;

            if (begin) begin();
            set (snap ((get ? get() : 0.0f) + (wheel.deltaY > 0.0f ? step : -step)));
            if (end) end();
            repaint();
        }
    };

    // A small knob with its name and value under it.
    struct Knob : public Control
    {
        void paint (juce::Graphics& g) override
        {
            const float value = get ? get() : 0.0f;
            const bool hot = dragging || isMouseOver();
            auto area = getLocalBounds();
            // The dial takes what the labels leave, up to a comfortable size.
            auto dial = area.removeFromTop (juce::jlimit (24, 44, area.getHeight() - 40)).toFloat();
            const float radius = juce::jmin (dial.getWidth(), dial.getHeight()) * 0.5f - 2.0f;
            const auto centre = dial.getCentre();
            constexpr float start = -2.35f, stop = 2.35f;
            juce::Path track;
            track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, start, stop, true);
            g.setColour (juce::Colour (0xff22282a));
            g.strokePath (track, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const float angle = start + (stop - start) * value;
            juce::Path lit;
            lit.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, start, angle, true);
            g.setColour (juce::Colour (hot ? 0xffe7e9ea : 0xff9197a1));
            g.strokePath (lit, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.drawLine (centre.x, centre.y, centre.x + std::sin (angle) * (radius - 3.0f), centre.y - std::cos (angle) * (radius - 3.0f), 1.6f);
            drawLabels (g, area.withTrimmedTop (2), name, text ? text (value) : juce::String(), hot);
        }
    };

    // An operator's level: a vertical slider down the module's left side.
    struct Slider : public Control
    {
        float dragSpan() const override { return juce::jmax (40.0f, lane().getHeight()); }

        juce::Rectangle<float> lane() const
        {
            auto area = getLocalBounds().toFloat();
            area.removeFromBottom (28.0f);
            return area.reduced (0.0f, 6.0f);
        }

        void paint (juce::Graphics& g) override
        {
            const float value = get ? get() : 0.0f;
            const bool hot = dragging || isMouseOver();
            const auto track = lane();
            const float x = std::round (track.getCentreX());
            g.setColour (juce::Colour (0xff000000));
            g.fillRoundedRectangle (juce::Rectangle<float> (x - 2.0f, track.getY(), 4.0f, track.getHeight()), 2.0f);
            const float y = track.getBottom() - value * track.getHeight();
            g.setColour (juce::Colour (hot ? 0xff9197a1 : 0xff6e7681));
            g.fillRoundedRectangle (juce::Rectangle<float> (x - 1.0f, y, 2.0f, track.getBottom() - y), 1.0f);
            auto cap = juce::Rectangle<float> (juce::jmin (18.0f, (float) getWidth() - 2.0f), 9.0f).withCentre ({ x, y });
            g.setColour (hot ? juce::Colour (0xff4a5158) : juce::Colour (0xff3a4046));
            g.fillRoundedRectangle (cap, 2.0f);
            g.setColour (juce::Colour (0xffe7e9ea));
            g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 6.0f, 1.5f));
            drawLabels (g, getLocalBounds().removeFromBottom (28), name, text ? text (value) : juce::String(), hot);
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            Control::mouseDown (event);

            // A click on the slot away from the cap jumps there.
            if (dragging && set)
            {
                const auto track = lane();
                const float capY = track.getBottom() - startValue * track.getHeight();

                if (std::abs (event.position.y - capY) > 7.0f)
                {
                    startValue = snap ((track.getBottom() - event.position.y) / track.getHeight());
                    set (startValue);
                    repaint();
                }
            }
        }
    };

    // A stacked switch: one row per choice, the chosen one lit.
    struct Switch : public juce::Component,
                    public juce::SettableTooltipClient
    {
        std::function<int()> get;
        std::function<void (int)> set;
        juce::StringArray options;
        juce::String name;

        Switch() { setMouseClickGrabsKeyboardFocus (false); }

        juce::Rectangle<int> rowsArea() const { return getLocalBounds().withTrimmedBottom (14).reduced (2, 0); }

        void paint (juce::Graphics& g) override
        {
            const auto area = rowsArea();
            const int chosen = get ? get() : 0;
            const float rowH = (float) area.getHeight() / (float) juce::jmax (1, options.size());

            for (int index = 0; index < options.size(); ++index)
            {
                auto row = juce::Rectangle<float> ((float) area.getX(), (float) area.getY() + rowH * (float) index,
                                                   (float) area.getWidth(), rowH).reduced (0.0f, 0.5f);
                const bool lit = index == chosen;
                g.setColour (lit ? juce::Colour (0xff2c3238) : juce::Colour (0xff000000));
                g.fillRoundedRectangle (row, 3.0f);
                g.setColour (lit ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
                g.setFont (juce::FontOptions (juce::jmin (11.0f, rowH * 0.8f)));
                g.drawText (options[index], row.toNearestInt(), juce::Justification::centred, false);
            }

            g.setColour (juce::Colour (0xffc5cacf));
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (name, getLocalBounds().removeFromBottom (13), juce::Justification::centred, false);
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            const auto area = rowsArea();

            if (options.isEmpty() || ! set)
                return;

            const int index = juce::jlimit (0, options.size() - 1,
                                            (int) ((float) (event.y - area.getY()) * (float) options.size() / (float) juce::jmax (1, area.getHeight())));
            set (index);
            repaint();
        }
    };

    // The operator's envelope drawn from its settings, with the operator's number large
    // behind it. A click steps its Repeat mode (the chip's SSG-EG); a right-click lists them.
    struct EnvView : public juce::Component,
                     public juce::SettableTooltipClient
    {
        MegaPanel& owner;
        int op = 0;
        bool plain = false;   // just the shape: no number, no Repeat mode

        EnvView (MegaPanel& ownerIn, int opIn) : owner (ownerIn), op (opIn)
        {
            setMouseClickGrabsKeyboardFocus (false);
            setRepaintsOnMouseActivity (true);
            setTooltip ("The envelope's shape. Click to step through the Repeat modes, where the envelope repeats, bounces, "
                        "or holds instead of fading once (the chip's SSG-EG); right-click to pick one. Set Attack to 0 for these.");
        }

        static const char* repeatName (int mode)
        {
            static const char* const names[] = { "Off", "Repeat down", "Down once", "Bounce", "Down, hold",
                                                 "Repeat up", "Up, hold", "Bounce up", "Up once" };
            return names[juce::jlimit (0, 8, mode)];
        }

        void paint (juce::Graphics& g) override
        {
            const auto& o = owner.settings.op[(size_t) op];
            auto area = getLocalBounds().toFloat();
            g.setColour (juce::Colour (0xff000000));
            g.fillRoundedRectangle (area, 4.0f);
            g.setColour (juce::Colour (isMouseOver() ? 0xff2c3238 : 0xff22282a));
            g.drawRoundedRectangle (area.reduced (0.5f), 4.0f, 1.0f);

            if (! plain)
            {
                g.setColour (juce::Colour (0xff1c2024));
                g.setFont (juce::FontOptions (juce::jmin (40.0f, area.getHeight() * 0.8f)).withStyle ("Bold"));
                g.drawText (juce::String (op + 1), getLocalBounds(), juce::Justification::centred, false);
            }

            auto plot = area.reduced (6.0f, 6.0f);
            const float slot = plot.getWidth() * 0.27f;
            const float top = plot.getY();
            const float bottom = plot.getBottom();
            const float level = juce::jmap ((float) (127 - o.tl) / 127.0f, 0.25f, 1.0f);
            const float peakY = bottom - (bottom - top) * level;
            const float sustainY = bottom - (bottom - top) * level * (1.0f - (float) o.sl / 15.0f);
            const float aX = plot.getX() + (o.ar == 0 ? slot : slot * (31.0f - (float) o.ar) / 31.0f);
            const float dX = aX + slot * (o.d1r == 0 ? 1.0f : (31.0f - (float) o.d1r) / 31.0f);
            const float holdEnd = dX + plot.getWidth() * 0.18f;
            const float holdY = o.d2r == 0 ? sustainY : juce::jmin (bottom, sustainY + (bottom - sustainY) * (float) o.d2r / 31.0f);
            const float rX = juce::jmin (plot.getRight(), holdEnd + slot * (15.0f - (float) o.rr) / 15.0f);
            juce::Path shape;
            shape.startNewSubPath (plot.getX(), bottom);
            shape.lineTo (aX, o.ar == 0 ? bottom : peakY);
            shape.lineTo (dX, sustainY);
            shape.lineTo (holdEnd, holdY);
            shape.lineTo (rX, bottom);
            juce::Path filled (shape);
            filled.closeSubPath();
            g.setColour (juce::Colour (0xffe7e9ea).withAlpha (0.1f));
            g.fillPath (filled);
            g.setColour (juce::Colour (0xffc5cacf));
            g.strokePath (shape, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            if (plain)
                return;

            g.setColour (o.ssg > 0 ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
            g.setFont (juce::FontOptions (10.0f));
            g.drawText ("Repeat: " + juce::String (repeatName (o.ssg)), getLocalBounds().reduced (6, 3), juce::Justification::topRight, false);
        }

        void setMode (int mode)
        {
            owner.edit ([this, mode] { owner.settings.op[(size_t) op].ssg = juce::jlimit (0, 8, mode); });
            repaint();
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (! event.mods.isPopupMenu())
            {
                setMode ((owner.settings.op[(size_t) op].ssg + 1) % 9);
                return;
            }

            juce::PopupMenu menu;
            menu.setLookAndFeel (&getLookAndFeel());

            for (int mode = 0; mode < 9; ++mode)
                menu.addItem (mode + 1, repeatName (mode), true, owner.settings.op[(size_t) op].ssg == mode);

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                                [safe = juce::Component::SafePointer<EnvView> (this)] (int picked)
            {
                if (safe != nullptr && picked > 0)
                    safe->setMode (picked - 1);
            });
        }
    };

    // An operator's extra settings, in a box that opens from its More button.
    struct MoreBox : public juce::Component
    {
        juce::Component::SafePointer<MegaPanel> owner;
        int op = 0;
        std::vector<std::unique_ptr<Knob>> dials;
        juce::TextButton tremolo { "Tremolo" };

        MoreBox (MegaPanel& ownerIn, int opIn) : owner (&ownerIn), op (opIn)
        {
            add ("Velocity", 0, 10, &Mega::Operator::vel, "How much softer this operator plays on a soft note. On one that shapes the tone, soft notes come out darker.");
            add ("Key level", 0, 99, &Mega::Operator::ksl, "Quieter up the keyboard: at 50 the level halves each octave above C3.");
            add ("Key speed", 0, 3, &Mega::Operator::rs, "Higher notes run this envelope faster, as on real instruments: 3 is twice as fast every octave.");
            styleButton (tremolo);
            tremolo.setClickingTogglesState (true);
            tremolo.setToggleState (ownerIn.settings.op[(size_t) op].am != 0, juce::dontSendNotification);
            tremolo.setTooltip ("Let the LFO's Tremolo move this operator.");
            tremolo.onClick = [this]
            {
                if (owner == nullptr)
                    return;

                const int on = tremolo.getToggleState() ? 1 : 0;
                owner->edit ([this, on] { owner->settings.op[(size_t) op].am = on; });
            };
            addAndMakeVisible (tremolo);
            setSize (3 * 64 + 16, minRowH + 40);
        }

        void add (const juce::String& name, int low, int high, int Mega::Operator::* member, const juce::String& tip)
        {
            auto dial = std::make_unique<Knob>();
            const float span = (float) (high - low);
            dial->name = name;
            dial->steps = high - low + 1;
            dial->setTooltip (tip + " Drag up or down. Double-click resets it.");
            dial->text = [low, span] (float v) { return juce::String (low + juce::roundToInt (v * span)); };
            dial->get = [this, member, low, span] { return owner == nullptr ? 0.0f : (float) (owner->settings.op[(size_t) op].*member - low) / span; };
            dial->set = [this, member, low, span] (float v)
            {
                if (owner == nullptr)
                    return;

                owner->settings.op[(size_t) op].*member = low + juce::roundToInt (v * span);
                owner->changed();
            };
            dial->begin = [this] { if (owner != nullptr && owner->onBegin) owner->onBegin(); };
            dial->end = [this] { if (owner != nullptr && owner->onEnd) owner->onEnd(); };
            addAndMakeVisible (*dial);
            dials.push_back (std::move (dial));
        }

        void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff0c0c0c)); }

        void resized() override
        {
            auto area = getLocalBounds().reduced (8, 6);
            tremolo.setBounds (area.removeFromBottom (24).withSizeKeepingCentre (90, 22));
            area.removeFromBottom (6);
            const int cell = area.getWidth() / (int) dials.size();

            for (auto& dial : dials)
                dial->setBounds (area.removeFromLeft (cell));
        }
    };

    struct OpTile
    {
        std::vector<Knob*> knobs;
        std::unique_ptr<Slider> level;
        std::unique_ptr<EnvView> env;
        juce::TextButton more;
        juce::Rectangle<int> bounds;
    };

    // Places the modules on the grid for this algorithm, as big as the room allows.
    void layoutGrid (juce::Rectangle<int> area)
    {
        const int algorithm = juce::jlimit (0, 7, settings.algorithm);
        int columns = 1, rows = 1;

        for (int k = 0; k < 4; ++k)
        {
            columns = juce::jmax (columns, placement[algorithm][k][0] + 1);
            rows = juce::jmax (rows, placement[algorithm][k][1] + 1);
        }

        constexpr int cableGap = 18;
        auto grid = area.withTrimmedBottom (busH);
        const int cellW = juce::jmin (520, (grid.getWidth() - cableGap * (columns - 1)) / columns);
        const int cellH = juce::jmin (260, (grid.getHeight() - cableGap * (rows - 1)) / rows);
        // The grid sits centred across the room.
        const int gridW = cellW * columns + cableGap * (columns - 1);
        grid = grid.withSizeKeepingCentre (gridW, grid.getHeight()).withHeight (cellH * rows + cableGap * (rows - 1));
        busY = grid.getBottom() + busH / 2;

        const auto cellAt = [&] (int column, int row)
        {
            return juce::Rectangle<int> (grid.getX() + column * (cellW + cableGap), grid.getY() + row * (cellH + cableGap), cellW, cellH);
        };

        emptySlots.clear();
        bool used[4][3] {};

        for (int k = 0; k < 4; ++k)
        {
            const int column = placement[algorithm][k][0];
            const int row = placement[algorithm][k][1];
            used[column][row] = true;
            tiles[(size_t) k].bounds = cellAt (column, row);
            layoutTile (tiles[(size_t) k]);
        }

        for (int column = 0; column < columns; ++column)
            for (int row = 0; row < rows; ++row)
                if (! used[column][row])
                    emptySlots.push_back (cellAt (column, row));
    }

    // Inside a module: the level down the left, the envelope across the top, then the
    // knobs in as few rows as fit.
    void layoutTile (OpTile& tile)
    {
        auto header = tile.bounds.withHeight (titleH).reduced (4, 2);
        tile.more.setBounds (header.removeFromRight (48));
        auto inside = tile.bounds.reduced (5, 4);
        inside.removeFromTop (titleH);
        tile.level->setBounds (inside.removeFromLeft (30));
        inside.removeFromLeft (4);

        const int count = (int) tile.knobs.size();
        const int columns = juce::jlimit (1, count, inside.getWidth() / minKnobW);
        const int knobRows = (count + columns - 1) / columns;
        const int rowH = juce::jlimit (minRowH - 8, 96, (inside.getHeight() - 30) / knobRows);
        const int envH = juce::jmax (0, inside.getHeight() - rowH * knobRows - 4);
        tile.env->setVisible (envH >= 22);
        tile.env->setBounds (inside.removeFromTop (envH));
        inside.removeFromTop (4);
        const int cellW = inside.getWidth() / columns;

        for (int first = 0; first < count; first += columns)
        {
            std::vector<Knob*> row;

            for (int index = first; index < juce::jmin (count, first + columns); ++index)
                row.push_back (tile.knobs[(size_t) index]);

            auto line = inside.removeFromTop (rowH);
            line.setWidth (cellW * (int) row.size());
            layoutKnobRow (line, row);
        }
    }

    // Cables: from each operator to the one it feeds, and from the heard ones down to
    // the output line under the grid.
    void drawCables (juce::Graphics& g)
    {
        const auto cable = juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour (juce::Colour (0xff4a5158));

        for (const auto& wire : wiresFor (settings.algorithm))
        {
            const auto from = tiles[(size_t) wire.first].bounds.toFloat();
            const auto to = tiles[(size_t) wire.second].bounds.toFloat();
            juce::Path path;

            if (std::abs (from.getY() - to.getY()) < 1.0f)
            {
                // Side by side: straight across.
                path.startNewSubPath (from.getRight(), from.getCentreY());
                path.lineTo (to.getX(), to.getCentreY());
            }
            else if (std::abs (from.getCentreX() - to.getCentreX()) < 1.0f)
            {
                // Above: straight down.
                path.startNewSubPath (from.getCentreX(), from.getBottom());
                path.lineTo (to.getCentreX(), to.getY());
            }
            else
            {
                // Above and to one side: down out of it, then across into the side of the target.
                const float sideX = from.getCentreX() < to.getCentreX() ? to.getX() : to.getRight();
                const float y = juce::jmin (to.getBottom() - 12.0f, to.getY() + 28.0f);
                path.startNewSubPath (from.getCentreX(), from.getBottom());
                path.lineTo (from.getCentreX(), y);
                path.lineTo (sideX, y);
            }

            g.strokePath (path, cable);
        }

        float left = 1.0e6f, right = -1.0e6f;

        for (int k = 0; k < 4; ++k)
            if (Mega::isCarrier (settings.algorithm, k))
            {
                const auto b = tiles[(size_t) k].bounds.toFloat();
                g.drawLine (b.getCentreX(), b.getBottom(), b.getCentreX(), (float) busY, 2.5f);
                left = juce::jmin (left, b.getCentreX());
                right = juce::jmax (right, b.getCentreX());
            }

        if (left <= right)
        {
            g.drawLine (left, (float) busY, right + 30.0f, (float) busY, 2.5f);
            g.setColour (juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (10.0f));
            g.drawText ("Out", juce::Rectangle<float> (right + 34.0f, (float) busY - 7.0f, 30.0f, 14.0f), juce::Justification::centredLeft, false);
        }
    }

    static void layoutKnobRow (juce::Rectangle<int> row, std::vector<Knob*> knobs)
    {
        const int count = (int) knobs.size();

        for (int index = 0; index < count; ++index)
        {
            const int left = row.getX() + row.getWidth() * index / count;
            const int right = row.getX() + row.getWidth() * (index + 1) / count;
            knobs[(size_t) index]->setBounds (left, row.getY(), right - left, row.getHeight());
        }
    }

    Knob& addKnob (const juce::String& name, float reset, const juce::String& tip)
    {
        auto control = std::make_unique<Knob>();
        auto& dial = *control;
        dial.name = name;
        dial.reset = reset;
        dial.setTooltip (tip + " Drag up or down; Shift drags finely. Double-click resets it.");
        dial.begin = [this] { if (onBegin) onBegin(); };
        dial.end = [this] { if (onEnd) onEnd(); };
        addAndMakeVisible (dial);
        knobs.push_back (std::move (control));
        return dial;
    }

    Knob& knob (const juce::String& name, int low, int high, int reset,
                std::function<int (const Mega::Settings&)> get, std::function<void (Mega::Settings&, int)> set,
                std::function<juce::String (int)> text, const juce::String& tip)
    {
        const float span = (float) (high - low);
        auto& dial = addKnob (name, (float) (reset - low) / span, tip);
        dial.steps = high - low + 1;
        dial.text = [low, span, text] (float v)
        {
            const int value = low + juce::roundToInt (v * span);
            return text ? text (value) : juce::String (value);
        };
        dial.get = [this, get, low, span] { return (float) (get (settings) - low) / span; };
        dial.set = [this, set, low, span] (float v) { set (settings, low + juce::roundToInt (v * span)); changed(); };
        return dial;
    }

    Knob& realKnob (const juce::String& name, float reset,
                    std::function<float (const Mega::Settings&)> get, std::function<void (Mega::Settings&, float)> set,
                    std::function<juce::String (float)> text, const juce::String& tip)
    {
        auto& dial = addKnob (name, reset, tip);
        dial.text = text ? text : [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; };
        dial.get = [this, get] { return get (settings); };
        dial.set = [this, set] (float v) { set (settings, v); changed(); };
        return dial;
    }

    // A knob for one operator. inverted: the knob shows the chip's value turned round,
    // so envelope knobs read as times and sustain as a level.
    Knob& opKnob (int k, const juce::String& name, int low, int high, int reset, int Mega::Operator::* member,
                  bool inverted, const juce::String& tip)
    {
        const float span = (float) (high - low);
        const auto shown = [low, high, inverted] (int value) { return inverted ? high - (value - low) : value; };
        auto& dial = addKnob (name, (float) (shown (reset) - low) / span, tip);
        dial.steps = high - low + 1;
        dial.text = [low, span, member] (float v)
        {
            const int value = low + juce::roundToInt (v * span);

            if (member == &Mega::Operator::mul)
                return value == 0 ? juce::String ("1/2") : juce::String (value);

            return low < 0 && value > 0 ? "+" + juce::String (value) : juce::String (value);
        };
        dial.get = [this, k, member, shown, low, span] { return (float) (shown (settings.op[(size_t) k].*member) - low) / span; };
        dial.set = [this, k, member, shown, low, span] (float v)
        {
            settings.op[(size_t) k].*member = shown (low + juce::roundToInt (v * span));
            changed();
        };
        return dial;
    }

    template <typename Change>
    void edit (Change change)
    {
        if (onBegin) onBegin();
        change();
        if (onChange) onChange (settings);
        if (onEnd) onEnd();
    }

    void changed()
    {
        if (onChange)
            onChange (settings);

        // The envelope drawings follow every change.
        for (auto& tile : tiles)
            if (tile.env != nullptr)
                tile.env->repaint();

        if (simpleEnv != nullptr)
            simpleEnv->repaint();
    }

    void stepAlgorithm (int by)
    {
        edit ([this, by] { settings.algorithm = (settings.algorithm + by + 8) % 8; });
        resized();
        repaint();
    }

    void showMore (int k)
    {
        auto box = std::make_unique<MoreBox> (*this, k);
        box->setLookAndFeel (&getLookAndFeel());
        juce::CallOutBox::launchAsynchronously (std::move (box), tiles[(size_t) k].more.getScreenBounds(), nullptr);
    }

    void refreshControls()
    {
        retrig.setToggleState (settings.retrig, juce::dontSendNotification);

        for (int index = 0; index < 6; ++index)
            waveButtons[(size_t) index].setToggleState (settings.wave == index, juce::dontSendNotification);

        for (int index = 0; index < 5; ++index)
            layerButtons[(size_t) index].setToggleState (settings.layer == index, juce::dontSendNotification);

        if (simpleEnv != nullptr)
            simpleEnv->repaint();

        for (auto& dial : knobs)
            dial->repaint();

        for (auto& tile : tiles)
        {
            if (tile.level != nullptr)
                tile.level->repaint();

            if (tile.env != nullptr)
                tile.env->repaint();
        }

        repaint();
    }

    Mega::Settings settings;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::array<OpTile, 4> tiles;
    std::vector<juce::Rectangle<int>> emptySlots;
    std::unique_ptr<Switch> tone;
    juce::TextButton retrig, algoPrev, algoNext;
    Knob* lfoKnob = nullptr;
    Knob* vibratoKnob = nullptr;
    Knob* tremoloKnob = nullptr;
    Knob* voicesKnob = nullptr;
    Knob* glideKnob = nullptr;
    Knob* octaveKnob = nullptr;
    Knob* velocityKnob = nullptr;
    Knob* bendKnob = nullptr;
    Knob* wheelKnob = nullptr;
    Knob* levelKnob = nullptr;
    juce::Rectangle<int> patchBox, voicesBox, hintArea, algoLabel;
    int busY = 0;

    // Simple mode.
    juce::TextButton modeButton;
    std::array<juce::TextButton, 6> waveButtons;
    std::array<juce::TextButton, 5> layerButtons;
    Knob* brightKnob = nullptr;
    Knob* biteKnob = nullptr;
    Knob* pluckKnob = nullptr;
    Knob* wobbleKnob = nullptr;
    Knob* attackKnob = nullptr;
    Knob* decayKnob = nullptr;
    Knob* sustainKnob = nullptr;
    Knob* releaseKnob = nullptr;
    std::unique_ptr<EnvView> simpleEnv;
    juce::Rectangle<int> soundBox, layerBox, envBox;
    std::vector<juce::Component*> advancedParts, simpleParts;
};
