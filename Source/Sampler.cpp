#include "Sampler.h"
#include "SliceFinder.h"
#include "TempoClock.h"
#include "HqResample.h"
#include "FlatKnob.h"
#include "Arp.h"
#include "Exporter.h"
#include "NoteGrab.h"

namespace
{
// The Cutoff and LFO Speed knobs hold 0 to 1 along a sweep that doubles evenly.
double cutoffFromKnob (double shown) { return 20.0 * std::pow (1000.0, juce::jlimit (0.0, 1.0, shown)); }
double knobFromCutoff (double hz) { return std::log (juce::jlimit (20.0, 20000.0, hz) / 20.0) / std::log (1000.0); }
double lfoFromKnob (double shown) { return 0.1 * std::pow (200.0, juce::jlimit (0.0, 1.0, shown)); }
double knobFromLfo (double hz) { return std::log (juce::jlimit (0.1, 20.0, hz) / 0.1) / std::log (200.0); }

int whiteOffset (int index)
{
    static const int map[] = { 0, 2, 4, 5, 7, 9, 11 };
    return map[index % 7] + 12 * (index / 7);
}

// A 4-point Hermite read between samples. A straight line between two
// samples dulls the top end and adds grit whenever the sample plays at a
// different rate or pitch than it was made at.
float sampleAt (const juce::AudioBuffer<float>& audio, int channel, double position)
{
    const int length = audio.getNumSamples();

    if (length <= 0 || audio.getNumChannels() <= 0)
        return 0.0f;

    const int used = juce::jlimit (0, audio.getNumChannels() - 1, channel);
    return hermiteAt (audio.getReadPointer (used), length, juce::jlimit (0.0, (double) length - 1.0, position));
}
}

class SamplePiano::Knob : public juce::Component,
                          public juce::SettableTooltipClient,
                          public MidiMappable
{
public:
    KnobHand knobHand { *this };
    float midiValue() const override { return (float) ((value - minimum) / juce::jmax (0.0001, maximum - minimum)); }
    void midiBegin() override {}
    void midiMove (float normalised) override { setValue (minimum + (double) juce::jlimit (0.0f, 1.0f, normalised) * (maximum - minimum), true); }
    void midiEnd() override {}

    std::function<void()> onChange;
    juce::String nameText;
    double minimum = 0.0;
    double maximum = 1.0;
    double value = 0.0;
    double reset = 0.0;
    double origin = 0.0;
    std::function<juce::String (double)> format;

    void setValue (double next, bool notify)
    {
        next = juce::jlimit (minimum, maximum, next);

        if (std::abs (next - value) < 0.00001)
            return;

        value = next;
        repaint();

        if (notify && onChange)
            onChange();
    }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat().reduced (1.0f, 0.0f);
        auto nameArea = bounds.removeFromTop (13.0f);
        auto valueArea = bounds.removeFromBottom (14.0f);
        const float side = juce::jmin (28.0f, bounds.getWidth(), bounds.getHeight());
        g.setFont (juce::FontOptions (11.0f));
        g.setColour (juce::Colour (0xff9197a1));
        g.drawFittedText (nameText, nameArea.getSmallestIntegerContainer(), juce::Justification::centred, 1, 0.7f);

        if (side >= 8.0f)
        {
            auto circle = juce::Rectangle<float> (side, side).withCentre (bounds.getCentre());
            FlatKnobLook look;
            look.hot = isMouseOverOrDragging();
            look.bipolar = minimum < 0.0 && maximum > 0.0;
            const double span = juce::jmax (0.0001, maximum - minimum);
            paintFlatKnob (g, circle, (float) ((value - minimum) / span), look);
        }

        const auto text = format != nullptr ? format (value) : juce::String (value, 2);
        g.setColour (juce::Colour (0xffe7e9ea));
        g.drawFittedText (text, valueArea.getSmallestIntegerContainer(), juce::Justification::centred, 1, 0.6f);
    }

    // Volume knobs move only by dragging; a double-click leaves them.
    bool doubleClickResets = true;

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (doubleClickResets && event.getNumberOfClicks() >= 2)
        {
            doubled = true;
            setValue (reset, true);
            origin = reset;
            return;
        }

        doubled = false;
        origin = value;
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (doubled)
            return;

        const double span = maximum - minimum;
        setValue (origin - (double) event.getDistanceFromDragStartY() * span / 120.0, true);
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        const int moved = juce::jmax (std::abs (event.getDistanceFromDragStartX()),
                                       std::abs (event.getDistanceFromDragStartY()));
        const auto now = juce::Time::getMillisecondCounter();
        const bool tap = moved < 8;

        if (doubled || event.getNumberOfClicks() >= 2)
        {
            doubled = false;
            lastClick = 0;
            return;
        }

        if (doubleClickResets && tap && lastClick != 0
            && now - lastClick <= (juce::uint32) juce::MouseEvent::getDoubleClickTimeout())
        {
            lastClick = 0;
            setValue (reset, true);
            origin = reset;
            return;
        }

        lastClick = tap ? now : 0;
    }

    bool doubled = false;
    juce::uint32 lastClick = 0;
};


// The envelope drawn as its shape, with a dot to drag for each stage: attack moves
// sideways, decay sideways and up and down (that is the sustain level), the sustain dot
// up and down, and release sideways. Times sit on a square-root scale, so short ones get
// as much room as long ones. Double-click a dot to put it back.
class SamplePiano::EnvGraph : public juce::Component,
                              public juce::SettableTooltipClient
{
public:
    explicit EnvGraph (SamplePiano& ownerIn) : owner (ownerIn)
    {
        setRepaintsOnMouseActivity (true);
        setMouseClickGrabsKeyboardFocus (false);
        setTooltip ("The envelope. Drag the dots: attack, decay and sustain, the sustain level, and release. "
                    "Double-click a dot to put it back.");
    }

    void paint (juce::Graphics& g) override
    {
        const auto shape = measure();
        g.setColour (juce::Colour (0xff000000));
        g.fillRoundedRectangle (shape.box, 4.0f);
        g.setColour (juce::Colour (isMouseOver() || grabbed >= 0 ? 0xff2c3238 : 0xff22282a));
        g.drawRoundedRectangle (shape.box.reduced (0.5f), 4.0f, 1.0f);

        juce::Path line;
        line.startNewSubPath (shape.plot.getX(), shape.plot.getBottom());

        for (const auto& point : shape.points)
            line.lineTo (point);

        juce::Path filled (line);
        filled.closeSubPath();
        g.setColour (juce::Colour (0xffe7e9ea).withAlpha (0.12f));
        g.fillPath (filled);
        g.setColour (juce::Colour (0xffe7e9ea));
        g.strokePath (line, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        for (int index = 0; index < 4; ++index)
        {
            const auto point = shape.points[index];
            const float r = grabbed == index ? 5.5f : 4.5f;
            g.setColour (juce::Colour (0xff0c0c0c));
            g.fillEllipse (point.x - r, point.y - r, r * 2.0f, r * 2.0f);
            g.setColour (juce::Colour (0xffe7e9ea));
            g.fillEllipse (point.x - 3.0f, point.y - 3.0f, 6.0f, 6.0f);
        }

        // The values along the bottom, each under its own column of the graph.
        auto labels = getLocalBounds().removeFromBottom (labelH)
                          .withX ((int) shape.plot.getX()).withWidth ((int) shape.plot.getWidth());
        const juce::String parts[] = { "Attack " + seconds (owner.attackKnob->value), "Decay " + seconds (owner.decayKnob->value),
                                       "Sustain " + juce::String (juce::roundToInt (owner.sustainKnob->value * 100.0)) + "%",
                                       "Release " + seconds (owner.releaseKnob->value) };
        const int column = labels.getWidth() / 4;
        g.setFont (juce::FontOptions (10.5f));

        for (int index = 0; index < 4; ++index)
        {
            g.setColour (grabbed == index ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff9197a1));
            g.drawFittedText (parts[index], (index == 3 ? labels : labels.removeFromLeft (column)), juce::Justification::centred, 1, 1.0f);
        }
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
        setMouseCursor (pick (event.position) >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        grabbed = pick (event.position);

        if (grabbed >= 0 && event.getNumberOfClicks() >= 2)
        {
            if (grabbed == 0) owner.attackKnob->setValue (owner.attackKnob->reset, true);
            if (grabbed == 1) { owner.decayKnob->setValue (owner.decayKnob->reset, true); owner.sustainKnob->setValue (owner.sustainKnob->reset, true); }
            if (grabbed == 2) owner.sustainKnob->setValue (owner.sustainKnob->reset, true);
            if (grabbed == 3) owner.releaseKnob->setValue (owner.releaseKnob->reset, true);
            grabbed = -1;
        }

        repaint();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (grabbed < 0)
            return;

        const auto shape = measure();
        // Past the right edge the value keeps growing; the dot waits at the edge until release.
        const float x = event.position.x;
        const float level = juce::jlimit (0.0f, 1.0f, (shape.plot.getBottom() - event.position.y) / juce::jmax (1.0f, shape.plot.getHeight()));

        // Each time reads across its own column.
        if (grabbed == 0)
            owner.attackKnob->setValue (fromScale (readLane (shape, 0, x), 1.0), true);
        else if (grabbed == 1)
        {
            owner.decayKnob->setValue (fromScale (readLane (shape, 1, x), 2.0), true);
            owner.sustainKnob->setValue (level, true);
        }
        else if (grabbed == 2)
            owner.sustainKnob->setValue (level, true);
        else
            owner.releaseKnob->setValue (fromScale (readLane (shape, 3, x), 2.0), true);

        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        grabbed = -1;
        repaint();
    }

private:
    static constexpr int labelH = 16;

    struct Shape
    {
        juce::Rectangle<float> box, plot;
        float slot = 0.0f;
        juce::Point<float> points[4];
    };

    static juce::String seconds (double value)
    {
        return value < 1.0 ? juce::String (juce::roundToInt (value * 1000.0)) + " ms" : juce::String (value, 2) + " s";
    }

    static float toScale (double seconds, double longest) { return (float) std::sqrt (juce::jlimit (0.0, 1.0, seconds / longest)); }
    static double fromScale (float shown, double longest) { return longest * (double) shown * (double) shown; }

    // Four columns, one per label underneath. Each dot moves only in its own column, so the
    // shape fills the box and changing one stage never moves the others: attack, decay, the
    // sustain hold to the end of its column, then release.
    Shape measure() const
    {
        Shape shape;
        shape.box = getLocalBounds().toFloat().withTrimmedBottom ((float) labelH);
        shape.plot = shape.box.reduced (10.0f, 8.0f);
        shape.slot = shape.plot.getWidth() / 4.0f;
        const float top = shape.plot.getY();
        const float bottom = shape.plot.getBottom();
        const float sustainY = bottom - (float) owner.sustainKnob->value * shape.plot.getHeight();
        shape.points[0] = { laneX (shape, 0, toScale (owner.attackKnob->value, 1.0)), top };
        shape.points[1] = { laneX (shape, 1, toScale (owner.decayKnob->value, 2.0)), sustainY };
        shape.points[2] = { shape.plot.getX() + shape.slot * 3.0f, sustainY };
        shape.points[3] = { laneX (shape, 3, toScale (owner.releaseKnob->value, 2.0)), bottom };
        return shape;
    }

    static float laneX (const Shape& shape, int lane, float along)
    {
        const float from = shape.plot.getX() + shape.slot * (float) lane;
        return from + juce::jlimit (0.0f, 1.0f, along) * shape.slot;
    }

    static float readLane (const Shape& shape, int lane, float x)
    {
        const float from = shape.plot.getX() + shape.slot * (float) lane;
        return juce::jlimit (0.0f, 1.0f, (x - from) / juce::jmax (1.0f, shape.slot));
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

    SamplePiano& owner;
    int grabbed = -1;
};

// The filter's response drawn across the hearing range: drag sideways for the cutoff and
// up or down for the resonance. Off, the line lies flat; a drag turns it on as a low-pass.
// Double-click opens it again.
class SamplePiano::FilterGraph : public juce::Component,
                                 public juce::SettableTooltipClient
{
public:
    explicit FilterGraph (SamplePiano& ownerIn) : owner (ownerIn)
    {
        setRepaintsOnMouseActivity (true);
        setMouseClickGrabsKeyboardFocus (false);
        setMouseCursor (openHandCursor());
        setTooltip ("The filter. Drag sideways for the cutoff, up or down for the resonance. Double-click opens it. "
                    "Pick a type to the left; click the lit one again to turn the filter off.");
    }

    void paint (juce::Graphics& g) override
    {
        auto box = getLocalBounds().toFloat().withTrimmedBottom ((float) labelH);
        const auto plot = box.reduced (8.0f, 6.0f);
        g.setColour (juce::Colour (0xff000000));
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (juce::Colour (isMouseOver() || dragging ? 0xff2c3238 : 0xff22282a));
        g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.0f);

        // 100 Hz, 1 kHz and 10 kHz, and the 0 dB line.
        g.setColour (juce::Colour (0xff15181b));

        for (double hz : { 100.0, 1000.0, 10000.0 })
        {
            const float x = plot.getX() + (float) knobFromCutoff (hz) * plot.getWidth();
            g.drawVerticalLine (juce::roundToInt (x), plot.getY(), plot.getBottom());
        }

        const float zeroY = yForDb (0.0f, plot);
        g.drawHorizontalLine (juce::roundToInt (zeroY), plot.getX(), plot.getRight());

        const auto& sound = owner.live;
        const bool on = sound.filterOn;
        const double cutoff = cutoffFromKnob (owner.cutKnob->value);
        const float k = 2.0f - 1.96f * (float) owner.resonanceKnob->value;
        juce::Path curve;

        for (int px = 0; px <= (int) plot.getWidth(); ++px)
        {
            const double hz = cutoffFromKnob ((double) px / juce::jmax (1.0, (double) plot.getWidth()));
            float db = 0.0f;

            if (on)
            {
                const float w = (float) (hz / cutoff);
                const float den = std::sqrt ((1.0f - w * w) * (1.0f - w * w) + (k * w) * (k * w));
                float magnitude = 1.0f;

                switch (sound.filterType)
                {
                    case 1:  magnitude = w * w / den; break;
                    case 2:  magnitude = k * w / den; break;
                    case 3:  magnitude = std::abs (1.0f - w * w) / den; break;
                    default: magnitude = 1.0f / den; break;
                }

                if (sound.slope == 1)
                    magnitude *= magnitude;

                db = 20.0f * std::log10 (juce::jmax (1.0e-5f, magnitude));
            }

            const float x = plot.getX() + (float) px;
            const float y = yForDb (db, plot);

            if (px == 0)
                curve.startNewSubPath (x, y);
            else
                curve.lineTo (x, y);
        }

        juce::Path filled (curve);
        filled.lineTo (plot.getRight(), plot.getBottom());
        filled.lineTo (plot.getX(), plot.getBottom());
        filled.closeSubPath();
        g.setColour (juce::Colour (0xffe7e9ea).withAlpha (on ? 0.12f : 0.04f));
        g.fillPath (filled);
        g.setColour (on ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff4a5158));
        g.strokePath (curve, juce::PathStrokeType (1.5f));

        if (on)
        {
            // The handle, at the cutoff.
            const float hx = plot.getX() + (float) owner.cutKnob->value * plot.getWidth();
            const float hy = juce::jlimit (plot.getY(), plot.getBottom(), yForDb (6.0f * (float) owner.resonanceKnob->value * 2.0f, plot));
            g.setColour (juce::Colour (0xff0c0c0c));
            g.fillEllipse (hx - 5.5f, hy - 5.5f, 11.0f, 11.0f);
            g.setColour (juce::Colour (0xffe7e9ea));
            g.fillEllipse (hx - 3.5f, hy - 3.5f, 7.0f, 7.0f);
        }
        else
        {
            g.setColour (juce::Colour (0xff6e7681));
            g.setFont (juce::FontOptions (12.0f));
            g.drawText ("Off", plot, juce::Justification::centred, false);
        }

        auto labels = getLocalBounds().removeFromBottom (labelH).reduced (4, 0);
        g.setFont (juce::FontOptions (10.5f));
        g.setColour (juce::Colour (0xff9197a1));
        const double hz = cutoffFromKnob (owner.cutKnob->value);
        const auto hzText = hz >= 1000.0 ? juce::String (hz / 1000.0, hz >= 10000.0 ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
        g.drawFittedText (on ? "Cutoff " + hzText + "    Resonance " + juce::String (juce::roundToInt (owner.resonanceKnob->value * 100.0)) + "%"
                             : juce::String ("Filter off"),
                          labels, juce::Justification::centred, 1, 1.0f);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.getNumberOfClicks() >= 2)
        {
            owner.cutKnob->setValue (1.0, true);
            owner.resonanceKnob->setValue (0.0, true);
            dragging = false;
            repaint();
            return;
        }

        // A drag on an off filter turns it on as a low-pass.
        if (! owner.live.filterOn)
            owner.chooseFilter (0);

        dragging = true;
        startCut = owner.cutKnob->value;
        startRes = owner.resonanceKnob->value;
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (! dragging)
            return;

        const float width = juce::jmax (1.0f, (float) getWidth() - 16.0f);
        owner.cutKnob->setValue (juce::jlimit (0.0, 1.0, startCut + (double) event.getDistanceFromDragStartX() / width), true);
        owner.resonanceKnob->setValue (juce::jlimit (0.0, 1.0, startRes - (double) event.getDistanceFromDragStartY() / 120.0), true);
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        dragging = false;
        repaint();
    }

private:
    static constexpr int labelH = 16;

    static float yForDb (float db, juce::Rectangle<float> plot)
    {
        const float top = 18.0f, bottom = -36.0f;
        return plot.getY() + (top - juce::jlimit (bottom, top, db)) / (top - bottom) * plot.getHeight();
    }

    SamplePiano& owner;
    bool dragging = false;
    double startCut = 1.0;
    double startRes = 0.0;
};

namespace
{
// The synced LFO's note values, slowest first: how long one wobble takes.
constexpr int lfoNoteCount = 9;
const char* const lfoNoteNames[lfoNoteCount] = { "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64" };
const double lfoNoteQuarters[lfoNoteCount] = { 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125, 0.0625 };

int lfoNoteIndex (double knob)
{
    return juce::jlimit (0, lfoNoteCount - 1, juce::roundToInt (juce::jlimit (0.0, 1.0, knob) * (lfoNoteCount - 1)));
}

double lfoNoteHz (double knob, double bpm)
{
    const double beat = 60.0 / juce::jlimit (20.0, 300.0, bpm > 0.0 ? bpm : 120.0);
    return 1.0 / (lfoNoteQuarters[lfoNoteIndex (knob)] * beat);
}
} // namespace

SamplePiano::SamplePiano()
{
    setOpaque (true);
    loadButton.setMouseClickGrabsKeyboardFocus (false);
    loadButton.setTooltip ("Load a sample. The piano plays it at the pitch of each key.");
    loadButton.onClick = [this] { chooseSample(); };
    clearButton.setMouseClickGrabsKeyboardFocus (false);
    clearButton.setTooltip ("Take the sample out of the Sampler. Its settings start fresh.");
    clearButton.onClick = [this] { clearSample(); };
    resetButton.setMouseClickGrabsKeyboardFocus (false);
    resetButton.setTooltip ("Put every knob and switch back to where it starts. The sample and its Root stay.");
    resetButton.onClick = [this]
    {
        resetSettings();

        if (onStatus)
            onStatus ("Sampler reset. The sample and its Root stay.");
    };
    powerButton.setClickingTogglesState (true);
    powerButton.setToggleState (true, juce::dontSendNotification);
    powerButton.setMouseClickGrabsKeyboardFocus (false);
    powerButton.setTooltip ("Sampler on or off. Off silences the keys and the main wave shows the clip again.");
    powerButton.onClick = [this] { setOn (powerButton.getToggleState()); };
    loopButton.setClickingTogglesState (true);
    loopButton.setMouseClickGrabsKeyboardFocus (false);
    loopButton.setTooltip ("Loop the sample from the start point.");
    loopButton.onClick = [this] { setLoop (loopButton.getToggleState()); };
    forwardButton.setTooltip ("Forward. The sample plays from the start to the end.");
    reverseButton.setTooltip ("Reverse. The sample plays backwards, from the end to the start.");
    bounceButton.setTooltip ("Back and forth. The sample plays forward to the end, then backwards. With Loop ticked on the wave it keeps going.");
    forwardButton.onClick = [this] { chooseDirection (0); };
    reverseButton.onClick = [this] { chooseDirection (1); };
    bounceButton.onClick = [this] { chooseDirection (2); };
    forwardButton.setToggleState (true, juce::dontSendNotification);
    nameLabel.setFont (juce::FontOptions (13.0f));
    nameLabel.setJustificationType (juce::Justification::centredLeft);
    nameLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    nameLabel.setMinimumHorizontalScale (1.0f);

    const auto makeKnob = [this] (const juce::String& name, double low, double high, double reset, const juce::String& tip)
    {
        auto knob = std::make_unique<Knob>();
        knob->nameText = name;
        knob->minimum = low;
        knob->maximum = high;
        knob->reset = reset;
        knob->value = reset;
        knob->setTooltip (tip);
        addAndMakeVisible (*knob);
        return knob;
    };

    levelKnob = makeKnob ("Level", 0.0, 1.0, 0.8, "How loud the sample is. Drag up or down.");
    levelKnob->doubleClickResets = false;
    // Start and End reach anywhere, so a loop can be a tiny slice of the sample. The handles
    // on the main wave set them most finely.
    startKnob = makeKnob ("Start", 0.0, 0.999, 0.0, "Where the sample starts. Double-click returns to the beginning.");
    endKnob = makeKnob ("End", 0.001, 1.0, 1.0, "Where the sample stops, and where Loop goes back to the start. Double-click returns to the end.");
    tuneKnob = makeKnob ("Tune", -24.0, 24.0, 0.0, "Shift every key, in semitones. Double-click returns to the played note.");
    attackKnob = makeKnob ("Attack", 0.001, 1.0, 0.01, "Fade in, in seconds.");
    decayKnob = makeKnob ("Decay", 0.001, 2.0, 0.12, "Fall from the attack down to sustain, in seconds.");
    sustainKnob = makeKnob ("Sustain", 0.0, 1.0, 0.8, "Level held while the key is down.");
    releaseKnob = makeKnob ("Release", 0.01, 2.0, 0.3, "Fade out after the key is let go, in seconds.");
    fineKnob = makeKnob ("Fine", -100.0, 100.0, 0.0, "Fine tune, in cents. Double-click returns to 0.");
    velocityKnob = makeKnob ("Velocity", 0.0, 1.0, 0.8, "How much softer a soft note plays. 0 plays every note at full level.");
    rootKnob = makeKnob ("Root", 0.0, 127.0, 60.0, "The note the sample plays, so each key sounds its own pitch. It is found when a "
                                                   "sample loads; turn it if the sample is a different note. Double-click returns to the note found.");
    toneKnob = makeKnob ("Tone", 0.0, 1.0, 0.0, "How much darker a soft note sounds, as on a piano: hit harder, it gets brighter. 0 leaves every note as the sample.");
    glideKnob = makeKnob ("Glide", 0.0, 1.0, 0.0, "How long each note slides from the last one played. 0 is off.");
    // Cutoff and LFO speed turn on a sweep that doubles evenly: the knob holds 0 to 1.
    cutKnob = makeKnob ("Cutoff", 0.0, 1.0, 1.0, "Filter cutoff. A low-pass all the way up is open. Double-click opens it.");
    resonanceKnob = makeKnob ("Resonance", 0.0, 1.0, 0.0, "A peak at the cutoff. High settings ring and whistle.");
    filterEnvKnob = makeKnob ("Env", -1.0, 1.0, 0.0, "How far the note's envelope moves the cutoff, up or down, by up to five octaves.");
    keyTrackKnob = makeKnob ("Key track", 0.0, 1.0, 0.0, "Higher notes open the filter further. At 100% the cutoff follows the keys exactly.");
    driveKnob = makeKnob ("Drive", 0.0, 1.0, 0.0, "Warmth and grit before the filter.");
    lfoRateKnob = makeKnob ("Speed", 0.0, 1.0, 0.65, "How fast the LFO moves, from 0.1 to 20 times a second. It restarts on each note.");
    lfoDepthKnob = makeKnob ("Depth", 0.0, 1.0, 0.0, "How far the LFO moves what it is set to: pitch for vibrato, filter for a wah, level for tremolo.");
    const auto percent = [] (double shown) { return juce::String (juce::roundToInt (shown * 100.0)) + "%"; };
    const auto seconds = [] (double shown) { return juce::String (shown, 2) + " s"; };
    levelKnob->format = percent;
    // Finer under 10%, where a short loop sits.
    const auto finePercent = [] (double shown)
    {
        return shown < 0.1 ? juce::String (shown * 100.0, 2) + "%" : juce::String (juce::roundToInt (shown * 100.0)) + "%";
    };
    startKnob->format = finePercent;
    endKnob->format = finePercent;
    tuneKnob->format = [] (double shown) { return juce::String (juce::roundToInt (shown)); };
    attackKnob->format = seconds;
    decayKnob->format = seconds;
    sustainKnob->format = percent;
    releaseKnob->format = seconds;
    fineKnob->format = [] (double shown) { return juce::String (juce::roundToInt (shown)) + " ct"; };
    velocityKnob->format = percent;
    toneKnob->format = percent;
    rootKnob->format = [this] (double shown)
    {
        const int note = juce::roundToInt (shown);
        auto text = juce::String (midiKeyName (note)) + juce::String (note / 12 - 1);
        const int cents = juce::roundToInt (live.rootCents);
        return cents != 0 ? text + (cents > 0 ? " +" : " ") + juce::String (cents) : text;
    };
    glideKnob->format = [] (double shown) { return shown <= 0.001 ? juce::String ("Off") : juce::String (juce::roundToInt (shown * 1000.0)) + " ms"; };
    cutKnob->format = [] (double shown)
    {
        const double hz = cutoffFromKnob (shown);
        return hz >= 1000.0 ? juce::String (hz / 1000.0, hz >= 10000.0 ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
    };
    resonanceKnob->format = percent;
    filterEnvKnob->format = [] (double shown) { return (shown > 0.005 ? "+" : "") + juce::String (juce::roundToInt (shown * 100.0)) + "%"; };
    keyTrackKnob->format = percent;
    driveKnob->format = percent;
    lfoRateKnob->format = [this] (double shown)
    {
        return lfoSyncButton.getToggleState() ? juce::String (lfoNoteNames[lfoNoteIndex (shown)])
                                              : juce::String (lfoFromKnob (shown), 1) + " Hz";
    };
    lfoSyncButton.setMouseClickGrabsKeyboardFocus (false);
    lfoSyncButton.setClickingTogglesState (true);
    lfoSyncButton.setTooltip ("Sync: Speed as a note value at the tempo (1/4, 1/8, 1 bar). Off, Speed is in Hz.");
    lfoSyncButton.setButtonText ("Sync");
    lfoSyncButton.onClick = [this]
    {
        lfoSyncButton.setButtonText ("Sync");
        live = settings();
        saveSettings();
        lfoRateKnob->repaint();
    };
    addAndMakeVisible (lfoSyncButton);
    lfoDepthKnob->format = percent;

    // A knob only changes the settings; writing the sample again on every turn was wasted work.
    const auto commit = [this]
    {
        live = settings();
        saveSettings();

        if (envGraph != nullptr)
            envGraph->repaint();

        if (filterGraph != nullptr)
            filterGraph->repaint();
    };
    levelKnob->onChange = commit;
    startKnob->onChange = commit;
    endKnob->onChange = commit;
    tuneKnob->onChange = commit;
    attackKnob->onChange = commit;
    decayKnob->onChange = commit;
    sustainKnob->onChange = commit;
    releaseKnob->onChange = commit;
    for (auto* knob : { fineKnob.get(), velocityKnob.get(), rootKnob.get(), toneKnob.get(), glideKnob.get(), cutKnob.get(), resonanceKnob.get(),
                        filterEnvKnob.get(), keyTrackKnob.get(), driveKnob.get(), lfoRateKnob.get(), lfoDepthKnob.get() })
        knob->onChange = commit;

    // The choice buttons: each sets its setting, then the row shows which is lit.
    const auto choice = [this] (juce::TextButton& button, const juce::String& tip, std::function<void (Settings&)> apply)
    {
        button.setMouseClickGrabsKeyboardFocus (false);
        button.setTooltip (tip);
        button.onClick = [this, apply]
        {
            apply (live);
            refreshChoices();
            saveSettings();
        };
        addAndMakeVisible (button);
    };

    choice (polyButton, "Poly: notes overlap, up to 32 at once.", [] (Settings& s) { s.voiceMode = 0; });
    choice (monoButton, "Mono: one note at a time. Playing legato slides to the next note without starting it again.",
            [] (Settings& s) { s.voiceMode = 1; });
    static const char* const filterTips[] = { "Low-pass: takes off the top, for darker sounds.", "High-pass: takes off the bottom, for thinner sounds.",
                                              "Band-pass: keeps a band around the cutoff, for telephone and nasal sounds.",
                                              "Notch: takes out a band around the cutoff, for a hollow, phased sound." };

    for (int index = 0; index < 4; ++index)
    {
        filterButtons[index].setMouseClickGrabsKeyboardFocus (false);
        filterButtons[index].setTooltip (juce::String (filterTips[index]) + " Click again to turn the filter off.");
        filterButtons[index].onClick = [this, index] { chooseFilter (index); };
        addAndMakeVisible (filterButtons[index]);
    }

    choice (slopeButtons[0], "A gentle slope: 12 dB an octave.", [] (Settings& s) { s.slope = 0; });
    choice (slopeButtons[1], "A steep slope: 24 dB an octave.", [] (Settings& s) { s.slope = 1; });
    // Vib and Trem turn the LFO on for the pitch or the level; clicking the lit one turns it off.
    // Turned on with Depth at 0 nothing would move, so Depth starts at 30% then.
    const auto lfoChoice = [this] (int index, const juce::String& tip)
    {
        auto& button = lfoButtons[index];
        button.setMouseClickGrabsKeyboardFocus (false);
        button.setTooltip (tip);
        button.onClick = [this, index]
        {
            live.lfoTarget = live.lfoTarget == index ? -1 : index;

            if (live.lfoTarget >= 0 && lfoDepthKnob->value < 0.01)
            {
                lfoDepthKnob->setValue (0.3, false);
                live.lfoDepth = 0.3f;
            }

            refreshChoices();
            saveSettings();
        };
        addAndMakeVisible (button);
    };
    lfoChoice (0, "Vibrato: the LFO wobbles the pitch up and down, like a singer's or a violin's vibrato. Speed is how fast, Depth how far. Click again to turn it off.");
    lfoChoice (1, "The LFO moves the filter's cutoff: a wah.");
    lfoChoice (2, "Tremolo: the LFO pulses the volume louder and quieter, like an amp's tremolo. Speed is how fast, Depth how deep. Click again to turn it off.");
    captions = { "Sample", "Envelope", "LFO" };

    // The envelope and the filter are drawn and dragged; their knobs stay behind them.
    envGraph = std::make_unique<EnvGraph> (*this);
    filterGraph = std::make_unique<FilterGraph> (*this);
    addAndMakeVisible (*envGraph);
    addAndMakeVisible (*filterGraph);

    for (auto* hidden : { attackKnob.get(), decayKnob.get(), sustainKnob.get(), releaseKnob.get(), cutKnob.get(), resonanceKnob.get(),
                          filterEnvKnob.get(), keyTrackKnob.get(), driveKnob.get() })
        hidden->setVisible (false);

    // The Sampler has no filter of its own: the Filter device does that.
    filterGraph->setVisible (false);

    for (auto& button : filterButtons)
        button.setVisible (false);

    for (auto& button : slopeButtons)
        button.setVisible (false);

    lfoButtons[1].setVisible (false);

    downButton.setMouseClickGrabsKeyboardFocus (false);
    upButton.setMouseClickGrabsKeyboardFocus (false);
    downButton.setTooltip ("Move the keyboard down one octave.");
    upButton.setTooltip ("Move the keyboard up one octave.");
    downButton.onClick = [this] { setKeyBase (shownBase() - 12); };
    upButton.onClick = [this] { setKeyBase (shownBase() + 12); };
    startLabel.setFont (juce::FontOptions (15.0f));
    startLabel.setJustificationType (juce::Justification::centred);
    startLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
    startLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    startLabel.setInterceptsMouseClicks (false, false);
    startLabel.setTooltip ("The keyboard's lowest note.");

    sliceButton.setClickingTogglesState (true);
    sliceButton.setMouseClickGrabsKeyboardFocus (false);
    sliceButton.setTooltip ("Slice: cut the sample at its hits, like Slice to Drum Rack. The cuts show on the wave: drag one to "
                            "move it, double-click the wave to add one, right-click one to remove it. To Drums puts each slice on a pad.");
    sliceButton.onClick = [this]
    {
        slicing = sliceButton.getToggleState();

        if (slicing)
            findSlices();
        else
            slices.clear();

        refreshSliceControls();

        if (onSlicesChanged)
            onSlicesChanged();
    };
    sliceModeBox.addItemList ({ "Transients", "Every 1/4", "Every 1/8", "Every 1/16", "8 equal", "16 equal" }, 1);
    sliceModeBox.setSelectedId (1, juce::dontSendNotification);
    sliceModeBox.setTooltip ("How to cut: at each hit, on the beat grid at the tempo, or into equal parts.");
    sliceModeBox.onChange = [this]
    {
        findSlices();
        refreshSliceControls();

        if (onSlicesChanged)
            onSlicesChanged();
    };
    sliceSensitivity.setSliderStyle (juce::Slider::LinearHorizontal);
    sliceSensitivity.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    sliceSensitivity.setRange (0.0, 1.0);
    sliceSensitivity.setValue (0.5, juce::dontSendNotification);
    sliceSensitivity.setDoubleClickReturnValue (true, 0.5);
    sliceSensitivity.setColour (juce::Slider::backgroundColourId, juce::Colour (0xff22282a));
    sliceSensitivity.setColour (juce::Slider::trackColourId, juce::Colour (0xff9197a1));
    sliceSensitivity.setColour (juce::Slider::thumbColourId, juce::Colour (0xffe7e9ea));
    sliceSensitivity.setTooltip ("Sensitivity: right for more slices (quieter hits too), left for only the strong hits.");
    sliceSensitivity.onDragEnd = [this]
    {
        findSlices();
        refreshSliceControls();

        if (onSlicesChanged)
            onSlicesChanged();
    };
    sliceCountLabel.setFont (juce::FontOptions (13.0f));
    sliceCountLabel.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
    sliceDrumsButton.setMouseClickGrabsKeyboardFocus (false);
    sliceDrumsButton.setTooltip ("Put each slice on its own Drum rack pad, from pad 1, as one undo step.");
    sliceDrumsButton.onClick = [this]
    {
        std::shared_ptr<juce::AudioBuffer<float>> sample;
        double rate = 0.0;
        juce::String name;
        float start = 0.0f;

        if (slices.empty() || ! copySample (sample, rate, name, start) || onSliceToDrums == nullptr)
            return;

        onSliceToDrums (sample, rate, name, slices, sliceEnd());
    };
    addAndMakeVisible (sliceButton);

    for (auto* part : std::initializer_list<juce::Component*> { &sliceModeBox, &sliceSensitivity, &sliceCountLabel, &sliceDrumsButton })
        addChildComponent (part);

    addAndMakeVisible (loadButton);
    addAndMakeVisible (clearButton);
    addAndMakeVisible (resetButton);
    addAndMakeVisible (powerButton);
    addAndMakeVisible (nameLabel);
    // Loop is the tick on the main wave, so the Sampler has no button of its own.
    addChildComponent (loopButton);
    addAndMakeVisible (forwardButton);
    addAndMakeVisible (reverseButton);
    addAndMakeVisible (bounceButton);
    addAndMakeVisible (downButton);
    addAndMakeVisible (upButton);
    addAndMakeVisible (startLabel);

    pitchWheel.springs = true;
    pitchWheel.setTooltip ("Pitch wheel. Drag up or down to bend two semitones; it springs back when let go.");
    pitchWheel.get = [this] { return 0.5f + 0.5f * getBend(); };
    pitchWheel.set = [this] (float value) { setBend (value * 2.0f - 1.0f); };
    modWheel.setTooltip ("Mod wheel. Adds vibrato. Double-click returns it to 0.");
    modWheel.get = [this] { return getModWheel(); };
    modWheel.set = [this] (float value) { setModWheel (value); };
    addAndMakeVisible (pitchWheel);
    addAndMakeVisible (modWheel);
    startTimerHz (30);
    refreshName();
    refreshKeyLabel();
}

void SamplePiano::timerCallback()
{
    // The wheels follow a MIDI keyboard's wheels.
    if (isShowing())
    {
        pitchWheel.follow();
        modWheel.follow();
    }
}

float SamplePiano::playPosition() const
{
    juce::SpinLock::ScopedLockType guard (lock);

    if (audio == nullptr || audio->getNumSamples() < 2)
        return -1.0f;

    const Voice* newest = nullptr;

    for (const auto& voice : voices)
        if (voice.on && voice.cursor >= 0.0 && (newest == nullptr || voice.age > newest->age))
            newest = &voice;

    if (newest == nullptr)
        return -1.0f;

    return juce::jlimit (0.0f, 1.0f, (float) (newest->cursor / (double) audio->getNumSamples()));
}

bool SamplePiano::playClock (float& position, double& perSecond, double& stampMs) const
{
    juce::SpinLock::ScopedLockType guard (lock);

    if (clockPosition < 0.0f || clockStampMs <= 0.0)
        return false;

    position = clockPosition;
    perSecond = clockPerSecond;
    stampMs = clockStampMs;
    return true;
}

void SamplePiano::setLoop (bool on)
{
    loopButton.setToggleState (on, juce::dontSendNotification);

    if (live.loop == on)
        return;

    live.loop = on;
    saveSettings();

    if (onSampleChanged)
        onSampleChanged();
}

void SamplePiano::chooseDirection (int direction)
{
    live.reverse = direction == 1;
    live.bounce = direction == 2;
    forwardButton.setToggleState (direction == 0, juce::dontSendNotification);
    reverseButton.setToggleState (direction == 1, juce::dontSendNotification);
    bounceButton.setToggleState (direction == 2, juce::dontSendNotification);
    saveSettings();
}

void SamplePiano::setDirectionIcons (const juce::Image& forward, const juce::Image& reverse, const juce::Image& bounce)
{
    forwardButton.setIcon (forward);
    reverseButton.setIcon (reverse);
    bounceButton.setIcon (bounce);
}

void SamplePiano::setKeyBase (int note)
{
    note = juce::jlimit (0, topKeyBase(), (note / 12) * 12);

    if (note == shownBase())
        return;

    if (mouseNote >= 0)
    {
        noteOff (mouseNote);
        mouseNote = -1;
    }

    keyBase = note;
    refreshKeyLabel();
    saveSettings();
    repaint();
}

void SamplePiano::refreshKeyLabel()
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int base = shownBase();
    startLabel.setText (juce::String (names[base % 12]) + juce::String (base / 12 - 1), juce::dontSendNotification);
    downButton.setEnabled (base > 0);
    upButton.setEnabled (base < topKeyBase());
}

SamplePiano::~SamplePiano() = default;

void SamplePiano::setStorage (const juce::File& folder) { storage = folder; }

void SamplePiano::setFormatManager (juce::AudioFormatManager* next) { formats = next; }

SamplePiano::Settings SamplePiano::settings() const
{
    Settings next = live;
    next.level = (float) juce::jlimit (0.0, 1.0, levelKnob->value);
    next.start = (float) juce::jlimit (0.0, 0.999, startKnob->value);
    // The end stays a little after the start, so there is always something to play.
    next.end = (float) juce::jlimit (juce::jmin (1.0, (double) next.start + 0.0005), 1.0, endKnob->value);
    next.tune = juce::roundToInt (tuneKnob->value);
    next.attack = (float) juce::jlimit (0.001, 1.0, attackKnob->value);
    next.decay = (float) juce::jlimit (0.001, 2.0, decayKnob->value);
    next.sustain = (float) juce::jlimit (0.0, 1.0, sustainKnob->value);
    next.release = (float) juce::jlimit (0.01, 2.0, releaseKnob->value);
    next.fine = (float) juce::jlimit (-100.0, 100.0, fineKnob->value);
    next.velocity = (float) juce::jlimit (0.0, 1.0, velocityKnob->value);
    next.tone = (float) juce::jlimit (0.0, 1.0, toneKnob->value);
    next.root = juce::jlimit (0, 127, juce::roundToInt (rootKnob->value));
    next.glide = (float) juce::jlimit (0.0, 1.0, glideKnob->value);
    next.cutoff = (float) cutoffFromKnob (cutKnob->value);
    next.resonance = (float) juce::jlimit (0.0, 1.0, resonanceKnob->value);
    next.filterEnv = (float) juce::jlimit (-1.0, 1.0, filterEnvKnob->value);
    next.keyTrack = (float) juce::jlimit (0.0, 1.0, keyTrackKnob->value);
    next.drive = (float) juce::jlimit (0.0, 1.0, driveKnob->value);
    next.lfoRate = (float) lfoFromKnob (lfoRateKnob->value);
    next.lfoNote = (float) juce::jlimit (0.0, 1.0, lfoRateKnob->value);
    next.lfoSync = lfoSyncButton.getToggleState();
    next.lfoDepth = (float) juce::jlimit (0.0, 1.0, lfoDepthKnob->value);
    next.loop = loopButton.getToggleState();
    next.reverse = reverseButton.getToggleState();
    next.bounce = bounceButton.getToggleState();
    return next;
}

bool SamplePiano::copySample (std::shared_ptr<juce::AudioBuffer<float>>& sample, double& rate, juce::String& name, float& start)
{
    juce::SpinLock::ScopedLockType guard (lock);

    if (audio == nullptr || audio->getNumSamples() < 2 || fileRate < 1000.0)
        return false;

    sample = audio;
    rate = fileRate;
    name = sampleName;
    start = live.start;
    return true;
}

void SamplePiano::setStartPoint (float start)
{
    startKnob->setValue (juce::jlimit (0.0, 0.999, (double) start), true);
}

float SamplePiano::levelValue() const
{
    return (float) juce::jlimit (0.0, 1.0, levelKnob->value);
}

void SamplePiano::setLevel (float level)
{
    levelKnob->setValue (juce::jlimit (0.0, 1.0, (double) level), true);
}

float SamplePiano::endPoint() const
{
    return (float) juce::jlimit (0.001, 1.0, endKnob->value);
}

void SamplePiano::setEndPoint (float end)
{
    endKnob->setValue (juce::jlimit (0.001, 1.0, (double) end), true);
}

void SamplePiano::setOn (bool on)
{
    if (powered.load() == on)
        return;

    powered.store (on);
    powerButton.setToggleState (on, juce::dontSendNotification);
    powerButton.setButtonText (on ? "On" : "Off");
    live.on = on;
    saveSettings();

    if (onPower)
        onPower (on);
}

int SamplePiano::sliceEnd() const
{
    juce::SpinLock::ScopedLockType guard (lock);
    const int total = audio != nullptr ? audio->getNumSamples() : 0;
    return juce::jlimit (0, total, (int) std::llround ((double) live.end * total));
}

void SamplePiano::findSlices()
{
    std::shared_ptr<juce::AudioBuffer<float>> sample;
    double rate = 0.0;
    juce::String name;
    float start = 0.0f;
    slices.clear();

    if (! slicing || ! copySample (sample, rate, name, start))
        return;

    const int total = sample->getNumSamples();
    const int from = juce::jlimit (0, total - 1, (int) std::llround ((double) start * total));
    const int to = juce::jmax (from + 1, sliceEnd());
    const double bpm = sliceTempo != nullptr ? sliceTempo() : 120.0;

    switch (sliceModeBox.getSelectedId())
    {
        case 2: slices = SliceFinder::grid (from, to, rate, bpm, 1.0); break;
        case 3: slices = SliceFinder::grid (from, to, rate, bpm, 0.5); break;
        case 4: slices = SliceFinder::grid (from, to, rate, bpm, 0.25); break;
        case 5: slices = SliceFinder::equal (from, to, 8); break;
        case 6: slices = SliceFinder::equal (from, to, 16); break;
        default: slices = SliceFinder::transients (*sample, rate, from, to, (float) sliceSensitivity.getValue()); break;
    }
}

void SamplePiano::setSlicePoints (std::vector<int> next)
{
    slices = std::move (next);
    refreshSliceControls();
}

void SamplePiano::refreshSliceControls()
{
    sliceButton.setToggleState (slicing, juce::dontSendNotification);
    sliceModeBox.setVisible (slicing);
    sliceSensitivity.setVisible (slicing && sliceModeBox.getSelectedId() == 1);
    sliceCountLabel.setVisible (slicing);
    sliceDrumsButton.setVisible (slicing);
    const int count = (int) slices.size();
    sliceCountLabel.setText (juce::String (count) + (count == 1 ? " slice" : " slices"), juce::dontSendNotification);
    sliceDrumsButton.setEnabled (count > 0);
}

void SamplePiano::refreshName()
{
    if (onSampleChanged)
        onSampleChanged();

    const bool loaded = audio != nullptr && sampleName.isNotEmpty();
    nameLabel.setText (loaded ? sampleName : "Drop a sample", juce::dontSendNotification);
    nameLabel.setColour (juce::Label::textColourId, loaded ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff9197a1));
}

void SamplePiano::load()
{
    if (storage == juce::File() || formats == nullptr)
        return;

    const auto jsonFile = storage.getChildFile ("sampler.json");

    if (jsonFile.existsAsFile())
    {
        const auto parsed = juce::JSON::parse (jsonFile);
        const auto* object = parsed.getDynamicObject();

        if (object != nullptr)
        {
            if (object->hasProperty ("level"))
                live.level = (float) juce::jlimit (0.0, 1.0, (double) object->getProperty ("level"));

            if (object->hasProperty ("start"))
                live.start = (float) juce::jlimit (0.0, 0.999, (double) object->getProperty ("start"));

            if (object->hasProperty ("end"))
                live.end = (float) juce::jlimit (0.001, 1.0, (double) object->getProperty ("end"));

            if (object->hasProperty ("on"))
                live.on = (bool) object->getProperty ("on");

            if (object->hasProperty ("tune"))
                live.tune = juce::jlimit (-24, 24, (int) object->getProperty ("tune"));

            if (object->hasProperty ("attack"))
                live.attack = (float) juce::jlimit (0.001, 1.0, (double) object->getProperty ("attack"));

            if (object->hasProperty ("decay"))
                live.decay = (float) juce::jlimit (0.001, 2.0, (double) object->getProperty ("decay"));

            if (object->hasProperty ("sustain"))
                live.sustain = (float) juce::jlimit (0.0, 1.0, (double) object->getProperty ("sustain"));

            if (object->hasProperty ("release"))
                live.release = (float) juce::jlimit (0.01, 2.0, (double) object->getProperty ("release"));

            if (object->hasProperty ("cutoff"))
                live.cutoff = (float) juce::jlimit (20.0, 20000.0, (double) object->getProperty ("cutoff"));

            // Saved before the filter's types: Angle 0 was off, and higher was a steeper low-pass.
            if (object->hasProperty ("angle") && ! object->hasProperty ("filterType"))
            {
                const double angle = (double) object->getProperty ("angle");

                if (angle <= 0.001)
                    live.cutoff = 20000.0f;
                else
                    live.slope = angle > 0.5 ? 1 : 0;
            }

            const auto real = [object] (const char* name, float current, float low, float high)
            {
                return object->hasProperty (name) ? (float) juce::jlimit ((double) low, (double) high, (double) object->getProperty (name)) : current;
            };
            const auto whole = [object] (const char* name, int current, int low, int high)
            {
                return object->hasProperty (name) ? juce::jlimit (low, high, (int) object->getProperty (name)) : current;
            };
            live.fine = real ("fine", live.fine, -100.0f, 100.0f);
            live.velocity = real ("velocity", live.velocity, 0.0f, 1.0f);
            live.tone = real ("tone", live.tone, 0.0f, 1.0f);
            live.root = whole ("root", live.root, 0, 127);
            live.rootCents = real ("rootCents", live.rootCents, -50.0f, 50.0f);
            live.voiceMode = whole ("voiceMode", live.voiceMode, 0, 1);
            live.glide = real ("glide", live.glide, 0.0f, 1.0f);
            live.filterType = whole ("filterType", live.filterType, 0, 3);
            live.resonance = real ("resonance", live.resonance, 0.0f, 1.0f);
            // Saved before the filter could be off: it counts as on if it was doing anything.
            // The Sampler's own filter and drive were taken out (the Filter device filters), so
            // a sound saved with them plays clean, and an LFO that moved the filter moves the pitch.
            live.filterOn = false;
            live.slope = whole ("slope", live.slope, 0, 1);
            live.resonance = real ("resonance", live.resonance, 0.0f, 1.0f);
            live.filterEnv = real ("filterEnv", live.filterEnv, -1.0f, 1.0f);
            live.keyTrack = real ("keyTrack", live.keyTrack, 0.0f, 1.0f);
            live.drive = real ("drive", live.drive, 0.0f, 1.0f);
            live.lfoRate = real ("lfoRate", live.lfoRate, 0.1f, 20.0f);
            live.lfoDepth = real ("lfoDepth", live.lfoDepth, 0.0f, 1.0f);
            live.lfoTarget = whole ("lfoTarget", live.lfoTarget, -1, 2);
            live.lfoSync = object->hasProperty ("lfoSync") && (bool) object->getProperty ("lfoSync");
            live.drive = 0.0f;

            if (live.lfoTarget == 1)
                live.lfoTarget = 0;

            // Saved before Vib and Trem could be off: with no Depth the LFO did nothing.
            if (live.lfoTarget >= 0 && live.lfoDepth < 0.001f)
                live.lfoTarget = -1;

            live.loop = object->hasProperty ("loop") && (bool) object->getProperty ("loop");
            live.reverse = object->hasProperty ("reverse") && (bool) object->getProperty ("reverse");
            live.bounce = ! live.reverse && object->hasProperty ("bounce") && (bool) object->getProperty ("bounce");
            sampleName = object->getProperty ("name").toString();

            if (object->hasProperty ("keyBase"))
                keyBase = juce::jlimit (0, 128 - keySpan, ((int) object->getProperty ("keyBase") / 12) * 12);
        }
    }

    const auto file = storage.getChildFile ("sample.wav");

    if (file.existsAsFile())
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats->createReaderFor (file));

        if (reader != nullptr && reader->lengthInSamples > 0 && reader->sampleRate >= 1000.0)
        {
            const int count = (int) juce::jmin (reader->lengthInSamples, (juce::int64) std::llround (reader->sampleRate * 30.0));
            auto buffer = std::make_shared<juce::AudioBuffer<float>> ((int) reader->numChannels, count);

            if (reader->read (buffer.get(), 0, count, 0, true, true))
            {
                auto levels = buildOctaves (*buffer);
                juce::SpinLock::ScopedLockType guard (lock);
                audio = std::move (buffer);
                octaves = std::move (levels);
                fileRate = reader->sampleRate;
            }
        }
    }

    showSettings();
}

void SamplePiano::showSettings()
{
    levelKnob->setValue (live.level, false);
    startKnob->setValue (live.start, false);
    endKnob->setValue (live.end, false);
    powered.store (live.on);
    powerButton.setToggleState (live.on, juce::dontSendNotification);
    powerButton.setButtonText (live.on ? "On" : "Off");
    tuneKnob->setValue (live.tune, false);
    attackKnob->setValue (live.attack, false);
    decayKnob->setValue (live.decay, false);
    sustainKnob->setValue (live.sustain, false);
    releaseKnob->setValue (live.release, false);
    fineKnob->setValue (live.fine, false);
    velocityKnob->setValue (live.velocity, false);
    toneKnob->setValue (live.tone, false);
    rootKnob->reset = live.root;
    rootKnob->setValue (live.root, false);
    glideKnob->setValue (live.glide, false);
    cutKnob->setValue (knobFromCutoff (live.cutoff), false);
    resonanceKnob->setValue (live.resonance, false);
    filterEnvKnob->setValue (live.filterEnv, false);
    keyTrackKnob->setValue (live.keyTrack, false);
    driveKnob->setValue (live.drive, false);
    lfoSyncButton.setToggleState (live.lfoSync, juce::dontSendNotification);
    lfoSyncButton.setButtonText ("Sync");
    lfoRateKnob->setValue (knobFromLfo (live.lfoRate), false);
    lfoDepthKnob->setValue (live.lfoDepth, false);
    refreshChoices();
    loopButton.setToggleState (live.loop, juce::dontSendNotification);
    forwardButton.setToggleState (! live.reverse && ! live.bounce, juce::dontSendNotification);
    reverseButton.setToggleState (live.reverse, juce::dontSendNotification);
    bounceButton.setToggleState (live.bounce, juce::dontSendNotification);
    refreshName();
    refreshKeyLabel();
    repaint();
}

void SamplePiano::save()
{
    if (storage == juce::File())
        return;

    saveSettings();
    const auto file = storage.getChildFile ("sample.wav");
    std::shared_ptr<juce::AudioBuffer<float>> copy;
    double rate = 0.0;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        copy = audio;
        rate = fileRate;
    }

    if (copy == nullptr)
    {
        file.deleteFile();
        return;
    }

    juce::String error;
    writeWavFile (file, *copy, rate, 32, {}, error);
}

void SamplePiano::saveSettings()
{
    if (storage == juce::File())
        return;

    live = settings();

    if (onSampleChanged)
        onSampleChanged();

    storage.createDirectory();
    auto* object = new juce::DynamicObject();
    object->setProperty ("level", live.level);
    object->setProperty ("start", live.start);
    object->setProperty ("end", live.end);
    object->setProperty ("on", live.on);
    object->setProperty ("tune", live.tune);
    object->setProperty ("attack", live.attack);
    object->setProperty ("decay", live.decay);
    object->setProperty ("sustain", live.sustain);
    object->setProperty ("release", live.release);
    object->setProperty ("cutoff", live.cutoff);
    object->setProperty ("fine", live.fine);
    object->setProperty ("velocity", live.velocity);
    object->setProperty ("tone", live.tone);
    object->setProperty ("root", live.root);
    object->setProperty ("rootCents", live.rootCents);
    object->setProperty ("voiceMode", live.voiceMode);
    object->setProperty ("glide", live.glide);
    object->setProperty ("filterOn", live.filterOn);
    object->setProperty ("filterType", live.filterType);
    object->setProperty ("slope", live.slope);
    object->setProperty ("resonance", live.resonance);
    object->setProperty ("filterEnv", live.filterEnv);
    object->setProperty ("keyTrack", live.keyTrack);
    object->setProperty ("drive", live.drive);
    object->setProperty ("lfoRate", live.lfoRate);
    object->setProperty ("lfoSync", live.lfoSync);
    object->setProperty ("lfoDepth", live.lfoDepth);
    object->setProperty ("lfoTarget", live.lfoTarget);
    object->setProperty ("loop", live.loop);
    object->setProperty ("reverse", live.reverse);
    object->setProperty ("bounce", live.bounce);
    object->setProperty ("name", sampleName);
    object->setProperty ("keyBase", keyBase);
    storage.getChildFile ("sampler.json").replaceWithText (juce::JSON::toString (juce::var (object)));
}

bool SamplePiano::assignFile (const juce::File& file, juce::String& error)
{
    if (formats == nullptr || ! file.existsAsFile())
    {
        error = "Drop a sound file on the sampler.";
        return false;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formats->createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate < 1000.0 || reader->numChannels <= 0)
    {
        error = "That sample could not be read.";
        return false;
    }

    if (reader->lengthInSamples > (juce::int64) std::llround (reader->sampleRate * 30.0))
    {
        error = "That sample is longer than 30 seconds.";
        return false;
    }

    const int count = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> buffer ((int) reader->numChannels, count);

    if (! reader->read (&buffer, 0, count, 0, true, true))
    {
        error = "That sample could not be read.";
        return false;
    }

    assignAudio (buffer, reader->sampleRate, file.getFileNameWithoutExtension());
    return true;
}

void SamplePiano::assignAudio (const juce::AudioBuffer<float>& incoming, double sampleRate, const juce::String& name)
{
    if (incoming.getNumSamples() <= 0 || incoming.getNumChannels() <= 0 || sampleRate < 1000.0)
        return;

    auto copy = std::make_shared<juce::AudioBuffer<float>> (incoming);
    auto levels = buildOctaves (*copy);

    {
        juce::SpinLock::ScopedLockType guard (lock);
        audio = std::move (copy);
        octaves = std::move (levels);
        fileRate = sampleRate;
    }

    sampleName = name;
    refreshName();
    // A new sample starts from fresh settings, not the last sample's.
    resetSettings();
    findRoot();
    save();
}

void SamplePiano::clearSample()
{
    {
        juce::SpinLock::ScopedLockType guard (lock);
        for (auto& voice : voices)
            voice.on = false;

        audio = nullptr;
        octaves.clear();
    }

    sampleName = {};
    resetSettings();
    refreshName();
    save();

    if (onStatus)
        onStatus ("Sampler cleared.");
}

void SamplePiano::resetSettings()
{
    Settings fresh;
    fresh.on = live.on;
    fresh.root = live.root;
    fresh.rootCents = live.rootCents;
    live = fresh;
    showSettings();
    live = settings();
    saveSettings();
    repaint();
}

// A melodic sample's note, read as the Note Grabber reads one line. Drums, noise, or a
// sample that changes note leave Root where it was.
void SamplePiano::findRoot()
{
    std::shared_ptr<juce::AudioBuffer<float>> sample;
    double rate = 0.0;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        sample = audio;
        rate = fileRate;
    }

    if (sample == nullptr || rate < 1000.0)
        return;

    // From the Start point, where the keys play from.
    const int from = juce::jlimit (0, sample->getNumSamples() - 1, (int) (live.start * sample->getNumSamples()));
    juce::AudioBuffer<float> played (sample->getNumChannels(), sample->getNumSamples() - from);

    for (int channel = 0; channel < played.getNumChannels(); ++channel)
        played.copyFrom (channel, 0, *sample, channel, from, played.getNumSamples());

    int best = 60;
    double cents = 0.0;

    if (! NoteGrab::findRoot (played, rate, best, cents))
    {
        if (onStatus)
            onStatus ("Sampler loaded " + sampleName + ". No single note found, so Root stays " + rootKnob->format (live.root) + ".");

        return;
    }

    live.root = best;
    live.rootCents = (float) cents;
    rootKnob->reset = best;
    rootKnob->setValue (best, false);
    live = settings();

    if (onStatus)
        onStatus ("Sampler loaded " + sampleName + ". It plays " + rootKnob->format (best)
                  + (std::abs (live.rootCents) >= 1.0f ? " cents" : "") + ", so each key now sounds its own note.");
}

void SamplePiano::chooseSample()
{
    if (choosing)
        return;

    choosing = true;
    chooser = std::make_shared<juce::FileChooser> ("Load a sample", juce::File(),
                                                    "*.wav;*.aiff;*.aif;*.flac;*.ogg;*.mp3;*.opus");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                           [safe = juce::Component::SafePointer<SamplePiano> (this), holder = chooser] (const juce::FileChooser& dialog)
    {
        juce::ignoreUnused (holder);

        if (safe != nullptr)
            safe->choosing = false;

        const auto file = dialog.getResult();

        if (safe == nullptr || ! file.existsAsFile())
            return;

        juce::String error;

        if (! safe->assignFile (file, error) && error.isNotEmpty() && safe->onStatus)
            safe->onStatus (error);
    });
}

void SamplePiano::startVoice (int note, float velocity, bool fromArp, bool fromRoll)
{
    note = juce::jlimit (0, 127, note);
    int& last = lastNote[fromRoll ? 1 : 0];
    const double from = live.glide > 0.001f && last >= 0 ? (double) last : (double) note;
    last = note;

    // Mono: one voice at a time. Played legato, the held voice moves to the new note.
    // The roll's notes each start the sample again, or a run of them fades with the first.
    if (live.voiceMode == 1)
    {
        for (auto& voice : voices)
            if (! fromRoll && voice.on && voice.held && voice.fromRoll == fromRoll)
            {
                voice.note = note;
                voice.arp = fromArp;
                voice.velocity = juce::jlimit (0.0f, 1.0f, velocity);
                voice.age = ++ageClock;

                if (live.glide <= 0.001f)
                    voice.pitch = note;

                return;
            }

        for (auto& voice : voices)
            if (voice.on && voice.fromRoll == fromRoll)
            {
                voice.held = false;
                voice.stage = 3;
            }
    }

    // A key played again while the pedal holds it: the ringing note lets go, as a piano's
    // string is struck again rather than doubled.
    if (! fromRoll)
        for (auto& voice : voices)
            if (voice.on && voice.pedalled && voice.note == note)
            {
                voice.pedalled = false;
                voice.held = false;
                voice.stage = 3;
            }

    // With every voice busy, a note fading out gives way before one still held. Many
    // short notes, as from the Note Grabber, filled the voices with their tails, and the
    // next note cut off a held one, so a note went quiet partway through.
    Voice* free = nullptr;
    Voice* oldest[2][2] {};   // [held][same source]

    for (auto& voice : voices)
    {
        if (! voice.on)
        {
            free = &voice;
            break;
        }

        auto*& pick = oldest[voice.held && ! voice.pedalled ? 1 : 0][voice.fromRoll == fromRoll ? 1 : 0];

        if (pick == nullptr || voice.age < pick->age)
            pick = &voice;
    }

    Voice* slot = free;

    for (auto* choice : { oldest[0][1], oldest[0][0], oldest[1][1], oldest[1][0] })
        if (slot == nullptr)
            slot = choice;

    if (slot == nullptr)
        slot = &voices[0];

    *slot = {};
    slot->on = true;
    slot->held = true;
    slot->arp = fromArp;
    slot->fromRoll = fromRoll;
    slot->note = note;
    slot->pitch = from;
    slot->velocity = juce::jlimit (0.0f, 1.0f, velocity);
    slot->age = ++ageClock;
    slot->stage = 0;
}

void SamplePiano::releaseVoice (int note)
{
    for (auto& voice : voices)
        if (voice.on && voice.held && ! voice.fromRoll && voice.note == note && ! voice.pedalled)
        {
            // With the pedal down the note rings on until the pedal comes up.
            if (pedalDown && ! voice.arp)
            {
                voice.pedalled = true;
                continue;
            }

            voice.held = false;
            voice.stage = 3;
        }
}

void SamplePiano::setSustainPedal (bool down)
{
    juce::SpinLock::ScopedLockType guard (lock);

    if (pedalDown == down)
        return;

    pedalDown = down;

    if (down)
        return;

    for (auto& voice : voices)
        if (voice.on && voice.pedalled)
        {
            voice.pedalled = false;
            voice.held = false;
            voice.stage = 3;
        }
}

void SamplePiano::rollNote (int note, float velocity, bool down)
{
    if (note < 0 || note > 127)
        return;

    juce::SpinLock::ScopedLockType guard (lock);

    // With the Piano roll's arp on, the roll's notes are held for it to step through, as keys are.
    const bool arpTakes = arpEnabled && arpRoll;

    if (arpTakes || rollLatched[note])
    {
        if (down && arpTakes)
        {
            arpLatched[note] = true;
            arpLatchVel[note] = juce::jlimit (0.0f, 1.0f, velocity);
            rollLatched[note] = true;
            return;
        }

        if (! down)
        {
            rollLatched[note] = false;
            arpLatched[note] = false;

            if (arpNote == note)
            {
                releaseVoice (note);
                arpNote = -1;
            }

            return;
        }
    }

    if (down)
        startVoice (note, velocity, false, true);
    else
    {
        for (auto& voice : voices)
            if (voice.on && voice.held && voice.fromRoll && voice.note == note)
            {
                voice.held = false;
                voice.stage = 3;
            }
    }
}

void SamplePiano::releaseRoll()
{
    juce::SpinLock::ScopedLockType guard (lock);

    // Notes the roll was holding for the arp let go too.
    for (int note = 0; note < 128; ++note)
    {
        if (! rollLatched[note])
            continue;

        rollLatched[note] = false;
        arpLatched[note] = false;

        if (arpNote == note)
        {
            releaseVoice (note);
            arpNote = -1;
        }
    }

    for (auto& voice : voices)
        if (voice.on && voice.fromRoll)
        {
            voice.held = false;
            voice.stage = 3;
        }
}

bool SamplePiano::hasAudio()
{
    juce::SpinLock::ScopedLockType guard (lock);
    return audio != nullptr && audio->getNumSamples() >= 2 && fileRate >= 1000.0;
}

void SamplePiano::noteOn (int note, float velocity)
{
    if (note < 0 || note > 127)
        return;

    if (auto* map = liveMap.load())
    {
        int sounding[LiveNoteMap::maxNotes] {};
        int stopping[LiveNoteMap::maxNotes] {};
        int stopCount = 0;
        const int count = map->press (note, sounding, stopping, &stopCount);

        for (int index = 0; index < stopCount; ++index)
            stopLive (stopping[index]);

        for (int index = 0; index < count; ++index)
            playLive (sounding[index], velocity);

        return;
    }

    playLive (note, velocity);
}

void SamplePiano::noteOff (int note)
{
    if (note < 0 || note > 127)
        return;

    if (auto* map = liveMap.load())
    {
        int stopping[LiveNoteMap::maxNotes] {};
        const int count = map->release (note, stopping);

        for (int index = 0; index < count; ++index)
            stopLive (stopping[index]);

        return;
    }

    stopLive (note);
}

void SamplePiano::playLive (int note, float velocity)
{
    if (note < 0 || note > 127)
        return;

    bool report = true;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (arpEnabled && arpKeys)
        {
            arpLatched[note] = true;
            arpLatchVel[note] = juce::jlimit (0.0f, 1.0f, velocity);
            report = ! recordArp.load();
        }
        else
            startVoice (note, velocity, false);
    }

    if (report && onLiveNote)
        onLiveNote (note, velocity, true);
}

void SamplePiano::stopLive (int note)
{
    if (note < 0 || note > 127)
        return;

    bool report = true;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (arpEnabled && arpKeys && ! rollLatched[note])
        {
            arpLatched[note] = false;
            report = ! recordArp.load();

            if (arpNote == note)
            {
                releaseVoice (note);
                queueArpEvent (note, 0.0f, false);
                arpNote = -1;
            }
        }
        else
            releaseVoice (note);
    }

    if (report && onLiveNote)
        onLiveNote (note, 0.0f, false);
}

// The lock is held. The events are handed on after it is let go.
void SamplePiano::queueArpEvent (int note, float velocity, bool down)
{
    if (! recordArp.load() || arpEventCount >= (int) std::size (arpEvents))
        return;

    arpEvents[arpEventCount++] = { note, velocity, down };
}

void SamplePiano::setArp (bool enabled, int pattern, int rateIndex, int octaveCount, float gateAmount,
                          bool forKeys, bool forRoll)
{
    juce::SpinLock::ScopedLockType guard (lock);
    arpPattern = juce::jlimit (0, arpPatternCount - 1, pattern);
    arpRate = juce::jlimit (0, arpRateCount - 1, rateIndex);
    arpOctaves = juce::jlimit (1, 4, octaveCount);
    arpGate = juce::jlimit (0.05f, 1.0f, gateAmount);
    enabled = enabled && (forKeys || forRoll);

    if (enabled == arpEnabled && (! enabled || (forKeys == arpKeys && forRoll == arpRoll)))
        return;

    // Taking other notes than before: off first, so the held ones sound as they are, then on.
    if (arpEnabled)
        stopArpLocked();

    arpKeys = forKeys;
    arpRoll = forRoll;

    if (! enabled)
        return;

    for (int index = 0; index < 128; ++index)
    {
        arpLatched[index] = false;
        arpLatchVel[index] = 0.0f;
    }

    // Only the notes this arp takes: keys for the Sampler's, the roll's for the Piano roll's.
    const auto takes = [this] (const Voice& voice) { return voice.fromRoll ? arpRoll : arpKeys; };

    for (const auto& voice : voices)
        if (voice.on && voice.held && takes (voice) && voice.note >= 0 && voice.note < 128)
        {
            arpLatched[voice.note] = true;
            arpLatchVel[voice.note] = voice.velocity > 0.001f ? voice.velocity : 0.85f;
            rollLatched[voice.note] = voice.fromRoll;
        }

    for (auto& voice : voices)
        if (voice.on && takes (voice))
        {
            voice.arp = true;
            voice.held = false;
            voice.stage = 3;
        }

    arpNote = -1;
    arpWant = -1;
    arpStep = 0;
    arpInto = 0.0;
    arpEnabled = true;
}

// The lock is held.
void SamplePiano::stopArpLocked()
{
    arpEnabled = false;

    if (arpNote >= 0)
    {
        releaseVoice (arpNote);
        arpNote = -1;
    }

    // Held notes sound again as they are; the roll's stay the roll's, so it can let them go.
    for (int index = 0; index < 128; ++index)
        if (arpLatched[index])
            startVoice (index, arpLatchVel[index] > 0.001f ? arpLatchVel[index] : 0.85f, false, rollLatched[index]);

    for (int index = 0; index < 128; ++index)
        arpLatched[index] = rollLatched[index] = false;
}

void SamplePiano::stepArp (double sampleRate, double bpm)
{
    if (! arpEnabled)
        return;

    int base[128];
    int count = 0;

    for (int index = 0; index < 128; ++index)
        if (arpLatched[index])
            base[count++] = index;

    const double tempo = juce::jlimit (20.0, 300.0, bpm);
    const double stepLen = juce::jmax (1.0, sampleRate * arpStepBeats (arpRate) * 60.0 / tempo);
    const double gateLen = stepLen * (double) juce::jlimit (0.05f, 1.0f, arpGate);

    if (count <= 0)
    {
        if (arpNote >= 0)
        {
            releaseVoice (arpNote);
            queueArpEvent (arpNote, 0.0f, false);
            arpNote = -1;
        }

        arpWant = -1;
        arpInto += 1.0;
        return;
    }

    bool fresh = arpWant < 0;

    // The arp's first note while the sequencer, roll or metronome runs lands on their grid:
    // the step is taken up where the shared clock is inside it.
    if (fresh && arpNote < 0 && TempoClock::running.load() != 0)
        arpInto = TempoClock::phaseIn (arpStepBeats (arpRate), (double) arpBlockIndex, sampleRate, tempo) * stepLen;

    if (arpInto >= stepLen)
    {
        arpInto = 0.0;
        ++arpStep;
        fresh = true;

        if (arpNote >= 0)
        {
            releaseVoice (arpNote);
            queueArpEvent (arpNote, 0.0f, false);
            arpNote = -1;
        }
    }

    if (fresh)
        arpWant = juce::jlimit (0, 127, arpChoose (arpPattern, arpOctaves, arpStep, arpRng, base, count));

    const bool open = arpInto < gateLen && ! arpRestAt (arpPattern, arpStep);

    if (open && arpNote != arpWant)
    {
        float vel = 0.85f;

        for (int index = 0; index < count; ++index)
            if (base[index] <= arpWant)
                vel = arpLatchVel[base[index]];

        if (arpNote >= 0)
        {
            releaseVoice (arpNote);
            queueArpEvent (arpNote, 0.0f, false);
        }

        startVoice (arpWant, vel, true);
        queueArpEvent (arpWant, vel, true);
        arpNote = arpWant;
    }
    else if (! open && arpNote >= 0)
    {
        releaseVoice (arpNote);
        queueArpEvent (arpNote, 0.0f, false);
        arpNote = -1;
    }

    arpInto += 1.0;
}

void SamplePiano::setBusGain (float gain)
{
    busGain.store (juce::jlimit (0.0f, 2.0f, gain)); // up to +6 dB from the mixer
}

SamplePiano::VoiceEnv SamplePiano::makeEnv (const Settings& sound, double deviceRate, int length) const
{
    VoiceEnv env;
    const auto stepFor = [deviceRate] (double seconds)
    {
        return (float) (1.0 - std::exp (-1.0 / (juce::jmax (0.001, seconds) * deviceRate)));
    };
    env.attackStep = stepFor (sound.attack);
    env.decayStep = stepFor (sound.decay);
    env.releaseStep = stepFor (sound.release);
    env.arpReleaseStep = stepFor (0.008);
    const float cutoff = juce::jlimit (80.0f, (float) (deviceRate * 0.45), sound.cutoff);
    env.pole = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * (double) cutoff / deviceRate));
    env.poles = 0;   // the voice's own filter does the work now
    env.length = length;
    env.startPos = (double) sound.start * juce::jmax (0.0, (double) length - 1.0);
    env.endPos = juce::jlimit (juce::jmin ((double) length, env.startPos + 1.0), (double) length,
                               (double) sound.end * (double) length);
    return env;
}

SamplePiano::Octaves SamplePiano::buildOctaves (const juce::AudioBuffer<float>& source)
{
    // A windowed-sinc low-pass at a quarter of the rate, then every second sample.
    constexpr int taps = 31;
    constexpr int half = taps / 2;
    float kernel[taps];
    float sum = 0.0f;

    for (int i = 0; i < taps; ++i)
    {
        const double x = (double) (i - half);
        const double sinc = x == 0.0 ? 0.5 : std::sin (juce::MathConstants<double>::pi * 0.5 * x) / (juce::MathConstants<double>::pi * x);
        const double window = 0.42 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / (taps - 1))
                            + 0.08 * std::cos (2.0 * juce::MathConstants<double>::twoPi * i / (taps - 1));
        kernel[i] = (float) (sinc * window);
        sum += kernel[i];
    }

    for (auto& value : kernel)
        value /= sum;

    Octaves levels;
    const juce::AudioBuffer<float>* from = &source;

    for (int level = 0; level < 5 && from->getNumSamples() >= 256; ++level)
    {
        const int length = from->getNumSamples() / 2;
        auto next = std::make_shared<juce::AudioBuffer<float>> (from->getNumChannels(), length);

        for (int channel = 0; channel < from->getNumChannels(); ++channel)
        {
            const float* in = from->getReadPointer (channel);
            float* out = next->getWritePointer (channel);
            const int inLength = from->getNumSamples();

            for (int i = 0; i < length; ++i)
            {
                const int centre = i * 2;
                float acc = 0.0f;

                for (int k = 0; k < taps; ++k)
                {
                    const int at = juce::jlimit (0, inLength - 1, centre + k - half);
                    acc += in[at] * kernel[k];
                }

                out[i] = acc;
            }
        }

        levels.push_back (next);
        from = levels.back().get();
    }

    return levels;
}

float SamplePiano::advanceVoice (Voice& voice, const Settings& sound, const juce::AudioBuffer<float>& clip, const Octaves& levels,
                                  double sourceRate, double deviceRate, const VoiceEnv& env) const
{
    if (! voice.held && voice.stage != 3)
        voice.stage = 3;

    if (voice.stage == 0)
    {
        voice.envelope += (1.0f - voice.envelope) * env.attackStep;

        if (voice.envelope >= 0.98f)
            voice.stage = 1;
    }
    else if (voice.stage == 1)
    {
        voice.envelope += (sound.sustain - voice.envelope) * env.decayStep;

        if (std::abs (voice.envelope - sound.sustain) < 0.02f)
            voice.stage = 2;
    }
    else if (voice.stage == 2)
        voice.envelope += (sound.sustain - voice.envelope) * env.decayStep;
    else
    {
        voice.envelope += (0.0f - voice.envelope) * (voice.arp ? env.arpReleaseStep : env.releaseStep);

        if (voice.envelope < 0.001f)
        {
            voice.on = false;
            return 0.0f;
        }
    }

    if (voice.cursor < 0.0)
    {
        voice.cursor = sound.reverse ? env.endPos - 1.0 : env.startPos;
        voice.backward = sound.reverse;
    }

    const double endPos = env.endPos - 1.0;

    if (sound.bounce)
    {
        // Back and forth: turn at the end, and at the start too while looping.
        if (! voice.backward && voice.cursor >= endPos)
        {
            voice.backward = true;
            voice.cursor = juce::jmax (env.startPos, endPos - (voice.cursor - endPos));
        }
        else if (voice.backward && voice.cursor < env.startPos)
        {
            if (! sound.loop)
            {
                voice.on = false;
                return 0.0f;
            }

            voice.backward = false;
            voice.cursor = juce::jmin (endPos, env.startPos + (env.startPos - voice.cursor));
        }
    }
    else if (sound.reverse)
    {
        if (voice.cursor < env.startPos)
        {
            if (! sound.loop)
            {
                voice.on = false;
                return 0.0f;
            }

            // Past the crossfaded stretch at the end, which the fade already played.
            const double loopSpan = env.endPos - env.startPos;
            const double loopSeam = loopSpan > 64.0 ? juce::jmin (sourceRate * 0.012, loopSpan * 0.25) : 0.0;
            voice.cursor = juce::jmax (env.startPos, endPos - loopSeam - (env.startPos - voice.cursor));
        }
    }
    else if (voice.cursor < env.startPos)
        voice.cursor = env.startPos;

    // The loop's seam is crossfaded: the last stretch before the end fades into the start,
    // so the jump back is silent whatever the wave is doing there. Without Loop the end
    // fades out over a few milliseconds instead of stopping dead.
    const double span = env.endPos - env.startPos;
    const double seam = span > 64.0 ? juce::jmin (sourceRate * 0.012, span * 0.25) : 0.0;
    const double fadeOut = juce::jmax (1.0, sourceRate * 0.003);
    const bool forwardLoop = ! sound.bounce && ! sound.reverse && sound.loop;
    const bool reverseLoop = ! sound.bounce && sound.reverse && sound.loop;

    if (forwardLoop && voice.cursor >= env.endPos)
        voice.cursor = env.startPos + seam + std::fmod (voice.cursor - env.endPos, juce::jmax (1.0, span - seam));

    if (! sound.bounce && ! sound.reverse && voice.cursor >= env.endPos)
    {
        voice.on = false;
        return 0.0f;
    }

    // Above the root the sample is read from a filtered, slower copy, blended between
    // the two nearest so the tone does not jump from one to the next.
    // Glide moves the pitch toward the note; the LFO runs from the note's start.
    if (voice.pitch < -500.0)
        voice.pitch = voice.note;

    if (sound.glide > 0.001f)
        voice.pitch += ((double) voice.note - voice.pitch) * (1.0 - std::exp (-1.0 / ((double) sound.glide * deviceRate * 0.3)));
    else
        voice.pitch = voice.note;

    voice.lfoPhase += (sound.lfoSync ? lfoNoteHz (sound.lfoNote, lfoTempo.load()) : (double) sound.lfoRate) / deviceRate;

    if (voice.lfoPhase >= 1.0)
        voice.lfoPhase -= 1.0;

    const float lfo = sound.lfoDepth > 0.001f ? (float) std::sin (voice.lfoPhase * juce::MathConstants<double>::twoPi) * sound.lfoDepth : 0.0f;
    const double lfoSemis = sound.lfoTarget == 0 ? (double) lfo * 2.0 : 0.0;
    const double ratio = std::pow (2.0, (voice.pitch - sound.root + sound.tune + (sound.fine - sound.rootCents) / 100.0 + lfoSemis) / 12.0)
                       * (voice.fromRoll ? 1.0 : liveBend);
    const double step = (sourceRate / deviceRate) * ratio;
    const double octave = step > 1.0 && ! levels.empty() ? juce::jlimit (0.0, (double) levels.size(), std::log2 (step)) : 0.0;
    const int lower = (int) std::floor (octave);
    const float blend = (float) (octave - lower);
    const int sourceChannels = juce::jmax (1, clip.getNumChannels());

    const auto readAt = [&] (int level, double position)
    {
        const auto& buffer = level <= 0 ? clip : *levels[(size_t) juce::jmin (level, (int) levels.size()) - 1];
        const double at = level <= 0 ? position : position / (double) (1 << juce::jmin (level, (int) levels.size()));
        float sum = 0.0f;

        for (int channel = 0; channel < sourceChannels; ++channel)
            sum += sampleAt (buffer, juce::jmin (channel, buffer.getNumChannels() - 1), at);

        return sum / (float) sourceChannels;
    };

    const auto read = [&] (double position)
    {
        const float low = readAt (lower, position);
        return blend > 0.001f && lower < (int) levels.size() ? low + (readAt (lower + 1, position) - low) * blend : low;
    };

    float value = read (voice.cursor);

    if (forwardLoop && seam > 0.0 && voice.cursor >= env.endPos - seam)
    {
        const double into = voice.cursor - (env.endPos - seam);
        const float t = (float) (into / seam);
        value = value * (1.0f - t) + read (env.startPos + into) * t;
    }
    else if (reverseLoop && seam > 0.0 && voice.cursor < env.startPos + seam)
    {
        const double into = (env.startPos + seam) - voice.cursor;
        const float t = (float) (into / seam);
        value = value * (1.0f - t) + read (endPos - into) * t;
    }

    if (! sound.loop)
    {
        const bool goingBack = sound.bounce ? voice.backward : sound.reverse;
        const bool lastLeg = ! sound.bounce || voice.backward;

        if (lastLeg)
        {
            const double left = goingBack ? voice.cursor - env.startPos : env.endPos - voice.cursor;
            value *= (float) juce::jlimit (0.0, 1.0, left / fadeOut);
        }
    }

    // Tone: a soft note is darker, as a piano string struck gently. At full Tone the softest
    // note keeps little above 600 Hz; a note at full strength passes as it is.
    if (sound.tone > 0.001f && voice.velocity < 0.999f)
    {
        const double toneHz = 18000.0 * std::pow (2.0, -5.0 * (double) sound.tone * (1.0 - (double) voice.velocity));
        const float a = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * juce::jmin (toneHz, deviceRate * 0.45) / deviceRate));
        voice.tone[0] += a * (value - voice.tone[0]);
        voice.tone[1] += a * (voice.tone[0] - voice.tone[1]);
        value = voice.tone[1];
    }

    // Drive: a soft saturation before the filter, its peak kept at the same level.
    if (sound.drive > 0.001f)
    {
        const float push = 1.0f + sound.drive * 8.0f;
        value = std::tanh (value * push) / std::tanh (push);
    }

    // The filter: a state-variable filter, one stage for 12 dB and two for 24. Its cutoff
    // follows the envelope, the keys, and the LFO. A low-pass all the way open is skipped.
    const double octaves = (double) sound.filterEnv * 5.0 * voice.envelope
                         + (double) sound.keyTrack * (voice.pitch - 60.0) / 12.0
                         + (sound.lfoTarget == 1 ? (double) lfo * 3.0 : 0.0);
    const double hz = juce::jlimit (20.0, deviceRate * 0.45, (double) sound.cutoff * std::pow (2.0, octaves));

    if (sound.filterOn && ! (sound.filterType == 0 && hz >= 19000.0 && sound.resonance < 0.02f))
    {
        const float g = (float) std::tan (juce::MathConstants<double>::pi * hz / deviceRate);
        const float k = 2.0f - 1.96f * sound.resonance;
        const float a1 = 1.0f / (1.0f + g * (g + k));
        const float a2 = g * a1;
        const float a3 = g * a2;

        for (int stage = 0; stage < (sound.slope == 1 ? 2 : 1); ++stage)
        {
            auto& state = voice.svf[stage];
            const float v3 = value - state[1];
            const float v1 = a1 * state[0] + a2 * v3;
            const float v2 = state[1] + a2 * state[0] + a3 * v3;
            state[0] = 2.0f * v1 - state[0];
            state[1] = 2.0f * v2 - state[1];

            switch (sound.filterType)
            {
                case 1:  value = value - k * v1 - v2; break;   // high
                case 2:  value = v1; break;                    // band
                case 3:  value = value - k * v1; break;        // notch
                default: value = v2; break;                    // low
            }
        }
    }

    // Velocity: a soft note plays quieter by as much as the Velocity knob says.
    const float touch = 1.0f - sound.velocity * (1.0f - voice.velocity);
    const float tremolo = sound.lfoTarget == 2 ? 1.0f - 0.5f * sound.lfoDepth + 0.5f * lfo : 1.0f;
    voice.lastStep = (sound.bounce ? voice.backward : sound.reverse) ? -step : step;
    voice.cursor += voice.lastStep;
    return value * voice.envelope * touch * tremolo;
}

float SamplePiano::takeVoices (double deviceRate, bool rollVoices)
{
    if (audio == nullptr || audio->getNumSamples() < 2 || fileRate < 1000.0 || deviceRate < 1000.0)
        return 0.0f;

    const Settings sound = live;
    const int length = audio->getNumSamples();
    const auto env = makeEnv (sound, deviceRate, length);
    float sample = 0.0f;

    for (auto& voice : voices)
    {
        if (! voice.on || voice.fromRoll != rollVoices)
            continue;

        sample += advanceVoice (voice, sound, *audio, octaves, fileRate, deviceRate, env);
    }

    // The roll's notes are on the roll's own channel, so its fader sets them, not the Sampler's.
    const float amount = juce::jlimit (0.0f, 1.0f, sound.level) * (rollVoices ? 1.0f : busGain.load());
    // Loud notes stacked round off gently above 0.8 instead of being cut flat at 1.2,
    // which sounded like distortion.
    const float size = std::abs (sample);

    if (size > 0.8f)
        sample = std::copysign (0.8f + 0.25f * std::tanh ((size - 0.8f) / 0.25f), sample);

    return sample * amount;
}

float SamplePiano::renderRoll (double rate)
{
    if (rate < 1000.0)
        return 0.0f;

    juce::SpinLock::ScopedLockType guard (lock);
    return takeVoices (rate, true);
}

bool SamplePiano::bounceNotes (const PlayedNote* notes, int count, double rate, double bpm, int grid,
                                float rollGain, juce::AudioBuffer<float>& dest)
{
    if (notes == nullptr || count <= 0 || rate < 1000.0)
        return false;

    std::shared_ptr<juce::AudioBuffer<float>> clip;
    Octaves levels;
    Settings sound;
    double sourceRate = 0.0;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (audio == nullptr || audio->getNumSamples() < 2 || fileRate < 1000.0)
            return false;

        clip = audio;
        levels = octaves;
        sound = live;
        sourceRate = fileRate;
    }

    int last = 1;

    for (int index = 0; index < count; ++index)
        last = juce::jmax (last, notes[index].start + notes[index].length);

    const double stepSamples = rate * 60.0 / juce::jlimit (20.0, 300.0, bpm) * (4.0 / (double) juce::jmax (1, grid));
    const int tail = (int) std::llround (rate);
    const int total = juce::jmax (1, (int) std::llround (stepSamples * (double) last) + tail);
    dest.setSize (2, total, false, true, true);
    dest.clear();

    Voice local[voiceCount];
    bool down[128] {};
    int place = 0;
    double left = 0.0;
    int voiceAge = 1;
    const int length = clip->getNumSamples();
    const auto env = makeEnv (sound, rate, length);
    const float amount = juce::jlimit (0.0f, 1.0f, sound.level) * juce::jlimit (0.0f, 1.0f, rollGain);

    const auto trigger = [&] (int pitch, int velocity)
    {
        Voice* slot = nullptr;

        for (auto& voice : local)
            if (! voice.on)
                slot = &voice;

        if (slot == nullptr)
        {
            slot = &local[0];

            for (auto& voice : local)
                if (voice.age < slot->age)
                    slot = &voice;
        }

        *slot = {};
        slot->on = true;
        slot->held = true;
        slot->fromRoll = true;
        slot->note = pitch;
        slot->velocity = (float) juce::jlimit (1, 127, velocity) / 127.0f;
        slot->age = voiceAge++;
        slot->stage = 0;
        slot->cursor = -1.0;
    };

    for (int index = 0; index < total; ++index)
    {
        if (left <= 0.0)
        {
            if (place < last)
            {
                int want[128] {};
                bool fresh[128] {};

                for (int noteIndex = 0; noteIndex < count; ++noteIndex)
                {
                    const auto& note = notes[noteIndex];

                    if (note.pitch >= 0 && note.pitch < 128 && place >= note.start && place < note.start + note.length)
                    {
                        if (note.start == place)
                            fresh[note.pitch] = true;

                        if (note.start == place || want[note.pitch] == 0)
                            want[note.pitch] = juce::jmax (1, note.velocity);
                    }
                }

                for (int pitch = 0; pitch < 128; ++pitch)
                {
                    // As the roll plays it: a note starting under one of the same pitch starts again.
                    if (fresh[pitch] && down[pitch])
                    {
                        for (auto& voice : local)
                            if (voice.on && voice.held && voice.note == pitch)
                            {
                                voice.held = false;
                                voice.stage = 3;
                            }

                        down[pitch] = false;
                    }

                    if (want[pitch] > 0 && ! down[pitch])
                    {
                        trigger (pitch, want[pitch]);
                        down[pitch] = true;
                    }
                    else if (! want[pitch] && down[pitch])
                    {
                        for (auto& voice : local)
                            if (voice.on && voice.held && voice.note == pitch)
                            {
                                voice.held = false;
                                voice.stage = 3;
                            }

                        down[pitch] = false;
                    }
                }

                ++place;
            }
            else
            {
                for (int pitch = 0; pitch < 128; ++pitch)
                    down[pitch] = false;

                for (auto& voice : local)
                    if (voice.on)
                        voice.held = false;
            }

            left += juce::jmax (1.0, stepSamples);
        }

        left -= 1.0;
        float sample = 0.0f;

        for (auto& voice : local)
        {
            if (! voice.on)
                continue;

            sample += advanceVoice (voice, sound, *clip, levels, sourceRate, rate, env);
        }

        const float size = std::abs (sample);

        if (size > 0.8f)
            sample = std::copysign (0.8f + 0.25f * std::tanh ((size - 0.8f) / 0.25f), sample);

        sample *= amount;
        dest.setSample (0, index, sample);
        dest.setSample (1, index, sample);
    }

    return true;
}

void SamplePiano::mix (juce::AudioBuffer<float>& buffer, int startSample, int numSamples, double rate, double bpm)
{
    lfoTempo.store (bpm);
    mixLocked (buffer, startSample, numSamples, rate, bpm);

    ArpEvent taken[64];
    int count = 0;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        count = arpEventCount;

        for (int index = 0; index < count; ++index)
            taken[index] = arpEvents[index];

        arpEventCount = 0;
    }

    if (onLiveNote)
        for (int index = 0; index < count; ++index)
            onLiveNote (taken[index].note, taken[index].velocity, taken[index].down);
}

void SamplePiano::mixLocked (juce::AudioBuffer<float>& buffer, int startSample, int numSamples, double rate, double bpm)
{
    if (numSamples <= 0 || rate < 1000.0)
    {
        mixPeak.store (0.0f);
        return;
    }

    juce::SpinLock::ScopedLockType guard (lock);
    juce::ScopedNoDenormals noDenormals;

    if (audio == nullptr || audio->getNumSamples() < 2 || ! powered.load())
    {
        mixPeak.store (0.0f);
        return;
    }

    const int channels = juce::jmin (2, buffer.getNumChannels());
    float loud = 0.0f;

    const float bend = bendAmount.load();
    const float wheel = modAmount.load();

    for (int index = 0; index < numSamples; ++index)
    {
        arpBlockIndex = index;
        stepArp (rate, bpm);

        // The wheels: a bend of two semitones, and vibrato at about 5.5 Hz up to half a semitone.
        vibratoPhase += 5.5 / rate;

        if (vibratoPhase >= 1.0)
            vibratoPhase -= 1.0;

        const double vibrato = wheel > 0.0f ? (double) wheel * 0.5 * std::sin (vibratoPhase * juce::MathConstants<double>::twoPi) : 0.0;
        liveBend = (bend != 0.0f || wheel > 0.0f) ? std::pow (2.0, ((double) bend * 2.0 + vibrato) / 12.0) : 1.0;
        const float sample = takeVoices (rate, false);
        loud = juce::jmax (loud, std::abs (sample));

        for (int channel = 0; channel < channels; ++channel)
            buffer.addSample (channel, startSample + index, sample);
    }

    mixPeak.store (loud);

    // The playhead's stamp: the newest note's place after this block, its speed, and now.
    const Voice* newest = nullptr;

    for (const auto& voice : voices)
        if (voice.on && ! voice.fromRoll && voice.cursor >= 0.0 && (newest == nullptr || voice.age > newest->age))
            newest = &voice;

    if (newest == nullptr)
        for (const auto& voice : voices)
            if (voice.on && voice.cursor >= 0.0 && (newest == nullptr || voice.age > newest->age))
                newest = &voice;

    const double length = (double) juce::jmax (1, audio->getNumSamples());
    clockPosition = newest != nullptr ? (float) juce::jlimit (0.0, 1.0, newest->cursor / length) : -1.0f;
    clockPerSecond = newest != nullptr ? newest->lastStep * rate / length : 0.0;
    clockStampMs = juce::Time::getMillisecondCounterHiRes();
}

void SamplePiano::chooseFilter (int type)
{
    if (live.filterOn && live.filterType == type)
        live.filterOn = false;
    else
    {
        live.filterOn = true;
        live.filterType = juce::jlimit (0, 3, type);
    }

    refreshChoices();
    saveSettings();

    if (filterGraph != nullptr)
        filterGraph->repaint();
}

void SamplePiano::refreshChoices()
{
    polyButton.setToggleState (live.voiceMode == 0, juce::dontSendNotification);
    monoButton.setToggleState (live.voiceMode == 1, juce::dontSendNotification);

    for (int index = 0; index < 4; ++index)
        filterButtons[index].setToggleState (live.filterOn && live.filterType == index, juce::dontSendNotification);

    if (filterGraph != nullptr)
        filterGraph->repaint();

    if (envGraph != nullptr)
        envGraph->repaint();

    for (int index = 0; index < 2; ++index)
        slopeButtons[index].setToggleState (live.slope == index, juce::dontSendNotification);

    for (int index = 0; index < 3; ++index)
        lfoButtons[index].setToggleState (live.lfoTarget == index, juce::dontSendNotification);
}

void SamplePiano::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    // Each row's name on its left.
    g.setColour (juce::Colour (0xff9197a1));
    g.setFont (juce::FontOptions (11.0f).withStyle ("Bold"));

    for (size_t index = 0; index < captionRects.size() && (int) index < captions.size(); ++index)
        g.drawText (captions[(int) index].toUpperCase(), captionRects[index].withTrimmedTop (4), juce::Justification::topLeft, false);

    if (! dropBox.isEmpty())
    {
        auto box = dropBox.toFloat();
        g.setColour (dragOver ? juce::Colour (0xff16181a) : juce::Colour (0xff0c0c0c));
        g.fillRoundedRectangle (box, 8.0f);
        g.setColour (dragOver ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
        g.drawRoundedRectangle (box.reduced (0.5f), 8.0f, dragOver ? 1.5f : 1.0f);
    }

    auto area = keyArea().toFloat();

    if (area.getHeight() < 8.0f)
        return;

    const int whites = shownOctaves() * 7;
    const float whiteW = area.getWidth() / (float) whites;
    const float blackW = whiteW * 0.62f;
    const float blackH = area.getHeight() * 0.62f;
    const int base = shownBase();

    for (int index = 0; index < whites; ++index)
    {
        auto key = juce::Rectangle<float> (area.getX() + whiteW * (float) index + 1.0f, area.getY(),
                                           juce::jmax (1.0f, whiteW - 2.0f), area.getHeight());
        const int note = base + whiteOffset (index);
        bool held = false;

        {
            juce::SpinLock::ScopedLockType guard (lock);

            for (const auto& voice : voices)
                if (voice.on && voice.held && ! voice.pedalled && voice.note == note)
                    held = true;
        }

        g.setColour (held ? juce::Colour (0xffe7e9ea) : juce::Colour (0xffc5cacf));
        g.fillRect (key);
    }

    for (int index = 0; index < whites - 1; ++index)
    {
        const int left = base + whiteOffset (index);
        const int right = base + whiteOffset (index + 1);

        if (right - left != 2)
            continue;

        const int note = left + 1;
        bool held = false;

        {
            juce::SpinLock::ScopedLockType guard (lock);

            for (const auto& voice : voices)
                if (voice.on && voice.held && ! voice.pedalled && voice.note == note)
                    held = true;
        }

        auto key = juce::Rectangle<float> (area.getX() + whiteW * (float) (index + 1) - blackW * 0.5f,
                                           area.getY(), blackW, blackH);
        g.setColour (held ? juce::Colour (0xff6e7681) : juce::Colour (0xff0c0c0c));
        g.fillRect (key);
    }

    g.setColour (juce::Colour (0xff22282a));
    g.drawRect (getLocalBounds());
}

void SamplePiano::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto head = area.removeFromTop (26);
    powerButton.setBounds (head.removeFromLeft (44));
    head.removeFromLeft (6);
    loadButton.setBounds (head.removeFromLeft (52));
    head.removeFromLeft (6);
    clearButton.setBounds (head.removeFromLeft (56));
    head.removeFromLeft (6);
    resetButton.setBounds (head.removeFromLeft (56));
    head.removeFromLeft (6);
    sliceButton.setBounds (head.removeFromLeft (56));
    head.removeFromLeft (8);
    downButton.setBounds (head.removeFromLeft (28));
    startLabel.setBounds (head.removeFromLeft (44));
    upButton.setBounds (head.removeFromLeft (28));
    head.removeFromLeft (6);
    // Forward, Reverse, and Back and forth as three arrows. Loop is the tick on the main wave.
    bounceButton.setBounds (head.removeFromRight (28));
    head.removeFromRight (2);
    reverseButton.setBounds (head.removeFromRight (28));
    head.removeFromRight (2);
    forwardButton.setBounds (head.removeFromRight (28));
    loopButton.setBounds ({});
    area.removeFromTop (6);
    dropBox = area.removeFromTop (36);
    dropBox.setWidth (juce::jmin (dropBox.getWidth(), 360));
    nameLabel.setBounds (dropBox.reduced (12, 4));

    // Slice's controls beside the sample's name while it is on.
    {
        auto beside = area.withTop (dropBox.getY()).withHeight (dropBox.getHeight()).withTrimmedLeft (dropBox.getWidth() + 10).reduced (0, 4);
        sliceModeBox.setBounds (beside.removeFromLeft (juce::jmin (124, beside.getWidth())));
        beside.removeFromLeft (juce::jmin (8, beside.getWidth()));
        sliceDrumsButton.setBounds (beside.removeFromRight (juce::jmin (84, beside.getWidth())));
        beside.removeFromRight (juce::jmin (6, beside.getWidth()));
        sliceCountLabel.setBounds (beside.removeFromRight (juce::jmin (78, beside.getWidth())));
        sliceSensitivity.setBounds (beside);
    }

    area.removeFromTop (6);
    captionRects.clear();

    // Sample knobs across the top; the Envelope and Filter drawings side by side; then the
    // LFO, and under the filter its Env, Key track, and Drive. Each part starts with its name.
    constexpr int rowH = 58;
    constexpr int captionW = 62;
    const auto knobsIn = [] (juce::Rectangle<int> line, std::initializer_list<Knob*> knobs)
    {
        const int count = (int) knobs.size();
        const int slot = count > 0 ? juce::jmin (76, line.getWidth() / count) : 0;

        for (auto* knob : knobs)
            knob->setBounds (line.removeFromLeft (slot).reduced (1, 0));

        return line;
    };
    const auto stack = [] (juce::Rectangle<int> column, std::initializer_list<juce::TextButton*> buttons)
    {
        const int count = (int) buttons.size();
        const int each = column.getHeight() / juce::jmax (1, count);

        for (auto* button : buttons)
            button->setBounds (column.removeFromTop (each).reduced (0, 1));
    };
    const auto caption = [&] (juce::Rectangle<int>& line)
    {
        captionRects.push_back (line.removeFromLeft (captionW));
    };

    {
        auto line = area.removeFromTop (rowH);
        caption (line);
        line = knobsIn (line, { levelKnob.get(), startKnob.get(), endKnob.get(), rootKnob.get(), tuneKnob.get(), fineKnob.get(),
                                velocityKnob.get(), toneKnob.get(), glideKnob.get() });
    }

    area.removeFromTop (6);

    // The envelope drawing, and the LFO right after it: its name with the Sync button
    // under it, then Speed and Depth, and under those Vib, Trem, Poly, and Mono in one row from
    // the LFO's left edge. The envelope takes the rest of the width, up to a comfortable size.
    // The Filter device does the filtering.
    {
        const auto textW = [this] (juce::TextButton& button, const juce::String& text)
        {
            return juce::GlyphArrangement::getStringWidthInt (getLookAndFeel().getTextButtonFont (button, 24), text) + 20;
        };
        const auto wide = [&] (juce::TextButton& button) { return textW (button, button.getButtonText()); };
        constexpr int lfoKnobW = 64;
        constexpr int buttonH = 26;
        constexpr int buttonGap = 6;
        constexpr int groupGap = 14;
        // Sync under the LFO name, as wide as its word.
        const int unitW = textW (lfoSyncButton, "Sync");
        const int rowW = wide (lfoButtons[0]) + wide (lfoButtons[2]) + wide (polyButton) + wide (monoButton)
                         + buttonGap * 2 + groupGap;
        const int lfoNeed = juce::jmax (unitW + 8 + lfoKnobW * 2, rowW);

        auto line = area.removeFromTop (128);
        const int envW = juce::jlimit (juce::jmin (captionW + 200, line.getWidth()), captionW + 560, line.getWidth() - 20 - lfoNeed);
        auto left = line.removeFromLeft (envW);
        line.removeFromLeft (20);
        caption (left);
        envGraph->setBounds (left);

        auto lfo = line.withWidth (juce::jmin (line.getWidth(), lfoNeed));
        auto top = lfo.removeFromTop (rowH);
        auto unit = top.removeFromLeft (unitW);
        captionRects.push_back (unit);
        lfoSyncButton.setBounds (unit.withTrimmedTop (22).withHeight (buttonH));
        top.removeFromLeft (8);
        knobsIn (top, { lfoRateKnob.get(), lfoDepthKnob.get() });
        lfo.removeFromTop (6);

        auto row = lfo.removeFromTop (buttonH);

        for (auto* button : { &lfoButtons[0], &lfoButtons[2], &polyButton, &monoButton })
        {
            button->setBounds (row.removeFromLeft (wide (*button)));
            row.removeFromLeft (button == &lfoButtons[2] ? groupGap : buttonGap);
        }
    }

    area.removeFromTop (4);
    keysTop = area.getY();
    auto wheels = keyRow().withWidth (wheelW * 2 + wheelGap);
    pitchWheel.setBounds (wheels.removeFromLeft (wheelW));
    wheels.removeFromLeft (wheelGap);
    modWheel.setBounds (wheels.removeFromLeft (wheelW));
    // How many octaves fit sets how high the keys can start.
    refreshKeyLabel();
}

juce::Rectangle<int> SamplePiano::keyRow() const
{
    auto area = getLocalBounds().reduced (8, 6);
    area.setY (keysTop);
    area.setHeight (juce::jlimit (0, maxKeyHeight, getHeight() - keysTop - 6));
    return area;
}

juce::Rectangle<int> SamplePiano::keyArea() const
{
    return keyRow().withTrimmedLeft (wheelW * 2 + wheelGap + 8);
}

// The width alone sets it, so the octave buttons only move the keys; they never make them wider.
int SamplePiano::shownOctaves() const
{
    return juce::jlimit (1, 8, keyArea().getWidth() / (7 * whiteKeyW));
}

int SamplePiano::topKeyBase() const
{
    return juce::jmax (0, (128 - shownOctaves() * 12) / 12 * 12);
}

int SamplePiano::shownBase() const
{
    return juce::jlimit (0, topKeyBase(), keyBase);
}

int SamplePiano::noteAt (juce::Point<float> position) const
{
    auto area = keyArea().toFloat();

    if (area.getHeight() < 8.0f || ! area.contains (position))
        return -1;

    const int whites = shownOctaves() * 7;
    const float whiteW = area.getWidth() / (float) whites;
    const float blackW = whiteW * 0.62f;
    const float blackH = area.getHeight() * 0.62f;
    const int base = shownBase();

    if (position.y < area.getY() + blackH)
    {
        for (int index = 0; index < whites - 1; ++index)
        {
            const int left = base + whiteOffset (index);
            const int right = base + whiteOffset (index + 1);

            if (right - left != 2)
                continue;

            auto key = juce::Rectangle<float> (area.getX() + whiteW * (float) (index + 1) - blackW * 0.5f,
                                               area.getY(), blackW, blackH);

            if (key.contains (position))
                return left + 1;
        }
    }

    const int white = juce::jlimit (0, whites - 1, (int) ((position.x - area.getX()) / juce::jmax (1.0f, whiteW)));
    return base + whiteOffset (white);
}

void SamplePiano::playAt (juce::Point<float> position)
{
    const int note = noteAt (position);

    if (note == mouseNote)
        return;

    if (mouseNote >= 0)
        noteOff (mouseNote);

    mouseNote = note;

    if (mouseNote >= 0)
        noteOn (mouseNote, 0.9f);

    repaint();
}

namespace
{
bool samplerFile (const juce::File& file)
{
    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aiff" || ext == ".aif" || ext == ".flac"
        || ext == ".ogg" || ext == ".mp3" || ext == ".opus";
}
}

bool SamplePiano::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& path : files)
    {
        const juce::File file (path);

        if (samplerFile (file))
            return true;
    }

    return false;
}

void SamplePiano::fileDragEnter (const juce::StringArray&, int, int)
{
    dragOver = true;
    repaint();
}

void SamplePiano::fileDragExit (const juce::StringArray&)
{
    dragOver = false;
    repaint();
}

void SamplePiano::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    repaint();

    for (const auto& path : files)
    {
        const juce::File file (path);

        if (! samplerFile (file))
            continue;

        juce::String error;

        if (! assignFile (file, error) && error.isNotEmpty() && onStatus)
            onStatus (error);

        return;
    }
}

bool SamplePiano::isInterestedInDragSource (const SourceDetails& details)
{
    return details.description.toString().startsWith ("clip:");
}

void SamplePiano::itemDragEnter (const SourceDetails&)
{
    dragOver = true;
    repaint();
}

void SamplePiano::itemDragExit (const SourceDetails&)
{
    dragOver = false;
    repaint();
}

void SamplePiano::itemDropped (const SourceDetails& details)
{
    dragOver = false;
    repaint();
    const auto id = details.description.toString().fromFirstOccurrenceOf ("clip:", false, false);

    if (onClip)
        onClip (id);
}

void SamplePiano::mouseDown (const juce::MouseEvent& event) { playAt (event.position); }
void SamplePiano::mouseDrag (const juce::MouseEvent& event) { playAt (event.position); }

void SamplePiano::mouseUp (const juce::MouseEvent&)
{
    if (mouseNote >= 0)
        noteOff (mouseNote);

    mouseNote = -1;
    repaint();
}
