#pragma once

#include <JuceHeader.h>
#include <cmath>

// High-pass and low-pass rolloff shared by playback and export.
// Curve 0 is 6 dB/octave, 1 is 12 dB/octave, 2 is 24 dB/octave.
// A low or high frequency of 0 leaves that end open.

struct RolloffBiquad
{
    float b0 = 1.0f;
    float b1 = 0.0f;
    float b2 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
};

struct Rolloff
{
    bool lowOn = false;
    bool highOn = false;
    bool gentle = false;
    float lowPole = 0.0f;
    float highPole = 0.0f;
    RolloffBiquad low[2];
    RolloffBiquad high[2];
    int lowStages = 0;
    int highStages = 0;
};

struct RolloffState
{
    float lowLp = 0.0f;
    float highLp = 0.0f;
    float lz1[2] {};
    float lz2[2] {};
    float hz1[2] {};
    float hz2[2] {};
};

inline void setRolloffLowpass (RolloffBiquad& stage, double sampleRate, double frequency)
{
    const double w0 = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate;
    const double cosine = std::cos (w0);
    const double sine = std::sin (w0);
    const double alpha = sine / (2.0 * 0.7071067811865476);
    const double a0 = 1.0 + alpha;
    stage.b0 = (float) ((1.0 - cosine) * 0.5 / a0);
    stage.b1 = (float) ((1.0 - cosine) / a0);
    stage.b2 = stage.b0;
    stage.a1 = (float) ((-2.0 * cosine) / a0);
    stage.a2 = (float) ((1.0 - alpha) / a0);
}

inline void setRolloffHighpass (RolloffBiquad& stage, double sampleRate, double frequency)
{
    const double w0 = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate;
    const double cosine = std::cos (w0);
    const double sine = std::sin (w0);
    const double alpha = sine / (2.0 * 0.7071067811865476);
    const double a0 = 1.0 + alpha;
    stage.b0 = (float) ((1.0 + cosine) * 0.5 / a0);
    stage.b1 = (float) ((-(1.0 + cosine)) / a0);
    stage.b2 = stage.b0;
    stage.a1 = (float) ((-2.0 * cosine) / a0);
    stage.a2 = (float) ((1.0 - alpha) / a0);
}

inline Rolloff makeRolloff (double sampleRate, float lowHz, float highHz, int curve)
{
    Rolloff filter;
    const int shape = juce::jlimit (0, 2, curve);
    filter.gentle = shape == 0;

    if (sampleRate < 1000.0)
        return filter;

    const double limit = sampleRate * 0.45;

    if (lowHz >= 20.0f)
    {
        const double frequency = juce::jlimit (10.0, limit, (double) lowHz);
        filter.lowOn = true;

        if (filter.gentle)
            filter.lowPole = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * frequency / sampleRate));
        else
        {
            filter.lowStages = shape == 1 ? 1 : 2;

            for (int stage = 0; stage < filter.lowStages; ++stage)
                setRolloffHighpass (filter.low[stage], sampleRate, frequency);
        }
    }

    if (highHz >= 1000.0f)
    {
        const double frequency = juce::jlimit (10.0, limit, (double) highHz);
        filter.highOn = true;

        if (filter.gentle)
            filter.highPole = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * frequency / sampleRate));
        else
        {
            filter.highStages = shape == 1 ? 1 : 2;

            for (int stage = 0; stage < filter.highStages; ++stage)
                setRolloffLowpass (filter.high[stage], sampleRate, frequency);
        }
    }

    return filter;
}

inline float tickRolloffBiquad (const RolloffBiquad& stage, float& z1, float& z2, float sample)
{
    const float y = stage.b0 * sample + z1;
    z1 = stage.b1 * sample - stage.a1 * y + z2;
    z2 = stage.b2 * sample - stage.a2 * y;
    return y;
}

inline float processRolloffSample (const Rolloff& filter, RolloffState& state, float sample)
{
    float y = sample;

    if (filter.gentle)
    {
        if (filter.lowOn)
        {
            state.lowLp += filter.lowPole * (y - state.lowLp);
            y -= state.lowLp;
        }

        if (filter.highOn)
        {
            state.highLp += filter.highPole * (y - state.highLp);
            y = state.highLp;
        }

        return y;
    }

    if (filter.lowOn)
        for (int stage = 0; stage < filter.lowStages; ++stage)
            y = tickRolloffBiquad (filter.low[stage], state.lz1[stage], state.lz2[stage], y);

    if (filter.highOn)
        for (int stage = 0; stage < filter.highStages; ++stage)
            y = tickRolloffBiquad (filter.high[stage], state.hz1[stage], state.hz2[stage], y);

    return y;
}

inline void applyRolloffBuffer (juce::AudioBuffer<float>& audio, double sampleRate, float lowHz, float highHz, int curve)
{
    const auto filter = makeRolloff (sampleRate, lowHz, highHz, curve);

    if (! filter.lowOn && ! filter.highOn)
        return;

    juce::ScopedNoDenormals noDenormals;
    const int channels = audio.getNumChannels();
    const int samples = audio.getNumSamples();

    for (int channel = 0; channel < channels; ++channel)
    {
        RolloffState state;
        float* data = audio.getWritePointer (channel);

        for (int index = 0; index < samples; ++index)
            data[index] = processRolloffSample (filter, state, data[index]);
    }
}

// Analog shape of the same rolloff, used to draw the curve.
inline double rolloffGain (float lowHz, float highHz, int curve, double frequency)
{
    if (frequency <= 1.0)
        return 0.0;

    const int shape = juce::jlimit (0, 2, curve);

    auto butterworth = [] (double ratio, int order, bool highpass)
    {
        ratio = juce::jmax (1.0e-8, ratio);
        const double magnitude = 1.0 / std::sqrt (1.0 + std::pow (ratio, 2.0 * (double) order));
        return highpass ? std::pow (ratio, (double) order) * magnitude : magnitude;
    };

    double gain = 1.0;

    if (lowHz >= 20.0f)
    {
        const double ratio = frequency / (double) lowHz;
        gain *= shape >= 2 ? std::pow (butterworth (ratio, 2, true), 2.0) : butterworth (ratio, shape == 0 ? 1 : 2, true);
    }

    if (highHz >= 1000.0f)
    {
        const double ratio = frequency / (double) highHz;
        gain *= shape >= 2 ? std::pow (butterworth (ratio, 2, false), 2.0) : butterworth (ratio, shape == 0 ? 1 : 2, false);
    }

    return gain;
}
