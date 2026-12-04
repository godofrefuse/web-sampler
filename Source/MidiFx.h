#pragma once

#include <JuceHeader.h>
#include <atomic>

// The MIDI tools that sit between a played key and the instrument: Scale keeps
// every key inside a key and scale, and Chord turns one key into a chord. They
// work on the synth keys, the Sampler keys, and a MIDI keyboard. The piano roll
// records the notes that come out, so a recorded chord is a chord in the roll.

inline constexpr int midiScaleCount = 14;
inline constexpr int midiCustomScale = midiScaleCount - 1;
inline constexpr int midiChordCount = 18;

struct MidiScaleDef
{
    const char* name;
    int mask; // bit n set means the note n semitones above the key is in the scale
};

inline int scaleMaskOf (std::initializer_list<int> steps)
{
    int mask = 0;

    for (int step : steps)
        mask |= 1 << (((step % 12) + 12) % 12);

    return mask;
}

inline const MidiScaleDef& midiScale (int index)
{
    static const MidiScaleDef scales[midiScaleCount] = {
        { "Major (Ionian)", scaleMaskOf ({ 0, 2, 4, 5, 7, 9, 11 }) },
        { "Dorian", scaleMaskOf ({ 0, 2, 3, 5, 7, 9, 10 }) },
        { "Phrygian", scaleMaskOf ({ 0, 1, 3, 5, 7, 8, 10 }) },
        { "Lydian", scaleMaskOf ({ 0, 2, 4, 6, 7, 9, 11 }) },
        { "Mixolydian", scaleMaskOf ({ 0, 2, 4, 5, 7, 9, 10 }) },
        { "Minor (Aeolian)", scaleMaskOf ({ 0, 2, 3, 5, 7, 8, 10 }) },
        { "Locrian", scaleMaskOf ({ 0, 1, 3, 5, 6, 8, 10 }) },
        { "Harmonic Minor", scaleMaskOf ({ 0, 2, 3, 5, 7, 8, 11 }) },
        { "Melodic Minor", scaleMaskOf ({ 0, 2, 3, 5, 7, 9, 11 }) },
        { "Major Pentatonic", scaleMaskOf ({ 0, 2, 4, 7, 9 }) },
        { "Minor Pentatonic", scaleMaskOf ({ 0, 3, 5, 7, 10 }) },
        { "Blues", scaleMaskOf ({ 0, 3, 5, 6, 7, 10 }) },
        { "Chromatic", 0xfff },
        { "Custom", 0xfff }
    };

    return scales[juce::jlimit (0, midiScaleCount - 1, index)];
}

inline const char* midiKeyName (int key)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[((key % 12) + 12) % 12];
}

struct MidiChordDef
{
    const char* name;
    int count;
    int steps[6];
    bool diatonic; // stacked thirds inside the active scale instead of fixed steps
};

inline const MidiChordDef& midiChord (int index)
{
    static const MidiChordDef chords[midiChordCount] = {
        { "Major", 3, { 0, 4, 7 }, false },
        { "Minor", 3, { 0, 3, 7 }, false },
        { "Dim", 3, { 0, 3, 6 }, false },
        { "Aug", 3, { 0, 4, 8 }, false },
        { "Sus2", 3, { 0, 2, 7 }, false },
        { "Sus4", 3, { 0, 5, 7 }, false },
        { "Maj7", 4, { 0, 4, 7, 11 }, false },
        { "Min7", 4, { 0, 3, 7, 10 }, false },
        { "Dom7", 4, { 0, 4, 7, 10 }, false },
        { "Min7b5", 4, { 0, 3, 6, 10 }, false },
        { "Major 6", 4, { 0, 4, 7, 9 }, false },
        { "Add9", 4, { 0, 4, 7, 14 }, false },
        { "Min9", 5, { 0, 3, 7, 10, 14 }, false },
        { "Maj9", 5, { 0, 4, 7, 11, 14 }, false },
        { "Power", 3, { 0, 7, 12 }, false },
        { "Octave", 2, { 0, 12 }, false },
        { "In Scale", 3, { 0, 2, 4 }, true },
        { "In Scale 7th", 4, { 0, 2, 4, 6 }, true }
    };

    return chords[juce::jlimit (0, midiChordCount - 1, index)];
}

struct MidiFxSettings
{
    bool scaleOn = false;
    int key = 0;          // 0 is C
    int scale = 5;        // Minor (Aeolian)
    int customMask = 0xfff;
    int snap = 0;         // 0 nearest, 1 up, 2 down, 3 leave out
    bool chordOn = false;
    int chord = 0;
    int inversion = 0;    // 0 to 3
    int voicing = 0;      // 0 close, 1 open (the middle note up an octave), 2 wide (root down an octave)
    int octave = 0;       // -2 to +2, moves every played note while Chord or Scale is on

    int scaleMask() const
    {
        return scale == midiCustomScale ? (customMask & 0xfff) : midiScale (scale).mask;
    }

    bool inScale (int note) const
    {
        const int degree = (((note - key) % 12) + 12) % 12;
        return (scaleMask() & (1 << degree)) != 0;
    }

    // -1 when the note is left out.
    int snapNote (int note) const
    {
        if (! scaleOn || scaleMask() == 0 || inScale (note))
            return note;

        if (snap == 3)
            return -1;

        for (int distance = 1; distance < 12; ++distance)
        {
            const bool tryUp = snap != 2;
            const bool tryDown = snap != 1;

            if (tryUp && note + distance <= 127 && inScale (note + distance))
                return note + distance;

            if (tryDown && note - distance >= 0 && inScale (note - distance))
                return note - distance;
        }

        return note;
    }

    // The scale degree count up from a note inside the scale.
    int stepInScale (int note, int degrees) const
    {
        int at = note;

        for (int moved = 0; moved < degrees && at < 127; )
        {
            ++at;

            if (inScale (at))
                ++moved;
        }

        return at;
    }

    // Fills out with the notes to play for one key. Returns how many.
    int expand (int note, int* out, int maxOut) const
    {
        if (out == nullptr || maxOut <= 0)
            return 0;

        // Octave belongs to the Chord page: with Chord and Scale off the keys play as they are,
        // so a shift left set there does not quietly move every note.
        if (chordOn || scaleOn)
            note += juce::jlimit (-2, 2, octave) * 12;

        if (note < 0 || note > 127)
            return 0;

        const int root = snapNote (note);

        if (root < 0)
            return 0;

        int made[8] {};
        int count = 0;

        if (! chordOn)
        {
            made[count++] = root;
        }
        else
        {
            const auto& def = midiChord (chord);

            for (int index = 0; index < def.count && count < 8; ++index)
            {
                if (def.diatonic)
                {
                    // Without Scale on, the chord follows the key's major scale.
                    MidiFxSettings inKey = *this;
                    inKey.scaleOn = true;

                    if (! scaleOn)
                        inKey.scale = 0;

                    const int start = inKey.inScale (root) ? root : inKey.snapNote (root);
                    made[count++] = inKey.stepInScale (start < 0 ? root : start, def.steps[index]);
                }
                else
                {
                    made[count++] = root + def.steps[index];
                }
            }

            // An inversion lifts the lowest notes an octave, one at a time.
            for (int turn = 0; turn < juce::jlimit (0, 3, inversion) && count > 1; ++turn)
            {
                int lowest = 0;

                for (int index = 1; index < count; ++index)
                    if (made[index] < made[lowest])
                        lowest = index;

                made[lowest] += 12;
            }

            if (voicing == 1 && count >= 3)
            {
                // Open: the second note from the bottom goes up an octave.
                int order[8];

                for (int index = 0; index < count; ++index)
                    order[index] = index;

                std::sort (order, order + count, [&made] (int a, int b) { return made[a] < made[b]; });
                made[order[1]] += 12;
            }
            else if (voicing == 2 && count >= 2)
            {
                int lowest = 0;

                for (int index = 1; index < count; ++index)
                    if (made[index] < made[lowest])
                        lowest = index;

                made[lowest] -= 12;
            }
        }

        int written = 0;

        for (int index = 0; index < count && written < maxOut; ++index)
        {
            const int value = made[index];

            if (value < 0 || value > 127)
                continue;

            bool seen = false;

            for (int prior = 0; prior < written; ++prior)
                seen = seen || out[prior] == value;

            if (! seen)
                out[written++] = value;
        }

        return written;
    }

    bool active() const { return scaleOn || chordOn || octave != 0; }

    juce::String pack() const
    {
        return juce::String (scaleOn ? 1 : 0) + "," + juce::String (key) + "," + juce::String (scale) + ","
             + juce::String (customMask) + "," + juce::String (snap) + "," + juce::String (chordOn ? 1 : 0) + ","
             + juce::String (chord) + "," + juce::String (inversion) + "," + juce::String (voicing) + ","
             + juce::String (octave);
    }

    void unpack (const juce::String& text)
    {
        const auto parts = juce::StringArray::fromTokens (text, ",", "");

        if (parts.size() < 10)
            return;

        scaleOn = parts[0].getIntValue() != 0;
        key = juce::jlimit (0, 11, parts[1].getIntValue());
        scale = juce::jlimit (0, midiScaleCount - 1, parts[2].getIntValue());
        customMask = parts[3].getIntValue() & 0xfff;
        snap = juce::jlimit (0, 3, parts[4].getIntValue());
        chordOn = parts[5].getIntValue() != 0;
        chord = juce::jlimit (0, midiChordCount - 1, parts[6].getIntValue());
        inversion = juce::jlimit (0, 3, parts[7].getIntValue());
        voicing = juce::jlimit (0, 2, parts[8].getIntValue());
        octave = juce::jlimit (-2, 2, parts[9].getIntValue());
    }
};

// Turns each played key into the notes to sound, and remembers them so the
// key's release lets go of exactly those notes, even if a setting changed while
// the key was down. Two keys sharing a chord note keep that note until both lift.
// Safe to call from the MIDI thread and the message thread.
class LiveNoteMap
{
public:
    static constexpr int maxNotes = 8;

    void setSettings (const MidiFxSettings& next)
    {
        juce::SpinLock::ScopedLockType guard (lock);
        settings = next;
    }

    MidiFxSettings getSettings() const
    {
        juce::SpinLock::ScopedLockType guard (lock);
        return settings;
    }

    // Writes the notes to start. Returns how many. A key pressed again before
    // it was let go first lets go of its old notes; those go in stopped.
    int press (int note, int* out, int* stopped = nullptr, int* stoppedCount = nullptr)
    {
        if (note < 0 || note > 127 || out == nullptr)
            return 0;

        juce::SpinLock::ScopedLockType guard (lock);
        int dropped[maxNotes] {};
        const int droppedCount = dropLocked (note, dropped);

        if (stopped != nullptr && stoppedCount != nullptr)
        {
            *stoppedCount = droppedCount;

            for (int index = 0; index < droppedCount; ++index)
                stopped[index] = dropped[index];
        }

        const int count = settings.expand (note, out, maxNotes);
        madeCount[note] = count;

        for (int index = 0; index < count; ++index)
        {
            made[note][index] = out[index];
            ++held[out[index]];
        }

        return count;
    }

    // Writes the notes to stop. Returns how many.
    int release (int note, int* out)
    {
        if (note < 0 || note > 127 || out == nullptr)
            return 0;

        juce::SpinLock::ScopedLockType guard (lock);
        return dropLocked (note, out);
    }

    void reset()
    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (int note = 0; note < 128; ++note)
        {
            madeCount[note] = 0;
            held[note] = 0;
        }
    }

private:
    int dropLocked (int note, int* out)
    {
        int written = 0;

        for (int index = 0; index < madeCount[note]; ++index)
        {
            const int value = made[note][index];

            if (held[value] > 0)
                --held[value];

            if (held[value] == 0 && written < maxNotes)
                out[written++] = value;
        }

        madeCount[note] = 0;
        return written;
    }

    mutable juce::SpinLock lock;
    MidiFxSettings settings;
    int made[128][maxNotes] {};
    int madeCount[128] {};
    int held[128] {};
};

// A control a MIDI knob, fader, or key can move. Map mode in the MIDI tool lights
// every one of these. Values are 0 to 1 across the control's range.
class MidiMappable
{
public:
    virtual ~MidiMappable() = default;
    virtual float midiValue() const = 0;
    virtual void midiBegin() = 0;
    virtual void midiMove (float normalised) = 0;
    virtual void midiEnd() = 0;
};
