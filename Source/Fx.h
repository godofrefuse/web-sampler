#pragma once

#include "PitchFx.h"
#include <JuceHeader.h>
#include <vector>
#include <cmath>

// One effect layer. Reverb type is room, hall, plate, or spring. Delay type is
// stereo, ping-pong, or tape. Chorus type is chorus, flanger, or vibrato.
// Delay stores its note in a and feedback in b.
struct FxLayer
{
    bool on = false;
    int type = 0;
    float mix = 0.28f;
    float a = 0.55f;
    float b = 0.35f;
    // Reverb: pre-delay, decay time, low cut, stereo width, and tail movement, all 0 to 1.
    float pre = 0.12f;
    float decay = 0.45f;
    float lowCut = 0.2f;
    float width = 1.0f;
    float mod = 0.35f;
    // Delay: sync to a note at the tempo, or a free time in milliseconds.
    bool sync = true;
    float ms = 0.62f;
    // Chorus: the sweep's rate as a note value at the tempo instead of Hz.
    bool rateSync = false;

    // The settings added after the first five, packed for the clip list and racks.
    juce::String packMore() const
    {
        return juce::String (pre, 4) + "," + juce::String (decay, 4) + "," + juce::String (lowCut, 4) + ","
             + juce::String (width, 4) + "," + juce::String (mod, 4) + "," + juce::String (sync ? 1 : 0) + ","
             + juce::String (ms, 4) + "," + juce::String (rateSync ? 1 : 0);
    }

    void unpackMore (const juce::String& text)
    {
        const auto field = juce::StringArray::fromTokens (text, ",", "");
        const auto take = [&field] (int index, float fallback)
        {
            return index < field.size() && field[index].trim().isNotEmpty()
                       ? juce::jlimit (0.0f, 1.0f, field[index].getFloatValue()) : fallback;
        };
        pre = take (0, pre);
        decay = take (1, decay);
        lowCut = take (2, lowCut);
        width = take (3, width);
        mod = take (4, mod);
        sync = field.size() > 5 ? field[5].getIntValue() != 0 : sync;
        ms = take (6, ms);
        rateSync = field.size() > 7 && field[7].getIntValue() != 0;
    }

    void takeMore (const FxLayer& other)
    {
        pre = other.pre;
        decay = other.decay;
        lowCut = other.lowCut;
        width = other.width;
        mod = other.mod;
        sync = other.sync;
        ms = other.ms;
        rateSync = other.rateSync;
    }
};

// The reverb's scales, shared by the sound and the knobs.
inline double reverbPreMs (float x)    { return 250.0 * juce::jlimit (0.0f, 1.0f, x) * juce::jlimit (0.0f, 1.0f, x); }
inline double reverbDecaySec (float x) { return 0.25 * std::pow (60.0, (double) juce::jlimit (0.0f, 1.0f, x)); }
inline double reverbLowCutHz (float x) { return 20.0 * std::pow (40.0, (double) juce::jlimit (0.0f, 1.0f, x)); }
inline double reverbToneHz (float x)   { return 1200.0 * std::pow (15.0, (double) juce::jlimit (0.0f, 1.0f, x)); }
// A free delay time, 1 ms to 2 s.
inline double delayFreeMs (float x)    { return std::pow (2000.0, (double) juce::jlimit (0.0f, 1.0f, x)); }

// Playback and export effects for one clip. Reverb, delay, and chorus can be on together.
// The stored sample stays dry.
struct FxSettings
{
    int kind = 0;
    int type = 0;
    float mix = 0.28f;
    float a = 0.55f;
    float b = 0.35f;
    bool on = false;
    FxLayer reverb;
    FxLayer delay;
    FxLayer chorus;
    HarmonySettings harmony;

    bool layered() const { return reverb.on || delay.on || chorus.on; }
    bool classic() const { return layered() || (on && kind >= 1 && kind <= 3); }
    bool active() const { return classic() || harmony.active(); }
};

inline const char* delayTypeName (int type)
{
    static const char* names[] = { "Stereo", "Ping-Pong", "Tape", "Grain" };
    return names[juce::jlimit (0, 3, type)];
}

inline const char* chorusTypeName (int type)
{
    static const char* names[] = { "Chorus", "Flanger", "Vibrato" };
    return names[juce::jlimit (0, 2, type)];
}

// The settings a clip keeps beyond the first FX version: the delay and chorus
// types and the Harmonizer, packed in one line so old clip lists still load.
inline juce::String packFxExtra (const FxSettings& settings)
{
    return "dt=" + juce::String (settings.delay.type) + ";ct=" + juce::String (settings.chorus.type)
         + ";rx=" + settings.reverb.packMore() + ";dx=" + settings.delay.packMore() + ";cx=" + settings.chorus.packMore()
         + ";har=" + settings.harmony.pack();
}

inline void unpackFxExtra (const juce::String& text, FxSettings& settings)
{
    for (const auto& part : juce::StringArray::fromTokens (text, ";", ""))
    {
        const auto key = part.upToFirstOccurrenceOf ("=", false, false).trim();
        const auto body = part.fromFirstOccurrenceOf ("=", false, false).trim();

        if (key == "dt")
            settings.delay.type = juce::jlimit (0, 3, body.getIntValue());
        else if (key == "ct")
            settings.chorus.type = juce::jlimit (0, 2, body.getIntValue());
        else if (key == "rx")
            settings.reverb.unpackMore (body);
        else if (key == "dx")
            settings.delay.unpackMore (body);
        else if (key == "cx")
            settings.chorus.unpackMore (body);
        else if (key == "har")
            settings.harmony.unpack (body);
    }
}

// Delay time is a note at the current tempo. The stored 0-1 value picks one of these.
struct DelayDivision
{
    const char* label;
    double quarters;
};

inline const DelayDivision delayDivisions[] = {
    { "1/16", 0.25 },
    { "1/16T", 1.0 / 6.0 },
    { "1/16.", 0.375 },
    { "1/8", 0.5 },
    { "1/8T", 1.0 / 3.0 },
    { "1/8.", 0.75 },
    { "1/4", 1.0 },
    { "1/4T", 2.0 / 3.0 },
    { "1/4.", 1.5 },
    { "1/2", 2.0 },
    { "1/2.", 3.0 },
    { "1/1", 4.0 }
};

inline constexpr int delayDivisionCount = (int) (sizeof (delayDivisions) / sizeof (delayDivisions[0]));

inline int delayDivisionIndex (float stored)
{
    if (delayDivisionCount <= 1)
        return 0;

    const float unit = juce::jlimit (0.0f, 1.0f, stored) * (float) (delayDivisionCount - 1);
    return juce::jlimit (0, delayDivisionCount - 1, juce::roundToInt (unit));
}

inline float delayDivisionStored (int index)
{
    if (delayDivisionCount <= 1)
        return 0.0f;

    return (float) juce::jlimit (0, delayDivisionCount - 1, index) / (float) (delayDivisionCount - 1);
}

inline double delayDivisionSeconds (float stored, double bpm)
{
    const double quarters = delayDivisions[delayDivisionIndex (stored)].quarters;
    const double tempo = juce::jlimit (20.0, 300.0, bpm > 0.0 ? bpm : 120.0);
    return juce::jlimit (0.01, 8.0, quarters * 60.0 / tempo);
}

// The reverb: a pre-delay, a diffuser that smears the attack, and eight delay
// lines feeding back through a Householder matrix. Each line loses highs (Tone)
// and level (Decay) on every trip, and slow modulation keeps the tail from ringing.
// Room, Hall, Plate, and Spring change the line lengths, density, and colour.
class FdnReverb
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        const int preMax = (int) std::ceil (rate * 0.26) + 4;
        const int lineMax = (int) std::ceil (rate * 0.16) + 8;

        for (auto& line : pre)
            line.assign ((size_t) preMax, 0.0f);

        for (auto& line : lines)
            line.assign ((size_t) lineMax, 0.0f);

        for (auto& channel : diffuse)
            for (auto& stage : channel)
                stage.buffer.assign ((size_t) (std::ceil (rate * 0.03) + 4), 0.0f);

        for (auto& channel : chirp)
            for (auto& stage : channel)
                stage.buffer.assign ((size_t) (std::ceil (rate * 0.004) + 4), 0.0f);

        reset();
    }

    void reset()
    {
        for (auto& line : pre)
            std::fill (line.begin(), line.end(), 0.0f);

        for (auto& line : lines)
            std::fill (line.begin(), line.end(), 0.0f);

        for (auto& channel : diffuse)
            for (auto& stage : channel)
                stage.clear();

        for (auto& channel : chirp)
            for (auto& stage : channel)
                stage.clear();

        preWrite = 0;
        lineWrite = 0;
        std::fill (std::begin (damp), std::end (damp), 0.0f);
        lowState[0] = lowState[1] = 0.0f;
        phase = 0.0;
    }

    // right may be null for a mono buffer.
    void process (float* left, float* right, int num, const FxLayer& layer)
    {
        if (lines[0].empty() || num <= 0)
            return;

        const int type = juce::jlimit (0, 3, layer.type);
        const float size = juce::jlimit (0.0f, 1.0f, layer.a);
        // Per type: line length, diffusion, decay, tone, and width scales.
        static const float typeScale[] = { 0.45f, 1.0f, 0.7f, 0.35f };
        static const float typeDiffuse[] = { 0.62f, 0.7f, 0.78f, 0.5f };
        static const float typeDecay[] = { 0.55f, 1.25f, 1.0f, 0.8f };
        static const float typeTone[] = { 0.8f, 0.9f, 1.4f, 1.2f };
        static const float typeWidth[] = { 0.85f, 1.0f, 1.0f, 0.35f };
        // Base lengths in milliseconds, spread so the echoes do not line up.
        static const float baseMs[lineCount] = { 29.7f, 37.1f, 41.1f, 43.7f, 53.3f, 59.9f, 67.9f, 73.1f };
        static const float diffuseMs[diffuseCount] = { 4.77f, 3.59f, 12.73f, 9.31f };
        const float lengthScale = typeScale[type] * (0.55f + size * 1.1f);
        const double seconds = reverbDecaySec (layer.decay) * typeDecay[type];
        const double toneHz = juce::jlimit (800.0, rate * 0.45, reverbToneHz (layer.b) * typeTone[type]);
        const float dampCoef = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * toneHz / rate);
        const float lowCoef = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * reverbLowCutHz (layer.lowCut) / rate);
        const float diffusion = typeDiffuse[type];
        const float width = juce::jlimit (0.0f, 1.0f, layer.width) * typeWidth[type];
        const float mix = juce::jlimit (0.0f, 1.0f, layer.mix);
        const float dry = 1.0f - mix * 0.5f;
        const float wetGain = mix * 0.9f;
        const int preSize = (int) pre[0].size();
        const int preDelay = juce::jlimit (0, preSize - 2, (int) (reverbPreMs (layer.pre) * 0.001 * rate));
        const float modDepth = (float) (rate * 0.0012) * juce::jlimit (0.0f, 1.0f, layer.mod);
        const double modStep = (0.25 + 0.6 * (double) layer.mod) / rate;
        const int lineSize = (int) lines[0].size();
        float lengths[lineCount];
        float gains[lineCount];
        int diffuseDelay[diffuseCount];

        for (int index = 0; index < lineCount; ++index)
        {
            lengths[index] = juce::jlimit (8.0f, (float) lineSize - modDepth - 4.0f,
                                           (float) (baseMs[index] * 0.001 * rate) * lengthScale);
            gains[index] = (float) std::pow (10.0, -3.0 * (double) lengths[index] / (seconds * rate));
        }

        for (int stage = 0; stage < diffuseCount; ++stage)
            diffuseDelay[stage] = juce::jmax (2, (int) (diffuseMs[stage] * 0.001 * rate * (0.6 + 0.4 * lengthScale)));

        for (int i = 0; i < num; ++i)
        {
            const float inL = left[i];
            const float inR = right != nullptr ? right[i] : inL;

            pre[0][(size_t) preWrite] = inL;
            pre[1][(size_t) preWrite] = inR;
            int readAt = preWrite - preDelay;

            if (readAt < 0)
                readAt += preSize;

            float feedL = pre[0][(size_t) readAt];
            float feedR = pre[1][(size_t) readAt];

            if (++preWrite >= preSize)
                preWrite = 0;

            // Spring: a chain of short all-passes gives the chirp of a spring tank.
            if (type == 3)
            {
                for (int stage = 0; stage < chirpCount; ++stage)
                {
                    feedL = chirp[0][stage].run (feedL, 3 + stage, 0.62f);
                    feedR = chirp[1][stage].run (feedR, 4 + stage, 0.62f);
                }
            }

            // Diffusion smears the attack into a wash before the tank.
            for (int stage = 0; stage < diffuseCount; ++stage)
            {
                feedL = diffuse[0][stage].run (feedL, diffuseDelay[stage], diffusion);
                feedR = diffuse[1][stage].run (feedR, diffuseDelay[stage] + 7, diffusion);
            }

            phase += modStep;

            if (phase >= 1.0)
                phase -= 1.0;

            float out[lineCount];
            float sum = 0.0f;

            for (int index = 0; index < lineCount; ++index)
            {
                // Half the lines drift a little in length, each at its own phase.
                float length = lengths[index];

                if ((index & 1) == 0)
                    length += modDepth * (float) std::sin ((phase + (double) index * 0.13) * juce::MathConstants<double>::twoPi);

                float pos = (float) lineWrite - length;

                while (pos < 0.0f)
                    pos += (float) lineSize;

                const int i0 = juce::jmin (lineSize - 1, (int) pos);
                const int i1 = i0 + 1 < lineSize ? i0 + 1 : 0;
                const float frac = pos - (float) i0;
                const auto& line = lines[index];
                const float value = line[(size_t) i0] + (line[(size_t) i1] - line[(size_t) i0]) * frac;
                damp[index] = value + (damp[index] - value) * dampCoef;
                out[index] = damp[index] * gains[index];
                sum += out[index];
            }

            const float householder = sum * (2.0f / (float) lineCount);
            float wetL = 0.0f;
            float wetR = 0.0f;

            for (int index = 0; index < lineCount; ++index)
            {
                const float input = (index & 1) == 0 ? feedL : feedR;
                lines[index][(size_t) lineWrite] = out[index] - householder + input * 0.35f;
                const float sign = (index & 2) == 0 ? 1.0f : -1.0f;

                if ((index & 1) == 0)
                    wetL += out[index] * sign;
                else
                    wetR += out[index] * sign;
            }

            if (++lineWrite >= lineSize)
                lineWrite = 0;

            // Low cut on the tail, then width as mid and side.
            lowState[0] = wetL + (lowState[0] - wetL) * lowCoef;
            lowState[1] = wetR + (lowState[1] - wetR) * lowCoef;
            const float cutL = wetL - lowState[0];
            const float cutR = wetR - lowState[1];
            const float mid = 0.5f * (cutL + cutR);
            const float side = 0.5f * (cutL - cutR) * width;

            if (right != nullptr)
            {
                left[i] = inL * dry + (mid + side) * wetGain;
                right[i] = inR * dry + (mid - side) * wetGain;
            }
            else
            {
                left[i] = inL * dry + mid * wetGain;
            }
        }
    }

private:
    static constexpr int lineCount = 8;
    static constexpr int diffuseCount = 4;
    static constexpr int chirpCount = 8;

    struct AllPass
    {
        std::vector<float> buffer;
        int write = 0;

        void clear()
        {
            std::fill (buffer.begin(), buffer.end(), 0.0f);
            write = 0;
        }

        float run (float input, int delay, float gain)
        {
            const int size = (int) buffer.size();

            if (size < 2)
                return input;

            int readAt = write - juce::jlimit (1, size - 1, delay);

            if (readAt < 0)
                readAt += size;

            const float held = buffer[(size_t) readAt];
            const float into = input + held * gain;
            buffer[(size_t) write] = into;

            if (++write >= size)
                write = 0;

            return held - into * gain;
        }
    };

    double rate = 48000.0;
    std::vector<float> pre[2];
    std::vector<float> lines[lineCount];
    AllPass diffuse[2][diffuseCount];
    AllPass chirp[2][chirpCount];
    int preWrite = 0;
    int lineWrite = 0;
    float damp[lineCount] {};
    float lowState[2] {};
    double phase = 0.0;
};

class FxEngine
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        const int delayMax = (int) std::ceil (rate * 8.0) + 8;
        const int chorusMax = (int) std::ceil (rate * 0.05) + 8;

        for (int channel = 0; channel < 2; ++channel)
        {
            delay[(size_t) channel].assign ((size_t) delayMax, 0.0f);
            chorus[(size_t) channel].assign ((size_t) chorusMax, 0.0f);
            delayWrite[(size_t) channel] = 0;
            chorusWrite[(size_t) channel] = 0;
        }

        delaySamples = delayMax;
        chorusSamples = chorusMax;
        chorusPhase = 0.0;
        reverb.prepare (rate);
        harmony.prepare (rate);
        prepared = true;
        applied = {};
    }

    void reset()
    {
        reverb.reset();

        for (int channel = 0; channel < 2; ++channel)
        {
            std::fill (delay[(size_t) channel].begin(), delay[(size_t) channel].end(), 0.0f);
            std::fill (chorus[(size_t) channel].begin(), chorus[(size_t) channel].end(), 0.0f);
            delayWrite[(size_t) channel] = 0;
            chorusWrite[(size_t) channel] = 0;
        }

        chorusPhase = 0.0;
        delayTone[0] = delayTone[1] = 0.0f;

        for (auto& side : grains)
            for (auto& grain : side)
                grain = {};

        grainClock[0] = grainClock[1] = 0;
        flangeFeedback[0] = flangeFeedback[1] = 0.0f;
        tapePhase = 0.0;
        harmony.reset();
        applied = {};
    }

    void process (juce::AudioBuffer<float>& buffer, int start, int num, const FxSettings& settings, double bpm = 120.0)
    {
        if (! prepared || num <= 0 || buffer.getNumChannels() <= 0 || ! settings.active())
            return;

        juce::ScopedNoDenormals noDenormals;

        // The Harmonizer comes first, so its voices go through the delay and reverb too.
        if (settings.harmony.active())
        {
            if (! harmonyWasOn)
                harmony.reset();

            harmony.process (buffer, start, num, settings.harmony);
        }

        harmonyWasOn = settings.harmony.active();

        if (! settings.classic())
            return;

        if (settings.layered())
        {
            if (settings.reverb.on && (! applied.reverb.on || settings.reverb.type != applied.reverb.type))
                reverb.reset();

            if (settings.delay.on && ! applied.delay.on)
                clearDelay();

            if (settings.chorus.on && ! applied.chorus.on)
                clearChorus();

            applied = settings;

            if (settings.reverb.on)
                processReverb (buffer, start, num, layerSettings (settings.reverb, 1));

            if (settings.delay.on)
                processDelay (buffer, start, num, layerSettings (settings.delay, 2), bpm);

            if (settings.chorus.on)
                processChorus (buffer, start, num, layerSettings (settings.chorus, 3), bpm);

            return;
        }

        if (settings.kind != applied.kind || settings.type != applied.type)
            reset();

        applied = settings;

        if (settings.kind == 1)
            processReverb (buffer, start, num, settings);
        else if (settings.kind == 2)
            processDelay (buffer, start, num, settings, bpm);
        else
            processChorus (buffer, start, num, settings, bpm);
    }

private:
    static FxSettings layerSettings (const FxLayer& layer, int kind)
    {
        FxSettings one;
        one.kind = kind;
        one.type = layer.type;
        one.mix = layer.mix;
        one.a = layer.a;
        one.b = layer.b;
        one.on = layer.on;
        one.reverb.takeMore (layer);
        one.delay.takeMore (layer);
        return one;
    }

    void clearDelay()
    {
        for (int channel = 0; channel < 2; ++channel)
        {
            std::fill (delay[(size_t) channel].begin(), delay[(size_t) channel].end(), 0.0f);
            delayWrite[(size_t) channel] = 0;
        }
    }

    void clearChorus()
    {
        for (int channel = 0; channel < 2; ++channel)
        {
            std::fill (chorus[(size_t) channel].begin(), chorus[(size_t) channel].end(), 0.0f);
            chorusWrite[(size_t) channel] = 0;
        }

        chorusPhase = 0.0f;
    }

    static float readLine (const std::vector<float>& line, int writeIndex, float behind)
    {
        const int count = (int) line.size();

        if (count < 2)
            return 0.0f;

        const float distance = juce::jlimit (1.0f, (float) (count - 2), behind);
        float pos = (float) writeIndex - distance;

        while (pos < 0.0f)
            pos += (float) count;

        const int i0 = juce::jmin (count - 1, (int) pos);
        const int i1 = i0 + 1 < count ? i0 + 1 : 0;
        const float frac = pos - (float) i0;
        return line[(size_t) i0] * (1.0f - frac) + line[(size_t) i1] * frac;
    }

    void processReverb (juce::AudioBuffer<float>& buffer, int start, int num, const FxSettings& settings)
    {
        FxLayer layer = settings.reverb;
        layer.type = settings.type;
        layer.mix = settings.mix;
        layer.a = settings.a;
        layer.b = settings.b;
        reverb.process (buffer.getWritePointer (0, start),
                        buffer.getNumChannels() > 1 ? buffer.getWritePointer (1, start) : nullptr, num, layer);
    }

    void processDelay (juce::AudioBuffer<float>& buffer, int start, int num, const FxSettings& settings, double bpm)
    {
        if (delaySamples < 4)
            return;

        const float mix = juce::jlimit (0.0f, 1.0f, settings.mix);
        const float feedback = juce::jlimit (0.0f, 0.88f, settings.b * 0.88f);
        const float seconds = settings.delay.sync ? (float) delayDivisionSeconds (settings.a, bpm)
                                                  : (float) (delayFreeMs (settings.delay.ms) * 0.001);
        const float behind = juce::jlimit (1.0f, (float) (delaySamples - 2), (float) (rate * (double) seconds));
        const float dry = 1.0f - mix * 0.35f;
        const int channels = juce::jmin (2, buffer.getNumChannels());
        const int type = juce::jlimit (0, 3, settings.type);

        if (type == 3)
        {
            processGrains (buffer, start, num, mix, dry, feedback, behind, channels);
            return;
        }

        // Repeats lose a little top end each time, like a real echo. Tape loses more.
        const double toneHz = type == 2 ? 3200.0 : 9000.0;
        const float tone = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * toneHz / rate));
        const double wowStep = 0.6 / rate;

        for (int index = 0; index < num; ++index)
        {
            float wow = 0.0f;

            if (type == 2)
            {
                tapePhase += wowStep;

                if (tapePhase >= 1.0)
                    tapePhase -= 1.0;

                wow = (float) (std::sin (tapePhase * juce::MathConstants<double>::twoPi) * rate * 0.0012);
            }

            if (type == 1 && channels == 2)
            {
                // Ping-pong: the input enters on the left, and each repeat crosses sides.
                float* left = buffer.getWritePointer (0, start);
                float* right = buffer.getWritePointer (1, start);
                const float inL = left[index];
                const float inR = right[index];
                const float wetL = readLine (delay[0], delayWrite[0], behind);
                const float wetR = readLine (delay[1], delayWrite[1], behind);
                delayTone[0] += tone * (wetR - delayTone[0]);
                delayTone[1] += tone * (wetL - delayTone[1]);
                delay[0][(size_t) delayWrite[0]] = 0.5f * (inL + inR) + delayTone[0] * feedback;
                delay[1][(size_t) delayWrite[1]] = delayTone[1] * feedback;
                left[index] = inL * dry + wetL * mix;
                right[index] = inR * dry + wetR * mix;

                for (int channel = 0; channel < 2; ++channel)
                    if (++delayWrite[channel] >= delaySamples)
                        delayWrite[channel] = 0;

                continue;
            }

            for (int channel = 0; channel < channels; ++channel)
            {
                auto& line = delay[(size_t) channel];
                const int write = delayWrite[(size_t) channel];
                const float wet = readLine (line, write, juce::jlimit (1.0f, (float) (delaySamples - 2), behind + wow));
                float* data = buffer.getWritePointer (channel, start);
                const float input = data[index];
                delayTone[channel] += tone * (wet - delayTone[channel]);
                float back = delayTone[channel] * feedback;

                if (type == 2)
                    back = std::tanh (back * 1.4f) * 0.72f;

                line[(size_t) write] = input + back;
                data[index] = input * dry + wet * mix;
                int next = write + 1;

                if (next >= delaySamples)
                    next = 0;

                delayWrite[(size_t) channel] = next;
            }
        }
    }

    // Grain: the echo is rebuilt from short overlapping grains read around the delay time,
    // each faded in and out, scattered a little in time, and now and then played backwards.
    // The repeats come back as a shimmering, broken-up cloud instead of a clean copy.
    void processGrains (juce::AudioBuffer<float>& buffer, int start, int num, float mix, float dry,
                        float feedback, float behind, int channels)
    {
        // Each grain lasts about 90 ms; a new one starts every quarter of that, so four overlap.
        const int grainLength = juce::jmax (64, (int) (rate * 0.09));
        const int spawnEvery = juce::jmax (16, grainLength / 4);
        const float scatter = (float) (rate * 0.05);
        const float limit = (float) (delaySamples - 2);
        const float tone = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * 7000.0 / rate));

        for (int index = 0; index < num; ++index)
        {
            for (int channel = 0; channel < channels; ++channel)
            {
                auto& slots = grains[channel];

                if (--grainClock[channel] <= 0)
                {
                    grainClock[channel] = spawnEvery;

                    for (auto& grain : slots)
                    {
                        if (grain.on)
                            continue;

                        grain.on = true;
                        grain.pos = 0;
                        grain.length = grainLength;
                        grain.reverse = grainRandom.nextFloat() < 0.25f;
                        grain.offset = juce::jlimit (1.0f, limit - 2.0f * (float) grainLength,
                                                     behind + (grainRandom.nextFloat() * 2.0f - 1.0f) * scatter);
                        break;
                    }
                }

                auto& line = delay[(size_t) channel];
                const int write = delayWrite[(size_t) channel];
                float wet = 0.0f;

                for (auto& grain : slots)
                {
                    if (! grain.on)
                        continue;

                    // Forward, the distance behind the write point holds still; backwards it grows
                    // twice as fast, so the grain runs back through what it started on.
                    const float distance = grain.reverse ? grain.offset + 2.0f * (float) grain.pos : grain.offset;
                    const float along = (float) grain.pos / (float) grain.length;
                    const float window = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * along);
                    wet += window * readLine (line, write, juce::jlimit (1.0f, limit, distance));

                    if (++grain.pos >= grain.length)
                        grain.on = false;
                }

                // Four Hann windows overlapping sum to about two.
                wet *= 0.5f;
                float* data = buffer.getWritePointer (channel, start);
                const float input = data[index];
                delayTone[channel] += tone * (wet - delayTone[channel]);
                line[(size_t) write] = input + delayTone[channel] * feedback;
                data[index] = input * dry + wet * mix;
                delayWrite[(size_t) channel] = write + 1 >= delaySamples ? 0 : write + 1;
            }
        }
    }

    void processChorus (juce::AudioBuffer<float>& buffer, int start, int num, const FxSettings& settings, double bpm)
    {
        if (chorusSamples < 4 || rate < 1000.0)
            return;

        const int type = juce::jlimit (0, 2, settings.type);
        const float mix = juce::jlimit (0.0f, 1.0f, settings.mix);
        // Synced, one sweep lasts a note value at the tempo.
        const float rateHz = settings.delay.rateSync
                                 ? (float) (1.0 / juce::jmax (0.01, delayDivisionSeconds (settings.a, bpm)))
                                 : (type == 1 ? 0.05f : 0.15f) + juce::jlimit (0.0f, 1.0f, settings.a) * (type == 2 ? 7.0f : 4.0f);
        const float depthAmount = juce::jlimit (0.0f, 1.0f, settings.b);
        // Flanger: a very short sweep with feedback. Vibrato: only the moving copy is heard.
        const float depth = (float) (rate * (type == 1 ? 0.0002 + (double) depthAmount * 0.004
                                                       : type == 2 ? 0.0003 + (double) depthAmount * 0.005
                                                                   : 0.0008 + (double) depthAmount * 0.012));
        const float base = (float) (rate * (type == 1 ? 0.001 : type == 2 ? 0.006 : 0.012));
        const float feedback = type == 1 ? 0.55f + depthAmount * 0.3f : 0.0f;
        const float dry = type == 2 ? 1.0f - mix : 1.0f - mix * 0.25f;
        const int channels = juce::jmin (2, buffer.getNumChannels());
        const float step = (float) ((double) rateHz / rate);

        for (int index = 0; index < num; ++index)
        {
            chorusPhase += step;

            if (chorusPhase >= 1.0f)
                chorusPhase -= 1.0f;

            for (int channel = 0; channel < channels; ++channel)
            {
                const float offset = channel == 0 ? 0.0f : 0.37f;
                const float lfo = 0.5f + 0.5f * std::sin ((chorusPhase + offset) * juce::MathConstants<float>::twoPi);
                auto& line = chorus[(size_t) channel];
                const int write = chorusWrite[(size_t) channel];
                const float wet = readLine (line, write, base + depth * lfo);
                float* data = buffer.getWritePointer (channel, start);
                const float input = data[index];
                flangeFeedback[channel] = wet * feedback;
                line[(size_t) write] = input + flangeFeedback[channel];
                data[index] = input * dry + wet * mix;
                int next = write + 1;

                if (next >= chorusSamples)
                    next = 0;

                chorusWrite[(size_t) channel] = next;
            }
        }
    }

    double rate = 48000.0;
    bool prepared = false;
    FxSettings applied;
    FdnReverb reverb;
    std::vector<float> delay[2];
    std::vector<float> chorus[2];
    int delayWrite[2] = {};
    int chorusWrite[2] = {};
    int delaySamples = 0;
    int chorusSamples = 0;
    float chorusPhase = 0.0f;
    float delayTone[2] {};
    float flangeFeedback[2] {};
    double tapePhase = 0.0;

    struct Grain
    {
        bool on = false;
        bool reverse = false;
        int pos = 0;
        int length = 1;
        float offset = 1.0f;
    };

    Grain grains[2][8];
    int grainClock[2] {};
    juce::Random grainRandom;
    HarmonyEngine harmony;
    bool harmonyWasOn = false;
};

inline void applyFxBuffer (juce::AudioBuffer<float>& audio, double sampleRate, const FxSettings& settings, double bpm = 120.0)
{
    if (! settings.active() || audio.getNumSamples() <= 0)
        return;

    FxEngine engine;
    engine.prepare (sampleRate);
    const int total = audio.getNumSamples();

    for (int done = 0; done < total;)
    {
        const int block = juce::jmin (4096, total - done);
        engine.process (audio, done, block, settings, bpm);
        done += block;
    }
}
