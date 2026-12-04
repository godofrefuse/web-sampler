#pragma once

#include "Comp.h"
#include <vector>

// Fast limiter for one clip. A high ratio and a short attack hold the peak,
// then the ceiling stops anything above that level. The stored sample stays dry.

struct LimitSettings
{
    bool on = false;
    float thresholdDb = -3.0f;
    float releaseMs = 80.0f;
    float ceilingDb = -0.3f;
    // Pushes the sound into the limiter, so it gets louder while the peaks stay put.
    float gainDb = 0.0f;

    bool active() const { return on; }
};

// A look-ahead peak limiter. Gain drives the input. The limiter sees each peak
// 1.5 ms before it plays and turns down smoothly ahead of it, so the peaks hold
// at the threshold (or the ceiling, if that is lower) without the crunch of a
// clipper. A last safety stage keeps anything from passing the ceiling.
class LimitEngine
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        ahead = juce::jlimit (8, 512, (int) std::lround (rate * 0.0015));

        for (auto& line : delay)
            line.assign ((size_t) ahead + 1, 0.0f);

        peaks.assign ((size_t) ahead + 1, 0.0f);
        reset();
        prepared = true;
    }

    void reset()
    {
        for (auto& line : delay)
            std::fill (line.begin(), line.end(), 0.0f);

        std::fill (peaks.begin(), peaks.end(), 0.0f);
        write = 0;
        envelope = 1.0f;
        gainNow = -1.0f;
    }

    float process (juce::AudioBuffer<float>& buffer, int start, int num, const LimitSettings& settings)
    {
        if (! prepared || num <= 0 || ! settings.active() || buffer.getNumChannels() <= 0)
        {
            idle = true;
            return 0.0f;
        }

        // Turned back on: start from silence, not from what the look-ahead held before.
        if (idle)
        {
            reset();
            idle = false;
        }

        juce::ScopedNoDenormals noDenormals;
        const int channels = juce::jmin (2, buffer.getNumChannels());
        const float gainTarget = juce::Decibels::decibelsToGain (juce::jlimit (0.0f, 24.0f, settings.gainDb));
        const float ceiling = juce::Decibels::decibelsToGain (juce::jlimit (-12.0f, 0.0f, settings.ceilingDb));
        const float limit = juce::jmin (ceiling, juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 0.0f, settings.thresholdDb)));
        const float attack = 1.0f - std::exp (-4.0f / (float) ahead);
        const float release = 1.0f - std::exp (-1.0f / (float) (rate * juce::jlimit (10.0f, 500.0f, settings.releaseMs) * 0.001));
        const int size = (int) peaks.size();
        float deepest = 1.0f;

        if (gainNow < 0.0f)
            gainNow = gainTarget;

        for (int index = 0; index < num; ++index)
        {
            gainNow += (gainTarget - gainNow) * 0.002f;
            float loudest = 0.0f;

            for (int channel = 0; channel < channels; ++channel)
            {
                float* data = buffer.getWritePointer (channel, start);
                const float driven = data[index] * gainNow;
                delay[channel][(size_t) write] = driven;
                loudest = juce::jmax (loudest, std::abs (driven));
            }

            peaks[(size_t) write] = loudest;
            float windowPeak = 0.0f;

            for (float value : peaks)
                windowPeak = juce::jmax (windowPeak, value);

            const float wanted = windowPeak > limit ? limit / windowPeak : 1.0f;
            envelope += (wanted - envelope) * (wanted < envelope ? attack : release);
            deepest = juce::jmin (deepest, envelope);
            const int readAt = (write + 1) % size;

            for (int channel = 0; channel < channels; ++channel)
            {
                float out = delay[channel][(size_t) readAt] * envelope;

                // Safety: a rounded stop just under the ceiling instead of a hard clip.
                const float magnitude = std::abs (out);

                if (magnitude > ceiling * 0.98f)
                {
                    const float over = magnitude - ceiling * 0.98f;
                    const float soft = ceiling * 0.98f + ceiling * 0.02f * std::tanh (over / (ceiling * 0.02f));
                    out = std::copysign (juce::jmin (soft, ceiling), out);
                }

                buffer.getWritePointer (channel, start)[index] = out;
            }

            write = readAt;
        }

        return deepest < 0.99999f ? -juce::Decibels::gainToDecibels (deepest, -96.0f) : 0.0f;
    }

    int latencySamples() const { return ahead; }

private:
    double rate = 48000.0;
    int ahead = 72;
    std::vector<float> delay[2];
    std::vector<float> peaks;
    int write = 0;
    float envelope = 1.0f;
    float gainNow = -1.0f;
    bool prepared = false;
    bool idle = true;
};

inline void applyLimitBuffer (juce::AudioBuffer<float>& audio, double sampleRate, const LimitSettings& settings)
{
    if (! settings.active() || audio.getNumSamples() <= 0)
        return;

    LimitEngine engine;
    engine.prepare (sampleRate);
    const int total = audio.getNumSamples();
    const int ahead = engine.latencySamples();

    // The look-ahead delays the sound, so a little silence runs through after
    // the end and the result is moved back into place.
    juce::AudioBuffer<float> padded (audio.getNumChannels(), total + ahead);
    padded.clear();

    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        padded.copyFrom (channel, 0, audio, channel, 0, total);

    for (int done = 0; done < total + ahead;)
    {
        const int block = juce::jmin (4096, total + ahead - done);
        engine.process (padded, done, block, settings);
        done += block;
    }

    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        audio.copyFrom (channel, 0, padded, channel, ahead, total);
}
