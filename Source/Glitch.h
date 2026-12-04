#pragma once

#include <JuceHeader.h>
#include "Crush.h"
#include <algorithm>
#include <vector>
#include <cmath>

// Playback and export glitch for one clip. The stored sample stays dry.
struct GlitchSettings
{
    int kind = 0;
    float a = 0.2f;
    float b = 0.7f;
    // Gate only: the attack. For the Gate, a is the threshold and b the release.
    float c = 0.3f;
    bool on = false;
    // Crush only. For Crush, a is the bits and b the rate.
    int style = 0;        // see glitchCrushStyles
    int filter = 0;       // see glitchCrushFilters
    float tone = 0.7f;    // the filter's cutoff, 0 to 1 across 200 Hz to 20 kHz
    float mix = 1.0f;
    // Stutter's pattern: 16 steps, four bits each (see glitchStepNames). All zero is the
    // plain stutter, which repeats the slice before over and over.
    juce::int64 steps = 0;

    bool active() const { return on && kind >= 1 && kind <= 4; }
};

inline const char* glitchSizeLabels[] = { "1/32", "1/16", "1/8", "1/4", "1/2", "1/1" };

// Stutter's step kinds, as drawn in its grid from the top. 0 is an empty step: the sound passes.
inline constexpr int glitchStepCount = 16;
inline constexpr int glitchStepKinds = 6;
inline const char* const glitchStepNames[glitchStepKinds + 1] = { "", "Hold", "x2", "x4", "x8", "Rev", "Mute" };

inline int glitchStep (juce::int64 steps, int index)
{
    return (int) ((steps >> (4 * juce::jlimit (0, glitchStepCount - 1, index))) & 0xf);
}

inline juce::int64 glitchWithStep (juce::int64 steps, int index, int kind)
{
    const int shift = 4 * juce::jlimit (0, glitchStepCount - 1, index);
    steps &= ~((juce::int64) 0xf << shift);
    return steps | ((juce::int64) juce::jlimit (0, glitchStepKinds, kind) << shift);
}

inline constexpr int glitchSizeCount = 6;

inline int glitchSizeIndex (float stored)
{
    if (glitchSizeCount <= 1)
        return 0;

    const float unit = juce::jlimit (0.0f, 1.0f, stored) * (float) (glitchSizeCount - 1);
    return juce::jlimit (0, glitchSizeCount - 1, juce::roundToInt (unit));
}

inline float glitchSizeStored (int index)
{
    if (glitchSizeCount <= 1)
        return 0.0f;

    return (float) juce::jlimit (0, glitchSizeCount - 1, index) / (float) (glitchSizeCount - 1);
}

// The Gate's knobs, stored 0 to 1.
inline float gateThresholdDb (float stored) { return -80.0f + 80.0f * juce::jlimit (0.0f, 1.0f, stored); }
inline float gateThresholdStored (float db) { return juce::jlimit (0.0f, 1.0f, (db + 80.0f) / 80.0f); }
// Attack runs from 0.1 ms to 100 ms and release from 5 ms to 2 s, on a log scale.
inline float gateAttackMs (float stored) { return 0.1f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, stored)); }
inline float gateReleaseMs (float stored) { return 5.0f * std::pow (400.0f, juce::jlimit (0.0f, 1.0f, stored)); }

inline juce::String gateMsText (float ms)
{
    if (ms >= 1000.0f)
        return juce::String (ms / 1000.0f, 2) + " s";

    return juce::String (ms, ms < 10.0f ? 1 : 0) + " ms";
}

inline double glitchSliceSeconds (float stored, double bpm)
{
    static const double quarters[] = { 0.125, 0.25, 0.5, 1.0, 2.0, 4.0 };
    const double tempo = juce::jlimit (20.0, 300.0, bpm > 0.0 ? bpm : 120.0);
    return juce::jlimit (0.01, 2.0, quarters[glitchSizeIndex (stored)] * 60.0 / tempo);
}

class GlitchEngine
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        const int cap = (int) std::ceil (rate * 2.0) + 8;

        for (int channel = 0; channel < 2; ++channel)
        {
            live[(size_t) channel].assign ((size_t) cap, 0.0f);
            frozen[(size_t) channel].assign ((size_t) cap, 0.0f);
        }

        reset();
        prepared = true;
    }

    void reset()
    {
        phase = 0;
        stepAt = 0;
        length = 0;
        gateLevel = 0.0f;
        gateGain = 0.0f;
        gateHold = 0;
        haveFreeze = false;
        crusher.reset();

        for (int channel = 0; channel < 2; ++channel)
        {
            std::fill (live[(size_t) channel].begin(), live[(size_t) channel].end(), 0.0f);
            std::fill (frozen[(size_t) channel].begin(), frozen[(size_t) channel].end(), 0.0f);
        }
    }

    void process (juce::AudioBuffer<float>& buffer, int start, int num, const GlitchSettings& settings, double bpm = 120.0)
    {
        if (! settings.active() || num <= 0 || buffer.getNumChannels() <= 0)
        {
            clearGateMeters();
            return;
        }

        if (! prepared)
            prepare (48000.0);

        if (settings.kind != appliedKind)
        {
            reset();
            appliedKind = settings.kind;
        }

        if (settings.kind == 2)
        {
            clearGateMeters();

            // A clip plays reversed on its own. An instrument or the looper is
            // live, so it is reversed one slice at a time, a beat-synced backspin.
            if (liveReverse)
                slice (buffer, start, num, settings, bpm, true);

            return;
        }

        // Crush is Color's now; a clip saved with it in Glitch still plays it.
        if (settings.kind == 3)
            crusher.process (buffer, start, num, settings.a, settings.b, settings.style, settings.filter, settings.tone, settings.mix, rate);
        else if (settings.kind == 4)
            gate (buffer, start, num, settings);
        else
        {
            if (settings.steps != 0)
                pattern (buffer, start, num, settings, bpm);
            else
                slice (buffer, start, num, settings, bpm, false);
        }

        if (settings.kind != 4)
            clearGateMeters();
    }

    // Instruments have no whole sound to play backwards, so Reverse plays each slice backwards.
    void setLiveReverse (bool on) { liveReverse = on; }

    float inputPeak() const { return heardInput.load(); }
    float closedAmount() const { return heardClosed.load(); }

private:
    int sliceLength (float stored, double bpm) const
    {
        const int cap = (int) live[0].size() - 2;
        const int samples = (int) std::llround (glitchSliceSeconds (stored, bpm) * rate);
        return juce::jlimit (32, juce::jmax (32, cap), samples);
    }

    void freeze (int len)
    {
        for (int channel = 0; channel < 2; ++channel)
            for (int index = 0; index < len; ++index)
                frozen[(size_t) channel][(size_t) index] = live[(size_t) channel][(size_t) index];

        haveFreeze = true;
    }

    // Stutter with a pattern. Each step is one Size long. Hold repeats the step before; x2, x4,
    // and x8 play the start of this step and then repeat it that many times; Rev plays the step
    // before backwards; Mute is silent; an empty step lets the sound through. At the ends of
    // every step and repeat it crossfades with the live sound over a few milliseconds, so the
    // cuts do not click.
    void pattern (juce::AudioBuffer<float>& buffer, int start, int num, const GlitchSettings& settings, double bpm)
    {
        const int channels = juce::jmin (2, buffer.getNumChannels());
        const int len = sliceLength (settings.a, bpm);
        const float mix = juce::jlimit (0.0f, 1.0f, settings.b);
        const int edgeMax = juce::jmax (1, (int) std::lround (rate * 0.003));

        if (length != len)
        {
            length = len;
            phase = 0;
            haveFreeze = false;
        }

        for (int index = 0; index < num; ++index)
        {
            if (phase >= length)
            {
                freeze (length);
                phase = 0;
                stepAt = (stepAt + 1) % glitchStepCount;
            }

            const int kind = glitchStep (settings.steps, stepAt);
            const int repeats = kind == 2 ? 2 : kind == 3 ? 4 : kind == 4 ? 8 : 1;
            const int chunk = juce::jmax (1, length / repeats);
            const int within = phase % chunk;
            const int edge = juce::jlimit (1, edgeMax, chunk / 4);
            float shape = 1.0f;

            if (kind == 0)
                shape = 0.0f;
            else
            {
                // How much of the stutter is heard: none at the very ends, all in between.
                const int span = kind >= 2 && kind <= 4 ? chunk : length;
                const int at = kind >= 2 && kind <= 4 ? within : phase;

                if (at < edge)
                    shape = (float) at / (float) edge;
                else if (at > span - edge)
                    shape = (float) juce::jmax (0, span - at) / (float) edge;
            }

            for (int channel = 0; channel < channels; ++channel)
            {
                const float dry = buffer.getSample (channel, start + index);
                live[(size_t) channel][(size_t) phase] = dry;
                float wet = dry;

                if (kind == 1)
                    wet = haveFreeze ? frozen[(size_t) channel][(size_t) phase] : dry;
                else if (kind >= 2 && kind <= 4)
                    wet = phase < chunk ? dry : live[(size_t) channel][(size_t) within];
                else if (kind == 5)
                    wet = haveFreeze ? frozen[(size_t) channel][(size_t) (length - 1 - phase)] : dry;
                else if (kind == 6)
                    wet = 0.0f;

                buffer.setSample (channel, start + index, dry + (wet - dry) * mix * shape);
            }

            ++phase;
        }
    }

    void slice (juce::AudioBuffer<float>& buffer, int start, int num, const GlitchSettings& settings, double bpm, bool backwards)
    {
        const int channels = juce::jmin (2, buffer.getNumChannels());
        const int len = sliceLength (settings.a, bpm);
        const float mix = juce::jlimit (0.0f, 1.0f, settings.b);
        const int fade = juce::jlimit (1, juce::jmax (1, (int) std::lround (rate * 0.004)), len / 8);

        if (length != len)
        {
            length = len;
            phase = 0;
            haveFreeze = false;
        }

        for (int index = 0; index < num; ++index)
        {
            if (phase >= length)
            {
                freeze (length);
                phase = 0;
            }

            float edge = 1.0f;

            if (phase < fade)
                edge = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) phase / (float) fade);
            else if (phase > length - fade)
                edge = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (length - phase) / (float) fade);

            const int frozenIndex = backwards ? length - 1 - phase : phase;

            for (int channel = 0; channel < channels; ++channel)
            {
                const float dry = buffer.getSample (channel, start + index);
                const float wet = haveFreeze ? frozen[(size_t) channel][(size_t) frozenIndex] * edge : dry;
                live[(size_t) channel][(size_t) phase] = dry;
                buffer.setSample (channel, start + index, dry + (wet - dry) * mix);
            }

            ++phase;
        }
    }

    // A noise gate. The louder channel is followed; above the threshold the gate opens
    // over the attack time, and once the sound falls 4 dB under it the gate holds for
    // 10 ms, then closes over the release time.
    void gate (juce::AudioBuffer<float>& buffer, int start, int num, const GlitchSettings& settings)
    {
        const int channels = juce::jmin (2, buffer.getNumChannels());
        const float open = juce::Decibels::decibelsToGain (gateThresholdDb (settings.a));
        const float close = open * juce::Decibels::decibelsToGain (-4.0f);
        const float attackStep = (float) (1.0 - std::exp (-1.0 / (gateAttackMs (settings.c) * 0.001 * rate)));
        const float releaseStep = (float) (1.0 - std::exp (-1.0 / (gateReleaseMs (settings.b) * 0.001 * rate)));
        const float followStep = (float) (1.0 - std::exp (-1.0 / (0.002 * rate)));
        const int holdFor = (int) std::lround (rate * 0.010);
        float loudest = 0.0f;
        float heardSum = 0.0f;
        float cutSum = 0.0f;

        for (int index = 0; index < num; ++index)
        {
            float amp = 0.0f;

            for (int channel = 0; channel < channels; ++channel)
                amp = juce::jmax (amp, std::abs (buffer.getSample (channel, start + index)));

            // Peaks are caught at once; the level falls back over 2 ms.
            gateLevel = amp > gateLevel ? amp : gateLevel + (amp - gateLevel) * followStep;

            if (gateLevel >= open)
                gateHold = holdFor;
            else if (gateLevel < close && gateHold > 0)
                --gateHold;

            const bool opened = gateLevel >= open || gateHold > 0;
            gateGain += ((opened ? 1.0f : 0.0f) - gateGain) * (opened ? attackStep : releaseStep);

            for (int channel = 0; channel < channels; ++channel)
                buffer.setSample (channel, start + index, buffer.getSample (channel, start + index) * gateGain);

            loudest = juce::jmax (loudest, amp);
            heardSum += amp;
            cutSum += amp * (1.0f - gateGain);
        }

        // The share of the sound the gate cut. Silence has nothing to cut, so the
        // meter rests at zero instead of reading fully closed.
        heardInput.store (loudest);
        heardClosed.store (heardSum > 1.0e-6f ? cutSum / heardSum : 0.0f);
    }

    void clearGateMeters()
    {
        heardInput.store (0.0f);
        heardClosed.store (0.0f);
    }

    CrushEngine crusher;
    double rate = 48000.0;
    bool prepared = false;
    bool liveReverse = false;
    int appliedKind = 0;
    int stepAt = 0;
    int phase = 0;
    int length = 0;
    float gateLevel = 0.0f;
    float gateGain = 0.0f;
    int gateHold = 0;
    bool haveFreeze = false;
    std::vector<float> live[2];
    std::vector<float> frozen[2];
    std::atomic<float> heardInput { 0.0f };
    std::atomic<float> heardClosed { 0.0f };
};

inline void reverseMixBuffer (juce::AudioBuffer<float>& audio, float mix)
{
    mix = juce::jlimit (0.0f, 1.0f, mix);
    const int samples = audio.getNumSamples();

    if (mix <= 0.0001f || samples <= 1)
        return;

    juce::AudioBuffer<float> forward (audio);

    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        auto* out = audio.getWritePointer (channel);
        const auto* in = forward.getReadPointer (channel);

        for (int index = 0; index < samples; ++index)
        {
            const float dry = in[index];
            const float wet = in[samples - 1 - index];
            out[index] = dry + (wet - dry) * mix;
        }
    }
}

inline void applyGlitchBuffer (juce::AudioBuffer<float>& audio, double sampleRate, const GlitchSettings& settings, double bpm = 120.0)
{
    if (! settings.active() || audio.getNumSamples() <= 0)
        return;

    if (settings.kind == 2)
    {
        reverseMixBuffer (audio, settings.b);
        return;
    }

    GlitchEngine engine;
    engine.prepare (sampleRate);
    const int total = audio.getNumSamples();

    for (int done = 0; done < total;)
    {
        const int block = juce::jmin (4096, total - done);
        engine.process (audio, done, block, settings, bpm);
        done += block;
    }
}
