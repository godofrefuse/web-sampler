#pragma once

#include <JuceHeader.h>
#include "ToneBiquad.h"
#include <cmath>

// Playback and export compressor for one clip. The stored sample stays dry.
struct CompSettings
{
    bool on = false;
    float thresholdDb = -18.0f;
    float ratio = 4.0f;
    float attackMs = 12.0f;
    float releaseMs = 140.0f;
    float makeupDb = 0.0f;

    // The de-esser, run before the compressor: only the band above deEssFreq is turned down,
    // when it is louder than deEssThresholdDb, and by no more than deEssRangeDb. Listen plays
    // only what it takes out, to find the "s"; it is for playback, never saved or exported.
    bool deEssOn = false;
    float deEssFreq = 6000.0f;
    float deEssThresholdDb = -30.0f;
    float deEssRangeDb = 6.0f;
    bool deEssListen = false;

    bool active() const { return on || deEssOn; }
};

class CompEngine
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        envelope = 0.0f;
        reduction = 0.0f;
        prepared = true;
    }

    void reset()
    {
        envelope = 0.0f;
        reduction = 0.0f;
        sibilance = 0.0f;
        cut = 0.0f;
        splitA.reset();
        splitB.reset();
    }

    // How far the de-esser turned the "s" band down in the last block, in dB.
    float deEssReduction() const { return lastCut; }

    float process (juce::AudioBuffer<float>& buffer, int start, int num, const CompSettings& settings)
    {
        if (! prepared || num <= 0 || buffer.getNumChannels() <= 0 || ! settings.active())
        {
            lastCut = 0.0f;
            return 0.0f;
        }

        if (settings.deEssOn)
            deEss (buffer, start, num, settings);
        else
            lastCut = 0.0f;

        if (! settings.on)
            return 0.0f;

        juce::ScopedNoDenormals noDenormals;
        const float threshold = juce::jlimit (-48.0f, 0.0f, settings.thresholdDb);
        const float ratio = juce::jlimit (1.0f, 20.0f, settings.ratio);
        const float attack = coeff (juce::jlimit (0.2f, 80.0f, settings.attackMs));
        const float release = coeff (juce::jlimit (10.0f, 500.0f, settings.releaseMs));
        const float makeup = std::pow (10.0f, juce::jlimit (0.0f, 24.0f, settings.makeupDb) / 20.0f);
        const float detectorRelease = coeff (8.0f);
        const int channels = juce::jmin (2, buffer.getNumChannels());
        float peakReduction = 0.0f;

        // Linked stereo. The detector follows the peak quickly, then the gain
        // reduction itself is smoothed in dB with the attack and release, which
        // pumps less and keeps transients cleaner than smoothing the level.
        for (int index = 0; index < num; ++index)
        {
            float peak = 0.0f;

            for (int channel = 0; channel < channels; ++channel)
                peak = juce::jmax (peak, std::abs (buffer.getSample (channel, start + index)));

            envelope = peak > envelope ? peak : peak + detectorRelease * (envelope - peak);
            const float levelDb = envelope > 1.0e-6f ? 20.0f * std::log10 (envelope) : -120.0f;
            const float wanted = reductionDb (levelDb, threshold, ratio);
            const float follow = wanted > reduction ? attack : release;
            reduction = wanted + follow * (reduction - wanted);
            peakReduction = juce::jmax (peakReduction, reduction);
            const float gain = std::pow (10.0f, -reduction / 20.0f) * makeup;

            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                buffer.getWritePointer (channel, start)[index] *= gain;
        }

        return peakReduction;
    }

private:
    // The signal is split where the "s" sound starts: the part under the split stays as it is,
    // the part over it is turned down while it is too loud. The two always add back to the
    // input, so with nothing to take out the sound is untouched.
    void deEss (juce::AudioBuffer<float>& buffer, int start, int num, const CompSettings& settings)
    {
        juce::ScopedNoDenormals noDenormals;
        const double freq = juce::jlimit (2000.0, juce::jmin (16000.0, rate * 0.45), (double) settings.deEssFreq);

        if (std::abs (freq - splitFreq) > 0.5)
        {
            splitA.take (ToneBiquad::lowPass (rate, freq));
            splitB.take (ToneBiquad::lowPass (rate, freq));
            splitFreq = freq;
        }

        const float threshold = juce::jlimit (-60.0f, 0.0f, settings.deEssThresholdDb);
        const float range = juce::jlimit (0.0f, 24.0f, settings.deEssRangeDb);
        const float attack = coeff (0.5f);
        const float release = coeff (60.0f);
        const float detectorRelease = coeff (10.0f);
        const int channels = juce::jmin (2, buffer.getNumChannels());
        float peakCut = 0.0f;

        for (int index = 0; index < num; ++index)
        {
            float high[2] {};
            float level = 0.0f;

            for (int channel = 0; channel < channels; ++channel)
            {
                const float in = buffer.getSample (channel, start + index);
                high[channel] = in - splitB.run (channel, splitA.run (channel, in));
                level = juce::jmax (level, std::abs (high[channel]));
            }

            sibilance = level > sibilance ? level : level + detectorRelease * (sibilance - level);
            const float levelDb = sibilance > 1.0e-6f ? 20.0f * std::log10 (sibilance) : -120.0f;
            const float wanted = juce::jlimit (0.0f, range, (levelDb - threshold) * 0.8f);
            cut = wanted + (wanted > cut ? attack : release) * (cut - wanted);
            peakCut = juce::jmax (peakCut, cut);
            const float taken = 1.0f - std::pow (10.0f, -cut / 20.0f);

            for (int channel = 0; channel < channels; ++channel)
            {
                const float removed = high[channel] * taken;
                auto* out = buffer.getWritePointer (channel, start);
                out[index] = settings.deEssListen ? removed : out[index] - removed;
            }
        }

        lastCut = peakCut;
    }

    static float reductionDb (float levelDb, float threshold, float ratio)
    {
        constexpr float knee = 6.0f;
        const float slope = 1.0f - 1.0f / juce::jmax (1.0f, ratio);
        const float over = levelDb - threshold;

        if (over <= -knee * 0.5f || slope <= 0.0f)
            return 0.0f;

        if (over >= knee * 0.5f)
            return over * slope;

        const float x = over + knee * 0.5f;
        return (x * x) / (2.0f * knee) * slope;
    }

    float coeff (float ms) const
    {
        const float seconds = juce::jmax (0.0001f, ms) * 0.001f;
        return std::exp (-1.0f / (float) (rate * (double) seconds));
    }

    double rate = 48000.0;
    float envelope = 0.0f;
    float reduction = 0.0f;
    bool prepared = false;
    ToneBiquad splitA, splitB;
    double splitFreq = 0.0;
    float sibilance = 0.0f;
    float cut = 0.0f;
    float lastCut = 0.0f;
};

inline void applyCompBuffer (juce::AudioBuffer<float>& audio, double sampleRate, const CompSettings& settings)
{
    if (! settings.active() || audio.getNumSamples() <= 0)
        return;

    CompEngine engine;
    engine.prepare (sampleRate);
    const int total = audio.getNumSamples();

    for (int done = 0; done < total;)
    {
        const int block = juce::jmin (4096, total - done);
        engine.process (audio, done, block, settings);
        done += block;
    }
}
