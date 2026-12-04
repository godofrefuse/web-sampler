#pragma once

#include <JuceHeader.h>

// The colours people can change in Options > Colors. Each part of the app reads
// its colour here when it paints. The message thread sets and reads them.
namespace Accents
{
enum Slot
{
    notes = 0,  // Sequencer hits. Piano notes keep pianoNote().
    playhead,   // The line over the wave, and the MIDI map's chosen control.
    spectrum,   // The EQ's live analyzer and the Spectrum panel's peak.
    tuner,      // The Tuner, the Auto-Tune curve, and the first Harmonizer voice.
    pen,        // The pen tool's button and cursor in the piano roll and Seq.
    midiMap,    // The MIDI map's outline on controls that can be mapped.
    slotCount
};

// Purple, lighter than the first one (oldPurple), which read too dark on black.
inline constexpr juce::uint32 purple = 0xff9566d6;
inline constexpr juce::uint32 oldPurple = 0xff6a3d8f;
inline constexpr juce::uint32 orange = 0xffff783e;
inline constexpr juce::uint32 noteGrey = 0xff6e7681;
inline constexpr juce::uint32 penWhite = 0xffe7e9ea;
inline constexpr juce::uint32 mapBlue = 0xff4aa3ff;

inline const juce::uint32 defaults[slotCount] = { noteGrey, orange, orange, orange, penWhite, mapBlue };
inline const char* const names[slotCount] = { "Seq Hits", "Playhead", "EQ / Spectrum", "Tuner", "Pen", "MIDI Map" };
inline const char* const storeKeys[slotCount] = { "accentNotes", "accentPlayhead", "accentSpectrum", "accentTuner", "accentPen", "accentMidiMap" };

// The quick picks offered for every slot.
struct Choice
{
    const char* name;
    juce::uint32 argb;
};

inline const Choice choices[] = {
    { "Orange", orange },
    { "Purple", purple },
    { "Teal", 0xff2ec4b6 },
    { "Fuchsia", 0xffe400f5 },
};

inline juce::uint32 current[slotCount] = { noteGrey, orange, orange, orange, penWhite, mapBlue };

inline juce::Colour get (Slot slot)
{
    return juce::Colour (current[slot]);
}

// Notes on every piano, the piano roll and Note Grabber, and a pressed key there: the
// Sampler's grey. Accent colours do not reach them.
inline juce::Colour pianoNote()
{
    return juce::Colour (noteGrey);
}

// The analyzer's fill: the chosen colour at about the depth the EQ has always used.
inline juce::Colour spectrumFill()
{
    return get (spectrum).withMultipliedBrightness (0.45f);
}
} // namespace Accents
