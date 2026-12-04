#pragma once

#include <JuceHeader.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// A synth voice after the Roland SH-101: one oscillator with saw, pulse (with
// PWM), a sub-oscillator and noise in a mixer, a 24 dB resonant low-pass that
// saturates and self-oscillates, one ADSR, a shared LFO, and portamento. It is
// polyphonic, with Mono, Poly, and a unison stack, and a little analog drift.
// The owner holds its own lock: notes and rendering are called under it.
namespace Sh101
{
// Every control is stored 0 to 1 (or as a small choice index) and mapped here,
// so the panel and saved patches share one scale.
struct Settings
{
    // Modulator (the LFO, shared by every voice as on the 101).
    float lfoRate = 0.45f;
    int lfoWave = 0;        // 0 triangle, 1 square, 2 random, 3 noise
    // VCO.
    float vcoMod = 0.0f;    // LFO to pitch
    int range = 1;          // 0 16', 1 8', 2 4', 3 2'
    float pulseWidth = 0.0f;
    int pwmSource = 1;      // 0 LFO, 1 manual, 2 envelope
    // Source mixer.
    float pulseLevel = 0.0f;
    float sawLevel = 0.85f;
    float subLevel = 0.0f;
    int subMode = 0;        // 0 one octave down, 1 two octaves down, 2 two octaves down, narrow
    float noiseLevel = 0.0f;
    // VCF.
    float cutoff = 0.62f;
    float resonance = 0.15f;
    float envAmount = 0.35f;
    float lfoAmount = 0.0f; // LFO to cutoff
    float keyTrack = 0.5f;
    // VCA.
    int vcaMode = 0;        // 0 envelope, 1 gate
    // Envelope.
    float attack = 0.0f;
    float decay = 0.35f;
    float sustain = 0.6f;
    float release = 0.3f;
    int trigger = 0;        // 0 gate and trigger, 1 gate, 2 LFO
    // Performance.
    int portaMode = 0;      // 0 off, 1 on, 2 auto (only between held notes)
    float portaTime = 0.25f;
    int voiceMode = 1;      // 0 mono, 1 poly
    int voices = 8;         // notes at once in Poly, 1 to 16
    int unison = 1;         // voices stacked on each note, 1 to 8
    float detune = 0.2f;    // unison spread in pitch
    float spread = 0.5f;    // unison spread in stereo
    float drift = 0.25f;    // slow random pitch and filter wander
    // A second envelope for the filter; off follows the 101 (one envelope for both).
    bool filterEnv = false;
    float fAttack = 0.0f;
    float fDecay = 0.35f;
    float fSustain = 0.4f;
    float fRelease = 0.3f;
    float level = 0.8f;
    // Bender: how far the pitch wheel moves the pitch and the cutoff, and how
    // much LFO vibrato the mod wheel adds at full, as on the 101's lever.
    float bendVco = 0.17f;  // 0 to 12 semitones; 0.17 is about 2
    float bendVcf = 0.0f;
    float lfoMod = 0.35f;
};

inline double bendSemis (float x) { return 12.0 * juce::jlimit (0.0f, 1.0f, x); }

// The scales, for sound and for the panel's readouts.
inline double lfoHz (float x)        { return 0.1 * std::pow (300.0, (double) juce::jlimit (0.0f, 1.0f, x)); }
inline double cutoffHz (float x)     { return 20.0 * std::pow (900.0, (double) juce::jlimit (0.0f, 1.0f, x)); }
inline double attackSeconds (float x){ return 0.0015 * std::pow (2700.0, (double) juce::jlimit (0.0f, 1.0f, x)); }
inline double decaySeconds (float x) { return 0.002 * std::pow (5000.0, (double) juce::jlimit (0.0f, 1.0f, x)); }
inline double portaSeconds (float x) { const double c = juce::jlimit (0.0f, 1.0f, x); return 2.0 * c * c; }
inline double vcoModSemis (float x)  { const double c = juce::jlimit (0.0f, 1.0f, x); return 12.0 * c * c; }

inline juce::String secondsText (double seconds)
{
    if (seconds >= 1.0)
        return juce::String (seconds, 2) + " s";

    return juce::String (juce::roundToInt (seconds * 1000.0)) + " ms";
}

// Every setting, for saving, loading, clamping, and undo. One list keeps them in step.
#define SH101_FLOATS(X) X(lfoRate) X(vcoMod) X(pulseWidth) X(pulseLevel) X(sawLevel) X(subLevel)     X(noiseLevel) X(cutoff) X(resonance) X(envAmount) X(lfoAmount) X(keyTrack) X(attack) X(decay)     X(sustain) X(release) X(portaTime) X(detune) X(spread) X(drift) X(fAttack) X(fDecay) X(fSustain)     X(fRelease) X(level) X(bendVco) X(bendVcf) X(lfoMod)
#define SH101_CHOICES(X) X(lfoWave, 0, 3) X(range, 0, 3) X(pwmSource, 0, 2) X(subMode, 0, 2) X(vcaMode, 0, 1)     X(trigger, 0, 2) X(portaMode, 0, 2) X(voiceMode, 0, 1) X(voices, 1, 16) X(unison, 1, 8)

inline Settings sanitize (Settings s)
{
   #define SH101_CLAMP_FLOAT(name) s.name = juce::jlimit (0.0f, 1.0f, s.name);
   #define SH101_CLAMP_CHOICE(name, low, high) s.name = juce::jlimit (low, high, s.name);
    SH101_FLOATS (SH101_CLAMP_FLOAT)
    SH101_CHOICES (SH101_CLAMP_CHOICE)
   #undef SH101_CLAMP_FLOAT
   #undef SH101_CLAMP_CHOICE
    return s;
}

inline juce::var toVar (const Settings& s)
{
    auto* object = new juce::DynamicObject();
   #define SH101_SAVE_FLOAT(name) object->setProperty (#name, s.name);
   #define SH101_SAVE_CHOICE(name, low, high) object->setProperty (#name, s.name);
    SH101_FLOATS (SH101_SAVE_FLOAT)
    SH101_CHOICES (SH101_SAVE_CHOICE)
   #undef SH101_SAVE_FLOAT
   #undef SH101_SAVE_CHOICE
    object->setProperty ("filterEnv", s.filterEnv);
    return juce::var (object);
}

// A setting missing from the file keeps the fallback's value.
inline Settings fromVar (const juce::var& value, const Settings& fallback)
{
    Settings s = fallback;
    const auto* object = value.getDynamicObject();

    if (object == nullptr)
        return s;

   #define SH101_LOAD_FLOAT(name) if (object->hasProperty (#name)) s.name = (float) (double) object->getProperty (#name);
   #define SH101_LOAD_CHOICE(name, low, high) if (object->hasProperty (#name)) s.name = (int) object->getProperty (#name);
    SH101_FLOATS (SH101_LOAD_FLOAT)
    SH101_CHOICES (SH101_LOAD_CHOICE)
   #undef SH101_LOAD_FLOAT
   #undef SH101_LOAD_CHOICE

    if (object->hasProperty ("filterEnv"))
        s.filterEnv = (bool) object->getProperty ("filterEnv");

    return sanitize (s);
}

inline bool same (const Settings& a, const Settings& b)
{
    bool equal = a.filterEnv == b.filterEnv;
   #define SH101_SAME_FLOAT(name) equal = equal && std::abs (a.name - b.name) < 0.0005f;
   #define SH101_SAME_CHOICE(name, low, high) equal = equal && a.name == b.name;
    SH101_FLOATS (SH101_SAME_FLOAT)
    SH101_CHOICES (SH101_SAME_CHOICE)
   #undef SH101_SAME_FLOAT
   #undef SH101_SAME_CHOICE
    return equal;
}

// Factory sounds. Init first. Then the 40 "Sample Sounds" from the original 1982
// owner's manual, read from its printed panel charts: each value is where that slider
// sits on the 101's 0 to 10 scale. The manual says the charts are approximate and a
// blank slider does not matter to the sound, so blanks keep a neutral value here. Two
// basses follow Roland's own written recipes. The last three use this synth's extras
// (Poly, unison, drift) and are not from the 101.
inline const char* const presetNames[] = { "Init", "Flute", "Clarinet", "Oboe", "Trumpet", "Horn", "Tuba",
                                           "Violin", "Electric Bass", "Harpsichord", "E.Piano I", "E.Piano II",
                                           "Accordion", "Xylophone", "Vibraphone", "Glockenspiel", "Claves",
                                           "Synthe Drum", "Fuzz Guitar", "Funky", "Jazz Organ I", "Jazz Organ II",
                                           "Effect Sound I", "Effect Sound II", "Funny Cat", "Pulsar", "Gong",
                                           "Funky Bass", "Synthe Voice", "Whistle", "Barking", "Chirping", "Wind",
                                           "Surf", "Steam Locomotive", "Machine Gun", "Space Sound I",
                                           "Space Sound II", "Boat", "Thunder", "Random Notes", "Acid Bass",
                                           "Saw + Sub Bass", "Poly Pad", "Super Saw", "Sweep" };
inline constexpr int presetCount = 46;

// The patch folders every library starts with. The built-in sounds sit in them too.
inline const char* const folderNames[] = { "Leads", "Bass", "Keys", "Brass", "Pads", "Plucks", "Drums", "FX" };
inline constexpr int folderCount = 8;
// Which folder each built-in sound belongs in; -1 is Init, which sits on its own at the top.
inline const int presetFolder[presetCount] = { -1, 0, 0, 0, 3, 3, 3, 0, 1, 5, 2, 2, 2, 5, 5, 5, 6, 6, 0, 5, 2, 2, 7, 7, 7, 7, 6, 1, 0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 1, 1, 4, 4, 4 };

// One chart from the manual, on the panel's 0 to 10 scale.
struct PanelChart
{
    float rate; int wave; float mod; int range; float pw; int pwm;
    float pulse, saw, sub; int subMode; float noise;
    float freq, res, env, lfo, kybd; int vca; int trigger;
    float attack, decay, sustain, release; int porta; float portaTime;
};

inline const PanelChart manualCharts[] = {
    { 4.40f, 0, 0.00f, 1, 0.00f, 1, 0.00f, 9.50f, 0.00f, 0, 0.00f, 1.00f, 0.00f, 4.30f, 2.60f, 8.00f, 0, 1, 1.20f, 3.00f, 9.20f, 1.20f, 0, 0.00f }, // Flute
    { 4.50f, 0, 1.00f, 1, 0.00f, 1, 9.60f, 0.00f, 0.00f, 0, 0.00f, 3.50f, 0.00f, 3.50f, 0.00f, 7.30f, 0, 1, 1.40f, 3.00f, 9.60f, 0.70f, 0, 0.00f }, // Clarinet
    { 5.00f, 0, 0.70f, 1, 8.20f, 1, 10.00f, 0.00f, 0.00f, 0, 0.00f, 5.60f, 5.30f, 0.00f, 0.00f, 3.40f, 0, 1, 1.00f, 3.00f, 9.40f, 1.40f, 0, 0.00f }, // Oboe
    { 4.00f, 0, 0.00f, 1, 0.00f, 1, 0.00f, 9.60f, 0.00f, 0, 0.00f, 3.50f, 1.70f, 5.40f, 0.00f, 7.30f, 1, 1, 1.50f, 2.40f, 3.40f, 1.30f, 0, 0.00f }, // Trumpet
    { 4.00f, 0, 0.00f, 0, 0.00f, 1, 0.00f, 8.90f, 0.00f, 0, 0.00f, 2.40f, 0.00f, 5.70f, 0.00f, 5.70f, 1, 1, 3.00f, 3.80f, 5.70f, 1.90f, 0, 0.00f }, // Horn
    { 4.00f, 0, 0.00f, 0, 0.00f, 1, 0.00f, 5.00f, 8.00f, 0, 0.00f, 4.00f, 0.00f, 6.50f, 0.00f, 4.20f, 0, 1, 1.30f, 1.30f, 4.70f, 1.30f, 0, 0.00f }, // Tuba
    { 4.30f, 0, 1.10f, 1, 4.50f, 0, 0.20f, 9.00f, 0.00f, 0, 0.00f, 7.70f, 0.00f, 0.00f, 0.00f, 7.30f, 0, 1, 4.30f, 3.00f, 10.00f, 2.40f, 2, 3.00f }, // Violin
    { 5.00f, 0, 0.00f, 0, 4.70f, 1, 10.00f, 8.70f, 0.30f, 0, 0.00f, 3.70f, 2.20f, 6.00f, 0.80f, 5.00f, 0, 1, 0.30f, 5.50f, 3.70f, 4.70f, 0, 0.00f }, // Electric Bass
    { 5.00f, 0, 0.00f, 1, 6.70f, 1, 9.50f, 0.00f, 0.00f, 0, 0.00f, 5.50f, 0.00f, 9.30f, 0.00f, 9.50f, 0, 0, 0.00f, 2.40f, 0.70f, 2.40f, 0, 0.00f }, // Harpsichord
    { 5.00f, 0, 0.00f, 1, 4.50f, 1, 9.50f, 4.50f, 0.00f, 0, 0.00f, 3.70f, 0.00f, 4.70f, 0.00f, 0.00f, 0, 0, 0.00f, 3.70f, 2.80f, 2.40f, 0, 0.00f }, // E.Piano I
    { 3.80f, 0, 0.00f, 3, 5.50f, 1, 7.90f, 0.00f, 7.90f, 1, 0.00f, 3.80f, 0.00f, 4.80f, 3.80f, 4.80f, 0, 0, 0.00f, 3.80f, 3.80f, 2.90f, 0, 0.00f }, // E.Piano II
    { 4.30f, 0, 0.00f, 2, 5.40f, 1, 9.70f, 0.00f, 9.70f, 1, 0.00f, 6.30f, 0.00f, 0.00f, 0.00f, 8.30f, 0, 1, 1.60f, 3.00f, 9.20f, 0.00f, 0, 0.00f }, // Accordion
    { 6.40f, 0, 0.00f, 2, 1.10f, 1, 9.30f, 0.00f, 0.00f, 0, 0.00f, 5.20f, 5.20f, 6.20f, 0.00f, 5.20f, 0, 1, 0.00f, 3.80f, 0.00f, 3.10f, 0, 0.00f }, // Xylophone
    { 3.20f, 0, 0.00f, 3, 0.00f, 1, 8.00f, 0.00f, 8.00f, 2, 0.00f, 1.70f, 0.00f, 5.80f, 3.40f, 6.30f, 0, 1, 0.00f, 2.40f, 2.40f, 5.80f, 0, 0.00f }, // Vibraphone
    { 5.00f, 0, 0.00f, 3, 0.00f, 1, 9.00f, 0.00f, 0.00f, 0, 0.00f, 5.40f, 1.00f, 8.00f, 0.00f, 6.70f, 0, 0, 0.00f, 2.90f, 2.90f, 4.80f, 0, 0.00f }, // Glockenspiel
    { 5.00f, 0, 0.00f, 1, 0.00f, 1, 0.70f, 0.70f, 0.70f, 0, 0.90f, 5.40f, 9.20f, 0.90f, 0.90f, 9.20f, 0, 0, 0.70f, 2.60f, 0.70f, 2.60f, 0, 0.00f }, // Claves
    { 5.00f, 0, 0.00f, 1, 0.00f, 1, 0.00f, 0.00f, 0.00f, 0, 0.20f, 0.50f, 9.00f, 6.00f, 0.00f, 9.00f, 0, 0, 0.00f, 3.80f, 0.00f, 3.50f, 0, 0.00f }, // Synthe Drum
    { 5.00f, 0, 0.00f, 1, 7.60f, 2, 8.70f, 5.90f, 0.00f, 0, 0.00f, 3.90f, 0.00f, 8.70f, 0.00f, 3.50f, 0, 1, 0.00f, 3.20f, 0.30f, 0.00f, 0, 0.00f }, // Fuzz Guitar
    { 5.00f, 0, 0.00f, 1, 7.30f, 1, 9.30f, 2.30f, 0.00f, 0, 0.00f, 3.20f, 4.20f, 5.90f, 0.00f, 9.00f, 0, 0, 0.00f, 1.00f, 0.00f, 0.70f, 0, 0.00f }, // Funky
    { 5.00f, 0, 0.00f, 1, 4.80f, 1, 10.00f, 0.00f, 9.60f, 1, 0.00f, 6.00f, 4.80f, 5.20f, 0.00f, 9.00f, 1, 1, 0.00f, 0.00f, 0.00f, 0.00f, 0, 0.00f }, // Jazz Organ I
    { 5.00f, 0, 0.00f, 1, 4.30f, 1, 9.20f, 0.00f, 9.20f, 1, 0.00f, 4.30f, 9.70f, 4.30f, 0.00f, 9.20f, 1, 0, 0.00f, 0.00f, 0.00f, 0.00f, 0, 0.00f }, // Jazz Organ II
    { 5.00f, 0, 0.00f, 0, 7.60f, 2, 9.50f, 0.00f, 9.00f, 1, 0.00f, 4.00f, 8.30f, 6.00f, 0.00f, 8.60f, 1, 0, 0.00f, 4.80f, 0.00f, 4.00f, 0, 0.00f }, // Effect Sound I
    { 5.00f, 3, 4.80f, 1, 5.20f, 2, 10.00f, 0.00f, 0.00f, 0, 0.00f, 5.20f, 2.90f, 6.70f, 0.00f, 6.70f, 1, 0, 0.00f, 4.30f, 0.00f, 3.30f, 0, 0.00f }, // Effect Sound II
    { 5.00f, 0, 0.00f, 1, 0.00f, 1, 0.00f, 9.50f, 0.00f, 0, 0.00f, 1.40f, 5.00f, 5.70f, 0.00f, 9.00f, 0, 0, 2.00f, 3.00f, 10.00f, 2.00f, 1, 3.00f }, // Funny Cat
    { 4.60f, 2, 0.00f, 1, 7.40f, 0, 9.30f, 0.00f, 0.00f, 0, 0.00f, 3.80f, 4.80f, 5.70f, 5.70f, 9.50f, 0, 1, 0.00f, 4.80f, 0.00f, 2.70f, 0, 0.00f }, // Pulsar
    { 5.00f, 0, 0.00f, 1, 0.00f, 1, 10.00f, 0.00f, 4.80f, 1, 0.00f, 4.80f, 9.50f, 0.00f, 0.00f, 10.00f, 0, 0, 0.00f, 7.60f, 0.00f, 6.70f, 0, 0.00f }, // Gong
    { 5.00f, 0, 0.00f, 0, 4.30f, 2, 7.40f, 0.00f, 9.30f, 1, 0.00f, 3.60f, 0.00f, 5.40f, 0.00f, 4.50f, 0, 0, 0.00f, 3.50f, 2.40f, 2.40f, 0, 0.00f }, // Funky Bass
    { 5.10f, 0, 1.10f, 1, 7.00f, 1, 9.70f, 0.00f, 0.00f, 0, 0.00f, 5.40f, 5.40f, 0.00f, 2.10f, 4.80f, 0, 1, 3.00f, 3.00f, 9.50f, 2.10f, 1, 2.00f }, // Synthe Voice
    { 3.80f, 0, 0.00f, 1, 0.00f, 1, 0.00f, 0.00f, 0.00f, 0, 2.40f, 5.20f, 8.60f, 1.10f, 1.10f, 9.50f, 0, 1, 2.40f, 3.00f, 9.50f, 2.40f, 0, 0.00f }, // Whistle
    { 5.00f, 0, 0.00f, 1, 0.00f, 1, 0.00f, 0.00f, 0.00f, 0, 0.30f, 1.80f, 8.30f, 4.50f, 0.00f, 9.40f, 0, 1, 1.30f, 3.00f, 0.70f, 0.70f, 0, 0.00f }, // Barking
    { 5.50f, 0, 0.00f, 1, 0.00f, 1, 0.00f, 0.00f, 0.00f, 0, 0.20f, 6.00f, 9.30f, 4.00f, 3.00f, 9.00f, 0, 2, 4.00f, 4.00f, 2.30f, 3.20f, 0, 0.00f }, // Chirping
    { 1.00f, 0, 0.00f, 1, 0.00f, 1, 0.00f, 0.00f, 0.00f, 0, 9.00f, 3.30f, 5.70f, 1.00f, 5.70f, 9.20f, 1, 1, 0.00f, 3.00f, 10.00f, 3.00f, 0, 0.00f }, // Wind
    { 0.50f, 0, 0.00f, 1, 0.00f, 1, 0.00f, 0.00f, 0.00f, 0, 9.20f, 3.00f, 0.00f, 3.00f, 5.00f, 9.20f, 1, 1, 6.00f, 5.00f, 5.00f, 5.00f, 0, 0.00f }, // Surf
    { 4.50f, 0, 0.00f, 1, 0.00f, 1, 0.00f, 0.00f, 0.00f, 0, 10.00f, 0.00f, 0.00f, 9.50f, 0.00f, 9.30f, 1, 2, 2.00f, 2.00f, 0.00f, 2.60f, 0, 0.00f }, // Steam Locomotive
    { 6.70f, 0, 0.00f, 1, 0.00f, 1, 0.00f, 0.00f, 0.00f, 0, 9.20f, 0.00f, 9.20f, 9.20f, 4.30f, 9.20f, 0, 2, 0.00f, 2.00f, 0.00f, 2.40f, 0, 0.00f }, // Machine Gun
    { 4.80f, 1, 0.00f, 1, 0.00f, 1, 0.00f, 0.00f, 0.00f, 0, 0.20f, 0.00f, 9.20f, 9.20f, 4.00f, 9.20f, 0, 1, 0.00f, 9.20f, 0.00f, 9.20f, 0, 0.00f }, // Space Sound I
    { 5.40f, 2, 9.00f, 1, 0.00f, 1, 0.70f, 0.70f, 0.70f, 0, 0.70f, 6.30f, 0.00f, 0.00f, 9.30f, 0.00f, 1, 1, 0.00f, 3.00f, 10.00f, 3.00f, 0, 0.00f }, // Space Sound II
    { 5.70f, 0, 0.00f, 0, 0.00f, 1, 0.00f, 0.00f, 8.00f, 2, 5.20f, 3.80f, 5.20f, 0.50f, 5.20f, 8.60f, 0, 1, 8.00f, 3.00f, 8.60f, 8.00f, 0, 0.00f }, // Boat
    { 5.00f, 3, 0.00f, 1, 0.00f, 1, 0.00f, 0.00f, 0.00f, 0, 7.60f, 0.00f, 7.60f, 7.60f, 7.60f, 7.60f, 0, 0, 0.00f, 8.00f, 0.00f, 8.00f, 0, 0.00f }, // Thunder
    { 4.00f, 2, 9.50f, 1, 6.90f, 1, 8.00f, 1.60f, 1.60f, 0, 1.00f, 5.40f, 7.00f, 2.00f, 6.90f, 8.30f, 1, 1, 0.00f, 3.00f, 10.00f, 3.00f, 0, 0.00f }, // Random Notes
};

inline Settings preset (int index)
{
    Settings s;

    // The original's voice: mono, no unison, one envelope, a touch of drift.
    const auto mono = [&s]
    {
        s.voiceMode = 0; s.voices = 1; s.unison = 1; s.detune = 0.0f; s.spread = 0.0f; s.drift = 0.08f;
        s.filterEnv = false;
    };

    constexpr int chartCount = (int) (sizeof (manualCharts) / sizeof (manualCharts[0]));

    if (index >= 1 && index <= chartCount)
    {
        const auto& c = manualCharts[index - 1];
        mono();
        s.lfoRate = c.rate / 10.0f; s.lfoWave = c.wave; s.vcoMod = c.mod / 10.0f; s.range = c.range;
        s.pulseWidth = c.pw / 10.0f; s.pwmSource = c.pwm;
        s.pulseLevel = c.pulse / 10.0f; s.sawLevel = c.saw / 10.0f; s.subLevel = c.sub / 10.0f;
        s.subMode = c.subMode; s.noiseLevel = c.noise / 10.0f;
        s.cutoff = c.freq / 10.0f; s.resonance = c.res / 10.0f; s.envAmount = c.env / 10.0f;
        s.lfoAmount = c.lfo / 10.0f; s.keyTrack = c.kybd / 10.0f;
        s.vcaMode = c.vca; s.trigger = c.trigger;
        s.attack = c.attack / 10.0f; s.decay = c.decay / 10.0f; s.sustain = c.sustain / 10.0f; s.release = c.release / 10.0f;
        s.portaMode = c.porta; s.portaTime = c.portaTime / 10.0f;
        return sanitize (s);
    }

    switch (index - chartCount)
    {
        case 1: // Acid Bass: Roland's own recipe - saw at full, Freq at 11 o'clock, Res at 2,
                // Env at 4, Sustain at 0 and Decay a third of the way up; glide on legato.
            mono();
            s.sawLevel = 1.0f; s.pulseLevel = 0.0f; s.subLevel = 0.0f; s.noiseLevel = 0.0f;
            s.cutoff = 0.4f; s.resonance = 0.7f; s.envAmount = 0.9f; s.keyTrack = 0.3f;
            s.attack = 0.0f; s.decay = 0.33f; s.sustain = 0.0f; s.release = 0.2f;
            s.portaMode = 2; s.portaTime = 0.15f; break;
        case 2: // Saw + Sub Bass: Roland's guide - saw at full, the sub an octave down at half.
            mono();
            s.sawLevel = 1.0f; s.pulseLevel = 0.0f; s.subLevel = 0.5f; s.subMode = 0; s.noiseLevel = 0.0f;
            s.range = 0; break;
        case 3: // Poly Pad: a slow, wide, drifting chord pad.
            s.sawLevel = 0.75f; s.pulseLevel = 0.4f; s.pulseWidth = 0.35f; s.pwmSource = 0; s.lfoRate = 0.25f;
            s.cutoff = 0.46f; s.resonance = 0.15f; s.envAmount = 0.25f;
            s.attack = 0.55f; s.decay = 0.6f; s.sustain = 0.7f; s.release = 0.62f;
            s.voices = 8; s.unison = 2; s.detune = 0.25f; s.spread = 0.75f; s.drift = 0.4f; break;
        case 4: // Super Saw: a wide stack of detuned saws.
            s.sawLevel = 1.0f; s.cutoff = 0.7f; s.envAmount = 0.2f; s.attack = 0.05f; s.release = 0.4f;
            s.voices = 6; s.unison = 6; s.detune = 0.35f; s.spread = 0.9f; break;
        case 5: // Sweep: the LFO opens and closes a resonant filter.
            s.sawLevel = 0.8f; s.subLevel = 0.4f; s.cutoff = 0.3f; s.resonance = 0.65f; s.lfoAmount = 0.45f;
            s.lfoRate = 0.3f; s.envAmount = 0.15f; s.voices = 4; s.unison = 3; s.detune = 0.3f; break;
        default: break;
    }

    return s;
}

inline const char* const rangeNames[] = { "16'", "8'", "4'", "2'" };
inline const char* const lfoWaveNames[] = { "Triangle", "Square", "Random", "Noise" };
inline const char* const pwmSourceNames[] = { "LFO", "Man", "Env" };
inline const char* const subModeNames[] = { "-1 oct", "-2 oct", "-2 narrow" };
inline const char* const triggerNames[] = { "Gate+Trig", "Gate", "LFO" };
inline const char* const portaNames[] = { "Off", "On", "Auto" };

class Engine
{
public:
    static constexpr int maxVoices = 16;

    Engine()
    {
        juce::Random seed;

        for (int index = 0; index < maxVoices; ++index)
        {
            auto& voice = voices[(size_t) index];
            voice.noise = (juce::uint32) seed.nextInt() | 1u;
            voice.driftSeed = (juce::uint32) seed.nextInt() | 1u;
            // Each voice is trimmed a little differently, as analog voices are: a few cents
            // of tuning and a few percent of cutoff. Drift scales how much is heard.
            voice.trimCents = (seed.nextFloat() * 2.0f - 1.0f) * 4.0f;
            voice.trimCutoff = (seed.nextFloat() * 2.0f - 1.0f) * 0.06f;
        }
    }

    // tag lets the owner send notes from different places (the keys, the roll)
    // to different outputs.
    void noteOn (int note, float velocity, int tag, const Settings& settings)
    {
        lastVelocity = juce::jlimit (0.0f, 1.0f, velocity);

        if (settings.voiceMode == 0)
        {
            monoOn (note, tag, settings);
            return;
        }

        const int stack = juce::jlimit (1, 8, settings.unison);
        const int notesAllowed = juce::jlimit (1, juce::jmax (1, maxVoices / stack), settings.voices);

        // Over the note limit, the oldest note is let go.
        if (countNotes() >= notesAllowed)
            releaseOldestNote();

        const double from = glideFrom (settings, false);

        for (int copy = 0; copy < stack; ++copy)
        {
            auto& voice = voices[(size_t) pickVoice()];
            startVoice (voice, note, tag, copy, stack, from, true, settings);
        }

        lastNote = note;
    }

    void noteOff (int note, int tag, const Settings& settings)
    {
        if (settings.voiceMode == 0)
        {
            monoOff (note, tag, settings);
            return;
        }

        for (auto& voice : voices)
            if (voice.active && voice.held && voice.note == note && voice.tag == tag)
                voice.held = false;
    }

    // A key let go from wherever it came: the keys, the arp, or the roll.
    void noteOffAny (int note, const Settings& settings)
    {
        if (settings.voiceMode == 0)
        {
            monoOff (note, 0, settings);
            return;
        }

        for (auto& voice : voices)
            if (voice.active && voice.held && voice.note == note)
                voice.held = false;
    }

    // Lets go of every note from one place (0 the keys and arp, 1 the roll).
    void releaseTag (int tag)
    {
        held.clear();

        for (auto& voice : voices)
            if (voice.tag == tag)
                voice.held = false;
    }

    void allOff()
    {
        held.clear();

        for (auto& voice : voices)
            voice.held = false;
    }

    void hardReset()
    {
        held.clear();

        for (auto& voice : voices)
            voice.active = false;
    }

    bool anyActive() const
    {
        for (const auto& voice : voices)
            if (voice.active)
                return true;

        return false;
    }

    // The pitch wheel, -1 to 1, and the mod wheel, 0 to 1. They move the keys' notes
    // (tag 0), not the roll's. The owner sets them before each render.
    float bend = 0.0f;
    float modWheel = 0.0f;

    // Adds into outputs[tag][channel]; an output pointer may be null to skip that tag.
    void render (float* const* keysOut, float* const* rollOut, int numSamples, double rate, const Settings& settings)
    {
        if (numSamples <= 0 || rate < 1000.0)
            return;

        sampleRate = rate;
        constexpr int block = 16;

        for (int done = 0; done < numSamples; done += block)
        {
            const int count = juce::jmin (block, numSamples - done);
            const float lfo = advanceLfo (count, settings);

            for (auto& voice : voices)
            {
                if (! voice.active)
                    continue;

                float* const* out = voice.tag == 1 ? rollOut : keysOut;

                if (out == nullptr || out[0] == nullptr)
                    continue;

                renderVoice (voice, out[0] + done, out[1] != nullptr ? out[1] + done : nullptr, count, lfo, settings);
            }
        }
    }

private:
    struct Envelope
    {
        float value = 0.0f;
        int stage = 0; // 0 idle, 1 attack, 2 decay/sustain, 3 release

        void trigger() { stage = 1; }
        void release() { if (stage != 0) stage = 3; }

        float step (double rate, float a, float d, float s, float r, int count)
        {
            const auto coef = [rate, count] (double seconds)
            {
                return (float) (1.0 - std::exp (-1.6 * count / (juce::jmax (0.0005, seconds) * rate)));
            };

            if (stage == 1)
            {
                // An analog attack aims past the top and stops there, so it rises fast and evenly.
                value += (1.3f - value) * coef (attackSeconds (a));

                if (value >= 1.0f)
                {
                    value = 1.0f;
                    stage = 2;
                }
            }
            else if (stage == 2)
                value += (s - value) * coef (decaySeconds (d));
            else if (stage == 3)
            {
                value += (0.0f - value) * coef (decaySeconds (r));

                if (value < 0.0005f)
                {
                    value = 0.0f;
                    stage = 0;
                }
            }

            return value;
        }
    };

    struct Voice
    {
        bool active = false;
        bool held = false;
        int note = -1;
        int tag = 0;
        int age = 0;
        float velocity = 1.0f;
        double pitch = 60.0;      // semitones, gliding to target
        double target = 60.0;
        double detuneSemis = 0.0;
        float pan = 0.0f;
        double phase = 0.0;
        int subCount = 0;
        float subState = 1.0f;
        Envelope amp;
        Envelope filter;
        float gate = 0.0f;
        std::array<float, 4> stage {};
        juce::uint32 noise = 1;
        juce::uint32 driftSeed = 1;
        float pitchDrift = 0.0f;
        float filterDrift = 0.0f;
        float driftAim = 0.0f;
        float filterAim = 0.0f;
        int driftCountdown = 0;
        // Analog character: the voice's own tuning and cutoff trim, the mixer's coupling
        // capacitor, and the input held between oversampled filter steps.
        float trimCents = 0.0f;
        float trimCutoff = 0.0f;
        float couplingIn = 0.0f;
        float couplingOut = 0.0f;
        float lastMixed = 0.0f;
    };

    // tanh, close enough for saturation and much cheaper; it flattens at plus or minus 1.
    static float softTanh (float x)
    {
        x = juce::jlimit (-3.0f, 3.0f, x);
        const float x2 = x * x;
        return x * (27.0f + x2) / (27.0f + 9.0f * x2);
    }

    float random01 (juce::uint32& state)
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return (float) (state & 0xffffff) / 16777215.0f;
    }

    float advanceLfo (int count, const Settings& settings)
    {
        const double step = lfoHz (settings.lfoRate) * count / sampleRate;
        lfoPhase += step;
        lfoWrapped = false;

        if (lfoPhase >= 1.0)
        {
            lfoPhase -= std::floor (lfoPhase);
            lfoWrapped = true;
            lfoHeld = random01 (lfoSeed) * 2.0f - 1.0f;
        }

        float value = 0.0f;

        switch (settings.lfoWave)
        {
            case 1: value = lfoPhase < 0.5 ? 1.0f : -1.0f; break;
            case 2: value = lfoHeld; break;
            case 3:
                // Noise: a new random value many times a cycle, lightly smoothed.
                lfoNoise += (random01 (lfoSeed) * 2.0f - 1.0f - lfoNoise) * 0.5f;
                value = lfoNoise;
                break;
            default: value = (float) (lfoPhase < 0.5 ? lfoPhase * 4.0 - 1.0 : 3.0 - lfoPhase * 4.0); break;
        }

        // The LFO trigger mode restarts every held note's envelope on each cycle.
        if (lfoWrapped && settings.trigger == 2)
            for (auto& voice : voices)
                if (voice.active && voice.held)
                {
                    voice.amp.trigger();
                    voice.filter.trigger();
                }

        return value;
    }

    int countNotes() const
    {
        int notes = 0;
        std::array<bool, 128> seen {};

        for (const auto& voice : voices)
            if (voice.active && voice.held && voice.note >= 0 && voice.note < 128 && ! seen[(size_t) voice.note])
            {
                seen[(size_t) voice.note] = true;
                ++notes;
            }

        return notes;
    }

    void releaseOldestNote()
    {
        int oldestNote = -1;
        int oldestAge = -1;

        for (const auto& voice : voices)
            if (voice.active && voice.held && voice.age > oldestAge)
            {
                oldestAge = voice.age;
                oldestNote = voice.note;
            }

        for (auto& voice : voices)
            if (voice.note == oldestNote)
                voice.held = false;
    }

    // A free voice, else the quietest releasing one, else the oldest.
    int pickVoice()
    {
        for (auto& voice : voices)
            ++voice.age;

        int best = 0;
        float bestScore = 1.0e9f;

        for (int index = 0; index < maxVoices; ++index)
        {
            const auto& voice = voices[(size_t) index];

            if (! voice.active)
                return index;

            const float score = (voice.held ? 10.0f : voice.amp.value) - (float) voice.age * 0.001f;

            if (score < bestScore)
            {
                bestScore = score;
                best = index;
            }
        }

        return best;
    }

    double glideFrom (const Settings& settings, bool legato) const
    {
        if (settings.portaMode == 0 || lastNote < 0 || (settings.portaMode == 2 && ! legato))
            return -1.0;

        return (double) lastNote;
    }

    void startVoice (Voice& voice, int note, int tag, int copy, int stack, double from, bool retrigger, const Settings& settings)
    {
        const bool wasActive = voice.active;
        voice.active = true;
        voice.held = true;
        voice.note = note;
        voice.tag = tag;
        voice.age = 0;
        voice.velocity = lastVelocity;
        voice.target = (double) note;
        voice.pitch = from >= 0.0 ? from : (double) note;
        const double centre = (stack - 1) * 0.5;
        const double offset = stack > 1 ? ((double) copy - centre) / juce::jmax (1.0, centre) : 0.0;
        voice.detuneSemis = offset * settings.detune * 0.5;      // up to half a semitone at the edges
        voice.pan = (float) (offset * settings.spread);

        if (! wasActive)
        {
            voice.phase = random01 (voice.noise);
            voice.stage.fill (0.0f);
            voice.amp.value = 0.0f;
            voice.filter.value = 0.0f;
            voice.subCount = 0;
            voice.subState = 1.0f;
        }

        if (retrigger || ! wasActive)
        {
            voice.amp.trigger();
            voice.filter.trigger();
        }
    }

    void monoOn (int note, int tag, const Settings& settings)
    {
        held.erase (std::remove (held.begin(), held.end(), note), held.end());
        held.push_back (note);
        const bool legato = held.size() > 1 && anyHeld();
        playMono (note, tag, legato, settings);
    }

    void monoOff (int note, int tag, const Settings& settings)
    {
        held.erase (std::remove (held.begin(), held.end(), note), held.end());

        if (! held.empty())
        {
            playMono (held.back(), tag, true, settings);
            return;
        }

        for (auto& voice : voices)
            voice.held = false;
    }

    bool anyHeld() const
    {
        for (const auto& voice : voices)
            if (voice.active && voice.held)
                return true;

        return false;
    }

    // The mono voice is a stack of `unison` voices that all follow the last key.
    void playMono (int note, int tag, bool legato, const Settings& settings)
    {
        const int stack = juce::jlimit (1, 8, settings.unison);
        const double from = glideFrom (settings, legato);
        // Gate and trigger restarts the envelope on every key; gate alone only when no key was held.
        const bool retrigger = ! legato || settings.trigger == 0;

        for (int copy = 0; copy < maxVoices; ++copy)
        {
            auto& voice = voices[(size_t) copy];

            if (copy >= stack)
            {
                voice.held = false;
                continue;
            }

            const double start = legato && voice.active ? (from >= 0.0 ? voice.pitch : -1.0) : from;
            startVoice (voice, note, tag, copy, stack, start, retrigger, settings);
        }

        lastNote = note;
    }

    void renderVoice (Voice& voice, float* left, float* right, int count, float lfo, const Settings& settings)
    {
        const double rate = sampleRate;

        // Drift: a slow wander toward a new random aim every half second or so.
        if (--voice.driftCountdown <= 0)
        {
            voice.driftCountdown = (int) (rate * 0.4 / 16.0) + (int) (random01 (voice.driftSeed) * 400.0f);
            voice.driftAim = (random01 (voice.driftSeed) * 2.0f - 1.0f);
            voice.filterAim = (random01 (voice.driftSeed) * 2.0f - 1.0f);
        }

        voice.pitchDrift += (voice.driftAim - voice.pitchDrift) * 0.002f;
        voice.filterDrift += (voice.filterAim - voice.filterDrift) * 0.002f;

        // Portamento glides the pitch toward the key.
        if (std::abs (voice.target - voice.pitch) > 1.0e-4)
        {
            const double seconds = portaSeconds (settings.portaTime);
            const double coef = seconds <= 0.0005 ? 1.0 : 1.0 - std::exp (-count / (seconds * rate * 0.35));
            voice.pitch += (voice.target - voice.pitch) * coef;
        }

        if (! voice.held)
        {
            voice.amp.release();
            voice.filter.release();
        }

        const float ampEnv = voice.amp.step (rate, settings.attack, settings.decay, settings.sustain, settings.release, count);
        const float filterEnv = settings.filterEnv
                                    ? voice.filter.step (rate, settings.fAttack, settings.fDecay, settings.fSustain, settings.fRelease, count)
                                    : ampEnv;

        // Gate mode: the level follows the key with a short slope against clicks.
        const float gateAim = voice.held ? 1.0f : 0.0f;
        voice.gate += (gateAim - voice.gate) * (float) (1.0 - std::exp (-count / (0.003 * rate)));
        const float vca = settings.vcaMode == 1 ? voice.gate : ampEnv;

        if (! voice.held && voice.amp.stage == 0 && (settings.vcaMode == 0 || voice.gate < 0.0005f))
        {
            voice.active = false;
            return;
        }

        const double octave = settings.range == 0 ? -12.0 : settings.range == 2 ? 12.0 : settings.range == 3 ? 24.0 : 0.0;
        const float bendNow = voice.tag == 0 ? bend : 0.0f;
        const float wheelNow = voice.tag == 0 ? modWheel : 0.0f;
        const double semis = voice.pitch + octave + voice.detuneSemis + lfo * vcoModSemis (settings.vcoMod)
                           + bendNow * bendSemis (settings.bendVco)
                           + lfo * wheelNow * vcoModSemis (settings.lfoMod)
                           + voice.pitchDrift * settings.drift * 0.12
                           + voice.trimCents * 0.01 * (0.25 + settings.drift);
        const double hz = 440.0 * std::pow (2.0, (semis - 69.0) / 12.0);
        const double increment = juce::jlimit (0.0, 0.45, hz / rate);

        float width = 0.5f;
        const float pw = juce::jlimit (0.0f, 1.0f, settings.pulseWidth);

        if (settings.pwmSource == 0)
            width = 0.5f - 0.45f * pw * (0.5f + 0.5f * lfo);
        else if (settings.pwmSource == 2)
            width = 0.5f - 0.45f * pw * filterEnv;
        else
            width = 0.5f - 0.45f * pw;

        // The filter: cutoff from the slider, the envelope, the LFO, the key, and drift.
        const double octaves = settings.envAmount * 8.0 * filterEnv
                             + settings.lfoAmount * 3.0 * lfo
                             + settings.keyTrack * (voice.pitch - 60.0) / 12.0
                             + voice.filterDrift * settings.drift * 0.08
                             + bendNow * settings.bendVcf * 3.0
                             + voice.trimCutoff * (0.25 + settings.drift);
        const double cutoff = juce::jlimit (20.0, rate * 0.45, cutoffHz (settings.cutoff) * std::pow (2.0, octaves));
        // The filter runs at twice the rate, so its saturation and high resonance stay smooth.
        const double g = std::tan (juce::MathConstants<double>::pi * cutoff / (rate * 2.0));
        const float G = (float) (g / (1.0 + g));
        const float G2 = G * G;
        const float G4 = G2 * G2;
        const float k = juce::jlimit (0.0f, 1.0f, settings.resonance) * 4.15f;
        const float makeUp = 1.0f + k * 0.35f;
        // A unison stack is scaled by its square root, so a thick stack is not louder than it sounds.
        const float gain = vca * (0.75f + 0.25f * voice.velocity) * juce::jlimit (0.0f, 1.0f, settings.level) * 0.5f
                         / std::sqrt ((float) juce::jlimit (1, 8, settings.unison));
        const float angle = (voice.pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        const float toLeft = std::cos (angle) * 1.4142f;
        const float toRight = std::sin (angle) * 1.4142f;
        const int subDivide = settings.subMode == 0 ? 2 : 4;
        // The sub's next value, for smoothing its edge before the step as well as after.
        const auto subAfter = [&settings, subDivide] (int countNow, float stateNow)
        {
            const int next = (countNow + 1) % subDivide;

            if (settings.subMode == 2)
                return next == 0 ? 1.0f : -1.0f;

            return next % (subDivide / 2) == 0 ? -stateNow : stateNow;
        };
        // The mixer is AC coupled, as on the hardware: a gentle cut far below the notes.
        const float coupling = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * 12.0 / rate);

        for (int index = 0; index < count; ++index)
        {
            // Saw and pulse share one phase, with polyBLEP edges so high notes do not alias.
            double phase = voice.phase + increment;
            bool wrapped = false;

            if (phase >= 1.0)
            {
                phase -= 1.0;
                wrapped = true;
            }

            voice.phase = phase;
            const float t = (float) phase;
            const float dt = (float) increment;
            const auto blep = [dt] (float x)
            {
                if (x < dt)
                {
                    x /= dt;
                    return x + x - x * x - 1.0f;
                }

                if (x > 1.0f - dt)
                {
                    x = (x - 1.0f) / dt;
                    return x * x + x + x + 1.0f;
                }

                return 0.0f;
            };

            // The saw is a capacitor charging, so its ramp bows slightly instead of being a
            // perfect line. The bow is centred, so it adds warmth without moving the level.
            const float ramp = 2.0f * t - 1.0f;
            const float saw = ramp - 0.07f * (ramp * ramp - 1.0f / 3.0f) - blep (t);
            float pulse = t < width ? 1.0f : -1.0f;
            pulse += blep (t);
            float shifted = t - width;

            if (shifted < 0.0f)
                shifted += 1.0f;

            pulse -= blep (shifted);

            // The sub divides the main oscillator: down one or two octaves, or a narrow pulse two down.
            // Its edges are smoothed like the saw's, so it does not alias on high notes.
            float sub = voice.subState;

            if (wrapped)
            {
                const float before = voice.subState;
                voice.subState = subAfter (voice.subCount, voice.subState);
                voice.subCount = (voice.subCount + 1) % subDivide;
                sub = voice.subState + (voice.subState - before) * 0.5f * blep (t);
            }
            else if (t > 1.0f - dt)
            {
                sub = voice.subState + (subAfter (voice.subCount, voice.subState) - voice.subState) * 0.5f * blep (t);
            }

            const float noise = random01 (voice.noise) * 2.0f - 1.0f;
            const float raw = saw * settings.sawLevel + pulse * settings.pulseLevel
                            + sub * settings.subLevel + noise * settings.noiseLevel;
            voice.couplingOut = coupling * (voice.couplingOut + raw - voice.couplingIn);
            voice.couplingIn = raw;
            const float mixed = voice.couplingOut;

            // Four one-pole stages, as in the 101's OTA filter chip: each stage's amplifier
            // saturates on its own, so a loud or resonant sound rounds off smoothly and the
            // resonance sings and settles instead of clipping. The feedback is predicted from
            // the stages' state, so it needs no delay. Two steps per sample, the first on the
            // input halfway from the last one, then averaged back down.
            float filtered = 0.0f;

            for (int pass = 0; pass < 2; ++pass)
            {
                const float input = (pass == 0 ? 0.5f * (voice.lastMixed + mixed) : mixed) * 0.6f;
                const float S = G2 * G * voice.stage[0] / (1.0f + (float) g)
                              + G2 * voice.stage[1] / (1.0f + (float) g)
                              + G * voice.stage[2] / (1.0f + (float) g)
                              + voice.stage[3] / (1.0f + (float) g);
                const float y4 = (G4 * input + S) / (1.0f + k * G4);
                float x = softTanh (input - k * y4);

                for (auto& state : voice.stage)
                {
                    const float v = (softTanh (x) - softTanh (state)) * G;
                    const float y = v + state;
                    state = y + v;
                    x = y;
                }

                filtered += 0.5f * x;
            }

            voice.lastMixed = mixed;
            // The VCA rounds off the loudest peaks a little, as an analog one does.
            const float out = softTanh (filtered * makeUp * gain * 1.6f) * (1.0f / 1.6f);
            left[index] += out * toLeft;

            if (right != nullptr)
                right[index] += out * toRight;
        }
    }

    std::array<Voice, maxVoices> voices {};
    std::vector<int> held;
    double sampleRate = 48000.0;
    double lfoPhase = 0.0;
    bool lfoWrapped = false;
    float lfoHeld = 0.0f;
    float lfoNoise = 0.0f;
    juce::uint32 lfoSeed = 0x2468ace1u;
    int lastNote = -1;
    float lastVelocity = 1.0f;
};
} // namespace Sh101
