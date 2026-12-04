#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <cmath>

// Left and right peaks for one mixer channel. The audio thread raises them and the mixer takes them,
// so a short hit between two screen frames still shows. Stereo is set when the two sides differ by
// more than 1% of the louder side, so a mono source draws one bar.
class ChannelMeter
{
public:
    struct Reading
    {
        float left = 0.0f;
        float right = 0.0f;
        bool stereo = false;
    };

    void raise (const float* left, const float* right, int num)
    {
        if (left == nullptr || num <= 0)
            return;

        if (right == nullptr)
            right = left;

        float peakLeft = 0.0f;
        float peakRight = 0.0f;
        float apart = 0.0f;

        for (int index = 0; index < num; ++index)
        {
            const float l = left[index];
            const float r = right[index];
            peakLeft = juce::jmax (peakLeft, std::abs (l));
            peakRight = juce::jmax (peakRight, std::abs (r));
            apart = juce::jmax (apart, std::abs (l - r));
        }

        raiseSlot (leftPeak, peakLeft);
        raiseSlot (rightPeak, peakRight);

        if (apart > 1.0e-5f && apart > 0.01f * juce::jmax (peakLeft, peakRight))
            wide.store (true, std::memory_order_relaxed);
    }

    void raise (const juce::AudioBuffer<float>& bus, int start, int num)
    {
        const int channels = bus.getNumChannels();

        if (channels <= 0 || num <= 0)
            return;

        raise (bus.getReadPointer (0, start), bus.getReadPointer (channels > 1 ? 1 : 0, start), num);
    }

    void raise (const float* const* channelData, int channels, int num)
    {
        if (channelData == nullptr || channels <= 0)
            return;

        raise (channelData[0], channels > 1 ? channelData[1] : channelData[0], num);
    }

    Reading take()
    {
        return { leftPeak.exchange (0.0f, std::memory_order_relaxed),
                 rightPeak.exchange (0.0f, std::memory_order_relaxed),
                 wide.exchange (false, std::memory_order_relaxed) };
    }

private:
    static void raiseSlot (std::atomic<float>& slot, float value)
    {
        if (! (value > 0.0f) || ! std::isfinite (value))
            return;

        float previous = slot.load (std::memory_order_relaxed);

        while (value > previous && ! slot.compare_exchange_weak (previous, value, std::memory_order_relaxed))
        {
        }
    }

    std::atomic<float> leftPeak { 0.0f };
    std::atomic<float> rightPeak { 0.0f };
    std::atomic<bool> wide { false };
};
