#pragma once

#include <JuceHeader.h>
#include <cmath>
#include <vector>

// Sample-rate conversion that keeps the sound: a windowed-sinc filter with a
// Blackman-Harris window. Going down in rate, the filter also takes away what
// the lower rate cannot hold, so nothing folds back as grit. The top end stays
// flat to about 90% of the lower rate's limit.

// Reads between samples with a 4-point Hermite curve. Much flatter in the highs
// than a straight line, so a pitched or rate-shifted sample keeps its sparkle.
inline float hermiteAt (const float* data, int length, double position)
{
    if (length <= 0)
        return 0.0f;

    const int index = (int) std::floor (position);
    const float t = (float) (position - (double) index);
    const auto at = [data, length] (int i) { return data[juce::jlimit (0, length - 1, i)]; };
    const float xm1 = at (index - 1);
    const float x0 = at (index);
    const float x1 = at (index + 1);
    const float x2 = at (index + 2);

    if (t <= 0.0f)
        return x0;

    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

inline juce::AudioBuffer<float> resampleHq (const juce::AudioBuffer<float>& input, double fromRate, double toRate)
{
    const int inSamples = input.getNumSamples();
    const int channels = input.getNumChannels();

    if (inSamples <= 0 || channels <= 0 || fromRate < 1000.0 || toRate < 1000.0 || std::abs (fromRate - toRate) < 0.5)
        return input;

    const double step = fromRate / toRate;                  // input samples per output sample
    const double cutoff = 0.5 * juce::jmin (1.0, 1.0 / step) * 0.92; // in cycles per input sample
    constexpr int zeroCrossings = 24;
    const double halfWidth = (double) zeroCrossings / (2.0 * cutoff); // in input samples
    const int outSamples = juce::jmax (1, (int) std::llround ((double) inSamples / step));
    juce::AudioBuffer<float> output (channels, outSamples);

    // A table of the kernel, so each tap is a lookup.
    constexpr int tableSteps = 512;
    const int tableSize = (int) std::ceil (halfWidth * tableSteps) + 2;
    std::vector<float> table ((size_t) tableSize);

    for (int i = 0; i < tableSize; ++i)
    {
        const double x = (double) i / tableSteps;

        if (x >= halfWidth)
        {
            table[(size_t) i] = 0.0f;
            continue;
        }

        const double arg = 2.0 * cutoff * x;
        const double sinc = x < 1.0e-9 ? 1.0 : std::sin (juce::MathConstants<double>::pi * arg) / (juce::MathConstants<double>::pi * arg);
        const double w = 0.5 + 0.5 * (x / halfWidth); // 0.5 at the centre, 1 at the edge
        const double phase = juce::MathConstants<double>::twoPi * w;
        const double window = 0.35875 - 0.48829 * std::cos (phase) + 0.14128 * std::cos (2.0 * phase)
                            - 0.01168 * std::cos (3.0 * phase);
        table[(size_t) i] = (float) (2.0 * cutoff * sinc * window);
    }

    const auto kernel = [&table, tableSize, tableSteps] (double distance)
    {
        const double scaled = std::abs (distance) * tableSteps;
        const int i = (int) scaled;

        if (i + 1 >= tableSize)
            return 0.0f;

        const float frac = (float) (scaled - (double) i);
        return table[(size_t) i] + (table[(size_t) i + 1] - table[(size_t) i]) * frac;
    };

    const int reach = (int) std::ceil (halfWidth);

    for (int channel = 0; channel < channels; ++channel)
    {
        const float* in = input.getReadPointer (channel);
        float* out = output.getWritePointer (channel);

        for (int index = 0; index < outSamples; ++index)
        {
            const double centre = (double) index * step;
            const int first = juce::jmax (0, (int) std::floor (centre) - reach);
            const int last = juce::jmin (inSamples - 1, (int) std::floor (centre) + reach);
            double sum = 0.0;

            for (int tap = first; tap <= last; ++tap)
                sum += (double) in[tap] * (double) kernel (centre - (double) tap);

            out[index] = (float) sum;
        }
    }

    return output;
}
