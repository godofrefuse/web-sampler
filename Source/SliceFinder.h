#pragma once

#include <JuceHeader.h>
#include <algorithm>
#include <cmath>
#include <vector>

// Where to cut a sample into slices, for the Sampler's Slice: at each hit (transients), on a
// beat grid, or into equal parts. Each returns the slices' start points, in samples, from
// `from` to `to`; the first is always `from`, and each slice ends where the next begins.
namespace SliceFinder
{
// Hits: a rise in loudness, weighted to the top end (where a drum's attack is), over the 40 ms
// before it, within 30 dB of the loudest part (so a fading tail's noise is not cut up).
// Sensitivity 0 to 1: higher finds quieter hits. Hits closer than 50 ms are one.
inline std::vector<int> transients (const juce::AudioBuffer<float>& audio, double rate, int from, int to, float sensitivity)
{
    std::vector<int> points { from };
    const int channels = audio.getNumChannels();
    to = juce::jmin (to, audio.getNumSamples());

    if (channels <= 0 || rate < 1000.0 || to - from < 64)
        return points;

    const int hop = juce::jmax (64, (int) std::lround (rate * 0.005));   // 5 ms frames
    const int frames = (to - from) / hop;

    if (frames < 10)
        return points;

    // Each frame's energy, with a first difference so the top end counts more than the bass.
    std::vector<double> power ((size_t) frames, 0.0);
    std::vector<float> energy ((size_t) frames, 0.0f);
    float previous = 0.0f;

    for (int frame = 0; frame < frames; ++frame)
    {
        double sum = 0.0;

        for (int i = 0; i < hop; ++i)
        {
            const int at = from + frame * hop + i;
            float mono = 0.0f;

            for (int channel = 0; channel < channels; ++channel)
                mono += audio.getSample (channel, at);

            mono /= (float) channels;
            const float edge = mono - previous;
            previous = mono;
            sum += (double) (edge * edge) * 4.0 + (double) (mono * mono);
        }

        power[(size_t) frame] = sum / hop;
        energy[(size_t) frame] = (float) (10.0 * std::log10 (power[(size_t) frame] + 1.0e-12));
    }

    const float loudest = *std::max_element (energy.begin(), energy.end());
    const float floorDb = loudest - 30.0f;
    // How far a frame must rise over the 40 ms before it: 12 dB at 0, 4 dB at 1.
    const float rise = juce::jmap (juce::jlimit (0.0f, 1.0f, sensitivity), 12.0f, 4.0f);
    constexpr int before = 8;
    const int gap = juce::jmax (1, (int) std::lround (0.05 * rate / hop));
    int last = -gap;

    for (int frame = before; frame < frames; ++frame)
    {
        double around = 0.0;

        for (int back = 1; back <= before; ++back)
            around += power[(size_t) (frame - back)];

        const float reference = (float) (10.0 * std::log10 (around / before + 1.0e-12));
        const float here = energy[(size_t) frame];

        if (here < floorDb || here - reference < rise || frame - last < gap)
            continue;

        // The peak of this rise, a frame or two on, would be late: cut a little before the rise.
        int at = from + (frame - 1) * hop;

        // Back to a zero crossing within 2 ms, so the cut does not click.
        const int reach = (int) std::lround (rate * 0.002);

        for (int step = 0; step < reach && at > from + 1; ++step, --at)
        {
            const float a = audio.getSample (0, at - 1);
            const float b = audio.getSample (0, at);

            if ((a <= 0.0f && b >= 0.0f) || (a >= 0.0f && b <= 0.0f))
                break;
        }

        if (at - points.back() >= (int) std::lround (0.03 * rate))
            points.push_back (at);

        last = frame;
    }

    return points;
}

// Every `beats` beats at `bpm`.
inline std::vector<int> grid (int from, int to, double rate, double bpm, double beats)
{
    std::vector<int> points { from };
    const double step = rate * 60.0 / juce::jlimit (20.0, 400.0, bpm) * beats;

    if (step < 16.0)
        return points;

    for (double at = from + step; at < to - step * 0.25; at += step)
        points.push_back ((int) std::lround (at));

    return points;
}

// `count` equal parts.
inline std::vector<int> equal (int from, int to, int count)
{
    std::vector<int> points;
    count = juce::jmax (1, count);

    for (int index = 0; index < count; ++index)
        points.push_back (from + (int) ((juce::int64) (to - from) * index / count));

    return points;
}
} // namespace SliceFinder
