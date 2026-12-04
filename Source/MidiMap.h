#pragma once

#include "MidiFx.h"
#include "Accents.h"
#include <JuceHeader.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <typeinfo>
#include <vector>

// MIDI Map. While Map is on, this layer lights every knob and slider in the
// window. Click one, then move a knob, fader, or key on the MIDI device to link
// them. Linked controls follow the device from then on. The layer only takes
// clicks on the lit controls, so the rest of the window still works.
class MidiMapOverlay : public juce::Component,
                       private juce::Timer
{
public:
    std::function<void (const juce::String&)> onStatus;
    std::function<void (const juce::String& packed)> onStore;
    std::function<void()> onLinksChanged;

    explicit MidiMapOverlay (juce::Component& rootIn) : root (rootIn)
    {
        setInterceptsMouseClicks (true, false);
        setAlwaysOnTop (false);
        startTimerHz (30);
    }

    ~MidiMapOverlay() override
    {
        stopTimer();
        finishGestures (true);
    }

    void setMapMode (bool on)
    {
        if (mapMode == on)
            return;

        mapMode = on;
        selected = nullptr;
        learning.store (false);
        setVisible (on);

        if (on)
        {
            toFront (false);

            if (onStatus)
                onStatus ("Map: click a lit knob or slider, then move a knob, fader, or key on your MIDI device. Right-click a lit control to unlink it.");
        }
        else if (onStatus)
            onStatus ("Map off. " + summary());

        repaint();
    }

    bool isMapMode() const { return mapMode; }

    // Called on the MIDI thread. True when the message belongs to Map and should
    // not also play a note.
    bool incoming (const juce::MidiMessage& message)
    {
        int code = -1;
        float value = 0.0f;

        if (message.isController())
        {
            code = makeCode (0, message.getChannel(), message.getControllerNumber());
            value = (float) message.getControllerValue() / 127.0f;
        }
        else if (message.isNoteOn())
        {
            code = makeCode (1, message.getChannel(), message.getNoteNumber());
            value = message.getFloatVelocity();
        }
        else if (message.isNoteOff())
        {
            code = makeCode (1, message.getChannel(), message.getNoteNumber());

            juce::SpinLock::ScopedLockType guard (codeLock);
            return std::find (codes.begin(), codes.end(), code) != codes.end();
        }

        if (code < 0)
            return false;

        bool mapped = false;

        {
            juce::SpinLock::ScopedLockType guard (codeLock);
            mapped = std::find (codes.begin(), codes.end(), code) != codes.end();
        }

        const bool takeIt = mapped || learning.load() || message.isController();

        if (! takeIt)
            return false;

        int start1, size1, start2, size2;
        fifo.prepareToWrite (1, start1, size1, start2, size2);

        if (size1 > 0)
        {
            events[(size_t) start1] = { code, value };
            fifo.finishedWrite (1);
        }

        return true;
    }

    juce::String pack() const
    {
        juce::StringArray parts;

        for (const auto& link : links)
            parts.add (juce::String (link.code) + "=" + link.path);

        return parts.joinIntoString ("|");
    }

    void unpack (const juce::String& text)
    {
        links.clear();

        for (const auto& part : juce::StringArray::fromTokens (text, "|", ""))
        {
            if (! part.contains ("="))
                continue;

            Link link;
            link.code = part.upToFirstOccurrenceOf ("=", false, false).getIntValue();
            link.path = part.fromFirstOccurrenceOf ("=", false, false).trim();

            if (link.code > 0 && link.path.contains (":"))
                links.push_back (link);
        }

        publishCodes();
    }

    void clearAll()
    {
        finishGestures (true);
        links.clear();
        publishCodes();
        store();

        if (onStatus)
            onStatus ("Every MIDI link is gone.");

        repaint();
    }

    int linkCount() const { return (int) links.size(); }

    juce::String summary() const
    {
        if (links.empty())
            return "No MIDI links yet.";

        return juce::String ((int) links.size()) + ((int) links.size() == 1 ? " control is" : " controls are") + " linked to MIDI.";
    }

    bool hitTest (int x, int y) override
    {
        if (! mapMode)
            return false;

        for (const auto& target : collectTargets())
            if (target.area.contains (x, y))
                return true;

        return false;
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        for (const auto& target : collectTargets())
        {
            if (! target.area.contains (event.getPosition()))
                continue;

            const auto path = pathOf (target.component);

            if (event.mods.isPopupMenu())
            {
                const auto before = links.size();
                links.erase (std::remove_if (links.begin(), links.end(), [&path] (const Link& link) { return link.path == path; }),
                             links.end());

                if (links.size() != before)
                {
                    publishCodes();
                    store();

                    if (onStatus)
                        onStatus ("Unlinked that control.");
                }

                repaint();
                return;
            }

            selected = target.component;
            learning.store (true);

            if (onStatus)
                onStatus ("Now move a knob, fader, or key on your MIDI device.");

            repaint();
            return;
        }
    }

    void paint (juce::Graphics& g) override
    {
        if (! mapMode)
            return;

        for (const auto& target : collectTargets())
        {
            const auto path = pathOf (target.component);
            const Link* link = findByPath (path);
            const bool chosen = target.component == selected.getComponent();
            auto box = target.area.toFloat().reduced (0.5f);
            // All in the MIDI Map colour picked in Options: a mapped control is filled more and
            // the one waiting for a knob or key is outlined heavier.
            const auto accent = Accents::get (Accents::midiMap);
            g.setColour (accent.withAlpha (chosen ? 0.32f : link != nullptr ? 0.26f : 0.12f));
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (chosen ? accent.brighter (0.4f) : accent.withAlpha (link != nullptr ? 1.0f : 0.75f));
            g.drawRoundedRectangle (box, 4.0f, chosen ? 2.4f : link != nullptr ? 1.6f : 1.1f);

            if (link != nullptr)
            {
                const auto text = codeName (link->code);
                g.setFont (juce::FontOptions (10.5f));
                const int textW = juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (10.5f)), text) + 8;
                auto tag = juce::Rectangle<float> ((float) target.area.getX(), (float) target.area.getY(), (float) textW, 13.0f);
                g.setColour (juce::Colour (0xff0c0c0c));
                g.fillRoundedRectangle (tag, 3.0f);
                g.setColour (accent);
                g.drawText (text, tag, juce::Justification::centred, false);
            }
        }
    }

    static juce::String codeName (int code)
    {
        const int kind = (code >> 12) & 0xf;
        const int channel = (code >> 8) & 0xf;
        const int number = code & 0xff;
        juce::String text = kind == 0 ? "CC " + juce::String (number)
                                      : juce::MidiMessage::getMidiNoteName (number, true, true, 3);

        if (channel != 1)
            text << " ch" << channel;

        return text;
    }

private:
    struct Link
    {
        int code = 0;
        juce::String path;
        bool active = false;
        double lastMs = 0.0;
    };

    struct Event
    {
        int code = 0;
        float value = 0.0f;
    };

    struct Target
    {
        juce::Component* component = nullptr;
        juce::Rectangle<int> area;
    };

    static int makeCode (int kind, int channel, int number)
    {
        return (kind << 12) | ((juce::jlimit (1, 16, channel) & 0xf) << 8) | (number & 0xff);
    }

    static bool canMap (juce::Component* component)
    {
        return dynamic_cast<MidiMappable*> (component) != nullptr || dynamic_cast<juce::Slider*> (component) != nullptr;
    }

    std::vector<Target> collectTargets() const
    {
        std::vector<Target> found;
        collect (root, found);
        return found;
    }

    void collect (juce::Component& parent, std::vector<Target>& found) const
    {
        for (auto* child : parent.getChildren())
        {
            if (child == this || ! child->isVisible())
                continue;

            if (canMap (child) && child->isShowing() && child->isEnabled())
            {
                auto area = getLocalArea (child, child->getLocalBounds());

                // Keep only the part a scrolling list actually shows.
                for (auto* up = child->getParentComponent(); up != nullptr && up != &root; up = up->getParentComponent())
                    area = area.getIntersection (getLocalArea (up, up->getLocalBounds()));

                if (area.getWidth() > 4 && area.getHeight() > 4)
                    found.push_back ({ child, area });

                continue;
            }

            collect (*child, found);
        }
    }

    // A step in a path is the control's kind and its place among siblings of
    // that same kind. Bringing some other panel to the front reorders the
    // children but not that place, so a link keeps finding its control.
    static juce::String kindOf (const juce::Component& component)
    {
        return juce::String (typeid (component).name()).removeCharacters (" .:/|");
    }

    static int placeAmongKind (const juce::Component& parent, const juce::Component& child)
    {
        const auto kind = kindOf (child);
        int place = 0;

        for (auto* sibling : parent.getChildren())
        {
            if (sibling == &child)
                return place;

            if (kindOf (*sibling) == kind)
                ++place;
        }

        return -1;
    }

    juce::String pathOf (juce::Component* component) const
    {
        juce::StringArray steps;

        for (auto* at = component; at != nullptr && at != &root; at = at->getParentComponent())
        {
            auto* parent = at->getParentComponent();

            if (parent == nullptr)
                return {};

            steps.insert (0, kindOf (*at) + ":" + juce::String (placeAmongKind (*parent, *at)));
        }

        return steps.joinIntoString ("/");
    }

    juce::Component* resolve (const juce::String& path) const
    {
        juce::Component* at = &root;

        for (const auto& step : juce::StringArray::fromTokens (path, "/", ""))
        {
            const auto kind = step.upToLastOccurrenceOf (":", false, false);
            const int place = step.fromLastOccurrenceOf (":", false, false).getIntValue();
            juce::Component* found = nullptr;
            int seen = 0;

            if (at == nullptr)
                return nullptr;

            for (auto* child : at->getChildren())
            {
                if (kindOf (*child) != kind)
                    continue;

                if (seen++ == place)
                {
                    found = child;
                    break;
                }
            }

            at = found;
        }

        return at != nullptr && at != &root && canMap (at) ? at : nullptr;
    }

    const Link* findByPath (const juce::String& path) const
    {
        for (const auto& link : links)
            if (link.path == path)
                return &link;

        return nullptr;
    }

    void publishCodes()
    {
        std::vector<int> next;

        for (const auto& link : links)
            next.push_back (link.code);

        juce::SpinLock::ScopedLockType guard (codeLock);
        codes = std::move (next);
    }

    void store()
    {
        if (onStore)
            onStore (pack());

        if (onLinksChanged)
            onLinksChanged();
    }

    void apply (Link& link, float value, bool note)
    {
        auto* component = resolve (link.path);

        if (component == nullptr)
            return;

        if (auto* mappable = dynamic_cast<MidiMappable*> (component))
        {
            if (! link.active)
            {
                mappable->midiBegin();
                link.active = true;
            }

            // A key flips between the two ends, so it works like a switch.
            mappable->midiMove (note ? (mappable->midiValue() < 0.5f ? 1.0f : 0.0f) : value);
        }
        else if (auto* slider = dynamic_cast<juce::Slider*> (component))
        {
            if (! link.active)
            {
                slider->startedDragging();
                link.active = true;
            }

            const double proportion = note ? (slider->valueToProportionOfLength (slider->getValue()) < 0.5 ? 1.0 : 0.0) : (double) value;
            slider->setValue (slider->proportionOfLengthToValue (juce::jlimit (0.0, 1.0, proportion)), juce::sendNotificationSync);
        }

        link.lastMs = juce::Time::getMillisecondCounterHiRes();
    }

    void finishGestures (bool all)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();

        for (auto& link : links)
        {
            if (! link.active || (! all && now - link.lastMs < 350.0))
                continue;

            link.active = false;

            if (auto* component = resolve (link.path))
            {
                if (auto* mappable = dynamic_cast<MidiMappable*> (component))
                    mappable->midiEnd();
                else if (auto* slider = dynamic_cast<juce::Slider*> (component))
                    slider->stoppedDragging();
            }
        }
    }

    void timerCallback() override
    {
        int start1, size1, start2, size2;
        const int ready = fifo.getNumReady();
        fifo.prepareToRead (ready, start1, size1, start2, size2);
        bool changed = false;

        const auto handle = [&] (const Event& event)
        {
            const bool note = ((event.code >> 12) & 0xf) == 1;

            if (learning.load() && selected != nullptr)
            {
                const auto path = pathOf (selected.getComponent());

                if (path.isEmpty())
                    return;

                finishGestures (true);
                links.erase (std::remove_if (links.begin(), links.end(),
                                             [&] (const Link& link) { return link.path == path || link.code == event.code; }),
                             links.end());
                Link link;
                link.code = event.code;
                link.path = path;
                links.push_back (link);
                publishCodes();
                store();
                learning.store (false);
                selected = nullptr;
                changed = true;

                if (onStatus)
                    onStatus ("Linked " + codeName (event.code) + ". Click another lit control to link more, or click Map to finish.");

                return;
            }

            if (note && event.value <= 0.0f)
                return;

            for (auto& link : links)
                if (link.code == event.code)
                    apply (link, event.value, note);
        };

        for (int index = 0; index < size1; ++index)
            handle (events[(size_t) (start1 + index)]);

        for (int index = 0; index < size2; ++index)
            handle (events[(size_t) (start2 + index)]);

        fifo.finishedRead (size1 + size2);
        finishGestures (false);

        if (mapMode && (changed || ++paintTicks % 3 == 0))
            repaint();
    }

    juce::Component& root;
    std::vector<Link> links;
    juce::SpinLock codeLock;
    std::vector<int> codes;
    juce::AbstractFifo fifo { 512 };
    std::array<Event, 512> events {};
    std::atomic<bool> learning { false };
    juce::Component::SafePointer<juce::Component> selected;
    bool mapMode = false;
    int paintTicks = 0;
};
