#include "DrumRack.h"
#include "TempoClock.h"
#include "Accents.h"
#include "HqResample.h"
#include "FlatKnob.h"
#include "GridPan.h"
#include "Exporter.h"
#include "HandCursors.h"
#include "IconButton.h"
#include "ButtonRow.h"

namespace
{
constexpr juce::uint16 hitBit (int pad)
{
    return (juce::uint16) (1u << pad);
}

juce::String cleanPadName (juce::String name)
{
    for (juce::juce_wchar bad : juce::String ("\\/:*?\"<>|"))
        name = name.replaceCharacter (bad, ' ');

    name = name.trim();

    if (name.isEmpty())
        name = "Pad";

    return name.substring (0, 40);
}

// Column and row edges share leftover pixels, so the last cell is not a wide strip.
int gridEdge (int origin, int index, int count, int span)
{
    return origin + (int) std::lround ((double) index * (double) span / (double) juce::jmax (1, count));
}

bool isDrumFile (const juce::File& file)
{
    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aiff" || ext == ".aif"
        || ext == ".flac" || ext == ".ogg" || ext == ".mp3" || ext == ".opus";
}

juce::File firstDrumFile (const juce::StringArray& paths)
{
    juce::Array<juce::File> files;

    const auto add = [&files] (const juce::File& candidate)
    {
        if (isDrumFile (candidate))
            files.addIfNotAlreadyThere (candidate);
    };

    for (const auto& path : paths)
    {
        const juce::File file (path);

        if (file.isDirectory())
        {
            auto inside = file.findChildFiles (juce::File::findFiles, false);

            struct NameOrder
            {
                static int compareElements (const juce::File& left, const juce::File& right)
                {
                    return left.getFileName().compareNatural (right.getFileName());
                }
            };

            NameOrder order;
            inside.sort (order);

            for (const auto& child : inside)
                add (child);
        }
        else
        {
            add (file);
        }

        if (! files.isEmpty())
            return files.getReference (0);
    }

    return {};
}

void styleRackButton (juce::TextButton& button)
{
    button.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0c0c0c));
    button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff22282a));
    button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    button.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    button.setMouseClickGrabsKeyboardFocus (false);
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

juce::String timeText (float seconds)
{
    seconds = juce::jmax (0.0f, seconds);

    if (seconds < 0.0005f)
        return "0";

    if (seconds < 1.0f)
        return juce::String (juce::roundToInt (seconds * 1000.0f)) + "ms";

    return juce::String (seconds, 2) + "s";
}

juce::String percentText (float unit)
{
    return juce::String (juce::roundToInt (juce::jlimit (0.0f, 1.0f, unit) * 100.0f)) + "%";
}

class ToolIcon : public juce::Button
{
public:
    ToolIcon() : juce::Button ({})
    {
        setClickingTogglesState (true);
        setMouseClickGrabsKeyboardFocus (false);
    }

    void setIcon (const juce::Image& image)
    {
        icon = image;
        repaint();
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        getLookAndFeel().drawButtonBackground (g, *this, juce::Colours::transparentBlack, highlighted, down);

        if (! icon.isValid())
            return;

        g.setOpacity (getToggleState() || highlighted ? 1.0f : 0.55f);
        g.drawImageWithin (icon, 4, 3, juce::jmax (0, getWidth() - 8), juce::jmax (0, getHeight() - 6),
                           juce::RectanglePlacement::centred, false);
    }

private:
    juce::Image icon;
};
}

class ArcKnob : public juce::Component,
                 public juce::SettableTooltipClient,
                 public MidiMappable
{
public:
    KnobHand knobHand { *this };
    float midiValue() const override { return (value - minimum) / juce::jmax (0.0001f, maximum - minimum); }
    void midiBegin() override { if (onBegin) onBegin(); }
    void midiMove (float normalised) override { setValue (minimum + juce::jlimit (0.0f, 1.0f, normalised) * (maximum - minimum), true); }
    void midiEnd() override { if (onCommit) onCommit(); }

    std::function<void (float)> onChange;
    std::function<void()> onBegin;
    std::function<void()> onCommit;
    std::function<juce::String (float)> format;

    ArcKnob()
    {
        setMouseClickGrabsKeyboardFocus (false);
        setRepaintsOnMouseActivity (true);
    }

    void setNameText (const juce::String& text)
    {
        nameText = text;
        repaint();
    }

    void setRange (float minValue, float maxValue, float stepValue, float resetValue)
    {
        minimum = minValue;
        maximum = juce::jmax (minValue, maxValue);
        step = stepValue;
        reset = snap (resetValue);
    }

    float resetValue() const { return reset; }
    // Volume knobs move only by dragging; a double-click leaves them.
    bool doubleClickResets = true;

    void setValue (float next, bool notify)
    {
        next = snap (next);
        const bool changed = step > 0.0f ? next != value : std::abs (next - value) > 0.00005f;

        if (! changed)
            return;

        value = next;
        repaint();

        if (notify && onChange)
            onChange (value);
    }

    float getValue() const { return value; }
    bool isAdjusting() const { return adjusting; }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        const float labelH = nameText.isEmpty() ? 0.0f : 13.0f;
        auto knob = bounds.withTrimmedBottom (labelH);
        const float side = juce::jmin (32.0f, knob.getWidth(), knob.getHeight());

        if (side < 8.0f)
            return;

        auto circle = juce::Rectangle<float> (side, side).withCentre (knob.getCentre());
        const bool hot = isMouseOverOrDragging() || adjusting;
        FlatKnobLook look;
        look.hot = hot;
        look.bipolar = minimum < 0.0f && maximum > 0.0f;
        paintFlatKnob (g, circle, (value - minimum) / juce::jmax (0.0001f, maximum - minimum), look);

        if (labelH > 0.0f)
        {
            const auto shown = (hot && format != nullptr) ? format (value) : nameText;
            g.setColour (juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (11.0f));
            g.drawFittedText (shown,
                              juce::Rectangle<int> (juce::roundToInt (bounds.getX()),
                                                    juce::roundToInt (bounds.getBottom() - labelH),
                                                    juce::roundToInt (bounds.getWidth()),
                                                    juce::roundToInt (labelH)),
                              juce::Justification::centred, 1, 0.7f);
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        juce::ignoreUnused (event);

        if (onBegin)
            onBegin();

        // A quick second press is a grab, not a reset. Two taps that do not
        // move (handled on release) return the knob to its default.
        doubled = false;
        origin = value;
        adjusting = false;
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (doubled)
            return;

        const float travel = step > 0.0f ? ((maximum - minimum) / step) * 8.0f : 120.0f;
        const float next = origin - (float) event.getDistanceFromDragStartY() * (maximum - minimum) / juce::jmax (1.0f, travel);

        if (std::abs (event.getDistanceFromDragStartY()) >= 2)
            adjusting = true;

        setValue (next, true);
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        adjusting = false;
        repaint();

        const int moved = juce::jmax (std::abs (event.getDistanceFromDragStartX()),
                                       std::abs (event.getDistanceFromDragStartY()));
        const auto now = juce::Time::getMillisecondCounter();
        const bool tap = moved < 4;

        if (doubleClickResets && tap && lastClick != 0
            && now - lastClick <= (juce::uint32) juce::MouseEvent::getDoubleClickTimeout())
        {
            lastClick = 0;
            setValue (reset, true);
            origin = reset;

            if (onCommit)
                onCommit();

            return;
        }

        lastClick = tap ? now : 0;

        if (onCommit)
            onCommit();
    }

private:
    float snap (float next) const
    {
        next = juce::jlimit (minimum, maximum, next);

        if (step > 0.0f)
            next = juce::jlimit (minimum, maximum, std::round ((next - minimum) / step) * step + minimum);

        return next;
    }

    juce::String nameText;
    float minimum = 0.0f;
    float maximum = 1.0f;
    float step = 0.0f;
    float reset = 0.0f;
    float value = 0.0f;
    float origin = 0.0f;
    bool adjusting = false;
    bool doubled = false;
    juce::uint32 lastClick = 0;
};

class DrumRack::PadButton : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            public juce::DragAndDropTarget
{
public:
    PadButton (DrumRack& owner, int pad) : rack (owner), index (pad) {}

    void paint (juce::Graphics& g) override
    {
        const bool loaded = rack.pads[(size_t) index].audio != nullptr;
        const bool hot = rack.flash[index] > 0;
        g.fillAll (hot ? juce::Colour (0xff2a2e32) : (loaded ? juce::Colour (0xff16181a) : juce::Colour (0xff0c0c0c)));
        g.setColour (over || rack.selected == index ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff2a2e32));
        g.drawRect (getLocalBounds(), rack.selected == index ? 2 : 1);
        g.setColour (juce::Colour (0xffe7e9ea));
        g.setFont (juce::FontOptions (12.5f));
        const auto label = loaded ? rack.pads[(size_t) index].name : juce::String (index + 1);
        g.drawText (label, getLocalBounds().reduced (4).toFloat(), juce::Justification::centred, true);

        // The MIDI note this pad answers to, when one was learned.
        const int note = rack.padNote (index);

        if (note >= 0)
        {
            static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            g.setColour (juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (10.0f));
            g.drawText (juce::String (names[note % 12]) + juce::String (note / 12 - 1),
                        getLocalBounds().reduced (4, 2).toFloat(), juce::Justification::topLeft, false);
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu())
        {
            rack.select (index);
            const bool loaded = rack.pads[(size_t) index].audio != nullptr;
            juce::PopupMenu menu;
            menu.setLookAndFeel (&getLookAndFeel());
            menu.addItem (1, "Edit", loaded);
            menu.addItem (2, "Clear", loaded);
            menu.addItem (3, "Clear all", rack.hasPadAudio());
            menu.addSeparator();
            menu.addItem (4, "Learn MIDI note");
            menu.addItem (5, "Forget MIDI note", rack.padNote (index) >= 0);
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                                [safe = juce::Component::SafePointer<PadButton> (this)] (int result)
            {
                if (safe == nullptr)
                    return;

                if (result == 1)
                {
                    if (safe->rack.onPadEdit)
                        safe->rack.onPadEdit (safe->index);
                }
                else if (result == 2)
                    safe->rack.clearPad (safe->index);
                else if (result == 3)
                    safe->rack.clearAllPads();
                else if (result == 4 && safe->rack.onLearnPadNote)
                    safe->rack.onLearnPadNote (safe->index);
                else if (result == 5)
                    safe->rack.setPadNote (safe->index, -1);
            });
            return;
        }

        dragging = false;
        rack.select (index);

        if (rack.pads[(size_t) index].audio != nullptr)
            rack.trigger (index, 1.0f);
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (dragging)
        {
            auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this);

            if (container != nullptr && container->isDragAndDropActive())
                return;

            dragging = false;
        }

        if (event.mods.isPopupMenu() || event.getDistanceFromDragStart() < 8)
            return;

        if (rack.pads[(size_t) index].audio == nullptr)
            return;

        auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this);

        if (container == nullptr || container->isDragAndDropActive())
            return;

        dragging = true;
        const auto label = rack.pads[(size_t) index].name;
        juce::Image hint (juce::Image::ARGB, 96, 28, true);
        juce::Graphics g (hint);
        g.setColour (juce::Colour (0xff16181a));
        g.fillAll();
        g.setColour (juce::Colour (0xffe7e9ea));
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (label, hint.getBounds().reduced (6, 0), juce::Justification::centred, true);
        container->startDragging ("pad:" + juce::String (index), this, juce::ScaledImage (hint), true);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        dragging = false;
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        return firstDrumFile (files) != juce::File();
    }

    void fileDragEnter (const juce::StringArray&, int, int) override { over = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { over = false; repaint(); }

    void filesDropped (const juce::StringArray& files, int, int) override
    {
        over = false;
        repaint();
        const auto file = firstDrumFile (files);
        juce::String error;

        if (! rack.assignFile (index, file, error) && error.isNotEmpty() && rack.onStatus)
            rack.onStatus (error);
    }

    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        const auto text = details.description.toString();

        if (text.startsWith ("clip:"))
            return true;

        if (! text.startsWith ("pad:"))
            return false;

        const int from = text.fromFirstOccurrenceOf ("pad:", false, false).getIntValue();
        return from != index && juce::isPositiveAndBelow (from, padCount);
    }

    void itemDragEnter (const SourceDetails&) override { over = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { over = false; repaint(); }

    void itemDropped (const SourceDetails& details) override
    {
        over = false;
        repaint();
        const auto text = details.description.toString();

        if (text.startsWith ("pad:"))
        {
            const int from = text.fromFirstOccurrenceOf ("pad:", false, false).getIntValue();
            rack.movePad (from, index);
            return;
        }

        const auto id = text.fromFirstOccurrenceOf ("clip:", false, false);

        if (rack.onClipDrop)
            rack.onClipDrop (index, id);
    }

private:
    DrumRack& rack;
    int index = 0;
    bool over = false;
    bool dragging = false;
};

// Cents, for Fine: +12 ct, -7 ct, 0 ct.
juce::String centsText (float cents)
{
    const int whole = juce::roundToInt (juce::jlimit (-100.0f, 100.0f, cents));
    return (whole > 0 ? "+" : "") + juce::String (whole) + " ct";
}

juce::String pitchText (int semis)
{
    semis = juce::jlimit (-24, 24, semis);

    if (semis > 0)
        return "+" + juce::String (semis) + " st";

    return juce::String (semis) + " st";
}

juce::String panText (float pan)
{
    pan = juce::jlimit (-1.0f, 1.0f, pan);
    const int amount = juce::roundToInt (std::abs (pan) * 100.0f);

    if (amount <= 0)
        return "C";

    if (pan < 0.0f)
        return "L" + juce::String (amount);

    return "R" + juce::String (amount);
}

float lowCutHz (float amount)
{
    amount = juce::jlimit (0.0f, 1.0f, amount);

    if (amount < 0.001f)
        return 0.0f;

    return 40.0f * std::pow (2.0f, amount * 7.2f);
}

float highCutHz (float amount)
{
    amount = juce::jlimit (0.0f, 1.0f, amount);

    if (amount < 0.001f)
        return 0.0f;

    return 16000.0f * std::pow (0.5f, amount * 5.0f);
}

juce::String hzText (float hz)
{
    if (hz < 10.0f)
        return "Off";

    if (hz >= 1000.0f)
        return juce::String (hz / 1000.0f, hz >= 10000.0f ? 0 : 1) + "k";

    return juce::String (juce::roundToInt (hz));
}

namespace
{
void paintEditTrack (juce::Graphics& g, juce::Rectangle<float> bounds, bool hot)
{
    g.setColour (juce::Colour (0xff0c0c0c));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (hot ? juce::Colour (0xff9197a1) : juce::Colour (0xff6e7681));
    g.drawRoundedRectangle (bounds, 6.0f, 1.0f);
}

class EditNumber : public juce::Component,
                   public juce::SettableTooltipClient
{
public:
    std::function<void()> onBegin;
    std::function<void()> onCommit;
    std::function<void()> onChange;
    std::function<juce::String (float)> format;

    EditNumber()
    {
        setMouseClickGrabsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        setRepaintsOnMouseActivity (true);
    }

    void setNameText (const juce::String& shown) { nameText = shown; repaint(); }
    void setRange (float low, float high, float resetValue)
    {
        minimum = low;
        maximum = juce::jmax (low, high);
        reset = juce::jlimit (minimum, maximum, resetValue);
    }

    float getValue() const { return value; }

    void setValue (float shown, bool notify)
    {
        shown = juce::jlimit (minimum, maximum, shown);

        if (std::abs (shown - value) <= 0.00001f)
            return;

        value = shown;
        repaint();

        if (notify && onChange)
            onChange();
    }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat().reduced (1.0f, 1.0f);
        paintEditTrack (g, bounds, isMouseOverOrDragging());
        auto row = bounds.reduced (4.0f, 1.0f).getSmallestIntegerContainer();
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (juce::Colour (0xff9197a1));
        auto nameArea = row.removeFromLeft (juce::jmin (16, juce::jmax (0, row.getWidth())));
        g.drawText (nameText, nameArea, juce::Justification::centredLeft, false);
        const auto shown = format != nullptr ? format (value) : juce::String (value, 2);
        g.setColour (juce::Colour (0xffe7e9ea));
        g.drawText (shown, row, juce::Justification::centredRight, false);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        juce::ignoreUnused (event);

        if (onBegin)
            onBegin();

        // Every press starts a drag from where the value is now. Two taps that
        // do not move (handled on release) put it back to its default.
        doubled = false;
        origin = value;
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (doubled)
            return;

        const float span = maximum - minimum;
        const float moved = -(float) event.getDistanceFromDragStartY() / 110.0f * span;
        setValue (origin + moved, true);
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        const int travel = juce::jmax (std::abs (event.getDistanceFromDragStartX()),
                                        std::abs (event.getDistanceFromDragStartY()));
        const auto now = juce::Time::getMillisecondCounter();
        const bool tap = travel < 4;

        if (tap && lastClick != 0 && now - lastClick <= (juce::uint32) juce::MouseEvent::getDoubleClickTimeout())
        {
            lastClick = 0;
            setValue (reset, true);
            origin = reset;

            if (onCommit)
                onCommit();

            return;
        }

        lastClick = tap ? now : 0;

        if (onCommit)
            onCommit();
    }

private:
    juce::String nameText;
    float minimum = 0.0f;
    float maximum = 1.0f;
    float reset = 0.0f;
    float value = 0.0f;
    float origin = 0.0f;
    bool doubled = false;
    juce::uint32 lastClick = 0;
};

class EditEnvelope : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    std::function<void()> onBegin;
    std::function<void()> onCommit;
    std::function<void (float, float, float, float)> onChange;

    EditEnvelope()
    {
        setMouseClickGrabsKeyboardFocus (false);
        setRepaintsOnMouseActivity (true);
        setTooltip ("Envelope. Drag the attack, decay, sustain, or release dot; each moves in the column of its number below and leaves the others where they are. The numbers drag as well.");
    }

    void setValues (float a, float d, float s, float r)
    {
        attack = juce::jlimit (0.0f, 2.0f, a);
        decay = juce::jlimit (0.0f, 2.0f, d);
        sustain = juce::jlimit (0.0f, 1.0f, s);
        release = juce::jlimit (0.0f, 2.0f, r);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat().reduced (1.0f, 1.0f);
        paintEditTrack (g, bounds, isMouseOverOrDragging() || grabbed > 0);
        const auto shape = measure();
        juce::Path wave;
        wave.startNewSubPath (shape.left + shape.edge, shape.bottom);
        wave.lineTo (shape.aX, shape.top);
        wave.lineTo (shape.dX, shape.susY);
        wave.lineTo (shape.sX, shape.susY);
        wave.lineTo (shape.rX, shape.bottom);
        juce::Path filled (wave);
        filled.closeSubPath();
        g.setColour (juce::Colour (0xffe7e9ea).withAlpha (0.14f));
        g.fillPath (filled);
        g.setColour (juce::Colour (0xffe7e9ea));
        g.strokePath (wave, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        paintHandle (g, shape.aX, shape.top);
        paintHandle (g, shape.dX, shape.susY);
        paintHandle (g, shape.sX, shape.susY);
        paintHandle (g, shape.rX, shape.bottom);
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
        const int which = pick (event.position);
        setMouseCursor (which > 0 ? openHandCursor()
                                  : juce::MouseCursor (juce::MouseCursor::NormalCursor));
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        grabbed = pick (event.position);

        if (grabbed <= 0)
            return;

        setMouseCursor (closedHandCursor());

        // A second press is always a grab. Only two taps that do not move
        // (handled on release) clear a stage, so a quick re-grab no longer
        // snaps the dot back to its default.
        if (onBegin)
            onBegin();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (grabbed <= 0)
            return;

        const auto shape = measure();

        // Each time reads across its own column.
        if (grabbed == 1)
            attack = readLane (shape, 0, event.position.x);
        else if (grabbed == 2)
        {
            decay = readLane (shape, 1, event.position.x);
            sustain = readSustain (event.position.y, shape);
        }
        else if (grabbed == 3)
            sustain = readSustain (event.position.y, shape);
        else
            release = readLane (shape, 3, event.position.x);

        report();
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        if (grabbed <= 0)
            return;

        const int which = grabbed;
        const int travel = juce::jmax (std::abs (event.getDistanceFromDragStartX()),
                                        std::abs (event.getDistanceFromDragStartY()));
        const auto now = juce::Time::getMillisecondCounter();
        const bool tap = travel < 4;
        grabbed = 0;

        if (tap && lastClick != 0 && lastWhich == which
            && now - lastClick <= (juce::uint32) juce::MouseEvent::getDoubleClickTimeout())
        {
            lastClick = 0;

            resetStage (which);
            report();

            if (onCommit)
                onCommit();

            return;
        }

        lastClick = tap ? now : 0;
        lastWhich = which;

        if (onCommit)
            onCommit();
    }

private:
    struct Geom
    {
        float left = 0.0f, right = 0.0f, top = 0.0f, bottom = 0.0f;
        float aX = 0.0f, dX = 0.0f, sX = 0.0f, rX = 0.0f, susY = 0.0f;
        float height = 1.0f;
        float column = 1.0f;
        float edge = 0.0f;
    };

    static constexpr float longest = 2.0f;

    // Four columns, the same as the A, D, S, and R fields under the graph. Each dot moves only
    // in its own column, so the shape fills the box and moving one never moves the others:
    // attack in A, decay in D, the sustain hold through S, release in R.
    Geom measure() const
    {
        auto bounds = getLocalBounds().toFloat();
        Geom shape;
        shape.edge = 10.0f;
        shape.left = bounds.getX();
        shape.right = bounds.getRight();
        shape.top = bounds.getY() + 12.0f;
        shape.bottom = bounds.getBottom() - 12.0f;
        shape.column = juce::jmax (1.0f, (shape.right - shape.left) / 4.0f);
        shape.height = juce::jmax (1.0f, shape.bottom - shape.top);
        shape.susY = shape.bottom - sustain * shape.height;
        shape.aX = laneX (shape, 0, toScale (attack));
        shape.dX = laneX (shape, 1, toScale (decay));
        shape.sX = shape.left + shape.column * 3.0f;
        shape.rX = laneX (shape, 3, toScale (release));
        return shape;
    }

    // Where a stage's dot sits in its column. The outer columns keep a margin at the box edge.
    static float laneX (const Geom& shape, int lane, float along)
    {
        const float from = shape.left + shape.column * (float) lane + (lane == 0 ? shape.edge : 0.0f);
        const float to = shape.left + shape.column * (float) (lane + 1) - (lane == 3 ? shape.edge : 0.0f);
        return from + juce::jlimit (0.0f, 1.0f, along) * (to - from);
    }

    static float readLane (const Geom& shape, int lane, float x)
    {
        const float from = shape.left + shape.column * (float) lane + (lane == 0 ? shape.edge : 0.0f);
        const float to = shape.left + shape.column * (float) (lane + 1) - (lane == 3 ? shape.edge : 0.0f);
        const float shown = juce::jlimit (0.0f, 1.0f, (x - from) / juce::jmax (1.0f, to - from));
        return longest * shown * shown;
    }

    // Square-root spacing, so short times get room.
    static float toScale (float seconds) { return std::sqrt (juce::jlimit (0.0f, 1.0f, seconds / longest)); }

    static float readSustain (float y, const Geom& shape)
    {
        return juce::jlimit (0.0f, 1.0f, (shape.bottom - y) / juce::jmax (1.0f, shape.height));
    }

    static float distToPoint (juce::Point<float> p, float x, float y)
    {
        return p.getDistanceFrom ({ x, y });
    }

    int pick (juce::Point<float> p) const
    {
        const auto shape = measure();
        const float attackHit = distToPoint (p, shape.aX, shape.top);
        const float decayHit = distToPoint (p, shape.dX, shape.susY);
        const float sustainHit = distToPoint (p, shape.sX, shape.susY);
        const float releaseHit = distToPoint (p, shape.rX, shape.bottom);
        int which = 0;
        float best = 16.0f;

        if (attackHit < best)
        {
            best = attackHit;
            which = 1;
        }

        if (decayHit < best)
        {
            best = decayHit;
            which = 2;
        }

        if (sustainHit < best)
        {
            best = sustainHit;
            which = 3;
        }

        if (releaseHit < best)
            which = 4;

        return which;
    }

    void paintHandle (juce::Graphics& g, float x, float y) const
    {
        g.setColour (juce::Colour (0xff0c0c0c));
        g.fillEllipse (x - 4.5f, y - 4.5f, 9.0f, 9.0f);
        g.setColour (juce::Colour (0xffe7e9ea));
        g.fillEllipse (x - 3.0f, y - 3.0f, 6.0f, 6.0f);
    }

    void resetStage (int which)
    {
        if (which == 1)
            attack = 0.0f;
        else if (which == 2)
            decay = 0.0f;
        else if (which == 3)
            sustain = 1.0f;
        else
            release = 0.0f;
    }

    void report()
    {
        repaint();

        if (onChange)
            onChange (attack, decay, sustain, release);
    }

    float attack = 0.0f, decay = 0.0f, sustain = 1.0f, release = 0.0f;
    int grabbed = 0;
    int lastWhich = 0;
    juce::uint32 lastClick = 0;
};
}

class DrumRack::EditPanel : public juce::Component,
                            public juce::DragAndDropTarget
{
public:
    explicit EditPanel (DrumRack& owner) : rack (owner)
    {
        setOpaque (true);

        auto addKnob = [this] (ArcKnob& knob, const juce::String& name, const juce::String& tip,
                               float minValue, float maxValue, float step, float reset,
                               std::function<juce::String (float)> text,
                               std::function<void (float)> apply, std::function<juce::String (float)> status)
        {
            knob.setNameText (name);
            knob.setTooltip (tip);
            knob.setRange (minValue, maxValue, step, reset);
            knob.format = text;
            knob.setValue (reset, false);
            knob.onBegin = [this]
            {
                if (quiet)
                    return;

                if (clipMode())
                {
                    if (rack.onClipEditBegin)
                        rack.onClipEditBegin();

                    return;
                }

                rack.beginEdit();
            };
            knob.onChange = [this, apply] (float value)
            {
                if (quiet)
                    return;

                if (clipMode())
                {
                    pushClipEdit();
                    return;
                }

                if (apply)
                    apply (value);
            };
            knob.onCommit = [this, status] ()
            {
                if (quiet)
                    return;

                if (clipMode())
                {
                    if (rack.onClipEditCommit)
                        rack.onClipEditCommit();

                    if (status != nullptr && rack.onStatus != nullptr)
                    {
                        const auto line = status (0.0f);

                        if (line.isNotEmpty())
                            rack.onStatus (line);
                    }

                    return;
                }

                rack.endEdit();

                if (status == nullptr || rack.onStatus == nullptr)
                    return;

                const auto line = status (0.0f);

                if (line.isNotEmpty())
                    rack.onStatus (line);
            };
            addAndMakeVisible (knob);
        };

        addKnob (volumeKnob, "Volume",
                 "Volume for the selected pad or clip. Drag up or down.",
                 0.0f, 1.0f, 0.0f, 1.0f, [] (float level) { return percentText (level); },
                 [this] (float level) { rack.setVolume (rack.selected, level); },
                 [this] (float)
                 {
                     return "Pad " + juce::String (rack.selected + 1) + " volume " + percentText (volumeKnob.getValue()) + ".";
                 });
        volumeKnob.doubleClickResets = false;
        addKnob (attackKnob, "Attack",
                 "Attack. Fades the beginning of the sample, up to 2 seconds. Double-click clears it.",
                 0.0f, 2.0f, 0.0f, 0.0f, [] (float seconds) { return timeText (seconds); },
                 [this] (float seconds) { rack.setAttack (rack.selected, seconds); },
                 [this] (float)
                 {
                     return "Pad " + juce::String (rack.selected + 1) + " attack " + timeText (attackKnob.getValue()) + ".";
                 });
        addKnob (decayKnob, "Decay",
                 "Decay. How long the hit takes to fall from full level to the sustain level. Double-click clears it.",
                 0.0f, 2.0f, 0.0f, 0.0f, [] (float seconds) { return timeText (seconds); },
                 [this] (float seconds) { rack.setDecay (rack.selected, seconds); },
                 [this] (float)
                 {
                     return "Pad " + juce::String (rack.selected + 1) + " decay " + timeText (decayKnob.getValue()) + ".";
                 });
        addKnob (sustainKnob, "Sustain",
                 "Sustain. The level the sample holds after the decay. On a short sample the decay fits before the release, so this level is heard. Double-click returns to full.",
                 0.0f, 1.0f, 0.0f, 1.0f, [] (float level) { return percentText (level); },
                 [this] (float level) { rack.setSustain (rack.selected, level); },
                 [this] (float)
                 {
                     return "Pad " + juce::String (rack.selected + 1) + " sustain " + percentText (sustainKnob.getValue()) + ".";
                 });
        addKnob (releaseKnob, "Release",
                 "Release. Fades the end of the sample, up to 2 seconds. A short sample can fade across the whole hit. Double-click clears it.",
                 0.0f, 2.0f, 0.0f, 0.0f, [] (float seconds) { return timeText (seconds); },
                 [this] (float seconds) { rack.setRelease (rack.selected, seconds); },
                 [this] (float)
                 {
                     return "Pad " + juce::String (rack.selected + 1) + " release " + timeText (releaseKnob.getValue()) + ".";
                 });
        addKnob (pitchKnob, "Transpose",
                 "Transpose. Shifts the selected clip, or the selected pad, from -24 to +24 semitones. Double-click returns to zero.",
                 -24.0f, 24.0f, 1.0f, 0.0f, [] (float semis) { return pitchText (juce::roundToInt (semis)); },
                 [this] (float semis)
                 {
                     const int next = juce::roundToInt (semis);

                     if (rack.pitchEditsClip && rack.pitchEditsClip())
                     {
                         if (rack.onClipPitch)
                             rack.onClipPitch (next);

                         return;
                     }

                     rack.setPitch (rack.selected, next);
                 },
                 [this] (float)
                 {
                     return "Pad " + juce::String (rack.selected + 1) + " transpose " + pitchText (juce::roundToInt (pitchKnob.getValue())) + ".";
                 });
        pitchKnob.onBegin = [this]
        {
            if (quiet)
                return;

            if (clipMode())
            {
                if (rack.onClipEditBegin)
                    rack.onClipEditBegin();

                return;
            }

            rack.beginEdit();
        };
        pitchKnob.onCommit = [this]
        {
            if (quiet)
                return;

            if (clipMode())
            {
                if (rack.onClipEditCommit)
                    rack.onClipEditCommit();

                if (rack.onStatus != nullptr)
                    rack.onStatus ("Transpose " + pitchText (juce::roundToInt (pitchKnob.getValue())) + ".");

                return;
            }

            rack.endEdit();

            if (rack.onStatus != nullptr)
                rack.onStatus ("Pad " + juce::String (rack.selected + 1) + " transpose " + pitchText (juce::roundToInt (pitchKnob.getValue())) + ".");
        };
        addKnob (fineKnob, "Fine",
                 "Fine. Detunes the selected clip, or the selected pad, by up to 100 cents (a semitone) either way, "
                 "on top of Transpose. Double-click returns to zero.",
                 -100.0f, 100.0f, 1.0f, 0.0f, [] (float cents) { return centsText (cents); },
                 [this] (float cents) { rack.setFine (rack.selected, cents); },
                 [this] (float)
                 {
                     const auto tuned = centsText (fineKnob.getValue());

                     if (clipMode())
                         return "Fine " + tuned + ".";

                     return "Pad " + juce::String (rack.selected + 1) + " fine " + tuned + ".";
                 });
        addKnob (panKnob, "Pan",
                 "Pan. C is the center. Turn it left or right to move the sample. Double-click returns to the center.",
                 -1.0f, 1.0f, 0.0f, 0.0f, [] (float amount) { return panText (amount); },
                 [this] (float amount) { rack.setPan (rack.selected, amount); },
                 [this] (float)
                 {
                     const auto placed = panText (panKnob.getValue());

                     if (clipMode())
                         return "Pan " + placed + ".";

                     return "Pad " + juce::String (rack.selected + 1) + " pan " + placed + ".";
                 });
        addKnob (widthKnob, "Width",
                 "Width. 0% is mono, 100% is the clip as it was, up to 200% twice as wide. Past 100% a mono sound, or a clip set to Mono, opens into stereo. Clips only. Double-click returns to 100%.",
                 0.0f, 2.0f, 0.0f, 1.0f, [] (float amount) { return juce::String (juce::roundToInt (amount * 100.0f)) + "%"; },
                 nullptr,
                 [this] (float)
                 {
                     return "Width " + juce::String (juce::roundToInt (widthKnob.getValue() * 100.0f)) + "%.";
                 });
        addKnob (lengthKnob, "Length",
                 "Length. How much of the sample plays, from the start. 100% is the whole sample. Lower values stop it early. Double-click restores the whole sample.",
                 0.05f, 1.0f, 0.0f, 1.0f, [] (float amount) { return percentText (amount); },
                 [this] (float amount) { rack.setLength (rack.selected, amount); },
                 [this] (float)
                 {
                     return "Pad " + juce::String (rack.selected + 1) + " plays " + percentText (lengthKnob.getValue()) + " of the sample.";
                 });
        addKnob (lowKnob, "Low cut",
                 "Low cut. Removes the bottom of the sample. Turn it up to thin the bass. Double-click turns it off.",
                 0.0f, 1.0f, 0.0f, 0.0f, [] (float amount) { return hzText (lowCutHz (amount)); },
                 [this] (float amount) { rack.setLow (rack.selected, amount); },
                 [this] (float)
                 {
                     return "Pad " + juce::String (rack.selected + 1) + " low cut " + hzText (lowCutHz (lowKnob.getValue())) + ".";
                 });
        addKnob (highKnob, "High cut",
                 "High cut. Removes the top of the sample. Turn it up to darken the hit. Double-click turns it off.",
                 0.0f, 1.0f, 0.0f, 0.0f, [] (float amount) { return hzText (highCutHz (amount)); },
                 [this] (float amount) { rack.setHigh (rack.selected, amount); },
                 [this] (float)
                 {
                     return "Pad " + juce::String (rack.selected + 1) + " high cut " + hzText (highCutHz (highKnob.getValue())) + ".";
                 });

        title.setFont (juce::FontOptions (13.0f));
        title.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
        title.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        title.setJustificationType (juce::Justification::centredLeft);
        title.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (title);

        const auto armField = [this] (EditNumber& field, ArcKnob& knob, const juce::String& name,
                                      float low, float high, float resetValue, const juce::String& tip,
                                      std::function<juce::String (float)> shown,
                                      std::function<juce::String()> status)
        {
            field.setNameText (name);
            field.setRange (low, high, resetValue);
            field.format = std::move (shown);
            field.setTooltip (tip);
            field.onBegin = [this] { beginAdsr(); };
            field.onChange = [this, &field, &knob]
            {
                if (quiet)
                    return;

                quiet = true;
                knob.setValue (field.getValue(), false);
                envelope.setValues (attackKnob.getValue(), decayKnob.getValue(),
                                    sustainKnob.getValue(), releaseKnob.getValue());
                quiet = false;
                applyAdsr();
            };
            field.onCommit = [this, status] { finishAdsr (status()); };
            addAndMakeVisible (field);
        };
        armField (attackField, attackKnob, "A", 0.0f, 2.0f, 0.0f,
                  "Attack. Fades the beginning of the sample, up to 2 seconds. Double-click clears it.",
                  [] (float seconds) { return timeText (seconds); },
                  [this] { return "Pad " + juce::String (rack.selected + 1) + " attack " + timeText (attackKnob.getValue()) + "."; });
        armField (decayField, decayKnob, "D", 0.0f, 2.0f, 0.0f,
                  "Decay. How long the hit takes to fall from full level to the sustain level. Double-click clears it.",
                  [] (float seconds) { return timeText (seconds); },
                  [this] { return "Pad " + juce::String (rack.selected + 1) + " decay " + timeText (decayKnob.getValue()) + "."; });
        armField (sustainField, sustainKnob, "S", 0.0f, 1.0f, 1.0f,
                  "Sustain. The level the sample holds after the decay. Double-click returns to full.",
                  [] (float amount) { return percentText (amount); },
                  [this] { return "Pad " + juce::String (rack.selected + 1) + " sustain " + percentText (sustainKnob.getValue()) + "."; });
        armField (releaseField, releaseKnob, "R", 0.0f, 2.0f, 0.0f,
                  "Release. Fades the end of the sample, up to 2 seconds. Double-click clears it.",
                  [] (float seconds) { return timeText (seconds); },
                  [this] { return "Pad " + juce::String (rack.selected + 1) + " release " + timeText (releaseKnob.getValue()) + "."; });
        envelope.onBegin = [this] { beginAdsr(); };
        envelope.onChange = [this] (float a, float d, float s, float r)
        {
            if (quiet)
                return;

            quiet = true;
            attackKnob.setValue (a, false);
            decayKnob.setValue (d, false);
            sustainKnob.setValue (s, false);
            releaseKnob.setValue (r, false);
            attackField.setValue (a, false);
            decayField.setValue (d, false);
            sustainField.setValue (s, false);
            releaseField.setValue (r, false);
            quiet = false;
            applyAdsr();
        };
        envelope.onCommit = [this]
        {
            finishAdsr ("Attack " + timeText (attackKnob.getValue())
                        + ", decay " + timeText (decayKnob.getValue())
                        + ", sustain " + percentText (sustainKnob.getValue())
                        + ", release " + timeText (releaseKnob.getValue()) + ".");
        };
        addAndMakeVisible (envelope);
        attackKnob.setVisible (false);
        decayKnob.setVisible (false);
        sustainKnob.setVisible (false);
        releaseKnob.setVisible (false);
        styleRackButton (resetButton);
        resetButton.setTooltip ("Put the envelope, Volume, Transpose, Fine, Pan, Width, and Length back to where they start.");
        resetButton.onClick = [this] { resetAll(); };
        addAndMakeVisible (resetButton);
        styleRackButton (powerButton);
        powerButton.setClickingTogglesState (false);
        powerButton.setTooltip ("Turn the clip's edits on or off. Off plays the clip as it was; the settings stay for On. Turning a knob turns it back on.");
        powerButton.onClick = [this]
        {
            if (rack.onClipEditPower && rack.clipEditOn)
                rack.onClipEditPower (! rack.clipEditOn());

            showPad();
        };
        addChildComponent (powerButton);
        showPad();
    }

    // Every control back to its starting value, as one undo step.
    void resetAll()
    {
        beginAdsr();

        for (auto* knob : { &volumeKnob, &attackKnob, &decayKnob, &sustainKnob, &releaseKnob,
                            &pitchKnob, &fineKnob, &lengthKnob, &lowKnob, &highKnob, &panKnob, &widthKnob })
            knob->setValue (knob->resetValue(), true);

        syncAdsr();
        finishAdsr ("Edit reset.");
    }

    void beginAdsr()
    {
        if (quiet)
            return;

        if (clipMode())
        {
            if (rack.onClipEditBegin)
                rack.onClipEditBegin();

            return;
        }

        rack.beginEdit();
    }

    void finishAdsr (const juce::String& line)
    {
        if (quiet)
            return;

        if (clipMode())
        {
            if (rack.onClipEditCommit)
                rack.onClipEditCommit();

            if (line.isNotEmpty() && rack.onStatus != nullptr)
                rack.onStatus (line);

            return;
        }

        rack.endEdit();

        if (line.isNotEmpty() && rack.onStatus != nullptr)
            rack.onStatus (line);
    }

    void applyAdsr()
    {
        if (quiet)
            return;

        if (clipMode())
        {
            pushClipEdit();
            return;
        }

        const auto& pad = rack.pads[(size_t) rack.selected];

        if (std::abs (pad.attack - attackKnob.getValue()) > 0.00005f)
            rack.setAttack (rack.selected, attackKnob.getValue());

        if (std::abs (pad.decay - decayKnob.getValue()) > 0.00005f)
            rack.setDecay (rack.selected, decayKnob.getValue());

        if (std::abs (pad.sustain - sustainKnob.getValue()) > 0.00005f)
            rack.setSustain (rack.selected, sustainKnob.getValue());

        if (std::abs (pad.release - releaseKnob.getValue()) > 0.00005f)
            rack.setRelease (rack.selected, releaseKnob.getValue());
    }

    void syncAdsr()
    {
        envelope.setValues (attackKnob.getValue(), decayKnob.getValue(),
                            sustainKnob.getValue(), releaseKnob.getValue());
        attackField.setValue (attackKnob.getValue(), false);
        decayField.setValue (decayKnob.getValue(), false);
        sustainField.setValue (sustainKnob.getValue(), false);
        releaseField.setValue (releaseKnob.getValue(), false);
    }

    bool clipMode() const
    {
        return rack.pitchEditsClip && rack.pitchEditsClip();
    }

    DrumRack::SampleEdit knobs() const
    {
        DrumRack::SampleEdit edit;
        edit.volume = volumeKnob.getValue();
        edit.attack = attackKnob.getValue();
        edit.decay = decayKnob.getValue();
        edit.sustain = sustainKnob.getValue();
        edit.release = releaseKnob.getValue();
        edit.pitch = juce::roundToInt (pitchKnob.getValue());
        edit.fine = (float) juce::roundToInt (fineKnob.getValue());
        edit.length = lengthKnob.getValue();
        edit.low = lowKnob.getValue();
        edit.high = highKnob.getValue();
        edit.pan = panKnob.getValue();
        edit.width = widthKnob.getValue();
        return edit;
    }

    void pushClipEdit()
    {
        if (rack.onClipEdit)
            rack.onClipEdit (knobs());

        refreshPower();
    }

    void refreshPower()
    {
        const bool shown = clipMode() && rack.clipEditOn != nullptr;
        const bool on = ! shown || rack.clipEditOn();
        powerButton.setVisible (shown);
        powerButton.setToggleState (on, juce::dontSendNotification);
        powerButton.setButtonText (on ? "On" : "Off");
    }

    void showPad()
    {
        const auto& pad = rack.pads[(size_t) rack.selected];
        quiet = true;
        auto heading = rack.editTitle ? rack.editTitle() : juce::String();

        if (heading.isEmpty())
        {
            const auto name = pad.name.isNotEmpty() ? pad.name : "Pad " + juce::String (rack.selected + 1);
            heading = "Pad " + juce::String (rack.selected + 1) + "  " + name;
        }
        else if (! heading.startsWith ("Clip > "))
            heading = "Clip > " + heading;

        title.setText (heading, juce::dontSendNotification);
        widthKnob.setEnabled (clipMode() && rack.clipEdit != nullptr);
        refreshPower();

        if (clipMode() && rack.clipEdit)
        {
            const auto edit = rack.clipEdit();
            volumeKnob.setValue (edit.volume, false);
            attackKnob.setValue (edit.attack, false);
            decayKnob.setValue (edit.decay, false);
            sustainKnob.setValue (edit.sustain, false);
            releaseKnob.setValue (edit.release, false);
            pitchKnob.setValue ((float) edit.pitch, false);
            fineKnob.setValue (edit.fine, false);
            lengthKnob.setValue (edit.length, false);
            lowKnob.setValue (edit.low, false);
            highKnob.setValue (edit.high, false);
            panKnob.setValue (edit.pan, false);
            widthKnob.setValue (edit.width, false);
            syncAdsr();
        }
        else
        {
            volumeKnob.setValue (pad.volume, false);
            attackKnob.setValue (pad.attack, false);
            decayKnob.setValue (pad.decay, false);
            sustainKnob.setValue (pad.sustain, false);
            releaseKnob.setValue (pad.release, false);
            const int semis = rack.shownPitch ? rack.shownPitch() : pad.pitch;
            pitchKnob.setValue ((float) semis, false);
            fineKnob.setValue (pad.fine, false);
            lengthKnob.setValue (pad.length, false);
            lowKnob.setValue (pad.low, false);
            highKnob.setValue (pad.high, false);
            panKnob.setValue (pad.pan, false);
            // Width is for clips; a pad keeps its own stereo.
            widthKnob.setValue (1.0f, false);
            syncAdsr();
        }
        quiet = false;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
    }

    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        return details.description.toString().startsWith ("clip:");
    }

    void itemDropped (const SourceDetails& details) override
    {
        if (rack.onListClip)
            rack.onListClip (details.description.toString().fromFirstOccurrenceOf ("clip:", false, false));
    }

    void resized() override
    {
        auto area = getLocalBounds().withTrimmedRight (8).reduced (0, 6);
        auto top = area.removeFromTop (18);
        resetButton.setBounds (top.removeFromRight (56).withSizeKeepingCentre (56, 20));
        top.removeFromRight (6);
        powerButton.setBounds (top.removeFromRight (44).withSizeKeepingCentre (44, 20));
        top.removeFromRight (6);
        title.setBounds (top);
        area.removeFromTop (2);
        auto knobs = area.removeFromBottom (juce::jmin (56, juce::jmax (0, area.getHeight())));
        area.removeFromBottom (juce::jmin (4, area.getHeight()));
        auto numbers = area.removeFromBottom (juce::jmin (24, juce::jmax (0, area.getHeight())));
        area.removeFromBottom (juce::jmin (4, area.getHeight()));
        envelope.setBounds (area);
        const int slot = juce::jmax (1, numbers.getWidth() / 4);
        attackField.setBounds (numbers.removeFromLeft (slot).reduced (1, 0));
        decayField.setBounds (numbers.removeFromLeft (juce::jmin (slot, numbers.getWidth())).reduced (1, 0));
        sustainField.setBounds (numbers.removeFromLeft (juce::jmin (slot, numbers.getWidth())).reduced (1, 0));
        releaseField.setBounds (numbers.reduced (1, 0));
        const int gap = 4;
        const int knobW = juce::jmax (1, (knobs.getWidth() - gap * 5) / 6);
        auto place = [&] (juce::Component& control)
        {
            control.setBounds (knobs.removeFromLeft (knobW));
            knobs.removeFromLeft (gap);
        };
        place (volumeKnob);
        place (pitchKnob);
        place (fineKnob);
        place (panKnob);
        place (widthKnob);
        place (lengthKnob);
        attackKnob.setVisible (false);
        decayKnob.setVisible (false);
        sustainKnob.setVisible (false);
        releaseKnob.setVisible (false);
        attackKnob.setBounds ({});
        decayKnob.setBounds ({});
        sustainKnob.setBounds ({});
        releaseKnob.setBounds ({});
        lowKnob.setVisible (false);
        highKnob.setVisible (false);
        lowKnob.setBounds ({});
        highKnob.setBounds ({});
    }

private:
    DrumRack& rack;
    juce::Label title;
    juce::TextButton resetButton { "Reset" };
    juce::TextButton powerButton { "On" };
    EditEnvelope envelope;
    EditNumber attackField, decayField, sustainField, releaseField;
    ArcKnob volumeKnob;
    ArcKnob attackKnob;
    ArcKnob decayKnob;
    ArcKnob sustainKnob;
    ArcKnob releaseKnob;
    ArcKnob pitchKnob;
    ArcKnob fineKnob;
    ArcKnob panKnob;
    ArcKnob widthKnob;
    ArcKnob lengthKnob;
    ArcKnob lowKnob;
    ArcKnob highKnob;
    bool quiet = false;
};

class DrumRack::RackPanel : public juce::Component
{
public:
    explicit RackPanel (DrumRack& owner) : rack (owner)
    {
        setOpaque (true);

        for (int pad = 0; pad < padCount; ++pad)
        {
            pads.add (new PadButton (rack, pad));
            addAndMakeVisible (pads.getLast());
        }

    }

    void showPad()
    {
        for (auto* padButton : pads)
            padButton->repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff000000));
    }

    void resized() override
    {
        auto area = getLocalBounds().withTrimmedRight (8).reduced (0, 6);
        const int gap = 4;
        const int columns = 4;
        const int rows = 4;
        const int across = juce::jmax (1, (area.getWidth() - gap * (columns - 1)) / columns);
        const int down = juce::jmax (1, (area.getHeight() - gap * (rows - 1)) / rows);
        const int side = juce::jmin (across, down);
        const int gridW = side * columns + gap * (columns - 1);
        const int gridH = side * rows + gap * (rows - 1);
        const int originX = area.getX() + juce::jmax (0, (area.getWidth() - gridW) / 2);
        const int originY = area.getY() + juce::jmax (0, (area.getHeight() - gridH) / 2);

        for (int row = 0; row < rows; ++row)
            for (int column = 0; column < columns; ++column)
                pads[row * columns + column]->setBounds (originX + column * (side + gap),
                                                         originY + row * (side + gap),
                                                         side, side);
    }

    DrumRack& rack;
    juce::OwnedArray<PadButton> pads;
};

class DrumRack::SeqPanel : public juce::Component
{
public:
    explicit SeqPanel (DrumRack& owner) : rack (owner)
    {
        setOpaque (true);
        // A grid click must take focus from the bar boxes, or B stays typed text.
        setWantsKeyboardFocus (true);
        styleRackButton (play);
        styleRackButton (loop);
        styleRackButton (clear);
        styleRackButton (previous);
        styleRackButton (next);
        clear.setButtonText ("Clear");
        play.setTooltip ("Play the sequence. Click again to stop.");
        previous.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x80")));
        next.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6")));
        loop.setClickingTogglesState (true);
        loop.setToggleState (true, juce::dontSendNotification);
        loop.setTooltip ("Loop. Repeat the length. Off plays the length once. The bars on screen follow playback.");
        setTransportIcons (play, record, loop);
        styleRackButton (rewind);
        setRewindIcon (rewind);
        rewind.setTooltip ("Rewind. Back to the start of the sequence. While it plays, it plays on from there.");
        rewind.onClick = [this] { rack.rewindSequence(); repaint(); };
        play.onClick = [this]
        {
            rack.setSequenceLoop (loop.getToggleState());
            rack.setSequencePlaying (! rack.isSequencePlaying());
        };
        // Rec looks like the other buttons and shows pushed in while it records.
        styleRackButton (record);
        record.setTooltip ("Record. Hit the pads, or play drum keys on a MIDI keyboard, and each hit is written onto the nearest step. Starts playback. Click again to keep the take.");
        record.onClick = [this] { rack.setRecording (! rack.isRecording()); };
        loop.onClick = [this] { rack.setSequenceLoop (loop.getToggleState()); };
        clear.onClick = [this] { rack.clearVisible(); repaint(); };
        styleRackButton (bounce);
        bounce.setButtonText ("Bounce");
        bounce.setTooltip ("Bounce the sequence. All pads as one clip, each pad on its own, or a MIDI file.");
        bounce.onClick = [this]
        {
            juce::PopupMenu menu;
            menu.addItem (1, "Bounce all to Audio");
            menu.addItem (2, "Bounce Individual");
            menu.addItem (3, "Bounce Midi");
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&bounce),
                                [this] (int result)
            {
                if (result > 0 && rack.onSequenceBounce)
                    rack.onSequenceBounce (result);
            });
        };
        addAndMakeVisible (bounce);
        previous.onClick = [this] { rack.setViewBar (rack.viewBar - 1); repaint(); };
        next.onClick = [this] { rack.setViewBar (rack.viewBar + 1); repaint(); };
        styleRackButton (gridButton);
        gridButton.setTooltip ("Sequencer grid. 1/1, 1/4, 1/8, 1/16, or 1/32. Each step is that note at the tempo. 1/4 at 120 is one beat. "
                               "No Grid places and stretches steps anywhere, and keeps them where they play. The piano roll keeps its own grid.");
        gridButton.onClick = [this]
        {
            juce::PopupMenu menu;
            const int choices[] = { 1, 4, 8, 16, 32 };

            for (const int choice : choices)
            {
                const bool whole = choice == 1 && rack.meterUnit > 0 && rack.meterBeats % rack.meterUnit == 0
                                   && rack.meterBeats / rack.meterUnit >= 1
                                   && rack.meterBeats / rack.meterUnit <= DrumRack::gridSteps;
                const bool step = choice >= rack.meterUnit && choice % rack.meterUnit == 0;
                const int per = step ? choice / rack.meterUnit : 0;
                const bool fits = whole || (choice != 1 && step && per >= 1
                                            && rack.meterBeats * per <= DrumRack::gridSteps);
                menu.addItem (choice, "1/" + juce::String (choice), fits, ! rack.freeGrid && choice == rack.gridDivision);
            }

            menu.addSeparator();
            menu.addItem (DrumRack::noGrid, "No Grid", true, rack.freeGrid);

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&gridButton),
                                [this] (int result)
            {
                if (result > 0 && rack.onGrid)
                    rack.onGrid (result);
            });
        };
        styleRackButton (velocityButton);
        velocityButton.setButtonText ("Vel");
        velocityButton.setClickingTogglesState (true);
        velocityButton.setToggleState (rack.velocityLane, juce::dontSendNotification);
        velocityButton.setTooltip ("Velocity. Show a lane under the steps for the row you last clicked. Drag a bar up or down "
                                   "to set how hard that step plays, 1 to 127. Selected steps move together.");
        velocityButton.onClick = [this]
        {
            rack.velocityLane = velocityButton.getToggleState();
            rack.saveJson();
            repaint();
        };
        addAndMakeVisible (rewind);
        addAndMakeVisible (play);
        addAndMakeVisible (record);
        addAndMakeVisible (loop);
        addAndMakeVisible (clear);
        addAndMakeVisible (gridButton);
        addAndMakeVisible (velocityButton);
        // Bars and Length open a list of bar counts. Typed boxes took room the row did not have.
        styleRackButton (barsButton);
        barsButton.setTooltip ("Bars on screen: 1, 2, 4, 8, 12, 16, 20, 24, or 32. More than the length makes the length that long. The steps resize to fit.");
        barsButton.onClick = [this]
        {
            ButtonRow::showBarCount (barsButton, rack.viewBars, ButtonRow::barChoices, false, [this] (int bars)
            {
                // More bars than the length makes the length that long, so every choice shows.
                if (bars > rack.songBars())
                    rack.setLengthBars (bars);

                rack.setViewBars (bars);
                refreshBar();
                repaint();
            });
        };
        barsButton.setButtonText ("Bars");
        addAndMakeVisible (barsButton);
        styleRackButton (lengthButton);
        lengthButton.setTooltip ("Length in measures (m is one, mm is several): 1, 2, 4, 8, 12, 16, 20, 24, or 32. Playback uses this. Loop repeats it. Off plays it once.");
        lengthButton.onClick = [this]
        {
            ButtonRow::showBarCount (lengthButton, rack.songBars(), ButtonRow::lengthChoices, true, [this] (int bars)
            {
                rack.setLengthBars (bars);
                refreshBar();
                repaint();
            });
        };
        lengthButton.setButtonText (ButtonRow::measures (rack.songBars()));
        addAndMakeVisible (lengthButton);
        hearButton.setTooltip ("Headphones. A new hit plays when you add it. Click to keep new hits quiet.");
        hearButton.setToggleState (true, juce::dontSendNotification);
        hearButton.onClick = [this] { rack.setAudition (hearButton.getToggleState()); };
        pencilButton.setTooltip ("Pencil. Click or drag to draw steps. Click it again, or press B, for the normal cursor.");
        pencilButton.setToggleState (true, juce::dontSendNotification);
        pencilButton.onClick = [this] { rack.setPencil (pencilButton.getToggleState()); };
        addAndMakeVisible (hearButton);
        addAndMakeVisible (pencilButton);
        addAndMakeVisible (previous);
        addAndMakeVisible (next);
        barLabel.setJustificationType (juce::Justification::centred);
        barLabel.setFont (juce::FontOptions (14.0f));
        barLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
        barLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        barLabel.setInterceptsMouseClicks (false, false);
        barLabel.setMinimumHorizontalScale (0.7f);
        refreshBar();
    }

    void refreshTransport()
    {
        const bool on = rack.isSequencePlaying();
        play.setToggleState (on, juce::dontSendNotification);
        record.setToggleState (rack.isRecording(), juce::dontSendNotification);
        loop.setToggleState (rack.sequenceLoop, juce::dontSendNotification);
        hearButton.setToggleState (rack.audition, juce::dontSendNotification);
        pencilButton.setToggleState (rack.isPencil(), juce::dontSendNotification);
        velocityButton.setToggleState (rack.velocityLane, juce::dontSendNotification);
    }

    void refreshBar()
    {
        const int song = rack.songBars();
        // Length and Grid are as wide as what they show, so the row is laid out again when it changes.
        const auto shownWords = lengthButton.getButtonText() + gridButton.getButtonText();
        lengthButton.setButtonText (ButtonRow::measures (song));
        const int last = juce::jmin (song, rack.viewBar + juce::jmax (1, rack.viewBars));
        barLabel.setText (rack.viewBars <= 1
                              ? juce::String (rack.viewBar + 1) + " / " + juce::String (song)
                              : juce::String (rack.viewBar + 1) + "-" + juce::String (last)
                                    + " / " + juce::String (song),
                          juce::dontSendNotification);
        gridButton.setButtonText (rack.freeGrid ? juce::String ("No Grid") : "1/" + juce::String (rack.gridDivision));

        if (lengthButton.getButtonText() + gridButton.getButtonText() != shownWords)
            resized();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff2c3238));
        auto grid = gridBounds().toFloat();
        const float gutter = rowGutter;
        auto cells = grid.withTrimmedLeft (gutter);
        // Whole song, so a step stretched in from an earlier bar still draws.
        const auto& view = shown->steps;
        const auto& spans = shown->stepLength;
        bool playing = false;
        int headBar = 0;
        int headStep = -1;
        int shownBar = 0;
        int shownBars = 1;
        int barSteps = 16;
        int song = 1;
        int cell = 1;

        {
            juce::SpinLock::ScopedLockType guard (rack.lock);
            song = rack.songBars();
            shownBar = juce::jlimit (0, song - 1, rack.viewBar);
            shownBars = juce::jlimit (1, song - shownBar, juce::jmax (1, rack.viewBars));
            playing = rack.sequenceOn;
            headBar = rack.heardBar.load();
            headStep = rack.heardStep.load();
            barSteps = juce::jmin (maxSteps, juce::jmax (1, rack.stepsPerBar));
            cell = juce::jlimit (1, barSteps, rack.cellSteps);
            std::memcpy (shown->steps, rack.steps, sizeof (shown->steps));
            std::memcpy (shown->stepLength, rack.stepLength, sizeof (shown->stepLength));
            std::memcpy (shown->stepVelocity, rack.stepVelocity, sizeof (shown->stepVelocity));
        }

        const int columns = shownBars * barSteps;
        // No Grid draws one cell for several steps; a grid draws one per step.
        const int cellCount = juce::jmax (1, columns / cell);
        const bool showHead = playing && headStep >= 0
                              && headBar >= shownBar && headBar < shownBar + shownBars;
        const int headColumn = showHead ? (headBar - shownBar) * barSteps + headStep : -1;
        const int gridX = (int) std::floor (cells.getX());
        const int gridY = (int) std::floor (cells.getY());
        const int gridR = (int) std::floor (cells.getRight());
        const int gridB = (int) std::floor (cells.getBottom());
        const int gridW = juce::jmax (1, gridR - gridX);
        const int gridH = juce::jmax (1, gridB - gridY);
        int beatSteps = 4;

        {
            juce::SpinLock::ScopedLockType guard (rack.lock);
            beatSteps = juce::jmax (1, rack.stepsPerBeat);
        }

        for (int row = 0; row < padCount; ++row)
        {
            const int y = gridEdge (gridY, row, padCount, gridH);
            const int h = juce::jmax (1, gridEdge (gridY, row + 1, padCount, gridH) - y);
            g.setColour (rack.selected == row ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (juce::String (row + 1),
                        juce::Rectangle<int> ((int) std::floor (grid.getX()), y,
                                              juce::jmax (1, (int) gutter - 4), juce::jmax (1, h)),
                        juce::Justification::centredRight, false);
        }

        // The cells, steps, and playhead are drawn in the screen's own pixels. With display
        // scaling (125%, 150%), whole app pixels fall between screen pixels, and the steps'
        // edges and the grid lines were smoothed by different amounts, so they looked off.
        const float scale = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        g.saveState();
        g.addTransform (juce::AffineTransform::scale (1.0f / scale));
        const int devX = (int) std::floor (cells.getX() * scale);
        const int devY = (int) std::floor (cells.getY() * scale);
        const int devW = juce::jmax (1, (int) std::floor (cells.getRight() * scale) - devX);
        const int devH = juce::jmax (1, (int) std::floor (cells.getBottom() * scale) - devY);
        // Like the piano roll: one bar on screen alternates the shade per beat, more bars per bar.
        const auto shadeDark = juce::Colour (0xffa3a3a3);
        const auto shadeLight = juce::Colour (0xffafafaf);
        const int shadeSteps = shownBars <= 1 ? beatSteps : barSteps;
        const int viewStart = shownBar * barSteps;

        for (int row = 0; row < padCount; ++row)
        {
            const int y = gridEdge (devY, row, padCount, devH);
            const int h = juce::jmax (1, gridEdge (devY, row + 1, padCount, devH) - y);

            for (int drawn = 0; drawn < cellCount; ++drawn)
            {
                const int x = gridEdge (devX, drawn, cellCount, devW);
                const int w = juce::jmax (1, gridEdge (devX, drawn + 1, cellCount, devW) - x);
                const auto shade = ((viewStart + drawn * cell) / shadeSteps) % 2 == 0 ? shadeDark : shadeLight;

                g.setColour (shade);
                g.fillRect (x, y, w, h);

                if (w >= 3 && h >= 3)
                {
                    g.setColour (shade.darker (0.10f));
                    g.fillRect (x + w - 1, y, 1, h);
                    g.fillRect (x, y + h - 1, w, 1);
                }
            }

            // Each step is one block from its start across the columns it lasts.
            for (int col = 0; col < song * barSteps; ++col)
            {
                const int bar = col / barSteps;
                const int step = col % barSteps;

                if (! view[row][bar][step])
                    continue;

                const int local = col - viewStart;
                const int span = spans[row][bar][step] > 0 ? (int) spans[row][bar][step] : cell;

                if (local >= columns || local + span <= 0)
                    continue;

                const int from = juce::jmax (0, local);
                const int to = juce::jmin (columns, local + span);
                const int x = gridEdge (devX, from, columns, devW);
                const int w = juce::jmax (1, gridEdge (devX, to, columns, devW) - x);
                const auto block = juce::Rectangle<int> (x, y, w, h);
                // Each cell's grid line is its own right and bottom pixel, the same pixels the
                // empty cells draw. The step fills exactly the space between those lines.
                const auto hit = w >= 3 && h >= 3 ? block.withTrimmedRight (1).withTrimmedBottom (1) : block;
                const bool picked = rack.stepBoxOn && row >= rack.stepRow0 && row <= rack.stepRow1
                                    && col >= rack.stepCol0 && col <= rack.stepCol1;
                g.setColour (Accents::get (Accents::notes));
                g.fillRect (hit);
                g.setColour (picked ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff2c3238));
                g.drawRect (hit, 1);
            }
        }

        if (showHead)
        {
            const int playX = gridEdge (devX, headColumn, columns, devW);
            g.setColour (juce::Colour (0xff2c3238));
            g.fillRect (playX, devY, juce::jmax (2, juce::roundToInt (2.0f * scale)), devH);
        }

        g.restoreState();

        if (boxing && (boxPixels.getWidth() >= 4.0f || boxPixels.getHeight() >= 4.0f))
        {
            g.setColour (juce::Colour (0x332c3238));
            g.fillRect (boxPixels);
            g.setColour (juce::Colour (0xff2c3238));
            g.drawRect (boxPixels, 1.0f);
        }

        paintLane (g, shownBar, columns, barSteps, song, gridX, gridW);
    }

    void paintLane (juce::Graphics& g, int shownBar, int columns, int barSteps, int song, int gridX, int gridW)
    {
        const auto lane = laneBounds();

        if (lane.isEmpty())
            return;

        const int row = juce::jlimit (0, padCount - 1, laneRow);
        auto label = lane.withWidth (rowGutter);
        auto body = lane.withTrimmedLeft (rowGutter);
        g.setColour (juce::Colour (0xff6e7681));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("Vel", label.withHeight (16.0f).withTrimmedRight (4.0f), juce::Justification::centredRight, false);
        g.setColour (juce::Colour (0xffe7e9ea));
        g.drawText (juce::String (row + 1), label.withTrimmedTop (16.0f).withHeight (14.0f).withTrimmedRight (4.0f),
                    juce::Justification::centredRight, false);

        g.setColour (juce::Colour (0xff1c2024));
        g.fillRect (body);
        g.setColour (juce::Colour (0xff2c3238));

        for (int column = barSteps; column < columns; column += barSteps)
            g.fillRect ((float) gridEdge (gridX, column, columns, gridW), body.getY(), 1.0f, body.getHeight());

        g.fillRect (body.getX(), body.getCentreY(), body.getWidth(), 1.0f);

        const auto inner = body.reduced (0.0f, 4.0f);
        const int viewStart = shownBar * barSteps;

        for (int local = 0; local < columns; ++local)
        {
            const int col = viewStart + local;
            const int bar = col / barSteps;

            if (bar >= song || ! shown->steps[row][bar][col % barSteps])
                continue;

            const bool chosen = rack.stepBoxOn && row >= rack.stepRow0 && row <= rack.stepRow1
                                && col >= rack.stepCol0 && col <= rack.stepCol1;
            const float x = (float) gridEdge (gridX, local, columns, gridW) + 1.0f;
            const float height = inner.getHeight() * (float) juce::jlimit (1, 127, (int) shown->stepVelocity[row][bar][col % barSteps]) / 127.0f;
            const float top = inner.getBottom() - height;
            g.setColour (chosen ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
            g.fillRect (x + 2.0f, top, 2.0f, inner.getBottom() - top);
            g.fillRect (x, top - 2.0f, 6.0f, 4.0f);
        }

        if (velocityDragging)
        {
            g.setColour (juce::Colour (0xffe7e9ea));
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (juce::String (velocityShown), body.reduced (6.0f, 2.0f), juce::Justification::topRight, false);
        }
    }

    // 32 for one line of buttons, 62 for two, and so on.
    int headerHeight = 32;

    void resized() override
    {
        // The row keeps 8 px clear at both ends. Play, Rec, and Loop are icons; the rest
        // are as wide as their longest label and 6 px either side. Too narrow for one line,
        // as in a Modular side slot, the buttons wrap onto more.
        const auto area = getLocalBounds().withTrimmedTop (4).withTrimmedLeft (8).withTrimmedRight (8);
        const auto fit = [this] (juce::TextButton& button, std::initializer_list<const char*> words)
        {
            const auto font = getLookAndFeel().getTextButtonFont (button, ButtonRow::rowHeight);
            int widest = 0;

            for (const auto* word : words)
                widest = juce::jmax (widest, juce::GlyphArrangement::getStringWidthInt (font, word));

            return widest + 16;   // the theme keeps 6 px clear each side and never squeezes the text
        };
        constexpr int iconW = 28;
        const int rows = ButtonRow::flow (area,
                                        { { &rewind, iconW }, { &play, iconW }, { &record, iconW }, { &loop, iconW },
                                          { &clear, fit (clear, { "Clear" }) },
                                          { &bounce, fit (bounce, { "Bounce" }) },
                                          { &velocityButton, fit (velocityButton, { "Vel" }) },
                                          { &gridButton, fit (gridButton, { gridButton.getButtonText().toRawUTF8(), "1/16" }) },
                                          { &barsButton, fit (barsButton, { "Bars" }) },
                                          { &lengthButton, fit (lengthButton, { lengthButton.getButtonText().toRawUTF8(), "8 mm" }) } },
                                        { { &previous, 28 }, { &next, 28 }, { &pencilButton, 28 }, { &hearButton, 28 } });
        const int wanted = ButtonRow::headerFor (rows);

        if (wanted != headerHeight)
        {
            headerHeight = wanted;
            repaint();
        }
    }

    juce::MouseCursor getMouseCursor() override
    {
        if (pan.active)
            return juce::MouseCursor::DraggingHandCursor;

        const auto mouse = getMouseXYRelative().toFloat();
        int row = 0;
        int startCol = 0;
        int length = 0;
        bool atStart = false;
        const auto lane = laneBounds();

        if (velocityDragging || (lane.contains (mouse) && mouse.x >= lane.getX() + rowGutter))
            return juce::MouseCursor::UpDownResizeCursor;

        if (resizing)
            return noteEdgeCursor (resizeAtStart);

        if (moving)
            return closedHandCursor();

        if (edgeAt (mouse, row, startCol, length, atStart))
            return noteEdgeCursor (atStart);

        if (rack.isPencil() && gridBounds().toFloat().withTrimmedLeft (rowGutter).contains (mouse))
            return rack.toolCursor();

        int bar = 0;
        int column = 0;

        if (cellAt (mouse, row, bar, column)
            && rack.stepSpanAt (row, bar * juce::jmax (1, rack.stepsPerBar) + column, startCol, length))
            return openHandCursor();

        return juce::MouseCursor::NormalCursor;
    }

    void beginMove (int row, int start, int col)
    {
        const bool inBox = rack.stepBoxOn && row >= rack.stepRow0 && row <= rack.stepRow1
                           && start >= rack.stepCol0 && start <= rack.stepCol1;
        grabWasOnly = inBox && rack.stepRow0 == row && rack.stepRow1 == row
                      && rack.stepCol0 == start && rack.stepCol1 == start;
        grabbedRow = row;
        grabbedCol = start;

        if (! inBox)
            rack.setStepSelection (row, row, start, start);

        moveBoxRow0 = rack.stepRow0;
        moveBoxRow1 = rack.stepRow1;
        moveBoxCol0 = rack.stepCol0;
        moveBoxCol1 = rack.stepCol1;
        moveItems.clear();

        {
            juce::SpinLock::ScopedLockType guard (rack.lock);
            std::memcpy (moveBase->steps, rack.steps, sizeof (moveBase->steps));
            std::memcpy (moveBase->stepLength, rack.stepLength, sizeof (moveBase->stepLength));
            std::memcpy (moveBase->stepVelocity, rack.stepVelocity, sizeof (moveBase->stepVelocity));
        }

        const int barSteps = juce::jmax (1, rack.stepsPerBar);

        for (int pad = moveBoxRow0; pad <= moveBoxRow1; ++pad)
            for (int step = moveBoxCol0; step <= moveBoxCol1; ++step)
                if (step / barSteps < barCount && moveBase->steps[pad][step / barSteps][step % barSteps])
                    moveItems.push_back ({ pad, step });

        moveAnchorRow = row;
        moveAnchorCol = col;
        moveRowShift = 0;
        moveColShift = 0;
        moving = true;
        moved = false;
        rack.beginEdit();
        updateMouseCursor();
        repaint();
    }

    void dragMove (juce::Point<float> position, int distance)
    {
        if ((! moved && distance < 4) || moveItems.empty())
            return;

        const auto cells = gridBounds().toFloat().withTrimmedLeft (rowGutter);

        if (cells.isEmpty())
            return;

        position = { juce::jlimit (cells.getX(), cells.getRight() - 1.0f, position.x),
                     juce::jlimit (cells.getY(), cells.getBottom() - 1.0f, position.y) };
        int row = 0;
        int bar = 0;
        int column = 0;

        if (! cellAt (position, row, bar, column))
            return;

        moved = true;
        const int barSteps = juce::jmax (1, rack.stepsPerBar);
        const int total = rack.songBars() * barSteps;
        int firstCol = total;
        int lastEnd = 0;
        int lowPad = padCount;
        int highPad = 0;

        for (const auto& item : moveItems)
        {
            const int length = (int) moveBase->stepLength[item.pad][item.col / barSteps][item.col % barSteps];
            firstCol = juce::jmin (firstCol, item.col);
            lastEnd = juce::jmax (lastEnd, item.col + rack.coverOf (length));
            lowPad = juce::jmin (lowPad, item.pad);
            highPad = juce::jmax (highPad, item.pad);
        }

        const int colShift = juce::jlimit (-firstCol, juce::jmax (-firstCol, total - lastEnd),
                                           bar * barSteps + column - moveAnchorCol);
        const int rowShift = juce::jlimit (-lowPad, padCount - 1 - highPad, row - moveAnchorRow);

        if (colShift == moveColShift && rowShift == moveRowShift)
            return;

        const bool newRow = rowShift != moveRowShift;
        moveColShift = colShift;
        moveRowShift = rowShift;
        rack.moveStepsOver (*moveBase, moveItems, rowShift, colShift);
        rack.setStepSelection (moveBoxRow0 + rowShift, moveBoxRow1 + rowShift,
                               moveBoxCol0 + colShift, moveBoxCol1 + colShift);
        laneRow = grabbedRow + rowShift;

        if (newRow)
            rack.previewPad (grabbedRow + rowShift);

        repaint();
    }

    void endMove()
    {
        moving = false;
        moveItems.clear();

        if (moved)
            rack.saveJson();
        else if (grabWasOnly)
            rack.clearStepSelection();
        else
            rack.setStepSelection (grabbedRow, grabbedRow, grabbedCol, grabbedCol);

        rack.endEdit();
        updateMouseCursor();
        repaint();
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        // The middle button grabs the grid and moves it a bar at a time when zoomed in.
        if (pan.begin (event))
        {
            updateMouseCursor();
            return;
        }

        int row = 0;
        int bar = 0;
        int column = 0;
        const auto lane = laneBounds();

        if (lane.contains (event.position))
        {
            if (event.position.x < lane.getX() + rowGutter || event.mods.isPopupMenu())
                return;

            velocityTargets = velocityTargetsAt (event.position.x);

            if (velocityTargets.empty())
                return;

            rack.beginEdit();
            velocityDragging = true;
            velocityShown = velocityAt (event.position.y);
            rack.setStepVelocities (velocityTargets, velocityShown);
            repaint();
            return;
        }

        if (! cellAt (event.position, row, bar, column))
        {
            if (gutterAt (event.position, row))
            {
                laneRow = row;
                rack.clearStepSelection();
                rack.select (row);
                rack.previewPad (row);
                repaint();
            }

            return;
        }

        laneRow = row;

        const int barSteps = juce::jmax (1, rack.stepsPerBar);
        const int absCol = bar * barSteps + column;
        int coverStart = 0;
        int coverLength = 0;
        const bool covered = rack.stepSpanAt (row, absCol, coverStart, coverLength);

        if (event.mods.isPopupMenu())
        {
            if (covered)
            {
                // Erasing is the right-click here, so the device menu stays away.
                gridMenuOpenedMs() = juce::Time::getMillisecondCounter();
                rack.setStep (row, coverStart / barSteps, coverStart % barSteps, false);
                repaint();
            }
            else
            {
                showGridMenu (*this, "Clear sequence", [this] { rack.clearVisible(); repaint(); });
            }

            return;
        }

        bool atStart = false;

        if (edgeAt (event.position, row, coverStart, coverLength, atStart))
        {
            rack.beginEdit();
            resizing = true;
            resizeAtStart = atStart;
            resizeRow = row;
            resizeStart = coverStart;
            resizeEnd = coverStart + coverLength;
            resizeShown = coverStart;

            {
                juce::SpinLock::ScopedLockType guard (rack.lock);
                std::memcpy (resizeSteps, rack.steps[row], sizeof (resizeSteps));
                std::memcpy (resizeLengths, rack.stepLength[row], sizeof (resizeLengths));
                std::memcpy (resizeVelocity, rack.stepVelocity[row], sizeof (resizeVelocity));
            }

            return;
        }

        if (event.getNumberOfClicks() >= 2)
        {
            // In pen mode the first click already set the step; a second toggle would clear it.
            if (! rack.isPencil() && ! covered)
            {
                rack.setStep (row, bar, column, true);
                rack.setStepSelection (row, row, absCol, absCol);
                repaint();
            }

            return;
        }

        if (! rack.isPencil())
        {
            if (covered)
            {
                beginMove (row, coverStart, absCol);
                return;
            }

            boxing = true;
            boxAnchor = event.position;
            boxPixels = {};
            return;
        }

        painting = true;
        paintOn = ! covered;
        lastRow = row;
        lastBar = bar;
        lastStep = column;
        lastPaintCol = absCol;

        if (covered)
            rack.setStep (row, coverStart / barSteps, coverStart % barSteps, false);
        else
            rack.setStep (row, bar, column, true);

        repaint();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (pan.active)
        {
            const auto cells = gridBounds().toFloat().withTrimmedLeft (rowGutter);
            const int song = rack.songBars();
            const int shownBar = juce::jlimit (0, juce::jmax (0, song - 1), rack.viewBar);
            const int shownBars = juce::jlimit (1, juce::jmax (1, song - shownBar), juce::jmax (1, rack.viewBars));
            int bars = 0;
            int rowsMoved = 0;
            pan.drag (event, cells.getWidth() / (float) shownBars, 0.0f, bars, rowsMoved);

            // Dragging right brings earlier bars in.
            if (bars != 0 && rack.viewBars < song)
            {
                rack.setViewBar (rack.viewBar - bars);
                repaint();
            }

            return;
        }

        if (velocityDragging)
        {
            const int dragged = velocityAt (event.position.y);

            if (dragged != velocityShown)
            {
                velocityShown = dragged;
                rack.setStepVelocities (velocityTargets, velocityShown);
                repaint();
            }

            return;
        }

        if (resizing)
        {
            int row = 0;
            int bar = 0;
            int column = 0;

            if (! cellAt (event.position, row, bar, column))
                return;

            const int barSteps = juce::jmax (1, rack.stepsPerBar);
            const int total = rack.songBars() * barSteps;
            const int col = bar * barSteps + column;
            int newStart = resizeStart;
            int newLength = resizeEnd - resizeStart;

            if (resizeAtStart)
            {
                newStart = juce::jlimit (0, resizeEnd - 1, col);
                newLength = resizeEnd - newStart;
            }
            else
            {
                newLength = juce::jlimit (resizeStart + 1, total, col + 1) - resizeStart;
            }

            int appliedStart = 0;
            int appliedLength = 0;

            if (rack.resizeStepOver (resizeSteps, resizeLengths, resizeVelocity, resizeRow, resizeStart, newStart, newLength,
                                     appliedStart, appliedLength))
            {
                if (rack.stepBoxOn && rack.stepRow0 == resizeRow && rack.stepRow1 == resizeRow
                    && rack.stepCol0 == resizeShown && rack.stepCol1 == resizeShown)
                    rack.setStepSelection (resizeRow, resizeRow, appliedStart, appliedStart);

                resizeShown = appliedStart;
                repaint();
            }

            return;
        }

        if (moving)
        {
            dragMove (event.position, event.getDistanceFromDragStart());
            return;
        }

        if (boxing)
        {
            const float x = juce::jmin (boxAnchor.x, event.position.x);
            const float y = juce::jmin (boxAnchor.y, event.position.y);
            boxPixels = { x, y,
                          std::abs (boxAnchor.x - event.position.x),
                          std::abs (boxAnchor.y - event.position.y) };
            int rowA = 0;
            int barA = 0;
            int columnA = 0;
            int rowB = 0;
            int barB = 0;
            int columnB = 0;

            if (cellAt (boxAnchor, rowA, barA, columnA) && cellAt (event.position, rowB, barB, columnB))
            {
                const int barSteps = juce::jmax (1, rack.stepsPerBar);
                rack.setStepSelection (rowA, rowB, barA * barSteps + columnA, barB * barSteps + columnB);
            }

            repaint();
            return;
        }

        if (! painting)
            return;

        int row = 0;
        int bar = 0;
        int column = 0;

        if (! cellAt (event.position, row, bar, column))
            return;

        if (row == lastRow && bar == lastBar && column == lastStep)
            return;

        if (rack.freeGrid)
        {
            // The steps are finer than the cells, so a drag adds one hit per cell, not one per step,
            // and erases whole steps.
            const int barSteps = juce::jmax (1, rack.stepsPerBar);
            const int absCol = bar * barSteps + column;
            int coverStart = 0;
            int coverLength = 0;
            const bool covered = rack.stepSpanAt (row, absCol, coverStart, coverLength);

            if (paintOn)
            {
                if (covered || (row == lastRow && std::abs (absCol - lastPaintCol) < rack.cellSteps))
                    return;

                rack.setStep (row, bar, column, true);
                lastPaintCol = absCol;
            }
            else if (covered)
            {
                rack.setStep (row, coverStart / barSteps, coverStart % barSteps, false);
            }

            lastRow = row;
            lastBar = bar;
            lastStep = column;
            repaint();
            return;
        }

        lastRow = row;
        lastBar = bar;
        lastStep = column;
        rack.setStep (row, bar, column, paintOn);
        repaint();
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        if (pan.end())
        {
            rack.applyPencilCursor();
            return;
        }

        if (velocityDragging)
        {
            velocityDragging = false;
            velocityTargets.clear();
            rack.saveJson();
            rack.endEdit();
            repaint();
            return;
        }

        if (resizing)
        {
            resizing = false;

            // Edges cover most of a narrow step, so a press that never drags is still a click on it.
            if (resizeShown == resizeStart && ! event.mouseWasDraggedSinceMouseDown())
            {
                const int barSteps = juce::jmax (1, rack.stepsPerBar);

                if (rack.isPencil())
                    rack.setStep (resizeRow, resizeStart / barSteps, resizeStart % barSteps, false);
                else
                    rack.setStepSelection (resizeRow, resizeRow, resizeStart, resizeStart);
            }

            rack.saveJson();
            rack.endEdit();
            repaint();
            return;
        }

        if (moving)
        {
            endMove();
            return;
        }

        if (boxing)
        {
            const bool drag = boxPixels.getWidth() >= 4.0f || boxPixels.getHeight() >= 4.0f;
            boxing = false;
            boxPixels = {};

            if (! drag)
            {
                int row = 0;
                int bar = 0;
                int column = 0;
                int start = 0;
                int length = 0;

                // A click picks the step under it. An empty cell clears the pick.
                if (cellAt (boxAnchor, row, bar, column)
                    && rack.stepSpanAt (row, bar * juce::jmax (1, rack.stepsPerBar) + column, start, length))
                {
                    const bool same = rack.stepBoxOn && rack.stepRow0 == row && rack.stepRow1 == row
                                   && rack.stepCol0 == start && rack.stepCol1 == start;

                    if (same)
                        rack.clearStepSelection();
                    else
                        rack.setStepSelection (row, row, start, start);
                }
                else
                {
                    rack.clearStepSelection();
                }
            }

            repaint();
        }

        painting = false;
    }

    bool edgeAt (juce::Point<float> position, int& row, int& startCol, int& length, bool& atStart) const
    {
        // The pen keeps its cursor and draws; note edges resize only with the pen off.
        if (rack.isPencil())
            return false;

        int bar = 0;
        int column = 0;

        if (! cellAt (position, row, bar, column))
            return false;

        const int barSteps = juce::jmax (1, rack.stepsPerBar);

        if (! rack.stepSpanAt (row, bar * barSteps + column, startCol, length))
            return false;

        const auto cells = gridBounds().toFloat().withTrimmedLeft (rowGutter);
        const int song = rack.songBars();
        const int shownBar = juce::jlimit (0, song - 1, rack.viewBar);
        const int shownBars = juce::jlimit (1, song - shownBar, juce::jmax (1, rack.viewBars));
        const int columns = shownBars * barSteps;
        const float colW = cells.getWidth() / (float) juce::jmax (1, columns);
        const int local = startCol - shownBar * barSteps;
        const float left = cells.getX() + colW * (float) juce::jmax (0, local);
        const float right = cells.getX() + colW * (float) juce::jmin (columns, local + length);
        const float edge = juce::jlimit (3.0f, juce::jmax (3.0f, colW * 0.45f), 8.0f);
        // Too narrow for two edges and a middle, so each half resizes its own side.
        const bool shortNote = right - left <= edge * 2.0f + 1.0f;
        const bool onStart = local >= 0 && (shortNote ? position.x < (left + right) * 0.5f : position.x <= left + edge);
        const bool onEnd = local + length <= columns && (shortNote ? position.x >= (left + right) * 0.5f : position.x >= right - edge);

        if (! onStart && ! onEnd)
            return false;

        atStart = onStart && ! onEnd;
        return true;
    }

private:
    juce::Rectangle<int> fullGridBounds() const
    {
        return getLocalBounds().withTrimmedTop (headerHeight).withTrimmedRight (8).withTrimmedBottom (6);
    }

    juce::Rectangle<int> gridBounds() const
    {
        auto area = fullGridBounds();

        if (rack.velocityLane)
            area.removeFromBottom (juce::jmin (area.getHeight() / 3, (int) (laneHeight + laneGap)));

        return area;
    }

    juce::Rectangle<float> laneBounds() const
    {
        if (! rack.velocityLane)
            return {};

        return fullGridBounds().toFloat().withTop ((float) gridBounds().getBottom() + laneGap);
    }

    int velocityAt (float y) const
    {
        const auto lane = laneBounds().reduced (0.0f, 4.0f);

        if (lane.getHeight() <= 1.0f)
            return defaultVelocity;

        const float amount = (lane.getBottom() - y) / lane.getHeight();
        return juce::jlimit (1, 127, 1 + juce::roundToInt (amount * 126.0f));
    }

    // The lane row's step whose bar sits under x. A selected step brings the rest of the selection.
    std::vector<StepRef> velocityTargetsAt (float x) const
    {
        std::vector<StepRef> found;
        const auto cells = gridBounds().toFloat().withTrimmedLeft (rowGutter);
        const int gridX = (int) std::floor (cells.getX());
        const int gridW = juce::jmax (1, (int) std::floor (cells.getRight()) - gridX);
        const int row = juce::jlimit (0, padCount - 1, laneRow);
        juce::SpinLock::ScopedLockType guard (rack.lock);
        const int barSteps = juce::jmax (1, rack.stepsPerBar);
        const int song = rack.songBars();
        const int shownBar = juce::jlimit (0, song - 1, rack.viewBar);
        const int shownBars = juce::jlimit (1, song - shownBar, juce::jmax (1, rack.viewBars));
        const int columns = shownBars * barSteps;
        const int viewStart = shownBar * barSteps;
        const float reach = juce::jmax (6.0f, (float) gridW / (float) columns * 0.5f);
        float bestGap = reach;
        int best = -1;

        for (int local = 0; local < columns; ++local)
        {
            const int col = viewStart + local;

            if (! rack.steps[row][col / barSteps][col % barSteps])
                continue;

            const float gap = std::abs ((float) gridEdge (gridX, local, columns, gridW) + 3.0f - x);

            if (gap <= bestGap)
            {
                bestGap = gap;
                best = col;
            }
        }

        if (best < 0)
            return found;

        const bool inBox = rack.stepBoxOn && row >= rack.stepRow0 && row <= rack.stepRow1
                           && best >= rack.stepCol0 && best <= rack.stepCol1;

        if (! inBox)
        {
            found.push_back ({ row, best });
            return found;
        }

        for (int pad = rack.stepRow0; pad <= rack.stepRow1; ++pad)
            for (int col = rack.stepCol0; col <= rack.stepCol1; ++col)
                if (col / barSteps < barCount && rack.steps[pad][col / barSteps][col % barSteps])
                    found.push_back ({ pad, col });

        return found;
    }

    static constexpr float laneHeight = 64.0f;
    static constexpr float laneGap = 6.0f;

    bool gutterAt (juce::Point<float> position, int& row) const
    {
        auto grid = gridBounds().toFloat();

        if (! grid.contains (position) || position.x > grid.getX() + rowGutter)
            return false;

        row = juce::jlimit (0, padCount - 1, (int) ((position.y - grid.getY()) / (grid.getHeight() / (float) padCount)));
        return true;
    }

    bool cellAt (juce::Point<float> position, int& row, int& bar, int& column) const
    {
        auto cells = gridBounds().toFloat().withTrimmedLeft (rowGutter);

        if (! cells.contains (position) || cells.getWidth() <= 0.0f || cells.getHeight() <= 0.0f)
            return false;

        row = juce::jlimit (0, padCount - 1,
                            (int) ((position.y - cells.getY()) / (cells.getHeight() / (float) padCount)));
        const int barSteps = juce::jmax (1, rack.stepsPerBar);
        const int song = rack.songBars();
        const int shownBar = juce::jlimit (0, song - 1, rack.viewBar);
        const int shownBars = juce::jlimit (1, song - shownBar, juce::jmax (1, rack.viewBars));
        const int columns = shownBars * barSteps;
        const int index = juce::jlimit (0, columns - 1,
                                        (int) ((position.x - cells.getX()) / (cells.getWidth() / (float) columns)));
        bar = shownBar + index / barSteps;
        column = index % barSteps;
        return true;
    }

    static constexpr float rowGutter = 28.0f;
    GridPan pan;

    DrumRack& rack;
    IconButton rewind;
    IconButton play;
    IconButton record;
    IconButton loop;
    juce::TextButton clear;
    juce::TextButton bounce;
    juce::TextButton gridButton;
    juce::TextButton velocityButton;
    juce::TextButton barsButton;
    juce::TextButton lengthButton;
    juce::TextButton previous;
    juce::TextButton next;
    // Paint copies the pattern here, so a repaint does not put it on the stack.
    std::unique_ptr<Pattern> shown = std::make_unique<Pattern>();
    int laneRow = 0;
    bool velocityDragging = false;
    int velocityShown = defaultVelocity;
    std::vector<StepRef> velocityTargets;
    int lastPaintCol = -1;
    ToolIcon hearButton;
    ToolIcon pencilButton;
    juce::Label barLabel;
    bool painting = false;
    bool paintOn = true;
    int lastRow = -1;
    int lastBar = -1;
    int lastStep = -1;
    bool boxing = false;
    juce::Point<float> boxAnchor;
    juce::Rectangle<float> boxPixels;
    bool moving = false;
    bool moved = false;
    bool grabWasOnly = false;
    int grabbedRow = 0;
    int grabbedCol = 0;
    int moveAnchorRow = 0;
    int moveAnchorCol = 0;
    int moveRowShift = 0;
    int moveColShift = 0;
    int moveBoxRow0 = 0;
    int moveBoxRow1 = 0;
    int moveBoxCol0 = 0;
    int moveBoxCol1 = 0;
    std::vector<StepRef> moveItems;
    std::unique_ptr<Pattern> moveBase = std::make_unique<Pattern>();
    bool resizing = false;
    bool resizeAtStart = false;
    int resizeRow = 0;
    int resizeStart = 0;
    int resizeEnd = 1;
    int resizeShown = 0;
    bool resizeSteps[barCount][maxSteps] {};
    juce::uint16 resizeLengths[barCount][maxSteps] {};
    juce::uint8 resizeVelocity[barCount][maxSteps] {};

public:
    void setAuditionIcon (const juce::Image& image) { hearButton.setIcon (image); }
    void setPencilIcon (const juce::Image& penImage) { pencilButton.setIcon (penImage); }
};

DrumRack::DrumRack()
    : rack (std::make_unique<RackPanel> (*this)),
      sequence (std::make_unique<SeqPanel> (*this)),
      editor (std::make_unique<EditPanel> (*this))
{
    std::fill_n (&stepVelocity[0][0][0], padCount * barCount * maxSteps, (juce::uint8) defaultVelocity);
    startTimerHz (20);
}

DrumRack::~DrumRack()
{
    stopTimer();

    if (recordSavePending || recordDirty.load())
        saveJson();
}

juce::Component* DrumRack::rackPanel() { return rack.get(); }
juce::Component* DrumRack::sequencePanel() { return sequence.get(); }
juce::Component* DrumRack::editPanel() { return editor.get(); }

void DrumRack::setStorage (const juce::File& folder)
{
    storage = folder;
    storage.createDirectory();
}

void DrumRack::setFormatManager (juce::AudioFormatManager* next)
{
    formats = next;
}

void DrumRack::refreshRateAudio()
{
    const double rate = liveRate.load();

    if (rate < 1000.0)
        return;

    for (int index = 0; index < padCount; ++index)
    {
        std::shared_ptr<juce::AudioBuffer<float>> source;
        double sourceRate = 0.0;

        {
            juce::SpinLock::ScopedLockType guard (lock);
            const auto& pad = pads[(size_t) index];

            if (pad.audio == nullptr || pad.sampleRate < 1000.0 || std::abs (pad.sampleRate - rate) < 0.5)
                continue;

            if (pad.rateAudio != nullptr && pad.rateSource == pad.audio && std::abs (pad.rateAudioRate - rate) < 0.5)
                continue;

            source = pad.audio;
            sourceRate = pad.sampleRate;
        }

        // Long samples keep the live read, so the screen never stalls on one.
        if (source->getNumSamples() > (int) (sourceRate * 20.0))
            continue;

        auto converted = std::make_shared<juce::AudioBuffer<float>> (resampleHq (*source, sourceRate, rate));
        std::shared_ptr<juce::AudioBuffer<float>> replaced;

        {
            juce::SpinLock::ScopedLockType guard (lock);
            auto& pad = pads[(size_t) index];

            if (pad.audio != source)
                continue;

            replaced = std::move (pad.rateAudio);
            pad.rateAudio = std::move (converted);
            pad.rateSource = source;
            pad.rateAudioRate = rate;
        }

        return; // one pad per tick keeps each tick short
    }
}

void DrumRack::timerCallback()
{
    refreshRateAudio();

    const auto mask = hits.exchange (0);
    auto rackDirty = mask != 0;

    for (int pad = 0; pad < padCount; ++pad)
    {
        if ((mask & hitBit (pad)) != 0)
        {
            flash[pad] = 5;
            rackDirty = true;
        }
        else if (flash[pad] > 0)
        {
            --flash[pad];
            rackDirty = true;
        }
    }

    if (rackDirty && rack != nullptr)
        rack->repaint();

    bool chased = false;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (sequenceOn)
        {
            const int bar = heardBar.load();

            const int song = songBars();
            const int window = juce::jlimit (1, song, juce::jmax (1, viewBars));

            if (bar >= 0 && bar < song
                && (bar < viewBar || bar >= viewBar + window))
            {
                viewBar = juce::jlimit (0, juce::jmax (0, song - window), bar);
                chased = true;
            }
        }
    }

    if (chased && sequence != nullptr)
        sequence->refreshBar();

    if (sequence != nullptr && (sequenceOn || heardStep.load() >= 0))
        sequence->repaint();

    if (recordDirty.exchange (false) && ! recordSavePending)
    {
        recordSavePending = true;
        recordSaveSince = juce::Time::getMillisecondCounterHiRes();
    }

    if (recordSavePending && (! isRecording() || juce::Time::getMillisecondCounterHiRes() - recordSaveSince >= 2000.0))
    {
        recordSavePending = false;
        saveJson();
    }

    const bool playing = isSequencePlaying();

    if (playing != wasPlaying)
    {
        wasPlaying = playing;

        if (! playing && recording.load())
            setRecording (false);

        if (sequence != nullptr)
            sequence->refreshTransport();

        if (onSequence)
            onSequence (playing);
    }
}

void DrumRack::load()
{
    if (formats == nullptr || storage == juce::File())
        return;

    const auto jsonFile = storage.getChildFile ("rack.json");

    if (jsonFile.existsAsFile())
    {
        const auto parsed = juce::JSON::parse (jsonFile);
        const auto* object = parsed.getDynamicObject();

        if (object != nullptr)
        {
            sequenceLoop = object->hasProperty ("loop") ? (bool) object->getProperty ("loop") : true;
            audition = ! object->hasProperty ("hear") || (bool) object->getProperty ("hear");
            pencil.store (! object->hasProperty ("pencil") || (bool) object->getProperty ("pencil"));
            viewBars = juce::jlimit (1, barCount, object->hasProperty ("bars") ? (int) object->getProperty ("bars") : 1);
            viewBar = juce::jlimit (0, juce::jmax (0, barCount - viewBars), (int) object->getProperty ("bar"));
            lengthBars = object->hasProperty ("length")
                             ? juce::jlimit (1, barCount, (int) object->getProperty ("length"))
                             : viewBars;
            viewBars = juce::jlimit (1, lengthBars, viewBars);
            viewBar = juce::jlimit (0, juce::jmax (0, lengthBars - viewBars), viewBar);
            const auto pattern = object->getProperty ("steps").toString();
            const auto list = object->getProperty ("pads");

            if (auto* padsVar = list.getArray())
            {
                for (int pad = 0; pad < juce::jmin (padCount, padsVar->size()); ++pad)
                {
                    const auto* item = padsVar->getReference (pad).getDynamicObject();

                    if (item == nullptr)
                        continue;

                    pads[(size_t) pad].name = item->getProperty ("name").toString();
                    pads[(size_t) pad].volume = juce::jlimit (0.0f, 1.0f, (float) (double) item->getProperty ("volume"));
                    pads[(size_t) pad].pitch = juce::jlimit (-24, 24, (int) item->getProperty ("pitch"));
                    pads[(size_t) pad].fine = juce::jlimit (-100.0f, 100.0f, (float) (double) item->getProperty ("fine"));
                    pads[(size_t) pad].reverse = (bool) item->getProperty ("reverse");
                    pads[(size_t) pad].length = juce::jlimit (0.05f, 1.0f, (float) (double) item->getProperty ("length"));

                    if (item->hasProperty ("regionStart"))
                        pads[(size_t) pad].regionStart = juce::jlimit (0.0f, 0.95f, (float) (double) item->getProperty ("regionStart"));

                    if (pads[(size_t) pad].regionStart + pads[(size_t) pad].length > 1.0f)
                        pads[(size_t) pad].length = juce::jmax (0.05f, 1.0f - pads[(size_t) pad].regionStart);

                    if (item->hasProperty ("attack"))
                        pads[(size_t) pad].attack = juce::jlimit (0.0f, 2.0f, (float) (double) item->getProperty ("attack"));

                    if (item->hasProperty ("decay"))
                        pads[(size_t) pad].decay = juce::jlimit (0.0f, 2.0f, (float) (double) item->getProperty ("decay"));

                    if (item->hasProperty ("sustain"))
                        pads[(size_t) pad].sustain = juce::jlimit (0.0f, 1.0f, (float) (double) item->getProperty ("sustain"));

                    if (item->hasProperty ("release"))
                        pads[(size_t) pad].release = juce::jlimit (0.0f, 2.0f, (float) (double) item->getProperty ("release"));

                    if (item->hasProperty ("low"))
                        pads[(size_t) pad].low = juce::jlimit (0.0f, 1.0f, (float) (double) item->getProperty ("low"));

                    if (item->hasProperty ("high"))
                        pads[(size_t) pad].high = juce::jlimit (0.0f, 1.0f, (float) (double) item->getProperty ("high"));

                    if (item->hasProperty ("pan"))
                        pads[(size_t) pad].pan = juce::jlimit (-1.0f, 1.0f, (float) (double) item->getProperty ("pan"));

                    pads[(size_t) pad].mono = (bool) item->getProperty ("mono");

                    pads[(size_t) pad].sourceId = item->getProperty ("clip").toString();
                }
            }

            // Older saves hold 16 or 32 steps a bar.
            const int perBar = pattern.length() / (padCount * barCount);
            const int width = perBar >= maxSteps ? maxSteps : perBar >= 32 ? 32 : perBar >= 16 ? 16 : 0;
            velocityLane = object->hasProperty ("velocityLane") && (bool) object->getProperty ("velocityLane");

            if (width > 0)
                for (int pad = 0; pad < padCount && pattern.length() >= (pad + 1) * barCount * width; ++pad)
                    for (int bar = 0; bar < barCount; ++bar)
                        for (int step = 0; step < width && step < maxSteps; ++step)
                        {
                            const int at = (pad * barCount + bar) * width + step;
                            steps[pad][bar][step] = pattern[at] == '1';
                        }

            if (auto* stretched = object->getProperty ("stepLengths").getArray())
                for (const auto& entry : *stretched)
                    if (auto* parts = entry.getArray(); parts != nullptr && parts->size() >= 4)
                    {
                        const int pad = (int) (*parts)[0];
                        const int bar = (int) (*parts)[1];
                        const int step = (int) (*parts)[2];

                        if (juce::isPositiveAndBelow (pad, padCount) && juce::isPositiveAndBelow (bar, barCount)
                            && juce::isPositiveAndBelow (step, maxSteps))
                            stepLength[pad][bar][step] = (juce::uint16) juce::jlimit (0, barCount * maxSteps, (int) (*parts)[3]);
                    }

            if (auto* levels = object->getProperty ("stepVelocity").getArray())
                for (const auto& entry : *levels)
                    if (auto* parts = entry.getArray(); parts != nullptr && parts->size() >= 4)
                    {
                        const int pad = (int) (*parts)[0];
                        const int bar = (int) (*parts)[1];
                        const int step = (int) (*parts)[2];

                        if (juce::isPositiveAndBelow (pad, padCount) && juce::isPositiveAndBelow (bar, barCount)
                            && juce::isPositiveAndBelow (step, maxSteps))
                            stepVelocity[pad][bar][step] = (juce::uint8) juce::jlimit (1, 127, (int) (*parts)[3]);
                    }
        }
    }

    for (int pad = 0; pad < padCount; ++pad)
    {
        const auto file = storage.getChildFile ("pad-" + juce::String (pad + 1).paddedLeft ('0', 2) + ".wav");

        if (! file.existsAsFile())
            continue;

        std::unique_ptr<juce::AudioFormatReader> reader (formats->createReaderFor (file));

        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels <= 0)
            continue;

        const int samples = (int) juce::jmin (reader->lengthInSamples, (juce::int64) reader->sampleRate * 60);
        auto buffer = std::make_shared<juce::AudioBuffer<float>> ((int) reader->numChannels, samples);

        if (! reader->read (buffer.get(), 0, samples, 0, true, true))
            continue;

        pads[(size_t) pad].audio = std::move (buffer);
        pads[(size_t) pad].sampleRate = reader->sampleRate;

        if (pads[(size_t) pad].name.isEmpty())
            pads[(size_t) pad].name = "Pad " + juce::String (pad + 1);
    }

    if (sequence != nullptr)
    {
        sequence->refreshBar();
        sequence->refreshTransport();
        applyPencilCursor();
        sequence->repaint();
    }

    if (rack != nullptr)
        rack->showPad();

    if (editor != nullptr)
        editor->showPad();
}

void DrumRack::assignAudio (int pad, const juce::AudioBuffer<float>& audio, double sampleRate, const juce::String& name,
                           const juce::String& clipId)
{
    if (! juce::isPositiveAndBelow (pad, padCount) || audio.getNumSamples() <= 0 || audio.getNumChannels() <= 0 || sampleRate < 1000.0)
        return;

    auto copy = std::make_shared<juce::AudioBuffer<float>> (audio);

    edit ([this, pad, copy, sampleRate, name, clipId]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        auto& slot = pads[(size_t) pad];
        slot.audio = copy;
        slot.sampleRate = sampleRate;
        slot.sourceId = clipId;

        if (slot.name.isEmpty() || slot.name.startsWith ("Pad "))
            slot.name = name.isNotEmpty() ? name : "Pad " + juce::String (pad + 1);
    });

    savePadAudio (pad);
    saveJson();
    select (pad);
}

bool DrumRack::assignFile (int pad, const juce::File& file, juce::String& error)
{
    if (formats == nullptr || ! file.existsAsFile())
    {
        error = "Drop a sound file on a pad.";
        return false;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formats->createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate < 1000.0 || reader->numChannels <= 0)
    {
        error = "That sample could not be read.";
        return false;
    }

    if (reader->lengthInSamples > (juce::int64) std::llround (reader->sampleRate * 60.0))
    {
        error = "That sample is longer than a minute.";
        return false;
    }

    const int samples = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> buffer ((int) reader->numChannels, samples);

    if (! reader->read (&buffer, 0, samples, 0, true, true))
    {
        error = "That sample could not be read.";
        return false;
    }

    beginEdit();

    {
        juce::SpinLock::ScopedLockType guard (lock);
        pads[(size_t) pad].name = file.getFileNameWithoutExtension();
    }

    assignAudio (pad, buffer, reader->sampleRate, file.getFileNameWithoutExtension());
    endEdit();
    return true;
}

void DrumRack::movePad (int from, int to)
{
    if (! juce::isPositiveAndBelow (from, padCount) || ! juce::isPositiveAndBelow (to, padCount) || from == to)
        return;

    std::shared_ptr<juce::AudioBuffer<float>> sourceAudio;
    double rate = 0.0;
    juce::String name;
    float volume = 1.0f;
    int pitch = 0;
    float fine = 0.0f;
    bool reverse = false;
    float regionStart = 0.0f;
    float length = 1.0f;
    float attack = 0.0f;
    float decay = 0.0f;
    float sustain = 1.0f;
    float release = 0.0f;
    float low = 0.0f;
    float high = 0.0f;
    float pan = 0.0f;
    bool mono = false;
    juce::String sourceId;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        const auto& source = pads[(size_t) from];

        if (source.audio == nullptr || source.audio->getNumSamples() <= 0)
            return;

        sourceAudio = source.audio;
        rate = source.sampleRate;
        name = source.name;
        volume = source.volume;
        pitch = source.pitch;
        fine = source.fine;
        reverse = source.reverse;
        regionStart = source.regionStart;
        length = source.length;
        attack = source.attack;
        decay = source.decay;
        sustain = source.sustain;
        release = source.release;
        low = source.low;
        high = source.high;
        pan = source.pan;
        mono = source.mono;
        sourceId = source.sourceId;
    }

    auto copy = std::make_shared<juce::AudioBuffer<float>> (*sourceAudio);
    beginEdit();

    {
        juce::SpinLock::ScopedLockType guard (lock);
        auto& slot = pads[(size_t) to];
        slot.audio = copy;
        slot.sampleRate = rate;
        slot.name = name;
        slot.volume = volume;
        slot.pitch = pitch;
        slot.fine = fine;
        slot.reverse = reverse;
        slot.regionStart = regionStart;
        slot.length = length;
        slot.attack = attack;
        slot.decay = decay;
        slot.sustain = sustain;
        slot.release = release;
        slot.low = low;
        slot.high = high;
        slot.pan = pan;
        slot.mono = mono;
        slot.sourceId = sourceId;
        pads[(size_t) from] = {};
    }

    endEdit();
    savePadAudio (to);
    savePadAudio (from);
    saveJson();
    select (to);

    if (onStatus != nullptr)
        onStatus ("Moved " + (name.isNotEmpty() ? name : "pad " + juce::String (from + 1))
                  + " to pad " + juce::String (to + 1) + ".");
}

void DrumRack::clearPad (int pad)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    edit ([this, pad]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        pads[(size_t) pad] = {};
    });

    storage.getChildFile ("pad-" + juce::String (pad + 1).paddedLeft ('0', 2) + ".wav").deleteFile();
    saveJson();
    select (pad);
}

void DrumRack::clearAllPads()
{
    if (! hasPadAudio())
        return;

    // One step, so a single Undo brings every pad back.
    edit ([this]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (auto& pad : pads)
            pad = {};
    });

    for (int pad = 0; pad < padCount; ++pad)
        storage.getChildFile ("pad-" + juce::String (pad + 1).paddedLeft ('0', 2) + ".wav").deleteFile();

    saveJson();
    select (selected);

    if (rack != nullptr)
        rack->repaint();

    if (onStatus)
        onStatus ("Every drum pad is empty. Undo brings the samples back.");
}

bool DrumRack::resetEditsForClip (const juce::String& clipId, const juce::String& clipName)
{
    bool matched = false;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (int pad = 0; pad < padCount; ++pad)
        {
            const auto& slot = pads[(size_t) pad];
            const bool linked = slot.sourceId.isNotEmpty() && slot.sourceId == clipId;
            const bool named = slot.sourceId.isEmpty() && clipName.isNotEmpty() && slot.name == clipName;

            if (slot.audio != nullptr && (linked || named))
                matched = true;
        }
    }

    if (! matched)
        return false;

    edit ([this, clipId, clipName]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (int pad = 0; pad < padCount; ++pad)
        {
            auto& slot = pads[(size_t) pad];
            const bool linked = slot.sourceId.isNotEmpty() && slot.sourceId == clipId;
            const bool named = slot.sourceId.isEmpty() && clipName.isNotEmpty() && slot.name == clipName;

            if (slot.audio == nullptr || (! linked && ! named))
                continue;

            slot.volume = 1.0f;
            slot.pitch = 0;
            slot.fine = 0.0f;
            slot.reverse = false;
            slot.regionStart = 0.0f;
            slot.length = 1.0f;
            slot.attack = 0.0f;
            slot.decay = 0.0f;
            slot.sustain = 1.0f;
            slot.release = 0.0f;
            slot.low = 0.0f;
            slot.high = 0.0f;
            slot.pan = 0.0f;
            slot.mono = false;
        }
    });

    saveJson();
    refreshEdit();
    return true;
}

void DrumRack::select (int pad)
{
    selected = juce::jlimit (0, padCount - 1, pad);

    if (rack != nullptr)
        rack->showPad();

    if (onPadSelected)
        onPadSelected (selected);

    if (editor != nullptr)
        editor->showPad();

    if (sequence != nullptr)
        sequence->repaint();
}

bool DrumRack::padMono (int pad) const
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return false;

    juce::SpinLock::ScopedLockType guard (lock);
    return pads[(size_t) pad].mono;
}

void DrumRack::setPadMono (int pad, bool on)
{
    if (! juce::isPositiveAndBelow (pad, padCount) || padMono (pad) == on)
        return;

    edit ([this, pad, on]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        pads[(size_t) pad].mono = on;
    });

    saveJson();
}

void DrumRack::setPan (int pad, float pan)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    edit ([this, pad, pan]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        pads[(size_t) pad].pan = juce::jlimit (-1.0f, 1.0f, pan);
    });

    saveJson();
}

void DrumRack::setVolume (int pad, float volume)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    edit ([this, pad, volume]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        pads[(size_t) pad].volume = juce::jlimit (0.0f, 1.0f, volume);
    });

    saveJson();
}

void DrumRack::setPitch (int pad, int semitones)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    edit ([this, pad, semitones]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        pads[(size_t) pad].pitch = juce::jlimit (-24, 24, semitones);
    });

    saveJson();
}

void DrumRack::setFine (int pad, float cents)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    edit ([this, pad, cents]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        pads[(size_t) pad].fine = juce::jlimit (-100.0f, 100.0f, cents);
    });

    saveJson();
}

void DrumRack::setReverse (int pad, bool on)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    edit ([this, pad, on]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        pads[(size_t) pad].reverse = on;
    });

    saveJson();
}

void DrumRack::setLength (int pad, float amount)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    edit ([this, pad, amount]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        const float room = juce::jmax (0.05f, 1.0f - pads[(size_t) pad].regionStart);
        const float next = juce::jlimit (0.05f, room, amount);

        if (std::abs (pads[(size_t) pad].length - next) < 0.00001f)
            return;

        pads[(size_t) pad].length = next;
    });

    saveJson();

    if (onRegion)
        onRegion();
}

void DrumRack::setAttack (int pad, float seconds)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    seconds = juce::jlimit (0.0f, 2.0f, seconds);

    edit ([this, pad, seconds]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (std::abs (pads[(size_t) pad].attack - seconds) < 0.00001f)
            return;

        pads[(size_t) pad].attack = seconds;
    });

    saveJson();
}

void DrumRack::setDecay (int pad, float seconds)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    seconds = juce::jlimit (0.0f, 2.0f, seconds);

    edit ([this, pad, seconds]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (std::abs (pads[(size_t) pad].decay - seconds) < 0.00001f)
            return;

        pads[(size_t) pad].decay = seconds;
    });

    saveJson();
}

void DrumRack::setSustain (int pad, float level)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    level = juce::jlimit (0.0f, 1.0f, level);

    edit ([this, pad, level]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (std::abs (pads[(size_t) pad].sustain - level) < 0.00001f)
            return;

        pads[(size_t) pad].sustain = level;
    });

    saveJson();
}

void DrumRack::setLow (int pad, float amount)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    amount = juce::jlimit (0.0f, 1.0f, amount);

    edit ([this, pad, amount]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (std::abs (pads[(size_t) pad].low - amount) < 0.00001f)
            return;

        pads[(size_t) pad].low = amount;
    });

    saveJson();
}

void DrumRack::setHigh (int pad, float amount)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    amount = juce::jlimit (0.0f, 1.0f, amount);

    edit ([this, pad, amount]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (std::abs (pads[(size_t) pad].high - amount) < 0.00001f)
            return;

        pads[(size_t) pad].high = amount;
    });

    saveJson();
}

void DrumRack::setRelease (int pad, float seconds)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    seconds = juce::jlimit (0.0f, 2.0f, seconds);

    edit ([this, pad, seconds]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (std::abs (pads[(size_t) pad].release - seconds) < 0.00001f)
            return;

        pads[(size_t) pad].release = seconds;
    });

    saveJson();
}

void DrumRack::toggleStep (int pad, int bar, int step)
{
    if (! juce::isPositiveAndBelow (pad, padCount) || ! juce::isPositiveAndBelow (bar, barCount)
        || ! juce::isPositiveAndBelow (step, stepsPerBar))
        return;

    bool added = false;

    edit ([this, pad, bar, step, &added]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        steps[pad][bar][step] = ! steps[pad][bar][step];
        stepLength[pad][bar][step] = 0;
        stepVelocity[pad][bar][step] = (juce::uint8) defaultVelocity;
        added = steps[pad][bar][step];
    });

    if (added)
        previewPad (pad);

    saveJson();
}

bool DrumRack::stepIsOn (int pad, int bar, int step) const
{
    if (! juce::isPositiveAndBelow (pad, padCount) || ! juce::isPositiveAndBelow (bar, barCount)
        || ! juce::isPositiveAndBelow (step, stepsPerBar))
        return false;

    juce::SpinLock::ScopedLockType guard (lock);
    return steps[pad][bar][step];
}

void DrumRack::setStep (int pad, int bar, int step, bool on)
{
    if (! juce::isPositiveAndBelow (pad, padCount) || ! juce::isPositiveAndBelow (bar, barCount)
        || ! juce::isPositiveAndBelow (step, stepsPerBar))
        return;

    bool changed = false;

    edit ([this, pad, bar, step, on, &changed]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (steps[pad][bar][step] == on)
            return;

        steps[pad][bar][step] = on;
        stepLength[pad][bar][step] = 0;
        stepVelocity[pad][bar][step] = (juce::uint8) defaultVelocity;
        changed = true;
    });

    if (! changed)
        return;

    if (on)
        previewPad (pad);

    saveJson();
}

bool DrumRack::stepSpanAt (int pad, int col, int& startCol, int& length) const
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return false;

    juce::SpinLock::ScopedLockType guard (lock);
    const int barSteps = juce::jmax (1, stepsPerBar);
    const int total = songBars() * barSteps;

    if (col < 0 || col >= total)
        return false;

    // A later start wins over an earlier stretched step, the way playback hears them.
    for (int from = col; from >= 0; --from)
    {
        const int bar = from / barSteps;
        const int column = from % barSteps;

        if (! steps[pad][bar][column])
            continue;

        const int span = coverOf ((int) stepLength[pad][bar][column]);

        if (from + span > col)
        {
            startCol = from;
            length = span;
            return true;
        }

        return false;
    }

    return false;
}

bool DrumRack::resizeStepOver (const bool baseSteps[barCount][maxSteps], const juce::uint16 baseLength[barCount][maxSteps],
                               const juce::uint8 baseVelocity[barCount][maxSteps],
                               int pad, int fromCol, int newStart, int newLength, int& appliedStart, int& appliedLength)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return false;

    auto applied = false;

    edit ([this, baseSteps, baseLength, baseVelocity, pad, fromCol, newStart, newLength, &appliedStart, &appliedLength, &applied]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        const int barSteps = juce::jmax (1, stepsPerBar);
        const int total = songBars() * barSteps;

        if (fromCol < 0 || fromCol >= total || ! baseSteps[fromCol / barSteps][fromCol % barSteps])
            return;

        const int start = juce::jlimit (0, total - 1, newStart);
        const int end = juce::jlimit (start + 1, total, start + juce::jmax (1, newLength));

        for (int bar = 0; bar < barCount; ++bar)
            for (int column = 0; column < maxSteps; ++column)
            {
                steps[pad][bar][column] = baseSteps[bar][column];
                stepLength[pad][bar][column] = baseLength[bar][column];
                stepVelocity[pad][bar][column] = baseVelocity[bar][column];
            }

        const auto level = baseVelocity[fromCol / barSteps][fromCol % barSteps];
        steps[pad][fromCol / barSteps][fromCol % barSteps] = false;
        stepLength[pad][fromCol / barSteps][fromCol % barSteps] = 0;

        for (int col = 0; col < total; ++col)
        {
            const int bar = col / barSteps;
            const int column = col % barSteps;

            if (! steps[pad][bar][column])
                continue;

            const int span = coverOf ((int) stepLength[pad][bar][column]);
            const int stepEnd = col + span;

            if (stepEnd <= start || col >= end)
                continue;

            if (col < start)
            {
                // Cut the earlier step back to where the stretched one begins.
                stepLength[pad][bar][column] = (juce::uint16) (start - col);
                continue;
            }

            steps[pad][bar][column] = false;
            stepLength[pad][bar][column] = 0;
        }

        steps[pad][start / barSteps][start % barSteps] = true;
        stepLength[pad][start / barSteps][start % barSteps] = (juce::uint16) (end - start);
        stepVelocity[pad][start / barSteps][start % barSteps] = level;
        appliedStart = start;
        appliedLength = end - start;
        applied = true;
    });

    return applied;
}

void DrumRack::moveStepsOver (const Pattern& base, const std::vector<StepRef>& items, int rowShift, int colShift)
{
    edit ([this, &base, &items, rowShift, colShift]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        const int barSteps = juce::jmax (1, stepsPerBar);
        const int total = songBars() * barSteps;
        std::memcpy (steps, base.steps, sizeof (steps));
        std::memcpy (stepLength, base.stepLength, sizeof (stepLength));
        std::memcpy (stepVelocity, base.stepVelocity, sizeof (stepVelocity));

        struct Lifted { int pad, col; juce::uint16 length; juce::uint8 velocity; };
        std::vector<Lifted> lifted;

        for (const auto& item : items)
        {
            const int bar = item.col / barSteps;
            const int column = item.col % barSteps;

            if (! juce::isPositiveAndBelow (item.pad, padCount) || bar >= barCount || ! base.steps[item.pad][bar][column])
                continue;

            lifted.push_back ({ item.pad + rowShift, item.col + colShift,
                                base.stepLength[item.pad][bar][column], base.stepVelocity[item.pad][bar][column] });
            steps[item.pad][bar][column] = false;
            stepLength[item.pad][bar][column] = 0;
            stepVelocity[item.pad][bar][column] = (juce::uint8) defaultVelocity;
        }

        for (const auto& item : lifted)
        {
            if (! juce::isPositiveAndBelow (item.pad, padCount) || item.col < 0 || item.col >= total)
                continue;

            const int end = item.col + coverOf ((int) item.length);

            for (int col = 0; col < total; ++col)
            {
                const int bar = col / barSteps;
                const int column = col % barSteps;

                if (! steps[item.pad][bar][column])
                    continue;

                const int stepEnd = col + coverOf ((int) stepLength[item.pad][bar][column]);

                if (stepEnd <= item.col || col >= end)
                    continue;

                if (col < item.col)
                {
                    stepLength[item.pad][bar][column] = (juce::uint16) (item.col - col);
                    continue;
                }

                steps[item.pad][bar][column] = false;
                stepLength[item.pad][bar][column] = 0;
                stepVelocity[item.pad][bar][column] = (juce::uint8) defaultVelocity;
            }
        }

        for (const auto& item : lifted)
        {
            if (! juce::isPositiveAndBelow (item.pad, padCount) || item.col < 0 || item.col >= total)
                continue;

            const int bar = item.col / barSteps;
            const int column = item.col % barSteps;
            steps[item.pad][bar][column] = true;
            stepLength[item.pad][bar][column] = (juce::uint16) juce::jmin ((int) item.length, total - item.col);
            stepVelocity[item.pad][bar][column] = item.velocity;
        }
    });
}

void DrumRack::setStepVelocities (const std::vector<StepRef>& targets, int velocity)
{
    const auto level = (juce::uint8) juce::jlimit (1, 127, velocity);

    edit ([this, &targets, level]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        const int barSteps = juce::jmax (1, stepsPerBar);

        for (const auto& target : targets)
        {
            const int bar = target.col / barSteps;
            const int column = target.col % barSteps;

            if (juce::isPositiveAndBelow (target.pad, padCount) && juce::isPositiveAndBelow (bar, barCount)
                && target.col >= 0 && steps[target.pad][bar][column])
                stepVelocity[target.pad][bar][column] = level;
        }
    });

    if (sequence != nullptr)
        sequence->repaint();
}

bool DrumRack::hasStepSelection() const
{
    return stepBoxOn;
}

bool DrumRack::hasStepClipboard() const
{
    return ! stepClipboard.empty();
}

void DrumRack::setStepSelection (int row0, int row1, int col0, int col1)
{
    const int total = songBars() * juce::jmax (1, stepsPerBar);
    stepBoxOn = true;
    stepRow0 = juce::jlimit (0, padCount - 1, juce::jmin (row0, row1));
    stepRow1 = juce::jlimit (0, padCount - 1, juce::jmax (row0, row1));
    stepCol0 = juce::jlimit (0, juce::jmax (0, total - 1), juce::jmin (col0, col1));
    stepCol1 = juce::jlimit (0, juce::jmax (0, total - 1), juce::jmax (col0, col1));

    if (sequence != nullptr)
        sequence->repaint();
}

void DrumRack::clearStepSelection()
{
    if (! stepBoxOn)
        return;

    stepBoxOn = false;

    if (sequence != nullptr)
        sequence->repaint();
}

std::vector<DrumRack::StepHit> DrumRack::litStepHits() const
{
    std::vector<StepHit> found;

    if (! stepBoxOn)
        return found;

    juce::SpinLock::ScopedLockType guard (lock);
    const int barSteps = juce::jmax (1, stepsPerBar);

    for (int pad = stepRow0; pad <= stepRow1; ++pad)
        for (int col = stepCol0; col <= stepCol1; ++col)
        {
            const int bar = col / barSteps;
            const int column = col % barSteps;

            if (bar < 0 || bar >= barCount || column >= barSteps)
                continue;

            if (steps[pad][bar][column])
                found.push_back ({ pad, col - stepCol0, (int) stepLength[pad][bar][column], (int) stepVelocity[pad][bar][column] });
        }

    return found;
}

bool DrumRack::copyStepSelection()
{
    if (! stepBoxOn)
    {
        if (onStatus)
            onStatus ("Select steps to copy.");

        return false;
    }

    const auto found = litStepHits();

    if (found.empty())
    {
        if (onStatus)
            onStatus ("Those steps are empty.");

        return false;
    }

    stepClipboard = found;

    if (onStatus)
        onStatus ("Copied " + juce::String ((int) stepClipboard.size())
                  + (stepClipboard.size() == 1 ? " step." : " steps."));

    return true;
}

bool DrumRack::cutStepSelection()
{
    if (! copyStepSelection())
        return false;

    const int row0 = stepRow0;
    const int row1 = stepRow1;
    const int col0 = stepCol0;
    const int col1 = stepCol1;
    const int count = (int) stepClipboard.size();

    edit ([this, row0, row1, col0, col1]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        const int barSteps = juce::jmax (1, stepsPerBar);

        for (int pad = row0; pad <= row1; ++pad)
            for (int col = col0; col <= col1; ++col)
            {
                const int bar = col / barSteps;
                const int column = col % barSteps;

                if (bar >= 0 && bar < barCount && column < barSteps)
                {
                    steps[pad][bar][column] = false;
                    stepLength[pad][bar][column] = 0;
                }
            }
    });

    saveJson();

    if (sequence != nullptr)
        sequence->repaint();

    if (onStatus)
        onStatus ("Cut " + juce::String (count) + (count == 1 ? " step." : " steps."));

    return true;
}

bool DrumRack::pasteSteps()
{
    if (stepClipboard.empty())
    {
        if (onStatus)
            onStatus ("Copy steps before pasting.");

        return false;
    }

    const int barSteps = juce::jmax (1, stepsPerBar);
    const int total = songBars() * barSteps;
    const int heard = heardStep.load();
    int anchor = heard >= 0
                     ? heardBar.load() * barSteps + heard
                     : juce::jlimit (0, barCount - 1, viewBar) * barSteps;
    anchor = juce::jlimit (0, juce::jmax (0, total - 1), anchor);
    const auto marks = stepClipboard;
    int placed = 0;
    int lowPad = padCount;
    int highPad = 0;
    int lowCol = total;
    int highCol = 0;

    edit ([this, marks, anchor, total, barSteps, &placed, &lowPad, &highPad, &lowCol, &highCol]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (const auto& mark : marks)
        {
            const int col = anchor + mark.rel;

            if (mark.pad < 0 || mark.pad >= padCount || col < 0 || col >= total)
                continue;

            const int bar = col / barSteps;
            const int column = col % barSteps;

            if (bar < 0 || bar >= barCount || column >= barSteps)
                continue;

            steps[mark.pad][bar][column] = true;
            stepLength[mark.pad][bar][column] = (juce::uint16) juce::jlimit (0, total - col, mark.length);
            stepVelocity[mark.pad][bar][column] = (juce::uint8) juce::jlimit (1, 127, mark.velocity);
            ++placed;
            lowPad = juce::jmin (lowPad, mark.pad);
            highPad = juce::jmax (highPad, mark.pad);
            lowCol = juce::jmin (lowCol, col);
            highCol = juce::jmax (highCol, col);
        }
    });

    if (placed == 0)
    {
        if (onStatus)
            onStatus ("Those steps do not fit.");

        return false;
    }

    stepBoxOn = true;
    stepRow0 = lowPad;
    stepRow1 = highPad;
    stepCol0 = lowCol;
    stepCol1 = highCol;
    const int targetBar = stepCol0 / juce::jmax (1, stepsPerBar);

    if (targetBar < viewBar || targetBar >= viewBar + juce::jmax (1, viewBars))
    {
        viewBar = juce::jlimit (0, juce::jmax (0, songBars() - viewBars), targetBar);

        if (sequence != nullptr)
            sequence->refreshBar();
    }

    saveJson();

    if (sequence != nullptr)
        sequence->repaint();

    if (onStatus)
        onStatus ("Pasted " + juce::String (placed) + (placed == 1 ? " step." : " steps."));

    return true;
}

bool DrumRack::duplicateStepSelection()
{
    if (! stepBoxOn)
    {
        if (onStatus)
            onStatus ("Select steps to duplicate.");

        return false;
    }

    const auto found = litStepHits();

    if (found.empty())
    {
        if (onStatus)
            onStatus ("Those steps are empty.");

        return false;
    }

    const int barSteps = juce::jmax (1, stepsPerBar);
    const int total = songBars() * barSteps;
    const int width = stepCol1 - stepCol0 + 1;

    if (width < 1 || stepCol1 + width >= total)
    {
        if (onStatus)
            onStatus ("Those steps do not fit after the selection.");

        return false;
    }

    const int origin = stepCol0;

    edit ([this, found, origin, width, total, barSteps]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (const auto& mark : found)
        {
            const int col = origin + mark.rel + width;

            if (mark.pad < 0 || mark.pad >= padCount || col < 0 || col >= total)
                continue;

            const int bar = col / barSteps;
            const int column = col % barSteps;

            if (bar >= 0 && bar < barCount && column < barSteps)
            {
                steps[mark.pad][bar][column] = true;
                stepLength[mark.pad][bar][column] = (juce::uint16) juce::jlimit (0, total - col, mark.length);
                stepVelocity[mark.pad][bar][column] = (juce::uint8) juce::jlimit (1, 127, mark.velocity);
            }
        }
    });

    stepCol0 += width;
    stepCol1 += width;
    const int targetBar = stepCol0 / juce::jmax (1, stepsPerBar);

    if (targetBar < viewBar || targetBar >= viewBar + juce::jmax (1, viewBars))
    {
        viewBar = juce::jlimit (0, juce::jmax (0, songBars() - viewBars), targetBar);

        if (sequence != nullptr)
            sequence->refreshBar();
    }

    saveJson();

    if (sequence != nullptr)
        sequence->repaint();

    if (onStatus)
        onStatus ("Duplicated " + juce::String ((int) found.size())
                  + (found.size() == 1 ? " step." : " steps."));

    return true;
}

void DrumRack::clearBar (int bar)
{
    bar = juce::jlimit (0, barCount - 1, bar);

    edit ([this, bar]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (int pad = 0; pad < padCount; ++pad)
            for (int step = 0; step < stepsPerBar; ++step)
            {
                steps[pad][bar][step] = false;
                stepLength[pad][bar][step] = 0;
            }
    });

    saveJson();
}

void DrumRack::clearVisible()
{
    const int first = juce::jlimit (0, barCount - 1, viewBar);
    const int last = juce::jmin (barCount, first + juce::jmax (1, viewBars));

    edit ([this, first, last]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (int bar = first; bar < last; ++bar)
            for (int pad = 0; pad < padCount; ++pad)
                for (int step = 0; step < stepsPerBar; ++step)
                {
                    steps[pad][bar][step] = false;
                    stepLength[pad][bar][step] = 0;
                }
    });

    saveJson();
}

void DrumRack::rewindSequence()
{
    {
        juce::SpinLock::ScopedLockType guard (lock);
        playBar = 0;
        playStep = 0;
        sequenceFinishing = false;

        for (auto& skip : skipOnce)
            skip = -1;

        // Alone, the sequence starts over now. With the roll or metronome running, the
        // first step comes on the next step so they stay on the same beat.
        if (sequenceOn && ! TempoClock::othersRunning (TempoClock::sequencer))
        {
            samplesLeft = 0.0;
            TempoClock::restart();
        }
    }

    setViewBar (0);
}

void DrumRack::setSequencePlaying (bool on)
{
    if (! on && recording.load())
        setRecording (false);

    auto sawStep = false;
    auto sawSample = false;
    auto looping = false;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        sequenceOn = on;
        sequenceFinishing = false;
        looping = sequenceLoop;
        TempoClock::setRunning (TempoClock::sequencer, on);
        sequenceJoin = on;

        for (auto& skip : skipOnce)
            skip = -1;

        if (on)
        {
            const int windowBars = songBars();
            playBar = 0;
            playStep = 0;
            samplesLeft = 0.0;
            heardBar.store (0);
            heardStep.store (0);

            if (viewBar > 0)
                viewBar = 0;

            for (int pad = 0; pad < padCount; ++pad)
                for (int bar = 0; bar < windowBars; ++bar)
                    for (int step = 0; step < stepsPerBar; ++step)
                        if (steps[pad][bar][step])
                        {
                            sawStep = true;
                            sawSample = sawSample || pads[(size_t) pad].audio != nullptr;
                        }
        }
        else
        {
            heardStep.store (-1);
        }
    }

    if (on && onStatus != nullptr)
    {
        if (! sawStep)
            onStatus ("The sequence is empty.");
        else if (! sawSample)
            onStatus ("Those steps have no sample.");
        else
        {
            const int windowBars = songBars();
            const auto unit = windowBars == 1 ? juce::String (" bar") : juce::String (" bars");
            onStatus (looping ? "Looping " + juce::String (windowBars) + unit + "."
                              : "Playing " + juce::String (windowBars) + unit + " once.");
        }
    }

    if (sequence != nullptr)
    {
        sequence->refreshTransport();
        sequence->refreshBar();
        sequence->repaint();
    }

    wasPlaying = on;

    if (onSequence)
        onSequence (on);
}

void DrumRack::setSequenceLoop (bool on)
{
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (sequenceLoop == on)
            return;
    }

    edit ([this, on]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        sequenceLoop = on;
    });

    saveJson();
}

void DrumRack::setBusGain (float gain)
{
    drumBus.store (juce::jlimit (0.0f, 2.0f, gain)); // up to +6 dB from the mixer
}

void DrumRack::setSequenceGain (float gain)
{
    seqBus.store (juce::jlimit (0.0f, 2.0f, gain));
}

int DrumRack::freeDivision (int beats, int unit)
{
    for (int division = 64; division >= 4; division /= 2)
        if (division >= unit && beats * (division / unit) <= maxSteps)
            return division;

    return unit;
}

void DrumRack::rescalePattern (int fromBarSteps, int toBarSteps)
{
    if (fromBarSteps < 1 || toBarSteps < 1 || fromBarSteps == toBarSteps)
        return;

    auto moved = std::make_unique<Pattern>();
    std::fill_n (&moved->stepVelocity[0][0][0], padCount * barCount * maxSteps, (juce::uint8) defaultVelocity);
    const double ratio = (double) toBarSteps / (double) fromBarSteps;
    const int total = barCount * toBarSteps;

    for (int pad = 0; pad < padCount; ++pad)
        for (int bar = 0; bar < barCount; ++bar)
            for (int step = 0; step < juce::jmin (fromBarSteps, maxSteps); ++step)
            {
                if (! steps[pad][bar][step])
                    continue;

                const int target = (int) std::llround ((double) (bar * fromBarSteps + step) * ratio);
                const int toBar = target / toBarSteps;
                const int toStep = target % toBarSteps;

                // Two steps that land on one coarser step become one.
                if (toBar >= barCount || moved->steps[pad][toBar][toStep])
                    continue;

                const int length = stepLength[pad][bar][step];
                moved->steps[pad][toBar][toStep] = true;
                moved->stepLength[pad][toBar][toStep] = (juce::uint16) (length == 0 ? 0
                    : juce::jlimit (1, juce::jmax (1, total - target), (int) std::llround ((double) length * ratio)));
                moved->stepVelocity[pad][toBar][toStep] = stepVelocity[pad][bar][step];
            }

    std::memcpy (steps, moved->steps, sizeof (steps));
    std::memcpy (stepLength, moved->stepLength, sizeof (stepLength));
    std::memcpy (stepVelocity, moved->stepVelocity, sizeof (stepVelocity));
}

void DrumRack::setMeter (int beats, int unit, int grid, bool keepTiming)
{
    if (unit != 2 && unit != 8 && unit != 16)
        unit = 4;

    const bool loose = grid == noGrid;

    if (grid != 1 && grid != 4 && grid != 8 && grid != 16 && grid != 32)
        grid = 16;

    beats = juce::jlimit (1, 12, beats);

    auto wholeFit = [beats, unit] (int candidate)
    {
        return candidate == 1 && beats % unit == 0 && beats / unit >= 1 && beats / unit <= gridSteps;
    };
    auto stepFit = [beats, unit] (int candidate)
    {
        return candidate >= unit && candidate % unit == 0
            && beats * juce::jmax (1, candidate / unit) <= gridSteps;
    };

    if (loose)
        grid = freeDivision (beats, unit);
    else if (! wholeFit (grid) && ! stepFit (grid))
    {
        const int choices[] = { 1, 4, 8, 16, 32 };
        int fallback = 0;

        for (const int choice : choices)
            if (choice >= grid && (wholeFit (choice) || stepFit (choice)))
            {
                fallback = choice;
                break;
            }

        if (fallback == 0)
            for (int index = 4; index >= 0; --index)
                if (wholeFit (choices[index]) || stepFit (choices[index]))
                {
                    fallback = choices[index];
                    break;
                }

        grid = fallback > 0 ? fallback : 16;
    }

    const bool whole = ! loose && wholeFit (grid);
    const int per = whole ? 1 : juce::jmax (1, grid / unit);
    const int barSteps = whole ? beats / unit : juce::jlimit (1, maxSteps, beats * per);
    // No Grid draws a 1/16 grid, or the beat when the beat is shorter, over its finer steps.
    const int drawn = juce::jmax (unit, juce::jmin (16, grid));
    const int cell = loose ? juce::jmax (1, grid / drawn) : 1;
    const int previousSteps = stepsPerBar;
    const bool moveSteps = keepTiming && loose != freeGrid && beats == meterBeats && unit == meterUnit
                           && previousSteps != barSteps;

    const auto apply = [&]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (moveSteps)
        {
            rescalePattern (previousSteps, barSteps);
            playStep = juce::jlimit (0, barSteps - 1, playStep * barSteps / juce::jmax (1, previousSteps));
        }

        meterBeats = beats;
        meterUnit = unit;
        gridDivision = grid;
        freeGrid = loose;
        cellSteps = cell;
        stepsPerBeat = per;
        stepsPerBar = barSteps;

        if (playStep >= stepsPerBar)
            playStep = 0;
    };

    // Turning No Grid on or off moves every step, so undo puts the grid and the steps back together.
    if (moveSteps)
        edit (apply);
    else
        apply();

    if (moveSteps)
        saveJson();

    if (previousSteps != barSteps)
        clearStepSelection();

    if (sequence != nullptr)
    {
        sequence->refreshBar();
        sequence->repaint();
    }
}

void DrumRack::setRegion (int pad, float start, float span)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    start = juce::jlimit (0.0f, 0.95f, start);
    span = juce::jlimit (0.05f, 1.0f - start, span);

    edit ([this, pad, start, span]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        pads[(size_t) pad].regionStart = start;
        pads[(size_t) pad].length = span;
    });

    saveJson();
    refreshEdit();
}

void DrumRack::setFades (int pad, float attackSeconds, float releaseSeconds)
{
    beginEdit();
    setAttack (pad, attackSeconds);
    setRelease (pad, releaseSeconds);
    endEdit();
    refreshEdit();
}

int DrumRack::pitchOf (int pad) const
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return 0;

    return pads[(size_t) pad].pitch;
}

float DrumRack::volumeOf (int pad) const
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return 1.0f;

    return pads[(size_t) pad].volume;
}

juce::String DrumRack::sourceOf (int pad) const
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return {};

    juce::SpinLock::ScopedLockType guard (lock);
    return pads[(size_t) pad].sourceId;
}

void DrumRack::refreshEdit()
{
    if (editor != nullptr)
        editor->showPad();
}

bool DrumRack::copyPadAudio (int pad, juce::AudioBuffer<float>& dest, double& rate, juce::String& name,
                             float& start, float& span, float& attack, float& release) const
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return false;

    std::shared_ptr<juce::AudioBuffer<float>> audio;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        audio = pads[(size_t) pad].audio;
        rate = pads[(size_t) pad].sampleRate;
        name = pads[(size_t) pad].name;
        start = pads[(size_t) pad].regionStart;
        span = pads[(size_t) pad].length;
        attack = pads[(size_t) pad].attack;
        release = pads[(size_t) pad].release;
    }

    if (audio == nullptr || audio->getNumSamples() < 1 || rate < 1000.0)
        return false;

    dest.makeCopyOf (*audio);
    return true;
}

void DrumRack::setViewBar (int bar)
{
    viewBar = juce::jlimit (0, juce::jmax (0, songBars() - viewBars), bar);

    if (sequence != nullptr)
        sequence->refreshBar();

    saveJson();
}

void DrumRack::setViewBars (int bars)
{
    viewBars = juce::jlimit (1, songBars(), bars);
    viewBar = juce::jlimit (0, juce::jmax (0, songBars() - viewBars), viewBar);

    if (sequence != nullptr)
    {
        sequence->refreshBar();
        sequence->repaint();
    }

    saveJson();
}

void DrumRack::setLengthBars (int bars)
{
    lengthBars = juce::jlimit (1, barCount, bars);
    viewBars = juce::jlimit (1, lengthBars, viewBars);
    viewBar = juce::jlimit (0, juce::jmax (0, lengthBars - viewBars), viewBar);
    const int total = lengthBars * juce::jmax (1, stepsPerBar);

    if (stepBoxOn)
    {
        stepCol0 = juce::jlimit (0, total - 1, stepCol0);
        stepCol1 = juce::jlimit (0, total - 1, stepCol1);
    }

    if (sequence != nullptr)
    {
        sequence->refreshBar();
        sequence->repaint();
    }

    saveJson();
}

bool DrumRack::isSequencePlaying() const
{
    juce::SpinLock::ScopedLockType guard (lock);
    return sequenceOn;
}

void DrumRack::setAuditionIcon (const juce::Image& image)
{
    if (sequence != nullptr)
        sequence->setAuditionIcon (image);
}

void DrumRack::setPencilIcon (const juce::Image& penImage)
{
    if (sequence != nullptr)
        sequence->setPencilIcon (penImage);
}

void DrumRack::setPencilImage (const juce::Image& penImage)
{
    pencilImage = penImage;

    if (penImage.isValid())
        pencilCursor = juce::MouseCursor (penImage, 2, juce::jmax (0, penImage.getHeight() - 2)); // the pen tip
    else
        pencilCursor = juce::MouseCursor::CrosshairCursor;

    applyPencilCursor();
}

void DrumRack::applyPencilCursor()
{
    // The sequencer picks the pen itself, only over the step grid.
    if (sequence != nullptr)
    {
        sequence->setMouseCursor (juce::MouseCursor::NormalCursor);
        sequence->updateMouseCursor();
    }
}

void DrumRack::setPencil (bool on)
{
    if (pencil.exchange (on) == on)
        return;

    applyPencilCursor();

    if (sequence != nullptr)
        sequence->refreshTransport();

    saveJson();

    if (onPencil)
        onPencil (on);
    else if (onStatus)
        onStatus (on ? "Pencil. Draw on the sequencer. Click the pen, or press B, to put the cursor back."
                     : "Pencil off.");
}

void DrumRack::setAudition (bool on)
{
    if (audition == on)
        return;

    audition = on;

    if (sequence != nullptr)
        sequence->refreshTransport();

    saveJson();

    if (onStatus)
        onStatus (on ? "Added hits play." : "Added hits stay quiet.");
}

void DrumRack::previewPad (int pad)
{
    if (! audition || ! juce::isPositiveAndBelow (pad, padCount))
        return;

    juce::SpinLock::ScopedLockType guard (lock);
    startVoice (voices[pad], pads[(size_t) pad], liveRate.load(), 1.0f, pad);
    hits.fetch_or (hitBit (pad));
}

void DrumRack::trigger (int pad, float velocity)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    juce::SpinLock::ScopedLockType guard (lock);
    startVoice (voices[pad], pads[(size_t) pad], liveRate.load(), velocity, pad);
    hits.fetch_or (hitBit (pad));

    if (! recording.load() || ! sequenceOn)
        return;

    int step = heardStep.load();
    int bar = heardBar.load();

    if (step < 0 || step >= stepsPerBar || bar < 0 || bar >= songBars())
        return;

    // The hit goes on the nearest step. Late in a step, that is the next one.
    bool ahead = false;

    if (lastStepSamples > 0.0 && samplesLeft > 0.0 && samplesLeft < lastStepSamples * 0.5)
    {
        ahead = true;

        if (++step >= stepsPerBar)
        {
            step = 0;

            if (++bar >= songBars())
                bar = 0;
        }
    }

    if (steps[pad][bar][step])
        return;

    if (ahead)
        skipOnce[pad] = bar * maxSteps + step;

    steps[pad][bar][step] = true;
    stepLength[pad][bar][step] = 0;
    stepVelocity[pad][bar][step] = (juce::uint8) juce::jlimit (1, 127, juce::roundToInt (velocity * 127.0f));
    recordDirty.store (true);
}

bool DrumRack::isRecording() const
{
    return recording.load();
}

void DrumRack::setRecording (bool on)
{
    if (on == recording.load())
        return;

    // With a count-in, the take starts once it is over.
    if (on && onCountIn && ! countedIn)
    {
        onCountIn ([this]
        {
            countedIn = true;
            setRecording (true);
            countedIn = false;
        });
        return;
    }

    if (on)
    {
        beginEdit();
        recordEdit = true;
        recording.store (true);

        if (! isSequencePlaying())
            setSequencePlaying (true);

        if (onStatus)
            onStatus ("Recording the drums.");
    }
    else
    {
        recording.store (false);

        if (recordEdit)
        {
            recordEdit = false;
            endEdit();
        }

        saveJson();

        if (onStatus)
            onStatus ("Drum recording stopped.");
    }

    if (sequence != nullptr)
        sequence->refreshTransport();
}

void DrumRack::release (int pad)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    juce::SpinLock::ScopedLockType guard (lock);
    auto& voice = voices[pad];

    if (! voice.on || voice.releasing)
        return;

    voice.releasing = true;
    voice.releaseFrom = voice.env;
    voice.releasePos = 0.0;

    if (voice.releaseSamples <= 0.0)
    {
        voice.env = 0.0f;
        voice.on = false;
    }
}

float DrumRack::padPosition (int pad) const
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return -1.0f;

    juce::SpinLock::ScopedLockType guard (lock);
    const auto& voice = voices[pad];

    if (! voice.on || voice.audio == nullptr || voice.audio->getNumSamples() < 1)
        return -1.0f;

    return juce::jlimit (0.0f, 1.0f, (float) (voice.cursor / (double) voice.audio->getNumSamples()));
}

void DrumRack::stopPad (int pad)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    const double rate = liveRate.load() >= 1000.0 ? liveRate.load() : 48000.0;
    juce::SpinLock::ScopedLockType guard (lock);

    for (auto* voice : { &voices[pad], &tails[pad] })
    {
        if (! voice->on)
            continue;

        voice->releasing = true;
        voice->releaseFrom = voice->env;
        voice->releasePos = 0.0;
        voice->releaseSamples = rate * 0.005;
        voice->gateLeft = 0.0;
    }
}

void DrumRack::stopAllPads()
{
    for (int pad = 0; pad < padCount; ++pad)
        stopPad (pad);
}

void DrumRack::shapeEnvelope (Voice& voice, const Pad& pad, double rate)
{
    const double safeRate = rate >= 1000.0 ? rate : 48000.0;
    const double length = juce::jmax (0.0, voice.lengthSamples);
    voice.sustainLevel = juce::jlimit (0.0f, 1.0f, pad.sustain);
    const double releaseLen = juce::jmin (juce::jmax (0.0, (double) pad.release) * safeRate, length);
    const double body = juce::jmax (0.0, length - releaseLen);
    voice.attackSamples = juce::jmin (juce::jmax (0.0, (double) pad.attack) * safeRate, body);
    voice.decaySamples = juce::jmin (juce::jmax (0.0, (double) pad.decay) * safeRate,
                                     juce::jmax (0.0, body - voice.attackSamples));

    if (! voice.releasing)
        voice.releaseSamples = releaseLen;
}

void DrumRack::prepareEnvelope (Voice& voice, const Pad& pad, double rate, double lengthSamples)
{
    voice.lengthSamples = juce::jmax (0.0, lengthSamples);
    voice.releasing = false;
    shapeEnvelope (voice, pad, rate);
    voice.attackPos = 0.0;
    voice.decayPos = 0.0;
    voice.releasePos = 0.0;
    voice.played = 0.0;
    voice.releasing = false;
    voice.releaseFrom = 0.0f;

    if (voice.attackSamples > 0.0)
    {
        voice.stage = 0;
        voice.env = 0.0f;
    }
    else if (voice.decaySamples > 0.0)
    {
        voice.stage = 1;
        voice.env = 1.0f;
    }
    else
    {
        voice.stage = 2;
        voice.env = voice.sustainLevel;
    }
}

float DrumRack::filterSample (Voice& voice, int channel, float sample)
{
    const int slot = channel & 1;

    if (voice.lowHz >= 10.0f && voice.filterRate >= 1000.0)
    {
        const float a = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * voice.lowHz / (float) voice.filterRate);
        voice.hp[slot][0] += a * (sample - voice.hp[slot][0]);
        sample -= voice.hp[slot][0];
        voice.hp[slot][1] += a * (sample - voice.hp[slot][1]);
        sample -= voice.hp[slot][1];
    }

    if (voice.highHz >= 10.0f && voice.highHz < (float) voice.filterRate * 0.45f)
    {
        const float a = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * voice.highHz / (float) voice.filterRate);
        voice.lp[slot][0] += a * (sample - voice.lp[slot][0]);
        voice.lp[slot][1] += a * (voice.lp[slot][0] - voice.lp[slot][1]);
        sample = voice.lp[slot][1];
    }

    return sample;
}

void DrumRack::advanceEnvelope (Voice& voice)
{
    if (voice.releasing)
    {
        if (voice.releaseSamples <= 0.0)
        {
            voice.env = 0.0f;
            voice.on = false;
            return;
        }

        voice.releasePos += 1.0;
        const float amount = (float) juce::jlimit (0.0, 1.0, voice.releasePos / voice.releaseSamples);
        voice.env = voice.releaseFrom * (1.0f - amount);

        if (voice.releasePos >= voice.releaseSamples)
        {
            voice.env = 0.0f;
            voice.on = false;
        }

        return;
    }

    if (voice.stage == 0)
    {
        if (voice.attackSamples <= 0.0)
        {
            voice.env = 1.0f;
            voice.stage = 1;
        }
        else
        {
            voice.attackPos += 1.0;
            voice.env = (float) juce::jlimit (0.0, 1.0, voice.attackPos / voice.attackSamples);

            if (voice.attackPos >= voice.attackSamples)
            {
                voice.env = 1.0f;
                voice.stage = 1;
            }
        }
    }
    else if (voice.stage == 1)
    {
        if (voice.decaySamples <= 0.0)
        {
            voice.env = voice.sustainLevel;
            voice.stage = 2;
        }
        else
        {
            voice.decayPos += 1.0;
            const float amount = (float) juce::jlimit (0.0, 1.0, voice.decayPos / voice.decaySamples);
            voice.env = 1.0f + (voice.sustainLevel - 1.0f) * amount;

            if (voice.decayPos >= voice.decaySamples)
            {
                voice.env = voice.sustainLevel;
                voice.stage = 2;
            }
        }
    }
    else
    {
        voice.env = voice.sustainLevel;
    }

    if (voice.releaseSamples > 0.0)
    {
        const double remain = voice.lengthSamples - voice.played;

        if (remain <= voice.releaseSamples)
        {
            voice.releaseSamples = juce::jmax (1.0, remain);
            voice.releasing = true;
            voice.releaseFrom = voice.env;
            voice.releasePos = 0.0;
        }
    }

    voice.played += 1.0;
}

void DrumRack::startVoice (Voice& voice, const Pad& pad, double deviceRate, float velocity, int padIndex)
{
    // A hit still sounding fades out over 4 ms instead of being cut, which was the pop on fast hits.
    if (voice.on && voice.audio != nullptr && juce::isPositiveAndBelow (padIndex, padCount) && &voice == &voices[padIndex])
    {
        auto& tail = tails[padIndex];
        tail = voice;
        tail.releasing = true;
        tail.releaseFrom = voice.env;
        tail.releasePos = 0.0;
        tail.releaseSamples = juce::jmax (1.0, (deviceRate >= 1000.0 ? deviceRate : 48000.0) * 0.004);
        tail.gateLeft = 0.0;
    }

    voice = {};

    if (pad.audio == nullptr || pad.audio->getNumSamples() < 1 || pad.sampleRate < 1000.0)
        return;

    const double rate = deviceRate >= 1000.0 ? deviceRate : pad.sampleRate;
    const bool atRate = pad.rateAudio != nullptr && pad.rateSource == pad.audio
                     && std::abs (pad.rateAudioRate - rate) < 0.5;
    const auto audio = atRate ? pad.rateAudio : pad.audio;
    const double fileRate = atRate ? rate : pad.sampleRate;
    const int total = audio->getNumSamples();
    const float startFrac = juce::jlimit (0.0f, 0.95f, pad.regionStart);
    const float spanFrac = juce::jlimit (0.05f, 1.0f - startFrac, pad.length);
    const int origin = juce::jlimit (0, total - 1, (int) std::llround ((double) total * startFrac));
    const int end = juce::jlimit (origin + 1, total, origin + (int) std::llround ((double) total * spanFrac));
    const double pitch = std::pow (2.0, ((double) pad.pitch + (double) pad.fine / 100.0) / 12.0);
    voice.audio = audio;
    voice.velocity = juce::jlimit (0.0f, 1.0f, velocity);
    voice.gain = juce::jlimit (0.0f, 1.0f, pad.volume) * voice.velocity;
    voice.pan = juce::jlimit (-1.0f, 1.0f, pad.pan);
    voice.mono = pad.mono;
    voice.reverse = false;
    voice.increment = (fileRate / rate) * pitch;
    voice.on = std::abs (voice.increment) > 0.0;
    voice.cursor = (double) origin;
    voice.stop = (double) end;

    // Starting partway into the wave would jump from silence: a 1.5 ms fade hides it.
    float firstLevel = 0.0f;

    for (int channel = 0; channel < audio->getNumChannels(); ++channel)
        firstLevel = juce::jmax (firstLevel, std::abs (audio->getSample (channel, origin)));

    voice.fadeInSamples = (origin > 0 || firstLevel > 0.02f) ? rate * 0.0015 : 0.0;

    const double distance = std::abs (voice.stop - voice.cursor);
    const double step = std::abs (voice.increment);
    prepareEnvelope (voice, pad, rate, step > 0.0 ? distance / step : 0.0);
}

void DrumRack::addVoice (Voice& voice, float* const* dest, int destChannels, int index, float* peak)
{
    if (! voice.on || voice.audio == nullptr || dest == nullptr)
        return;

    const bool done = voice.reverse ? voice.cursor <= voice.stop : voice.cursor >= voice.stop;

    if (done)
    {
        voice.on = false;
        return;
    }

    if (voice.gateLeft > 0.0 && ! voice.releasing)
    {
        voice.gateLeft -= 1.0;

        if (voice.gateLeft <= 0.0)
        {
            // A pad with no release still fades over about 5 ms so the cut does not click.
            voice.releasing = true;
            voice.releaseFrom = voice.env;
            voice.releasePos = 0.0;
            voice.releaseSamples = juce::jmax (voice.releaseSamples, 240.0);
        }
    }

    advanceEnvelope (voice);

    if (! voice.on)
        return;

    const int channels = voice.audio->getNumChannels();
    const float bus = juce::jlimit (0.0f, 1.0f, drumBus.load())
                     * (voice.sequenced ? juce::jlimit (0.0f, 1.0f, seqBus.load()) : 1.0f);
    float level = voice.gain * juce::jlimit (0.0f, 1.0f, voice.env) * bus;

    if (voice.fadeInSamples > 0.0 && voice.age < voice.fadeInSamples)
        level *= (float) (voice.age / voice.fadeInSamples);

    // The last 2 ms fade out, so a sample that ends on a loud value, or a region
    // cut short, does not click at its end.
    if (voice.increment != 0.0 && voice.filterRate >= 1000.0)
    {
        const double left = std::abs (voice.stop - voice.cursor) / std::abs (voice.increment);
        const double edge = voice.filterRate * 0.002;

        if (left < edge)
            level *= (float) juce::jmax (0.0, left / edge);
    }

    voice.age += 1.0;
    float loud = 0.0f;

    for (int channel = 0; channel < destChannels; ++channel)
    {
        if (dest[channel] == nullptr)
            continue;

        const int sourceChannel = channel < channels ? channel : channel % juce::jmax (1, channels);
        float side = 1.0f;

        if (channel == 0)
            side = juce::jmin (1.0f, 1.0f - voice.pan);
        else if (channel == 1)
            side = juce::jmin (1.0f, 1.0f + voice.pan);

        float raw = sampleAt (*voice.audio, sourceChannel, voice.cursor);

        if (voice.mono && channels > 1)
        {
            raw = 0.0f;

            for (int from = 0; from < channels; ++from)
                raw += sampleAt (*voice.audio, from, voice.cursor);

            raw /= (float) channels;
        }

        const float sample = filterSample (voice, sourceChannel, raw * level * side);
        dest[channel][index] += sample;
        loud = juce::jmax (loud, std::abs (sample));
    }

    if (peak != nullptr)
        *peak = juce::jmax (*peak, loud);

    voice.cursor += voice.increment;
}

void DrumRack::mix (juce::AudioBuffer<float>& buffer, int startSample, int numSamples, double sampleRate, double bpm,
                    juce::AudioBuffer<float>* sequenceSink, juce::AudioBuffer<float>* drumSink)
{
    if (numSamples <= 0 || sampleRate < 1000.0)
        return;

    juce::SpinLock::ScopedLockType guard (lock);
    juce::ScopedNoDenormals noDenormals;
    liveRate.store (sampleRate);
    float drumLoud = 0.0f;
    float seqLoud = 0.0f;
    const int destChannels = juce::jmin (8, buffer.getNumChannels());
    float* dest[8] = {};

    for (int channel = 0; channel < destChannels; ++channel)
        dest[channel] = buffer.getWritePointer (channel, startSample);

    float* seqDest[8] = {};
    int seqChannels = 0;

    if (sequenceSink != nullptr)
    {
        seqChannels = juce::jmin (8, sequenceSink->getNumChannels());

        for (int channel = 0; channel < seqChannels; ++channel)
            seqDest[channel] = sequenceSink->getWritePointer (channel);
    }

    float* liveDest[8] = {};
    int liveChannels = destChannels;

    if (drumSink != nullptr)
    {
        liveChannels = juce::jmin (8, drumSink->getNumChannels());

        for (int channel = 0; channel < liveChannels; ++channel)
            liveDest[channel] = drumSink->getWritePointer (channel);
    }
    else
    {
        for (int channel = 0; channel < destChannels; ++channel)
            liveDest[channel] = dest[channel];
    }

    const double stepSamples = sampleRate * 60.0 / juce::jlimit (20.0, 300.0, bpm)
                             * (4.0 / (double) juce::jmax (1, gridDivision));
    lastStepSamples = stepSamples;

    // Started while the roll or the metronome runs: join their beat, at the step where the
    // bar has got to. Started alone: the shared clock starts with the sequence.
    if (sequenceOn && sequenceJoin)
    {
        sequenceJoin = false;

        if (TempoClock::othersRunning (TempoClock::sequencer))
        {
            long long index = 0;
            double wait = 0.0;
            TempoClock::join (4.0 / (double) juce::jmax (1, gridDivision), sampleRate, juce::jlimit (20.0, 300.0, bpm), index, wait);
            const long long total = (long long) juce::jlimit (1, barCount, lengthBars) * juce::jmax (1, stepsPerBar);
            const long long at = ((index % total) + total) % total;   // a count-in runs the clock below zero
            playBar = (int) (at / juce::jmax (1, stepsPerBar));
            playStep = (int) (at % juce::jmax (1, stepsPerBar));
            samplesLeft = wait;
        }
        else
            TempoClock::restart();
    }

    for (int index = 0; index < numSamples; ++index)
    {
        if (sequenceOn && samplesLeft <= 0.0)
        {
            // A single pass used to stop in the same moment the last step
            // started, so the playhead never reached the last beat.
            if (sequenceFinishing)
            {
                sequenceOn = false;
                sequenceFinishing = false;
                TempoClock::setRunning (TempoClock::sequencer, false);
            }
            else
            {
                const int song = juce::jlimit (1, barCount, lengthBars);

                if (playBar < 0 || playBar >= song)
                {
                    if (sequenceLoop)
                    {
                        playBar = 0;
                        playStep = 0;
                    }
                    else
                    {
                        sequenceFinishing = true;
                        samplesLeft += juce::jmax (1.0, stepSamples);
                    }
                }

                if (! sequenceFinishing)
                {
                    heardBar.store (playBar);
                    heardStep.store (playStep);

                    for (int pad = 0; pad < padCount; ++pad)
                        if (steps[pad][playBar][playStep])
                        {
                            if (skipOnce[pad] == playBar * maxSteps + playStep)
                            {
                                skipOnce[pad] = -1;
                                continue;
                            }

                            startVoice (voices[pad], pads[(size_t) pad], sampleRate,
                                        (float) stepVelocity[pad][playBar][playStep] / 127.0f, pad);
                            voices[pad].sequenced = true;
                            voices[pad].gateLeft = (double) stepLength[pad][playBar][playStep] * juce::jmax (1.0, stepSamples);
                            hits.fetch_or (hitBit (pad));
                        }

                    ++playStep;

                    if (playStep >= stepsPerBar)
                    {
                        if (playBar >= song - 1)
                        {
                            if (sequenceLoop)
                            {
                                playStep = 0;
                                playBar = 0;
                            }
                            else
                            {
                                playStep = stepsPerBar - 1;
                                sequenceFinishing = true;
                            }
                        }
                        else
                        {
                            playStep = 0;
                            ++playBar;
                        }
                    }

                    samplesLeft += juce::jmax (1.0, stepSamples);
                }
            }
        }

        for (int pad = 0; pad < padCount; ++pad)
        {
            if (voices[pad].on)
            {
                voices[pad].gain = juce::jlimit (0.0f, 1.0f, pads[(size_t) pad].volume) * voices[pad].velocity;
                voices[pad].pan = juce::jlimit (-1.0f, 1.0f, pads[(size_t) pad].pan);
                voices[pad].mono = pads[(size_t) pad].mono;
                voices[pad].lowHz = lowCutHz (pads[(size_t) pad].low);
                voices[pad].highHz = highCutHz (pads[(size_t) pad].high);
                voices[pad].filterRate = sampleRate;

                if (! voices[pad].releasing)
                    shapeEnvelope (voices[pad], pads[(size_t) pad], sampleRate);
            }

            const bool toSequence = voices[pad].sequenced && sequenceSink != nullptr;
            addVoice (voices[pad],
                      toSequence ? seqDest : liveDest,
                      toSequence ? seqChannels : liveChannels,
                      index,
                      voices[pad].sequenced ? &seqLoud : &drumLoud);

            if (tails[pad].on)
            {
                const bool tailToSequence = tails[pad].sequenced && sequenceSink != nullptr;
                addVoice (tails[pad],
                          tailToSequence ? seqDest : liveDest,
                          tailToSequence ? seqChannels : liveChannels,
                          index,
                          tails[pad].sequenced ? &seqLoud : &drumLoud);
            }
        }

        if (sequenceOn)
            samplesLeft -= 1.0;
    }

    if (! sequenceOn)
        heardStep.store (-1);

    drumBlock.store (drumLoud);
    seqBlock.store (seqLoud);
}

juce::AudioBuffer<float> DrumRack::renderPad (const Pad& pad) const
{
    juce::AudioBuffer<float> rendered;

    if (pad.audio == nullptr || pad.audio->getNumSamples() < 1 || pad.sampleRate < 1000.0)
        return rendered;

    const double pitch = std::pow (2.0, ((double) pad.pitch + (double) pad.fine / 100.0) / 12.0);
    const int total = pad.audio->getNumSamples();
    const float startFrac = juce::jlimit (0.0f, 0.95f, pad.regionStart);
    const float spanFrac = juce::jlimit (0.05f, 1.0f - startFrac, pad.length);
    const int origin = juce::jlimit (0, total - 1, (int) std::llround ((double) total * startFrac));
    const int end = juce::jlimit (origin + 1, total, origin + (int) std::llround ((double) total * spanFrac));
    const int span = juce::jmax (1, end - origin);
    const int outSamples = juce::jmax (1, (int) std::llround ((double) span / pitch));
    rendered.setSize (pad.audio->getNumChannels(), outSamples);
    rendered.clear();
    const float gain = juce::jlimit (0.0f, 1.0f, pad.volume);
    Voice envelope;
    prepareEnvelope (envelope, pad, pad.sampleRate, (double) outSamples);
    envelope.on = true;
    envelope.lowHz = lowCutHz (pad.low);
    envelope.highHz = highCutHz (pad.high);
    envelope.filterRate = pad.sampleRate;

    for (int index = 0; index < outSamples; ++index)
    {
        advanceEnvelope (envelope);

        if (! envelope.on)
            break;

        const double cursor = (double) origin + (double) index * pitch;
        const float level = gain * juce::jlimit (0.0f, 1.0f, envelope.env);

        const int sourceChannels = pad.audio->getNumChannels();
        float mixed = 0.0f;

        if (pad.mono && sourceChannels > 1)
        {
            for (int from = 0; from < sourceChannels; ++from)
                mixed += sampleAt (*pad.audio, from, cursor);

            mixed /= (float) sourceChannels;
        }

        for (int channel = 0; channel < rendered.getNumChannels(); ++channel)
            rendered.setSample (channel, index, filterSample (envelope, channel,
                                (pad.mono && sourceChannels > 1 ? mixed : sampleAt (*pad.audio, channel, cursor)) * level));
    }

    const float placed = juce::jlimit (-1.0f, 1.0f, pad.pan);

    if (std::abs (placed) >= 0.0005f && rendered.getNumSamples() > 0 && rendered.getNumChannels() > 0)
    {
        if (rendered.getNumChannels() == 1)
        {
            const int count = rendered.getNumSamples();
            rendered.setSize (2, count, true, true, true);
            rendered.copyFrom (1, 0, rendered, 0, 0, count);
        }

        rendered.applyGain (0, 0, rendered.getNumSamples(), juce::jmin (1.0f, 1.0f - placed));

        if (rendered.getNumChannels() > 1)
            rendered.applyGain (1, 0, rendered.getNumSamples(), juce::jmin (1.0f, 1.0f + placed));
    }

    return rendered;
}

bool DrumRack::anyStep() const
{
    const int song = songBars();

    for (int pad = 0; pad < padCount; ++pad)
        for (int bar = 0; bar < song; ++bar)
            for (int step = 0; step < stepsPerBar; ++step)
                if (steps[pad][bar][step])
                    return true;

    return false;
}

int DrumRack::firstFilledBar() const
{
    for (int bar = 0; bar < barCount; ++bar)
        for (int pad = 0; pad < padCount; ++pad)
            for (int step = 0; step < stepsPerBar; ++step)
                if (steps[pad][bar][step])
                    return bar;

    return -1;
}

int DrumRack::lastFilledBar() const
{
    for (int bar = barCount - 1; bar >= 0; --bar)
        for (int pad = 0; pad < padCount; ++pad)
            for (int step = 0; step < stepsPerBar; ++step)
                if (steps[pad][bar][step])
                    return bar;

    return -1;
}

bool DrumRack::hasPadAudio() const
{
    juce::SpinLock::ScopedLockType guard (lock);

    for (const auto& pad : pads)
        if (pad.audio != nullptr && pad.audio->getNumSamples() > 0)
            return true;

    return false;
}

bool DrumRack::hasSequence() const
{
    juce::SpinLock::ScopedLockType guard (lock);
    return anyStep();
}

bool DrumRack::exportSequenceMidi (const juce::File& file, double bpm, int noteBase, juce::String& error) const
{
    auto copy = std::make_unique<Pattern>();
    const auto& pattern = copy->steps;
    const auto& lengths = copy->stepLength;
    const auto& levels = copy->stepVelocity;
    int grid = 16;
    int perBar = 16;
    int beats = 4;
    int unit = 4;
    int song = barCount;
    int shot = 1;
    auto hasPattern = false;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        std::memcpy (copy->steps, steps, sizeof (steps));
        std::memcpy (copy->stepLength, stepLength, sizeof (stepLength));
        std::memcpy (copy->stepVelocity, stepVelocity, sizeof (stepVelocity));
        hasPattern = anyStep();
        grid = juce::jmax (1, gridDivision);
        perBar = juce::jmax (1, stepsPerBar);
        beats = juce::jmax (1, meterBeats);
        unit = meterUnit;
        song = songBars();
        shot = cellSteps;
    }

    if (! hasPattern)
    {
        error = "The sequence is empty.";
        return false;
    }

    if (unit != 2 && unit != 4 && unit != 8 && unit != 16)
        unit = 4;

    constexpr int ppq = 960;
    const int ticksPerStep = juce::jmax (1, ppq * 4 / grid);
    const int micros = juce::jlimit (1, 0x00ffffff, juce::roundToInt (60000000.0 / juce::jlimit (20.0, 300.0, bpm)));
    juce::MidiMessageSequence track;

    auto addAt = [&track] (juce::MidiMessage message, int tick)
    {
        message.setTimeStamp ((double) tick);
        track.addEvent (std::move (message));
    };

    addAt (juce::MidiMessage::tempoMetaEvent (micros), 0);
    addAt (juce::MidiMessage::timeSignatureMetaEvent (beats, unit), 0);
    addAt (juce::MidiMessage::textMetaEvent (3, "Sequence"), 0);

    for (int pad = 0; pad < padCount; ++pad)
    {
        const int note = noteBase + pad;

        if (note < 0 || note > 127)
            continue;

        for (int bar = 0; bar < song; ++bar)
        {
            for (int step = 0; step < perBar; ++step)
            {
                if (! pattern[pad][bar][step])
                    continue;

                const int start = (bar * perBar + step) * ticksPerStep;
                const int span = lengths[pad][bar][step] > 0 ? (int) lengths[pad][bar][step] : shot;
                auto end = start + ticksPerStep * span;
                const int after = bar * perBar + step + span;
                const auto nextOn = after < song * perBar && pattern[pad][after / perBar][after % perBar];

                if (nextOn)
                    end = juce::jmax (start + 1, end - 1);

                addAt (juce::MidiMessage::noteOn (10, note, (juce::uint8) juce::jlimit (1, 127, (int) levels[pad][bar][step])), start);
                addAt (juce::MidiMessage::noteOff (10, note), end);
            }
        }
    }

    track.updateMatchedPairs();
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote (ppq);
    midi.addTrack (track);

    if (! file.getParentDirectory().createDirectory())
    {
        error = "Could not create " + file.getParentDirectory().getFullPathName();
        return false;
    }

    if (file.existsAsFile())
        file.deleteFile();

    juce::FileOutputStream out (file);

    if (! out.openedOk() || ! midi.writeTo (out))
    {
        error = "Could not write " + file.getFileName();
        return false;
    }

    out.flush();
    return true;
}

DrumRack::KitExport DrumRack::exportKit (const juce::File& folder, double bpm, ExportPart part)
{
    KitExport result;

    if (! folder.createDirectory())
    {
        result.error = "Could not create " + folder.getFullPathName();
        return result;
    }

    std::array<Pad, padCount> copy;
    bool hasPattern = false;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        copy = pads;
        hasPattern = anyStep();
    }

    if (part == ExportPart::pads)
    for (int pad = 0; pad < padCount; ++pad)
    {
        auto rendered = renderPad (copy[(size_t) pad]);

        if (rendered.getNumSamples() <= 0)
            continue;

        const auto number = juce::String (pad + 1).paddedLeft ('0', 2);
        const auto file = folder.getChildFile (number + " " + cleanPadName (copy[(size_t) pad].name) + ".wav");
        juce::String error;

        if (! writeWavFile (file, rendered, copy[(size_t) pad].sampleRate, 24, {}, error))
        {
            result.error = error.isNotEmpty() ? error : "Could not write " + file.getFileName();
            return result;
        }

        ++result.pads;
    }

    if (part != ExportPart::sequence || ! hasPattern)
        return result;

    juce::AudioBuffer<float> arrangement;

    if (! renderSequence (arrangement, bpm))
        return result;

    juce::String error;
    const auto mixFile = folder.getChildFile ("Arrangement.wav");

    if (! writeWavFile (mixFile, arrangement, 48000.0, 24, {}, error))
    {
        result.error = error.isNotEmpty() ? error : "Could not write the arrangement.";
        return result;
    }

    result.arrangement = true;
    return result;
}

int DrumRack::sequencePadState (int pad) const
{
    if (pad < 0 || pad >= padCount)
        return 0;

    juce::SpinLock::ScopedLockType guard (lock);
    bool hit = false;

    for (int bar = 0; bar < songBars() && ! hit; ++bar)
        for (int step = 0; step < stepsPerBar && ! hit; ++step)
            hit = steps[pad][bar][step];

    if (! hit)
        return 0;

    const auto& slot = pads[(size_t) pad];

    if (slot.audio == nullptr || slot.audio->getNumSamples() < 1 || slot.sampleRate < 1000.0)
        return 1;

    return 2;
}

juce::String DrumRack::sequencePadName (int pad) const
{
    if (pad < 0 || pad >= padCount)
        return {};

    juce::SpinLock::ScopedLockType guard (lock);
    auto name = pads[(size_t) pad].name.trim();

    if (name.isEmpty())
        name = "Pad " + juce::String (pad + 1);

    return name;
}

bool DrumRack::renderSequence (juce::AudioBuffer<float>& dest, double bpm, int onlyPad)
{
    std::array<Pad, padCount> copy;
    auto held = std::make_unique<Pattern>();
    const auto& pattern = held->steps;
    const auto& lengths = held->stepLength;
    const auto& levels = held->stepVelocity;
    bool hasPattern = false;
    int grid = 16;
    int perBar = 16;
    int song = barCount;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        copy = pads;
        std::memcpy (held->steps, steps, sizeof (steps));
        std::memcpy (held->stepLength, stepLength, sizeof (stepLength));
        std::memcpy (held->stepVelocity, stepVelocity, sizeof (stepVelocity));
        hasPattern = anyStep();
        grid = juce::jmax (1, gridDivision);
        perBar = juce::jmax (1, stepsPerBar);
        song = songBars();
    }

    if (onlyPad >= 0)
    {
        hasPattern = false;

        if (onlyPad < padCount)
            for (int bar = 0; bar < song && ! hasPattern; ++bar)
                for (int step = 0; step < perBar && ! hasPattern; ++step)
                    hasPattern = pattern[onlyPad][bar][step];
    }

    if (! hasPattern)
        return false;

    constexpr double rate = 48000.0;
    const double stepSamples = rate * 60.0 / juce::jlimit (20.0, 300.0, bpm) * (4.0 / (double) grid);
    const int barSteps = perBar;
    const int totalSteps = song * barSteps;
    const int totalSamples = juce::jmax (1, (int) std::llround (stepSamples * (double) totalSteps));
    juce::AudioBuffer<float> arrangement (2, totalSamples);
    arrangement.clear();
    Voice local[padCount];
    int bar = 0;
    int step = 0;
    double left = 0.0;

    for (int index = 0; index < totalSamples; ++index)
    {
        if (left <= 0.0 && bar < song)
        {
            for (int pad = 0; pad < padCount; ++pad)
            {
                if (onlyPad >= 0 && pad != onlyPad)
                    continue;

                if (pattern[pad][bar][step])
                {
                    startVoice (local[pad], copy[(size_t) pad], rate, (float) levels[pad][bar][step] / 127.0f, pad);
                    local[pad].sequenced = true;
                    local[pad].gateLeft = (double) lengths[pad][bar][step] * juce::jmax (1.0, stepSamples);
                }
            }

            ++step;

            if (step >= barSteps)
            {
                step = 0;
                ++bar;
            }

            left += juce::jmax (1.0, stepSamples);
        }

        float* lane[2] = { arrangement.getWritePointer (0, index), arrangement.getWritePointer (1, index) };

        for (int pad = 0; pad < padCount; ++pad)
            addVoice (local[pad], lane, 2, 0);

        left -= 1.0;
    }

    dest = std::move (arrangement);
    return true;
}

DrumRack::Snapshot DrumRack::captureEdit() const
{
    Snapshot snap;
    juce::SpinLock::ScopedLockType guard (lock);

    for (int pad = 0; pad < padCount; ++pad)
    {
        const auto& slot = pads[(size_t) pad];
        auto& saved = snap.pads[(size_t) pad];
        saved.audio = slot.audio;
        saved.sampleRate = slot.sampleRate;
        saved.name = slot.name;
        saved.volume = slot.volume;
        saved.pitch = slot.pitch;
        saved.fine = slot.fine;
        saved.reverse = slot.reverse;
        saved.regionStart = slot.regionStart;
        saved.length = slot.length;
        saved.attack = slot.attack;
        saved.decay = slot.decay;
        saved.sustain = slot.sustain;
        saved.release = slot.release;
        saved.low = slot.low;
        saved.high = slot.high;
        saved.pan = slot.pan;
        saved.mono = slot.mono;
        saved.sourceId = slot.sourceId;
    }

    auto held = std::make_shared<Pattern>();
    std::memcpy (held->steps, steps, sizeof (steps));
    std::memcpy (held->stepLength, stepLength, sizeof (stepLength));
    std::memcpy (held->stepVelocity, stepVelocity, sizeof (stepVelocity));
    snap.pattern = std::move (held);
    snap.grid = gridCode();
    snap.sequenceLoop = sequenceLoop;
    snap.selected = selected;
    return snap;
}

bool DrumRack::sameEdit (const Snapshot& before, const Snapshot& after) const
{
    if (before.sequenceLoop != after.sequenceLoop || before.selected != after.selected || before.grid != after.grid)
        return false;

    if (before.pattern != after.pattern)
    {
        if (before.pattern == nullptr || after.pattern == nullptr)
            return false;

        const auto& left = *before.pattern;
        const auto& right = *after.pattern;

        if (std::memcmp (left.steps, right.steps, sizeof (left.steps)) != 0
            || std::memcmp (left.stepLength, right.stepLength, sizeof (left.stepLength)) != 0
            || std::memcmp (left.stepVelocity, right.stepVelocity, sizeof (left.stepVelocity)) != 0)
            return false;
    }

    for (int pad = 0; pad < padCount; ++pad)
    {
        const auto& left = before.pads[(size_t) pad];
        const auto& right = after.pads[(size_t) pad];

        if (left.audio != right.audio || left.name != right.name || left.pitch != right.pitch || left.fine != right.fine || left.reverse != right.reverse)
            return false;

        if (std::abs (left.sampleRate - right.sampleRate) > 0.1
            || std::abs (left.volume - right.volume) > 0.0001f
            || std::abs (left.regionStart - right.regionStart) > 0.0001f
            || std::abs (left.length - right.length) > 0.0001f
            || std::abs (left.attack - right.attack) > 0.0001f
            || std::abs (left.decay - right.decay) > 0.0001f
            || std::abs (left.sustain - right.sustain) > 0.0001f
            || std::abs (left.release - right.release) > 0.0001f
            || std::abs (left.low - right.low) > 0.0001f
            || std::abs (left.high - right.high) > 0.0001f
            || std::abs (left.pan - right.pan) > 0.0001f
            || left.mono != right.mono
            || left.sourceId != right.sourceId)
            return false;
    }

    return true;
}

void DrumRack::beginEdit()
{
    if (restoringEdit)
        return;

    if (editDepth++ == 0)
        editHeld = captureEdit();
}

void DrumRack::endEdit()
{
    if (restoringEdit || editDepth <= 0)
        return;

    if (--editDepth > 0)
        return;

    if (saveWanted)
        saveJson();

    if (onEdited == nullptr)
        return;

    const auto now = captureEdit();

    if (! sameEdit (editHeld, now))
        onEdited (editHeld);
}

void DrumRack::edit (const std::function<void()>& change)
{
    if (restoringEdit)
    {
        if (change)
            change();

        return;
    }

    beginEdit();

    if (change)
        change();

    endEdit();
}

void DrumRack::restoreEdit (const Snapshot& snapshot)
{
    std::array<std::shared_ptr<juce::AudioBuffer<float>>, padCount> previous;

    restoringEdit = true;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (int pad = 0; pad < padCount; ++pad)
            previous[(size_t) pad] = pads[(size_t) pad].audio;

        for (int pad = 0; pad < padCount; ++pad)
        {
            const auto& saved = snapshot.pads[(size_t) pad];
            auto& slot = pads[(size_t) pad];
            slot.audio = saved.audio;
            slot.sampleRate = saved.sampleRate;
            slot.name = saved.name;
            slot.volume = saved.volume;
            slot.pitch = saved.pitch;
            slot.fine = saved.fine;
            slot.reverse = saved.reverse;
            slot.regionStart = saved.regionStart;
            slot.length = saved.length;
            slot.attack = saved.attack;
            slot.decay = saved.decay;
            slot.sustain = saved.sustain;
            slot.release = saved.release;
            slot.low = saved.low;
            slot.high = saved.high;
            slot.pan = saved.pan;
            slot.mono = saved.mono;
            slot.sourceId = saved.sourceId;
        }

        if (snapshot.pattern != nullptr)
        {
            std::memcpy (steps, snapshot.pattern->steps, sizeof (steps));
            std::memcpy (stepLength, snapshot.pattern->stepLength, sizeof (stepLength));
            std::memcpy (stepVelocity, snapshot.pattern->stepVelocity, sizeof (stepVelocity));
        }

        sequenceLoop = snapshot.sequenceLoop;
        selected = juce::jlimit (0, padCount - 1, snapshot.selected);
    }

    // The steps were saved at that grid's resolution.
    if (snapshot.grid != gridCode())
    {
        setMeter (meterBeats, meterUnit, snapshot.grid);

        if (onGridRestored)
            onGridRestored (gridCode());
    }

    for (int pad = 0; pad < padCount; ++pad)
        if (previous[(size_t) pad] != pads[(size_t) pad].audio)
            savePadAudio (pad);

    saveJson();
    restoringEdit = false;
    select (selected);

    if (onRegion)
        onRegion();
}

void DrumRack::savePadAudio (int pad)
{
    if (storage == juce::File() || ! juce::isPositiveAndBelow (pad, padCount))
        return;

    const auto file = storage.getChildFile ("pad-" + juce::String (pad + 1).paddedLeft ('0', 2) + ".wav");
    std::shared_ptr<juce::AudioBuffer<float>> audio;
    double rate = 0.0;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        audio = pads[(size_t) pad].audio;
        rate = pads[(size_t) pad].sampleRate;
    }

    if (audio == nullptr)
    {
        file.deleteFile();
        return;
    }

    juce::String error;
    writeWavFile (file, *audio, rate, 32, {}, error);
}

void DrumRack::saveJson()
{
    if (storage == juce::File())
        return;

    // A drag (a trim on the wave, a knob) saves once at its end, not on every move: writing
    // rack.json each time made the drag lag.
    if (editDepth > 0)
    {
        saveWanted = true;
        return;
    }

    saveWanted = false;

    std::array<Pad, padCount> copy;
    auto held = std::make_unique<Pattern>();
    const auto& pattern = held->steps;
    const auto& lengths = held->stepLength;
    const auto& levels = held->stepVelocity;
    bool loop = true;
    int bar = 0;
    int barsOnScreen = 1;
    int song = 1;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        copy = pads;
        std::memcpy (held->steps, steps, sizeof (steps));
        std::memcpy (held->stepLength, stepLength, sizeof (stepLength));
        std::memcpy (held->stepVelocity, stepVelocity, sizeof (stepVelocity));
        loop = sequenceLoop;
        bar = viewBar;
        barsOnScreen = viewBars;
        song = songBars();
    }

    auto root = new juce::DynamicObject();
    juce::Array<juce::var> list;
    juce::String patternText;
    patternText.preallocateBytes ((size_t) padCount * barCount * maxSteps);

    for (int pad = 0; pad < padCount; ++pad)
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("name", copy[(size_t) pad].name);
        item->setProperty ("volume", (double) copy[(size_t) pad].volume);
        item->setProperty ("pitch", copy[(size_t) pad].pitch);
        item->setProperty ("fine", (double) copy[(size_t) pad].fine);
        item->setProperty ("reverse", copy[(size_t) pad].reverse);
        item->setProperty ("length", (double) copy[(size_t) pad].length);
        item->setProperty ("regionStart", (double) copy[(size_t) pad].regionStart);
        item->setProperty ("attack", (double) copy[(size_t) pad].attack);
        item->setProperty ("decay", (double) copy[(size_t) pad].decay);
        item->setProperty ("sustain", (double) copy[(size_t) pad].sustain);
        item->setProperty ("release", (double) copy[(size_t) pad].release);
        item->setProperty ("low", (double) copy[(size_t) pad].low);
        item->setProperty ("high", (double) copy[(size_t) pad].high);
        item->setProperty ("pan", (double) copy[(size_t) pad].pan);
        item->setProperty ("mono", copy[(size_t) pad].mono);
        item->setProperty ("clip", copy[(size_t) pad].sourceId);
        list.add (juce::var (item));

        for (int patternBar = 0; patternBar < barCount; ++patternBar)
            for (int step = 0; step < maxSteps; ++step)
                patternText += pattern[pad][patternBar][step] ? '1' : '0';
    }

    juce::Array<juce::var> stretched;

    for (int pad = 0; pad < padCount; ++pad)
        for (int patternBar = 0; patternBar < barCount; ++patternBar)
            for (int step = 0; step < maxSteps; ++step)
                if (pattern[pad][patternBar][step] && lengths[pad][patternBar][step] > 0)
                {
                    juce::Array<juce::var> entry;
                    entry.add (pad);
                    entry.add (patternBar);
                    entry.add (step);
                    entry.add ((int) lengths[pad][patternBar][step]);
                    stretched.add (juce::var (entry));
                }

    juce::Array<juce::var> softer;

    for (int pad = 0; pad < padCount; ++pad)
        for (int patternBar = 0; patternBar < barCount; ++patternBar)
            for (int step = 0; step < maxSteps; ++step)
                if (pattern[pad][patternBar][step] && levels[pad][patternBar][step] != defaultVelocity)
                {
                    juce::Array<juce::var> entry;
                    entry.add (pad);
                    entry.add (patternBar);
                    entry.add (step);
                    entry.add ((int) levels[pad][patternBar][step]);
                    softer.add (juce::var (entry));
                }

    root->setProperty ("pads", list);
    root->setProperty ("steps", patternText);
    root->setProperty ("stepLengths", stretched);
    root->setProperty ("stepVelocity", softer);
    root->setProperty ("velocityLane", velocityLane);
    root->setProperty ("loop", loop);
    root->setProperty ("hear", audition);
    root->setProperty ("pencil", pencil.load());
    root->setProperty ("bar", bar);
    root->setProperty ("bars", barsOnScreen);
    root->setProperty ("length", song);
    storage.createDirectory();
    storage.getChildFile ("rack.json").replaceWithText (juce::JSON::toString (juce::var (root)));
}

void DrumRack::setPadNote (int pad, int note)
{
    if (! juce::isPositiveAndBelow (pad, padCount))
        return;

    note = note < 0 ? -1 : juce::jlimit (0, 127, note);

    // One note plays one pad: a pad that had this note gives it up.
    if (note >= 0)
        for (int other = 0; other < padCount; ++other)
            if (other != pad && padNotes[other].load() == note)
                padNotes[other].store (-1);

    padNotes[pad].store (note);

    if (onPadNotesChanged)
        onPadNotesChanged();

    if (auto* panel = rackPanel())
        panel->repaint();
}

int DrumRack::padForNote (int note, int base, bool keysOn) const
{
    bool chosen = false;

    for (int pad = 0; pad < padCount; ++pad)
    {
        const int assigned = padNotes[pad].load();

        if (assigned == note)
            return pad;

        chosen = chosen || assigned >= 0;
    }

    // The drum keys still play pads that were not given a note of their own.
    if (keysOn && note >= base && note < base + padCount && padNotes[note - base].load() < 0)
        return note - base;

    juce::ignoreUnused (chosen);
    return -1;
}

juce::String DrumRack::padNotesText() const
{
    juce::StringArray parts;

    for (int pad = 0; pad < padCount; ++pad)
        parts.add (juce::String (padNotes[pad].load()));

    return parts.joinIntoString (",");
}

void DrumRack::setPadNotesText (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text, ",", "");

    for (int pad = 0; pad < padCount; ++pad)
        padNotes[pad].store (pad < parts.size() && parts[pad].trim().isNotEmpty()
                                 ? juce::jlimit (-1, 127, parts[pad].getIntValue()) : -1);
}
