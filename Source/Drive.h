#pragma once

#include <JuceHeader.h>
#include "Color.h"
#include <cmath>

// Saturator for one clip. Drive adds harmonics in the chosen wave, then
// the filter shapes them. The stored sample stays dry.

// The saturation shapes and the filters after them, in menu order. Saved by number,
// so new ones only ever go on the end.
inline constexpr int driveWaveCount = 11;
inline constexpr int driveFilterCount = 8;
inline const char* const driveWaveNames[driveWaveCount] = { "Soft", "Sine", "Tri", "Saw", "Square",
                                                             "Tube", "Fuzz", "Diode", "Rectify", "Crush", "Tape" };
inline const char* const driveFilterNames[driveFilterCount] = { "Low", "High", "Band", "Notch",
                                                                 "Reso Low", "Reso High", "Phone", "Formant" };

struct DriveSettings
{
    bool on = false;
    float drive = 0.35f;
    float filter = 0.75f;
    float mix = 0.8f;
    int mode = 0;
    int wave = 0;
    // The Color device's other parts, which run after Drive on the same target.
    ColorSettings color;

    bool driving() const { return on && (drive > 0.001f) && mix > 0.001f; }
    bool active() const { return driving() || color.active(); }
};

class DriveEngine
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        color.prepare (rate);
        prepared = true;
    }

    void reset()
    {
        for (int channel = 0; channel < 2; ++channel)
        {
            low[channel] = band[channel] = 0.0f;
            dcIn[channel] = dcOut[channel] = 0.0f;

            for (auto& state : svfState[channel])
                state = {};
        }

        color.reset();
    }

    // Drive, then the Color parts that are on.
    void process (juce::AudioBuffer<float>& buffer, int start, int num, const DriveSettings& settings)
    {
        if (! prepared || num <= 0 || buffer.getNumChannels() <= 0)
            return;

        if (settings.driving())
            processDrive (buffer, start, num, settings);

        color.process (buffer, start, num, settings.color);
    }

private:
    void processDrive (juce::AudioBuffer<float>& buffer, int start, int num, const DriveSettings& settings)
    {
        juce::ScopedNoDenormals noDenormals;
        const float amount = juce::jlimit (0.0f, 1.0f, settings.drive);
        const float tone = juce::jlimit (0.0f, 1.0f, settings.filter);
        const float wetMix = juce::jlimit (0.0f, 1.0f, settings.mix);
        const int mode = juce::jlimit (0, driveFilterCount - 1, settings.mode);
        const int wave = juce::jlimit (0, driveWaveCount - 1, settings.wave);
        const float pre = 1.0f + amount * 18.0f;
        const double cutoff = 180.0 * std::pow (18000.0 / 180.0, (double) tone);
        const float pole = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * cutoff / rate));
        const int channels = juce::jmin (2, buffer.getNumChannels());
        // Takes out the DC that the lopsided shapes (Tube, Fuzz, Diode, Rectify) leave.
        const float dcPole = (float) (1.0 - 2.0 * juce::MathConstants<double>::pi * 12.0 / rate);

        // The resonant filters: one or two state-variable bands, tuned once per block.
        Svf first, second;

        if (mode == 4 || mode == 5)
            first.tune (rate, cutoff, 4.0);
        else if (mode == 6)
            first.tune (rate, 450.0 * std::pow (6.0, (double) tone), 1.4);   // a phone's narrow middle, moved by the knob
        else if (mode == 7)
        {
            // Formant: the knob morphs through the vowels u, o, a, e, i.
            static constexpr double f1[] = { 325.0, 450.0, 700.0, 530.0, 270.0 };
            static constexpr double f2[] = { 700.0, 800.0, 1220.0, 1840.0, 2290.0 };
            const double at = (double) tone * 4.0;
            const int from = juce::jlimit (0, 3, (int) at);
            const double t = at - (double) from;
            first.tune (rate, f1[from] + (f1[from + 1] - f1[from]) * t, 7.0);
            second.tune (rate, f2[from] + (f2[from + 1] - f2[from]) * t, 9.0);
        }

        for (int index = 0; index < num; ++index)
        {
            for (int channel = 0; channel < channels; ++channel)
            {
                float* data = buffer.getWritePointer (channel, start);
                const float dry = data[index];
                const float raw = shapeSample (dry, pre, wave);
                dcOut[channel] = raw - dcIn[channel] + dcPole * dcOut[channel];
                dcIn[channel] = raw;
                const float shaped = dcOut[channel];
                low[channel] += pole * (shaped - low[channel]);
                const float high = shaped - low[channel];
                band[channel] += pole * (high - band[channel]);
                float wet = low[channel];

                if (mode == 1)
                    wet = high;
                else if (mode == 2)
                    wet = band[channel];
                else if (mode == 3)
                    wet = shaped - band[channel];
                else if (mode == 4)
                    wet = 0.75f * first.tick (svfState[channel][0], shaped).low;
                else if (mode == 5)
                    wet = 0.75f * first.tick (svfState[channel][0], shaped).high;
                else if (mode == 6)
                    wet = 1.4f * first.tick (svfState[channel][0], shaped).band;
                else if (mode == 7)
                    wet = 2.6f * (first.tick (svfState[channel][0], shaped).band
                                  + 0.7f * second.tick (svfState[channel][1], shaped).band);

                data[index] = dry * (1.0f - wetMix) + wet * wetMix;
            }
        }
    }

public:
    // One sample through a saturation shape. Public so the wave menu can draw it.
    static float shapeSample (float sample, float pre, int wave)
    {
        const float driven = sample * pre;

        switch (wave)
        {
            case 5: // Tube: the top half squashes first, the bottom stays rounder.
                return driven >= 0.0f ? std::tanh (driven * 1.2f) / 1.2f : std::tanh (driven * 0.55f) / 0.8f;
            case 6: // Fuzz: very hard and lopsided.
            {
                const float hard = driven * 3.0f;
                return hard >= 0.0f ? juce::jmin (1.0f, 1.0f - std::exp (-hard))
                                    : juce::jmax (-0.75f, -(1.0f - std::exp (hard)));
            }
            case 7: // Diode: the bottom half mostly blocked.
                return driven >= 0.0f ? std::tanh (driven) : 0.25f * std::tanh (driven);
            case 8: // Rectify: folded up, an octave higher.
                return 1.6f * std::abs (std::tanh (driven * 0.8f)) - 0.6f;
            case 9: // Crush: fewer bits as Drive goes up.
            {
                const float amount = (pre - 1.0f) / 18.0f;
                const float levels = std::pow (2.0f, 9.0f - 7.5f * amount);
                return std::round (juce::jlimit (-1.0f, 1.0f, sample * (1.0f + amount * 2.0f)) * levels) / levels;
            }
            case 10: // Tape: a wide, soft knee.
                return driven / (1.0f + std::abs (driven) * 0.8f) * 1.2f;
            default:
                break;
        }

        if (wave == 1)
            return std::sin (driven);

        if (wave == 2)
        {
            float folded = std::fmod (driven + 1.0f, 4.0f);

            if (folded < 0.0f)
                folded += 4.0f;

            if (folded < 2.0f)
                return folded - 1.0f;

            return 3.0f - folded;
        }

        if (wave == 3)
        {
            float folded = std::fmod (driven + 1.0f, 2.0f);

            if (folded < 0.0f)
                folded += 2.0f;

            return folded - 1.0f;
        }

        if (wave == 4)
            return juce::jlimit (-1.0f, 1.0f, driven);

        return std::tanh (driven);
    }

private:
    struct SvfState
    {
        float ic1 = 0.0f, ic2 = 0.0f;
    };

    struct SvfOut
    {
        float low, band, high;
    };

    // A state-variable filter (trapezoidal). band is 0 dB at the centre.
    struct Svf
    {
        float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f;

        void tune (double rate, double hz, double q)
        {
            const double g = std::tan (juce::MathConstants<double>::pi * juce::jlimit (20.0, rate * 0.45, hz) / rate);
            k = (float) (1.0 / q);
            a1 = (float) (1.0 / (1.0 + g * (g + (double) k)));
            a2 = (float) g * a1;
            a3 = (float) g * a2;
        }

        SvfOut tick (SvfState& state, float x) const
        {
            const float v3 = x - state.ic2;
            const float v1 = a1 * state.ic1 + a2 * v3;
            const float v2 = state.ic2 + a2 * state.ic1 + a3 * v3;
            state.ic1 = 2.0f * v1 - state.ic1;
            state.ic2 = 2.0f * v2 - state.ic2;
            return { v2, v1 * k, x - k * v1 - v2 };
        }
    };

    double rate = 48000.0;
    float low[2] {};
    float band[2] {};
    float dcIn[2] {};
    float dcOut[2] {};
    SvfState svfState[2][2];
    ColorEngine color;
    bool prepared = false;
};

inline void applyDriveBuffer (juce::AudioBuffer<float>& audio, double sampleRate, const DriveSettings& settings)
{
    if (! settings.active() || audio.getNumSamples() <= 0)
        return;

    DriveEngine engine;
    engine.prepare (sampleRate);
    const int total = audio.getNumSamples();

    for (int done = 0; done < total;)
    {
        const int block = juce::jmin (4096, total - done);
        engine.process (audio, done, block, settings);
        done += block;
    }
}
