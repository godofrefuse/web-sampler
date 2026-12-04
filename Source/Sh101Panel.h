#pragma once

#include "MidiFx.h"
#include "Sh101.h"
#include <JuceHeader.h>
#include <functional>
#include <memory>
#include <vector>

// The synth's front panel. The sections run left to right in the 101's order:
// Portamento and Bender (the lever's depths), Modulator, VCO, Source Mixer, VCF,
// VCA, and Envelope, then Voices for the polyphony extras. Each section is as
// wide as its controls; on a narrow panel they wrap onto a second row.
class Sh101Panel : public juce::Component
{
public:
    std::function<void()> onBegin;
    std::function<void (const Sh101::Settings&)> onChange;
    std::function<void()> onEnd;

    Sh101Panel()
    {
        setOpaque (true);
        using S = Sh101::Settings;

        auto& porta = section ("Portamento");
        fader (porta, "Time", &S::portaTime, 0.25f, [] (float v) { return Sh101::secondsText (Sh101::portaSeconds (v)); },
               "Portamento time. How long a note takes to glide to the next.");
        choice (porta, "Mode", &S::portaMode, { "Off", "On", "Auto" },
                "Portamento. On glides every note; Auto glides only when you play legato.");

        auto& bender = section ("Bender");
        fader (bender, "VCO", &S::bendVco, 0.17f, [] (float v) { return juce::String (Sh101::bendSemis (v), 1) + " st"; },
               "How far the pitch wheel bends the pitch, up to an octave each way.");
        fader (bender, "VCF", &S::bendVcf, 0.0f, percent,
               "How far the pitch wheel moves the filter cutoff.");
        fader (bender, "Mod", &S::lfoMod, 0.35f, [] (float v) { return juce::String (Sh101::vcoModSemis (v), 1) + " st"; },
               "How much LFO vibrato the mod wheel adds at full.");

        auto& modulator = section ("Modulator");
        fader (modulator, "Rate", &S::lfoRate, 0.45f, [] (float v) { return juce::String (Sh101::lfoHz (v), 2) + " Hz"; },
               "LFO rate. One LFO moves every voice, as on the original.");
        choice (modulator, "Wave", &S::lfoWave, { "Tri", "Sqr", "Rand", "Noise" },
                "LFO wave: triangle, square, random steps, or noise.");

        auto& vco = section ("VCO");
        fader (vco, "Mod", &S::vcoMod, 0.0f, [] (float v) { return juce::String (Sh101::vcoModSemis (v), 1) + " st"; },
               "LFO to pitch, for vibrato or trills.");
        choice (vco, "Range", &S::range, { "16'", "8'", "4'", "2'" },
                "Oscillator range. 16' is an octave down, 8' is the key as played.");
        fader (vco, "PW", &S::pulseWidth, 0.0f, percent,
               "Pulse width. 0 is a square; higher narrows the pulse.");
        choice (vco, "PWM", &S::pwmSource, { "LFO", "Man", "Env" },
                "What sets the pulse width: the LFO sweeps it, Man holds it at PW, Env follows the envelope.");

        auto& mixer = section ("Source Mixer");
        fader (mixer, "Pulse", &S::pulseLevel, 0.0f, percent, "Pulse wave level.");
        fader (mixer, "Saw", &S::sawLevel, 0.85f, percent, "Sawtooth level.");
        fader (mixer, "Sub", &S::subLevel, 0.0f, percent, "Sub-oscillator level.");
        fader (mixer, "Noise", &S::noiseLevel, 0.0f, percent, "Noise level.");
        choice (mixer, "Sub", &S::subMode, { "-1 oct", "-2 oct", "-2 nar" },
                "Sub-oscillator: a square one or two octaves down, or a narrow pulse two down.");

        auto& vcf = section ("VCF");
        fader (vcf, "Freq", &S::cutoff, 0.62f, [] (float v) { return hzText (Sh101::cutoffHz (v)); },
               "Cutoff frequency of the 24 dB low-pass filter.");
        fader (vcf, "Res", &S::resonance, 0.15f, percent,
               "Resonance. At the top the filter rings on its own.");
        fader (vcf, "Env", &S::envAmount, 0.35f, percent,
               "How far the envelope opens the filter.");
        fader (vcf, "Mod", &S::lfoAmount, 0.0f, percent,
               "LFO to cutoff, for wah and wobble.");
        fader (vcf, "Kybd", &S::keyTrack, 0.5f, percent,
               "Keyboard tracking. Higher notes open the filter further.");

        auto& vca = section ("VCA");
        choice (vca, "Mode", &S::vcaMode, { "Env", "Gate" },
                "Env shapes the level with the envelope; Gate is full level while a key is held.");

        envSection = &section ("Envelope");
        choice (*envSection, "Trig", &S::trigger, { "G+T", "Gate", "LFO" },
                "Gate+Trig restarts the envelope on every key; Gate only when all keys were up; LFO restarts it on each LFO cycle.");
        addEnvelope();

        for (auto* button : { &ampPage, &filterPage, &filterOn })
        {
            button->setMouseClickGrabsKeyboardFocus (false);
            button->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0c0c0c));
            button->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2c3238));
            button->setColour (juce::TextButton::textColourOffId, juce::Colour (0xff6e7681));
            button->setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
            addAndMakeVisible (*button);
        }

        ampPage.setTooltip ("The graph sets the level envelope.");
        filterPage.setTooltip ("The graph sets the filter's own envelope.");
        filterOn.setTooltip ("Give the filter its own envelope. Off, it follows the level envelope, as on the original.");
        ampPage.onClick = [this] { showFilterEnv = false; refreshControls(); };
        filterPage.onClick = [this] { showFilterEnv = true; refreshControls(); };
        filterOn.setClickingTogglesState (true);
        filterOn.onClick = [this]
        {
            edit ([this] { settings.filterEnv = filterOn.getToggleState(); });
            refreshControls();
        };

        auto& voices = section ("Voices");
        choice (voices, "Mode", &S::voiceMode, { "Mono", "Poly" },
                "Mono plays one note at a time, like the original. Poly plays chords.");
        stepFader (voices, "Poly", &S::voices, 1, 16, 8, "How many notes play at once in Poly, from 1 to 16.");
        stepFader (voices, "Unison", &S::unison, 1, 8, 1, "Voices stacked on each note, from 1 to 8.");
        fader (voices, "Detune", &S::detune, 0.2f, percent, "How far the unison voices spread in pitch.");
        fader (voices, "Spread", &S::spread, 0.5f, percent, "How far the unison voices spread left and right.");
        fader (voices, "Drift", &S::drift, 0.25f, percent, "Slow analog wander in pitch and cutoff.");
        fader (voices, "Level", &S::level, 0.8f, percent, "The synth's level before the volume dial.");

        refreshControls();
    }

    void setSettings (const Sh101::Settings& next)
    {
        settings = next;
        refreshControls();
    }

    const Sh101::Settings& getSettings() const { return settings; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);

        for (const auto& part : sections)
        {
            if (part->bounds.isEmpty())
                continue;

            auto box = part->bounds.toFloat().reduced (0.5f);
            g.setColour (juce::Colour (0xff0c0c0c));
            g.fillRoundedRectangle (box, 6.0f);
            g.setColour (juce::Colour (0xff22282a));
            g.drawRoundedRectangle (box, 6.0f, 1.0f);
            auto title = part->bounds.withHeight (titleH).reduced (8, 0);
            g.setColour (juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (11.0f).withStyle ("Bold"));
            g.drawText (juce::String (part->name).toUpperCase(), title, juce::Justification::centredLeft, false);
            g.setColour (juce::Colour (0xff22282a));
            g.fillRect (part->bounds.getX() + 1, part->bounds.getY() + titleH, part->bounds.getWidth() - 2, 1);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (4, 2);
        const int gap = 4;
        std::vector<Section*> all;

        for (auto& part : sections)
            all.push_back (part.get());

        const auto rows = packRows (all, area.getWidth(), gap);
        const int rowCount = juce::jmax (1, (int) rows.size());
        const int rowH = juce::jmax (40, (area.getHeight() - gap * (rowCount - 1)) / rowCount);

        for (const auto& parts : rows)
        {
            auto line = area.removeFromTop (rowH);
            area.removeFromTop (gap);
            const int wanted = rowWidth (parts, gap);
            // Each row fills the panel: narrow sections grow a little, wide ones shrink.
            const float scale = juce::jlimit (0.3f, 1.6f, (float) (line.getWidth() - gap * ((int) parts.size() - 1))
                                                          / (float) juce::jmax (1, wanted - gap * ((int) parts.size() - 1)));

            for (size_t index = 0; index < parts.size(); ++index)
            {
                auto* part = parts[index];
                const bool last = index + 1 == parts.size() && scale < 1.6f;
                const int width = last ? line.getWidth() : juce::roundToInt ((float) part->wantedWidth() * scale);
                part->bounds = line.removeFromLeft (juce::jmin (width, line.getWidth()));
                line.removeFromLeft (gap);
                auto inside = part->bounds.reduced (6, 4);
                inside.removeFromTop (titleH - 2);

                if (part == envSection)
                {
                    // Amp / Filter pages and the filter envelope switch sit in the title bar.
                    auto tabs = part->bounds.withHeight (titleH).reduced (6, 2);
                    tabs.removeFromLeft (70);
                    filterOn.setBounds (tabs.removeFromRight (juce::jmin (30, tabs.getWidth())));
                    tabs.removeFromRight (juce::jmin (3, tabs.getWidth()));
                    filterPage.setBounds (tabs.removeFromRight (juce::jmin (40, tabs.getWidth())));
                    tabs.removeFromRight (juce::jmin (2, tabs.getWidth()));
                    ampPage.setBounds (tabs.removeFromRight (juce::jmin (38, tabs.getWidth())));
                }

                // The controls share the section's width in proportion to what they want.
                int controlsWanted = 0;

                for (auto* control : part->controls)
                    controlsWanted += control->wantedWidth;

                const int spacing = 4;
                const int free = inside.getWidth() - spacing * ((int) part->controls.size() - 1);
                const float share = (float) juce::jmax (1, free) / (float) juce::jmax (1, controlsWanted);

                for (size_t c = 0; c < part->controls.size(); ++c)
                {
                    auto* control = part->controls[c];
                    const bool lastControl = c + 1 == part->controls.size();
                    const int controlW = lastControl ? inside.getWidth() : juce::roundToInt ((float) control->wantedWidth * share);
                    control->setBounds (inside.removeFromLeft (juce::jmin (controlW, inside.getWidth())));
                    inside.removeFromLeft (juce::jmin (spacing, inside.getWidth()));
                }
            }
        }
    }

private:
    static constexpr int titleH = 20;
    static constexpr int labelsH = 26;

    static juce::String percent (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }

    static juce::String hzText (double hz)
    {
        return hz >= 1000.0 ? juce::String (hz / 1000.0, hz >= 10000.0 ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
    }

    // One control on the panel. wantedWidth is its width at full size.
    struct Control : public juce::Component,
                     public juce::SettableTooltipClient
    {
        int wantedWidth = 36;
        juce::String name;
        virtual void refresh() = 0;
    };

    struct Section
    {
        juce::String name;
        std::vector<Control*> controls;
        juce::Rectangle<int> bounds;

        int wantedWidth() const
        {
            int width = 12;

            for (auto* control : controls)
                width += control->wantedWidth + 4;

            return juce::jmax (width, 16 + name.length() * 8);
        }
    };

    static int rowWidth (const std::vector<Section*>& parts, int gap)
    {
        int width = 0;

        for (auto* part : parts)
            width += part->wantedWidth();

        return width + gap * juce::jmax (0, (int) parts.size() - 1);
    }

    // Fills rows in order. The fewest rows that fit with at most a little shrinking,
    // then the rows are evened out so the last one is not left short.
    static std::vector<std::vector<Section*>> packRows (const std::vector<Section*>& parts, int width, int gap)
    {
        const auto pack = [&] (float limit)
        {
            std::vector<std::vector<Section*>> rows (1);

            for (auto* part : parts)
            {
                auto trial = rows.back();
                trial.push_back (part);

                if (! rows.back().empty() && (float) rowWidth (trial, gap) > limit)
                    rows.push_back ({ part });
                else
                    rows.back().push_back (part);
            }

            return rows;
        };

        const float fit = (float) juce::jmax (100, width) / 0.85f;
        const auto loose = pack (fit);
        const int count = (int) loose.size();

        if (count <= 1)
            return loose;

        int total = 0;

        for (auto* part : parts)
            total += part->wantedWidth() + gap;

        for (float limit = (float) total / (float) count; limit < fit; limit += 8.0f)
        {
            auto even = pack (limit);

            if ((int) even.size() <= count)
                return even;
        }

        return loose;
    }

    // A vertical fader with its name under it and its value under that.
    // A MIDI controller can be mapped to it.
    struct Fader : public Control,
                   public MidiMappable
    {
        std::function<float()> get;
        std::function<void (float)> set;
        std::function<juce::String (float)> text;
        std::function<void()> begin, end;
        float reset = 0.0f;
        int steps = 0; // 0 is smooth; otherwise the number of positions
        bool dragging = false;
        float startValue = 0.0f;

        Fader()
        {
            wantedWidth = 34;
            setRepaintsOnMouseActivity (true);
            setMouseClickGrabsKeyboardFocus (false);
        }

        void refresh() override { repaint(); }

        float midiValue() const override { return get ? get() : 0.0f; }
        void midiBegin() override { if (begin) begin(); }
        void midiMove (float normalised) override { if (set) set (snap (normalised)); repaint(); }
        void midiEnd() override { if (end) end(); }

        juce::Rectangle<float> track() const
        {
            auto area = getLocalBounds().toFloat();
            area.removeFromBottom ((float) labelsH);
            return area.reduced (0.0f, 7.0f);
        }

        float snap (float value) const
        {
            value = juce::jlimit (0.0f, 1.0f, value);

            if (steps > 1)
                value = std::round (value * (float) (steps - 1)) / (float) (steps - 1);

            return value;
        }

        void paint (juce::Graphics& g) override
        {
            const float value = get ? get() : 0.0f;
            const auto lane = track();
            const float x = std::round (lane.getCentreX());
            const bool hot = dragging || isMouseOver();

            // A slot with tick marks either side, like a hardware fader.
            g.setColour (juce::Colour (0xff22282a));

            for (int tick = 0; tick <= 10; ++tick)
            {
                const float y = std::round (lane.getBottom() - lane.getHeight() * (float) tick / 10.0f);
                const float reach = tick % 5 == 0 ? 6.0f : 3.0f;
                g.fillRect (juce::Rectangle<float> (x - 9.0f - reach + 3.0f, y, reach, 1.0f));
                g.fillRect (juce::Rectangle<float> (x + 6.0f, y, reach, 1.0f));
            }

            g.setColour (juce::Colour (0xff000000));
            g.fillRoundedRectangle (juce::Rectangle<float> (x - 2.0f, lane.getY(), 4.0f, lane.getHeight()), 2.0f);
            const float y = lane.getBottom() - value * lane.getHeight();
            g.setColour (juce::Colour (hot ? 0xff9197a1 : 0xff6e7681));
            g.fillRoundedRectangle (juce::Rectangle<float> (x - 1.0f, y, 2.0f, lane.getBottom() - y), 1.0f);

            // The cap: a grey block with a white line across it.
            auto cap = juce::Rectangle<float> (juce::jmin (20.0f, (float) getWidth() - 4.0f), 11.0f).withCentre ({ x, y });
            g.setColour (hot ? juce::Colour (0xff4a5158) : juce::Colour (0xff3a4046));
            g.fillRoundedRectangle (cap, 2.0f);
            g.setColour (juce::Colour (0xffe7e9ea));
            g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 6.0f, 1.5f));

            auto labels = getLocalBounds().removeFromBottom (labelsH);
            g.setColour (juce::Colour (0xffc5cacf));
            g.setFont (juce::FontOptions (11.0f));
            g.drawFittedText (name, labels.removeFromTop (13), juce::Justification::centred, 1, 0.75f);
            g.setColour (hot ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
            g.setFont (juce::FontOptions (10.0f));
            g.drawFittedText (text ? text (value) : juce::String(), labels, juce::Justification::centred, 1, 0.65f);
        }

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

            // A click on the slot away from the cap jumps there, as on a real fader.
            const auto lane = track();
            const float capY = lane.getBottom() - startValue * lane.getHeight();

            if (std::abs (event.position.y - capY) > 8.0f && set)
            {
                startValue = snap ((lane.getBottom() - event.position.y) / lane.getHeight());
                set (startValue);
            }

            repaint();
        }

        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (! dragging || ! set)
                return;

            // Shift drags finely.
            const float span = track().getHeight() * (event.mods.isShiftDown() ? 4.0f : 1.0f);
            set (snap (startValue - (float) event.getDistanceFromDragStartY() / juce::jmax (1.0f, span)));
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
    };

    // A stacked switch: one row per choice, the chosen one lit.
    struct Switch : public Control
    {
        std::function<int()> get;
        std::function<void (int)> set;
        juce::StringArray options;

        Switch()
        {
            wantedWidth = 44;
            setMouseClickGrabsKeyboardFocus (false);
        }

        void refresh() override { repaint(); }

        juce::Rectangle<int> rowsArea() const
        {
            auto area = getLocalBounds();
            area.removeFromBottom (labelsH);
            const int rowsH = juce::jmin (area.getHeight() - 4, options.size() * 20);
            return area.withSizeKeepingCentre (area.getWidth(), juce::jmax (8, rowsH));
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = rowsArea();
            const int chosen = get ? get() : 0;
            const float rowH = (float) area.getHeight() / (float) juce::jmax (1, options.size());

            for (int index = 0; index < options.size(); ++index)
            {
                auto row = juce::Rectangle<float> ((float) area.getX(), (float) area.getY() + rowH * (float) index,
                                                   (float) area.getWidth(), rowH).reduced (1.0f, 1.0f);
                const bool lit = index == chosen;
                g.setColour (lit ? juce::Colour (0xff2c3238) : juce::Colour (0xff000000));
                g.fillRoundedRectangle (row, 3.0f);

                // A small lamp beside the chosen setting, like the 101's switch markings.
                auto lamp = row.removeFromLeft (10.0f).withSizeKeepingCentre (4.0f, 4.0f);
                g.setColour (lit ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff22282a));
                g.fillEllipse (lamp);
                g.setColour (lit ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
                g.setFont (juce::FontOptions (juce::jmin (11.0f, rowH * 0.75f)));
                g.drawFittedText (options[index], row.toNearestInt(), juce::Justification::centred, 1, 0.6f);
            }

            auto labels = getLocalBounds().removeFromBottom (labelsH);
            g.setColour (juce::Colour (0xffc5cacf));
            g.setFont (juce::FontOptions (11.0f));
            g.drawFittedText (name, labels.removeFromTop (13), juce::Justification::centred, 1, 0.75f);
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            const auto area = rowsArea();

            if (options.isEmpty() || ! set)
                return;

            // A click on the name steps to the next setting; a click on a row picks it.
            if (! area.contains (event.getPosition()))
            {
                set (((get ? get() : 0) + 1) % options.size());
                repaint();
                return;
            }

            const int index = juce::jlimit (0, options.size() - 1,
                                            (int) ((float) (event.y - area.getY()) * (float) options.size() / (float) juce::jmax (1, area.getHeight())));
            set (index);
            repaint();
        }
    };

    // The envelope drawn as its shape. Drag a dot: attack moves sideways, decay
    // sideways and up and down (sustain), sustain up and down, release sideways.
    // Double-click a dot to put that stage back. The times are on the knobs' own
    // curves, so short settings get as much room as long ones.
    struct EnvGraph : public Control
    {
        std::function<float (int)> get;           // 0 attack, 1 decay, 2 sustain, 3 release
        std::function<void (int, float)> set;
        std::function<juce::String (int, float)> text;
        std::function<void()> begin, end;
        float resets[4] { 0.0f, 0.35f, 0.6f, 0.3f };
        int grabbed = -1;

        EnvGraph()
        {
            wantedWidth = 180;
            setRepaintsOnMouseActivity (true);
            setMouseClickGrabsKeyboardFocus (false);
            setTooltip ("The envelope. Drag the attack, decay, sustain, or release dot. Double-click a dot to reset it.");
        }

        void refresh() override { repaint(); }

        float value (int stage) const { return get ? juce::jlimit (0.0f, 1.0f, get (stage)) : 0.0f; }

        struct Geom
        {
            juce::Rectangle<float> plot;
            juce::Point<float> points[4]; // attack peak, decay end, sustain hold end, release end
        };

        // The sustain hold takes a tenth of the width; attack, decay, and release share the rest.
        static constexpr float holdShare = 0.1f;
        static float stageWidth (juce::Rectangle<float> inner) { return inner.getWidth() * (1.0f - holdShare) / 3.0f; }

        Geom measure() const
        {
            Geom shape;
            auto area = getLocalBounds().toFloat();
            area.removeFromBottom ((float) labelsH);
            shape.plot = area.reduced (2.0f, 4.0f);
            auto inner = shape.plot.reduced (8.0f, 8.0f);
            const float slot = stageWidth (inner);

            const float susY = inner.getBottom() - value (2) * inner.getHeight();
            const float aX = inner.getX() + value (0) * slot;
            // Each stage starts where the one before it ends. With all three times at
            // full, the release reaches the right edge.
            const float dX = aX + value (1) * slot;
            const float sX = dX + inner.getWidth() * holdShare;
            const float rX = sX + value (3) * slot;
            shape.points[0] = { aX, inner.getY() };
            shape.points[1] = { dX, susY };
            shape.points[2] = { sX, susY };
            shape.points[3] = { rX, inner.getBottom() };
            return shape;
        }

        void paint (juce::Graphics& g) override
        {
            const auto shape = measure();
            const bool hot = isMouseOver() || grabbed >= 0;
            g.setColour (juce::Colour (0xff000000));
            g.fillRoundedRectangle (shape.plot, 4.0f);
            g.setColour (juce::Colour (hot ? 0xff2c3238 : 0xff22282a));
            g.drawRoundedRectangle (shape.plot, 4.0f, 1.0f);

            const auto inner = shape.plot.reduced (8.0f, 8.0f);
            juce::Path wave;
            wave.startNewSubPath (inner.getX(), inner.getBottom());

            for (const auto& point : shape.points)
                wave.lineTo (point);

            juce::Path filled (wave);
            filled.closeSubPath();
            g.setColour (juce::Colour (0xffe7e9ea).withAlpha (0.12f));
            g.fillPath (filled);
            g.setColour (juce::Colour (0xffe7e9ea));
            g.strokePath (wave, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            for (int index = 0; index < 4; ++index)
            {
                const auto point = shape.points[index];
                const float r = grabbed == index ? 5.0f : 4.5f;
                g.setColour (juce::Colour (0xff0c0c0c));
                g.fillEllipse (point.x - r, point.y - r, r * 2.0f, r * 2.0f);
                g.setColour (juce::Colour (0xffe7e9ea));
                g.fillEllipse (point.x - 3.0f, point.y - 3.0f, 6.0f, 6.0f);
            }

            // A, D, S, R and their values under the graph.
            auto labels = getLocalBounds().removeFromBottom (labelsH);
            const int column = labels.getWidth() / 4;
            static const char* const letters[] = { "A", "D", "S", "R" };

            for (int stage = 0; stage < 4; ++stage)
            {
                auto cell = stage == 3 ? labels : labels.removeFromLeft (column);
                g.setColour (juce::Colour (0xffc5cacf));
                g.setFont (juce::FontOptions (11.0f));
                g.drawFittedText (letters[stage], cell.removeFromTop (13), juce::Justification::centred, 1, 0.8f);
                g.setColour (grabbed == stage ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
                g.setFont (juce::FontOptions (10.0f));
                g.drawFittedText (text ? text (stage, value (stage)) : juce::String(), cell, juce::Justification::centred, 1, 0.65f);
            }
        }

        int pick (juce::Point<float> position) const
        {
            const auto shape = measure();
            int which = -1;
            float best = 14.0f;

            for (int index = 0; index < 4; ++index)
            {
                const float distance = position.getDistanceFrom (shape.points[index]);

                if (distance < best)
                {
                    best = distance;
                    which = index;
                }
            }

            return which;
        }

        void mouseMove (const juce::MouseEvent& event) override
        {
            setMouseCursor (pick (event.position) >= 0 ? juce::MouseCursor::DraggingHandCursor
                                                        : juce::MouseCursor::NormalCursor);
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            grabbed = pick (event.position);

            if (grabbed < 0)
                return;

            if (begin)
                begin();

            if (event.getNumberOfClicks() >= 2 && set)
            {
                // The decay dot puts back decay and sustain both.
                set (grabbed, resets[grabbed]);

                if (grabbed == 1)
                    set (2, resets[2]);

                grabbed = -1;

                if (end)
                    end();
            }

            repaint();
        }

        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (grabbed < 0 || ! set)
                return;

            const auto shape = measure();
            const auto inner = shape.plot.reduced (8.0f, 8.0f);
            const float slot = juce::jmax (1.0f, stageWidth (inner));
            const float x = event.position.x;
            const float level = juce::jlimit (0.0f, 1.0f, (inner.getBottom() - event.position.y) / juce::jmax (1.0f, inner.getHeight()));

            if (grabbed == 0)
                set (0, juce::jlimit (0.0f, 1.0f, (x - inner.getX()) / slot));
            else if (grabbed == 1)
            {
                set (1, juce::jlimit (0.0f, 1.0f, (x - shape.points[0].x) / slot));
                set (2, level);
            }
            else if (grabbed == 2)
                set (2, level);
            else
                set (3, juce::jlimit (0.0f, 1.0f, (x - shape.points[2].x) / slot));

            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (grabbed < 0)
                return;

            grabbed = -1;

            if (end)
                end();

            repaint();
        }
    };

    Section& section (const juce::String& name)
    {
        auto part = std::make_unique<Section>();
        part->name = name;
        sections.push_back (std::move (part));
        return *sections.back();
    }

    template <typename Change>
    void edit (Change change)
    {
        if (onBegin) onBegin();
        change();
        if (onChange) onChange (settings);
        if (onEnd) onEnd();
    }

    Fader& addFader (Section& part, const juce::String& name, float reset, std::function<juce::String (float)> text,
                     const juce::String& tip)
    {
        auto control = std::make_unique<Fader>();
        auto& fader = *control;
        fader.name = name;
        fader.reset = reset;
        fader.text = std::move (text);
        fader.setTooltip (tip + " Drag up or down; Shift drags finely. Double-click resets it.");
        fader.begin = [this] { if (onBegin) onBegin(); };
        fader.end = [this] { if (onEnd) onEnd(); };
        addAndMakeVisible (fader);
        part.controls.push_back (&fader);
        controls.push_back (std::move (control));
        return fader;
    }

    void fader (Section& part, const juce::String& name, float Sh101::Settings::* member, float reset,
                std::function<juce::String (float)> text, const juce::String& tip)
    {
        auto& fader = addFader (part, name, reset, std::move (text), tip);
        fader.get = [this, member] { return settings.*member; };
        fader.set = [this, member] (float value)
        {
            settings.*member = value;

            if (onChange)
                onChange (settings);
        };
    }

    // A fader over whole numbers, such as the voice count.
    void stepFader (Section& part, const juce::String& name, int Sh101::Settings::* member, int low, int high, int reset,
                    const juce::String& tip)
    {
        auto& fader = addFader (part, name, (float) (reset - low) / (float) (high - low),
                                [low, high] (float v) { return juce::String (low + juce::roundToInt (v * (float) (high - low))); },
                                tip);
        fader.steps = high - low + 1;
        fader.get = [this, member, low, high] { return (float) (settings.*member - low) / (float) (high - low); };
        fader.set = [this, member, low, high] (float value)
        {
            settings.*member = low + juce::roundToInt (value * (float) (high - low));

            if (onChange)
                onChange (settings);
        };
    }

    void addEnvelope()
    {
        auto control = std::make_unique<EnvGraph>();
        auto& graph = *control;
        graph.name = "Env";
        graph.get = [this] (int stage)
        {
            const auto& s = settings;

            if (showFilterEnv)
                return stage == 0 ? s.fAttack : stage == 1 ? s.fDecay : stage == 2 ? s.fSustain : s.fRelease;

            return stage == 0 ? s.attack : stage == 1 ? s.decay : stage == 2 ? s.sustain : s.release;
        };
        graph.set = [this] (int stage, float value)
        {
            auto& s = settings;

            if (showFilterEnv)
            {
                (stage == 0 ? s.fAttack : stage == 1 ? s.fDecay : stage == 2 ? s.fSustain : s.fRelease) = value;

                // Editing the filter page turns the filter's own envelope on.
                if (! s.filterEnv)
                {
                    s.filterEnv = true;
                    filterOn.setToggleState (true, juce::dontSendNotification);
                }
            }
            else
            {
                (stage == 0 ? s.attack : stage == 1 ? s.decay : stage == 2 ? s.sustain : s.release) = value;
            }

            if (onChange)
                onChange (settings);
        };
        graph.text = [] (int stage, float value)
        {
            if (stage == 2)
                return percent (value);

            return Sh101::secondsText (stage == 0 ? Sh101::attackSeconds (value) : Sh101::decaySeconds (value));
        };
        graph.begin = [this] { if (onBegin) onBegin(); };
        graph.end = [this] { if (onEnd) onEnd(); };
        addAndMakeVisible (graph);
        envSection->controls.push_back (&graph);
        controls.push_back (std::move (control));
    }

    void choice (Section& part, const juce::String& name, int Sh101::Settings::* member, juce::StringArray options,
                 const juce::String& tip)
    {
        auto control = std::make_unique<Switch>();
        auto& toggle = *control;
        toggle.name = name;
        toggle.options = std::move (options);
        toggle.setTooltip (tip);
        int widest = 0;

        for (const auto& option : toggle.options)
            widest = juce::jmax (widest, option.length());

        toggle.wantedWidth = juce::jlimit (40, 60, 20 + widest * 7);
        toggle.get = [this, member] { return settings.*member; };
        toggle.set = [this, member] (int value) { edit ([this, member, value] { settings.*member = value; }); };
        addAndMakeVisible (toggle);
        part.controls.push_back (&toggle);
        controls.push_back (std::move (control));
    }

    void refreshControls()
    {
        ampPage.setToggleState (! showFilterEnv, juce::dontSendNotification);
        filterPage.setToggleState (showFilterEnv, juce::dontSendNotification);
        filterOn.setToggleState (settings.filterEnv, juce::dontSendNotification);
        filterOn.setVisible (showFilterEnv);

        for (auto& control : controls)
            control->refresh();
    }

    Sh101::Settings settings;
    std::vector<std::unique_ptr<Section>> sections;
    std::vector<std::unique_ptr<Control>> controls;
    Section* envSection = nullptr;
    bool showFilterEnv = false;
    juce::TextButton ampPage { "Amp" };
    juce::TextButton filterPage { "Filter" };
    juce::TextButton filterOn { "On" };
};
