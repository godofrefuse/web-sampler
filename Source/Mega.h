#pragma once

#include <JuceHeader.h>
#include "third_party/ymfm/ymfm_opn.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

// Mega: a four-operator FM synth on an emulated YM2612, the chip in the 16-bit game
// consoles of the early 90s (ymfm by Aaron Giles does the chip). Each note gets one
// of the chip's six channels; two chips give up to twelve notes at once. The panel
// edits the chip's own registers, so patches written for the chip sound as they should.
namespace Mega
{
// One operator, in the chip's own ranges.
struct Operator
{
    int ar = 31;   // attack rate, 0 to 31 (31 is instant)
    int d1r = 0;   // first decay rate, 0 to 31
    int sl = 0;    // sustain level, 0 to 15 (0 is full level, 15 is silent)
    int d2r = 0;   // second decay rate (while held), 0 to 31
    int rr = 7;    // release rate, 0 to 15
    int tl = 0;    // total level, 0 to 127 attenuation (0 is loudest)
    int mul = 1;   // frequency multiple, 0 to 15 (0 is one half)
    int dt = 0;    // detune, -3 to 3
    int rs = 0;    // rate scaling by key, 0 to 3
    int am = 0;    // 1: the LFO moves this operator's level
    int ssg = 0;   // 0 off, 1 to 8 the chip's SSG-EG envelope modes
    int vel = 0;   // 0 to 10: how much a soft note turns this operator down (on a modulator, darker)
    int ksl = 0;   // 0 to 99: key level, quieter up the keyboard; 50 halves the level each octave
};

struct Settings
{
    int algorithm = 4;   // 0 to 7: how the four operators connect
    int feedback = 0;    // 0 to 7: operator 1 feeding itself
    std::array<Operator, 4> op;
    int lfo = 0;         // 0 off, 1 to 8 the chip's LFO speeds
    int ams = 0;         // 0 to 3: LFO to level, on operators with AM
    int fms = 0;         // 0 to 7: LFO to pitch
    int voices = 6;      // notes at once, 1 to 12
    int octave = 0;      // -2 to 2
    int tone = 0;        // 0 clean, 1 warm (the first consoles' output filter), 2 gritty (the 9-bit DAC)
    bool retrig = true;  // with one voice: restart the envelope on every note, or slide legato
    float glide = 0.0f;  // 0 off, up to 1 (two seconds)

    // Simple mode: a few plain controls that set the four operators (see applyMacros).
    // Off once the operators are edited one by one in Advanced.
    bool simple = false;
    int wave = 0;        // 0 saw, 1 square, 2 pulse, 3 hollow, 4 bell, 5 metal
    int layer = 0;       // 0 single, 1 detuned, 2 octave up, 3 octave down, 4 fifth
    float bright = 0.55f;
    float bite = 0.3f;
    float pluck = 0.0f;
    float attack = 0.0f;
    float decay = 0.45f;
    float sustain = 0.8f;
    float release = 0.3f;
    float wobble = 0.0f;  // vibrato from the chip's LFO
    float velocity = 0.5f;  // how much a soft note lowers the level
    float bend = 0.17f;     // pitch wheel range, 0 to 1 is 0 to 12 semitones
    float vibrato = 0.3f;   // mod wheel vibrato at full
    float level = 0.8f;
};

// Which operators are heard (carriers) for each algorithm; bit k is operator k + 1.
inline constexpr int carrierMask[8] = { 0x8, 0x8, 0x8, 0x8, 0xA, 0xE, 0xE, 0xF };
inline bool isCarrier (int algorithm, int op) { return (carrierMask[juce::jlimit (0, 7, algorithm)] >> op) & 1; }

inline const char* const lfoNames[] = { "Off", "3.8 Hz", "5.3 Hz", "5.8 Hz", "6.1 Hz", "6.6 Hz", "9.2 Hz", "46 Hz", "69 Hz" };

inline Settings sanitize (Settings s)
{
    s.algorithm = juce::jlimit (0, 7, s.algorithm);
    s.feedback = juce::jlimit (0, 7, s.feedback);

    for (auto& o : s.op)
    {
        o.ar = juce::jlimit (0, 31, o.ar);
        o.d1r = juce::jlimit (0, 31, o.d1r);
        o.sl = juce::jlimit (0, 15, o.sl);
        o.d2r = juce::jlimit (0, 31, o.d2r);
        o.rr = juce::jlimit (0, 15, o.rr);
        o.tl = juce::jlimit (0, 127, o.tl);
        o.mul = juce::jlimit (0, 15, o.mul);
        o.dt = juce::jlimit (-3, 3, o.dt);
        o.rs = juce::jlimit (0, 3, o.rs);
        o.am = juce::jlimit (0, 1, o.am);
        o.ssg = juce::jlimit (0, 8, o.ssg);
        o.vel = juce::jlimit (0, 10, o.vel);
        o.ksl = juce::jlimit (0, 99, o.ksl);
    }

    s.glide = juce::jlimit (0.0f, 1.0f, s.glide);
    s.wave = juce::jlimit (0, 5, s.wave);
    s.layer = juce::jlimit (0, 4, s.layer);

    for (auto* value : { &s.bright, &s.bite, &s.pluck, &s.attack, &s.decay, &s.sustain, &s.release, &s.wobble })
        *value = juce::jlimit (0.0f, 1.0f, *value);

    s.lfo = juce::jlimit (0, 8, s.lfo);
    s.ams = juce::jlimit (0, 3, s.ams);
    s.fms = juce::jlimit (0, 7, s.fms);
    s.voices = juce::jlimit (1, 12, s.voices);
    s.octave = juce::jlimit (-2, 2, s.octave);
    s.tone = juce::jlimit (0, 2, s.tone);
    s.velocity = juce::jlimit (0.0f, 1.0f, s.velocity);
    s.bend = juce::jlimit (0.0f, 1.0f, s.bend);
    s.vibrato = juce::jlimit (0.0f, 1.0f, s.vibrato);
    s.level = juce::jlimit (0.0f, 1.0f, s.level);
    return s;
}

inline bool sameOperator (const Operator& a, const Operator& b)
{
    return a.ar == b.ar && a.d1r == b.d1r && a.sl == b.sl && a.d2r == b.d2r && a.rr == b.rr && a.tl == b.tl
        && a.mul == b.mul && a.dt == b.dt && a.rs == b.rs && a.am == b.am && a.ssg == b.ssg
        && a.vel == b.vel && a.ksl == b.ksl;
}

// The parts that go into the chip's registers.
inline bool sameVoice (const Settings& a, const Settings& b)
{
    for (int k = 0; k < 4; ++k)
        if (! sameOperator (a.op[(size_t) k], b.op[(size_t) k]))
            return false;

    return a.algorithm == b.algorithm && a.feedback == b.feedback && a.lfo == b.lfo && a.ams == b.ams && a.fms == b.fms;
}

inline bool same (const Settings& a, const Settings& b)
{
    const auto near = [] (float x, float y) { return std::abs (x - y) < 0.0005f; };
    return sameVoice (a, b) && a.voices == b.voices && a.octave == b.octave && a.tone == b.tone
        && a.retrig == b.retrig && near (a.glide, b.glide)
        && a.simple == b.simple && a.wave == b.wave && a.layer == b.layer && near (a.bright, b.bright)
        && near (a.bite, b.bite) && near (a.pluck, b.pluck) && near (a.attack, b.attack) && near (a.decay, b.decay)
        && near (a.sustain, b.sustain) && near (a.release, b.release) && near (a.wobble, b.wobble)
        && near (a.velocity, b.velocity) && near (a.bend, b.bend) && near (a.vibrato, b.vibrato) && near (a.level, b.level);
}

#ifndef MEGA_ENGINE_ONLY
inline juce::var toVar (const Settings& s)
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("algorithm", s.algorithm);
    object->setProperty ("feedback", s.feedback);
    object->setProperty ("lfo", s.lfo);
    object->setProperty ("ams", s.ams);
    object->setProperty ("fms", s.fms);
    object->setProperty ("voices", s.voices);
    object->setProperty ("octave", s.octave);
    object->setProperty ("tone", s.tone);
    object->setProperty ("velocity", s.velocity);
    object->setProperty ("bend", s.bend);
    object->setProperty ("vibrato", s.vibrato);
    object->setProperty ("level", s.level);
    object->setProperty ("retrig", s.retrig);
    object->setProperty ("glide", s.glide);
    object->setProperty ("simple", s.simple);
    object->setProperty ("wave", s.wave);
    object->setProperty ("layer", s.layer);
    object->setProperty ("bright", s.bright);
    object->setProperty ("bite", s.bite);
    object->setProperty ("pluck", s.pluck);
    object->setProperty ("attack", s.attack);
    object->setProperty ("decay", s.decay);
    object->setProperty ("sustain", s.sustain);
    object->setProperty ("release", s.release);
    object->setProperty ("wobble", s.wobble);
    juce::Array<juce::var> ops;

    for (const auto& o : s.op)
    {
        auto* one = new juce::DynamicObject();
        one->setProperty ("ar", o.ar);
        one->setProperty ("d1r", o.d1r);
        one->setProperty ("sl", o.sl);
        one->setProperty ("d2r", o.d2r);
        one->setProperty ("rr", o.rr);
        one->setProperty ("tl", o.tl);
        one->setProperty ("mul", o.mul);
        one->setProperty ("dt", o.dt);
        one->setProperty ("rs", o.rs);
        one->setProperty ("am", o.am);
        one->setProperty ("ssg", o.ssg);
        one->setProperty ("vel", o.vel);
        one->setProperty ("ksl", o.ksl);
        ops.add (juce::var (one));
    }

    object->setProperty ("operators", ops);
    return juce::var (object);
}

inline Settings fromVar (const juce::var& value, const Settings& fallback)
{
    auto* object = value.getDynamicObject();

    if (object == nullptr)
        return fallback;

    Settings s = fallback;
    const auto whole = [] (juce::DynamicObject* from, const char* name, int current)
    {
        return from->hasProperty (name) ? (int) from->getProperty (name) : current;
    };
    const auto real = [object] (const char* name, float current)
    {
        return object->hasProperty (name) ? (float) (double) object->getProperty (name) : current;
    };

    s.algorithm = whole (object, "algorithm", s.algorithm);
    s.feedback = whole (object, "feedback", s.feedback);
    s.lfo = whole (object, "lfo", s.lfo);
    s.ams = whole (object, "ams", s.ams);
    s.fms = whole (object, "fms", s.fms);
    s.voices = whole (object, "voices", s.voices);
    s.octave = whole (object, "octave", s.octave);
    s.tone = whole (object, "tone", s.tone);
    s.velocity = real ("velocity", s.velocity);
    s.bend = real ("bend", s.bend);
    s.vibrato = real ("vibrato", s.vibrato);
    s.level = real ("level", s.level);
    s.glide = real ("glide", s.glide);
    // Patches saved before Simple mode were made operator by operator.
    s.simple = object->hasProperty ("simple") && (bool) object->getProperty ("simple");
    s.wave = whole (object, "wave", s.wave);
    s.layer = whole (object, "layer", s.layer);
    s.bright = real ("bright", s.bright);
    s.bite = real ("bite", s.bite);
    s.pluck = real ("pluck", s.pluck);
    s.attack = real ("attack", s.attack);
    s.decay = real ("decay", s.decay);
    s.sustain = real ("sustain", s.sustain);
    s.release = real ("release", s.release);
    s.wobble = real ("wobble", s.wobble);

    if (object->hasProperty ("retrig"))
        s.retrig = (bool) object->getProperty ("retrig");

    if (auto* ops = object->getProperty ("operators").getArray())
        for (int k = 0; k < juce::jmin (4, ops->size()); ++k)
            if (auto* one = (*ops)[k].getDynamicObject())
            {
                auto& o = s.op[(size_t) k];
                o.ar = whole (one, "ar", o.ar);
                o.d1r = whole (one, "d1r", o.d1r);
                o.sl = whole (one, "sl", o.sl);
                o.d2r = whole (one, "d2r", o.d2r);
                o.rr = whole (one, "rr", o.rr);
                o.tl = whole (one, "tl", o.tl);
                o.mul = whole (one, "mul", o.mul);
                o.dt = whole (one, "dt", o.dt);
                o.rs = whole (one, "rs", o.rs);
                o.am = whole (one, "am", o.am);
                o.ssg = whole (one, "ssg", o.ssg);
                // Saved before each operator had its own velocity: the heard ones follow it.
                o.vel = whole (one, "vel", isCarrier (s.algorithm, k) ? 6 : 0);
                o.ksl = whole (one, "ksl", o.ksl);
            }

    return sanitize (s);
}

// TFI, the instrument file of TFM Music Maker that most of the chip's patch
// collections use: algorithm, feedback, then ten bytes for each operator in the
// chip's register order (1, 3, 2, 4). Its detune runs 0 to 6, with 3 as none.
inline constexpr int tfiOrder[4] = { 0, 2, 1, 3 };

inline bool fromTfi (const juce::MemoryBlock& data, Settings& into)
{
    if (data.getSize() != 42)
        return false;

    const auto* b = static_cast<const juce::uint8*> (data.getData());
    Settings s = into;
    s.algorithm = b[0] & 7;
    s.feedback = b[1] & 7;

    for (int slot = 0; slot < 4; ++slot)
    {
        const auto* p = b + 2 + slot * 10;
        auto& o = s.op[(size_t) tfiOrder[slot]];
        o.mul = p[0] & 15;
        o.dt = juce::jlimit (0, 6, (int) p[1]) - 3;
        o.tl = p[2] & 127;
        o.rs = p[3] & 3;
        o.ar = p[4] & 31;
        o.d1r = p[5] & 31;
        o.d2r = p[6] & 31;
        o.rr = p[7] & 15;
        o.sl = p[8] & 15;
        o.ssg = (p[9] & 8) != 0 ? (p[9] & 7) + 1 : 0;
        o.am = 0;
        o.vel = isCarrier (s.algorithm, tfiOrder[slot]) ? 6 : 0;
        o.ksl = 0;
    }

    into = sanitize (s);
    return true;
}

inline juce::MemoryBlock toTfi (const Settings& s)
{
    juce::MemoryBlock data (42, true);
    auto* b = static_cast<juce::uint8*> (data.getData());
    b[0] = (juce::uint8) s.algorithm;
    b[1] = (juce::uint8) s.feedback;

    for (int slot = 0; slot < 4; ++slot)
    {
        auto* p = b + 2 + slot * 10;
        const auto& o = s.op[(size_t) tfiOrder[slot]];
        p[0] = (juce::uint8) o.mul;
        p[1] = (juce::uint8) (o.dt + 3);
        p[2] = (juce::uint8) o.tl;
        p[3] = (juce::uint8) o.rs;
        p[4] = (juce::uint8) o.ar;
        p[5] = (juce::uint8) o.d1r;
        p[6] = (juce::uint8) o.d2r;
        p[7] = (juce::uint8) o.rr;
        p[8] = (juce::uint8) o.sl;
        p[9] = (juce::uint8) (o.ssg > 0 ? 8 + o.ssg - 1 : 0);
    }

    return data;
}

#endif

// ---- Factory patches ----

inline const char* const folderNames[] = { "Bass", "Keys", "Leads", "Brass", "Pads", "Plucks", "Bells", "Organ", "Drums", "FX" };
inline constexpr int folderCount = 10;

struct PresetData
{
    const char* name;
    int folder;
    int algorithm, feedback;
    // Per operator, 1 to 4: AR, D1R, SL, D2R, RR, TL, MUL, DT, RS.
    int op[4][9];
    int lfo = 0, ams = 0, fms = 0;
};

// Init only: a plain sine to build from. Patches are made and saved by the person.
inline const PresetData presetData[] = {
    { "Init", -1, 4, 0, { { 31, 0, 0, 0, 7, 127, 1, 0, 0 }, { 31, 0, 0, 0, 7, 0, 1, 0, 0 },
                          { 31, 0, 0, 0, 7, 127, 1, 0, 0 }, { 31, 0, 0, 0, 7, 0, 1, 0, 0 } } },
};

inline constexpr int presetCount = (int) (sizeof (presetData) / sizeof (presetData[0]));

inline const char* presetName (int index)
{
    return juce::isPositiveAndBelow (index, presetCount) ? presetData[index].name : "";
}

inline int presetFolder (int index)
{
    return juce::isPositiveAndBelow (index, presetCount) ? presetData[index].folder : -1;
}

inline const char* const waveNames[] = { "Saw", "Square", "Pulse", "Hollow", "Bell", "Metal" };
inline const char* const layerNames[] = { "Single", "Detuned", "Octave up", "Octave down", "Fifth" };

// Simple mode: sets the four operators from the plain controls. Two pairs (algorithm 5,
// operators 1 > 2 and 3 > 4): in each a modulator shapes a heard carrier. Wave picks
// their frequency ratio (1:1 a saw, 2:1 a square, 3:1 a pulse, 1:2 hollow, 7:2 a bell,
// 9:1 metal); Brightness is the modulator's level and Bite operator 1's feedback; Pluck
// lets the brightness fall away after each note. The second pair is the Layer: silent,
// detuned against the first, or an octave or a fifth away.
inline void applyMacros (Settings& s)
{
    static constexpr int ratios[6][2] = { { 1, 1 }, { 2, 1 }, { 3, 1 }, { 1, 2 }, { 7, 2 }, { 9, 1 } };
    const int modMul = ratios[juce::jlimit (0, 5, s.wave)][0];
    const int carMul = ratios[juce::jlimit (0, 5, s.wave)][1];

    s.algorithm = 4;
    s.feedback = juce::roundToInt (s.bite * 7.0f);
    s.lfo = s.wobble > 0.001f ? 3 : 0;
    s.fms = juce::roundToInt (s.wobble * 4.0f);
    s.ams = 0;

    const int ar = juce::roundToInt (31.0f - s.attack * 25.0f);
    const int d1r = juce::roundToInt (2.0f + (1.0f - s.decay) * 24.0f);
    const int sl = juce::roundToInt ((1.0f - s.sustain) * 15.0f);
    const int rr = juce::roundToInt (15.0f - s.release * 13.0f);
    // The brightness rises fast: most of the change is in the lower half of the knob.
    const int modTl = juce::jlimit (16, 127, 127 - juce::roundToInt (std::pow (s.bright, 0.7f) * 104.0f));

    const auto setPair = [&] (int mod, int car, int modM, int carM, int dt, int carTl)
    {
        auto& m = s.op[(size_t) mod];
        auto& c = s.op[(size_t) car];
        m = Operator();
        c = Operator();
        m.mul = modM; c.mul = carM;
        m.dt = dt; c.dt = dt;
        m.ar = ar; c.ar = ar;
        m.rr = rr; c.rr = rr;
        m.rs = 1; c.rs = 1;
        m.vel = 3; c.vel = 6;
        m.tl = modTl;
        c.tl = carTl;
        c.d1r = d1r;
        c.sl = sl;

        // Pluck: the modulator falls from its level, so the note starts bright and mellows.
        if (s.pluck > 0.01f)
        {
            m.d1r = juce::jlimit (0, 31, d1r + 6);
            m.sl = juce::roundToInt (s.pluck * 15.0f);
        }
    };

    const auto scaled = [] (int mul, int layer)
    {
        if (layer == 2) return mul == 0 ? 1 : juce::jmin (15, mul * 2);
        if (layer == 3) return mul <= 1 ? 0 : mul / 2;
        if (layer == 4) return mul == 0 ? 1 : juce::jmin (15, mul * 3);
        return mul;
    };

    setPair (0, 1, modMul, carMul, s.layer == 1 ? -2 : 0, 0);

    if (s.layer == 0)
    {
        setPair (2, 3, modMul, carMul, 0, 127);
        s.op[2].tl = 127;
    }
    else
    {
        setPair (2, 3, scaled (modMul, s.layer), scaled (carMul, s.layer), s.layer == 1 ? 3 : 0, s.layer == 1 ? 2 : 6);
    }

    s.simple = true;
    s = sanitize (s);
}

inline Settings preset (int index)
{
    Settings s;

    // Init starts in Simple mode, on its default controls.
    if (index == 0)
    {
        applyMacros (s);
        return s;
    }

    if (! juce::isPositiveAndBelow (index, presetCount))
        return s;

    const auto& p = presetData[index];
    s.algorithm = p.algorithm;
    s.feedback = p.feedback;
    s.lfo = p.lfo;
    s.ams = p.ams;
    s.fms = p.fms;

    for (int k = 0; k < 4; ++k)
    {
        auto& o = s.op[(size_t) k];
        o.ar = p.op[k][0]; o.d1r = p.op[k][1]; o.sl = p.op[k][2]; o.d2r = p.op[k][3]; o.rr = p.op[k][4];
        o.tl = p.op[k][5]; o.mul = p.op[k][6]; o.dt = p.op[k][7]; o.rs = p.op[k][8];
        // The patches with an AM depth use it on their carriers.
        o.am = p.ams > 0 && isCarrier (p.algorithm, k) ? 1 : 0;
        // Soft notes play quieter, and a little darker.
        o.vel = isCarrier (p.algorithm, k) ? 6 : 2;
    }

    return sanitize (s);
}

// ---- The engine ----

class Engine
{
public:
    static constexpr int channelsPerChip = 6;
    static constexpr int chipCount = 2;
    static constexpr int maxVoices = channelsPerChip * chipCount;
    // The consoles' master clock, divided by 144 for the chip's sample rate.
    static constexpr double clockHz = 7670453.0;
    static constexpr double chipRate = clockHz / 144.0;

    Engine()
    {
        for (auto& chip : chips)
        {
            chip = std::make_unique<Chip>();
            initChip (*chip);
        }
    }

    void noteOn (int note, float velocity, int tag, const Settings& settings)
    {
        applyIfChanged (settings);
        const int limit = juce::jlimit (1, maxVoices, settings.voices);

        // One voice: the keys held are remembered, so letting go returns to the one before.
        if (limit == 1)
        {
            pushHeld (note);

            if (! settings.retrig)
                for (auto& voice : voices)
                    if (voice.held)
                    {
                        // Legato: the note slides on without restarting its envelope.
                        voice.note = note;
                        voice.target = note;

                        if (settings.glide <= 0.0005f)
                            voice.pitchNow = note;

                        writeLevels (voice, settings);
                        writePitch (voice, settings);
                        lastNote = note;
                        return;
                    }
        }

        int held = 0;

        for (const auto& voice : voices)
            if (voice.held)
                ++held;

        // Over the note limit, the oldest held note lets go first.
        while (held >= limit)
        {
            Voice* oldest = nullptr;

            for (auto& voice : voices)
                if (voice.held && (oldest == nullptr || voice.age < oldest->age))
                    oldest = &voice;

            if (oldest == nullptr)
                break;

            keyOff (*oldest);
            --held;
        }

        auto& voice = voices[(size_t) pickVoice (limit)];
        keyOff (voice);
        voice.note = note;
        voice.tag = tag;
        voice.velocity = juce::jlimit (0.0f, 1.0f, velocity);
        voice.age = ++clock;
        voice.held = true;
        voice.sounding = true;
        voice.releasedFor = 0;
        voice.pendingOn = true;
        voice.writtenPitch = -1000.0;
        voice.target = note;
        // Glide starts from the last note played.
        voice.pitchNow = settings.glide > 0.0005f && lastNote >= 0 ? (double) lastNote : (double) note;
        lastNote = note;
        writeLevels (voice, settings);
        writePitch (voice, settings);
    }

    void noteOff (int note, int tag, const Settings& settings)
    {
        for (auto& voice : voices)
            if (voice.held && voice.note == note && voice.tag == tag)
                letGo (voice, settings);

        removeHeld (note);
    }

    void noteOffAny (int note, const Settings& settings)
    {
        for (auto& voice : voices)
            if (voice.held && voice.note == note)
                letGo (voice, settings);

        removeHeld (note);
    }

    void releaseTag (int tag)
    {
        heldCount = 0;

        for (auto& voice : voices)
            if (voice.held && voice.tag == tag)
                keyOff (voice);
    }

    void allOff()
    {
        heldCount = 0;

        for (auto& voice : voices)
            if (voice.held)
                keyOff (voice);
    }

    void hardReset()
    {
        for (auto& chip : chips)
            initChip (*chip);

        for (auto& voice : voices)
            voice = Voice();

        heldCount = 0;
        lastNote = -1;
        hasApplied = false;
        history = {};
        dcIn = {};
        dcOut = {};
    }

    bool anyActive() const
    {
        for (const auto& voice : voices)
            if (voice.sounding)
                return true;

        return false;
    }

    float bend = 0.0f;
    float modWheel = 0.0f;

    // Adds into outputs[tag][channel]; an output pointer may be null to skip that tag.
    void render (float* const* keysOut, float* const* rollOut, int numSamples, double rate, const Settings& settings)
    {
        if (numSamples <= 0 || rate < 1000.0)
            return;

        applyIfChanged (settings);
        const double step = chipRate / rate;

        // Pitch wheel and mod wheel vibrato, written to the chip once per block.
        vibratoPhase += 5.5 * numSamples / rate;
        vibratoPhase -= std::floor (vibratoPhase);
        const double semitones = 12.0 * settings.bend;
        const double wobble = std::sin (vibratoPhase * juce::MathConstants<double>::twoPi) * modWheel * settings.vibrato * 0.6;
        const double keysShift = bend * semitones + wobble;

        const double glideSeconds = 2.0 * settings.glide * settings.glide;
        const double glideStep = glideSeconds <= 0.001 ? 1.0 : 1.0 - std::exp (-numSamples / (glideSeconds * rate * 0.35));

        for (auto& voice : voices)
        {
            if (! voice.sounding)
                continue;

            voice.shift = voice.tag == 0 ? keysShift : 0.0;
            voice.pitchNow += (voice.target - voice.pitchNow) * glideStep;
            writePitch (voice, settings);

            if (! voice.held)
            {
                voice.releasedFor += numSamples;

                // Long enough for the slowest release to have gone quiet.
                if (voice.releasedFor > (int) (rate * releaseSeconds (settings)))
                    voice.sounding = false;
            }
        }

        const float gain = settings.level * 0.45f;
        gritty = settings.tone == 2;
        const float warm = settings.tone >= 1 ? (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 3390.0 / rate)) : 1.0f;

        for (int index = 0; index < numSamples; ++index)
        {
            phase += step;

            while (phase >= 1.0)
            {
                phase -= 1.0;
                clockChips();
            }

            const float t = (float) phase;

            for (int stream = 0; stream < 4; ++stream)
            {
                const auto& h = history[(size_t) stream];
                // Four-point Hermite between the chip's samples.
                const float c0 = h[1];
                const float c1 = 0.5f * (h[2] - h[0]);
                const float c2 = h[0] - 2.5f * h[1] + 2.0f * h[2] - 0.5f * h[3];
                const float c3 = 0.5f * (h[3] - h[0]) + 1.5f * (h[1] - h[2]);
                float value = ((c3 * t + c2) * t + c1) * t + c0;
                // The first console's output stage: a gentle low-pass that takes off the fizz.
                lowpass[(size_t) stream] += (value - lowpass[(size_t) stream]) * warm;
                value = lowpass[(size_t) stream] * gain;
                float* const* out = stream < 2 ? keysOut : rollOut;

                if (out != nullptr && out[stream & 1] != nullptr)
                    out[stream & 1][index] += value;
            }
        }
    }

private:
    // The chip, with each channel's output read on its own so notes from the keys and
    // from the roll can go to their own outputs.
    struct Opn2 : public ymfm::ym2612
    {
        using ymfm::ym2612::ym2612;

        // gritty: the chip's own 9-bit DAC, with its step around zero (a soft hiss and
        // grit under every note, as on the first consoles). Otherwise each channel is read
        // at the operators' full 14 bits, which is clean.
        void clockSplit (float (&out)[channelsPerChip], bool gritty)
        {
            m_fm.clock (fm_engine::ALL_CHANNELS);

            for (int chan = 0; chan < channelsPerChip; ++chan)
            {
                output_data temp;

                if (gritty)
                {
                    m_fm.output (temp.clear(), 5, 256, 1u << chan);
                    // A silent channel reads 4 (the DAC's offset); taking that off keeps a quiet chip at zero.
                    out[chan] = (float) (dac_discontinuity (temp.data[0]) - 4) / 256.0f;
                }
                else
                {
                    m_fm.output (temp.clear(), 0, 8192, 1u << chan);
                    out[chan] = (float) temp.data[0] / 8192.0f;
                }
            }
        }
    };

    struct Chip : public ymfm::ymfm_interface
    {
        Opn2 opn { *this };
    };

    struct Voice
    {
        int note = -1;
        int tag = 0;
        float velocity = 1.0f;
        int age = 0;
        bool held = false;
        bool sounding = false;
        bool pendingOn = false;
        int releasedFor = 0;
        double shift = 0.0;
        double writtenPitch = -1000.0;
        double pitchNow = 60.0;
        double target = 60.0;
    };

    void pushHeld (int note)
    {
        removeHeld (note);

        if (heldCount < (int) heldNotes.size())
            heldNotes[(size_t) heldCount++] = note;
    }

    void removeHeld (int note)
    {
        int kept = 0;

        for (int index = 0; index < heldCount; ++index)
            if (heldNotes[(size_t) index] != note)
                heldNotes[(size_t) kept++] = heldNotes[(size_t) index];

        heldCount = kept;
    }

    // A key let go. With one voice and other keys still down, the note goes back to the
    // last of them: sliding there, or starting it again with Retrigger on.
    void letGo (Voice& voice, const Settings& settings)
    {
        removeHeld (voice.note);

        if (settings.voices <= 1 && heldCount > 0)
        {
            const int back = heldNotes[(size_t) (heldCount - 1)];
            voice.note = back;
            voice.target = back;

            if (settings.glide <= 0.0005f)
                voice.pitchNow = back;

            if (settings.retrig)
            {
                const int index = indexOf (voice);
                write (chipOf (index), 0, 0x28, keyCode (index));
                voice.pendingOn = true;
            }

            writeLevels (voice, settings);
            writePitch (voice, settings);
            lastNote = back;
            return;
        }

        keyOff (voice);
    }

    static void write (Chip& chip, int part, int reg, int value)
    {
        chip.opn.write ((juce::uint32) (part * 2), (juce::uint8) reg);
        chip.opn.write ((juce::uint32) (part * 2 + 1), (juce::uint8) value);
    }

    static void initChip (Chip& chip)
    {
        chip.opn.reset();
        write (chip, 0, 0x22, 0x00);  // LFO off
        write (chip, 0, 0x27, 0x00);  // normal channel 3, timers off
        write (chip, 0, 0x2B, 0x00);  // DAC off: six FM channels

        for (int code : { 0, 1, 2, 4, 5, 6 })
            write (chip, 0, 0x28, code);
    }

    Chip& chipOf (int voiceIndex) { return *chips[(size_t) (voiceIndex / channelsPerChip)]; }
    static int partOf (int voiceIndex) { return (voiceIndex % channelsPerChip) / 3; }
    static int slotOf (int voiceIndex) { return (voiceIndex % channelsPerChip) % 3; }
    static int keyCode (int voiceIndex) { return (partOf (voiceIndex) == 1 ? 4 : 0) | slotOf (voiceIndex); }
    int indexOf (const Voice& voice) const { return (int) (&voice - voices.data()); }

    // Register offsets of operators 1 to 4: the chip orders them 1, 3, 2, 4.
    static constexpr int slotOffset[4] = { 0, 8, 4, 12 };

    double releaseSeconds (const Settings& s) const
    {
        int slowest = 15;

        for (int k = 0; k < 4; ++k)
            if (isCarrier (s.algorithm, k))
                slowest = juce::jmin (slowest, s.op[(size_t) k].rr);

        // Release rate 15 is about 10 ms; each step down roughly doubles it.
        return juce::jlimit (0.05, 12.0, 0.01 * std::pow (2.0, (15 - slowest) * 0.75));
    }

    int pickVoice (int limit)
    {
        const int count = juce::jlimit (1, maxVoices, juce::jmax (limit, 1));
        int best = 0;
        int bestScore = std::numeric_limits<int>::max();

        for (int index = 0; index < maxVoices; ++index)
        {
            const auto& voice = voices[(size_t) index];

            // A channel left over from a larger limit is still free to use; prefer the
            // first ones so a small limit stays on one chip.
            const int score = ! voice.sounding ? -1000000 + index
                            : ! voice.held ? -500000 + voice.age
                            : voice.age;

            if (index >= count && voice.sounding)
                continue;

            if (score < bestScore)
            {
                bestScore = score;
                best = index;
            }
        }

        return best;
    }

    void keyOff (Voice& voice)
    {
        const int index = indexOf (voice);
        voice.pendingOn = false;

        if (voice.held)
        {
            voice.held = false;
            voice.releasedFor = 0;
        }

        write (chipOf (index), 0, 0x28, keyCode (index));
    }

    void applyIfChanged (const Settings& settings)
    {
        if (hasApplied && sameVoice (applied, settings))
            return;

        applied = settings;
        hasApplied = true;

        for (auto& chip : chips)
            write (*chip, 0, 0x22, settings.lfo > 0 ? 0x08 | (settings.lfo - 1) : 0x00);

        for (int index = 0; index < maxVoices; ++index)
        {
            auto& chip = chipOf (index);
            const int part = partOf (index);
            const int c = slotOf (index);

            for (int k = 0; k < 4; ++k)
            {
                const auto& o = settings.op[(size_t) k];
                const int at = slotOffset[k] + c;
                const int dt = o.dt >= 0 ? o.dt : 4 - o.dt;
                write (chip, part, 0x30 + at, (dt << 4) | o.mul);
                write (chip, part, 0x50 + at, (o.rs << 6) | o.ar);
                write (chip, part, 0x60 + at, (o.am << 7) | o.d1r);
                write (chip, part, 0x70 + at, o.d2r);
                write (chip, part, 0x80 + at, (o.sl << 4) | o.rr);
                write (chip, part, 0x90 + at, o.ssg > 0 ? 8 + o.ssg - 1 : 0);
            }

            write (chip, part, 0xB0 + c, (settings.feedback << 3) | settings.algorithm);
            write (chip, part, 0xB4 + c, 0xC0 | (settings.ams << 4) | settings.fms);
            writeLevels (voices[(size_t) index], settings);
        }
    }

    // Total levels; a soft note turns the carriers down.
    void writeLevels (const Voice& voice, const Settings& settings)
    {
        const int index = indexOf (voice);
        auto& chip = chipOf (index);
        const int part = partOf (index);
        const int c = slotOf (index);
        // Velocity: each operator by its own depth, scaled by the panel's Velocity (0.5 is as set).
        const float soft = (1.0f - voice.velocity) * 48.0f * settings.velocity * 2.0f;
        // Key level: 8 steps of level halve it, so 50 halves it for each octave above C3.
        const float octavesUp = juce::jmax (0.0f, (float) (voice.note - 48) / 12.0f);

        for (int k = 0; k < 4; ++k)
        {
            const auto& o = settings.op[(size_t) k];
            const float extra = soft * (float) o.vel / 10.0f + octavesUp * 8.0f * (float) o.ksl / 50.0f;
            const int tl = o.tl + juce::roundToInt (extra);
            write (chip, part, 0x40 + slotOffset[k] + c, juce::jlimit (0, 127, tl));
        }
    }

    void writePitch (Voice& voice, const Settings& settings)
    {
        const double pitch = voice.pitchNow + settings.octave * 12 + voice.shift;

        if (std::abs (pitch - voice.writtenPitch) < 0.002)
            return;

        voice.writtenPitch = pitch;
        const double hz = 440.0 * std::pow (2.0, (pitch - 69.0) / 12.0);
        int block = 0;
        double fnum = 0.0;

        // The smallest block that holds the note keeps the most precision.
        for (block = 0; block < 8; ++block)
        {
            fnum = hz * 144.0 * 1048576.0 / clockHz / std::pow (2.0, block - 1);

            if (fnum < 2047.5)
                break;
        }

        const int f = juce::jlimit (0, 2047, (int) std::lround (fnum));
        block = juce::jlimit (0, 7, block);
        const int index = indexOf (voice);
        auto& chip = chipOf (index);
        const int part = partOf (index);
        const int c = slotOf (index);
        write (chip, part, 0xA4 + c, (block << 3) | (f >> 8));
        write (chip, part, 0xA0 + c, f & 0xFF);
    }

    void clockChips()
    {
        float sums[4] {};

        for (int chipIndex = 0; chipIndex < chipCount; ++chipIndex)
        {
            float out[channelsPerChip] {};
            chips[(size_t) chipIndex]->opn.clockSplit (out, gritty);

            for (int chan = 0; chan < channelsPerChip; ++chan)
            {
                const auto& voice = voices[(size_t) (chipIndex * channelsPerChip + chan)];
                const float value = out[chan];
                const int base = voice.tag == 1 ? 2 : 0;
                sums[base] += value;
                sums[base + 1] += value;
            }
        }

        // A key turned off on the last sample turns on now, so the envelope restarts.
        for (int index = 0; index < maxVoices; ++index)
        {
            auto& voice = voices[(size_t) index];

            if (voice.pendingOn)
            {
                voice.pendingOn = false;
                write (chipOf (index), 0, 0x28, 0xF0 | keyCode (index));
            }
        }

        for (int stream = 0; stream < 4; ++stream)
        {
            // The console's output is AC coupled: a cut far below the notes takes off
            // what offset a sounding channel still has.
            const float in = sums[stream];
            dcOut[(size_t) stream] = in - dcIn[(size_t) stream] + 0.9994f * dcOut[(size_t) stream];
            dcIn[(size_t) stream] = in;
            auto& h = history[(size_t) stream];
            h[0] = h[1];
            h[1] = h[2];
            h[2] = h[3];
            h[3] = dcOut[(size_t) stream];
        }
    }

    std::array<std::unique_ptr<Chip>, chipCount> chips;
    std::array<Voice, maxVoices> voices;
    Settings applied;
    bool hasApplied = false;
    std::array<std::array<float, 4>, 4> history {};
    std::array<float, 4> lowpass {};
    std::array<float, 4> dcIn {};
    std::array<float, 4> dcOut {};
    double phase = 0.0;
    double vibratoPhase = 0.0;
    bool gritty = false;
    int clock = 0;
    int lastNote = -1;
    std::array<int, 16> heldNotes {};
    int heldCount = 0;
};
} // namespace Mega
