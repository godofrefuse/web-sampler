#include "KeyboardSynth.h"
#include "Accents.h"
#include "PlaitsTone.h"
#include "Arp.h"
#include "Exporter.h"
#include "HandCursors.h"
#include "IconButton.h"
#include "ButtonRow.h"
#include "Sampler.h"
#include "MegaPanel.h"
#include "TempoClock.h"
#include "Sh101Panel.h"
#include "PerformanceWheel.h"

#include "HqResample.h"
#include "FlatKnob.h"
#include "GridPan.h"
#include <algorithm>

namespace
{
int whiteOffset (int index)
{
    static const int offsets[] = { 0, 2, 4, 5, 7, 9, 11 };
    return (index / 7) * 12 + offsets[index % 7];
}

int gridEdge (int origin, int index, int count, int span)
{
    return origin + (int) std::lround ((double) index * (double) span / (double) juce::jmax (1, count));
}

// The transpose line's value at a place in bars: flat before the first dot and
// after the last, straight lines between dots. Points must be sorted by bar.
double transposeLineAt (const std::vector<KeyboardSynth::TransposePoint>& points, double bar)
{
    if (points.empty())
        return 0.0;

    if (bar <= points.front().bar)
        return (double) points.front().semis;

    if (bar >= points.back().bar)
        return (double) points.back().semis;

    for (size_t index = 1; index < points.size(); ++index)
    {
        const auto& right = points[index];

        if (bar > right.bar)
            continue;

        const auto& left = points[index - 1];
        const double span = right.bar - left.bar;

        if (span <= 1.0e-9)
            return (double) right.semis;

        const double along = (bar - left.bar) / span;
        return (double) left.semis + along * (double) (right.semis - left.semis);
    }

    return (double) points.back().semis;
}

bool isBlackKey (int pitch)
{
    const int pc = pitch % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

bool isSoundFile (const juce::File& file)
{
    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aiff" || ext == ".aif"
        || ext == ".flac" || ext == ".ogg" || ext == ".mp3" || ext == ".opus";
}

juce::File firstSoundFile (const juce::StringArray& paths)
{
    for (const auto& path : paths)
    {
        const juce::File file (path);

        if (isSoundFile (file))
            return file;

        if (! file.isDirectory())
            continue;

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
            if (isSoundFile (child))
                return child;
    }

    return {};
}

void styleKeyButton (juce::TextButton& button)
{
    button.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0c0c0c));
    button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff22282a));
    button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe7e9ea));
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

juce::String toneName (KeyboardSynth::Tone tone)
{
    switch (tone)
    {
        case KeyboardSynth::Tone::synth: return "Synth";
        case KeyboardSynth::Tone::bass:  return "Bass";
        case KeyboardSynth::Tone::bell:  return "Bell";
        case KeyboardSynth::Tone::organ: return "Organ";
        case KeyboardSynth::Tone::sample: return "Sample";
        case KeyboardSynth::Tone::piano:
        default: return "Piano";
    }
}

const char* factoryNames[] = { "Init", "Keys", "Bass", "Bell", "Organ", "Pad",
                               "Pluck", "Lead", "Brass", "Strings", "Sub Bass", "Vocoder" };
constexpr int factoryCount = 12;
constexpr int oscSemiSpan = 36;

float polyBlep (double phase, double delta)
{
    if (delta <= 0.0)
        return 0.0f;

    if (phase < delta)
    {
        const double t = phase / delta;
        return (float) (t + t - t * t - 1.0);
    }

    if (phase > 1.0 - delta)
    {
        const double t = (phase - 1.0) / delta;
        return (float) (t * t + t + t + 1.0);
    }

    return 0.0f;
}

float takeOsc (int shape, double& phase, double delta, juce::uint32& noise, double width = 0.5)
{
    if (shape <= 0 || delta <= 0.0)
        return 0.0f;

    float sample = 0.0f;

    if (shape == 5)
    {
        noise = noise * 1664525u + 1013904223u;
        sample = (float) ((int) ((noise >> 16) & 65535) - 32768) / 32768.0f;
    }
    else if (shape == 1)
    {
        sample = std::sin ((float) (phase * juce::MathConstants<double>::twoPi));
    }
    else if (shape == 2)
    {
        sample = phase < 0.5 ? (float) (phase * 4.0 - 1.0) : (float) (3.0 - phase * 4.0);
    }
    else if (shape == 3)
    {
        sample = (float) (2.0 * phase - 1.0) - polyBlep (phase, delta);
    }
    else
    {
        // A pulse: high for the first "width" of the cycle. 0.5 is a square.
        width = juce::jlimit (0.05, 0.95, width);
        sample = phase < width ? 1.0f : -1.0f;
        sample += polyBlep (phase, delta);
        double fall = phase + (1.0 - width);

        if (fall >= 1.0)
            fall -= 1.0;

        sample -= polyBlep (fall, delta);
    }

    phase += delta;

    if (phase >= 1.0)
        phase -= std::floor (phase);

    return sample;
}

double oscDelta (int note, const KeyboardSynth::Oscillator& osc, double deviceRate, float extraCents = 0.0f)
{
    const double midi = (double) note + (double) osc.semi + ((double) osc.detune + (double) extraCents) / 100.0;
    const double hz = 440.0 * std::pow (2.0, (midi - 69.0) / 12.0);
    return hz / juce::jmax (1000.0, deviceRate);
}

int unisonStack (int stored)
{
    if (stored >= 8)
        return 8;

    if (stored >= 4)
        return 4;

    if (stored >= 2)
        return 2;

    return 1;
}

float unisonSpread (int stack)
{
    if (stack >= 8)
        return 22.0f;

    if (stack >= 4)
        return 14.0f;

    if (stack >= 2)
        return 8.0f;

    return 0.0f;
}

KeyboardSynth::Patch sanitizePatch (KeyboardSynth::Patch sound)
{
    const auto cleanOsc = [] (KeyboardSynth::Oscillator& osc)
    {
        osc.shape = juce::jlimit (0, 5, osc.shape);
        osc.semi = juce::jlimit (-oscSemiSpan, oscSemiSpan, osc.semi);
        osc.level = juce::jlimit (0.0f, 1.0f, osc.level);
        osc.detune = juce::jlimit (-100.0f, 100.0f, osc.detune);
    };

    cleanOsc (sound.a);
    cleanOsc (sound.b);
    sound.cutoff = juce::jlimit (80.0f, 16000.0f, sound.cutoff);
    sound.resonance = juce::jlimit (0.0f, 0.9f, sound.resonance);
    sound.filterEnv = juce::jlimit (0.0f, 1.0f, sound.filterEnv);
    sound.filter = juce::jlimit (0, 3, sound.filter);
    sound.unison = unisonStack (sound.unison);
    sound.polyphony = juce::jlimit (1, 16, sound.polyphony);
    sound.noise = juce::jlimit (0.0f, 1.0f, sound.noise);
    sound.attack = juce::jlimit (0.001f, 2.0f, sound.attack);
    sound.decay = juce::jlimit (0.001f, 2.0f, sound.decay);
    sound.sustain = juce::jlimit (0.0f, 1.0f, sound.sustain);
    sound.release = juce::jlimit (0.001f, 3.0f, sound.release);
    sound.sampleLevel = juce::jlimit (0.0f, 1.0f, sound.sampleLevel);
    sound.sampleStart = juce::jlimit (0.0f, 0.9f, sound.sampleStart);
    sound.tune = juce::jlimit (-24, 24, sound.tune);
    sound.engine = juce::jlimit (0, PlaitsTone::engineCount - 1, sound.engine);
    sound.harmonics = juce::jlimit (0.0f, 1.0f, sound.harmonics);
    sound.timbre = juce::jlimit (0.0f, 1.0f, sound.timbre);
    sound.morph = juce::jlimit (0.0f, 1.0f, sound.morph);
    sound.slope = juce::jlimit (0, 1, sound.slope);
    sound.drive = juce::jlimit (0.0f, 1.0f, sound.drive);
    sound.keyTrack = juce::jlimit (0.0f, 1.0f, sound.keyTrack);
    sound.velCutoff = juce::jlimit (0.0f, 1.0f, sound.velCutoff);
    sound.velAmp = juce::jlimit (0.0f, 1.0f, sound.velAmp);
    sound.fAttack = juce::jlimit (0.001f, 2.0f, sound.fAttack);
    sound.fDecay = juce::jlimit (0.001f, 2.0f, sound.fDecay);
    sound.fSustain = juce::jlimit (0.0f, 1.0f, sound.fSustain);
    sound.fRelease = juce::jlimit (0.001f, 3.0f, sound.fRelease);
    sound.glide = juce::jlimit (0.0f, 1.0f, sound.glide);
    sound.sub = juce::jlimit (0.0f, 1.0f, sound.sub);
    sound.pulseWidth = juce::jlimit (0.05f, 0.95f, sound.pulseWidth);
    sound.spread = juce::jlimit (0.0f, 1.0f, sound.spread);
    sound.width = juce::jlimit (0.0f, 1.0f, sound.width);
    sound.lfoShape = juce::jlimit (0, 4, sound.lfoShape);
    sound.lfoRate = juce::jlimit (0.05f, 20.0f, sound.lfoRate);
    sound.lfoDepth = juce::jlimit (0.0f, 1.0f, sound.lfoDepth);
    sound.lfoTarget = juce::jlimit (0, 3, sound.lfoTarget);
    // The 101 or Mega. Patches from the old two-oscillator synth load on the 101.
    sound.model = sound.model == 2 ? 2 : 1;
    sound.sh = Sh101::sanitize (sound.sh);
    sound.mega = Mega::sanitize (sound.mega);
    return sound;
}

KeyboardSynth::Patch factoryPatch (int index)
{
    KeyboardSynth::Patch sound;
    sound.model = 0;
    sound.engine = 8;
    sound.harmonics = 0.5f;
    sound.timbre = 0.5f;
    sound.morph = 0.45f;
    sound.tone = true;

    // Envelope times are the times shown in the panel: attack to full, decay and release to near silence.
    auto shape = [&sound] (KeyboardSynth::Oscillator a, KeyboardSynth::Oscillator b,
                           float cutoff, float resonance, float filterEnv,
                           float attack, float decay, float sustain, float release)
    {
        sound.a = a;
        sound.b = b;
        sound.cutoff = cutoff;
        sound.resonance = resonance;
        sound.filterEnv = filterEnv;
        sound.attack = attack;
        sound.decay = decay;
        sound.sustain = sustain;
        sound.release = release;
        sound.fAttack = attack;
        sound.fDecay = decay;
        sound.fSustain = sustain;
        sound.fRelease = release;
    };

    switch (index)
    {
        case 1: // Soft electric piano: sine body, a quiet octave triangle for the tine, velocity opens the tone.
            shape ({ 1, 0, 1.0f, 0.0f }, { 2, 12, 0.22f, 3.0f }, 2600.0f, 0.0f, 0.45f, 0.002f, 1.6f, 0.2f, 0.5f);
            break;

        case 2: // Mono bass: saw an octave down with a sub sine, a short filter snap on every note.
            shape ({ 3, -12, 1.0f, 0.0f }, { 1, -24, 0.55f, 0.0f }, 260.0f, 0.32f, 0.6f, 0.002f, 0.25f, 0.45f, 0.12f);
            sound.polyphony = 1;
            sound.slope = 1;
            sound.fDecay = 0.22f;
            sound.fSustain = 0.1f;
            sound.drive = 0.25f;
            sound.glide = 0.04f;
            sound.velCutoff = 0.4f;
            break;

        case 3: // Bell: an inharmonic sine pair that rings out.
            shape ({ 1, 0, 1.0f, 0.0f }, { 1, 18, 0.6f, 9.0f }, 14000.0f, 0.0f, 0.0f, 0.001f, 2.0f, 0.0f, 2.4f);
            break;

        case 4: // Organ: a triangle rank plus a quiet square a twelfth above. Starts and stops at once.
            shape ({ 2, 0, 1.0f, -4.0f }, { 4, 19, 0.18f, 4.0f }, 7000.0f, 0.0f, 0.0f, 0.003f, 0.05f, 1.0f, 0.06f);
            break;

        case 5: // Pad: two detuned saws, four voice unison, slow swell.
            shape ({ 3, 0, 1.0f, -8.0f }, { 3, 0, 0.8f, 8.0f }, 1500.0f, 0.15f, 0.25f, 0.7f, 1.2f, 0.85f, 1.6f);
            sound.unison = 4;
            sound.width = 0.9f;
            sound.lfoTarget = 1;
            sound.lfoRate = 0.3f;
            sound.lfoDepth = 0.12f;
            break;

        case 6: // Pluck: dark saw and octave square with a fast filter envelope and no sustain.
            shape ({ 3, 0, 1.0f, 0.0f }, { 4, 12, 0.3f, 0.0f }, 500.0f, 0.28f, 0.85f, 0.001f, 0.45f, 0.0f, 0.35f);
            sound.fDecay = 0.25f;
            sound.slope = 1;
            sound.keyTrack = 0.5f;
            sound.velCutoff = 0.5f;
            break;

        case 7: // Mono lead: saw and slightly detuned square, two voice unison.
            shape ({ 3, 0, 1.0f, 0.0f }, { 4, 0, 0.55f, 6.0f }, 2800.0f, 0.3f, 0.3f, 0.004f, 0.3f, 0.85f, 0.18f);
            sound.unison = 2;
            sound.polyphony = 1;
            sound.glide = 0.08f;
            sound.lfoTarget = 0;
            sound.lfoRate = 5.5f;
            sound.lfoDepth = 0.06f;
            sound.keyTrack = 0.5f;
            break;

        case 8: // Brass: the filter opens with a slow attack, like breath building.
            shape ({ 3, 0, 1.0f, 0.0f }, { 3, 0, 0.75f, 6.0f }, 650.0f, 0.12f, 0.6f, 0.06f, 0.6f, 0.7f, 0.25f);
            sound.fAttack = 0.12f;
            sound.velCutoff = 0.6f;
            sound.keyTrack = 0.4f;
            break;

        case 9: // Strings: soft saw ensemble with an octave layer.
            shape ({ 3, 0, 1.0f, -5.0f }, { 3, 12, 0.4f, 6.0f }, 4000.0f, 0.05f, 0.1f, 0.35f, 0.8f, 0.9f, 1.0f);
            sound.unison = 4;
            sound.width = 0.8f;
            break;

        case 10: // Sub bass: a clean sine an octave down with a little triangle so it shows on small speakers.
            shape ({ 1, -12, 1.0f, 0.0f }, { 2, 0, 0.18f, 0.0f }, 1200.0f, 0.0f, 0.0f, 0.003f, 0.3f, 0.9f, 0.12f);
            sound.polyphony = 1;
            break;

        case 11: // Vocoder carrier: bright saw and square with a breath of noise, open filter and full sustain.
            shape ({ 3, 0, 1.0f, 0.0f }, { 4, -12, 0.5f, 0.0f }, 14000.0f, 0.0f, 0.0f, 0.005f, 0.2f, 1.0f, 0.25f);
            sound.noise = 0.04f;
            sound.unison = 2;
            break;

        default: // Init keeps the struct defaults.
            break;
    }

    return sanitizePatch (sound);
}

KeyboardSynth::Patch factoryForTone (const juce::String& name)
{
    if (name == "bass")
        return factoryPatch (2);

    if (name == "bell")
        return factoryPatch (3);

    if (name == "organ")
        return factoryPatch (4);

    if (name == "piano")
        return factoryPatch (1);

    if (name == "sample")
    {
        auto sound = factoryPatch (0);
        sound.tone = false;
        sound.a.shape = 0;
        sound.b.shape = 0;
        sound.a.level = 0.0f;
        sound.b.level = 0.0f;
        sound.sampleLevel = 1.0f;
        return sound;
    }

    return factoryPatch (0);
}

juce::var oscToVar (const KeyboardSynth::Oscillator& osc)
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("shape", osc.shape);
    object->setProperty ("semi", osc.semi);
    object->setProperty ("level", osc.level);
    object->setProperty ("detune", osc.detune);
    return juce::var (object);
}

KeyboardSynth::Oscillator oscFromVar (const juce::var& value, const KeyboardSynth::Oscillator& fallback)
{
    const auto* object = value.getDynamicObject();

    if (object == nullptr)
        return fallback;

    KeyboardSynth::Oscillator osc = fallback;

    if (object->hasProperty ("shape"))
        osc.shape = (int) object->getProperty ("shape");

    if (object->hasProperty ("semi"))
        osc.semi = (int) object->getProperty ("semi");
    else if (object->hasProperty ("oct"))
        osc.semi = (int) object->getProperty ("oct") * 12;

    if (object->hasProperty ("level"))
        osc.level = (float) (double) object->getProperty ("level");

    if (object->hasProperty ("detune"))
        osc.detune = (float) (double) object->getProperty ("detune");

    return osc;
}

juce::var patchToVar (const KeyboardSynth::Patch& sound)
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("a", oscToVar (sound.a));
    object->setProperty ("b", oscToVar (sound.b));
    object->setProperty ("cutoff", sound.cutoff);
    object->setProperty ("resonance", sound.resonance);
    object->setProperty ("filterEnv", sound.filterEnv);
    object->setProperty ("filter", sound.filter);
    object->setProperty ("unison", sound.unison);
    object->setProperty ("polyphony", sound.polyphony);
    object->setProperty ("noise", sound.noise);
    object->setProperty ("attack", sound.attack);
    object->setProperty ("decay", sound.decay);
    object->setProperty ("sustain", sound.sustain);
    object->setProperty ("release", sound.release);
    object->setProperty ("sampleLevel", sound.sampleLevel);
    object->setProperty ("sampleStart", sound.sampleStart);
    object->setProperty ("sampleLoop", sound.sampleLoop);
    object->setProperty ("tune", sound.tune);
    object->setProperty ("engine", sound.engine);
    object->setProperty ("harmonics", sound.harmonics);
    object->setProperty ("timbre", sound.timbre);
    object->setProperty ("morph", sound.morph);
    object->setProperty ("tone", sound.tone);
    object->setProperty ("slope", sound.slope);
    object->setProperty ("drive", sound.drive);
    object->setProperty ("keyTrack", sound.keyTrack);
    object->setProperty ("velCutoff", sound.velCutoff);
    object->setProperty ("velAmp", sound.velAmp);
    object->setProperty ("fAttack", sound.fAttack);
    object->setProperty ("fDecay", sound.fDecay);
    object->setProperty ("fSustain", sound.fSustain);
    object->setProperty ("fRelease", sound.fRelease);
    object->setProperty ("glide", sound.glide);
    object->setProperty ("sub", sound.sub);
    object->setProperty ("pulseWidth", sound.pulseWidth);
    object->setProperty ("spread", sound.spread);
    object->setProperty ("width", sound.width);
    object->setProperty ("lfoShape", sound.lfoShape);
    object->setProperty ("lfoRate", sound.lfoRate);
    object->setProperty ("lfoDepth", sound.lfoDepth);
    object->setProperty ("lfoTarget", sound.lfoTarget);
    object->setProperty ("model", sound.model);
    object->setProperty ("sh101", Sh101::toVar (sound.sh));
    object->setProperty ("mega", Mega::toVar (sound.mega));
    return juce::var (object);
}

KeyboardSynth::Patch patchFromVar (const juce::var& value, const KeyboardSynth::Patch& fallback)
{
    const auto* object = value.getDynamicObject();

    if (object == nullptr)
        return fallback;

    auto sound = fallback;
    sound.a = oscFromVar (object->getProperty ("a"), sound.a);
    sound.b = oscFromVar (object->getProperty ("b"), sound.b);

    if (object->hasProperty ("cutoff"))
        sound.cutoff = (float) (double) object->getProperty ("cutoff");

    if (object->hasProperty ("resonance"))
        sound.resonance = (float) (double) object->getProperty ("resonance");

    sound.filterEnv = object->hasProperty ("filterEnv") ? (float) (double) object->getProperty ("filterEnv") : 0.0f;
    sound.filter = 0;
    sound.unison = 1;

    if (object->hasProperty ("filter"))
        sound.filter = (int) object->getProperty ("filter");

    if (object->hasProperty ("unison"))
        sound.unison = (int) object->getProperty ("unison");

    sound.polyphony = 16;

    if (object->hasProperty ("polyphony"))
        sound.polyphony = (int) object->getProperty ("polyphony");

    if (object->hasProperty ("noise"))
        sound.noise = (float) (double) object->getProperty ("noise");

    if (object->hasProperty ("attack"))
        sound.attack = (float) (double) object->getProperty ("attack");

    if (object->hasProperty ("decay"))
        sound.decay = (float) (double) object->getProperty ("decay");

    if (object->hasProperty ("sustain"))
        sound.sustain = (float) (double) object->getProperty ("sustain");

    if (object->hasProperty ("release"))
        sound.release = (float) (double) object->getProperty ("release");

    if (object->hasProperty ("sampleLevel"))
        sound.sampleLevel = (float) (double) object->getProperty ("sampleLevel");

    if (object->hasProperty ("sampleStart"))
        sound.sampleStart = (float) (double) object->getProperty ("sampleStart");

    if (object->hasProperty ("sampleLoop"))
        sound.sampleLoop = (bool) object->getProperty ("sampleLoop");

    if (object->hasProperty ("tune"))
        sound.tune = (int) object->getProperty ("tune");

    if (object->hasProperty ("engine"))
        sound.engine = (int) object->getProperty ("engine");

    if (object->hasProperty ("harmonics"))
        sound.harmonics = (float) (double) object->getProperty ("harmonics");

    if (object->hasProperty ("timbre"))
        sound.timbre = (float) (double) object->getProperty ("timbre");

    if (object->hasProperty ("morph"))
        sound.morph = (float) (double) object->getProperty ("morph");

    if (object->hasProperty ("tone"))
        sound.tone = (bool) object->getProperty ("tone");

    // Sounds saved before these controls get the settings that play them as they were:
    // the filter followed the level envelope, and nothing else was there.
    const KeyboardSynth::Patch plain;
    const auto number = [object] (const char* key, float fallbackValue)
    {
        return object->hasProperty (key) ? (float) (double) object->getProperty (key) : fallbackValue;
    };
    const auto whole = [object] (const char* key, int fallbackValue)
    {
        return object->hasProperty (key) ? (int) object->getProperty (key) : fallbackValue;
    };
    sound.slope = whole ("slope", plain.slope);
    sound.drive = number ("drive", plain.drive);
    sound.keyTrack = number ("keyTrack", plain.keyTrack);
    sound.velCutoff = number ("velCutoff", plain.velCutoff);
    sound.velAmp = number ("velAmp", plain.velAmp);
    sound.fAttack = number ("fAttack", sound.attack);
    sound.fDecay = number ("fDecay", sound.decay);
    sound.fSustain = number ("fSustain", sound.sustain);
    sound.fRelease = number ("fRelease", sound.release);
    sound.glide = number ("glide", plain.glide);
    sound.sub = number ("sub", plain.sub);
    sound.pulseWidth = number ("pulseWidth", plain.pulseWidth);
    sound.spread = number ("spread", plain.spread);
    sound.width = number ("width", object->hasProperty ("spread") ? plain.width : 0.0f);
    sound.lfoShape = whole ("lfoShape", plain.lfoShape);
    sound.lfoRate = number ("lfoRate", plain.lfoRate);
    sound.lfoDepth = number ("lfoDepth", plain.lfoDepth);
    sound.lfoTarget = whole ("lfoTarget", plain.lfoTarget);
    // Saved before the SH-101 engine: the classic engine, as it was.
    sound.model = whole ("model", 0);
    sound.sh = Sh101::fromVar (object->getProperty ("sh101"), plain.sh);
    sound.mega = Mega::fromVar (object->getProperty ("mega"), plain.mega);
    return sanitizePatch (sound);
}

bool samePatch (const KeyboardSynth::Patch& left, const KeyboardSynth::Patch& right)
{
    const auto near = [] (float a, float b) { return std::abs (a - b) < 0.0005f; };
    const auto sameOsc = [&] (const KeyboardSynth::Oscillator& a, const KeyboardSynth::Oscillator& b)
    {
        return a.shape == b.shape && a.semi == b.semi && near (a.level, b.level) && near (a.detune, b.detune);
    };

    return sameOsc (left.a, right.a) && sameOsc (left.b, right.b)
        && near (left.cutoff, right.cutoff) && near (left.resonance, right.resonance)
        && near (left.filterEnv, right.filterEnv)
        && left.filter == right.filter && left.unison == right.unison
        && left.polyphony == right.polyphony
        && near (left.noise, right.noise)
        && near (left.attack, right.attack) && near (left.decay, right.decay)
        && near (left.sustain, right.sustain) && near (left.release, right.release)
        && near (left.sampleLevel, right.sampleLevel) && near (left.sampleStart, right.sampleStart)
        && left.sampleLoop == right.sampleLoop && left.tune == right.tune
        && left.engine == right.engine && left.tone == right.tone
        && near (left.harmonics, right.harmonics) && near (left.timbre, right.timbre)
        && near (left.morph, right.morph)
        && left.slope == right.slope && near (left.drive, right.drive)
        && near (left.keyTrack, right.keyTrack) && near (left.velCutoff, right.velCutoff)
        && near (left.velAmp, right.velAmp)
        && near (left.fAttack, right.fAttack) && near (left.fDecay, right.fDecay)
        && near (left.fSustain, right.fSustain) && near (left.fRelease, right.fRelease)
        && near (left.glide, right.glide) && near (left.sub, right.sub)
        && near (left.pulseWidth, right.pulseWidth) && near (left.spread, right.spread)
        && near (left.width, right.width)
        && left.lfoShape == right.lfoShape && near (left.lfoRate, right.lfoRate)
        && near (left.lfoDepth, right.lfoDepth) && left.lfoTarget == right.lfoTarget
        && left.model == right.model && Sh101::same (left.sh, right.sh) && Mega::same (left.mega, right.mega);
}

juce::String safePresetName (juce::String name)
{
    name = name.retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 -_").trim();

    if (name.length() > 40)
        name = name.substring (0, 40);

    return name.trim();
}

class LevelDial : public juce::Component,
                    public juce::SettableTooltipClient,
                    public MidiMappable
{
public:
    KnobHand knobHand { *this };
    float midiValue() const override { return value; }
    void midiBegin() override { if (onBegin) onBegin(); }
    void midiMove (float normalised) override { setLevel (normalised, true); }
    void midiEnd() override { if (onCommit) onCommit(); }

    LevelDial()
    {
        setMouseClickGrabsKeyboardFocus (false);
        setRepaintsOnMouseActivity (true);
        setTooltip ("Volume. Drag up or down.");
    }

    void setLevel (float next, bool notify)
    {
        next = juce::jlimit (0.0f, 1.0f, next);

        if (std::abs (next - value) < 0.0005f)
            return;

        value = next;
        repaint();

        if (notify && onChange)
            onChange (value);
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat().reduced (1.0f);
        const float side = juce::jmin (area.getWidth(), area.getHeight());

        if (side < 8.0f)
            return;

        auto circle = juce::Rectangle<float> (side, side).withCentre (area.getCentre());
        FlatKnobLook look;
        look.hot = isMouseOverOrDragging();
        paintFlatKnob (g, circle, value, look);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        juce::ignoreUnused (event);

        if (onBegin)
            onBegin();

        // Volume moves only by dragging; a double-click leaves it.
        doubled = false;
        origin = value;
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (doubled)
            return;

        setLevel (origin - (float) event.getDistanceFromDragStartY() / 90.0f, true);
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        const int travel = juce::jmax (std::abs (event.getDistanceFromDragStartX()),
                                        std::abs (event.getDistanceFromDragStartY()));
        const auto now = juce::Time::getMillisecondCounter();
        const bool tap = travel < 8;

        if (doubled || event.getNumberOfClicks() >= 2)
        {
            doubled = false;
            lastClick = 0;
            return;
        }

        lastClick = tap ? now : 0;

        if (onCommit)
            onCommit();
    }

    std::function<void (float)> onChange;
    std::function<void()> onBegin;
    std::function<void()> onCommit;

private:
    float value = 0.75f;
    float origin = 0.75f;
    bool doubled = false;
    juce::uint32 lastClick = 0;
};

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

class DialogCloseButton : public juce::Button
{
public:
    DialogCloseButton() : juce::Button ("close")
    {
        setMouseClickGrabsKeyboardFocus (false);
        setTooltip ("Close");
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        if (highlighted || down)
        {
            g.setColour (juce::Colour (0xff1a1a1a));
            g.fillRect (getLocalBounds());
        }

        g.setColour (highlighted ? juce::Colours::white : juce::Colour (0xffe7e9ea));
        const float padX = (float) getWidth() * 0.36f;
        const float padY = (float) getHeight() * 0.34f;
        auto mark = getLocalBounds().toFloat().reduced (padX, padY);
        g.drawLine (mark.getX(), mark.getY(), mark.getRight(), mark.getBottom(), 1.3f);
        g.drawLine (mark.getRight(), mark.getY(), mark.getX(), mark.getBottom(), 1.3f);
    }
};

class PresetSaveDialog : public juce::TopLevelWindow
{
public:
    // The name typed, and which of the folders was chosen (0 when there is no list).
    std::function<bool (const juce::String&, int)> onSave;

    PresetSaveDialog (const juce::String& initial, const juce::String& titleIn = "Save patch",
                      const juce::String& prompt = "Name this synth sound.",
                      const juce::StringArray& folders = {}, int chosenFolder = 0)
        : juce::TopLevelWindow (titleIn, false), title (titleIn)
    {
        setOpaque (true);
        message.setText (prompt, juce::dontSendNotification);
        message.setFont (juce::Font (juce::FontOptions (13.0f)));
        message.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
        message.setJustificationType (juce::Justification::centredLeft);
        message.setInterceptsMouseClicks (false, false);

        editor.setMultiLine (false);
        editor.setReturnKeyStartsNewLine (false);
        editor.setSelectAllWhenFocused (true);
        editor.setFont (juce::Font (juce::FontOptions (14.0f)));
        editor.setColour (juce::TextEditor::backgroundColourId, juce::Colours::black);
        editor.setColour (juce::TextEditor::textColourId, juce::Colour (0xffe7e9ea));
        editor.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff6e7681));
        editor.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff9197a1));
        editor.setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff2e3438));
        editor.setColour (juce::CaretComponent::caretColourId, juce::Colour (0xffe7e9ea));
        editor.setText (initial);
        editor.onReturnKey = [this] { trySave(); };
        editor.onEscapeKey = [this] { finish (0); };

        styleKeyButton (saveButton);
        styleKeyButton (cancelButton);
        saveButton.setButtonText ("Save");
        cancelButton.setButtonText ("Cancel");
        saveButton.onClick = [this] { trySave(); };
        cancelButton.onClick = [this] { finish (0); };
        closeButton.onClick = [this] { finish (0); };

        addAndMakeVisible (message);
        addAndMakeVisible (editor);
        addAndMakeVisible (saveButton);
        addAndMakeVisible (cancelButton);
        addAndMakeVisible (closeButton);

        if (! folders.isEmpty())
        {
            for (int index = 0; index < folders.size(); ++index)
                folderBox.addItem (folders[index], index + 1);

            folderBox.setSelectedId (juce::jlimit (0, folders.size() - 1, chosenFolder) + 1, juce::dontSendNotification);
            folderBox.setMouseClickGrabsKeyboardFocus (false);
            addAndMakeVisible (folderBox);
        }

        setSize (380, folders.isEmpty() ? 168 : 206);
    }

    void focusEditor() { editor.grabKeyboardFocus(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0c0c0c));
        g.setColour (juce::Colours::black);
        g.fillRect (0, 0, getWidth(), 32);
        g.setColour (juce::Colour (0xff22282a));
        g.fillRect (0, 31, getWidth(), 1);
        g.setColour (juce::Colour (0xffe7e9ea));
        g.setFont (juce::Font (juce::FontOptions (14.5f)));
        g.drawText (title, 14, 0, getWidth() - 48, 32, juce::Justification::centredLeft, true);
        g.setColour (juce::Colour (0xff6e7681));
        g.drawRect (getLocalBounds());
    }

    void resized() override
    {
        closeButton.setBounds (getWidth() - 32, 0, 32, 32);
        auto area = getLocalBounds();
        area.removeFromTop (32);
        area = area.reduced (16, 12);
        message.setBounds (area.removeFromTop (22));
        area.removeFromTop (8);
        editor.setBounds (area.removeFromTop (28));

        if (folderBox.isVisible())
        {
            area.removeFromTop (10);
            folderBox.setBounds (area.removeFromTop (28));
        }

        area.removeFromTop (14);
        auto buttons = area.removeFromTop (28);
        cancelButton.setBounds (buttons.removeFromRight (84));
        buttons.removeFromRight (8);
        saveButton.setBounds (buttons.removeFromRight (84));
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            finish (0);
            return true;
        }

        if (key == juce::KeyPress::returnKey)
        {
            trySave();
            return true;
        }

        return false;
    }

    void userTriedToCloseWindow() override { finish (0); }

    int getDesktopWindowStyleFlags() const override
    {
        return juce::ComponentPeer::windowHasDropShadow
             | juce::ComponentPeer::windowIsTemporary;
    }

private:
    void trySave()
    {
        if (onSave && onSave (editor.getText(), juce::jmax (0, folderBox.getSelectedId() - 1)))
            finish (1);
    }

    void finish (int result)
    {
        if (closed)
            return;

        closed = true;
        exitModalState (result);
    }

    juce::String title;
    juce::Label message;
    juce::TextEditor editor;
    juce::ComboBox folderBox;
    juce::TextButton saveButton, cancelButton;
    DialogCloseButton closeButton;
    bool closed = false;
};

class KeyboardSynth::KeysPanel : public juce::Component,
                                 public juce::FileDragAndDropTarget,
                                 public juce::DragAndDropTarget
{
public:
    explicit KeysPanel (KeyboardSynth& ownerIn) : owner (ownerIn)
    {
        setOpaque (true);
        styleKeyButton (previous);
        styleKeyButton (next);
        previous.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbc")));
        next.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb2")));
        previous.onClick = [this] { owner.setOctave (owner.getOctave() - 1); refreshTone(); };
        next.onClick = [this] { owner.setOctave (owner.getOctave() + 1); refreshTone(); };
        previous.setTooltip ("Move the keyboard down one octave.");
        next.setTooltip ("Move the keyboard up one octave.");
        presetBox.setTooltip ("Patches: Init, then a folder for each kind of sound with the built-in sounds and your own. The bottom of the list exports, imports, and manages the patch folder.");
        presetBox.setTextWhenNothingSelected ("Custom");
        presetBox.setMouseClickGrabsKeyboardFocus (false);
        presetBox.onChange = [this]
        {
            if (quiet)
                return;

            const int id = presetBox.getSelectedId();

            if (id >= actionId)
            {
                // A command, not a sound: put the shown patch back, then do it.
                quiet = true;
                presetBox.setSelectedId (shownId, juce::dontSendNotification);
                quiet = false;
                runAction (id);
                return;
            }

            owner.beginEdit();

            if (id >= factoryId && id < factoryId + factoryCount())
            {
                const int which = id - factoryId;
                auto sound = owner.getPatch();
                sound.model = model();

                if (sound.model == 2)
                    sound.mega = Mega::preset (which);
                else
                    sound.sh = Sh101::preset (which);
                chosenFactory = which;
                chosenFile = juce::File();
                owner.setLivePatch (sound);

                // Init opens the keyboard on C2. keyStart is (octave + 1) * 12.
                if (which == 0)
                    owner.setOctave (2);
            }
            else if (id >= fileId && juce::isPositiveAndBelow (id - fileId, (int) menuFiles.size()))
            {
                const auto file = menuFiles[(size_t) (id - fileId)];

                if (owner.readPatchFile (file))
                {
                    chosenFile = file;
                    chosenFactory = -1;
                }
            }

            owner.endEdit();
            owner.saveRoll();
            rememberChoice();
            refreshTone();
        };
        styleKeyButton (saveButton);
        styleKeyButton (deleteButton);
        saveButton.setButtonText ("Save");
        deleteButton.setButtonText ("Del");
        saveButton.setTooltip ("Save this sound as a patch, in the folder you pick.");
        deleteButton.setTooltip ("Delete the selected patch file. Built-in sounds stay.");
        saveButton.onClick = [this] { savePatch(); };
        styleKeyButton (patchUp);
        styleKeyButton (patchDown);
        patchUp.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb2")));
        patchDown.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbc")));
        patchUp.setTooltip ("The patch above in the list.");
        patchDown.setTooltip ("The patch below in the list.");
        patchUp.onClick = [this] { stepPatch (-1); };
        patchDown.onClick = [this] { stepPatch (1); };
        deleteButton.onClick = [this]
        {
            if (! chosenFile.existsAsFile())
                return;

            const auto name = chosenFile.getFileNameWithoutExtension();
            chosenFile.deleteFile();
            chosenFile = juce::File();

            if (owner.onStatus)
                owner.onStatus ("Deleted " + name + ".");

            refreshTone();
        };

        addAndMakeVisible (previous);
        addAndMakeVisible (next);
        addAndMakeVisible (presetBox);
        addAndMakeVisible (patchUp);
        addAndMakeVisible (patchDown);
        addAndMakeVisible (saveButton);
        addAndMakeVisible (deleteButton);
        octaveLabel.setJustificationType (juce::Justification::centred);
        octaveLabel.setFont (juce::FontOptions (15.0f));
        octaveLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
        octaveLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        octaveLabel.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (octaveLabel);
        level.onBegin = [this] { owner.beginEdit(); };
        level.onChange = [this] (float value) { owner.setLevel (value); };
        level.onCommit = [this] { owner.endEdit(); };

        addAndMakeVisible (panel);
        panel.onBegin = [this] { owner.beginEdit(); };
        panel.onChange = [this] (const Sh101::Settings& settings)
        {
            auto sound = owner.getPatch();
            sound.sh = settings;
            sound.model = 1;
            owner.setLivePatch (sound);
            soundEdited();
        };
        panel.onEnd = [this] { owner.endEdit(); owner.saveRoll(); };

        addChildComponent (megaPanel);
        megaPanel.onBegin = [this] { owner.beginEdit(); };
        megaPanel.onChange = [this] (const Mega::Settings& settings)
        {
            auto sound = owner.getPatch();
            sound.mega = settings;
            sound.model = 2;
            owner.setLivePatch (sound);
            soundEdited();
        };
        megaPanel.onEnd = [this] { owner.endEdit(); owner.saveRoll(); };

        // Which synth plays: the 101, or Mega. Each keeps its own sound and patches.
        for (auto* button : { &engine101, &engineMega })
        {
            styleKeyButton (*button);
            button->setClickingTogglesState (false);
            addAndMakeVisible (*button);
        }

        engine101.setButtonText ("101");
        engineMega.setButtonText ("Mega");
        engine101.setTooltip ("The 101: an analog mono synth with a resonant filter, made polyphonic.");
        engineMega.setTooltip ("Mega: a four-operator FM synth on the chip of the 16-bit consoles of the early 90s.");
        engine101.onClick = [this] { chooseEngine (1); };
        engineMega.onClick = [this] { chooseEngine (2); };

        pitchWheel.springs = true;
        pitchWheel.setTooltip ("Pitch wheel. Drag up or down to bend; it springs back when let go. The Bender section sets how far.");
        pitchWheel.get = [this] { return 0.5f + 0.5f * owner.getBend(); };
        pitchWheel.set = [this] (float value) { owner.setBend (value * 2.0f - 1.0f); };
        modWheel.setTooltip ("Mod wheel. Adds LFO vibrato; the Bender section's Mod sets how much at full. Double-click returns it to 0.");
        modWheel.get = [this] { return owner.getModWheel(); };
        modWheel.set = [this] (float value) { owner.setModWheel (value); };
        addAndMakeVisible (pitchWheel);
        addAndMakeVisible (modWheel);
        refreshTone();
    }

    void refreshTone()
    {
        quiet = true;
        const auto sound = owner.getPatch();
        octaveLabel.setText (owner.midiNoteName (owner.keyStart()), juce::dontSendNotification);
        owner.preparePatchRoot();
        const auto root = owner.patchRoot();

        // A session or undo can bring in another sound; the patch shown must still be it.
        if (chosenFactory >= 0 && ! factoryMatches (chosenFactory, sound))
            chosenFactory = -1;

        if (chosenFile != juce::File() && ! fileMatches (chosenFile, sound))
            chosenFile = juce::File();

        if (chosenFactory < 0 && chosenFile == juce::File())
            resolveChoice (sound);

        menuFiles.clear();
        presetBox.clear (juce::dontSendNotification);
        auto* menu = presetBox.getRootMenu();
        menu->addItem (factoryId, "Init");

        // The starting folders first, each with its built-in sounds, then any other folders.
        juce::StringArray placed;

        for (int folder = 0; folder < folderCount(); ++folder)
        {
            juce::PopupMenu sub;

            for (int index = 0; index < factoryCount(); ++index)
                if (factoryFolder (index) == folder)
                    sub.addItem (factoryId + index, factoryName (index));

            // Your own patches and folders follow the built-in sounds.
            const auto dir = root.getChildFile (folderName (folder));

            if (dir.isDirectory() && dir.getNumberOfChildFiles (juce::File::findFilesAndDirectories) > 0)
            {
                sub.addSeparator();
                addFolderItems (sub, dir);
            }

            menu->addSubMenu (folderName (folder), sub);
            placed.add (folderName (folder));
        }

        if (root.isDirectory())
        {
            auto dirs = root.findChildFiles (juce::File::findDirectories, false);
            std::sort (dirs.begin(), dirs.end(), [] (const juce::File& x, const juce::File& y)
            {
                return x.getFileName().compareNatural (y.getFileName()) < 0;
            });

            for (const auto& dir : dirs)
            {
                if (placed.contains (dir.getFileName(), true))
                    continue;

                juce::PopupMenu sub;
                addFolderItems (sub, dir);

                if (sub.getNumItems() == 0)
                    sub.addItem (-1, "(empty)", false);

                menu->addSubMenu (dir.getFileName(), sub);
            }

            // Patches saved straight into the patch folder.
            addPatchFiles (*menu, root);
        }

        menu->addSeparator();
        menu->addItem (actionId + 0, "Export patch...");
        menu->addItem (actionId + 1, "Import patches...");
        menu->addItem (actionId + 2, "New folder...");
        menu->addItem (actionId + 6, "Delete folder...", hasRemovableFolders());
        menu->addItem (actionId + 3, "Show patch folder");
        menu->addItem (actionId + 4, "Choose patch folder...");
        menu->addItem (actionId + 5, "Use the default patch folder", owner.hasCustomPatchRoot());

        shownId = 0;

        if (chosenFactory >= 0)
            shownId = factoryId + chosenFactory;

        for (size_t index = 0; index < menuFiles.size(); ++index)
            if (menuFiles[index] == chosenFile)
                shownId = fileId + (int) index;

        presetBox.setSelectedId (shownId, juce::dontSendNotification);
        deleteButton.setEnabled (chosenFile.existsAsFile());
        panel.setSettings (sound.sh);
        megaPanel.setSettings (sound.mega);
        panel.setVisible (sound.model != 2);
        megaPanel.setVisible (sound.model == 2);
        engine101.setToggleState (sound.model != 2, juce::dontSendNotification);
        engineMega.setToggleState (sound.model == 2, juce::dontSendNotification);
        quiet = false;
        repaint();
    }

    // Moves to the patch above or below in the list, in the menu's own order (Init, each
    // folder's built-in sounds and files, then other folders), wrapping at the ends.
    void stepPatch (int direction)
    {
        std::vector<int> ids;

        for (juce::PopupMenu::MenuItemIterator it (*presetBox.getRootMenu(), true); it.next();)
        {
            const auto& item = it.getItem();

            if (item.itemID >= factoryId && item.itemID < actionId && item.isEnabled && item.subMenu == nullptr)
                ids.push_back (item.itemID);
        }

        if (ids.empty())
            return;

        const auto at = std::find (ids.begin(), ids.end(), shownId);
        int index = 0;

        if (at == ids.end())
            index = direction > 0 ? 0 : (int) ids.size() - 1;
        else
            index = ((int) (at - ids.begin()) + direction + (int) ids.size()) % (int) ids.size();

        presetBox.setSelectedId (ids[(size_t) index], juce::sendNotificationSync);
    }

    // The patch last picked is kept in the app's data folder, so the menu shows it again
    // next time (or after a session loads) while the sound is still that patch.
    juce::File choiceFile() const
    {
        return owner.storage.getChildFile (model() == 2 ? "mega-patch-choice.txt" : "synth-patch-choice.txt");
    }

    // The engine playing, and its built-in sounds and starting folders.
    int model() const { return owner.getPatch().model == 2 ? 2 : 1; }
    int factoryCount() const { return model() == 2 ? Mega::presetCount : Sh101::presetCount; }
    juce::String factoryName (int index) const { return model() == 2 ? Mega::presetName (index) : Sh101::presetNames[index]; }
    int factoryFolder (int index) const { return model() == 2 ? Mega::presetFolder (index) : Sh101::presetFolder[index]; }
    int folderCount() const { return model() == 2 ? Mega::folderCount : Sh101::folderCount; }
    juce::String folderName (int index) const { return model() == 2 ? Mega::folderNames[index] : Sh101::folderNames[index]; }

    static bool sameSound (const Patch& a, const Patch& b)
    {
        if (a.model != b.model)
            return false;

        return a.model == 2 ? Mega::same (a.mega, b.mega) : Sh101::same (a.sh, b.sh);
    }

    bool factoryMatches (int index, const Patch& sound) const
    {
        if (! juce::isPositiveAndBelow (index, factoryCount()))
            return false;

        return sound.model == 2 ? Mega::same (Mega::preset (index), sound.mega) : Sh101::same (Sh101::preset (index), sound.sh);
    }

    // Any edit makes the sound Custom: no patch is shown until one is picked or saved.
    void soundEdited()
    {
        if (chosenFactory < 0 && chosenFile == juce::File())
            return;

        chosenFactory = -1;
        chosenFile = juce::File();
        rememberChoice();
        shownId = 0;
        quiet = true;
        presetBox.setSelectedId (0, juce::dontSendNotification);
        deleteButton.setEnabled (false);
        quiet = false;
    }

    void chooseEngine (int which)
    {
        if (model() == which)
        {
            refreshTone();
            return;
        }

        owner.beginEdit();
        auto sound = owner.getPatch();
        sound.model = which;
        owner.setLivePatch (sound);
        owner.endEdit();
        owner.saveRoll();
        chosenFactory = -1;
        chosenFile = juce::File();
        refreshTone();

        if (owner.onStatus)
            owner.onStatus (which == 2 ? "Mega: the FM synth. Its own patches are in the list." : "101: the analog synth.");
    }

    void rememberChoice()
    {
        if (owner.storage == juce::File())
            return;

        if (chosenFactory >= 0)
            choiceFile().replaceWithText ("factory:" + juce::String (chosenFactory));
        else if (chosenFile != juce::File())
            choiceFile().replaceWithText ("file:" + chosenFile.getFullPathName());
        else
            choiceFile().replaceWithText ({});
    }

    bool fileMatches (const juce::File& file, const Patch& current) const
    {
        if (! file.existsAsFile())
            return false;

        const auto parsed = juce::JSON::parse (file);
        const auto* object = parsed.getDynamicObject();
        return object != nullptr && object->hasProperty ("patch")
            && sameSound (patchFromVar (object->getProperty ("patch"), owner.getPatch()), current);
    }

    // Which patch the sound is: the one remembered if it still matches, else a built-in
    // sound it matches exactly (a fresh start is Init), else none, which shows Custom.
    void resolveChoice (const Patch& current)
    {
        const auto stored = owner.storage != juce::File() ? choiceFile().loadFileAsString().trim() : juce::String();

        if (stored.startsWith ("file:"))
        {
            const juce::File file (stored.fromFirstOccurrenceOf ("file:", false, false));

            if (fileMatches (file, current))
            {
                chosenFile = file;
                return;
            }
        }

        if (stored.startsWith ("factory:"))
        {
            const int index = stored.fromFirstOccurrenceOf ("factory:", false, false).getIntValue();

            if (factoryMatches (index, current))
            {
                chosenFactory = index;
                return;
            }
        }

        for (int index = 0; index < factoryCount(); ++index)
            if (factoryMatches (index, current))
            {
                chosenFactory = index;
                return;
            }
    }

    // Folders that can go: any folder the person made. The five starting folders come
    // back on their own, so they stay.
    bool isStartingFolder (const juce::File& dir) const
    {
        if (dir.getParentDirectory() != owner.patchRoot())
            return false;

        for (int index = 0; index < folderCount(); ++index)
            if (dir.getFileName() == folderName (index))
                return true;

        return false;
    }

    bool hasRemovableFolders()
    {
        juce::StringArray names;
        juce::Array<juce::File> dirs;
        collectFolders (owner.patchRoot(), {}, names, dirs);

        for (const auto& dir : dirs)
            if (! isStartingFolder (dir))
                return true;

        return false;
    }

    void deleteFolder()
    {
        juce::StringArray names;
        juce::Array<juce::File> dirs;
        collectFolders (owner.patchRoot(), {}, names, dirs);
        juce::PopupMenu menu;
        menu.setLookAndFeel (&getLookAndFeel());
        menu.addSectionHeader ("Delete which folder?");
        juce::Array<juce::File> choices;

        for (int index = 0; index < dirs.size(); ++index)
        {
            if (isStartingFolder (dirs[index]))
                continue;

            choices.add (dirs[index]);
            menu.addItem (choices.size(), names[index]);
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetBox),
                            [safe = juce::Component::SafePointer<KeysPanel> (this), choices] (int picked)
        {
            if (safe == nullptr || picked <= 0 || picked > choices.size())
                return;

            const auto folder = choices[picked - 1];
            const int patches = folder.findChildFiles (juce::File::findFiles, true, juce::String ("*") + patchExtension + ";*.json").size();
            juce::PopupMenu confirm;
            confirm.setLookAndFeel (&safe->getLookAndFeel());
            confirm.addSectionHeader ("Delete " + folder.getFileName()
                                      + (patches > 0 ? " and its " + juce::String (patches) + (patches == 1 ? " patch?" : " patches?") : "?"));
            confirm.addItem (1, "Delete (goes to the Recycle Bin)");
            confirm.addItem (2, "Cancel");
            confirm.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&safe->presetBox),
                                   [safe, folder] (int answer)
            {
                if (safe == nullptr || answer != 1)
                    return;

                const bool gone = folder.moveToTrash() || folder.deleteRecursively();

                if (gone && safe->chosenFile.isAChildOf (folder))
                {
                    safe->chosenFile = juce::File();
                    safe->rememberChoice();
                }

                safe->refreshTone();

                if (safe->owner.onStatus)
                    safe->owner.onStatus (gone ? "Deleted the folder " + folder.getFileName() + "."
                                               : "Could not delete " + folder.getFileName() + ".");
            });
        });
    }

    // A folder's sub-folders, each its own sub-menu, then its patches.
    void addFolderItems (juce::PopupMenu& menu, const juce::File& dir)
    {
        if (! dir.isDirectory())
            return;

        auto dirs = dir.findChildFiles (juce::File::findDirectories, false);
        std::sort (dirs.begin(), dirs.end(), [] (const juce::File& x, const juce::File& y)
        {
            return x.getFileName().compareNatural (y.getFileName()) < 0;
        });

        for (const auto& child : dirs)
        {
            juce::PopupMenu sub;
            addFolderItems (sub, child);

            if (sub.getNumItems() == 0)
                sub.addItem (-1, "(empty)", false);

            menu.addSubMenu (child.getFileName(), sub);
        }

        addPatchFiles (menu, dir);
    }

    void addPatchFiles (juce::PopupMenu& menu, const juce::File& dir)
    {
        auto files = dir.findChildFiles (juce::File::findFiles, false, juce::String ("*") + patchExtension + ";*.json");
        std::sort (files.begin(), files.end(), [] (const juce::File& x, const juce::File& y)
        {
            return x.getFileName().compareNatural (y.getFileName()) < 0;
        });

        for (const auto& file : files)
        {
            if (menuFiles.size() >= 4000)
                return;

            menu.addItem (fileId + (int) menuFiles.size(), file.getFileNameWithoutExtension());
            menuFiles.push_back (file);
        }
    }

    // Every folder in the library, for the Save and New folder dialogs.
    void collectFolders (const juce::File& dir, const juce::String& prefix, juce::StringArray& names, juce::Array<juce::File>& dirs)
    {
        auto children = dir.findChildFiles (juce::File::findDirectories, false);
        std::sort (children.begin(), children.end(), [] (const juce::File& x, const juce::File& y)
        {
            return x.getFileName().compareNatural (y.getFileName()) < 0;
        });

        for (const auto& child : children)
        {
            names.add (prefix + child.getFileName());
            dirs.add (child);
            collectFolders (child, prefix + child.getFileName() + " / ", names, dirs);
        }
    }

    void libraryFolders (juce::StringArray& names, juce::Array<juce::File>& dirs, int& chosen)
    {
        const auto root = owner.patchRoot();
        names.add ("Patch folder (top)");
        dirs.add (root);
        collectFolders (root, {}, names, dirs);
        chosen = 0;
        juce::File want;

        if (chosenFile != juce::File())
            want = chosenFile.getParentDirectory();
        else if (chosenFactory >= 0 && factoryFolder (chosenFactory) >= 0)
            want = root.getChildFile (folderName (factoryFolder (chosenFactory)));

        for (int index = 0; index < dirs.size(); ++index)
            if (dirs[index] == want)
                chosen = index;
    }

    void openDialog (PresetSaveDialog* dialog)
    {
        dialog->setLookAndFeel (&getLookAndFeel());
        dialog->addToDesktop();
        dialog->centreAroundComponent (this, dialog->getWidth(), dialog->getHeight());
        dialog->enterModalState (true, nullptr, true);
        dialog->focusEditor();
    }

    void savePatch()
    {
        juce::StringArray names;
        juce::Array<juce::File> dirs;
        int chosen = 0;
        libraryFolders (names, dirs, chosen);
        const auto initial = chosenFile != juce::File() ? chosenFile.getFileNameWithoutExtension() : juce::String ("My sound");
        auto* dialog = new PresetSaveDialog (initial, "Save patch", "Name this synth sound, and pick its folder.", names, chosen);
        dialog->onSave = [this, dirs] (const juce::String& typed, int folder)
        {
            juce::File saved;

            if (! owner.savePatchTo (dirs[juce::jlimit (0, dirs.size() - 1, folder)], typed, saved))
                return false;

            chosenFile = saved;
            chosenFactory = -1;
            rememberChoice();
            refreshTone();
            return true;
        };
        openDialog (dialog);
    }

    void runAction (int id)
    {
        const int action = id - actionId;
        const auto root = owner.patchRoot();

        if (action == 0)
        {
            // Export: the sound as a file to share or keep anywhere.
            const auto name = chosenFile != juce::File() ? chosenFile.getFileNameWithoutExtension()
                            : chosenFactory >= 0 ? factoryName (chosenFactory) : juce::String ("My sound");
            // Mega can also export TFI, the instrument file other chip trackers read.
            const bool fm = model() == 2;
            chooser = std::make_shared<juce::FileChooser> ("Export synth patch",
                                                           juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                               .getChildFile (name + patchExtension),
                                                           juce::String ("*") + patchExtension + (fm ? ";*.tfi" : ""));
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [safe = juce::Component::SafePointer<KeysPanel> (this), holder = chooser] (const juce::FileChooser& dialog)
            {
                juce::ignoreUnused (holder);
                auto file = dialog.getResult();

                if (safe == nullptr || file == juce::File())
                    return;

                bool done = false;

                if (safe->model() == 2 && file.hasFileExtension ("tfi"))
                {
                    const auto data = Mega::toTfi (safe->owner.getPatch().mega);
                    done = file.replaceWithData (data.getData(), data.getSize());
                }
                else
                {
                    file = file.withFileExtension (patchExtension);
                    done = safe->owner.writePatchFile (file);
                }

                if (safe->owner.onStatus)
                    safe->owner.onStatus (done ? "Exported " + file.getFileName() + "." : "Could not export " + file.getFileName() + ".");
            });
        }
        else if (action == 1)
        {
            // Import: patch files copied into the patch folder.
            chooser = std::make_shared<juce::FileChooser> ("Import synth patches", juce::File(),
                                                           juce::String ("*") + patchExtension + ";*.json" + (model() == 2 ? ";*.tfi" : ""));
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::canSelectMultipleItems,
                                  [safe = juce::Component::SafePointer<KeysPanel> (this), holder = chooser, root] (const juce::FileChooser& dialog)
            {
                juce::ignoreUnused (holder);

                if (safe == nullptr)
                    return;

                int count = 0;
                juce::File last;

                for (const auto& file : dialog.getResults())
                {
                    const auto target = root.getNonexistentChildFile (file.getFileNameWithoutExtension(), patchExtension, false);

                    // A TFI instrument becomes a Mega patch.
                    if (file.hasFileExtension ("tfi"))
                    {
                        juce::MemoryBlock data;
                        auto sound = safe->owner.getPatch();

                        if (file.loadFileAsData (data) && Mega::fromTfi (data, sound.mega))
                        {
                            sound.model = 2;

                            if (safe->owner.writePatchFile (target, sound))
                            {
                                ++count;
                                last = target;
                            }
                        }

                        continue;
                    }

                    if (file.existsAsFile() && file.copyFileTo (target))
                    {
                        ++count;
                        last = target;
                    }
                }

                if (count > 0 && safe->owner.readPatchFile (last))
                {
                    safe->chosenFile = last;
                    safe->chosenFactory = -1;
                }

                safe->refreshTone();

                if (safe->owner.onStatus)
                    safe->owner.onStatus (count == 0 ? juce::String ("No patches imported.")
                                                     : "Imported " + juce::String (count) + (count == 1 ? " patch." : " patches."));
            });
        }
        else if (action == 2)
        {
            juce::StringArray names;
            juce::Array<juce::File> dirs;
            int chosen = 0;
            libraryFolders (names, dirs, chosen);
            auto* dialog = new PresetSaveDialog ("New folder", "New folder", "Name the folder, and pick where it goes.", names, chosen);
            dialog->onSave = [this, dirs] (const juce::String& typed, int parent)
            {
                const auto safe = safePresetName (typed);

                if (safe.isEmpty())
                    return false;

                const auto folder = dirs[juce::jlimit (0, dirs.size() - 1, parent)].getChildFile (safe);

                if (! folder.createDirectory())
                {
                    if (owner.onStatus)
                        owner.onStatus ("Could not make that folder.");

                    return false;
                }

                if (owner.onStatus)
                    owner.onStatus ("Made the folder " + safe + ".");

                refreshTone();
                return true;
            };
            openDialog (dialog);
        }
        else if (action == 3)
        {
            owner.preparePatchRoot();
            root.startAsProcess();
        }
        else if (action == 4)
        {
            chooser = std::make_shared<juce::FileChooser> ("Choose the synth patch folder", root);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [safe = juce::Component::SafePointer<KeysPanel> (this), holder = chooser] (const juce::FileChooser& dialog)
            {
                juce::ignoreUnused (holder);
                const auto folder = dialog.getResult();

                if (safe == nullptr || ! folder.isDirectory())
                    return;

                safe->owner.setPatchRoot (folder);
                safe->chosenFile = juce::File();
                safe->refreshTone();

                if (safe->owner.onStatus)
                    safe->owner.onStatus ("Synth patches now come from " + folder.getFullPathName() + ".");
            });
        }
        else if (action == 6)
        {
            deleteFolder();
        }
        else if (action == 5)
        {
            owner.setPatchRoot (juce::File());
            chosenFile = juce::File();
            refreshTone();

            if (owner.onStatus)
                owner.onStatus ("Synth patches come from the app's own patch folder again.");
        }
    }

    void setShownLevel (float shown)
    {
        level.setLevel (shown, false);
    }

    // The keys light as notes play, and the wheels follow a MIDI keyboard's.
    void repaintKeys()
    {
        repaint (keyArea());
        pitchWheel.follow();
        modWheel.follow();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff000000));
        auto area = keyArea().toFloat();
        const int whites = juce::jmax (1, shownOctaves() * 7);
        const float whiteW = area.getWidth() / (float) whites;
        const float blackW = whiteW * 0.62f;
        const float blackH = area.getHeight() * 0.62f;
        const int base = shownBase();

        for (int index = 0; index < whites; ++index)
        {
            auto key = juce::Rectangle<float> (area.getX() + whiteW * (float) index + 1.0f, area.getY(),
                                               juce::jmax (1.0f, whiteW - 2.0f), area.getHeight());
            const int note = base + whiteOffset (index);
            const bool held = note <= 127 && owner.isHeld (note);
            g.setColour (held ? juce::Colour (0xffe7e9ea) : juce::Colour (0xffc5cacf));
            g.fillRect (key);
            g.setColour (juce::Colour (0xff14181c));
            g.setFont (juce::FontOptions (11.0f));

            if (index % 7 == 0 && whiteW > 18.0f)
                g.drawText (owner.midiNoteName (juce::jlimit (0, 127, note)), key.removeFromBottom (14.0f),
                            juce::Justification::centred, false);
        }

        for (int index = 0; index < whites - 1; ++index)
        {
            const int left = base + whiteOffset (index);
            const int right = base + whiteOffset (index + 1);

            if (right - left != 2)
                continue;

            const int note = left + 1;
            auto key = juce::Rectangle<float> (area.getX() + whiteW * (float) (index + 1) - blackW * 0.5f,
                                               area.getY(), blackW, blackH);
            g.setColour (owner.isHeld (note) ? juce::Colour (0xff6e7681) : juce::Colour (0xff0c0c0c));
            g.fillRect (key);
        }

        g.setColour (juce::Colour (0xff22282a));
        g.drawRect (getLocalBounds());
    }

    void resized() override
    {
        auto area = getLocalBounds().withTrimmedRight (8).reduced (0, 4);
        auto row = area.removeFromTop (26);
        row.removeFromLeft (8);
        previous.setBounds (row.removeFromLeft (28));
        row.removeFromLeft (8);
        octaveLabel.setBounds (row.removeFromLeft (44));
        row.removeFromLeft (10);
        next.setBounds (row.removeFromLeft (28));
        row.removeFromLeft (8);
        engine101.setBounds (row.removeFromLeft (38));
        row.removeFromLeft (2);
        engineMega.setBounds (row.removeFromLeft (48));
        row.removeFromLeft (8);
        deleteButton.setBounds (row.removeFromRight (40));
        row.removeFromRight (4);
        saveButton.setBounds (row.removeFromRight (52));
        row.removeFromRight (6);
        presetBox.setBounds (row.removeFromLeft (juce::jmin (148, juce::jmax (0, row.getWidth() - 52))));
        row.removeFromLeft (4);
        patchUp.setBounds (row.removeFromLeft (24));
        row.removeFromLeft (2);
        patchDown.setBounds (row.removeFromLeft (24));

        // The panel takes the room above the keys; the keys keep 90 to 148 px.
        area.removeFromTop (4);
        const int height = area.getHeight();
        const int panelH = juce::jlimit (0, height, juce::jmax (height - maxKeyHeight - 4, juce::jmin (height - 94, 230)));
        panel.setBounds (area.removeFromTop (panelH).withTrimmedLeft (4));
        megaPanel.setBounds (panel.getBounds());
        area.removeFromTop (4);
        controlsBottom = area.getY();

        auto wheels = wheelArea();
        modWheel.setBounds (wheels.removeFromRight (wheelW));
        wheels.removeFromRight (wheelGap);
        pitchWheel.setBounds (wheels.removeFromRight (wheelW));
    }

    void mouseDown (const juce::MouseEvent& event) override { playAt (event.position); }
    void mouseDrag (const juce::MouseEvent& event) override { playAt (event.position); }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (mouseNote >= 0)
            owner.noteOff (mouseNote);

        mouseNote = -1;
    }

    bool isInterestedInFileDrag (const juce::StringArray&) override { return false; }

    void filesDropped (const juce::StringArray& files, int, int) override
    {
        juce::String error;

        if (! owner.assignFile (firstSoundFile (files), error) && error.isNotEmpty() && owner.onStatus)
            owner.onStatus (error);
    }

    bool isInterestedInDragSource (const SourceDetails&) override { return false; }

    void itemDropped (const SourceDetails& details) override
    {
        if (owner.onClipDrop)
            owner.onClipDrop (details.description.toString().fromFirstOccurrenceOf ("clip:", false, false));
    }

private:
    static constexpr int maxKeyHeight = 148;
    static constexpr int wheelW = 26;
    static constexpr int wheelGap = 4;
    static constexpr int whiteKeyW = 24;
    static constexpr int factoryId = 1;
    static constexpr int fileId = 1000;
    static constexpr int actionId = 9001;

    juce::Rectangle<int> keyRow() const
    {
        auto area = getLocalBounds().withTrimmedRight (8).reduced (0, 4);
        area.setY (controlsBottom);
        area.setHeight (juce::jlimit (0, maxKeyHeight, getHeight() - controlsBottom - 4));
        return area;
    }

    // The two wheels sit left of the keys, as on a hardware synth.
    juce::Rectangle<int> wheelArea() const
    {
        return keyRow().withTrimmedLeft (8).withWidth (wheelW * 2 + wheelGap);
    }

    juce::Rectangle<int> keyArea() const
    {
        return keyRow().withTrimmedLeft (8 + wheelW * 2 + wheelGap + 8);
    }

    // As many octaves as fit with keys about as wide as a real keyboard's. The width alone sets
    // it, so moving an octave only moves the keys; it never makes them wider.
    int shownOctaves() const
    {
        return juce::jlimit (1, 8, keyArea().getWidth() / (7 * whiteKeyW));
    }

    // The first key drawn: the octave chosen, held back near the top so the last key stays a note.
    int shownBase() const
    {
        return juce::jlimit (0, juce::jmax (0, (128 - shownOctaves() * 12) / 12 * 12), owner.keyStart());
    }

    int noteAt (juce::Point<float> position) const
    {
        auto area = keyArea().toFloat();

        if (! area.contains (position))
            return -1;

        const int whites = juce::jmax (1, shownOctaves() * 7);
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
                    return left + 1 <= 127 ? left + 1 : -1;
            }
        }

        const int white = juce::jlimit (0, whites - 1, (int) ((position.x - area.getX()) / whiteW));
        const int note = base + whiteOffset (white);
        return note <= 127 ? note : -1;
    }

    void playAt (juce::Point<float> position)
    {
        const int note = noteAt (position);

        if (note == mouseNote)
            return;

        if (mouseNote >= 0)
            owner.noteOff (mouseNote);

        mouseNote = note;

        if (mouseNote >= 0)
            owner.noteOn (mouseNote, 0.9f);
    }

    KeyboardSynth& owner;
    juce::TextButton previous, next, saveButton, deleteButton, patchUp, patchDown;
    juce::ComboBox presetBox;
    juce::Label octaveLabel;
    Sh101Panel panel;
    MegaPanel megaPanel;
    juce::TextButton engine101, engineMega;
    PerformanceWheel pitchWheel { "Pitch" };
    PerformanceWheel modWheel { "Mod" };
    int controlsBottom = 200;
    LevelDial level;
    // The patch shown in the menu: a built-in sound, a patch file, or neither (edited).
    int chosenFactory = -1;
    juce::File chosenFile;
    std::vector<juce::File> menuFiles;
    int shownId = 0;
    std::shared_ptr<juce::FileChooser> chooser;
    bool quiet = false;
    int mouseNote = -1;
};

class KeyboardSynth::RollPanel : public juce::Component,
                                 public juce::FileDragAndDropTarget,
                                 public juce::DragAndDropTarget,
                                 private juce::ScrollBar::Listener
{
public:
    explicit RollPanel (KeyboardSynth& ownerIn) : owner (ownerIn)
    {
        setOpaque (true);
        // A grid click must take focus from the bar boxes, or B stays typed text.
        setWantsKeyboardFocus (true);
        styleKeyButton (play);
        styleKeyButton (loop);
        styleKeyButton (clear);
        styleKeyButton (previous);
        styleKeyButton (next);
        setTransportIcons (play, record, loop);
        styleKeyButton (rewind);
        setRewindIcon (rewind);
        rewind.setTooltip ("Rewind. Back to the start of the roll. While it plays, it plays on from there.");
        rewind.onClick = [this] { owner.rewindRoll(); refresh(); };
        clear.setButtonText ("Clear");
        previous.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x80")));
        next.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6")));
        pencilButton.setTooltip ("Pencil. Drag to draw the steps you cross. A drag that starts on a note clears those steps and leaves the rest of the note. Right-click removes a whole note. B does the same.");
        hearButton.setTooltip ("Headphones. A new note plays when you add it. Click to keep new notes quiet.");
        hearButton.setToggleState (true, juce::dontSendNotification);
        loop.setClickingTogglesState (true);
        loop.setToggleState (true, juce::dontSendNotification);
        loop.setTooltip ("Loop. Repeat the length. Off plays the length once. The bars on screen follow playback when the playhead leaves them.");
        play.setTooltip ("Play the roll from the start. Click again to stop. Synth or Sampler chooses the sound. A line marks the step, and the note under it lights up.");
        play.onClick = [this]
        {
            if (loop.getToggleState())
                owner.setRollLoop (true);

            owner.setRollPlaying (! owner.isRollPlaying());
            refresh();
        };
        // Rec looks like the other buttons and shows pushed in while it records.
        styleKeyButton (record);
        record.setTooltip ("Record. Play the synth keys, the Sampler keys, or a MIDI keyboard and the notes are written onto the roll at the playhead. Chords from MIDI > Chord are written as chords. With MIDI > Arp > Record arp notes on, the arp's notes are written. Starts the roll from the top with the metronome on the same beat. Click again to keep the take.");
        record.onClick = [this] { owner.setRollRecording (! owner.isRollRecording()); refresh(); };
        loop.onClick = [this] { owner.setRollLoop (loop.getToggleState()); };
        clear.setTooltip ("Clear every note on the piano roll, in all bars. Undo brings them back.");
        clear.onClick = [this] { owner.clearRollBar(); repaint(); };
        styleKeyButton (bounce);
        bounce.setButtonText ("Bounce");
        bounce.setTooltip ("Bounce the piano roll. Audio makes a clip. MIDI writes a .mid file in the save folder.");
        bounce.onClick = [this]
        {
            juce::PopupMenu menu;
            menu.addItem (1, "Bounce > Audio");
            menu.addItem (2, "Bounce > Midi");
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&bounce),
                                [this] (int result)
            {
                if (result > 0 && owner.onRollBounce)
                    owner.onRollBounce (result);
            });
        };
        styleKeyButton (soundButton);
        soundButton.setButtonText ("Synth");
        soundButton.setTooltip ("Roll sound. Synth plays the synth. Sampler plays the sample on the Sampler, from C4.");
        soundButton.onClick = [this]
        {
            juce::PopupMenu menu;
            menu.setLookAndFeel (&getLookAndFeel());
            const bool sampler = owner.rollPlaysSampler();
            menu.addItem (1, "Synth", true, ! sampler);
            menu.addItem (2, "Sampler", true, sampler);
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&soundButton),
                                [this] (int result)
            {
                if (result == 1)
                    owner.setRollSound (false);
                else if (result == 2)
                    owner.setRollSound (true);
            });
        };
        previous.onClick = [this] { owner.nudgeBar (-1); refresh(); };
        next.onClick = [this] { owner.nudgeBar (1); refresh(); };
        pencilButton.onClick = [this] { owner.setPencil (pencilButton.getToggleState()); };
        hearButton.onClick = [this] { owner.setAudition (hearButton.getToggleState()); };
        styleKeyButton (foldButton);
        foldButton.setButtonText ("Fold");
        foldButton.setClickingTogglesState (true);
        foldButton.setTooltip ("Fold. Show only the pitches that already have notes. Notes stay. Off shows every note in the window.");
        foldButton.onClick = [this]
        {
            foldScroll = 0;
            owner.setFold (foldButton.getToggleState());
        };
        styleKeyButton (velocityButton);
        velocityButton.setButtonText ("Vel");
        velocityButton.setClickingTogglesState (true);
        velocityButton.setTooltip ("Velocity. Show a lane under the notes. Drag a bar up or down to set "
                                   "how hard that note plays, 1 to 127. Selected notes move together. "
                                   "Right-click the lane to set every note, or the selected ones, to 100%.");
        velocityButton.onClick = [this]
        {
            owner.velocityLane = velocityButton.getToggleState();

            if (owner.velocityLane)
            {
                owner.transposeLane = false;
                transposeButton.setToggleState (false, juce::dontSendNotification);
            }

            owner.saveRoll();
            resized();
            repaint();
        };
        styleKeyButton (transposeButton);
        transposeButton.setButtonText ("Trans");
        transposeButton.setClickingTogglesState (true);
        transposeButton.setTooltip ("Transpose. Show a lane under the notes for shifting pitch over time. Click to add a dot, "
                                    "drag a dot to move it, right-click a dot to remove it. Dots are joined by lines; each note "
                                    "plays shifted by the line's value where it starts, up to 24 semitones up or down.");
        transposeButton.onClick = [this]
        {
            owner.transposeLane = transposeButton.getToggleState();

            if (owner.transposeLane)
            {
                owner.velocityLane = false;
                velocityButton.setToggleState (false, juce::dontSendNotification);
            }

            owner.saveRoll();
            resized();
            repaint();
        };
        styleKeyButton (gridButton);
        gridButton.setTooltip ("Piano roll grid. 1/1, 1/4, 1/8, 1/16, or 1/32. 1/1 is a whole note. No Grid places notes anywhere: "
                               "click and drag right to draw a note as long as you want. The sequencer keeps its own grid.");
        gridButton.onClick = [this]
        {
            juce::PopupMenu menu;
            const int choices[] = { 1, 4, 8, 16, 32 };

            for (const int choice : choices)
            {
                const bool whole = choice == 1 && owner.meterUnit > 0 && owner.meterBeats % owner.meterUnit == 0
                                   && owner.meterBeats / owner.meterUnit >= 1
                                   && owner.meterBeats / owner.meterUnit <= KeyboardSynth::maxSteps;
                const bool step = choice >= owner.meterUnit && choice % owner.meterUnit == 0;
                const int per = step ? choice / owner.meterUnit : 0;
                const bool fits = whole || (choice != 1 && step && per >= 1
                                            && owner.meterBeats * per <= KeyboardSynth::maxSteps);
                menu.addItem (choice, "1/" + juce::String (choice), fits, ! owner.freeGrid && choice == owner.gridDivision);
            }

            menu.addSeparator();
            menu.addItem (KeyboardSynth::noGrid, "No Grid", true, owner.freeGrid);

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&gridButton),
                                [this] (int result)
            {
                if (result > 0 && owner.onGrid)
                    owner.onGrid (result);
            });
        };
        addAndMakeVisible (rewind);
        addAndMakeVisible (play);
        addAndMakeVisible (record);
        addAndMakeVisible (loop);
        addAndMakeVisible (clear);
        addAndMakeVisible (bounce);
        addAndMakeVisible (soundButton);
        addAndMakeVisible (previous);
        addAndMakeVisible (next);
        addAndMakeVisible (pencilButton);
        addAndMakeVisible (hearButton);
        addAndMakeVisible (foldButton);
        addAndMakeVisible (velocityButton);
        addAndMakeVisible (transposeButton);
        addAndMakeVisible (gridButton);
        // Bars and Length open a list of bar counts. Typed boxes took room the row did not have.
        styleKeyButton (barsButton);
        barsButton.setTooltip ("Bars on screen: 1, 2, 4, 8, 12, 16, 20, 24, or 32. More than the length makes the length that long. Whole notes, quarters, eighths, sixteenths, and thirty-seconds resize to fit.");
        barsButton.onClick = [this]
        {
            ButtonRow::showBarCount (barsButton, owner.viewBars, ButtonRow::barChoices, false, [this] (int bars)
            {
                // More bars than the length makes the length that long, so every choice shows.
                if (bars > owner.songBars())
                    owner.setLengthBars (bars);

                owner.setViewBars (bars);
                refresh();
            });
        };
        barsButton.setButtonText ("Bars");
        addAndMakeVisible (barsButton);
        styleKeyButton (lengthButton);
        lengthButton.setTooltip ("Length in measures (m is one, mm is several): 1, 2, 4, 8, 12, 16, 20, 24, or 32. Playback uses this. Loop repeats it. Off plays it once.");
        lengthButton.onClick = [this]
        {
            ButtonRow::showBarCount (lengthButton, owner.songBars(), ButtonRow::lengthChoices, true, [this] (int bars)
            {
                owner.setLengthBars (bars);
                refresh();
            });
        };
        lengthButton.setButtonText (ButtonRow::measures (owner.songBars()));
        addAndMakeVisible (lengthButton);
        level.onBegin = [this] { owner.beginEdit(); };
        level.onChange = [this] (float value) { owner.setRollLevel (value); };
        level.onCommit = [this] { owner.endEdit(); };
        barLabel.setJustificationType (juce::Justification::centred);
        barLabel.setFont (juce::FontOptions (14.0f));
        barLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
        barLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        barLabel.setInterceptsMouseClicks (false, false);
        barLabel.setMinimumHorizontalScale (0.7f);
        pitchScroll.setRangeLimits (0.0, (double) KeyboardSynth::pianoKeys);
        pitchScroll.setSingleStepSize (1.0);
        pitchScroll.addListener (this);
        // The slim bar of a device, as in the clip list.
        addAndMakeVisible (pitchScroll);
        refresh();
    }

    void scrollBarMoved (juce::ScrollBar*, double newStart) override
    {
        const int start = juce::jlimit (0, KeyboardSynth::pianoKeys - 1, (int) std::llround (newStart));

        if (owner.fold)
        {
            foldScroll = start;
            repaint();
            return;
        }

        const int fit = juce::jmax (1, lastFit);
        owner.setViewLow (KeyboardSynth::pianoHigh - (start + fit - 1));
    }

    void refresh()
    {
        const bool playing = owner.isRollPlaying();
        play.setToggleState (playing, juce::dontSendNotification);
        record.setToggleState (owner.isRollRecording(), juce::dontSendNotification);
        loop.setToggleState (owner.rollLoop, juce::dontSendNotification);
        pencilButton.setToggleState (owner.isPencil(), juce::dontSendNotification);
        hearButton.setToggleState (owner.audition, juce::dontSendNotification);
        foldButton.setToggleState (owner.fold, juce::dontSendNotification);
        // Length and Grid are as wide as what they show, so the row is laid out again when it changes.
        const auto shownWords = lengthButton.getButtonText() + gridButton.getButtonText();
        lengthButton.setButtonText (ButtonRow::measures (owner.songBars()));

        if (velocityButton.getToggleState() != owner.velocityLane
            || transposeButton.getToggleState() != owner.transposeLane)
        {
            velocityButton.setToggleState (owner.velocityLane, juce::dontSendNotification);
            transposeButton.setToggleState (owner.transposeLane, juce::dontSendNotification);
            resized();
        }

        soundButton.setButtonText (owner.rollPlaysSampler() ? "Sampler" : "Synth");
        gridButton.setButtonText (owner.freeGrid ? juce::String ("No Grid") : "1/" + juce::String (owner.gridDivision));

        if (lengthButton.getButtonText() + gridButton.getButtonText() != shownWords)
            resized();

        const int song = owner.songBars();
        const int lastBar = juce::jmin (song, owner.viewBar + owner.viewBars);
        barLabel.setText (owner.viewBars <= 1
                              ? juce::String (owner.viewBar + 1) + " / " + juce::String (song)
                              : juce::String (owner.viewBar + 1) + "-" + juce::String (lastBar)
                                    + " / " + juce::String (song),
                          juce::dontSendNotification);
        repaint();
    }

    void setShownLevel (float shown)
    {
        level.setLevel (shown, false);
    }

    void setToolIcons (const juce::Image& pencil, const juce::Image& headphones)
    {
        pencilButton.setIcon (pencil);
        hearButton.setIcon (headphones);
    }

    void setPencilIcon (const juce::Image& pencil) { pencilButton.setIcon (pencil); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff2c3238));
        auto grid = gridBounds().toFloat();
        const float gutter = noteGutter;
        auto cells = grid.withTrimmedLeft (gutter);
        std::vector<RollNote> notes;
        int shownBar = 0;
        int shownBars = 4;
        int head = -1;
        bool playing = false;
        int barSteps = 16;
        int beatSteps = 4;
        int cell = 1;
        bool folded = false;
        int low = 48;
        bool rollDown[128] {};

        {
            juce::SpinLock::ScopedLockType guard (owner.lock);
            notes = owner.rollNotes;
            std::copy (std::begin (owner.rollHeld), std::end (owner.rollHeld), std::begin (rollDown));
            const int song = owner.songBars();
            shownBar = juce::jlimit (0, song - 1, owner.viewBar);
            shownBars = juce::jlimit (1, song - shownBar, owner.viewBars);
            playing = owner.rollOn;
            head = owner.heardStep.load();
            barSteps = juce::jmax (1, owner.stepsPerBar);
            beatSteps = juce::jmax (1, owner.stepsPerBeat);
            cell = juce::jlimit (1, barSteps, owner.cellSteps);
            folded = owner.fold;
            low = owner.viewLow;
        }

        int scrollTotal = KeyboardSynth::pianoKeys;
        int scrollStart = 0;
        const auto pitches = (placing || moving) && ! gestureRows.empty()
                                 ? gestureRows
                                 : pitchRows (folded, low, foldScroll, notes, scrollTotal, scrollStart);

        if (! ((placing || moving) && ! gestureRows.empty()))
        {
            if (folded)
                foldScroll = scrollStart;

            syncPitchScroll (scrollTotal, (int) pitches.size(), scrollStart);
        }

        const int rowCount = juce::jmax (1, (int) pitches.size());
        const auto rows = layoutRows (cells, rowCount);
        const float rowH = rows.rowH;
        shownBar = juce::jlimit (0, owner.songBars() - 1, shownBar);
        shownBars = juce::jlimit (1, owner.songBars() - shownBar, shownBars);
        const int columns = shownBars * barSteps;
        const int rollX = (int) std::floor (cells.getX());
        const int rollW = juce::jmax (1, (int) std::floor (cells.getRight()) - rollX);
        const int barStart = shownBar * barSteps;
        const bool showHead = playing && head >= barStart && head < barStart + columns;
        const int headColumn = head - barStart;
        // How far through its step the playhead is, so it glides instead of hopping a step at a time.
        const double headInto = juce::jlimit (0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - owner.heardStepMs.load())
                                                         / juce::jmax (1.0, owner.stepLengthMs.load()));
        bool sounding[128] = {};

        if (playing && head >= 0)
            for (const auto& note : notes)
                if (note.pitch >= 0 && note.pitch < 128 && note.length > 0
                    && head >= note.start && head < note.start + note.length)
                    sounding[note.pitch] = true;

        auto keyColumn = juce::Rectangle<float> (grid.getX(), cells.getY(), gutter, cells.getHeight());
        g.setColour (juce::Colour (0xff14181c));
        g.fillRect (keyColumn);
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        // A key lights while it is held and goes out at once, as on the Sampler keyboard.
        keyGlowMs = nowMs;
        keysFading = false;

        for (int pitch = 0; pitch < 128; ++pitch)
        {
            const bool down = sounding[pitch] || rollDown[pitch] || pitch == keyNote || owner.isHeld (pitch);
            keyGlow[pitch] = down ? 1.0f : 0.0f;
            keysFading = keysFading || keyGlow[pitch] > 0.0f;   // lit, so the next tick can put it out
        }

        for (int row = 0; row < rowCount; ++row)
        {
            const int pitch = pitches[(size_t) row];
            const float y = cells.getY() + rowH * (float) row;
            const bool black = isBlackKey (pitch);
            const float press = pitch >= 0 && pitch < 128 ? keyGlow[pitch] : 0.0f;
            auto key = juce::Rectangle<float> (keyColumn.getX(), y, keyColumn.getWidth(), juce::jmax (1.0f, rowH - 1.0f));
            const auto idleWhite = juce::Colour (0xffc5cacf);

            // The Sampler keyboard's colours, flat: the idle colour, or the held one.
            const auto shade = [&] (juce::Rectangle<float> body, juce::Colour idle, juce::Colour pressed)
            {
                g.setColour (press > 0.5f ? pressed : idle);
                g.fillRect (body);
            };

            // Each row is its own key: a black-key row is black all the way across.
            if (black)
            {
                shade (key, juce::Colour (0xff0c0c0c), juce::Colour (0xff6e7681));
            }
            else
            {
                shade (key, idleWhite, juce::Colour (0xffe7e9ea));

                if (pitch % 12 == 0)
                {
                    g.setColour (juce::Colour (0xff14181c));
                    g.setFont (juce::FontOptions (juce::jmin (11.0f, juce::jmax (8.0f, rowH - 1.0f))));
                    g.drawText (owner.midiNoteName (pitch), key.reduced (3.0f, 0.0f),
                                juce::Justification::centredLeft, false);
                }
            }
        }

        // The cells, notes, and playhead are drawn in the screen's own pixels. With display
        // scaling (125%, 150%), whole app pixels fall between screen pixels, and the notes'
        // edges and the grid lines were smoothed by different amounts, so they looked off.
        // Here every cell, grid line, and note edge lands on the same screen pixel.
        const float scale = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        g.saveState();
        g.addTransform (juce::AffineTransform::scale (1.0f / scale));
        const int devX = (int) std::floor (cells.getX() * scale);
        const int devW = juce::jmax (1, (int) std::floor (cells.getRight() * scale) - devX);
        // Rows keep their size. When Fold leaves only a few, the space under the last
        // row stays empty; stretching the last row to the bottom made one huge note.
        const auto rowEdge = [&] (int row)
        {
            const float bottom = juce::jmin (cells.getBottom(), cells.getY() + rows.usedH);
            return row >= rowCount ? (int) std::floor (bottom * scale)
                                   : (int) std::floor ((cells.getY() + rowH * (float) row) * scale);
        };

        {
            // One bar on screen alternates the shade per beat. More bars alternate per bar.
            // Black-key rows take a darker copy of the same shade.
            const auto shadeDark = juce::Colour (0xffa3a3a3);
            const auto shadeLight = juce::Colour (0xffafafaf);
            const auto blackDark = juce::Colour (0xff969696);
            const auto blackLight = juce::Colour (0xffa0a0a0);
            const int shadeSteps = shownBars <= 1 ? beatSteps : barSteps;
            // No Grid draws one cell for several steps; a grid draws one per step.
            const int cellCount = juce::jmax (1, columns / cell);

            for (int row = 0; row < rowCount; ++row)
            {
                const bool black = isBlackKey (pitches[(size_t) row]);
                const int y0 = rowEdge (row);
                const int rowPx = juce::jmax (1, rowEdge (row + 1) - y0);

                for (int drawn = 0; drawn < cellCount; ++drawn)
                {
                    const int x = gridEdge (devX, drawn, cellCount, devW);
                    const int w = juce::jmax (1, gridEdge (devX, drawn + 1, cellCount, devW) - x);
                    const bool even = ((barStart + drawn * cell) / shadeSteps) % 2 == 0;
                    const auto fill = black ? (even ? blackDark : blackLight)
                                            : (even ? shadeDark : shadeLight);
                    g.setColour (fill);
                    g.fillRect (x, y0, w, rowPx);

                    if (w >= 3 && rowPx >= 3)
                    {
                        g.setColour (fill.darker (0.10f));
                        g.fillRect (x + w - 1, y0, 1, rowPx);
                        g.fillRect (x, y0 + rowPx - 1, w, 1);
                    }
                }
            }
        }

        auto drawNote = [&] (int start, int length, int pitch, bool picked)
        {
            if (length < 1)
                return;

            int row = -1;

            for (int index = 0; index < rowCount; ++index)
                if (pitches[(size_t) index] == pitch)
                {
                    row = index;
                    break;
                }

            if (row < 0)
                return;

            const int local = start - barStart;

            if (local >= columns || local + length <= 0)
                return;

            const int from = juce::jmax (0, local);
            const int to = juce::jmin (columns, local + length);
            const int x0 = gridEdge (devX, from, columns, devW);
            const int x1 = gridEdge (devX, to, columns, devW);
            // The same screen-pixel edges as the cells, so the note fills exactly the space
            // between grid lines (each cell's line is its own right and bottom pixel).
            const int y0 = rowEdge (row);
            const int y1 = rowEdge (row + 1);
            const int w = juce::jmax (1, x1 - x0);
            const int h = juce::jmax (1, y1 - y0);
            const auto block = (w >= 3 && h >= 3 ? juce::Rectangle<int> (x0, y0, w - 1, h - 1)
                                                 : juce::Rectangle<int> (x0, y0, w, h));
            g.setColour (Accents::pianoNote());
            g.fillRect (block);
            g.setColour (picked ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff2c3238));
            g.drawRect (block, 1);

            if ((float) block.getHeight() >= 9.0f * scale)
            {
                const auto name = owner.midiNoteName (pitch);
                const auto font = juce::Font (juce::FontOptions (juce::jmin (11.0f * scale, (float) block.getHeight() - scale)));
                const auto text = block.toFloat().reduced (3.0f * scale, 0.0f);

                if (text.getWidth() >= (float) juce::GlyphArrangement::getStringWidthInt (font, name))
                {
                    g.setColour (juce::Colour (0xffe7e9ea));
                    g.setFont (font);
                    g.drawText (name, text, juce::Justification::centredLeft, false);
                }
            }
        };

        for (const auto& note : notes)
        {
            bool picked = false;

            for (const auto& item : owner.rollPicked)
                if (item.start == note.start && item.length == note.length && item.pitch == note.pitch)
                {
                    picked = true;
                    break;
                }

            drawNote (note.start, note.length, note.pitch, picked);
        }

        if (showHead)
        {
            const int from = gridEdge (devX, headColumn, columns, devW);
            const int to = gridEdge (devX, juce::jmin (columns, headColumn + 1), columns, devW);
            const int x = from + (int) std::lround ((double) (to - from) * headInto);
            g.setColour (juce::Colour (0xff2c3238));
            g.fillRect (x, rowEdge (0), juce::jmax (2, juce::roundToInt (2.0f * scale)), rowEdge (rowCount) - rowEdge (0));
        }

        g.restoreState();

        if (selecting && (selectBox.getWidth() >= 4.0f || selectBox.getHeight() >= 4.0f))
        {
            g.setColour (juce::Colour (0x332c3238));
            g.fillRect (selectBox);
            g.setColour (juce::Colour (0xff2c3238));
            g.drawRect (selectBox, 1.0f);
        }

        paintLane (g, notes, barStart, columns, barSteps, rollX, rollW);

        if (owner.getPatch().sampleLevel > 0.01f && owner.sampleAudio == nullptr)
        {
            g.setColour (juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (13.0f));
            g.drawText ("Load a sample on the synth. It plays from C4.", cells, juce::Justification::centred, false);
        }
    }

    // 32 for one line of buttons, 62 for two, and so on.
    int headerHeight = 32;

    void resized() override
    {
        // The row keeps 8 px clear at both ends. Play, Rec, and Loop are icons; every other
        // button is as wide as its longest label. Too narrow for one line, as in a Modular
        // side slot, the buttons wrap onto more.
        const auto area = getLocalBounds().withTrimmedTop (4).withTrimmedLeft (8).withTrimmedRight (8);
        const auto fit = [this] (juce::TextButton& button, std::initializer_list<const char*> words)
        {
            const auto font = getLookAndFeel().getTextButtonFont (button, ButtonRow::rowHeight);
            int widest = 0;

            for (const auto* word : words)
                widest = juce::jmax (widest, juce::GlyphArrangement::getStringWidthInt (font, word));

            return widest + 16;   // the theme keeps 6 px clear each side and never squeezes the text
        };
        // The roll always plays the Sampler, so there is no sound to choose.
        soundButton.setVisible (false);
        soundButton.setBounds ({});
        constexpr int iconW = 28;
        const int rows = ButtonRow::flow (area,
                                        { { &rewind, iconW }, { &play, iconW }, { &record, iconW }, { &loop, iconW },
                                          { &clear, fit (clear, { "Clear" }) },
                                          { &bounce, fit (bounce, { "Bounce" }) },
                                          { &foldButton, fit (foldButton, { "Fold" }) },
                                          { &velocityButton, fit (velocityButton, { "Vel" }) },
                                          { &transposeButton, fit (transposeButton, { "Trans" }) },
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

        auto grid = getLocalBounds().withTrimmedTop (headerHeight).withTrimmedBottom (6).withTrimmedRight (pitchBarEdge);
        pitchScroll.setBounds (grid.removeFromRight (pitchBarWidth).withHeight (gridBounds().getHeight()));
    }

    juce::MouseCursor getMouseCursor() override
    {
        if (pan.active)
            return closedHandCursor();

        const auto mouse = getMouseXYRelative().toFloat();
        const auto lane = laneBounds();

        if (transposeDragging)
            return closedHandCursor();

        if (owner.transposeLane && lane.contains (mouse) && mouse.x >= lane.getX() + noteGutter)
            return transposeDotAt (mouse) >= 0 ? openHandCursor() : juce::MouseCursor (juce::MouseCursor::CrosshairCursor);

        if (velocityDragging || (lane.contains (mouse) && mouse.x >= lane.getX() + noteGutter))
            return juce::MouseCursor::UpDownResizeCursor;

        if (keyPitchAt (getMouseXYRelative().toFloat()) >= 0)
            return juce::MouseCursor::NormalCursor;

        if (resizing)
            return noteEdgeCursor (resizeAtStart);

        if (moving)
            return closedHandCursor();

        bool atStart = false;

        if (edgeAt (getMouseXYRelative().toFloat(), atStart))
            return noteEdgeCursor (atStart);

        if (owner.isPencil() && gridBounds().toFloat().withTrimmedLeft (noteGutter).contains (mouse))
            return owner.toolCursor();

        int step = 0;
        int pitch = 0;
        int start = 0;
        int length = 0;

        if (cellAt (mouse, step, pitch) && owner.noteSpan (step, pitch, start, length))
            return openHandCursor();

        return juce::MouseCursor::NormalCursor;
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        // The middle button grabs the grid and moves it, for getting around when zoomed in.
        if (pan.begin (event))
        {
            updateMouseCursor();
            return;
        }

        const auto lane = laneBounds();

        if (lane.contains (event.position))
        {
            if (event.position.x < lane.getX() + noteGutter)
                return;

            if (owner.transposeLane)
            {
                transposeDown (event);
                return;
            }

            if (event.mods.isPopupMenu())
            {
                showVelocityMenu();
                return;
            }

            velocityTargets = velocityTargetsAt (event.position.x);

            if (velocityTargets.empty())
                return;

            owner.beginEdit();
            velocityDragging = true;
            velocityShown = velocityAt (event.position.y);
            owner.setRollVelocity (velocityTargets, velocityShown);
            repaint();
            return;
        }

        const int key = keyPitchAt (event.position);

        if (key >= 0)
        {
            if (! event.mods.isPopupMenu())
                playKey (key);

            return;
        }

        int step = 0;
        int pitch = 0;

        if (! cellAt (event.position, step, pitch))
            return;

        if (event.mods.isPopupMenu())
        {
            if (owner.rollHits (step, pitch))
            {
                // Erasing is the right-click here, so the device menu stays away.
                gridMenuOpenedMs() = juce::Time::getMillisecondCounter();
                owner.eraseRoll (step, pitch);
                repaint();
            }
            else
            {
                showGridMenu (*this, "Clear piano roll", [this] { owner.clearRollBar(); repaint(); });
            }

            return;
        }

        bool atStart = false;
        int noteStart = 0;
        int noteLength = 0;

        if (edgeAt (event.position, atStart, &noteStart, &noteLength, &pitch))
        {
            owner.beginEdit();
            resizing = true;
            resizeAtStart = atStart;
            resizePitch = pitch;
            resizeStart = noteStart;
            resizeEnd = noteStart + noteLength;
            resizeShownStart = noteStart;
            resizeShownLength = noteLength;

            {
                juce::SpinLock::ScopedLockType guard (owner.lock);
                resizeBase = owner.rollNotes;
            }

            return;
        }

        if (event.getNumberOfClicks() >= 2)
        {
            // In pen mode the first click already placed the note; a second toggle would remove it.
            if (! owner.isPencil() && ! owner.rollHits (step, pitch))
            {
                owner.beginEdit();
                owner.commitRoll (step, owner.cellSteps, pitch, false);
                owner.previewPitch (pitch);
                owner.saveRoll();
                owner.endEdit();
                int start = step;
                int length = 1;
                owner.noteSpan (step, pitch, start, length);
                owner.rollPicked = { { start, length, pitch } };
                repaint();
            }

            return;
        }

        if (owner.isPencil() && owner.freeGrid)
        {
            // The steps are finer than the cells. A click removes the note under it, or places a
            // note one cell long whose end then follows the drag.
            if (owner.rollHits (step, pitch))
            {
                owner.eraseRoll (step, pitch);
                repaint();
                return;
            }

            owner.beginEdit();
            owner.commitRoll (step, owner.cellSteps, pitch, false);
            owner.previewPitch (pitch);
            int start = step;
            int length = owner.cellSteps;
            owner.noteSpan (step, pitch, start, length);
            resizing = true;
            drawPending = true;
            resizeAtStart = false;
            resizePitch = pitch;
            resizeStart = start;
            resizeEnd = start + length;
            resizeShownStart = start;
            resizeShownLength = length;

            {
                juce::SpinLock::ScopedLockType guard (owner.lock);
                resizeBase = owner.rollNotes;
            }

            repaint();
            return;
        }

        if (owner.isPencil())
        {
            std::vector<RollNote> notes;
            bool folded = false;
            int low = 48;

            {
                juce::SpinLock::ScopedLockType guard (owner.lock);
                notes = owner.rollNotes;
                folded = owner.fold;
                low = owner.viewLow;
            }

            int scrollTotal = 0;
            int scrollStart = 0;
            gestureRows = pitchRows (folded, low, foldScroll, notes, scrollTotal, scrollStart);
            owner.beginEdit();
            placing = true;
            paintOn = ! owner.rollHits (step, pitch);
            paintStep = step;
            paintPitch = pitch;
            paintRollCell (step, pitch);
            repaint();
            return;
        }

        if (beginMove (step, pitch))
            return;

        selecting = true;
        selectAnchor = event.position;
        selectBox = {};
    }

    bool beginMove (int step, int pitch)
    {
        std::vector<RollNote> notes;
        bool folded = false;
        int low = 48;

        {
            juce::SpinLock::ScopedLockType guard (owner.lock);
            notes = owner.rollNotes;
            folded = owner.fold;
            low = owner.viewLow;
        }

        const auto hit = std::find_if (notes.begin(), notes.end(), [step, pitch] (const RollNote& note)
        {
            return note.pitch == pitch && step >= note.start && step < note.start + note.length;
        });

        if (hit == notes.end())
            return false;

        grabbed = *hit;
        const auto live = owner.liveRollPicked();
        const bool inPick = std::any_of (live.begin(), live.end(), [this] (const RollNote& note)
        {
            return note.start == grabbed.start && note.length == grabbed.length && note.pitch == grabbed.pitch;
        });

        grabWasOnly = inPick && live.size() == 1;
        moveItems = inPick ? live : std::vector<RollNote> { grabbed };
        owner.rollPicked = moveItems;
        moveBase = std::move (notes);

        int scrollTotal = 0;
        int scrollStart = 0;
        gestureRows = pitchRows (folded, low, foldScroll, moveBase, scrollTotal, scrollStart);
        moveAnchorStep = step;
        moveAnchorPitch = pitch;
        moveStep = 0;
        moveRow = 0;
        moving = true;
        moved = false;
        owner.beginEdit();
        updateMouseCursor();
        repaint();
        return true;
    }

    int rowOf (int pitch) const
    {
        const auto found = std::find (gestureRows.begin(), gestureRows.end(), pitch);
        return found == gestureRows.end() ? -1 : (int) (found - gestureRows.begin());
    }

    // Rows are shifted as rows, so folded rows stay on shown pitches. A note outside the
    // shown rows moves by the same number of semitones as the grabbed one.
    bool shiftedNotes (int stepShift, int rowShift, std::vector<RollNote>& placed) const
    {
        const int anchorRow = rowOf (moveAnchorPitch);
        const int targetRow = anchorRow + rowShift;

        if (anchorRow < 0 || targetRow < 0 || targetRow >= (int) gestureRows.size())
            return false;

        const int semitones = gestureRows[(size_t) targetRow] - moveAnchorPitch;
        placed.clear();

        for (const auto& item : moveItems)
        {
            const int row = rowOf (item.pitch);
            int pitch = item.pitch + semitones;

            if (row >= 0)
            {
                if (row + rowShift < 0 || row + rowShift >= (int) gestureRows.size())
                    return false;

                pitch = gestureRows[(size_t) (row + rowShift)];
            }

            if (pitch < 0 || pitch > 127)
                return false;

            placed.push_back ({ item.start + stepShift, item.length, pitch, item.velocity });
        }

        return true;
    }

    void dragMove (juce::Point<float> position, int distance)
    {
        if (! moved && distance < 4)
            return;

        const auto cells = gridBounds().toFloat().withTrimmedLeft (noteGutter);

        if (cells.isEmpty())
            return;

        position = { juce::jlimit (cells.getX(), cells.getRight() - 1.0f, position.x),
                     juce::jlimit (cells.getY(), cells.getBottom() - 1.0f, position.y) };
        int step = 0;
        int pitch = 0;

        if (! cellAt (position, step, pitch))
            return;

        moved = true;
        int first = moveItems.front().start;
        int last = moveItems.front().start + moveItems.front().length;

        for (const auto& item : moveItems)
        {
            first = juce::jmin (first, item.start);
            last = juce::jmax (last, item.start + item.length);
        }

        const int stepShift = juce::jlimit (-first, juce::jmax (-first, owner.songSteps() - last), step - moveAnchorStep);
        const int anchorRow = rowOf (moveAnchorPitch);
        const int row = rowOf (pitch);
        int rowShift = anchorRow >= 0 && row >= 0 ? row - anchorRow : moveRow;
        std::vector<RollNote> placed;

        if (! shiftedNotes (stepShift, rowShift, placed))
        {
            rowShift = moveRow;

            if (! shiftedNotes (stepShift, rowShift, placed))
                return;
        }

        if (stepShift == moveStep && rowShift == moveRow)
            return;

        const bool newPitch = rowShift != moveRow;
        moveStep = stepShift;
        moveRow = rowShift;
        owner.moveRollOver (moveBase, moveItems, placed);
        owner.rollPicked = placed;

        if (newPitch)
            owner.previewPitch (gestureRows[(size_t) (anchorRow + rowShift)]);

        repaint();
    }

    void endMove()
    {
        moving = false;
        gestureRows.clear();
        moveBase.clear();
        moveItems.clear();

        if (moved)
            owner.saveRoll();
        else if (grabWasOnly)
            owner.rollPicked.clear();
        else
            owner.rollPicked = { grabbed };

        owner.endEdit();
        updateMouseCursor();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (pan.active)
        {
            panBy (event);
            return;
        }

        if (transposeDragging)
        {
            transposeDrag (event);
            return;
        }

        if (velocityDragging)
        {
            const int dragged = velocityAt (event.position.y);

            if (dragged != velocityShown)
            {
                velocityShown = dragged;
                owner.setRollVelocity (velocityTargets, velocityShown);
                repaint();
            }

            return;
        }

        if (keyNote >= 0)
        {
            playKey (keyPitchAt (event.position));
            return;
        }

        if (placing)
        {
            int step = 0;
            int pitch = 0;

            if (! cellAt (event.position, step, pitch))
                return;

            paintRollSpan (step, pitch);
            repaint();
            return;
        }

        if (moving)
        {
            dragMove (event.position, event.getDistanceFromDragStart());
            return;
        }

        if (selecting)
        {
            const float x = juce::jmin (selectAnchor.x, event.position.x);
            const float y = juce::jmin (selectAnchor.y, event.position.y);
            selectBox = { x, y,
                          std::abs (selectAnchor.x - event.position.x),
                          std::abs (selectAnchor.y - event.position.y) };

            if (selectBox.getWidth() >= 4.0f || selectBox.getHeight() >= 4.0f)
                pickInside (selectBox);

            repaint();
            return;
        }

        if (! resizing)
            return;

        // A drawn note keeps its first length until the mouse really moves.
        if (drawPending)
        {
            if (std::abs (event.getDistanceFromDragStartX()) < 4)
                return;

            drawPending = false;
        }

        int step = 0;
        int pitch = 0;

        if (! cellAt (event.position, step, pitch))
            return;

        const int total = owner.songSteps();
        int newStart = resizeStart;
        int newLength = juce::jmax (1, resizeEnd - resizeStart);

        if (resizeAtStart)
        {
            newStart = juce::jlimit (0, resizeEnd - 1, step);
            newLength = resizeEnd - newStart;
        }
        else
        {
            const int end = juce::jlimit (resizeStart + 1, total, step + 1);
            newLength = end - resizeStart;
        }

        int appliedStart = resizeStart;
        int appliedLength = newLength;

        if (owner.resizeRollOver (resizeBase, resizePitch, resizeStart, newStart, newLength, appliedStart, appliedLength))
        {
            for (auto& item : owner.rollPicked)
                if (item.pitch == resizePitch && item.start == resizeShownStart && item.length == resizeShownLength)
                {
                    item.start = appliedStart;
                    item.length = appliedLength;
                }

            resizeShownStart = appliedStart;
            resizeShownLength = appliedLength;
            repaint();
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (pan.end())
        {
            updateMouseCursor();
            return;
        }

        if (transposeDragging)
        {
            transposeDragging = false;
            transposeBase.clear();
            owner.saveRoll();
            owner.endEdit();
            updateMouseCursor();
            repaint();
            return;
        }

        if (velocityDragging)
        {
            velocityDragging = false;
            velocityTargets.clear();
            owner.saveRoll();
            owner.endEdit();
            repaint();
            return;
        }

        if (keyNote >= 0)
        {
            owner.rollKeyOff (keyNote);
            keyNote = -1;
            repaint();
        }

        if (moving)
        {
            endMove();
            return;
        }

        if (selecting)
        {
            const bool drag = selectBox.getWidth() >= 4.0f || selectBox.getHeight() >= 4.0f;
            selecting = false;

            if (! drag)
            {
                int step = 0;
                int pitch = 0;

                if (cellAt (selectAnchor, step, pitch))
                {
                    int start = 0;
                    int length = 0;

                    if (owner.noteSpan (step, pitch, start, length))
                    {
                        const bool only = owner.rollPicked.size() == 1
                                        && owner.rollPicked.front().start == start
                                        && owner.rollPicked.front().length == length
                                        && owner.rollPicked.front().pitch == pitch;

                        if (only)
                            owner.rollPicked.clear();
                        else
                            owner.rollPicked = { { start, length, pitch } };
                    }
                    else
                    {
                        owner.rollPicked.clear();
                    }
                }
            }

            selectBox = {};
            repaint();
            return;
        }

        if (! placing && ! resizing)
            return;

        placing = false;
        gestureRows.clear();
        resizing = false;
        drawPending = false;
        resizeBase.clear();
        owner.saveRoll();
        owner.endEdit();
        repaint();
    }

    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        if (event.mods.isCtrlDown())
        {
            // Shift can turn the wheel sideways, so take whichever direction moved.
            const float raw = std::abs (wheel.deltaY) >= std::abs (wheel.deltaX) ? wheel.deltaY : wheel.deltaX;
            const float up = wheel.isReversed ? -raw : raw;

            if (std::abs (up) < 0.01f)
                return;

            // A mouse notch is 120/256; a touchpad's smaller amounts add up to one.
            zoomCarry += up;

            if (std::abs (zoomCarry) < 0.4f)
                return;

            const bool inward = zoomCarry > 0.0f;
            zoomCarry = 0.0f;

            if (event.mods.isShiftDown())
            {
                owner.zoomBars (inward);
            }
            else
            {
                int step = 0;
                int pitch = -1;

                if (! owner.fold && ! cellAt (event.position, step, pitch))
                    pitch = -1;

                owner.zoomRows (inward, owner.fold ? -1 : pitch);
            }

            repaint();
            return;
        }

        if (std::abs (wheel.deltaY) < 0.01f)
            return;

        if (owner.fold)
            foldScroll = juce::jmax (0, foldScroll + (wheel.deltaY > 0.0f ? -1 : 1));
        else
            owner.nudgeLow (wheel.deltaY > 0.0f ? 1 : -1);

        repaint();
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        juce::ignoreUnused (files);
        return false;
    }

    void filesDropped (const juce::StringArray& files, int, int) override
    {
        juce::String error;

        if (! owner.assignFile (firstSoundFile (files), error) && error.isNotEmpty() && owner.onStatus)
            owner.onStatus (error);
    }

    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        juce::ignoreUnused (details);
        return false;
    }

    void itemDropped (const SourceDetails& details) override
    {
        if (owner.onClipDrop)
            owner.onClipDrop (details.description.toString().fromFirstOccurrenceOf ("clip:", false, false));
    }

private:
    struct RowLayout
    {
        float rowH = 1.0f;
        float usedH = 1.0f;
    };

    // A folded roll used to stretch the remaining pitches to fill the panel,
    // so the first note became a tall block. Rows stay the 24-note size.
    RowLayout layoutRows (juce::Rectangle<float> area, int rowCount) const
    {
        RowLayout layout;
        const int count = juce::jmax (1, rowCount);
        const float fitted = area.getHeight() / (float) count;
        const float natural = area.getHeight() / (float) owner.visibleRows;
        layout.rowH = juce::jmin (fitted, juce::jmax (8.0f, natural));
        layout.usedH = layout.rowH * (float) count;
        return layout;
    }

    std::vector<int> pitchRows (bool folded, int low, int foldOffset, const std::vector<RollNote>& notes,
                                int& totalOut, int& startOut) const
    {
        const int visibleRows = owner.visibleRows;
        std::vector<int> all;

        if (folded)
        {
            bool used[128] = {};

            for (const auto& note : notes)
                if (note.pitch >= KeyboardSynth::pianoLow && note.pitch <= KeyboardSynth::pianoHigh && note.length > 0)
                    used[note.pitch] = true;

            for (int pitch = KeyboardSynth::pianoHigh; pitch >= KeyboardSynth::pianoLow; --pitch)
                if (used[pitch])
                    all.push_back (pitch);
        }

        if (all.empty())
        {
            for (int pitch = KeyboardSynth::pianoHigh; pitch >= KeyboardSynth::pianoLow; --pitch)
                all.push_back (pitch);

            const int window = juce::jmin (visibleRows, (int) all.size());
            const int maxStart = juce::jmax (0, (int) all.size() - window);
            const int top = juce::jlimit (KeyboardSynth::pianoLow + window - 1, KeyboardSynth::pianoHigh, low + window - 1);
            const int start = juce::jlimit (0, maxStart, KeyboardSynth::pianoHigh - top);
            totalOut = (int) all.size();
            startOut = start;
            return std::vector<int> (all.begin() + start, all.begin() + start + window);
        }

        const int window = juce::jmin (visibleRows, (int) all.size());
        const int maxStart = juce::jmax (0, (int) all.size() - window);
        const int start = juce::jlimit (0, maxStart, foldOffset);
        totalOut = (int) all.size();
        startOut = start;
        return std::vector<int> (all.begin() + start, all.begin() + start + window);
    }

    void syncPitchScroll (int total, int fit, int start)
    {
        lastFit = juce::jmax (1, fit);
        pitchScroll.setRangeLimits (0.0, (double) juce::jmax (lastFit, total), juce::dontSendNotification);
        pitchScroll.setCurrentRange ((double) juce::jlimit (0, juce::jmax (0, total - lastFit), start),
                                     (double) lastFit, juce::dontSendNotification);
    }

    juce::Rectangle<int> fullGridBounds() const
    {
        auto area = getLocalBounds().withTrimmedTop (headerHeight).withTrimmedRight (pitchBarEdge).withTrimmedBottom (6);
        area.removeFromRight (pitchBarWidth + pitchBarGap);
        return area;
    }

    juce::Rectangle<int> gridBounds() const
    {
        auto area = fullGridBounds();

        if (owner.velocityLane || owner.transposeLane)
            area.removeFromBottom (juce::jmin (area.getHeight() / 2, (int) (laneMin + laneGap)));

        return area;
    }

    // Under the notes. A folded roll keeps its rows short, so the lane rises to fill what they leave.
    juce::Rectangle<float> laneBounds() const
    {
        if (! owner.velocityLane && ! owner.transposeLane)
            return {};

        const auto full = fullGridBounds().toFloat();
        const auto grid = gridBounds().toFloat();
        float top = grid.getBottom() + laneGap;

        if (owner.fold)
        {
            std::vector<RollNote> notes;
            int low = 48;

            {
                juce::SpinLock::ScopedLockType guard (owner.lock);
                notes = owner.rollNotes;
                low = owner.viewLow;
            }

            int scrollTotal = 0;
            int scrollStart = 0;
            const auto pitches = pitchRows (true, low, foldScroll, notes, scrollTotal, scrollStart);
            const auto rows = layoutRows (grid.withTrimmedLeft (noteGutter), juce::jmax (1, (int) pitches.size()));
            top = juce::jmin (top, grid.getY() + rows.usedH + laneGap);
        }

        return full.withTop (top);
    }

    // The lane's view: which steps are on screen and where the drawn cells sit.
    struct LaneView
    {
        juce::Rectangle<float> body;
        juce::Rectangle<float> inner;
        int barStart = 0;
        int columns = 1;
        int barSteps = 16;
        int total = 16;
        float rollX = 0.0f;
        float rollW = 1.0f;
    };

    LaneView laneView() const
    {
        LaneView view;
        const auto lane = laneBounds();
        view.body = lane.withTrimmedLeft (noteGutter);
        view.inner = view.body.reduced (0.0f, 7.0f);
        const auto cells = gridBounds().toFloat().withTrimmedLeft (noteGutter);
        view.rollX = std::floor (cells.getX());
        view.rollW = juce::jmax (1.0f, std::floor (cells.getRight()) - view.rollX);

        juce::SpinLock::ScopedLockType guard (owner.lock);
        view.barSteps = juce::jmax (1, owner.stepsPerBar);
        const int song = owner.songBars();
        const int shownBar = juce::jlimit (0, song - 1, owner.viewBar);
        const int shownBars = juce::jlimit (1, song - shownBar, owner.viewBars);
        view.barStart = shownBar * view.barSteps;
        view.columns = shownBars * view.barSteps;
        view.total = owner.songSteps();
        return view;
    }

    static float transposeX (const LaneView& view, double bar)
    {
        const double local = bar * (double) view.barSteps - (double) view.barStart;
        return view.rollX + (float) (local / (double) juce::jmax (1, view.columns)) * view.rollW;
    }

    static float transposeY (const LaneView& view, double semis)
    {
        const double share = semis / (double) KeyboardSynth::transposeRange;
        return view.inner.getCentreY() - (float) share * view.inner.getHeight() * 0.5f;
    }

    // Snaps to the grid step under x.
    static double transposeBarAt (const LaneView& view, float x)
    {
        const float along = (x - view.rollX) / view.rollW * (float) view.columns;
        const int step = juce::jlimit (0, view.total, view.barStart + juce::roundToInt (along));
        return (double) step / (double) view.barSteps;
    }

    static int transposeSemisAt (const LaneView& view, float y)
    {
        const float half = juce::jmax (1.0f, view.inner.getHeight() * 0.5f);
        const float share = (view.inner.getCentreY() - y) / half;
        return juce::jlimit (-KeyboardSynth::transposeRange, KeyboardSynth::transposeRange,
                             juce::roundToInt (share * (float) KeyboardSynth::transposeRange));
    }

    int transposeDotAt (juce::Point<float> position) const
    {
        const auto view = laneView();
        const auto points = owner.getTransposePoints();
        int best = -1;
        float bestGap = 8.0f;

        for (size_t index = 0; index < points.size(); ++index)
        {
            const float gap = position.getDistanceFrom ({ transposeX (view, points[index].bar),
                                                          transposeY (view, (double) points[index].semis) });

            if (gap <= bestGap)
            {
                bestGap = gap;
                best = (int) index;
            }
        }

        return best;
    }

    void transposeDown (const juce::MouseEvent& event)
    {
        auto points = owner.getTransposePoints();
        const int hit = transposeDotAt (event.position);

        if (event.mods.isPopupMenu())
        {
            if (hit < 0)
                return;

            owner.beginEdit();
            points.erase (points.begin() + hit);
            owner.setTransposePoints (points);
            owner.saveRoll();
            owner.endEdit();
            repaint();

            if (owner.onStatus)
                owner.onStatus ("Removed a transpose dot.");

            return;
        }

        const auto view = laneView();
        owner.beginEdit();
        transposeDragging = true;

        if (hit >= 0)
        {
            transposeHeld = points[(size_t) hit];
            points.erase (points.begin() + hit);
        }
        else
        {
            transposeHeld.bar = transposeBarAt (view, event.position.x);
            transposeHeld.semis = transposeSemisAt (view, event.position.y);
        }

        transposeBase = points;
        placeTransposeHeld();
        updateMouseCursor();
    }

    void transposeDrag (const juce::MouseEvent& event)
    {
        const auto view = laneView();
        transposeHeld.bar = transposeBarAt (view, event.position.x);
        transposeHeld.semis = transposeSemisAt (view, event.position.y);
        placeTransposeHeld();
    }

    // The held dot replaces any dot already on its step.
    void placeTransposeHeld()
    {
        auto points = transposeBase;
        points.erase (std::remove_if (points.begin(), points.end(), [this] (const KeyboardSynth::TransposePoint& point)
        {
            return std::abs (point.bar - transposeHeld.bar) < 1.0e-6;
        }), points.end());
        points.push_back (transposeHeld);
        owner.setTransposePoints (points);
        repaint();
    }

    void paintTransposeLane (juce::Graphics& g, juce::Rectangle<float> lane, int barStart, int columns,
                             int barSteps, int rollX, int rollW)
    {
        auto label = lane.withWidth (noteGutter);
        auto body = lane.withTrimmedLeft (noteGutter);
        g.setColour (juce::Colour (0xff14181c));
        g.fillRect (label);
        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("Transpose", label.reduced (4.0f, 0.0f), juce::Justification::centredLeft, false);

        g.setColour (juce::Colour (0xff1c2024));
        g.fillRect (body);
        g.setColour (juce::Colour (0xff2c3238));

        for (int column = barSteps; column < columns; column += barSteps)
            g.fillRect ((float) gridEdge (rollX, column, columns, rollW), body.getY(), 1.0f, body.getHeight());

        LaneView view;
        view.body = body;
        view.inner = body.reduced (0.0f, 7.0f);
        view.barStart = barStart;
        view.columns = columns;
        view.barSteps = juce::jmax (1, barSteps);
        view.rollX = (float) rollX;
        view.rollW = (float) juce::jmax (1, rollW);

        // An octave either way, then the centre line for no shift.
        for (const int semis : { 12, -12 })
            g.fillRect (body.getX(), std::round (transposeY (view, semis)), body.getWidth(), 1.0f);

        g.setColour (juce::Colour (0xff3a4046));
        g.fillRect (body.getX(), std::round (transposeY (view, 0)), body.getWidth(), 1.0f);

        const auto points = owner.getTransposePoints();
        const double firstBar = (double) barStart / (double) view.barSteps;
        const double lastBar = (double) (barStart + columns) / (double) view.barSteps;
        const auto bright = juce::Colour (0xffe7e9ea);

        if (points.empty())
        {
            g.setColour (juce::Colour (0xff6e7681));
            g.setFont (juce::FontOptions (11.0f));
            g.drawText ("Click to add a dot", body.reduced (6.0f, 2.0f), juce::Justification::topLeft, false);
        }
        else
        {
            juce::Path line;
            line.startNewSubPath (body.getX(), transposeY (view, transposeLineAt (points, firstBar)));

            for (const auto& point : points)
                if (point.bar > firstBar && point.bar < lastBar)
                    line.lineTo (transposeX (view, point.bar), transposeY (view, (double) point.semis));

            line.lineTo (body.getRight(), transposeY (view, transposeLineAt (points, lastBar)));
            g.saveState();
            g.reduceClipRegion (body.getSmallestIntegerContainer());
            g.setColour (bright.withAlpha (0.85f));
            g.strokePath (line, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            for (const auto& point : points)
            {
                if (point.bar < firstBar - 1.0e-6 || point.bar > lastBar + 1.0e-6)
                    continue;

                const float x = transposeX (view, point.bar);
                const float y = transposeY (view, (double) point.semis);
                const bool held = transposeDragging && std::abs (point.bar - transposeHeld.bar) < 1.0e-6;
                const float r = held ? 4.5f : 3.5f;
                g.setColour (juce::Colour (0xff0c0c0c));
                g.fillEllipse (x - r - 1.0f, y - r - 1.0f, (r + 1.0f) * 2.0f, (r + 1.0f) * 2.0f);
                g.setColour (bright);
                g.fillEllipse (x - r, y - r, r * 2.0f, r * 2.0f);
            }

            g.restoreState();
        }

        g.setColour (juce::Colour (0xff6e7681));
        g.setFont (juce::FontOptions (10.0f));
        g.drawText ("+24", label.reduced (4.0f, 2.0f), juce::Justification::topRight, false);
        g.drawText ("-24", label.reduced (4.0f, 2.0f), juce::Justification::bottomRight, false);

        if (transposeDragging)
        {
            const auto text = transposeHeld.semis > 0 ? "+" + juce::String (transposeHeld.semis) + " st"
                                                      : juce::String (transposeHeld.semis) + " st";
            g.setColour (bright);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (text, body.reduced (6.0f, 2.0f), juce::Justification::topRight, false);
        }
    }

    int velocityAt (float y) const
    {
        const auto lane = laneBounds().reduced (0.0f, 4.0f);

        if (lane.getHeight() <= 1.0f)
            return 108;

        const float amount = (lane.getBottom() - y) / lane.getHeight();
        return juce::jlimit (1, 127, 1 + juce::roundToInt (amount * 126.0f));
    }

    // Notes whose bar sits under x. A picked note brings the rest of the picked notes with it.
    // Right-click on the velocity lane: every note, or the selected ones, to full velocity.
    // Grabbed notes come in softer (their level against the loudest note), so this levels them.
    void showVelocityMenu()
    {
        std::vector<RollNote> all;

        {
            juce::SpinLock::ScopedLockType guard (owner.lock);
            all = owner.rollNotes;
        }

        const auto picked = owner.liveRollPicked();
        juce::PopupMenu menu;
        menu.setLookAndFeel (&getLookAndFeel());
        menu.addItem (1, "All notes to 100%", ! all.empty());
        menu.addItem (2, "Selected notes to 100%", ! picked.empty());
        menu.showMenuAsync (juce::PopupMenu::Options(),
                            [safe = juce::Component::SafePointer<RollPanel> (this), all, picked] (int result)
        {
            if (safe == nullptr || (result != 1 && result != 2))
                return;

            safe->owner.setRollVelocity (result == 1 ? all : picked, 127);
            safe->owner.saveRoll();
            safe->repaint();
        });
    }

    std::vector<RollNote> velocityTargetsAt (float x) const
    {
        const auto cells = gridBounds().toFloat().withTrimmedLeft (noteGutter);
        std::vector<RollNote> notes;
        std::vector<RollNote> picked;
        int barStart = 0;
        int columns = 1;

        {
            juce::SpinLock::ScopedLockType guard (owner.lock);
            notes = owner.rollNotes;
            const int barSteps = juce::jmax (1, owner.stepsPerBar);
            const int song = owner.songBars();
            const int shownBar = juce::jlimit (0, song - 1, owner.viewBar);
            const int shownBars = juce::jlimit (1, song - shownBar, owner.viewBars);
            barStart = shownBar * barSteps;
            columns = shownBars * barSteps;
        }

        picked = owner.liveRollPicked();
        const int rollX = (int) std::floor (cells.getX());
        const int rollW = juce::jmax (1, (int) std::floor (cells.getRight()) - rollX);
        const float reach = juce::jmax (6.0f, (float) rollW / (float) columns * 0.5f);
        int bestStart = -1;
        float bestGap = reach;

        for (const auto& note : notes)
        {
            const int local = note.start - barStart;

            if (local < 0 || local >= columns)
                continue;

            const float stem = (float) gridEdge (rollX, local, columns, rollW) + 3.0f;
            const float gap = std::abs (stem - x);

            if (gap <= bestGap)
            {
                bestGap = gap;
                bestStart = note.start;
            }
        }

        std::vector<RollNote> found;

        if (bestStart < 0)
            return found;

        for (const auto& note : notes)
            if (note.start == bestStart)
                found.push_back (note);

        for (const auto& note : found)
            for (const auto& item : picked)
                if (item.start == note.start && item.length == note.length && item.pitch == note.pitch)
                    return picked;

        return found;
    }

    void paintLane (juce::Graphics& g, const std::vector<RollNote>& notes, int barStart, int columns,
                    int barSteps, int rollX, int rollW)
    {
        const auto lane = laneBounds();

        if (lane.isEmpty())
            return;

        if (owner.transposeLane)
        {
            paintTransposeLane (g, lane, barStart, columns, barSteps, rollX, rollW);
            return;
        }

        auto label = lane.withWidth (noteGutter);
        auto body = lane.withTrimmedLeft (noteGutter);
        g.setColour (juce::Colour (0xff14181c));
        g.fillRect (label);
        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("Velocity", label.reduced (4.0f, 0.0f), juce::Justification::centredLeft, false);

        g.setColour (juce::Colour (0xff1c2024));
        g.fillRect (body);
        g.setColour (juce::Colour (0xff2c3238));

        for (int column = barSteps; column < columns; column += barSteps)
            g.fillRect ((float) gridEdge (rollX, column, columns, rollW), body.getY(), 1.0f, body.getHeight());

        g.fillRect (body.getX(), body.getCentreY(), body.getWidth(), 1.0f);

        const auto inner = body.reduced (0.0f, 4.0f);
        const auto picked = owner.liveRollPicked();

        for (const auto& note : notes)
        {
            const int local = note.start - barStart;

            if (local < 0 || local >= columns)
                continue;

            bool chosen = false;

            for (const auto& item : picked)
                if (item.start == note.start && item.length == note.length && item.pitch == note.pitch)
                {
                    chosen = true;
                    break;
                }

            const float x = (float) gridEdge (rollX, local, columns, rollW) + 1.0f;
            const float height = inner.getHeight() * (float) juce::jlimit (1, 127, note.velocity) / 127.0f;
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

    int keyPitchAt (juce::Point<float> position) const
    {
        auto grid = gridBounds().toFloat();
        auto keyColumn = juce::Rectangle<float> (grid.getX(), grid.getY(), noteGutter, grid.getHeight());

        if (! keyColumn.contains (position))
            return -1;

        std::vector<RollNote> notes;
        bool folded = false;
        int low = 48;

        {
            juce::SpinLock::ScopedLockType guard (owner.lock);
            notes = owner.rollNotes;
            folded = owner.fold;
            low = owner.viewLow;
        }

        int scrollTotal = 0;
        int scrollStart = 0;
        const auto pitches = pitchRows (folded, low, foldScroll, notes, scrollTotal, scrollStart);
        const int rowCount = juce::jmax (1, (int) pitches.size());
        const auto rows = layoutRows (keyColumn, rowCount);

        if (pitches.empty() || rows.rowH <= 0.0f || position.y >= keyColumn.getY() + rows.usedH)
            return -1;

        const int row = juce::jlimit (0, rowCount - 1, (int) ((position.y - keyColumn.getY()) / rows.rowH));
        const int pitch = pitches[(size_t) row];
        return pitch >= 0 && pitch <= 127 ? pitch : -1;
    }

    void playKey (int pitch)
    {
        if (pitch == keyNote)
            return;

        if (keyNote >= 0)
            owner.rollKeyOff (keyNote);

        keyNote = pitch;

        if (keyNote >= 0)
            owner.rollKeyOn (keyNote, 0.9f);

        repaint();
    }

    // Moves the view by whole bars and rows as the middle-button hand moves.
    void panBy (const juce::MouseEvent& event)
    {
        const auto cells = gridBounds().toFloat().withTrimmedLeft (noteGutter);
        std::vector<RollNote> notes;
        bool folded = false;
        int low = 48;

        {
            juce::SpinLock::ScopedLockType guard (owner.lock);
            notes = owner.rollNotes;
            folded = owner.fold;
            low = owner.viewLow;
        }

        int scrollTotal = 0;
        int scrollStart = 0;
        const auto pitches = pitchRows (folded, low, foldScroll, notes, scrollTotal, scrollStart);
        const auto rows = layoutRows (cells, juce::jmax (1, (int) pitches.size()));
        const int song = owner.songBars();
        const int shownBar = juce::jlimit (0, juce::jmax (0, song - 1), owner.viewBar);
        const int shownBars = juce::jlimit (1, juce::jmax (1, song - shownBar), owner.viewBars);
        int bars = 0;
        int rowsMoved = 0;
        pan.drag (event, cells.getWidth() / (float) shownBars, rows.rowH, bars, rowsMoved);

        // Dragging right brings earlier bars in; dragging down brings higher notes in.
        if (bars != 0 && owner.viewBars < song)
            owner.nudgeBar (-bars);

        if (rowsMoved != 0)
        {
            if (folded)
                foldScroll = juce::jmax (0, foldScroll - rowsMoved);
            else
                owner.nudgeLow (rowsMoved);
        }

        if (bars != 0 || rowsMoved != 0)
            repaint();
    }

    bool cellAt (juce::Point<float> position, int& step, int& pitch) const
    {
        auto cells = gridBounds().toFloat().withTrimmedLeft (noteGutter);

        if (! cells.contains (position))
            return false;

        std::vector<RollNote> notes;
        bool folded = false;
        int low = 48;

        {
            juce::SpinLock::ScopedLockType guard (owner.lock);
            notes = owner.rollNotes;
            folded = owner.fold;
            low = owner.viewLow;
        }

        int scrollTotal = 0;
        int scrollStart = 0;
        const auto pitches = (placing || moving) && ! gestureRows.empty()
                                 ? gestureRows
                                 : pitchRows (folded, low, foldScroll, notes, scrollTotal, scrollStart);
        const int rowCount = juce::jmax (1, (int) pitches.size());
        const auto rows = layoutRows (cells, rowCount);

        if (pitches.empty() || rows.rowH <= 0.0f || position.y >= cells.getY() + rows.usedH)
            return false;

        const int row = juce::jlimit (0, rowCount - 1, (int) ((position.y - cells.getY()) / rows.rowH));
        const int barSteps = juce::jmax (1, owner.stepsPerBar);
        const int song = owner.songBars();
        const int shownBar = juce::jlimit (0, song - 1, owner.viewBar);
        const int shownBars = juce::jlimit (1, song - shownBar, owner.viewBars);
        const int columns = shownBars * barSteps;
        const int column = juce::jlimit (0, columns - 1, (int) ((position.x - cells.getX()) / (cells.getWidth() / (float) columns)));
        pitch = pitches[(size_t) row];
        step = shownBar * barSteps + column;
        return true;
    }

    bool edgeAt (juce::Point<float> position, bool& atStart, int* startOut = nullptr, int* lengthOut = nullptr, int* pitchOut = nullptr) const
    {
        // The pen keeps its cursor and draws; note edges resize only with the pen off.
        if (owner.isPencil())
            return false;

        int step = 0;
        int pitch = 0;

        if (! cellAt (position, step, pitch))
            return false;

        int start = 0;
        int length = 0;

        if (! owner.noteSpan (step, pitch, start, length))
            return false;

        auto cells = gridBounds().toFloat().withTrimmedLeft (noteGutter);
        const int barSteps = juce::jmax (1, owner.stepsPerBar);
        const int shownBars = juce::jlimit (1, owner.songBars() - owner.viewBar, owner.viewBars);
        const int columns = shownBars * barSteps;
        const float colW = cells.getWidth() / (float) juce::jmax (1, columns);
        const int barStart = owner.viewBar * barSteps;
        const int local = start - barStart;
        const int from = juce::jmax (0, local);
        const int to = juce::jmin (columns, local + length);
        const float left = cells.getX() + colW * (float) from;
        const float right = cells.getX() + colW * (float) to;
        const float edge = juce::jlimit (3.0f, juce::jmax (3.0f, colW * 0.45f), 8.0f);
        const bool shortNote = right - left <= edge * 2.0f + 1.0f;
        const bool onStart = local >= 0 && (shortNote ? position.x < (left + right) * 0.5f : position.x <= left + edge);
        const bool onEnd = local + length <= columns && (shortNote ? position.x >= (left + right) * 0.5f : position.x >= right - edge);

        if (! onStart && ! onEnd)
            return false;

        atStart = onStart && ! onEnd;
        if (startOut != nullptr)
            *startOut = start;
        if (lengthOut != nullptr)
            *lengthOut = length;
        if (pitchOut != nullptr)
            *pitchOut = pitch;
        return true;
    }

    void pickInside (juce::Rectangle<float> area)
    {
        std::vector<RollNote> notes;
        bool folded = false;
        int low = 48;
        int shownBar = 0;
        int shownBars = 4;
        int barSteps = 16;

        {
            juce::SpinLock::ScopedLockType guard (owner.lock);
            notes = owner.rollNotes;
            folded = owner.fold;
            low = owner.viewLow;
            shownBar = owner.viewBar;
            shownBars = owner.viewBars;
            barSteps = juce::jmax (1, owner.stepsPerBar);
        }

        auto cells = gridBounds().toFloat().withTrimmedLeft (noteGutter);
        int scrollTotal = 0;
        int scrollStart = 0;
        const auto pitches = pitchRows (folded, low, foldScroll, notes, scrollTotal, scrollStart);
        const int rowCount = juce::jmax (1, (int) pitches.size());
        const auto rows = layoutRows (cells, rowCount);
        const float rowH = rows.rowH;
        shownBar = juce::jlimit (0, owner.songBars() - 1, shownBar);
        shownBars = juce::jlimit (1, owner.songBars() - shownBar, shownBars);
        const int columns = shownBars * barSteps;
        const float colW = cells.getWidth() / (float) juce::jmax (1, columns);
        const int barStart = shownBar * barSteps;
        std::vector<RollNote> picked;

        for (const auto& note : notes)
        {
            if (note.length < 1)
                continue;

            int row = -1;

            for (int index = 0; index < rowCount; ++index)
                if (pitches[(size_t) index] == note.pitch)
                {
                    row = index;
                    break;
                }

            if (row < 0)
                continue;

            const int local = note.start - barStart;

            if (local >= columns || local + note.length <= 0)
                continue;

            const int from = juce::jmax (0, local);
            const int to = juce::jmin (columns, local + note.length);
            auto block = juce::Rectangle<float> (cells.getX() + colW * (float) from + 1.0f,
                                                 cells.getY() + rowH * (float) row + 1.0f,
                                                 juce::jmax (1.0f, colW * (float) (to - from) - 2.0f),
                                                 juce::jmax (1.0f, rowH - 2.0f));

            if (block.intersects (area))
                picked.push_back (note);
        }

        owner.rollPicked = std::move (picked);
    }

    static constexpr float noteGutter = 54.0f;
    // How far down each key is drawn, 1 pressed to 0 up, so a released key rises gently.
    float keyGlow[128] {};
    double keyGlowMs = 0.0;

public:
    bool keysFading = false;

private:

    void paintRollCell (int step, int pitch)
    {
        if (paintOn)
        {
            if (owner.rollHits (step, pitch))
                return;

            owner.commitRoll (step, 1, pitch, false);
            owner.previewPitch (pitch);
            return;
        }

        int removedStart = 0;
        int removedLength = 0;
        owner.carveRoll (step, pitch);
    }

    void paintRollSpan (int step, int pitch)
    {
        const int originStep = paintStep;
        const int originPitch = paintPitch;
        const auto& rows = gestureRows;
        int originRow = -1;
        int nextRow = -1;

        for (int index = 0; index < (int) rows.size(); ++index)
        {
            if (rows[(size_t) index] == originPitch)
                originRow = index;

            if (rows[(size_t) index] == pitch)
                nextRow = index;
        }

        if (originRow < 0 || nextRow < 0)
        {
            if (step != originStep || pitch != originPitch)
            {
                paintRollCell (step, pitch);
                paintStep = step;
                paintPitch = pitch;
            }

            return;
        }

        const int stepSpan = step - originStep;
        const int rowSpan = nextRow - originRow;
        const int count = juce::jmax (std::abs (stepSpan), std::abs (rowSpan));

        if (count <= 0)
            return;

        for (int index = 1; index <= count; ++index)
        {
            const int crossedStep = originStep + (stepSpan * index) / count;
            const int crossedRow = originRow + (rowSpan * index) / count;
            const int crossedPitch = rows[(size_t) juce::jlimit (0, (int) rows.size() - 1, crossedRow)];

            if (crossedStep == paintStep && crossedPitch == paintPitch)
                continue;

            paintRollCell (crossedStep, crossedPitch);
            paintStep = crossedStep;
            paintPitch = crossedPitch;
        }
    }

    KeyboardSynth& owner;
    IconButton rewind, play, record, loop;
    juce::TextButton clear, bounce, soundButton, previous, next, foldButton, velocityButton, transposeButton, gridButton;
    ToolIcon pencilButton, hearButton;
    juce::TextButton barsButton;
    juce::TextButton lengthButton;
    LevelDial level;
    juce::Label barLabel;
    bool placing = false;
    bool drawPending = false;
    bool paintOn = true;
    std::vector<int> gestureRows;
    static constexpr int pitchBarWidth = 10;
    static constexpr int pitchBarGap = 4;
    static constexpr int pitchBarEdge = 4;
    juce::ScrollBar pitchScroll { true };
    int foldScroll = 0;
    int lastFit = KeyboardSynth::defaultRows;
    float zoomCarry = 0.0f;
    GridPan pan;
    // Transpose lane drag: the dots without the one being dragged, and that dot.
    bool transposeDragging = false;
    std::vector<KeyboardSynth::TransposePoint> transposeBase;
    KeyboardSynth::TransposePoint transposeHeld;
    int paintStep = -1;
    int paintPitch = -1;
    bool resizing = false;
    bool resizeAtStart = false;
    int resizePitch = 60;
    int resizeStart = 0;
    int resizeEnd = 1;
    int resizeShownStart = 0;
    int resizeShownLength = 1;
    std::vector<RollNote> resizeBase;
    bool velocityDragging = false;
    int velocityShown = 0;
    std::vector<RollNote> velocityTargets;
    static constexpr float laneMin = 84.0f;
    static constexpr float laneGap = 6.0f;
    int keyNote = -1;
    bool selecting = false;
    juce::Point<float> selectAnchor;
    juce::Rectangle<float> selectBox;
    bool moving = false;
    bool moved = false;
    bool grabWasOnly = false;
    int moveAnchorStep = 0;
    int moveAnchorPitch = 60;
    int moveStep = 0;
    int moveRow = 0;
    RollNote grabbed;
    std::vector<RollNote> moveBase;
    std::vector<RollNote> moveItems;
};

struct KeyboardSynth::PlaitsBank
{
    PlaitsTone tone[KeyboardSynth::voicesCount];
    PlaitsTone carrier[3];
};

KeyboardSynth::KeyboardSynth()
    : plaitsBank (std::make_unique<PlaitsBank>()),
      keys (std::make_unique<KeysPanel> (*this)),
      roll (std::make_unique<RollPanel> (*this))
{
    for (int slot = 0; slot < voicesCount; ++slot)
        voices[slot].tone = &plaitsBank->tone[slot];

    for (int note = 0; note < 128; ++note)
    {
        recordStart[note] = -1;
        arpRecordStart[note] = -1;
    }

    startTimerHz (20);
}

KeyboardSynth::~KeyboardSynth()
{
    rollPiano.store (nullptr);
    stopTimer();

    if (rollSavePending || rollDirty.load())
        saveRoll();
}

juce::Component* KeyboardSynth::panel() { return keys.get(); }
juce::Component* KeyboardSynth::rollPanel() { return roll.get(); }

void KeyboardSynth::setStorage (const juce::File& folder)
{
    storage = folder;
    storage.createDirectory();
}

void KeyboardSynth::setFormatManager (juce::AudioFormatManager* next)
{
    formats = next;
}

juce::String KeyboardSynth::midiNoteName (int note) const
{
    if (note < 0 || note > 127)
        return "None";

    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[note % 12]) + juce::String (note / 12 - 1);
}

void KeyboardSynth::timerCallback()
{
    if (previewNote >= 0 && (juce::int32) (juce::Time::getMillisecondCounter() - previewUntilMs) >= 0)
        endPreview();

    if (keys != nullptr)
        keys->repaintKeys();

    bool playing = false;
    bool held = false;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        playing = rollOn;
        held = heldBits[0] != 0 || heldBits[1] != 0;
    }

    if (roll != nullptr && (playing || held || heardStep.load() >= 0 || roll->keysFading))
        roll->repaint();

    flushRecordedNotes();

    if (rollDirty.exchange (false) && ! rollSavePending)
    {
        rollSavePending = true;
        rollSaveSince = juce::Time::getMillisecondCounterHiRes();
    }

    if (rollSavePending && (! isRollRecording() || juce::Time::getMillisecondCounterHiRes() - rollSaveSince >= 2000.0))
    {
        rollSavePending = false;
        saveRoll();
    }

    if (playing || heardStep.load() >= 0)
    {
        const int step = heardStep.load();
        int perBar = 16;
        int shown = 0;
        int window = 4;
        bool chased = false;

        {
            juce::SpinLock::ScopedLockType guard (lock);
            perBar = juce::jmax (1, stepsPerBar);
            const int song = songBars();
            window = juce::jlimit (1, song, juce::jmax (1, viewBars));
            shown = juce::jlimit (0, juce::jmax (0, song - window), viewBar);

            if (step >= 0)
            {
                const int bar = step / perBar;

                if (bar >= 0 && bar < song && (bar < shown || bar >= shown + window))
                {
                    viewBar = juce::jlimit (0, juce::jmax (0, song - window), bar);
                    chased = true;
                }

                // Rows scrolled by hand in the last few seconds stay where they were put.
                if (! fold && juce::Time::getMillisecondCounterHiRes() - pitchScrolledMs > 4000.0)
                {
                    int lowest = 128;
                    int highest = -1;

                    for (const auto& note : rollNotes)
                        if (note.pitch >= 0 && note.pitch < 128 && note.length > 0
                            && step >= note.start && step < note.start + note.length)
                        {
                            lowest = juce::jmin (lowest, note.pitch);
                            highest = juce::jmax (highest, note.pitch);
                        }

                    if (highest >= 0)
                    {
                        const int span = visibleRows;
                        const int topPitch = viewLow + span - 1;

                        // A chord wider than the window must not tug the rows back and forth.
                        if (! (highest >= viewLow && lowest <= topPitch))
                        {
                            viewLow = lowest > topPitch
                                          ? juce::jlimit (pianoLow, pianoHigh - span + 1, lowest)
                                          : juce::jlimit (pianoLow, pianoHigh - span + 1, highest - span + 1);
                            chased = true;
                        }
                    }
                }
            }
        }

        if (chased && roll != nullptr)
            roll->refresh();
    }

    if (! playing && rollRecord)
        setRollRecording (false);

    if (playing != wasPlaying)
    {
        wasPlaying = playing;
        // Smooth while it plays; slower while it rests.
        startTimerHz (playing ? 60 : 20);

        if (roll != nullptr)
            roll->refresh();

        if (onRoll)
            onRoll (playing);
    }
}

int KeyboardSynth::keyStart() const
{
    const int span = juce::jlimit (1, 4, keyOctaves) * 12;
    const int wanted = (getOctave() + 1) * 12;
    return juce::jlimit (0, 128 - span, wanted);
}

void KeyboardSynth::setKeyOctaves (int count)
{
    count = juce::jlimit (1, 4, count);

    edit ([this, count]
    {
        keyOctaves = count;
    });

    if (keys != nullptr)
        keys->refreshTone();

    saveRoll();
}

KeyboardSynth::Patch KeyboardSynth::getPatch() const
{
    juce::SpinLock::ScopedLockType guard (lock);
    return patch;
}

void KeyboardSynth::setLivePatch (const Patch& next)
{
    juce::SpinLock::ScopedLockType guard (lock);
    patch = sanitizePatch (next);
    applyPolyphony();
}

void KeyboardSynth::replacePatch (const Patch& next)
{
    edit ([this, next]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        patch = sanitizePatch (next);
        applyPolyphony();
    });

    saveRoll();

    if (keys != nullptr)
        keys->refreshTone();

    if (roll != nullptr)
        roll->repaint();
}

void KeyboardSynth::loadFactory (int index)
{
    replacePatch (factoryPatch (index));

    if (index == 0)
        setOctave (2);
}

juce::File presetFolder (const juce::File& storage)
{
    return storage.getChildFile ("synth-presets");
}

juce::File patchRootSetting (const juce::File& storage, int model)
{
    return storage.getChildFile (model == 2 ? "mega-patch-folder.txt" : "synth-patch-folder.txt");
}

juce::File KeyboardSynth::patchRoot() const
{
    if (storage == juce::File())
        return {};

    const int model = getPatch().model;
    const auto chosen = patchRootSetting (storage, model).loadFileAsString().trim();

    if (chosen.isNotEmpty() && juce::File::isAbsolutePath (chosen) && juce::File (chosen).isDirectory())
        return juce::File (chosen);

    return storage.getChildFile (model == 2 ? "Mega Patches" : "Synth Patches");
}

bool KeyboardSynth::hasCustomPatchRoot() const
{
    return storage != juce::File() && patchRootSetting (storage, getPatch().model).loadFileAsString().trim().isNotEmpty();
}

void KeyboardSynth::setPatchRoot (const juce::File& folder)
{
    if (storage == juce::File())
        return;

    if (folder == juce::File())
        patchRootSetting (storage, getPatch().model).deleteFile();
    else
        patchRootSetting (storage, getPatch().model).replaceWithText (folder.getFullPathName());

    preparePatchRoot();
}

// The starting folders, and presets saved before folders, moved in once.
void KeyboardSynth::preparePatchRoot() const
{
    const auto root = patchRoot();

    if (root == juce::File() || ! root.createDirectory())
        return;

    if (getPatch().model == 2)
    {
        for (int index = 0; index < Mega::folderCount; ++index)
            root.getChildFile (Mega::folderNames[index]).createDirectory();

        return;
    }

    for (int index = 0; index < Sh101::folderCount; ++index)
        root.getChildFile (Sh101::folderNames[index]).createDirectory();

    const auto moved = storage.getChildFile ("synth-presets-moved");

    if (moved.existsAsFile())
        return;

    for (const auto& old : presetFolder (storage).findChildFiles (juce::File::findFiles, false, "*.json"))
    {
        const auto target = root.getChildFile (old.getFileNameWithoutExtension() + patchExtension);

        if (! target.exists())
            old.copyFileTo (target);
    }

    moved.replaceWithText ("1");
}

bool KeyboardSynth::writePatchFile (const juce::File& file) const
{
    return writePatchFile (file, getPatch());
}

bool KeyboardSynth::writePatchFile (const juce::File& file, const Patch& sound) const
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("format", "Web Sampler synth patch"); // The file marker from before the rename; kept so patches open.
    root->setProperty ("version", 1);
    root->setProperty ("patch", patchToVar (sound));
    return file.getParentDirectory().createDirectory()
        && file.replaceWithText (juce::JSON::toString (juce::var (root)));
}

bool KeyboardSynth::readPatchFile (const juce::File& file)
{
    const auto parsed = juce::JSON::parse (file);
    const auto* object = parsed.getDynamicObject();

    if (object == nullptr || ! object->hasProperty ("patch"))
    {
        if (onStatus)
            onStatus (file.getFileName() + " is not a synth patch.");

        return false;
    }

    setLivePatch (patchFromVar (object->getProperty ("patch"), getPatch()));
    return true;
}

bool KeyboardSynth::savePatchTo (const juce::File& folder, const juce::String& name, juce::File& saved)
{
    const auto safe = safePresetName (name);

    if (safe.isEmpty())
    {
        if (onStatus)
            onStatus ("Name the patch with letters or numbers.");

        return false;
    }

    const auto target = folder.getChildFile (safe + patchExtension);

    if (! writePatchFile (target))
    {
        if (onStatus)
            onStatus ("Could not save the patch.");

        return false;
    }

    saved = target;

    if (onStatus)
        onStatus ("Saved " + safe + " in " + folder.getFileName() + ".");

    return true;
}

juce::StringArray KeyboardSynth::userPresetNames() const
{
    juce::StringArray names;

    if (storage == juce::File())
        return names;

    for (const auto& file : presetFolder (storage).findChildFiles (juce::File::findFiles, false, "*.json"))
        names.add (file.getFileNameWithoutExtension());

    names.sort (true);
    return names;
}

void KeyboardSynth::previewUserPreset (const juce::String& name)
{
    const auto safe = safePresetName (name);

    if (safe.isEmpty() || storage == juce::File())
        return;

    const auto parsed = juce::JSON::parse (presetFolder (storage).getChildFile (safe + ".json"));
    const auto* object = parsed.getDynamicObject();

    if (object == nullptr)
        return;

    setLivePatch (patchFromVar (object->getProperty ("patch"), getPatch()));
}

void KeyboardSynth::loadUserPreset (const juce::String& name)
{
    const auto safe = safePresetName (name);

    if (safe.isEmpty() || storage == juce::File())
        return;

    const auto parsed = juce::JSON::parse (presetFolder (storage).getChildFile (safe + ".json"));
    const auto* object = parsed.getDynamicObject();

    if (object == nullptr)
        return;

    replacePatch (patchFromVar (object->getProperty ("patch"), getPatch()));
}

bool KeyboardSynth::savePreset (const juce::String& name)
{
    const auto safe = safePresetName (name);

    if (safe.isEmpty())
    {
        if (onStatus)
            onStatus ("Name the preset with letters or numbers.");

        return false;
    }

    for (int index = 0; index < Sh101::presetCount; ++index)
    {
        if (safe.equalsIgnoreCase (Sh101::presetNames[index]))
        {
            if (onStatus)
                onStatus ("That name is a built-in sound.");

            return false;
        }
    }

    if (storage == juce::File())
    {
        if (onStatus)
            onStatus ("Could not save the preset.");

        return false;
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("patch", patchToVar (getPatch()));
    auto folder = presetFolder (storage);

    if (! folder.createDirectory())
    {
        if (onStatus)
            onStatus ("Could not save the preset.");

        return false;
    }

    if (! folder.getChildFile (safe + ".json").replaceWithText (juce::JSON::toString (juce::var (root))))
    {
        if (onStatus)
            onStatus ("Could not save the preset.");

        return false;
    }

    if (onStatus)
        onStatus ("Saved preset " + safe + ".");

    return true;
}

void KeyboardSynth::deletePreset (const juce::String& name)
{
    const auto safe = safePresetName (name);

    if (safe.isEmpty() || storage == juce::File())
        return;

    presetFolder (storage).getChildFile (safe + ".json").deleteFile();

    if (onStatus)
        onStatus ("Deleted preset " + safe + ".");
}

void KeyboardSynth::fillCarrier (float* dest, int num, double rate)
{
    if (dest == nullptr || num <= 0)
        return;

    juce::SpinLock::ScopedLockType guard (lock);

    int midiNotes[3];
    int count = 0;

    for (int midi = 0; midi < 128 && count < 3; ++midi)
    {
        const auto bit = (juce::uint64) 1 << (midi % 64);

        if ((heldBits[midi < 64 ? 0 : 1] & bit) != 0)
            midiNotes[count++] = midi;
    }

    if (count == 0)
    {
        midiNotes[0] = 60;
        count = 1;
    }

    Oscillator left = patch.a;
    Oscillator right = patch.b;

    if (left.shape <= 0 && right.shape <= 0)
        left.shape = 1;

    for (int index = 0; index < num; ++index)
    {
        float sum = 0.0f;

        for (int note = 0; note < count; ++note)
        {
            const double deltaA = oscDelta (midiNotes[note], left, rate);
            const double deltaB = oscDelta (midiNotes[note], right, rate);
            sum += takeOsc (left.shape, carrierPhaseA, deltaA, carrierNoiseA) * left.level;
            sum += takeOsc (right.shape, carrierPhaseB, deltaB, carrierNoiseB) * right.level;
        }

        dest[index] = sum / (float) count;
    }
}

void KeyboardSynth::startVoice (Voice& voice, const Patch& sound, int note, float velocity, bool keepWave,
                               double glideFrom, juce::uint32& random)
{
    juce::ignoreUnused (sound, velocity);
    const auto next = [&random]
    {
        random = random * 1664525u + 1013904223u;
        return (double) (random >> 8) / 16777216.0;
    };

    if (! keepWave)
    {
        // Free-running oscillators: each note starts its waves at a random place,
        // so stacked notes and unison copies never line up the same way twice.
        voice.phase = next();
        voice.phaseB = next();
        voice.subOsc = next();

        for (int copy = 0; copy < 8; ++copy)
        {
            voice.uniA[copy] = next();
            voice.uniB[copy] = next();
        }

        voice.filtLow = voice.filtBand = voice.filtLowR = voice.filtBandR = 0.0f;
        voice.filt2Low = voice.filt2Band = voice.filt2LowR = voice.filt2BandR = 0.0f;
        voice.envelope = 0.0f;
        voice.filterEnvelope = 0.0f;
        voice.pitchNow = glideFrom >= 0.0 ? glideFrom : (double) note;
    }
    else if (glideFrom >= 0.0)
        voice.pitchNow = glideFrom;
    else
        voice.pitchNow = (double) note;

    voice.filterStage = 0;
    // A few cents of drift per note, the way analog oscillators never sit exactly in tune.
    voice.drift = (float) (next() * 2.0 - 1.0) * 2.5f;
    voice.lfoPhase = 0.0;
    voice.lfoHeld = (float) (next() * 2.0 - 1.0);
}

void KeyboardSynth::renderVoice (Voice& voice, const Patch& sound, double deviceRate, double fileRate, int root,
                                 float& outLeft, float& outRight) const
{
    // Decay and release are nearly done at the time shown, so a third of it is the time constant.
    const auto coeff = [deviceRate] (double seconds)
    {
        return (float) (1.0 - std::exp (-3.0 / (juce::jmax (0.001, seconds) * deviceRate)));
    };

    if (! voice.held && voice.stage != 3)
        voice.stage = 3;

    if (! voice.held && voice.filterStage != 3)
        voice.filterStage = 3;

    // Attack rises in a straight line to full; decay and release fall on a curve.
    const auto runEnvelope = [&] (float& level, int& stage, float attack, float decay, float sustain, float release)
    {
        if (stage == 0)
        {
            level += (float) (1.0 / (juce::jmax (0.001, (double) attack) * deviceRate));

            if (level >= 1.0f)
            {
                level = 1.0f;
                stage = 1;
            }
        }
        else if (stage == 1 || stage == 2)
        {
            level += (sustain - level) * coeff (decay);

            if (stage == 1 && std::abs (level - sustain) < 0.02f)
                stage = 2;
        }
        else
            level += (0.0f - level) * coeff (release);
    };

    runEnvelope (voice.envelope, voice.stage, sound.attack, sound.decay, sound.sustain,
                 voice.arpCut ? 0.024f : sound.release);
    runEnvelope (voice.filterEnvelope, voice.filterStage, sound.fAttack, sound.fDecay, sound.fSustain,
                 voice.arpCut ? 0.024f : sound.fRelease);

    // Glide toward the note played.
    const double target = (double) voice.note;

    if (sound.glide > 0.0005f && std::abs (voice.pitchNow - target) > 0.0005)
        voice.pitchNow += (target - voice.pitchNow) * (double) coeff (sound.glide);
    else
        voice.pitchNow = target;

    // The LFO, -1 to 1.
    float lfo = 0.0f;

    if (sound.lfoDepth > 0.0005f)
    {
        const double p = voice.lfoPhase;

        switch (sound.lfoShape)
        {
            case 1:  lfo = (float) (p < 0.5 ? p * 4.0 - 1.0 : 3.0 - p * 4.0); break;
            case 2:  lfo = (float) (1.0 - 2.0 * p); break;
            case 3:  lfo = p < 0.5 ? 1.0f : -1.0f; break;
            case 4:  lfo = voice.lfoHeld; break;
            default: lfo = std::sin ((float) (p * juce::MathConstants<double>::twoPi)); break;
        }

        voice.lfoPhase += (double) sound.lfoRate / deviceRate;

        if (voice.lfoPhase >= 1.0)
        {
            voice.lfoPhase -= std::floor (voice.lfoPhase);
            voice.noiseMix = voice.noiseMix * 1664525u + 1013904223u;
            voice.lfoHeld = (float) ((int) ((voice.noiseMix >> 16) & 65535) - 32768) / 32768.0f;
        }
    }

    const float lfoAmount = lfo * sound.lfoDepth;
    const double pitch = voice.pitchNow + (double) voice.drift / 100.0
                       + (sound.lfoTarget == 0 ? (double) lfoAmount * 2.0 : 0.0);
    const double pulse = juce::jlimit (0.05, 0.95, (double) sound.pulseWidth
                                                       + (sound.lfoTarget == 3 ? (double) lfoAmount * 0.45 : 0.0));
    const auto deltaFor = [&] (const Oscillator& osc, float cents)
    {
        const double midi = pitch + (double) osc.semi + ((double) osc.detune + (double) cents) / 100.0;
        return 440.0 * std::exp2 ((midi - 69.0) / 12.0) / juce::jmax (1000.0, deviceRate);
    };

    float mixL = 0.0f;
    float mixR = 0.0f;
    float centre = 0.0f;
    float weight = 0.0f;
    const int stack = sound.tone ? unisonStack (sound.unison) : 1;

    if (sound.tone)
    {
        const float aGain = juce::jlimit (0.0f, 1.0f, sound.a.level);
        const float bGain = juce::jlimit (0.0f, 1.0f, sound.b.level);

        if (stack <= 1)
        {
            centre += takeOsc (sound.a.shape, voice.phase, deltaFor (sound.a, 0.0f), voice.noise, pulse) * aGain;
            centre += takeOsc (sound.b.shape, voice.phaseB, deltaFor (sound.b, 0.0f), voice.noiseB, pulse) * bGain;
        }
        else
        {
            // Copies spread evenly in pitch and across the stereo field.
            const float spreadCents = sound.spread * 50.0f;
            const float norm = 1.0f / std::sqrt ((float) stack);

            for (int copy = 0; copy < stack; ++copy)
            {
                const float place = 2.0f * (float) copy / (float) (stack - 1) - 1.0f;
                const float cents = spreadCents * place;
                const float value = takeOsc (sound.a.shape, voice.uniA[copy], deltaFor (sound.a, cents), voice.noise, pulse) * aGain
                                  + takeOsc (sound.b.shape, voice.uniB[copy], deltaFor (sound.b, -cents), voice.noiseB, pulse) * bGain;
                // Alternate sides so neighbours in pitch sit apart.
                const float pan = juce::jlimit (-1.0f, 1.0f, ((copy & 1) == 0 ? place : -place) * sound.width);
                const float angle = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
                mixL += value * norm * std::cos (angle) * juce::MathConstants<float>::sqrt2;
                mixR += value * norm * std::sin (angle) * juce::MathConstants<float>::sqrt2;
            }
        }

        if (sound.sub > 0.0005f)
        {
            Oscillator below = sound.a;
            below.semi -= 12;
            below.detune = 0.0f;
            juce::uint32 unused = 1;
            centre += takeOsc (4, voice.subOsc, deltaFor (below, 0.0f), unused) * sound.sub;
        }
    }

    if (sound.noise > 0.0005f)
    {
        voice.noiseMix = voice.noiseMix * 1664525u + 1013904223u;
        const float hiss = (float) ((int) ((voice.noiseMix >> 16) & 65535) - 32768) / 32768.0f;
        centre += hiss * sound.noise;
    }

    if (voice.sample != nullptr && sound.sampleLevel > 0.0005f)
    {
        const int length = voice.sample->getNumSamples();
        const double startPos = (double) sound.sampleStart * juce::jmax (0.0, (double) length - 1.0);

        if (voice.cursor < startPos)
            voice.cursor = startPos;

        if (sound.sampleLoop && length > 1 && voice.cursor >= (double) length)
        {
            const double span = juce::jmax (1.0, (double) length - startPos);
            voice.cursor = startPos + std::fmod (voice.cursor - startPos, span);
        }

        if (voice.cursor < (double) length)
        {
            float value = 0.0f;
            const int sourceChannels = juce::jmax (1, voice.sample->getNumChannels());

            for (int channel = 0; channel < sourceChannels; ++channel)
                value += sampleAt (*voice.sample, channel, voice.cursor);

            centre += (value / (float) sourceChannels) * sound.sampleLevel;
            weight += sound.sampleLevel;
            const double ratio = std::pow (2.0, (voice.note - root + sound.tune) / 12.0);
            const double file = fileRate > 1000.0 ? fileRate : deviceRate;
            voice.cursor += (file / deviceRate) * ratio;
        }
    }

    if (weight > 1.0f)
    {
        centre /= weight;
        mixL /= weight;
        mixR /= weight;
    }

    const bool stereo = stack > 1 && sound.width > 0.0005f;

    if (! stereo)
    {
        centre += 0.5f * (mixL + mixR);
        mixL = mixR = 0.0f;
    }

    // Headroom before the filter. Drive pushes the mix into a soft clip for grit and weight.
    constexpr float headroom = 0.85f;
    const float driveGain = 1.0f + sound.drive * 8.0f;
    const auto shape = [&] (float x)
    {
        x *= headroom;
        return sound.drive > 0.0005f ? std::tanh (x * driveGain) / std::sqrt (driveGain) : x;
    };

    float cutoff = sound.cutoff;

    if (sound.filterEnv > 0.0005f)
        cutoff *= std::exp2 (sound.filterEnv * 4.0f * voice.filterEnvelope);

    if (sound.keyTrack > 0.0005f)
        cutoff *= (float) std::exp2 ((double) sound.keyTrack * (pitch - 60.0) / 12.0);

    if (sound.velCutoff > 0.0005f)
        cutoff *= std::exp2 (sound.velCutoff * 3.0f * (voice.velocity - 1.0f));

    if (sound.lfoTarget == 1 && sound.lfoDepth > 0.0005f)
        cutoff *= std::exp2 (lfoAmount * 3.0f);

    cutoff = juce::jlimit (30.0f, (float) (deviceRate * 0.45), cutoff);

    // Trapezoidal state-variable filter. It stays in tune and stable up to the top of the range.
    // A 24 dB slope runs a second, unresonant stage after the first.
    const float g = std::tan (juce::MathConstants<float>::pi * cutoff / (float) deviceRate);
    const float k = juce::jmap (juce::jlimit (0.0f, 0.9f, sound.resonance), 0.0f, 0.9f, 1.0f, 0.12f);
    const auto stage = [g] (float input, float& low, float& band, float damping, float& outLow, float& outBand, float& outHigh)
    {
        const float a1 = 1.0f / (1.0f + g * (g + damping));
        const float a2 = g * a1;
        const float a3 = g * a2;
        const float v3 = input - low;
        const float v1 = a1 * band + a2 * v3;
        const float v2 = low + a2 * band + a3 * v3;
        band = 2.0f * v1 - band;
        low = 2.0f * v2 - low;
        outLow = v2;
        outBand = v1;
        outHigh = input - damping * v1 - v2;
    };
    const auto pick = [&sound] (float low, float band, float high)
    {
        if (sound.filter == 1)
            return high;

        if (sound.filter == 2)
            return band;

        if (sound.filter == 3)
            return low + high;

        return low;
    };
    const auto filterSide = [&] (float input, float& low1, float& band1, float& low2, float& band2)
    {
        float lo = 0.0f, bd = 0.0f, hi = 0.0f;
        stage (input, low1, band1, k, lo, bd, hi);
        float shaped = pick (lo, bd, hi);

        if (sound.slope == 1)
        {
            float lo2 = 0.0f, bd2 = 0.0f, hi2 = 0.0f;
            stage (shaped, low2, band2, 1.41421356f, lo2, bd2, hi2);
            shaped = pick (lo2, bd2 * 1.41421356f, hi2);
        }

        return shaped;
    };

    float left = 0.0f;
    float right = 0.0f;

    if (stereo)
    {
        left = filterSide (shape (centre + mixL), voice.filtLow, voice.filtBand, voice.filt2Low, voice.filt2Band);
        right = filterSide (shape (centre + mixR), voice.filtLowR, voice.filtBandR, voice.filt2LowR, voice.filt2BandR);
    }
    else
    {
        left = right = filterSide (shape (centre), voice.filtLow, voice.filtBand, voice.filt2Low, voice.filt2Band);
    }

    float amp = voice.envelope * (1.0f - sound.velAmp * (1.0f - voice.velocity));

    if (sound.lfoTarget == 2 && sound.lfoDepth > 0.0005f)
        amp *= 1.0f - sound.lfoDepth * (0.5f - 0.5f * lfo);

    outLeft = left * amp;
    outRight = right * amp;
}

void KeyboardSynth::setLevel (float shown)
{
    shown = juce::jlimit (0.0f, 2.0f, shown); // up to +6 dB from the mixer

    edit ([this, shown]
    {
        level.store (shown);
    });

    if (keys != nullptr)
        keys->setShownLevel (shown);
}

void KeyboardSynth::setRollLevel (float shown)
{
    shown = juce::jlimit (0.0f, 2.0f, shown);

    edit ([this, shown]
    {
        rollLevel.store (shown);
    });

    if (roll != nullptr)
        roll->setShownLevel (shown);
}

void KeyboardSynth::setRollPiano (SamplePiano* piano)
{
    rollPiano.store (piano);
}

void KeyboardSynth::setRollSound (bool useSampler)
{
    if (rollSampler.load() == useSampler)
    {
        if (roll != nullptr)
            roll->refresh();

        return;
    }

    bool missing = false;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (previewNote >= 0)
        {
            const int note = previewNote;
            previewNote = -1;

            if (! rollSampler.load())
                releaseNote (note);
        }

        releaseRoll();
        rollSampler.store (useSampler);

        if (useSampler)
        {
            auto* piano = rollPiano.load();
            missing = piano == nullptr || ! piano->hasAudio();
        }

        if (rollOn)
        {
            const int step = heardStep.load();

            if (step >= 0)
            {
                int want[128] = {};

                for (const auto& note : rollNotes)
                    if (note.pitch >= 0 && note.pitch < 128 && note.length > 0
                        && step >= note.start && step < note.start + note.length)
                        want[note.pitch] = juce::jmax (1, note.velocity);

                for (int pitch = 0; pitch < 128; ++pitch)
                    if (want[pitch] > 0)
                        startRollPitch (pitch, want[pitch]);
            }
        }
    }

    saveRoll();

    if (roll != nullptr)
        roll->refresh();

    if (onStatus == nullptr)
        return;

    if (missing)
        onStatus ("Load a sample on the Sampler. The roll plays it from C4.");
    else
        onStatus (useSampler ? "The roll plays the Sampler." : "The roll plays the synth.");
}

void KeyboardSynth::setTone (Tone nextTone)
{
    edit ([this, nextTone]
    {
        tone.store ((int) nextTone);
    });

    if (keys != nullptr)
        keys->refreshTone();

    if (roll != nullptr)
        roll->repaint();

    if (nextTone == Tone::sample && sampleAudio == nullptr && onStatus)
        onStatus ("Load a sample on the synth, or drop one on the synth or the roll. It plays from C4.");

    saveRoll();
}

void KeyboardSynth::setOctave (int nextOctave)
{
    edit ([this, nextOctave]
    {
        octave.store (juce::jlimit (1, 7, nextOctave));
    });

    if (keys != nullptr)
        keys->refreshTone();
}

void KeyboardSynth::setPencil (bool on)
{
    const bool changed = pencil.exchange (on) != on;
    applyPencilCursor();

    if (roll != nullptr)
        roll->refresh();

    if (changed && onPencil)
        onPencil (on);
}

void KeyboardSynth::setToolIcons (const juce::Image& penImage, const juce::Image& headphones)
{
    if (roll != nullptr)
        roll->setToolIcons (penImage, headphones);
}

void KeyboardSynth::setPencilIcon (const juce::Image& penImage)
{
    if (roll != nullptr)
        roll->setPencilIcon (penImage);
}

void KeyboardSynth::setAudition (bool on)
{
    if (audition == on)
        return;

    audition = on;

    if (roll != nullptr)
        roll->refresh();

    saveRoll();

    if (onStatus)
        onStatus (on ? "Added notes play." : "Added notes stay quiet.");
}

void KeyboardSynth::previewPitch (int pitch)
{
    if (! audition || pitch < 0 || pitch > 127)
        return;

    if (previewNote >= 0 && previewNote != pitch)
        endPreview();

    if (rollSampler.load())
    {
        if (auto* piano = rollPiano.load())
            piano->rollNote (pitch, 0.9f, true);
    }
    else
    {
        juce::SpinLock::ScopedLockType guard (lock);
        triggerNote (pitch, 0.9f);
    }

    previewNote = pitch;
    previewUntilMs = juce::Time::getMillisecondCounter() + 280;
}

void KeyboardSynth::endPreview()
{
    const int note = previewNote;
    previewNote = -1;

    if (note < 0)
        return;

    juce::SpinLock::ScopedLockType guard (lock);

    if (rollHeld[note] || (rollRecord && recordStart[note] >= 0))
        return;

    if (rollSampler.load())
    {
        if (auto* piano = rollPiano.load())
            piano->rollNote (note, 0.0f, false);

        return;
    }

    releaseNote (note);
}

void KeyboardSynth::setPencilImage (const juce::Image& image)
{
    pencilImage = image;

    if (image.isValid())
        pencilCursor = juce::MouseCursor (image, 2, juce::jmax (0, image.getHeight() - 2)); // the pen tip
    else
        pencilCursor = juce::MouseCursor::CrosshairCursor;

    applyPencilCursor();
}

void KeyboardSynth::applyPencilCursor()
{
    // The roll picks the pen itself, only over the note grid. Setting it on the
    // whole panel made every button and box inside it show the pen too.
    if (roll != nullptr)
    {
        roll->setMouseCursor (juce::MouseCursor::NormalCursor);
        roll->updateMouseCursor();
    }
}

bool KeyboardSynth::isHeld (int note) const
{
    if (note < 0 || note > 127)
        return false;

    juce::SpinLock::ScopedLockType guard (lock);
    const auto bit = (juce::uint64) 1 << (note % 64);
    return (heldBits[note < 64 ? 0 : 1] & bit) != 0;
}

void KeyboardSynth::copyHeld (juce::uint64 dest[2]) const
{
    if (dest == nullptr)
        return;

    juce::SpinLock::ScopedLockType guard (lock);
    dest[0] = heldBits[0];
    dest[1] = heldBits[1];
}

bool KeyboardSynth::isRollPlaying() const
{
    juce::SpinLock::ScopedLockType guard (lock);
    return rollOn;
}

void KeyboardSynth::setHeldBit (int note, bool on)
{
    if (note < 0 || note > 127)
        return;

    const auto bit = (juce::uint64) 1 << (note % 64);
    auto& word = heldBits[note < 64 ? 0 : 1];

    if (on)
        word |= bit;
    else
        word &= ~bit;
}

void KeyboardSynth::setArp (bool enabled, int pattern, int rateIndex, int octaveCount, float gateAmount)
{
    juce::SpinLock::ScopedLockType guard (lock);
    arpPattern = juce::jlimit (0, arpPatternCount - 1, pattern);
    arpRate = juce::jlimit (0, arpRateCount - 1, rateIndex);
    arpOctaves = juce::jlimit (1, 4, octaveCount);
    arpGate = juce::jlimit (0.05f, 1.0f, gateAmount);

    if (enabled == arpEnabled)
        return;

    if (enabled)
    {
        for (int index = 0; index < 128; ++index)
        {
            const auto bit = (juce::uint64) 1 << (index % 64);

            if ((heldBits[index < 64 ? 0 : 1] & bit) == 0)
            {
                arpLatched[index] = false;
                continue;
            }

            arpLatched[index] = true;

            if (arpLatchVel[index] <= 0.001f)
                arpLatchVel[index] = 0.85f;
        }

        for (auto& voice : voices)
            if (voice.on && ! voice.fromRoll)
            {
                voice.held = false;
                voice.arpCut = true;
            }

        arpNote = -1;
        arpWant = -1;
        arpStep = 0;
        arpInto = 0.0;
        arpEnabled = true;

        // The roll writes the arp's notes from here, so a key already held stops being
        // written now. Left open, it became one long note across the whole arpeggio.
        if (rollRecord && recordArp.load())
            for (int note = 0; note < 128; ++note)
                if (recordStart[note] >= 0)
                {
                    const int endStep = juce::jmax (recordStart[note], heardStep.load());

                    if (pendingCount < (int) std::size (pendingNotes))
                        pendingNotes[pendingCount++] = { recordStart[note], endStep, note };

                    recordStart[note] = -1;
                }

        return;
    }

    arpEnabled = false;

    if (arpNote >= 0)
    {
        releaseArpNote (arpNote);
        // Its note in the roll ends here too. Left open, the next time that pitch was let
        // go the roll wrote one note stretching back to this point.
        arpRecordOff (arpNote);
        arpNote = -1;
    }

    for (int index = 0; index < 128; ++index)
        if (arpLatched[index])
            triggerNote (index, arpLatchVel[index] > 0.001f ? arpLatchVel[index] : 0.85f);
}

void KeyboardSynth::stepArp (double sampleRate, double bpm)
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
            releaseArpNote (arpNote);
            arpRecordOff (arpNote);
            arpNote = -1;
        }

        arpWant = -1;
        arpInto += 1.0;
        return;
    }

    bool fresh = arpWant < 0;

    if (arpInto >= stepLen)
    {
        arpInto = 0.0;
        ++arpStep;
        fresh = true;

        if (arpNote >= 0)
        {
            releaseArpNote (arpNote);
            arpRecordOff (arpNote);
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
            arpRecordOff (arpNote);

        triggerNote (arpWant, vel, false, true);
        arpNote = arpWant;
        arpRecordOn (arpWant);
    }
    else if (! open && arpNote >= 0)
    {
        releaseArpNote (arpNote);
        arpRecordOff (arpNote);
        arpNote = -1;
    }

    arpInto += 1.0;
}

void KeyboardSynth::noteOn (int note, float velocity)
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

void KeyboardSynth::noteOff (int note)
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

void KeyboardSynth::playLive (int note, float velocity)
{
    if (note < 0 || note > 127)
        return;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (arpEnabled)
        {
            arpLatched[note] = true;
            arpLatchVel[note] = juce::jlimit (0.0f, 1.0f, velocity);
            setHeldBit (note, true);
        }
        else
            triggerNote (note, velocity);

        // With Record arp notes on, the arp's own notes are written instead.
        if (rollRecord && rollOn && ! (arpEnabled && recordArp.load()))
        {
            int step = heardStep.load();

            if (step < 0)
                step = juce::jmax (0, playCursor);

            recordStart[note] = step;
        }
    }

    if (onKeyPlayed)
        onKeyPlayed (note);
}

void KeyboardSynth::stopLive (int note)
{
    if (note < 0 || note > 127)
        return;

    int start = -1;
    int endStep = -1;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (arpEnabled)
        {
            arpLatched[note] = false;
            setHeldBit (note, false);

            if (arpNote == note)
            {
                releaseNote (note);
                arpRecordOff (note);
                arpNote = -1;
            }
        }
        else
            releaseNote (note);

        if (rollRecord && recordStart[note] >= 0 && ! (arpEnabled && recordArp.load()))
        {
            start = recordStart[note];
            recordStart[note] = -1;
            endStep = heardStep.load();

            if (endStep < 0)
                endStep = juce::jmax (0, playCursor - 1);
        }
    }

    if (start >= 0)
        finishRecordedNote (start, endStep, note);
}

void KeyboardSynth::recordLiveNote (int note, float, bool down)
{
    if (note < 0 || note > 127)
        return;

    int start = -1;
    int endStep = -1;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (! rollRecord)
            return;

        if (down)
        {
            if (! rollOn)
                return;

            int step = heardStep.load();

            if (step < 0)
                step = juce::jmax (0, playCursor);

            recordStart[note] = step;
            return;
        }

        if (recordStart[note] < 0)
            return;

        start = recordStart[note];
        recordStart[note] = -1;
        endStep = heardStep.load();

        if (endStep < 0)
            endStep = juce::jmax (0, playCursor - 1);
    }

    // The Sampler keys can be played from the audio thread by its arp, so the
    // note is kept and written on the next screen update.
    juce::SpinLock::ScopedLockType guard (lock);

    if (pendingCount < (int) std::size (pendingNotes))
        pendingNotes[pendingCount++] = { start, endStep, note };
}

// The lock is held. The arp runs on the audio thread, so the finished note waits
// in a fixed list until the timer writes it into the roll.
void KeyboardSynth::arpRecordOn (int note)
{
    if (note < 0 || note > 127 || ! rollRecord || ! rollOn || ! recordArp.load())
        return;

    int step = heardStep.load();

    if (step < 0)
        step = juce::jmax (0, playCursor);

    arpRecordStart[note] = step;
}

void KeyboardSynth::arpRecordOff (int note)
{
    if (note < 0 || note > 127 || arpRecordStart[note] < 0)
        return;

    int endStep = heardStep.load();

    if (endStep < 0)
        endStep = juce::jmax (0, playCursor - 1);

    if (pendingCount < (int) std::size (pendingNotes))
        pendingNotes[pendingCount++] = { arpRecordStart[note], endStep, note };

    arpRecordStart[note] = -1;
}

void KeyboardSynth::flushRecordedNotes()
{
    PendingNote taken[256];
    int count = 0;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        count = pendingCount;

        for (int index = 0; index < count; ++index)
            taken[index] = pendingNotes[index];

        pendingCount = 0;
    }

    for (int index = 0; index < count; ++index)
        finishRecordedNote (taken[index].start, taken[index].end, taken[index].pitch);
}

void KeyboardSynth::releaseArpNote (int note)
{
    if (note < 0)
    {
        sh101.releaseTag (0);
        megaEngine.releaseTag (0);
    }
    else
    {
        sh101.noteOffAny (note, patch.sh);
        megaEngine.noteOffAny (note, patch.mega);
    }

    for (auto& voice : voices)
        if (voice.on && voice.fromArp && (note < 0 || voice.note == note))
        {
            voice.held = false;
            voice.arpCut = true;
        }

    if (note >= 0 && note <= 127)
    {
        const auto bit = (juce::uint64) 1 << (note % 64);
        heldBits[note < 64 ? 0 : 1] &= ~bit;
    }
}

KeyboardSynth::Voice* KeyboardSynth::claimVoice (Voice* list, int count, int note, int limit)
{
    if (list == nullptr || count <= 0)
        return nullptr;

    limit = juce::jlimit (1, count, limit);
    Voice* same = nullptr;
    Voice* free = nullptr;
    Voice* oldest = nullptr;
    int sounding = 0;

    for (int index = 0; index < count; ++index)
    {
        auto& voice = list[index];

        if (voice.on && voice.note == note && same == nullptr)
            same = &voice;

        if (! voice.on)
        {
            if (free == nullptr)
                free = &voice;
        }
        else
        {
            ++sounding;

            if (oldest == nullptr || voice.age < oldest->age)
                oldest = &voice;
        }
    }

    if (same != nullptr)
        return same;

    if (sounding < limit && free != nullptr)
        return free;

    if (oldest != nullptr)
        return oldest;

    return &list[0];
}

void KeyboardSynth::applyPolyphony()
{
    // Switching engines silences the one that was playing, so no note hangs on it.
    if (patch.model != appliedModel)
    {
        if (appliedModel >= 0)
        {
            sh101.hardReset();
            megaEngine.hardReset();

            for (auto& voice : voices)
            {
                voice.on = false;
                voice.held = false;
            }
        }

        appliedModel = patch.model;
    }

    const int limit = juce::jlimit (1, voicesCount, patch.polyphony);
    int sounding = 0;

    for (const auto& voice : voices)
        if (voice.on)
            ++sounding;

    while (sounding > limit)
    {
        Voice* oldest = nullptr;

        for (auto& voice : voices)
            if (voice.on && (oldest == nullptr || voice.age < oldest->age))
                oldest = &voice;

        if (oldest == nullptr)
            break;

        oldest->on = false;
        oldest->held = false;
        --sounding;
    }
}

void KeyboardSynth::triggerNote (int note, float velocity, bool fromRoll, bool fromArp)
{
    if (patch.model == 2)
    {
        megaEngine.noteOn (note, juce::jlimit (0.0f, 1.0f, velocity), fromRoll ? 1 : 0, patch.mega);
        const auto bit = (juce::uint64) 1 << (note % 64);
        heldBits[note < 64 ? 0 : 1] |= bit;
        return;
    }

    if (patch.model == 1)
    {
        sh101.noteOn (note, juce::jlimit (0.0f, 1.0f, velocity), fromRoll ? 1 : 0, patch.sh);
        const auto bit = (juce::uint64) 1 << (note % 64);
        heldBits[note < 64 ? 0 : 1] |= bit;
        return;
    }

    Voice* slot = claimVoice (voices, voicesCount, note, patch.polyphony);

    if (slot == nullptr)
        return;

    const int age = ageClock.fetch_add (1) + 1;
    const bool sampled = patch.sampleLevel > 0.001f && sampleAudio != nullptr;
    // A voice that is still sounding keeps its wave, filter, and level, and the new note
    // attacks from there. Starting it from zero would click.
    const bool keepWave = slot->on;
    slot->on = true;
    slot->held = true;
    slot->stage = 0;
    slot->useSample = sampled;
    slot->fromRoll = fromRoll;
    slot->fromArp = fromArp;
    slot->arpCut = false;
    slot->note = note;
    slot->age = age;
    slot->frequency = 440.0 * std::pow (2.0, (note - 69) / 12.0);
    slot->velocity = juce::jlimit (0.0f, 1.0f, velocity);

    const double glideFrom = patch.glide > 0.0005f ? (keepWave ? slot->pitchNow : lastGlidePitch) : -1.0;
    startVoice (*slot, patch, note, slot->velocity, keepWave, glideFrom, voiceRandom);
    lastGlidePitch = (double) note;

    slot->sample.reset();
    slot->cursor = 0.0;
    slot->sampleStop = 0.0;

    if (sampled)
    {
        slot->sample = sampleAudio;
        const double length = (double) sampleAudio->getNumSamples();
        slot->cursor = patch.sampleStart * juce::jmax (0.0, length - 1.0);
        slot->sampleStop = length;
    }

    const auto bit = (juce::uint64) 1 << (note % 64);
    heldBits[note < 64 ? 0 : 1] |= bit;
}

void KeyboardSynth::releaseNote (int note)
{
    sh101.noteOffAny (note, patch.sh);
    megaEngine.noteOffAny (note, patch.mega);

    for (auto& voice : voices)
        if (voice.on && voice.note == note)
            voice.held = false;

    const auto bit = (juce::uint64) 1 << (note % 64);
    heldBits[note < 64 ? 0 : 1] &= ~bit;
}

void KeyboardSynth::rollKeyOn (int note, float velocity)
{
    if (note < 0 || note > 127)
        return;

    if (! rollSampler.load())
    {
        noteOn (note, velocity);
        return;
    }

    if (auto* piano = rollPiano.load())
        piano->rollNote (note, velocity, true);

    juce::SpinLock::ScopedLockType guard (lock);

    if (rollRecord && rollOn)
    {
        int step = heardStep.load();

        if (step < 0)
            step = juce::jmax (0, playCursor);

        recordStart[note] = step;
    }
}

void KeyboardSynth::rollKeyOff (int note)
{
    if (note < 0 || note > 127)
        return;

    if (! rollSampler.load())
    {
        noteOff (note);
        return;
    }

    int start = -1;
    int endStep = -1;
    bool playing = false;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        playing = rollHeld[note];

        if (rollRecord && recordStart[note] >= 0)
        {
            start = recordStart[note];
            recordStart[note] = -1;
            endStep = heardStep.load();

            if (endStep < 0)
                endStep = juce::jmax (0, playCursor - 1);
        }
    }

    if (! playing)
        if (auto* piano = rollPiano.load())
            piano->rollNote (note, 0.0f, false);

    if (start >= 0)
        finishRecordedNote (start, endStep, note);
}

void KeyboardSynth::startRollPitch (int pitch, int velocity)
{
    if (pitch < 0 || pitch > 127 || rollHeld[pitch])
        return;

    const float level = (float) juce::jlimit (1, 127, velocity) / 127.0f;

    if (rollSampler.load())
    {
        if (auto* piano = rollPiano.load())
            piano->rollNote (pitch, level, true);
    }
    else if (arpEnabled)
    {
        arpLatched[pitch] = true;
        arpLatchVel[pitch] = level;
        setHeldBit (pitch, true);
    }
    else
        triggerNote (pitch, level, true);

    rollHeld[pitch] = true;
}

void KeyboardSynth::stopRollPitch (int pitch)
{
    if (pitch < 0 || pitch > 127 || ! rollHeld[pitch])
        return;

    if (rollSampler.load())
    {
        if (auto* piano = rollPiano.load())
            piano->rollNote (pitch, 0.0f, false);
    }
    else if (arpEnabled)
    {
        arpLatched[pitch] = false;
        setHeldBit (pitch, false);

        if (arpNote == pitch)
        {
            releaseNote (pitch);
            arpNote = -1;
        }
    }
    else
        releaseNote (pitch);

    rollHeld[pitch] = false;
}

void KeyboardSynth::releaseRoll()
{
    sh101.releaseTag (1);
    megaEngine.releaseTag (1);

    if (rollSampler.load())
    {
        for (int pitch = 0; pitch < 128; ++pitch)
            rollHeld[pitch] = false;

        if (auto* piano = rollPiano.load())
            piano->releaseRoll();

        return;
    }

    for (int pitch = 0; pitch < 128; ++pitch)
        if (rollHeld[pitch])
            stopRollPitch (pitch);
}

void KeyboardSynth::advanceRoll (double sampleRate, double bpm)
{
    if (! rollOn)
        return;

    const double stepSamples = sampleRate * 60.0 / juce::jlimit (20.0, 300.0, bpm)
                             * (4.0 / (double) juce::jmax (1, gridDivision));

    // Started while the sequencer or the metronome runs: join their beat, at the step
    // where the bar has got to. Started alone: the shared clock starts with the roll.
    if (rollJoin)
    {
        rollJoin = false;

        if (TempoClock::othersRunning (TempoClock::roll))
        {
            long long index = 0;
            double wait = 0.0;
            TempoClock::join (4.0 / (double) juce::jmax (1, gridDivision), sampleRate, juce::jlimit (20.0, 300.0, bpm), index, wait);
            const int steps = juce::jmax (1, songSteps());
            playCursor = (int) (((index % steps) + steps) % steps);   // a count-in runs the clock below zero
            samplesLeft = wait;
        }
        else
            TempoClock::restart();
    }

    if (samplesLeft > 0.0)
    {
        samplesLeft -= 1.0;
        return;
    }

    const int total = songSteps();

    if (playCursor >= total)
    {
        if (rollLoop)
            playCursor = 0;
        else
        {
            rollOn = false;
            TempoClock::setRunning (TempoClock::roll, false);
            heardStep.store (-1);
            releaseRoll();
            return;
        }
    }

    heardStep.store (playCursor);
    heardStepMs.store (juce::Time::getMillisecondCounterHiRes());
    stepLengthMs.store (stepSamples / juce::jmax (1.0, sampleRate) * 1000.0);
    bool want[128] = {};
    bool fresh[128] = {};
    int wantVelocity[128] = {};

    for (const auto& note : rollNotes)
    {
        if (playCursor < note.start || playCursor >= note.start + note.length)
            continue;

        // The transpose lane shifts each note by the value where it starts.
        const int pitch = note.pitch + transposeAtStep (note.start);

        if (pitch >= 0 && pitch < 128)
        {
            want[pitch] = true;

            if (note.start == playCursor)
                fresh[pitch] = true;

            if (note.start == playCursor || ! fresh[pitch])
                wantVelocity[pitch] = note.velocity;
        }
    }

    for (int pitch = 0; pitch < 128; ++pitch)
    {
        // A note starting right where one of the same pitch ends (or under it) plays again
        // from the top. Held over, the sample ran on into its tail and faded away.
        if (rollHeld[pitch] && (fresh[pitch] || ! want[pitch]))
            stopRollPitch (pitch);
    }

    // Starts after every stop, so a step down to a lower note is not taken as legato
    // onto the note that is ending.
    for (int pitch = 0; pitch < 128; ++pitch)
        if (want[pitch] && ! rollHeld[pitch])
            startRollPitch (pitch, wantVelocity[pitch]);

    ++playCursor;
    samplesLeft += juce::jmax (1.0, stepSamples) - 1.0;
}

void KeyboardSynth::mix (juce::AudioBuffer<float>& buffer, int startSample, int numSamples, double rate, double bpm, bool audible,
                          juce::AudioBuffer<float>* synthSink, juce::AudioBuffer<float>* pianoSink,
                          juce::AudioBuffer<float>* samplerRollSink)
{
    if (numSamples <= 0 || rate < 1000.0)
    {
        mixPeak.store (0.0f);
        return;
    }

    juce::SpinLock::ScopedLockType guard (lock);
    juce::ScopedNoDenormals noDenormals;
    liveRate.store (rate);
    constexpr float toneTrim = 0.55f;
    const bool playSampler = rollSampler.load();
    const float synthGain = level.load() * toneTrim;
    const float rollGain = rollLevel.load() * toneTrim;
    const float pianoGain = rollLevel.load();
    float rollLoud = 0.0f;
    float synthLoud = 0.0f;
    const int channels = juce::jmin (8, buffer.getNumChannels());
    const Patch sound = patch;
    const double fileRate = sampleRateHz;
    const int root = sampleRoot;
    // The SH-101 engine renders sixteen samples at a time. A note from the arp or the
    // roll lands at the next sixteen, a third of a millisecond at most.
    const bool use101Engine = sound.model == 1 || sh101.anyActive();
    const bool useMega = sound.model == 2 || megaEngine.anyActive();
    const bool use101 = use101Engine || useMega;
    constexpr int shChunk = 16;
    float shKeysL[shChunk] {};
    float shKeysR[shChunk] {};
    float shRollL[shChunk] {};
    float shRollR[shChunk] {};
    // It runs a little hotter than the classic voices, so the two sit at about one level.
    constexpr float shTrim = 2.0f;
    sh101.bend = bendAmount.load();
    sh101.modWheel = modAmount.load();
    megaEngine.bend = bendAmount.load();
    megaEngine.modWheel = modAmount.load();

    for (int index = 0; index < numSamples; ++index)
    {
        advanceRoll (rate, bpm);
        stepArp (rate, bpm);

        if (! audible)
            continue;

        float keysPart = 0.0f;
        float rollPart = 0.0f;
        float keysPartR = 0.0f;
        float rollPartR = 0.0f;

        if (use101)
        {
            const int at = index % shChunk;

            if (at == 0)
            {
                std::fill (std::begin (shKeysL), std::end (shKeysL), 0.0f);
                std::fill (std::begin (shKeysR), std::end (shKeysR), 0.0f);
                std::fill (std::begin (shRollL), std::end (shRollL), 0.0f);
                std::fill (std::begin (shRollR), std::end (shRollR), 0.0f);
                float* keysOut[2] = { shKeysL, shKeysR };
                float* rollOut[2] = { shRollL, shRollR };
                if (use101Engine)
                    sh101.render (keysOut, playSampler ? nullptr : rollOut, juce::jmin (shChunk, numSamples - index), rate, sound.sh);

                if (useMega)
                    megaEngine.render (keysOut, playSampler ? nullptr : rollOut, juce::jmin (shChunk, numSamples - index), rate, sound.mega);
            }

            const float keyL = shKeysL[at] * synthGain * shTrim;
            const float keyR = shKeysR[at] * synthGain * shTrim;
            const float rollL = shRollL[at] * rollGain * shTrim;
            const float rollR = shRollR[at] * rollGain * shTrim;
            keysPart += keyL;
            keysPartR += keyR;
            rollPart += rollL;
            rollPartR += rollR;
            synthLoud = juce::jmax (synthLoud, juce::jmax (std::abs (keyL), std::abs (keyR)));
            rollLoud = juce::jmax (rollLoud, juce::jmax (std::abs (rollL), std::abs (rollR)));
        }

        for (auto& voice : voices)
        {
            if (! voice.on)
                continue;

            if (playSampler && voice.fromRoll)
            {
                voice.on = false;
                continue;
            }

            float voiceL = 0.0f;
            float voiceR = 0.0f;
            renderVoice (voice, sound, rate, fileRate, root, voiceL, voiceR);
            voice.smooth = 0.5f * (voiceL + voiceR);
            const float voiceGain = voice.fromRoll ? rollGain : synthGain;
            const float shapedL = voiceL * voiceGain;
            const float shapedR = voiceR * voiceGain;
            const float loud = juce::jmax (std::abs (shapedL), std::abs (shapedR));

            if (voice.fromRoll)
            {
                rollPart += shapedL;
                rollPartR += shapedR;
                rollLoud = juce::jmax (rollLoud, loud);
            }
            else
            {
                keysPart += shapedL;
                keysPartR += shapedR;
                synthLoud = juce::jmax (synthLoud, loud);
            }

            if (! voice.held && voice.envelope < 0.001f && std::abs (voice.smooth) < 0.00008f)
                voice.on = false;
        }

        if (playSampler)
        {
            if (auto* piano = rollPiano.load())
            {
                const float raw = piano->renderRoll (rate);
                const float shapedRoll = raw * pianoGain;
                rollLoud = juce::jmax (rollLoud, std::abs (shapedRoll));

                // Through the Sampler's channel when there is one, so the roll sounds as the keys do.
                if (samplerRollSink != nullptr && samplerRollSink->getNumSamples() > index)
                {
                    for (int channel = 0; channel < juce::jmin (2, samplerRollSink->getNumChannels()); ++channel)
                        samplerRollSink->addSample (channel, index, shapedRoll);
                }
                else
                {
                    rollPart += shapedRoll;
                    rollPartR += shapedRoll;
                }
            }
        }

        // Even channels take the left side and odd ones the right.
        const auto addPart = [&] (juce::AudioBuffer<float>* sink, float valueL, float valueR)
        {
            if (sink == nullptr)
            {
                for (int channel = 0; channel < channels; ++channel)
                    buffer.addSample (channel, startSample + index, (channel & 1) == 0 ? valueL : valueR);
            }
            else
            {
                const int sinkChannels = juce::jmin (channels, sink->getNumChannels());

                for (int channel = 0; channel < sinkChannels; ++channel)
                    sink->addSample (channel, index, (channel & 1) == 0 ? valueL : valueR);
            }
        };

        // A mono output gets both sides.
        if (channels == 1)
        {
            keysPart = 0.5f * (keysPart + keysPartR);
            rollPart = 0.5f * (rollPart + rollPartR);
        }

        addPart (synthSink, keysPart, keysPartR);
        addPart (pianoSink, rollPart, rollPartR);
    }

    mixPeak.store (rollLoud);
    keysPeak.store (synthLoud);

    if (! rollOn)
        heardStep.store (-1);
}

bool KeyboardSynth::hasRollNotes()
{
    juce::SpinLock::ScopedLockType guard (lock);
    const int limit = songSteps();

    for (const auto& note : rollNotes)
        if (note.pitch >= 0 && note.pitch < 128 && note.length > 0 && note.start < limit)
            return true;

    return false;
}

bool KeyboardSynth::exportRollMidi (const juce::File& file, double bpm, juce::String& error) const
{
    std::vector<RollNote> notes;
    int grid = 16;
    int beats = 4;
    int unit = 4;
    int limit = 1;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        limit = songSteps();
        grid = juce::jmax (1, gridDivision);
        beats = juce::jmax (1, meterBeats);
        unit = meterUnit;

        for (const auto& note : rollNotes)
        {
            if (note.pitch < 0 || note.pitch > 127 || note.length <= 0 || note.start >= limit)
                continue;

            auto kept = note;
            kept.start = juce::jmax (0, note.start);
            kept.pitch = note.pitch + transposeAtStep (note.start);

            if (kept.pitch < 0 || kept.pitch > 127)
                continue;

            if (kept.start + kept.length > limit)
                kept.length = limit - kept.start;

            if (kept.length > 0)
                notes.push_back (kept);
        }
    }

    if (notes.empty())
    {
        error = "The piano roll is empty.";
        return false;
    }

    if (unit != 2 && unit != 4 && unit != 8 && unit != 16)
        unit = 4;

    std::sort (notes.begin(), notes.end(), [] (const RollNote& left, const RollNote& right)
    {
        if (left.pitch != right.pitch)
            return left.pitch < right.pitch;

        return left.start < right.start;
    });

    std::vector<RollNote> merged;

    for (const auto& note : notes)
    {
        if (note.pitch < 0 || note.pitch > 127 || note.length <= 0)
            continue;

        const int start = juce::jmax (0, note.start);
        const int end = start + note.length;

        if (! merged.empty() && merged.back().pitch == note.pitch && start <= merged.back().start + merged.back().length)
        {
            merged.back().length = juce::jmax (merged.back().length, end - merged.back().start);
            continue;
        }

        merged.push_back ({ start, end - start, note.pitch, note.velocity });
    }

    if (merged.empty())
    {
        error = "The piano roll is empty.";
        return false;
    }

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
    addAt (juce::MidiMessage::textMetaEvent (3, "Piano Roll"), 0);

    for (const auto& note : merged)
    {
        const int start = note.start * ticksPerStep;
        const int end = juce::jmax (start + 1, (note.start + note.length) * ticksPerStep);
        addAt (juce::MidiMessage::noteOn (1, note.pitch, (juce::uint8) juce::jlimit (1, 127, note.velocity)), start);
        addAt (juce::MidiMessage::noteOff (1, note.pitch), end);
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

bool KeyboardSynth::bounceRoll (juce::AudioBuffer<float>& dest, double rate, double bpm)
{
    if (rollSampler.load())
    {
        std::vector<SamplePiano::PlayedNote> played;
        int grid = 16;
        float volume = 0.75f;
        int limit = 1;

        {
            juce::SpinLock::ScopedLockType guard (lock);

            if (rate < 1000.0)
                return false;

            limit = songSteps();

            for (const auto& note : rollNotes)
            {
                if (note.pitch < 0 || note.pitch > 127 || note.length <= 0 || note.start >= limit)
                    continue;

                auto span = note.length;

                if (note.start + span > limit)
                    span = limit - note.start;

                const int pitch = note.pitch + transposeAtStep (note.start);

                if (span > 0 && pitch >= 0 && pitch <= 127)
                    played.push_back ({ note.start, span, pitch, note.velocity });
            }

            grid = juce::jmax (1, gridDivision);
            volume = juce::jlimit (0.0f, 2.0f, rollLevel.load());
        }

        if (played.empty())
            return false;

        played.push_back ({ limit, 0, -1 });

        auto* piano = rollPiano.load();

        if (piano == nullptr || ! piano->bounceNotes (played.data(), (int) played.size(), rate, bpm, grid, volume, dest))
        {
            if (onStatus)
                onStatus ("Load a sample on the Sampler. The roll plays it from C4.");

            return false;
        }

        return true;
    }

    std::vector<RollNote> notes;
    int grid = 16;
    float volume = 0.75f;
    std::shared_ptr<juce::AudioBuffer<float>> sample;
    double sampleRate = 48000.0;
    int root = 60;
    Patch sound;
    int limit = 1;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (rate < 1000.0)
            return false;

        limit = songSteps();
        sound = patch;
        grid = juce::jmax (1, gridDivision);
        volume = level.load();
        sample = sampleAudio;
        sampleRate = sampleRateHz > 0.0 ? sampleRateHz : 48000.0;
        root = sampleRoot;

        for (const auto& note : rollNotes)
        {
            if (note.pitch < 0 || note.pitch > 127 || note.length <= 0 || note.start >= limit)
                continue;

            auto kept = note;
            kept.start = juce::jmax (0, note.start);
            kept.pitch = note.pitch + transposeAtStep (note.start);

            if (kept.pitch < 0 || kept.pitch > 127)
                continue;

            if (kept.start + kept.length > limit)
                kept.length = limit - kept.start;

            if (kept.length > 0)
                notes.push_back (kept);
        }
    }

    if (notes.empty())
        return false;

    const bool sampled = sound.sampleLevel > 0.001f && sample != nullptr;
    const int last = limit;

    const double stepSamples = rate * 60.0 / juce::jlimit (20.0, 300.0, bpm) * (4.0 / (double) grid);
    const int tail = (int) std::llround (rate);
    const int total = juce::jmax (1, (int) std::llround (stepSamples * (double) last) + tail);
    dest.setSize (2, total, false, true, true);
    dest.clear();

    Voice local[voicesCount];
    bool held[128] {};
    int cursor = 0;
    double left = 0.0;
    int voiceAge = 1;
    constexpr float toneTrim = 0.55f;
    const float gain = volume * toneTrim;
    const int noteLimit = juce::jlimit (1, voicesCount, sound.polyphony);
    double bounceGlide = -1.0;
    juce::uint32 bounceRandom = 0x2545f491u;
    // The SH-101 engine bounces through its own copy, sixteen samples at a time.
    const bool use101 = sound.model == 1;
    auto bounce101 = std::make_unique<Sh101::Engine>();
    const bool useMega = sound.model == 2;
    auto bounceMega = useMega ? std::make_unique<Mega::Engine>() : std::unique_ptr<Mega::Engine>();
    float shL[16] {};
    float shR[16] {};
    const auto trigger = [&] (int note, int velocity)
    {
        if (useMega)
        {
            bounceMega->noteOn (note, (float) juce::jlimit (1, 127, velocity) / 127.0f, 0, sound.mega);
            return;
        }

        if (use101)
        {
            bounce101->noteOn (note, (float) juce::jlimit (1, 127, velocity) / 127.0f, 0, sound.sh);
            return;
        }

        Voice* slot = claimVoice (local, voicesCount, note, noteLimit);

        if (slot == nullptr)
            return;

        const bool keepWave = slot->on;
        slot->on = true;
        slot->held = true;
        slot->stage = 0;
        slot->useSample = sampled;
        slot->note = note;
        slot->age = voiceAge++;
        slot->frequency = 440.0 * std::pow (2.0, (note - 69) / 12.0);
        slot->velocity = (float) juce::jlimit (1, 127, velocity) / 127.0f;

        const double glideFrom = sound.glide > 0.0005f ? (keepWave ? slot->pitchNow : bounceGlide) : -1.0;
        startVoice (*slot, sound, note, slot->velocity, keepWave, glideFrom, bounceRandom);
        bounceGlide = (double) note;

        slot->sample.reset();
        slot->cursor = 0.0;
        slot->sampleStop = 0.0;

        if (sampled)
        {
            slot->sample = sample;
            const double length = (double) sample->getNumSamples();
            slot->cursor = sound.sampleStart * juce::jmax (0.0, length - 1.0);
            slot->sampleStop = length;
        }
    };

    for (int index = 0; index < total; ++index)
    {
        if (left <= 0.0)
        {
            if (cursor < last)
            {
                int want[128] = {};

                for (const auto& note : notes)
                    if (note.pitch >= 0 && note.pitch < 128 && cursor >= note.start && cursor < note.start + note.length)
                        want[note.pitch] = juce::jmax (1, note.velocity);

                for (int pitch = 0; pitch < 128; ++pitch)
                {
                    if (want[pitch] > 0 && ! held[pitch])
                    {
                        trigger (pitch, want[pitch]);
                        held[pitch] = true;
                    }
                    else if (! want[pitch] && held[pitch])
                    {
                        for (auto& voice : local)
                            if (voice.on && voice.note == pitch)
                                voice.held = false;

                        if (use101)
                            bounce101->noteOffAny (pitch, sound.sh);

                        if (useMega)
                            bounceMega->noteOffAny (pitch, sound.mega);

                        held[pitch] = false;
                    }
                }

                ++cursor;
            }
            else
            {
                for (int pitch = 0; pitch < 128; ++pitch)
                    held[pitch] = false;

                for (auto& voice : local)
                    voice.held = false;

                bounce101->allOff();

                if (bounceMega != nullptr)
                    bounceMega->allOff();
            }

            left += juce::jmax (1.0, stepSamples);
        }

        left -= 1.0;
        float mixedL = 0.0f;
        float mixedR = 0.0f;

        if (use101 || useMega)
        {
            const int at = index % 16;

            if (at == 0)
            {
                std::fill (std::begin (shL), std::end (shL), 0.0f);
                std::fill (std::begin (shR), std::end (shR), 0.0f);
                float* out[2] = { shL, shR };

                if (useMega)
                    bounceMega->render (out, nullptr, juce::jmin (16, total - index), rate, sound.mega);
                else
                    bounce101->render (out, nullptr, juce::jmin (16, total - index), rate, sound.sh);
            }

            mixedL += shL[at] * 2.0f;
            mixedR += shR[at] * 2.0f;
        }

        for (auto& voice : local)
        {
            if (! voice.on)
                continue;

            float voiceL = 0.0f;
            float voiceR = 0.0f;
            renderVoice (voice, sound, rate, sampleRate, root, voiceL, voiceR);
            voice.smooth = 0.5f * (voiceL + voiceR);
            mixedL += voiceL;
            mixedR += voiceR;

            if (! voice.held && voice.envelope < 0.001f && std::abs (voice.smooth) < 0.00008f)
                voice.on = false;
        }

        dest.setSample (0, index, mixedL * gain);
        dest.setSample (1, index, mixedR * gain);
    }

    return true;
}

void KeyboardSynth::rewindRoll()
{
    {
        juce::SpinLock::ScopedLockType guard (lock);
        playCursor = 0;

        // Alone, the roll starts over now. With the sequencer or metronome running, the
        // first step comes on the next step so they stay on the same beat.
        if (rollOn && ! TempoClock::othersRunning (TempoClock::roll))
        {
            samplesLeft = 0.0;
            TempoClock::restart();
        }
    }

    viewBar = 0;

    if (roll != nullptr)
        roll->refresh();
}

void KeyboardSynth::setRollPlaying (bool on)
{
    if (! on && rollRecord)
        setRollRecording (false);

    if (on && rollSampler.load())
    {
        auto* piano = rollPiano.load();

        if (piano == nullptr || ! piano->hasAudio())
            if (onStatus)
                onStatus ("Load a sample on the Sampler. The roll plays it from C4.");
    }

    {
        juce::SpinLock::ScopedLockType guard (lock);
        rollOn = on;
        TempoClock::setRunning (TempoClock::roll, on);

        if (on)
        {
            playCursor = 0;
            samplesLeft = 0.0;
            rollJoin = true;
            heardStep.store (0);
        }
        else
        {
            heardStep.store (-1);
            releaseRoll();
        }
    }

    wasPlaying = on;

    if (roll != nullptr)
        roll->refresh();

    if (onRoll)
        onRoll (on);
}

int KeyboardSynth::freeDivision (int beats, int unit)
{
    for (int division = 128; division >= 4; division /= 2)
        if (division >= unit && beats * (division / unit) <= freeSteps)
            return division;

    return unit;
}

void KeyboardSynth::rescaleNotes (int fromBarSteps, int toBarSteps)
{
    if (fromBarSteps < 1 || toBarSteps < 1 || fromBarSteps == toBarSteps)
        return;

    const double ratio = (double) toBarSteps / (double) fromBarSteps;
    std::vector<RollNote> moved;
    moved.reserve (rollNotes.size());

    for (const auto& note : rollNotes)
    {
        auto next = note;
        next.start = (int) std::llround ((double) note.start * ratio);
        next.length = juce::jmax (1, (int) std::llround ((double) note.length * ratio));
        moved.push_back (next);
    }

    std::sort (moved.begin(), moved.end(), [] (const RollNote& a, const RollNote& b)
    {
        return a.pitch != b.pitch ? a.pitch < b.pitch : a.start < b.start;
    });

    // Rounding to a coarser grid can stack notes of one pitch. The first keeps its place, and an
    // earlier note stops where the next one starts.
    std::vector<RollNote> kept;
    kept.reserve (moved.size());

    for (const auto& note : moved)
    {
        if (! kept.empty() && kept.back().pitch == note.pitch && kept.back().start + kept.back().length > note.start)
        {
            if (kept.back().start == note.start)
                continue;

            kept.back().length = note.start - kept.back().start;
        }

        kept.push_back (note);
    }

    rollNotes = std::move (kept);
    rollPicked.clear();
}

void KeyboardSynth::setMeter (int beats, int unit, int grid, bool keepTiming)
{
    if (unit != 2 && unit != 8 && unit != 16)
        unit = 4;

    const bool loose = grid == noGrid;

    if (grid != 1 && grid != 4 && grid != 8 && grid != 16 && grid != 32)
        grid = 16;

    beats = juce::jlimit (1, 12, beats);

    auto wholeFit = [beats, unit] (int candidate)
    {
        return candidate == 1 && beats % unit == 0 && beats / unit >= 1 && beats / unit <= maxSteps;
    };
    auto stepFit = [beats, unit] (int candidate)
    {
        return candidate >= unit && candidate % unit == 0
            && beats * juce::jmax (1, candidate / unit) <= maxSteps;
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
    const int barSteps = whole ? beats / unit : juce::jlimit (1, freeSteps, beats * per);
    // No Grid draws a 1/16 grid, or the beat when the beat is shorter, over its finer steps.
    const int drawn = juce::jmax (unit, juce::jmin (16, grid));
    const int cell = loose ? juce::jmax (1, grid / drawn) : 1;
    const int previousSteps = stepsPerBar;
    const bool moveNotes = keepTiming && loose != freeGrid && beats == meterBeats && unit == meterUnit
                           && previousSteps != barSteps;

    const auto apply = [&]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (moveNotes)
        {
            rescaleNotes (previousSteps, barSteps);
            playCursor = playCursor * barSteps / juce::jmax (1, previousSteps);
        }

        meterBeats = beats;
        meterUnit = unit;
        gridDivision = grid;
        freeGrid = loose;
        cellSteps = cell;
        stepsPerBeat = per;
        stepsPerBar = barSteps;
        const int total = songSteps();

        if (playCursor >= total)
            playCursor = 0;
    };

    // Turning No Grid on or off moves every note, so undo puts the grid and the notes back together.
    if (moveNotes)
    {
        edit (apply);
        saveRoll();
    }
    else
    {
        apply();
    }

    if (roll != nullptr)
        roll->refresh();
}

void KeyboardSynth::setRollLoop (bool on)
{
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (rollLoop == on)
            return;
    }

    edit ([this, on]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        rollLoop = on;
    });

    saveRoll();
}

void KeyboardSynth::nudgeBar (int delta)
{
    viewBar = juce::jlimit (0, juce::jmax (0, songBars() - viewBars), viewBar + delta);

    if (roll != nullptr)
        roll->refresh();

    saveRoll();
}

void KeyboardSynth::setViewBars (int bars)
{
    viewBars = juce::jlimit (1, songBars(), bars);
    viewBar = juce::jlimit (0, juce::jmax (0, songBars() - viewBars), viewBar);

    if (roll != nullptr)
        roll->refresh();

    saveRoll();
}

void KeyboardSynth::setLengthBars (int bars)
{
    lengthBars = juce::jlimit (1, barCount, bars);
    viewBars = juce::jlimit (1, lengthBars, viewBars);
    viewBar = juce::jlimit (0, juce::jmax (0, lengthBars - viewBars), viewBar);

    if (roll != nullptr)
        roll->refresh();

    saveRoll();
}

void KeyboardSynth::setFold (bool on)
{
    fold = on;

    auto used = 0;

    {
        juce::SpinLock::ScopedLockType guard (lock);

        bool seen[128] = {};

        for (const auto& note : rollNotes)
            if (note.pitch >= 0 && note.pitch < 128 && note.length > 0 && ! seen[note.pitch])
            {
                seen[note.pitch] = true;
                ++used;
            }
    }

    if (roll != nullptr)
        roll->refresh();

    saveRoll();

    if (onStatus == nullptr)
        return;

    if (! on)
        onStatus ("The roll shows every note in the window.");
    else if (used == 0)
        onStatus ("Fold is on. The rows appear as you add notes.");
    else if (used == 1)
        onStatus ("Folded to 1 pitch.");
    else
        onStatus ("Folded to " + juce::String (used) + " pitches.");
}

void KeyboardSynth::setViewLow (int low)
{
    pitchScrolledMs = juce::Time::getMillisecondCounterHiRes();
    viewLow = juce::jlimit (pianoLow, pianoHigh - visibleRows + 1, low);

    if (roll != nullptr)
        roll->repaint();

    saveRoll();
}

void KeyboardSynth::zoomRows (bool inward, int anchorPitch)
{
    const int steps[] = { 8, 10, 12, 16, 20, 24, 30, 36, 48, 60, 72 };
    const int count = (int) (sizeof (steps) / sizeof (steps[0]));
    int index = 0;

    while (index < count - 1 && steps[index] < visibleRows)
        ++index;

    const int next = steps[juce::jlimit (0, count - 1, index + (inward ? -1 : 1))];

    if (next == visibleRows)
        return;

    // The pitch under the mouse keeps its place on screen.
    const int oldRows = visibleRows;
    const int anchor = anchorPitch >= 0 ? anchorPitch : viewLow + oldRows / 2;
    const double share = (double) (anchor - viewLow) / (double) juce::jmax (1, oldRows);
    visibleRows = next;
    setViewLow (anchor - (int) std::lround (share * (double) next));

    if (roll != nullptr)
        roll->refresh();

    if (onStatus)
        onStatus ("The piano shows " + juce::String (visibleRows) + " notes.");
}

void KeyboardSynth::zoomBars (bool inward)
{
    const int next = inward ? juce::jmax (1, viewBars / 2) : juce::jmin (songBars(), viewBars * 2);

    if (next == viewBars)
        return;

    setViewBars (next);

    if (onStatus)
        onStatus (viewBars == 1 ? juce::String ("The piano shows 1 bar.")
                                : "The piano shows " + juce::String (viewBars) + " bars.");
}

int KeyboardSynth::transposeAtStep (int step) const
{
    if (transposePoints.empty())
        return 0;

    const double bar = (double) step / (double) juce::jmax (1, stepsPerBar);
    return juce::jlimit (-transposeRange, transposeRange, (int) std::lround (transposeLineAt (transposePoints, bar)));
}

std::vector<KeyboardSynth::TransposePoint> KeyboardSynth::getTransposePoints() const
{
    juce::SpinLock::ScopedLockType guard (lock);
    return transposePoints;
}

void KeyboardSynth::setTransposePoints (std::vector<TransposePoint> points)
{
    for (auto& point : points)
    {
        point.bar = juce::jlimit (0.0, (double) barCount, point.bar);
        point.semis = juce::jlimit (-transposeRange, transposeRange, point.semis);
    }

    std::stable_sort (points.begin(), points.end(), [] (const TransposePoint& a, const TransposePoint& b) { return a.bar < b.bar; });

    // One dot per place: the later one in the list wins.
    std::vector<TransposePoint> kept;

    for (const auto& point : points)
    {
        if (! kept.empty() && std::abs (kept.back().bar - point.bar) < 1.0e-6)
            kept.back() = point;
        else
            kept.push_back (point);
    }

    juce::SpinLock::ScopedLockType guard (lock);
    transposePoints = std::move (kept);
}

void KeyboardSynth::nudgeLow (int delta)
{
    setViewLow (viewLow + delta);
}

bool KeyboardSynth::isRollRecording() const
{
    return rollRecord;
}

void KeyboardSynth::setRollRecording (bool on)
{
    if (on == rollRecord)
        return;

    // With a count-in, the take starts once it is over.
    if (on && onCountIn && ! countedIn)
    {
        onCountIn ([this]
        {
            countedIn = true;
            setRollRecording (true);
            countedIn = false;

            if (roll != nullptr)
                roll->refresh();
        });
        return;
    }

    if (on)
    {
        // A take starts from the top of the roll, on the same downbeat as the metronome.
        if (isRollPlaying())
            setRollPlaying (false);

        beginEdit();
        recordEdit = true;
        rollRecord = true;

        {
            juce::SpinLock::ScopedLockType guard (lock);

            for (int note = 0; note < 128; ++note)
            {
                recordStart[note] = -1;
                arpRecordStart[note] = -1;
            }
        }

        if (! isRollPlaying())
            setRollPlaying (true);

        if (onStatus)
        {
            auto* piano = rollPiano.load();

            if (rollSampler.load() && (piano == nullptr || ! piano->hasAudio()))
                onStatus ("Load a sample on the Sampler. The roll plays it from C4.");
            else
                onStatus ("Recording the piano roll.");
        }
    }
    else
    {
        for (int note = 0; note < 128; ++note)
        {
            if (recordStart[note] < 0)
                continue;

            const int start = recordStart[note];
            recordStart[note] = -1;
            int endStep = heardStep.load();

            if (endStep < 0)
                endStep = start;

            finishRecordedNote (start, endStep, note);
        }

        {
            juce::SpinLock::ScopedLockType guard (lock);

            for (int note = 0; note < 128; ++note)
                arpRecordOff (note);
        }

        flushRecordedNotes();
        rollRecord = false;

        if (recordEdit)
        {
            recordEdit = false;
            endEdit();
        }

        saveRoll();

        if (onStatus)
            onStatus ("Piano roll recording stopped.");
    }

    if (onRollRecord)
        onRollRecord (on);

    if (roll != nullptr)
        roll->refresh();
}

void KeyboardSynth::finishRecordedNote (int start, int endStep, int pitch)
{
    const int total = songSteps();
    start = juce::jlimit (0, total - 1, start);
    int length = 1;

    if (endStep >= start)
        length = endStep - start + 1;
    else if (endStep >= 0)
        length = (total - start) + endStep + 1;

    length = juce::jlimit (1, total - start, length);
    commitRoll (start, length, pitch, false);
    rollDirty.store (true);
}

void KeyboardSynth::commitRoll (int start, int length, int pitch, bool store)
{
    const int total = songSteps();
    start = juce::jlimit (0, total - 1, start);
    length = juce::jlimit (1, total - start, length);
    pitch = juce::jlimit (0, 127, pitch);
    const int end = start + length;

    edit ([this, start, length, pitch, end]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if ((int) rollNotes.size() >= 4000)
            return;

        rollNotes.erase (std::remove_if (rollNotes.begin(), rollNotes.end(),
                                         [pitch, start, end] (const RollNote& note)
        {
            return note.pitch == pitch && note.start < end && note.start + note.length > start;
        }), rollNotes.end());
        rollNotes.push_back ({ start, length, pitch });
    });

    if (store)
        saveRoll();
}

std::vector<KeyboardSynth::RollNote> KeyboardSynth::liveRollPicked() const
{
    std::vector<RollNote> live;
    juce::SpinLock::ScopedLockType guard (lock);

    for (const auto& item : rollPicked)
        for (const auto& note : rollNotes)
            if (note.start == item.start && note.length == item.length && note.pitch == item.pitch)
            {
                live.push_back (note);
                break;
            }

    return live;
}

bool KeyboardSynth::hasRollSelection() const
{
    return ! liveRollPicked().empty();
}

bool KeyboardSynth::hasRollClipboard() const
{
    return ! rollClipboard.empty();
}

bool KeyboardSynth::copyRollSelection()
{
    const auto live = liveRollPicked();

    if (live.empty())
    {
        if (onStatus)
            onStatus ("Select notes to copy.");

        return false;
    }

    int origin = live.front().start;

    for (const auto& note : live)
        origin = juce::jmin (origin, note.start);

    rollClipboard.clear();

    for (const auto& note : live)
        rollClipboard.push_back ({ note.start - origin, note.length, note.pitch, note.velocity });

    if (onStatus)
        onStatus ("Copied " + juce::String ((int) rollClipboard.size())
                  + (rollClipboard.size() == 1 ? " note." : " notes."));

    return true;
}

bool KeyboardSynth::cutRollSelection()
{
    if (! copyRollSelection())
        return false;

    const auto doomed = liveRollPicked();
    const int count = (int) rollClipboard.size();

    edit ([this, doomed]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        rollNotes.erase (std::remove_if (rollNotes.begin(), rollNotes.end(),
                                         [&doomed] (const RollNote& note)
        {
            for (const auto& item : doomed)
                if (item.start == note.start && item.length == note.length && item.pitch == note.pitch)
                    return true;

            return false;
        }), rollNotes.end());
    });

    rollPicked.clear();
    saveRoll();

    if (roll != nullptr)
        roll->repaint();

    if (onStatus)
        onStatus ("Cut " + juce::String (count) + (count == 1 ? " note." : " notes."));

    return true;
}

bool KeyboardSynth::pasteTimedNotes (const std::vector<TimedNote>& notes, double bpm)
{
    if (notes.empty())
        return false;

    // Grabbed notes need sixteenths. On a coarser grid every note was rounded to a whole
    // beat or more, so short notes piled onto each other and the line came out wrong.
    if (! freeGrid && stepsPerBeat < 4)
    {
        const int before = stepsPerBar;
        setMeter (meterBeats, meterUnit, 16, true);

        // Notes already on the roll keep their place in time on the finer grid.
        if (stepsPerBar != before)
        {
            juce::SpinLock::ScopedLockType guard (lock);
            rescaleNotes (before, stepsPerBar);
        }

        if (onGridRestored)
            onGridRestored (gridCode());

        if (onStatus)
            onStatus ("The piano roll grid is now 1/16, so the grabbed notes keep their timing.");
    }

    // One step is a sixteenth in 4/4: a beat split into stepsPerBeat.
    const double stepSeconds = 60.0 / juce::jlimit (20.0, 300.0, bpm > 0.0 ? bpm : 120.0) / juce::jmax (1, stepsPerBeat);
    double first = notes.front().start;

    for (const auto& note : notes)
        first = juce::jmin (first, note.start);

    std::vector<RollNote> placed;

    for (const auto& note : notes)
    {
        const int start = (int) std::lround ((note.start - first) / stepSeconds);
        const int end = juce::jmax (start + 1, (int) std::lround ((note.start + note.length - first) / stepSeconds));
        placed.push_back ({ start, end - start, juce::jlimit (0, 127, note.pitch), juce::jlimit (1, 127, note.velocity) });
    }

    // Rounding to steps can make two notes on one key overlap. They become one note
    // rather than one wiping out the other when they are placed.
    std::sort (placed.begin(), placed.end(), [] (const RollNote& a, const RollNote& b)
    {
        return a.pitch != b.pitch ? a.pitch < b.pitch : a.start < b.start;
    });

    std::vector<RollNote> joined;

    for (const auto& note : placed)
    {
        if (! joined.empty() && joined.back().pitch == note.pitch && note.start < joined.back().start + joined.back().length)
        {
            auto& last = joined.back();
            last.length = juce::jmax (last.start + last.length, note.start + note.length) - last.start;
            last.velocity = juce::jmax (last.velocity, note.velocity);
            continue;
        }

        joined.push_back (note);
    }

    placed = std::move (joined);

    // The roll shows the notes as the Note Grabber does: every row, and long enough for
    // all of them. Fold packed the rows together and a short Total cut the end off.
    if (fold)
        setFold (false);

    int reach = 0;

    for (const auto& note : placed)
        reach = juce::jmax (reach, note.start + note.length);

    const int barsNeeded = (reach + juce::jmax (1, stepsPerBar) - 1) / juce::jmax (1, stepsPerBar);

    if (barsNeeded > songBars())
        setLengthBars (juce::jmin (barCount, barsNeeded));

    rollClipboard = placed;

    if (! pasteRollNotes())
        return false;

    // Grabbed chords can sit far above or below the rows on screen, so the roll scrolls
    // to the middle of the notes (by count, so a few stray high or low notes do not pull it away).
    std::vector<int> pitches;

    for (const auto& note : placed)
        pitches.push_back (note.pitch);

    std::nth_element (pitches.begin(), pitches.begin() + (std::ptrdiff_t) (pitches.size() / 2), pitches.end());
    setViewLow (pitches[pitches.size() / 2] - visibleRows / 2);
    return true;
}

bool KeyboardSynth::pasteRollNotes()
{
    if (rollClipboard.empty())
    {
        if (onStatus)
            onStatus ("Copy notes before pasting.");

        return false;
    }

    const int barSteps = juce::jmax (1, stepsPerBar);
    const int total = songSteps();
    int anchor = heardStep.load();

    if (anchor < 0)
        anchor = juce::jlimit (0, juce::jmax (0, total - 1), viewBar * barSteps);

    int reach = 0;

    for (const auto& note : rollClipboard)
        reach = juce::jmax (reach, note.start + note.length);

    if (anchor >= total || reach < 1)
    {
        if (onStatus)
            onStatus ("Those notes do not fit.");

        return false;
    }

    if (anchor + reach > total)
        anchor = juce::jmax (0, total - reach);

    std::vector<RollNote> placed;

    edit ([this, anchor, total, &placed]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (const auto& note : rollClipboard)
        {
            int start = anchor + note.start;
            int length = note.length;

            if (start >= total || length < 1)
                continue;

            if (start + length > total)
                length = total - start;

            if (length < 1 || (int) rollNotes.size() >= 4000)
                continue;

            const int noteEnd = start + length;
            const int pitch = juce::jlimit (0, 127, note.pitch);
            rollNotes.erase (std::remove_if (rollNotes.begin(), rollNotes.end(),
                                             [pitch, start, noteEnd] (const RollNote& item)
            {
                return item.pitch == pitch && item.start < noteEnd && item.start + item.length > start;
            }), rollNotes.end());
            rollNotes.push_back ({ start, length, pitch, note.velocity });
            placed.push_back ({ start, length, pitch, note.velocity });
        }
    });

    if (placed.empty())
    {
        if (onStatus)
            onStatus ("Those notes do not fit.");

        return false;
    }

    rollPicked = placed;
    const int shownSteps = juce::jmax (1, stepsPerBar);
    int earliest = placed.front().start;

    for (const auto& item : placed)
        earliest = juce::jmin (earliest, item.start);

    const int noteBar = earliest / shownSteps;

    if (noteBar < viewBar || noteBar >= viewBar + juce::jmax (1, viewBars))
        viewBar = juce::jlimit (0, juce::jmax (0, songBars() - viewBars), noteBar);

    saveRoll();

    if (roll != nullptr)
        roll->refresh();

    if (onStatus)
        onStatus ("Pasted " + juce::String ((int) placed.size())
                  + (placed.size() == 1 ? " note." : " notes."));

    return true;
}

bool KeyboardSynth::duplicateRollSelection()
{
    const auto live = liveRollPicked();

    if (live.empty())
    {
        if (onStatus)
            onStatus ("Select notes to duplicate.");

        return false;
    }

    int origin = live.front().start;
    int far = live.front().start + live.front().length;

    for (const auto& note : live)
    {
        origin = juce::jmin (origin, note.start);
        far = juce::jmax (far, note.start + note.length);
    }

    const int span = juce::jmax (1, far - origin);
    const int total = songSteps();

    for (const auto& note : live)
    {
        if (note.start + span + note.length > total)
        {
            if (onStatus)
                onStatus ("Those notes do not fit after the selection.");

            return false;
        }
    }

    std::vector<RollNote> placed;

    edit ([this, live, span, total, &placed]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (const auto& note : live)
        {
            const int start = note.start + span;
            const int length = note.length;

            if (start < 0 || start >= total || length < 1 || (int) rollNotes.size() >= 4000)
                continue;

            const int noteEnd = start + length;
            const int pitch = juce::jlimit (0, 127, note.pitch);
            rollNotes.erase (std::remove_if (rollNotes.begin(), rollNotes.end(),
                                             [pitch, start, noteEnd] (const RollNote& item)
            {
                return item.pitch == pitch && item.start < noteEnd && item.start + item.length > start;
            }), rollNotes.end());
            rollNotes.push_back ({ start, length, pitch, note.velocity });
            placed.push_back ({ start, length, pitch, note.velocity });
        }
    });

    if (placed.empty())
    {
        if (onStatus)
            onStatus ("Those notes do not fit after the selection.");

        return false;
    }

    rollPicked = placed;
    const int shownSteps = juce::jmax (1, stepsPerBar);
    int earliest = placed.front().start;

    for (const auto& item : placed)
        earliest = juce::jmin (earliest, item.start);

    const int noteBar = earliest / shownSteps;

    if (noteBar < viewBar || noteBar >= viewBar + juce::jmax (1, viewBars))
        viewBar = juce::jlimit (0, juce::jmax (0, songBars() - viewBars), noteBar);

    saveRoll();

    if (roll != nullptr)
        roll->refresh();

    if (onStatus)
        onStatus ("Duplicated " + juce::String ((int) placed.size())
                  + (placed.size() == 1 ? " note." : " notes."));

    return true;
}

void KeyboardSynth::eraseRoll (int step, int pitch)
{
    int removedStart = 0;
    int removedLength = 0;

    if (liftRoll (step, pitch, removedStart, removedLength))
        saveRoll();
}

bool KeyboardSynth::rollHits (int step, int pitch) const
{
    juce::SpinLock::ScopedLockType guard (lock);

    for (const auto& note : rollNotes)
        if (note.pitch == pitch && step >= note.start && step < note.start + note.length)
            return true;

    return false;
}

bool KeyboardSynth::noteSpan (int step, int pitch, int& start, int& length) const
{
    juce::SpinLock::ScopedLockType guard (lock);

    for (const auto& note : rollNotes)
    {
        if (note.pitch == pitch && step >= note.start && step < note.start + note.length)
        {
            start = note.start;
            length = note.length;
            return true;
        }
    }

    return false;
}

bool KeyboardSynth::resizeRollNote (int pitch, int fromStart, int newStart, int newLength,
                                    int& appliedStart, int& appliedLength)
{
    auto applied = false;

    edit ([this, pitch, fromStart, newStart, newLength, &appliedStart, &appliedLength, &applied]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        const int total = songSteps();
        RollNote* note = nullptr;

        for (auto& item : rollNotes)
        {
            if (item.pitch == pitch && item.start == fromStart)
            {
                note = &item;
                break;
            }
        }

        if (note == nullptr)
            return;

        const int oldEnd = note->start + note->length;
        auto leftLimit = 0;
        auto rightLimit = total;

        for (const auto& other : rollNotes)
        {
            if (&other == note || other.pitch != pitch)
                continue;

            const int otherEnd = other.start + other.length;

            if (otherEnd <= note->start)
                leftLimit = juce::jmax (leftLimit, otherEnd);
            else if (other.start >= oldEnd)
                rightLimit = juce::jmin (rightLimit, other.start);
        }

        const int start = juce::jlimit (leftLimit, juce::jmax (leftLimit, rightLimit - 1), newStart);
        const int end = juce::jlimit (start + 1, rightLimit, start + juce::jmax (1, newLength));
        note->start = start;
        note->length = end - start;
        appliedStart = note->start;
        appliedLength = note->length;
        applied = true;
    });

    return applied;
}

bool KeyboardSynth::resizeRollOver (const std::vector<RollNote>& base, int pitch, int fromStart, int newStart,
                                    int newLength, int& appliedStart, int& appliedLength)
{
    auto applied = false;

    edit ([this, &base, pitch, fromStart, newStart, newLength, &appliedStart, &appliedLength, &applied]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        const int total = songSteps();
        const auto moved = std::find_if (base.begin(), base.end(), [pitch, fromStart] (const RollNote& item)
        {
            return item.pitch == pitch && item.start == fromStart;
        });

        if (moved == base.end() || total < 1)
            return;

        const int start = juce::jlimit (0, total - 1, newStart);
        const int end = juce::jlimit (start + 1, total, start + juce::jmax (1, newLength));
        std::vector<RollNote> next;
        next.reserve (base.size() + 1);

        for (auto item = base.begin(); item != base.end(); ++item)
        {
            if (item == moved)
            {
                auto grown = *item;
                grown.start = start;
                grown.length = end - start;
                next.push_back (grown);
                continue;
            }

            const int itemEnd = item->start + item->length;

            if (item->pitch != pitch || itemEnd <= start || item->start >= end)
            {
                next.push_back (*item);
                continue;
            }

            if (item->start < start)
                next.push_back ({ item->start, start - item->start, item->pitch, item->velocity });

            if (itemEnd > end)
                next.push_back ({ end, itemEnd - end, item->pitch, item->velocity });
        }

        rollNotes = std::move (next);
        appliedStart = start;
        appliedLength = end - start;
        applied = true;
    });

    return applied;
}

void KeyboardSynth::moveRollOver (const std::vector<RollNote>& base, const std::vector<RollNote>& moving,
                                  const std::vector<RollNote>& placed)
{
    edit ([this, &base, &moving, &placed]
    {
        std::vector<RollNote> next;
        next.reserve (base.size() + placed.size());

        for (const auto& item : base)
        {
            const bool lifted = std::any_of (moving.begin(), moving.end(), [&item] (const RollNote& note)
            {
                return note.start == item.start && note.length == item.length && note.pitch == item.pitch;
            });

            if (! lifted)
                next.push_back (item);
        }

        for (const auto& note : placed)
        {
            const int end = note.start + note.length;
            std::vector<RollNote> kept;
            kept.reserve (next.size() + 1);

            for (const auto& item : next)
            {
                const int itemEnd = item.start + item.length;

                if (item.pitch != note.pitch || itemEnd <= note.start || item.start >= end)
                {
                    kept.push_back (item);
                    continue;
                }

                if (item.start < note.start)
                    kept.push_back ({ item.start, note.start - item.start, item.pitch, item.velocity });

                if (itemEnd > end)
                    kept.push_back ({ end, itemEnd - end, item.pitch, item.velocity });
            }

            next = std::move (kept);
        }

        next.insert (next.end(), placed.begin(), placed.end());
        juce::SpinLock::ScopedLockType guard (lock);
        rollNotes = std::move (next);
    });
}

void KeyboardSynth::setRollVelocity (const std::vector<RollNote>& targets, int velocity)
{
    velocity = juce::jlimit (1, 127, velocity);

    edit ([this, &targets, velocity]
    {
        juce::SpinLock::ScopedLockType guard (lock);

        for (auto& note : rollNotes)
            for (const auto& target : targets)
                if (note.start == target.start && note.length == target.length && note.pitch == target.pitch)
                {
                    note.velocity = velocity;
                    break;
                }
    });
}

bool KeyboardSynth::carveRoll (int step, int pitch)
{
    bool found = false;

    edit ([this, step, pitch, &found]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        int index = -1;

        for (int note = 0; note < (int) rollNotes.size(); ++note)
        {
            const auto& item = rollNotes[(size_t) note];

            if (item.pitch == pitch && step >= item.start && step < item.start + item.length)
            {
                index = note;
                break;
            }
        }

        if (index < 0)
            return;

        found = true;
        const auto item = rollNotes[(size_t) index];
        const int end = item.start + item.length;

        if (item.length <= 1)
        {
            rollNotes.erase (rollNotes.begin() + index);
            return;
        }

        if (step <= item.start)
        {
            rollNotes[(size_t) index].start = item.start + 1;
            rollNotes[(size_t) index].length = item.length - 1;
            return;
        }

        if (step >= end - 1)
        {
            rollNotes[(size_t) index].length = item.length - 1;
            return;
        }

        rollNotes[(size_t) index].length = step - item.start;
        rollNotes.push_back ({ step + 1, end - (step + 1), pitch, item.velocity });
    });

    return found;
}

bool KeyboardSynth::liftRoll (int step, int pitch, int& removedStart, int& removedLength)
{
    bool found = false;

    edit ([this, step, pitch, &removedStart, &removedLength, &found]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        const auto it = std::find_if (rollNotes.begin(), rollNotes.end(),
                                       [step, pitch] (const RollNote& note)
        {
            return note.pitch == pitch && step >= note.start && step < note.start + note.length;
        });

        if (it == rollNotes.end())
            return;

        removedStart = it->start;
        removedLength = it->length;
        found = true;
        rollNotes.erase (it);
    });

    return found;
}

// Clear takes every note, in every bar. It used to take only notes starting in the
// bars on screen, so notes in other bars, past the Total length, or starting just
// before the view stayed behind and mixed into the next take or paste.
void KeyboardSynth::clearRollBar()
{
    int count = 0;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        count = (int) rollNotes.size();
    }

    edit ([this]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        rollNotes.clear();
        rollPicked.clear();
    });

    saveRoll();

    if (onStatus)
        onStatus (count == 0 ? juce::String ("The piano roll is already empty.")
                             : "Cleared " + juce::String (count) + (count == 1 ? " note." : " notes.") + " Undo brings them back.");
}

void KeyboardSynth::assignAudio (const juce::AudioBuffer<float>& audio, double rate, const juce::String& name)
{
    if (audio.getNumSamples() <= 0 || audio.getNumChannels() <= 0 || rate < 1000.0)
        return;

    auto copy = std::make_shared<juce::AudioBuffer<float>> (audio);

    beginEdit();

    edit ([this, copy, rate, name]
    {
        juce::SpinLock::ScopedLockType guard (lock);
        sampleAudio = copy;
        sampleRateHz = rate;
        sampleName = name.isNotEmpty() ? name : "Sample";
        patch.sampleLevel = juce::jmax (patch.sampleLevel, 0.8f);
    });

    saveSample();
    saveRoll();
    endEdit();

    if (keys != nullptr)
        keys->refreshTone();

    if (onStatus)
        onStatus (sampleName + " plays from C4. The filter and envelope shape it.");
}

bool KeyboardSynth::assignFile (const juce::File& file, juce::String& error)
{
    if (formats == nullptr || ! file.existsAsFile())
    {
        error = "Choose a sound file, or drop one on the synth or the roll.";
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

    const int samples = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> buffer ((int) reader->numChannels, samples);

    if (! reader->read (&buffer, 0, samples, 0, true, true))
    {
        error = "That sample could not be read.";
        return false;
    }

    assignAudio (buffer, reader->sampleRate, file.getFileNameWithoutExtension());
    return true;
}

void KeyboardSynth::load()
{
    if (storage == juce::File())
        return;

    const auto jsonFile = storage.getChildFile ("roll.json");

    if (jsonFile.existsAsFile())
    {
        const auto parsed = juce::JSON::parse (jsonFile);
        const auto* object = parsed.getDynamicObject();

        if (object != nullptr)
        {
            rollLoop = object->hasProperty ("loop") ? (bool) object->getProperty ("loop") : true;
            viewBar = juce::jlimit (0, barCount - 1, (int) object->getProperty ("bar"));
            viewBars = juce::jlimit (1, barCount, object->hasProperty ("bars") ? (int) object->getProperty ("bars") : 4);
            lengthBars = object->hasProperty ("length")
                             ? juce::jlimit (1, barCount, (int) object->getProperty ("length"))
                             : barCount;
            viewBars = juce::jlimit (1, lengthBars, viewBars);
            viewBar = juce::jlimit (0, juce::jmax (0, lengthBars - viewBars), viewBar);
            visibleRows = juce::jlimit (minRows, maxRows, object->hasProperty ("rows") ? (int) object->getProperty ("rows") : defaultRows);
            viewLow = juce::jlimit (pianoLow, pianoHigh - visibleRows + 1, object->hasProperty ("low") ? (int) object->getProperty ("low") : 48);
            fold = object->hasProperty ("fold") && (bool) object->getProperty ("fold");
            velocityLane = object->hasProperty ("velocityLane") && (bool) object->getProperty ("velocityLane");
            transposeLane = ! velocityLane && object->hasProperty ("transposeLane") && (bool) object->getProperty ("transposeLane");
            audition = ! object->hasProperty ("hear") || (bool) object->getProperty ("hear");
            rollSampler.store (true);
            keyOctaves = juce::jlimit (1, 4, object->hasProperty ("octaves") ? (int) object->getProperty ("octaves") : 2);
            const auto savedTone = object->getProperty ("tone").toString();

            if (savedTone == "synth")
                tone.store ((int) Tone::synth);
            else if (savedTone == "bass")
                tone.store ((int) Tone::bass);
            else if (savedTone == "bell")
                tone.store ((int) Tone::bell);
            else if (savedTone == "organ")
                tone.store ((int) Tone::organ);
            else if (savedTone == "sample")
                tone.store ((int) Tone::sample);
            else
                tone.store ((int) Tone::piano);

            if (object->hasProperty ("patch"))
                patch = patchFromVar (object->getProperty ("patch"), patch);
            else
                patch = factoryForTone (savedTone);

            rollNotes.clear();

            if (auto* list = object->getProperty ("notes").getArray())
            {
                for (const auto& item : *list)
                {
                    const auto* note = item.getDynamicObject();

                    if (note == nullptr)
                        continue;

                    RollNote next;
                    next.start = juce::jlimit (0, barCount * freeSteps - 1, (int) note->getProperty ("s"));
                    next.length = juce::jlimit (1, barCount * freeSteps - next.start, (int) note->getProperty ("l"));
                    next.pitch = juce::jlimit (0, 127, (int) note->getProperty ("p"));

                    if (note->hasProperty ("v"))
                        next.velocity = juce::jlimit (1, 127, (int) note->getProperty ("v"));

                    rollNotes.push_back (next);
                }
            }

            transposePoints.clear();

            if (auto* list = object->getProperty ("transpose").getArray())
            {
                for (const auto& item : *list)
                    if (const auto* point = item.getDynamicObject())
                        transposePoints.push_back ({ juce::jlimit (0.0, (double) barCount, (double) point->getProperty ("b")),
                                                     juce::jlimit (-transposeRange, transposeRange, (int) point->getProperty ("t")) });

                std::stable_sort (transposePoints.begin(), transposePoints.end(),
                                  [] (const TransposePoint& a, const TransposePoint& b) { return a.bar < b.bar; });
            }
        }
    }

    if (formats != nullptr)
    {
        const auto file = storage.getChildFile ("sample.wav");

        if (file.existsAsFile())
        {
            std::unique_ptr<juce::AudioFormatReader> reader (formats->createReaderFor (file));

            if (reader != nullptr && reader->lengthInSamples > 0 && reader->numChannels > 0)
            {
                const int samples = (int) juce::jmin (reader->lengthInSamples, (juce::int64) reader->sampleRate * 30);
                auto buffer = std::make_shared<juce::AudioBuffer<float>> ((int) reader->numChannels, samples);

                if (reader->read (buffer.get(), 0, samples, 0, true, true))
                {
                    sampleAudio = std::move (buffer);
                    sampleRateHz = reader->sampleRate;

                    if (sampleName.isEmpty())
                        sampleName = "Sample";
                }
            }
        }
    }

    if (keys != nullptr)
        keys->refreshTone();

    if (roll != nullptr)
        roll->refresh();
}

KeyboardSynth::Snapshot KeyboardSynth::captureEdit() const
{
    Snapshot snap;
    juce::SpinLock::ScopedLockType guard (lock);
    snap.level = level.load();
    snap.rollLevel = rollLevel.load();
    snap.tone = tone.load();
    snap.octave = octave.load();
    snap.keyOctaves = keyOctaves;
    snap.patch = patch;
    snap.rollLoop = rollLoop;
    snap.sample = sampleAudio;
    snap.sampleRate = sampleRateHz;
    snap.sampleName = sampleName;
    snap.grid = gridCode();
    snap.notes.reserve (rollNotes.size());

    for (const auto& note : rollNotes)
        snap.notes.push_back ({ note.start, note.length, note.pitch, note.velocity });

    snap.transpose = transposePoints;
    return snap;
}

bool KeyboardSynth::sameEdit (const Snapshot& before, const Snapshot& after) const
{
    if (before.tone != after.tone || before.octave != after.octave || before.keyOctaves != after.keyOctaves
        || before.rollLoop != after.rollLoop || before.grid != after.grid
        || before.sample != after.sample || before.sampleName != after.sampleName
        || ! samePatch (before.patch, after.patch)
        || std::abs (before.level - after.level) > 0.0001f
        || std::abs (before.rollLevel - after.rollLevel) > 0.0001f
        || std::abs (before.sampleRate - after.sampleRate) > 0.1
        || before.notes.size() != after.notes.size())
        return false;

    for (size_t index = 0; index < before.notes.size(); ++index)
    {
        const auto& left = before.notes[index];
        const auto& right = after.notes[index];

        if (left.start != right.start || left.length != right.length || left.pitch != right.pitch
            || left.velocity != right.velocity)
            return false;
    }

    if (before.transpose.size() != after.transpose.size())
        return false;

    for (size_t index = 0; index < before.transpose.size(); ++index)
        if (std::abs (before.transpose[index].bar - after.transpose[index].bar) > 1.0e-6
            || before.transpose[index].semis != after.transpose[index].semis)
            return false;

    return true;
}

void KeyboardSynth::beginEdit()
{
    if (restoringEdit)
        return;

    if (editDepth++ == 0)
        editHeld = captureEdit();
}

void KeyboardSynth::endEdit()
{
    if (restoringEdit || editDepth <= 0)
        return;

    if (--editDepth > 0)
        return;

    if (onEdited == nullptr)
        return;

    const auto now = captureEdit();

    if (! sameEdit (editHeld, now))
        onEdited (editHeld);
}

void KeyboardSynth::edit (const std::function<void()>& change)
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

void KeyboardSynth::restoreEdit (const Snapshot& snapshot)
{
    std::shared_ptr<juce::AudioBuffer<float>> previous;
    restoringEdit = true;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        previous = sampleAudio;
        level.store (snapshot.level);
        rollLevel.store (snapshot.rollLevel);
        tone.store (snapshot.tone);
        octave.store (snapshot.octave);
        keyOctaves = juce::jlimit (1, 4, snapshot.keyOctaves);
        patch = sanitizePatch (snapshot.patch);
        applyPolyphony();
        rollLoop = snapshot.rollLoop;
        sampleAudio = snapshot.sample;
        sampleRateHz = snapshot.sampleRate;
        sampleName = snapshot.sampleName;
        rollNotes.clear();
        rollNotes.reserve (snapshot.notes.size());

        for (const auto& note : snapshot.notes)
            rollNotes.push_back ({ note.start, note.length, note.pitch, note.velocity });

        transposePoints = snapshot.transpose;
    }

    // The notes were saved in that grid's steps.
    if (snapshot.grid != gridCode())
    {
        setMeter (meterBeats, meterUnit, snapshot.grid);

        if (onGridRestored)
            onGridRestored (gridCode());
    }

    const bool sampleChanged = previous != sampleAudio;
    restoringEdit = false;

    if (sampleChanged)
        saveSample();

    saveRoll();

    if (keys != nullptr)
    {
        keys->setShownLevel (snapshot.level);
        keys->refreshTone();
    }

    if (roll != nullptr)
    {
        roll->setShownLevel (snapshot.rollLevel);
        roll->refresh();
    }
}

void KeyboardSynth::saveSample()
{
    if (storage == juce::File())
        return;

    std::shared_ptr<juce::AudioBuffer<float>> audio;
    double rate = 0.0;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        audio = sampleAudio;
        rate = sampleRateHz;
    }

    const auto file = storage.getChildFile ("sample.wav");

    if (audio == nullptr)
    {
        file.deleteFile();
        return;
    }

    juce::String error;
    writeWavFile (file, *audio, rate, 32, {}, error);
}

void KeyboardSynth::saveRoll()
{
    if (storage == juce::File())
        return;

    std::vector<RollNote> notes;
    std::vector<TransposePoint> shifts;
    bool loop = true;
    int bar = 0;
    int bars = 4;
    int song = barCount;
    int low = 48;
    bool folded = false;
    int octaves = 2;
    bool samplerEngine = false;
    Tone saved = Tone::piano;
    Patch sound;

    {
        juce::SpinLock::ScopedLockType guard (lock);
        notes = rollNotes;
        shifts = transposePoints;
        loop = rollLoop;
        bar = viewBar;
        bars = viewBars;
        song = songBars();
        low = viewLow;
        folded = fold;
        octaves = keyOctaves;
        samplerEngine = rollSampler.load();
        saved = getTone();
        sound = patch;
    }

    auto root = new juce::DynamicObject();
    juce::Array<juce::var> list;

    for (const auto& note : notes)
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("s", note.start);
        item->setProperty ("l", note.length);
        item->setProperty ("p", note.pitch);
        item->setProperty ("v", note.velocity);
        list.add (juce::var (item));
    }

    root->setProperty ("notes", list);
    root->setProperty ("loop", loop);
    root->setProperty ("bar", bar);
    root->setProperty ("bars", bars);
    root->setProperty ("length", song);
    root->setProperty ("low", low);
    root->setProperty ("rows", visibleRows);
    root->setProperty ("fold", folded);
    root->setProperty ("velocityLane", velocityLane);
    root->setProperty ("transposeLane", transposeLane);

    juce::Array<juce::var> shiftList;

    for (const auto& point : shifts)
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("b", point.bar);
        item->setProperty ("t", point.semis);
        shiftList.add (juce::var (item));
    }

    root->setProperty ("transpose", shiftList);
    root->setProperty ("hear", audition);
    root->setProperty ("octaves", octaves);
    root->setProperty ("engine", samplerEngine ? "sampler" : "synth");
    root->setProperty ("tone", toneName (saved).toLowerCase());
    root->setProperty ("patch", patchToVar (sound));
    storage.createDirectory();
    storage.getChildFile ("roll.json").replaceWithText (juce::JSON::toString (juce::var (root)));
}
