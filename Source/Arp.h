#pragma once

#include <JuceHeader.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

// One arpeggio for a sample, the synth, or a track. The stored clip stays dry.

inline constexpr int arpPatternCount = 8;
inline constexpr int arpCustomPattern = 7;
inline constexpr int arpRateCount = 6;

// The one pattern drawn in the Arp panel. Each step is semitones above the lowest
// held note, or a rest, and an octave shift of -1 to +2. Audio threads read it, so
// the steps are atomic.
struct ArpCustom
{
    static constexpr int maxSteps = 16;
    static constexpr int maxSemitone = 12;
    static constexpr int rest = -1;
    static constexpr int minOctave = -1;
    static constexpr int maxOctave = 2;

    ArpCustom()
    {
        static const int starter[] = { 0, 4, 7, 12, 7, 4, 0, rest };

        for (int index = 0; index < maxSteps; ++index)
        {
            steps[index].store (index < 8 ? starter[index] : rest);
            octaves[index].store (0);
        }
    }

    int stepAt (int index) const { return steps[juce::jlimit (0, maxSteps - 1, index)].load(); }
    int octaveAt (int index) const { return octaves[juce::jlimit (0, maxSteps - 1, index)].load(); }
    int size() const { return juce::jlimit (1, maxSteps, length.load()); }

    // "7" is a step 7 semitones up; "7:1" is that an octave higher.
    juce::String toText() const
    {
        juce::StringArray parts;

        for (int index = 0; index < size(); ++index)
            parts.add (juce::String (stepAt (index))
                       + (octaveAt (index) != 0 ? ":" + juce::String (octaveAt (index)) : juce::String()));

        return parts.joinIntoString (",");
    }

    void fromText (const juce::String& text)
    {
        const auto parts = juce::StringArray::fromTokens (text, ",", "");

        if (parts.isEmpty())
            return;

        const int count = juce::jlimit (1, maxSteps, parts.size());

        for (int index = 0; index < maxSteps; ++index)
        {
            const auto part = index < count ? parts[index].trim() : juce::String ("-1");
            const int value = part.upToFirstOccurrenceOf (":", false, false).getIntValue();
            const int octave = part.containsChar (':') ? part.fromFirstOccurrenceOf (":", false, false).getIntValue() : 0;
            steps[index].store (value < 0 ? rest : juce::jmin (maxSemitone, value));
            octaves[index].store (juce::jlimit (minOctave, maxOctave, octave));
        }

        length.store (count);
    }

    std::atomic<int> length { 8 };
    std::atomic<int> steps[maxSteps];
    std::atomic<int> octaves[maxSteps];
};

inline ArpCustom& arpCustom()
{
    static ArpCustom pattern;
    return pattern;
}

// A rest in the custom pattern plays nothing for that step.
inline bool arpRestAt (int pattern, int step)
{
    if (pattern != arpCustomPattern)
        return false;

    const auto& custom = arpCustom();
    const int len = custom.size();
    return custom.stepAt (((step % len) + len) % len) < 0;
}

struct ArpSettings
{
    bool on = false;
    bool sample = true;
    bool synth = false;
    bool sampler = false;
    int pattern = 0;
    int rate = 2;
    int octaves = 2;
    float gate = 0.7f;

    bool active() const { return on; }
};

inline const char* arpPatternName (int pattern)
{
    static const char* names[] = { "Up", "Down", "Up Down", "Down Up", "Octave", "Fifths", "Random", "Custom" };
    return names[juce::jlimit (0, arpPatternCount - 1, pattern)];
}

inline const char* arpRateName (int rate)
{
    static const char* names[] = { "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T" };
    return names[juce::jlimit (0, arpRateCount - 1, rate)];
}

inline double arpStepBeats (int rate)
{
    static const double beats[] = { 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0 };
    return beats[juce::jlimit (0, arpRateCount - 1, rate)];
}

inline int arpChoose (int pattern, int octaves, int step, juce::uint32& rng, const int* base, int count)
{
    if (base == nullptr || count <= 0)
        return 0;

    pattern = juce::jlimit (0, arpPatternCount - 1, pattern);
    octaves = juce::jlimit (1, 4, octaves);

    const int root = base[0];

    // Each pass through the drawn steps climbs one octave, up to the Octaves setting.
    if (pattern == arpCustomPattern)
    {
        const auto& custom = arpCustom();
        const int len = custom.size();
        const int at = ((step % (len * octaves)) + len * octaves) % (len * octaves);
        const int value = custom.stepAt (at % len);
        return value < 0 ? root : root + value + 12 * (at / len + custom.octaveAt (at % len));
    }

    int seq[32];
    int filled = 0;
    const auto push = [&] (int value)
    {
        if (filled < 32)
            seq[filled++] = value;
    };

    if (pattern == 4)
    {
        for (int oct = 0; oct < octaves; ++oct)
            push (root + 12 * oct);
    }
    else if (pattern == 5)
    {
        for (int oct = 0; oct < octaves; ++oct)
        {
            push (root + 12 * oct);
            push (root + 7 + 12 * oct);
        }
    }
    else
    {
        for (int oct = 0; oct < octaves; ++oct)
            for (int index = 0; index < count; ++index)
                push (base[index] + 12 * oct);
    }

    if (filled <= 0)
        return root;

    if (pattern == 6)
    {
        rng = rng * 1664525u + 1013904223u;
        return seq[(rng >> 16) % (juce::uint32) filled];
    }

    if (pattern == 1 || pattern == 3)
        std::reverse (seq, seq + filled);

    if (pattern == 2 || pattern == 3)
    {
        const int forward = filled;

        for (int index = forward - 2; index > 0; --index)
            push (seq[index]);
    }

    const int at = step % juce::jmax (1, filled);
    return seq[at < 0 ? 0 : at];
}

// Retriggers a sample from its start on every step.
class ArpVoice
{
public:
    void reset()
    {
        phase = 0.0;
        cursor = 0.0;
        step = 0;
        note = false;
        resting = false;
        rng = 1;
    }

    void render (float** dest, int destChannels, int num, double deviceRate, double bpm,
                 const ArpSettings& settings, const float* const* source, int sourceChannels,
                 int cropStart, int cropEnd, double sourceRate, float baseRatio)
    {
        if (dest == nullptr || source == nullptr || num <= 0 || destChannels <= 0 || sourceChannels <= 0)
            return;

        const int last = juce::jmax (cropStart + 2, cropEnd);
        const int span = last - cropStart;

        if (span < 2 || deviceRate < 1000.0 || sourceRate < 1000.0)
            return;

        const double tempo = juce::jlimit (20.0, 300.0, bpm);
        const double stepSamples = juce::jmax (1.0, deviceRate * arpStepBeats (settings.rate) * 60.0 / tempo);
        const double gateSamples = stepSamples * (double) juce::jlimit (0.05f, 1.0f, settings.gate);
        static const int motif[] = { 0, 4, 7 };

        for (int index = 0; index < num; ++index)
        {
            if (phase >= stepSamples)
            {
                phase -= stepSamples;
                ++step;
                note = false;
            }

            if (! note)
            {
                const int semi = arpChoose (settings.pattern, settings.octaves, step, rng, motif, 3);
                const double ratio = (double) juce::jmax (0.05f, baseRatio) * std::pow (2.0, (double) semi / 12.0);
                increment = ratio * sourceRate / deviceRate;
                cursor = (double) cropStart;
                note = true;
                resting = arpRestAt (settings.pattern, step);
            }

            float env = 0.0f;

            if (! resting && phase < gateSamples)
            {
                env = 1.0f;
                const double edge = juce::jmin (24.0, gateSamples * 0.25);

                if (phase < edge)
                    env = (float) (phase / edge);

                const double remain = gateSamples - phase;

                if (remain < edge)
                    env = juce::jmin (env, (float) (remain / edge));
            }

            if (env > 0.0f)
            {
                const int left = cropStart + (int) std::floor (cursor - (double) cropStart);
                const int wrapped = cropStart + ((left - cropStart) % span + span) % span;
                const int right = cropStart + ((wrapped - cropStart + 1) % span);
                const float frac = (float) (cursor - std::floor (cursor));

                for (int channel = 0; channel < destChannels; ++channel)
                {
                    const int from = channel < sourceChannels ? channel : 0;
                    const float amp = source[from][wrapped] + (source[from][right] - source[from][wrapped]) * frac;
                    dest[channel][index] += amp * env;
                }

                cursor += increment;

                if (cursor >= (double) last)
                    cursor = (double) cropStart + std::fmod (cursor - (double) cropStart, (double) span);
            }

            phase += 1.0;
        }
    }

private:
    double phase = 0.0;
    double cursor = 0.0;
    double increment = 1.0;
    int step = 0;
    juce::uint32 rng = 1;
    bool note = false;
    bool resting = false;
};

// Pitches the audio already playing, one step at a time. Used on a track.
class ArpEngine
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        cap = (int) std::ceil (rate * 2.0) + 8;

        for (int channel = 0; channel < 2; ++channel)
            ring[(size_t) channel].assign ((size_t) cap, 0.0f);

        reset();
    }

    void reset()
    {
        write = 0;
        read = 0.0;
        phase = 0.0;
        step = 0;
        filled = 0;
        ratio = 1.0;
        armed = false;
        resting = false;
        rng = 1;

        for (int channel = 0; channel < 2; ++channel)
            std::fill (ring[(size_t) channel].begin(), ring[(size_t) channel].end(), 0.0f);
    }

    void process (juce::AudioBuffer<float>& buffer, int start, int num, const ArpSettings& settings, double bpm)
    {
        if (! settings.on || num <= 0 || buffer.getNumChannels() <= 0 || cap < 8)
            return;

        const int channels = juce::jmin (2, buffer.getNumChannels());
        const double tempo = juce::jlimit (20.0, 300.0, bpm);
        const double stepSamples = juce::jmax (1.0, rate * arpStepBeats (settings.rate) * 60.0 / tempo);
        const double gateSamples = stepSamples * (double) juce::jlimit (0.05f, 1.0f, settings.gate);
        static const int motif[] = { 0, 4, 7 };

        for (int index = 0; index < num; ++index)
        {
            float dry[2] = { buffer.getSample (0, start + index), 0.0f };

            if (channels > 1)
                dry[1] = buffer.getSample (1, start + index);

            for (int channel = 0; channel < channels; ++channel)
                ring[(size_t) channel][(size_t) write] = dry[channel];

            write = (write + 1) % cap;
            filled = juce::jmin (cap, filled + 1);

            if (! armed || phase >= stepSamples)
            {
                if (armed)
                    phase -= stepSamples;

                if (armed)
                    ++step;

                const int semi = arpChoose (settings.pattern, settings.octaves, step, rng, motif, 3);
                ratio = std::pow (2.0, (double) semi / 12.0);
                const int grain = juce::jlimit (1, juce::jmax (1, filled), (int) std::llround (gateSamples * ratio));
                read = (double) ((write - grain + cap) % cap);
                armed = true;
                resting = arpRestAt (settings.pattern, step);

                if (phase >= stepSamples)
                    phase = 0.0;
            }

            float env = 0.0f;

            if (filled > 64 && ! resting && phase < gateSamples)
            {
                env = 1.0f;
                const double edge = juce::jmin (24.0, gateSamples * 0.25);

                if (phase < edge)
                    env = (float) (phase / juce::jmax (1.0, edge));

                const double remain = gateSamples - phase;

                if (remain < edge)
                    env = juce::jmin (env, (float) (remain / juce::jmax (1.0, edge)));
            }

            if (env > 0.0f)
            {
                const int left = (int) std::floor (read);
                const int i0 = (left % cap + cap) % cap;
                const int i1 = (i0 + 1) % cap;
                const float frac = (float) (read - std::floor (read));

                for (int channel = 0; channel < channels; ++channel)
                {
                    const float amp = ring[(size_t) channel][(size_t) i0]
                                    + (ring[(size_t) channel][(size_t) i1] - ring[(size_t) channel][(size_t) i0]) * frac;
                    buffer.setSample (channel, start + index, amp * env);
                }

                read += ratio;

                if (read >= (double) cap)
                    read = std::fmod (read, (double) cap);
            }
            else if (filled > 64)
            {
                for (int channel = 0; channel < channels; ++channel)
                    buffer.setSample (channel, start + index, 0.0f);
            }

            phase += 1.0;
        }
    }

private:
    double rate = 48000.0;
    int cap = 0;
    int write = 0;
    int filled = 0;
    int step = 0;
    double read = 0.0;
    double phase = 0.0;
    double ratio = 1.0;
    juce::uint32 rng = 1;
    bool armed = false;
    bool resting = false;
    std::vector<float> ring[2];
};

inline void applyArpBuffer (juce::AudioBuffer<float>& audio, double sampleRate, const ArpSettings& settings, double bpm = 120.0)
{
    if (! settings.on || audio.getNumSamples() <= 0)
        return;

    ArpEngine engine;
    engine.prepare (sampleRate);
    const int total = audio.getNumSamples();

    for (int done = 0; done < total;)
    {
        const int block = juce::jmin (4096, total - done);
        engine.process (audio, done, block, settings, bpm);
        done += block;
    }
}

inline void applyArpSample (juce::AudioBuffer<float>& audio, double sampleRate, const ArpSettings& settings, double bpm = 120.0)
{
    if (! settings.on || ! settings.sample || audio.getNumSamples() < 2 || audio.getNumChannels() <= 0)
        return;

    const juce::AudioBuffer<float> source (audio);
    audio.clear();
    const float* in[2] = { source.getReadPointer (0),
                           source.getNumChannels() > 1 ? source.getReadPointer (1) : source.getReadPointer (0) };
    float* out[2] = { audio.getWritePointer (0),
                      audio.getNumChannels() > 1 ? audio.getWritePointer (1) : nullptr };
    const int channels = audio.getNumChannels() > 1 ? 2 : 1;
    ArpVoice voice;
    voice.render (out, channels, audio.getNumSamples(), sampleRate, bpm, settings, in, 2, 0, source.getNumSamples(), sampleRate, 1.0f);
}
