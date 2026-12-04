#pragma once

#include <JuceHeader.h>
#include <cmath>
#include <vector>

// Stereo width for a clip: 0 is mono, 1 is the clip as it was, 2 is twice as wide.
// The side (left minus right) is scaled. Past 1 it also adds a side made from the middle
// delayed 11 ms with its lows taken out, so a mono sound, or one set to Mono, opens
// into stereo too. The bass stays in the middle.
class StereoWidener
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        delay = juce::jmax (1, (int) std::lround (rate * 0.011));
        line.assign ((size_t) delay + 1, 0.0f);
        lowPole = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * 300.0 / rate));
        reset();
    }

    void reset()
    {
        std::fill (line.begin(), line.end(), 0.0f);
        at = 0;
        low = 0.0f;
    }

    void process (float* left, float* right, int num, float width)
    {
        if (left == nullptr || right == nullptr || num <= 0 || line.empty())
            return;

        width = juce::jlimit (0.0f, 2.0f, width);
        const float spread = juce::jmax (0.0f, width - 1.0f) * 0.7f;
        // Past 1 the added side would make the clip louder than it is; this keeps it at its level.
        const float makeup = 1.0f / (1.0f + 0.6f * juce::jmax (0.0f, width - 1.0f));

        for (int index = 0; index < num; ++index)
        {
            const float mid = 0.5f * (left[index] + right[index]);
            float side = 0.5f * (left[index] - right[index]) * juce::jmin (1.0f, width);

            const float delayed = line[(size_t) at];
            line[(size_t) at] = mid;
            at = at + 1 >= (int) line.size() ? 0 : at + 1;
            low += lowPole * (delayed - low);
            side += spread * (delayed - low);

            // Above 1 the clip's own side grows too.
            if (width > 1.0f)
                side += 0.5f * (left[index] - right[index]) * (width - 1.0f);

            left[index] = (mid + side) * makeup;
            right[index] = (mid - side) * makeup;
        }
    }

private:
    double rate = 48000.0;
    int delay = 528;
    std::vector<float> line;
    int at = 0;
    float low = 0.0f;
    float lowPole = 0.04f;
};

// A whole buffer at a width, for export and Crop. A one-channel buffer becomes two.
inline void applyStereoWidth (juce::AudioBuffer<float>& audio, double sampleRate, float width)
{
    if (std::abs (width - 1.0f) < 0.001f || audio.getNumSamples() <= 0 || audio.getNumChannels() <= 0)
        return;

    if (audio.getNumChannels() == 1)
    {
        audio.setSize (2, audio.getNumSamples(), true, true, true);
        audio.copyFrom (1, 0, audio, 0, 0, audio.getNumSamples());
    }

    StereoWidener widener;
    widener.prepare (sampleRate);
    widener.process (audio.getWritePointer (0), audio.getWritePointer (1), audio.getNumSamples(), width);
}
