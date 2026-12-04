#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <vector>

// What each part of the mix is playing right now, for the live spectrum, the
// EQ's analyzer, and the tuner. The audio thread writes every block; the screen
// reads the newest samples. A read can catch a few samples of the next block,
// which does not matter for analysis.
class LiveTaps
{
public:
    // 0 to 7 match the mix's bus numbers.
    enum Source
    {
        clip = 0, synth = 1, sampler = 2, sequencer = 3, roll = 4, drums = 5, looper = 6, vocoder = 7,
        mic = 8, output = 9, count = 10
    };

    static constexpr int ringSize = 16384;

    void setRate (double sampleRate) { rate.store (sampleRate > 1000.0 ? sampleRate : 48000.0); }
    double getRate() const { return rate.load(); }

    void push (int source, const float* left, const float* right, int num)
    {
        if (! juce::isPositiveAndBelow (source, (int) count) || left == nullptr || num <= 0)
            return;

        auto& ring = rings[(size_t) source];
        const juce::uint32 at = ring.written.load (std::memory_order_relaxed);

        for (int index = 0; index < num; ++index)
        {
            const float value = right != nullptr ? 0.5f * (left[index] + right[index]) : left[index];
            ring.data[(size_t) ((at + (juce::uint32) index) & (juce::uint32) (ringSize - 1))] = std::isfinite (value) ? value : 0.0f;
        }

        ring.written.store (at + (juce::uint32) num, std::memory_order_release);
    }

    void push (int source, const juce::AudioBuffer<float>& audio, int start, int num)
    {
        if (audio.getNumChannels() <= 0 || num <= 0)
            return;

        push (source, audio.getReadPointer (0, start),
              audio.getNumChannels() > 1 ? audio.getReadPointer (1, start) : nullptr, num);
    }

    // Copies the newest n samples, oldest first. Returns how many were there.
    int read (int source, float* dest, int n) const
    {
        if (! juce::isPositiveAndBelow (source, (int) count) || dest == nullptr || n <= 0)
            return 0;

        const auto& ring = rings[(size_t) source];
        const juce::uint32 end = ring.written.load (std::memory_order_acquire);
        const int have = (int) juce::jmin ((juce::uint32) juce::jmin (n, ringSize), end);
        const juce::uint32 first = end - (juce::uint32) have;

        for (int index = 0; index < have; ++index)
            dest[index] = ring.data[(size_t) ((first + (juce::uint32) index) & (juce::uint32) (ringSize - 1))];

        return have;
    }

    // How many samples this source has ever received. It stops moving when the source is not running.
    juce::uint32 written (int source) const
    {
        return juce::isPositiveAndBelow (source, (int) count) ? rings[(size_t) source].written.load() : 0u;
    }

    // Loudness of the newest n samples, as RMS.
    float level (int source, int n = 2048) const
    {
        std::vector<float> scratch ((size_t) juce::jmax (1, n));
        const int have = read (source, scratch.data(), n);

        if (have <= 0)
            return 0.0f;

        double sum = 0.0;

        for (int index = 0; index < have; ++index)
            sum += (double) scratch[(size_t) index] * (double) scratch[(size_t) index];

        return (float) std::sqrt (sum / (double) have);
    }

    static juce::StringArray sourceNames()
    {
        return { "Clip", "Synth", "Sampler", "Sequencer", "Piano roll", "Drums", "Looper", "Vocoder", "Mic", "Output" };
    }

private:
    struct Ring
    {
        std::array<float, ringSize> data {};
        std::atomic<juce::uint32> written { 0 };
    };

    std::array<Ring, count> rings;
    std::atomic<double> rate { 48000.0 };
};

// A timer that just calls a function, for screen work that runs only while a panel needs it.
class LiveTicker : public juce::Timer
{
public:
    std::function<void()> onTick;
    void timerCallback() override
    {
        if (onTick)
            onTick();
    }
};

// Smooths successive live spectra the way an analyzer does: a rise shows at
// once, a fall eases down, and a peak line holds a moment before it drops.
struct LiveSpectrumSmoother
{
    std::vector<float> shown;
    std::vector<float> peak;
    std::vector<int> peakHold;

    void feed (const std::vector<float>& fresh, float fallDb = 2.2f, float peakFallDb = 0.8f, int holdFrames = 24)
    {
        if (shown.size() != fresh.size())
        {
            shown.assign (fresh.size(), -100.0f);
            peak.assign (fresh.size(), -100.0f);
            peakHold.assign (fresh.size(), 0);
        }

        for (size_t index = 0; index < fresh.size(); ++index)
        {
            const float now = fresh[index];
            shown[index] = now >= shown[index] ? shown[index] + (now - shown[index]) * 0.7f
                                               : juce::jmax (now, shown[index] - fallDb);

            if (shown[index] >= peak[index])
            {
                peak[index] = shown[index];
                peakHold[index] = holdFrames;
            }
            else if (peakHold[index] > 0)
                --peakHold[index];
            else
                peak[index] = juce::jmax (shown[index], peak[index] - peakFallDb);
        }
    }

    void clear()
    {
        shown.clear();
        peak.clear();
        peakHold.clear();
    }
};
