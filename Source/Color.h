#pragma once

#include <JuceHeader.h>
#include "ToneBiquad.h"
#include "Crush.h"
#include <array>
#include <cmath>
#include <vector>

// The Color device's parts besides Drive, each with its own On: Amp (a guitar amp's preamp,
// tone stack, and speaker), Tape (gentle saturation, the low bump of tape heads, and the top
// rolling off with age, with a little wow), Exciter (new harmonics made from the highs
// only, added back for air), and Crush (fewer bits and a lower rate, once in Glitch). They run
// in that order after Drive. The Chain's Color block uses one part at a time.
struct ColorSettings
{
    enum Part { amp, tape, exciter, crush, partCount };

    bool ampOn = false;
    float ampGain = 0.4f;     // 0 to 1
    float ampBass = 0.5f;     // 0 to 1, 0.5 flat
    float ampMid = 0.5f;
    float ampTreble = 0.5f;
    float ampLevelDb = 0.0f;  // -18 to 6
    // The speaker cabinet: 0 none, then a small 1x8, a 1x12 combo, a 2x12, and a 4x12 stack.
    int ampCabinet = 2;
    float ampMix = 1.0f;      // 0 dry to 1 all amp

    static constexpr int cabinetCount = 5;
    static const char* cabinetName (int cabinet)
    {
        static const char* const names[] = { "No cabinet", "Small 1x8", "Combo 1x12", "2x12", "4x12 stack" };
        return juce::isPositiveAndBelow (cabinet, cabinetCount) ? names[cabinet] : "";
    }

    bool tapeOn = false;
    float tapeDrive = 0.3f;   // 0 to 1
    float tapeWarmth = 0.5f;  // 0 to 1: the low bump
    float tapeAge = 0.2f;     // 0 to 1: darker and wobblier

    bool exciterOn = false;
    float exciterAmount = 0.3f;     // 0 to 1
    float exciterHz = 3500.0f;      // 1000 to 10000

    bool crushOn = false;
    float crushBits = 0.47f;        // 0 to 1: 1 bit to 16 (see glitchCrushBits)
    float crushRate = 0.35f;        // 0 to 1: each step held for 1 to 64 samples
    int crushStyle = 0;             // see glitchCrushStyles
    int crushFilter = 0;            // see glitchCrushFilters
    float crushTone = 0.7f;         // the filter's cutoff, 0 to 1 across 200 Hz to 20 kHz
    float crushMix = 1.0f;

    bool active() const { return ampOn || tapeOn || exciterOn || crushOn; }

    bool on (int part) const { return part == amp ? ampOn : part == tape ? tapeOn : part == exciter ? exciterOn : crushOn; }

    static const char* name (int part)
    {
        static const char* const names[] = { "Amp", "Tape", "Exciter", "Crush" };
        return juce::isPositiveAndBelow (part, (int) partCount) ? names[part] : "";
    }

    juce::String pack() const
    {
        return juce::StringArray { ampOn ? "1" : "0", juce::String (ampGain), juce::String (ampBass), juce::String (ampMid),
                                   juce::String (ampTreble), juce::String (ampLevelDb), juce::String (ampCabinet),
                                   tapeOn ? "1" : "0", juce::String (tapeDrive), juce::String (tapeWarmth), juce::String (tapeAge),
                                   exciterOn ? "1" : "0", juce::String (exciterAmount), juce::String (exciterHz), juce::String (ampMix),
                                   crushOn ? "1" : "0", juce::String (crushBits), juce::String (crushRate), juce::String (crushStyle),
                                   juce::String (crushFilter), juce::String (crushTone), juce::String (crushMix) }
            .joinIntoString (",");
    }

    static ColorSettings unpack (const juce::String& text)
    {
        ColorSettings s;
        const auto p = juce::StringArray::fromTokens (text, ",", {});

        // 14 fields before the cabinet sizes and the amp's Dry/Wet, 15 after, 22 with Crush.
        if (p.size() != 14 && p.size() != 15 && p.size() != 22)
            return s;

        const auto unit = [&] (int i) { return juce::jlimit (0.0f, 1.0f, p[i].getFloatValue()); };
        s.ampOn = p[0] == "1";
        s.ampGain = unit (1);
        s.ampBass = unit (2);
        s.ampMid = unit (3);
        s.ampTreble = unit (4);
        s.ampLevelDb = juce::jlimit (-18.0f, 6.0f, p[5].getFloatValue());
        // Before sizes, 1 was the one cabinet there was: the combo.
        s.ampCabinet = p.size() == 14 ? (p[6] == "1" ? 2 : 0) : juce::jlimit (0, cabinetCount - 1, p[6].getIntValue());
        s.tapeOn = p[7] == "1";
        s.tapeDrive = unit (8);
        s.tapeWarmth = unit (9);
        s.tapeAge = unit (10);
        s.exciterOn = p[11] == "1";
        s.exciterAmount = unit (12);
        s.exciterHz = juce::jlimit (1000.0f, 10000.0f, p[13].getFloatValue());
        s.ampMix = p.size() >= 15 ? unit (14) : 1.0f;

        if (p.size() >= 22)
        {
            s.crushOn = p[15] == "1";
            s.crushBits = unit (16);
            s.crushRate = unit (17);
            s.crushStyle = juce::jlimit (0, glitchCrushStyleCount - 1, p[18].getIntValue());
            s.crushFilter = juce::jlimit (0, glitchCrushFilterCount - 1, p[19].getIntValue());
            s.crushTone = unit (20);
            s.crushMix = unit (21);
        }

        return s;
    }

    bool operator== (const ColorSettings& other) const { return pack() == other.pack(); }
    bool operator!= (const ColorSettings& other) const { return ! (*this == other); }
};

class ColorEngine
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        // Wow and flutter swing the tape up to about 2 ms.
        wowLength = juce::jmax (16, (int) std::ceil (rate * 0.004));

        for (auto& line : wowLine)
            line.assign ((size_t) wowLength, 0.0f);

        prepared = true;
        reset();
    }

    void reset()
    {
        for (auto* f : { &ampLowCut, &ampBass, &ampMid, &ampTreble, &cabLow, &cabHigh, &cabPeak, &cabThump, &tapeBump, &exciterBand, &exciterClean })
            f->reset();

        tapeTop = {};
        tapeTop2 = {};
        exciterEnv = {};
        crusher.reset();

        for (auto& line : wowLine)
            std::fill (line.begin(), line.end(), 0.0f);

        wowAt = 0;
        wowPhase = 0.0;
        flutterPhase = 0.0;
    }

    void process (juce::AudioBuffer<float>& buffer, int start, int num, const ColorSettings& s)
    {
        if (! prepared || num <= 0 || ! s.active())
            return;

        juce::ScopedNoDenormals noDenormals;
        const int channels = juce::jmin (2, buffer.getNumChannels());

        if (s.ampOn)
            runAmp (buffer, start, num, channels, s);

        if (s.tapeOn)
            runTape (buffer, start, num, channels, s);

        if (s.exciterOn)
            runExciter (buffer, start, num, channels, s);

        if (s.crushOn)
            crusher.process (buffer, start, num, s.crushBits, s.crushRate, s.crushStyle, s.crushFilter, s.crushTone, s.crushMix, rate);
    }

private:
    float pole (double hz) const { return (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * hz / rate)); }

    void runAmp (juce::AudioBuffer<float>& buffer, int start, int num, int channels, const ColorSettings& s)
    {
        // The preamp: the lows trimmed first so they do not mud up the drive, then pushed hard
        // into a lopsided curve, as valves are.
        ampLowCut.take (ToneBiquad::highPass (rate, 90.0));
        ampBass.take (ToneBiquad::shelf (rate, 120.0, (s.ampBass - 0.5f) * 24.0f, false));
        ampMid.take (ToneBiquad::bell (rate, 700.0, 0.8, (s.ampMid - 0.5f) * 24.0f));
        ampTreble.take (ToneBiquad::shelf (rate, 3200.0, (s.ampTreble - 0.5f) * 24.0f, true));
        // Each cabinet: where its speakers stop at the bottom and top, the honk in the middle,
        // and the thump a bigger box adds.
        struct Cabinet { double low, high, peakHz, peakDb, thumpHz, thumpDb; };
        static constexpr Cabinet cabinets[] = { { 0, 0, 0, 0, 0, 0 },
                                                { 150.0, 3800.0, 2200.0, 5.0, 200.0, 0.0 },
                                                { 90.0, 4800.0, 1800.0, 4.0, 140.0, 1.0 },
                                                { 80.0, 5200.0, 1600.0, 3.0, 120.0, 2.5 },
                                                { 70.0, 5500.0, 1400.0, 3.0, 100.0, 4.0 } };
        const int cabinet = juce::jlimit (0, ColorSettings::cabinetCount - 1, s.ampCabinet);
        const auto& box = cabinets[cabinet];

        if (cabinet > 0)
        {
            cabLow.take (ToneBiquad::highPass (rate, box.low));
            cabHigh.take (ToneBiquad::lowPass (rate, box.high));
            cabPeak.take (ToneBiquad::bell (rate, box.peakHz, 1.0, box.peakDb));
            cabThump.take (ToneBiquad::bell (rate, box.thumpHz, 0.9, box.thumpDb));
        }

        const float wet = juce::jlimit (0.0f, 1.0f, s.ampMix);
        const float pre = 1.0f + s.ampGain * 30.0f;
        // Louder drive stays at about the same level; Level sets it after.
        const float out = juce::Decibels::decibelsToGain (s.ampLevelDb) / (1.0f + s.ampGain * 1.5f);

        for (int channel = 0; channel < channels; ++channel)
        {
            auto* x = buffer.getWritePointer (channel, start);

            for (int i = 0; i < num; ++i)
            {
                const float dry = x[i];
                float v = ampLowCut.run (channel, dry) * pre;
                v = v >= 0.0f ? std::tanh (v) : std::tanh (v * 0.7f) / 0.7f * 0.9f;
                v = ampTreble.run (channel, ampMid.run (channel, ampBass.run (channel, v)));

                if (cabinet > 0)
                    v = cabThump.run (channel, cabPeak.run (channel, cabHigh.run (channel, cabLow.run (channel, v))));

                x[i] = dry * (1.0f - wet) + v * out * wet;
            }
        }
    }

    void runTape (juce::AudioBuffer<float>& buffer, int start, int num, int channels, const ColorSettings& s)
    {
        tapeBump.take (ToneBiquad::bell (rate, 80.0, 0.9, s.tapeWarmth * 4.0));
        const float k = 1.0f + s.tapeDrive * 4.0f;
        // Age: the top rolls off from 20 kHz toward 7 kHz, and the speed wavers.
        const float topPole = pole (20000.0 - s.tapeAge * 13000.0);
        const double wowDepth = s.tapeAge * 0.0015 * rate;
        const double flutterDepth = s.tapeAge * 0.00012 * rate;
        const double wowStep = 2.0 * juce::MathConstants<double>::pi * 0.5 / rate;
        const double flutterStep = 2.0 * juce::MathConstants<double>::pi * 7.0 / rate;
        const bool wobble = wowDepth > 0.05;

        for (int i = 0; i < num; ++i)
        {
            const double offset = wobble ? 1.0 + wowDepth * (0.5 + 0.5 * std::sin (wowPhase)) + flutterDepth * (0.5 + 0.5 * std::sin (flutterPhase)) : 0.0;
            wowPhase += wowStep;
            flutterPhase += flutterStep;

            if (wowPhase > juce::MathConstants<double>::twoPi)
                wowPhase -= juce::MathConstants<double>::twoPi;

            if (flutterPhase > juce::MathConstants<double>::twoPi)
                flutterPhase -= juce::MathConstants<double>::twoPi;

            for (int channel = 0; channel < channels; ++channel)
            {
                auto* x = buffer.getWritePointer (channel, start);
                float v = tapeBump.run (channel, x[i]);
                v = std::tanh (k * v) / k * (1.0f + 0.25f * s.tapeDrive);
                auto& top = tapeTop[(size_t) channel];
                auto& top2 = tapeTop2[(size_t) channel];
                top += topPole * (v - top);
                top2 += topPole * (top - top2);
                v = top2;

                if (wobble)
                {
                    auto& line = wowLine[(size_t) channel];
                    line[(size_t) wowAt] = v;
                    const double readAt = (double) wowAt - juce::jmin (offset, (double) wowLength - 2.0);
                    const double wrapped = readAt < 0.0 ? readAt + wowLength : readAt;
                    const int a = (int) wrapped;
                    const int b = (a + 1) % wowLength;
                    const float t = (float) (wrapped - a);
                    v = line[(size_t) a] + (line[(size_t) b] - line[(size_t) a]) * t;
                }

                x[i] = v;
            }

            if (wobble)
                wowAt = (wowAt + 1) % wowLength;
        }
    }

    void runExciter (juce::AudioBuffer<float>& buffer, int start, int num, int channels, const ColorSettings& s)
    {
        // Only the highs over the frequency are used. They are shaped as if at full level, whatever
        // their real level (a quiet top used to pass the shaper untouched, so the knobs did nothing),
        // and only the new harmonics are kept: each is the highs' own level again. Those are cleaned
        // of anything under the frequency and added back with a little of the highs themselves.
        exciterBand.take (ToneBiquad::highPass (rate, s.exciterHz));
        exciterClean.take (ToneBiquad::highPass (rate, s.exciterHz));
        const float amount = juce::jlimit (0.0f, 1.0f, s.exciterAmount);
        const float rise = 1.0f - std::exp (-1.0f / (float) (rate * 0.001));
        const float fall = 1.0f - std::exp (-1.0f / (float) (rate * 0.06));

        for (int channel = 0; channel < channels; ++channel)
        {
            auto* x = buffer.getWritePointer (channel, start);
            float& env = exciterEnv[(size_t) channel];

            for (int i = 0; i < num; ++i)
            {
                const float highs = exciterBand.run (channel, x[i]);
                const float level = std::abs (highs);
                env += (level > env ? rise : fall) * (level - env);
                const float n = juce::jlimit (-1.5f, 1.5f, highs / juce::jmax (env, 1.0e-5f));
                // Even (n squared) and odd (n cubed, less the fundamental it carries) harmonics.
                const float made = 0.6f * (n * n - 0.5f) + 0.4f * (n * n * n - 0.75f * n);
                x[i] += amount * (1.6f * exciterClean.run (channel, made * env) + 0.35f * highs);
            }
        }
    }

    double rate = 48000.0;
    bool prepared = false;
    ToneBiquad ampLowCut, ampBass, ampMid, ampTreble, cabLow, cabHigh, cabPeak, cabThump, tapeBump, exciterBand, exciterClean;
    std::array<float, 2> tapeTop {}, tapeTop2 {}, exciterEnv {};
    CrushEngine crusher;
    std::array<std::vector<float>, 2> wowLine;
    int wowLength = 192;
    int wowAt = 0;
    double wowPhase = 0.0, flutterPhase = 0.0;
};

// A whole buffer through the parts that are on, for export.
inline void applyColorBuffer (juce::AudioBuffer<float>& audio, double sampleRate, const ColorSettings& settings)
{
    if (! settings.active() || audio.getNumSamples() <= 0)
        return;

    ColorEngine engine;
    engine.prepare (sampleRate);
    const int total = audio.getNumSamples();

    for (int start = 0; start < total; start += 4096)
        engine.process (audio, start, juce::jmin (4096, total - start), settings);
}
