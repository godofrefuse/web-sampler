#pragma once

#include "MidiFx.h"
#include <JuceHeader.h>
#include <atomic>
#include <cmath>
#include <vector>

// Pitch tools for live audio: a grain pitch shifter, a pitch reader, the
// Auto-Tune that corrects a microphone to a key, and the Harmonizer that adds
// shifted copies of a sound at chosen intervals and stereo positions.

// Two read heads sweep through a short delay line. Their fades overlap so the
// sum stays level, and the sweep speed sets the pitch. Mono.
class GrainShifter
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        int size = 1;

        while (size < (int) (rate * 0.25))
            size <<= 1;

        line.assign ((size_t) size, 0.0f);
        mask = size - 1;
        reset();
    }

    void reset()
    {
        std::fill (line.begin(), line.end(), 0.0f);
        write = 0;
        phase = 0.0;
        window = rate * 0.04;
    }

    // windowSeconds is the grain length. Longer is smoother on low notes,
    // shorter follows fast notes and makes less echo.
    float process (float input, double ratio, double windowSeconds)
    {
        if (line.empty())
            return input;

        line[(size_t) write] = input;
        const double wanted = juce::jlimit (0.004, 0.1, windowSeconds) * rate;
        window += (wanted - window) * 0.002;
        ratio = juce::jlimit (0.25, 4.0, ratio);

        phase += (1.0 - ratio) / juce::jmax (8.0, window);
        phase -= std::floor (phase);

        const double second = phase + 0.5 - std::floor (phase + 0.5);
        const float a = read (2.0 + phase * window);
        const float b = read (2.0 + second * window);
        const double fadeA = std::sin (juce::MathConstants<double>::pi * phase);
        const double fadeB = std::sin (juce::MathConstants<double>::pi * second);
        write = (write + 1) & mask;
        return (float) (a * fadeA * fadeA + b * fadeB * fadeB);
    }

    // Samples of delay the shifter adds, on average.
    double latencySamples() const { return 2.0 + window * 0.5; }

private:
    float read (double behind) const
    {
        double pos = (double) write - behind;

        while (pos < 0.0)
            pos += (double) (mask + 1);

        const int i0 = (int) pos & mask;
        const int i1 = (i0 + 1) & mask;
        const float frac = (float) (pos - std::floor (pos));
        return line[(size_t) i0] + (line[(size_t) i1] - line[(size_t) i0]) * frac;
    }

    double rate = 48000.0;
    std::vector<float> line;
    int mask = 0;
    int write = 0;
    double phase = 0.0;
    double window = 1920.0;
};

// Reads the pitch of one voice or instrument with YIN, on a copy brought down
// to about 12 kHz so it is cheap enough to run on every block.
class PitchReader
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        factor = juce::jmax (1, (int) std::lround (rate / 12000.0));
        lowRate = rate / (double) factor;
        maxLag = juce::jmax (16, (int) std::ceil (lowRate / 60.0));
        minLag = juce::jmax (2, (int) std::floor (lowRate / 1100.0));
        span = juce::jmax (maxLag * 2, (int) std::ceil (lowRate * 0.03));
        ring.assign ((size_t) ringSize, 0.0f);
        diff.assign ((size_t) maxLag + 2, 0.0f);
        reset();
    }

    void reset()
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        write = 0;
        filled = 0;
        gathered = 0;
        sum = 0.0f;
        sinceRead = 0;
        smooth = 0.0f;
        energy = 0.0f;
        hz.store (0.0f);
    }

    // Returns true when a new reading is ready.
    bool push (float sample)
    {
        smooth += 0.35f * (sample - smooth);
        sum += smooth;

        if (++gathered < factor)
            return false;

        const float low = sum / (float) factor;
        sum = 0.0f;
        gathered = 0;
        ring[(size_t) write] = low;
        write = (write + 1) & (ringSize - 1);
        filled = juce::jmin (ringSize, filled + 1);
        energy += 0.01f * (low * low - energy);

        if (++sinceRead < 48 || filled < span + maxLag + 2)
            return false;

        sinceRead = 0;
        analyse();
        return true;
    }

    float pitchHz() const { return hz.load(); }
    float confidence() const { return sure.load(); }

private:
    float at (int back) const
    {
        return ring[(size_t) ((write - 1 - back + ringSize * 4) & (ringSize - 1))];
    }

    void analyse()
    {
        if (energy < 1.0e-6f)
        {
            hz.store (0.0f);
            sure.store (0.0f);
            return;
        }

        const int top = juce::jmin (maxLag, (int) diff.size() - 2);
        float running = 0.0f;
        diff[0] = 1.0f;
        int found = -1;

        for (int lag = 1; lag <= top; ++lag)
        {
            float total = 0.0f;

            for (int index = 0; index < span; ++index)
            {
                const float delta = at (index) - at (index + lag);
                total += delta * delta;
            }

            running += total;
            diff[(size_t) lag] = running > 1.0e-12f ? total * (float) lag / running : 1.0f;
        }

        for (int lag = minLag; lag < top; ++lag)
        {
            if (diff[(size_t) lag] < 0.18f)
            {
                while (lag + 1 < top && diff[(size_t) lag + 1] < diff[(size_t) lag])
                    ++lag;

                found = lag;
                break;
            }
        }

        if (found < 0)
        {
            hz.store (0.0f);
            sure.store (0.0f);
            return;
        }

        double exact = (double) found;

        if (found > 1 && found + 1 <= top)
        {
            const double a = diff[(size_t) found - 1];
            const double b = diff[(size_t) found];
            const double c = diff[(size_t) found + 1];
            const double bend = a + c - 2.0 * b;

            if (std::abs (bend) > 1.0e-9)
                exact += 0.5 * (a - c) / bend;
        }

        hz.store ((float) (lowRate / juce::jmax (1.0, exact)));
        sure.store (juce::jlimit (0.0f, 1.0f, 1.0f - diff[(size_t) found]));
    }

    static constexpr int ringSize = 2048;
    double rate = 48000.0;
    double lowRate = 12000.0;
    int factor = 4;
    int minLag = 10;
    int maxLag = 200;
    int span = 400;
    std::vector<float> ring;
    std::vector<float> diff;
    int write = 0;
    int filled = 0;
    int gathered = 0;
    int sinceRead = 0;
    float sum = 0.0f;
    float smooth = 0.0f;
    float energy = 0.0f;
    std::atomic<float> hz { 0.0f };
    std::atomic<float> sure { 0.0f };
};

//==============================================================================
struct AutoTuneSettings
{
    bool on = false;
    int key = 0;
    int scale = 12;       // Chromatic until a key is chosen
    int customMask = 0xfff;
    bool followMidi = false; // use the MIDI tool's key and scale
    float speed = 0.1f;   // 0 is the hard robot snap, 1 is slow and natural
    float amount = 1.0f;  // how much of the tuned voice you hear
    float humanize = 0.2f; // lets long notes keep a little of their own movement
    int transpose = 0;    // semitones
    float inputDb = 0.0f;
    // The A the notes are measured from (the tuner's A). Not saved with the rest.
    float concertHz = 440.0f;

    juce::String pack() const
    {
        return juce::String (on ? 1 : 0) + "," + juce::String (key) + "," + juce::String (scale) + ","
             + juce::String (customMask) + "," + juce::String (followMidi ? 1 : 0) + ","
             + juce::String (speed, 4) + "," + juce::String (amount, 4) + "," + juce::String (humanize, 4) + ","
             + juce::String (transpose) + "," + juce::String (inputDb, 2);
    }

    void unpack (const juce::String& text)
    {
        const auto parts = juce::StringArray::fromTokens (text, ",", "");

        if (parts.size() < 10)
            return;

        on = parts[0].getIntValue() != 0;
        key = juce::jlimit (0, 11, parts[1].getIntValue());
        scale = juce::jlimit (0, midiScaleCount - 1, parts[2].getIntValue());
        customMask = parts[3].getIntValue() & 0xfff;
        followMidi = parts[4].getIntValue() != 0;
        speed = juce::jlimit (0.0f, 1.0f, parts[5].getFloatValue());
        amount = juce::jlimit (0.0f, 1.0f, parts[6].getFloatValue());
        humanize = juce::jlimit (0.0f, 1.0f, parts[7].getFloatValue());
        transpose = juce::jlimit (-12, 12, parts[8].getIntValue());
        inputDb = juce::jlimit (-12.0f, 24.0f, parts[9].getFloatValue());
    }
};

// Corrects a voice toward the nearest note of a key and scale.
class AutoTuneEngine
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        reader.prepare (rate);
        shifter.prepare (rate);
        reset();
    }

    void reset()
    {
        reader.reset();
        shifter.reset();
        correction = 0.0;
        wanted = 0.0;
        heldTarget = -1;
        heldFor = 0;
        voiced = 0.0f;
        heardNote.store (-1.0f);
        tunedNote.store (-1.0f);
    }

    // scale is the key and scale to tune to, already chosen by the caller.
    void process (const float* left, const float* right, float* outLeft, float* outRight, int num,
                  const AutoTuneSettings& settings, const MidiFxSettings& scale)
    {
        if (num <= 0 || left == nullptr || outLeft == nullptr)
            return;

        juce::ScopedNoDenormals noDenormals;
        const float gain = juce::Decibels::decibelsToGain (juce::jlimit (-12.0f, 24.0f, settings.inputDb));
        const double glide = settings.speed <= 0.001f ? 1.0
                           : 1.0 - std::exp (-1.0 / (rate * (0.002 + (double) settings.speed * 0.3)));
        const float amount = juce::jlimit (0.0f, 1.0f, settings.amount);
        const double transpose = (double) juce::jlimit (-12, 12, settings.transpose);

        for (int index = 0; index < num; ++index)
        {
            const float dry = (left[index] + (right != nullptr ? right[index] : left[index])) * 0.5f * gain;

            if (reader.push (dry))
                retarget (settings, scale);

            const double humanized = wanted * (1.0 - 0.6 * (double) settings.humanize * juce::jlimit (0.0, 1.0, (double) heldFor / (rate * 0.6)));
            correction += (humanized + transpose - correction) * glide;
            const double ratio = std::pow (2.0, correction / 12.0);
            const float tuned = shifter.process (dry, ratio, period * 2.2);
            const float sent = dry + (tuned - dry) * amount;
            outLeft[index] = sent;

            if (outRight != nullptr)
                outRight[index] = sent;

            ++heldFor;
        }
    }

    // The note heard and the note it is tuned to, as MIDI numbers with cents. -1 is silence.
    float heard() const { return heardNote.load(); }
    float tunedTo() const { return tunedNote.load(); }

private:
    void retarget (const AutoTuneSettings& settings, const MidiFxSettings& scale)
    {
        const float hz = reader.pitchHz();

        if (hz < 50.0f || hz > 1500.0f || reader.confidence() < 0.5f)
        {
            heardNote.store (-1.0f);
            tunedNote.store (-1.0f);
            // A breath or a consonant keeps the last correction instead of
            // snapping back, so word endings do not wobble.
            return;
        }

        period = juce::jlimit (0.006, 0.04, 1.0 / (double) hz);
        const double note = 69.0 + 12.0 * std::log2 ((double) hz / (double) juce::jlimit (400.0f, 480.0f, settings.concertHz));
        int target = (int) std::lround (note);

        MidiFxSettings tuning = scale;
        tuning.scaleOn = true;
        tuning.snap = 0;

        if (! tuning.inScale (target))
            target = tuning.snapNote (target);

        // Stay on the note it already chose until the voice is clearly past halfway.
        if (heldTarget >= 0 && target != heldTarget && std::abs (note - (double) heldTarget) < 0.62)
            target = heldTarget;

        if (target != heldTarget)
        {
            heldTarget = target;
            heldFor = 0;
        }

        wanted = (double) target - note;
        heardNote.store ((float) note);
        tunedNote.store ((float) target + (float) settings.transpose);
    }

    double rate = 48000.0;
    PitchReader reader;
    GrainShifter shifter;
    double correction = 0.0;
    double wanted = 0.0;
    double period = 0.008;
    int heldTarget = -1;
    int heldFor = 0;
    float voiced = 0.0f;
    std::atomic<float> heardNote { -1.0f };
    std::atomic<float> tunedNote { -1.0f };
};

//==============================================================================
inline constexpr int harmonyVoiceCount = 4;

struct HarmonyVoice
{
    bool on = false;
    float semis = 0.0f;  // -12 to +12. Scale steps instead while inKey is on.
    float pan = 0.0f;    // -1 left to 1 right
    float level = 0.8f;
};

struct HarmonySettings
{
    bool on = false;
    float mix = 0.6f;
    bool inKey = false;  // follow the MIDI tool's Scale: positions are scale steps
    float tone = 1.0f;   // 0 to 1: a low-pass on the voices, 1.5 kHz up to open
    float detune = 0.0f; // 0 to 1: the voices spread up to 25 cents apart, for a fuller blend
    float glide = 0.3f;  // 0 to 1: how long a voice takes to slide to a new interval, 5 to 305 ms
    HarmonyVoice voice[harmonyVoiceCount];

    HarmonySettings()
    {
        voice[0] = { true, 4.0f, -0.55f, 0.8f };
        voice[1] = { true, 7.0f, 0.55f, 0.8f };
        voice[2] = { false, 12.0f, 0.0f, 0.6f };
        voice[3] = { false, -12.0f, 0.0f, 0.6f };
    }

    bool active() const
    {
        if (! on || mix <= 0.0001f)
            return false;

        for (const auto& item : voice)
            if (item.on && item.level > 0.0001f)
                return true;

        return false;
    }

    bool isDefault() const
    {
        HarmonySettings fresh;
        return pack() == fresh.pack();
    }

    juce::String pack() const
    {
        juce::StringArray parts;
        parts.add (juce::String (on ? 1 : 0));
        parts.add (juce::String (mix, 4));
        parts.add (juce::String (inKey ? 1 : 0));

        for (const auto& item : voice)
        {
            parts.add (juce::String (item.on ? 1 : 0));
            parts.add (juce::String (item.semis, 2));
            parts.add (juce::String (item.pan, 3));
            parts.add (juce::String (item.level, 3));
        }

        parts.add (juce::String (tone, 3));
        parts.add (juce::String (detune, 3));
        parts.add (juce::String (glide, 3));
        return parts.joinIntoString (",");
    }

    void unpack (const juce::String& text)
    {
        const auto parts = juce::StringArray::fromTokens (text, ",", "");

        if (parts.size() < 3 + harmonyVoiceCount * 4)
            return;

        on = parts[0].getIntValue() != 0;
        mix = juce::jlimit (0.0f, 1.0f, parts[1].getFloatValue());
        inKey = parts[2].getIntValue() != 0;

        for (int index = 0; index < harmonyVoiceCount; ++index)
        {
            auto& item = voice[index];
            const int at = 3 + index * 4;
            item.on = parts[at].getIntValue() != 0;
            item.semis = juce::jlimit (-12.0f, 12.0f, parts[at + 1].getFloatValue());
            item.pan = juce::jlimit (-1.0f, 1.0f, parts[at + 2].getFloatValue());
            item.level = juce::jlimit (0.0f, 1.0f, parts[at + 3].getFloatValue());
        }

        // Saved before Tone, Detune, and Glide: open, together, and the old 30 ms slide.
        const int more = 3 + harmonyVoiceCount * 4;

        if (parts.size() >= more + 3)
        {
            tone = juce::jlimit (0.0f, 1.0f, parts[more].getFloatValue());
            detune = juce::jlimit (0.0f, 1.0f, parts[more + 1].getFloatValue());
            glide = juce::jlimit (0.0f, 1.0f, parts[more + 2].getFloatValue());
        }
        else
        {
            tone = 1.0f;
            detune = 0.0f;
            glide = 0.083f;
        }
    }
};

// The key and scale that "In key" harmonies follow: the MIDI tool's Scale.
// One copy for every Harmonizer, set from the message thread.
struct SharedHarmonyScale
{
    juce::SpinLock lock;
    MidiFxSettings scale;

    void set (const MidiFxSettings& next)
    {
        juce::SpinLock::ScopedLockType guard (lock);
        scale = next;
    }

    MidiFxSettings get()
    {
        juce::SpinLock::ScopedLockType guard (lock);
        return scale;
    }
};

inline SharedHarmonyScale& sharedHarmonyScale()
{
    static SharedHarmonyScale shared;
    return shared;
}

class HarmonyEngine
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        reader.prepare (rate);

        for (auto& shifter : shifters)
            shifter.prepare (rate);

        reset();
    }

    void reset()
    {
        reader.reset();

        for (auto& shifter : shifters)
            shifter.reset();

        for (auto& value : shift)
            value = 0.0;

        for (auto& value : smoothedPan)
            value = 0.0f;

        for (auto& value : toneState)
            value = 0.0f;

        heldNote = -1.0;
        grainSeconds = 0.035;
    }

    void process (juce::AudioBuffer<float>& buffer, int start, int num, const HarmonySettings& settings)
    {
        if (! settings.active() || num <= 0 || buffer.getNumChannels() <= 0 || rate < 1000.0)
            return;

        juce::ScopedNoDenormals noDenormals;
        const MidiFxSettings key = settings.inKey ? sharedHarmonyScale().get() : MidiFxSettings();
        const bool inKey = settings.inKey;
        const int channels = juce::jmin (2, buffer.getNumChannels());
        float* left = buffer.getWritePointer (0, start);
        float* right = channels > 1 ? buffer.getWritePointer (1, start) : nullptr;
        const float mix = juce::jlimit (0.0f, 1.0f, settings.mix);
        const double glide = 1.0 - std::exp (-1.0 / (rate * (0.005 + 0.3 * (double) juce::jlimit (0.0f, 1.0f, settings.glide))));
        // Detune: each voice a little off its interval, alternately up and down.
        static constexpr double spread[harmonyVoiceCount] = { 1.0, -1.0, 0.6, -0.6 };
        const double detuneSemis = 0.25 * (double) juce::jlimit (0.0f, 1.0f, settings.detune);
        // Tone: a gentle low-pass on the voices, which also softens the shifter's grain.
        const bool toned = settings.tone < 0.999f;
        const float tonePole = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi
                                                        * 1500.0 * std::pow (13.3, (double) juce::jlimit (0.0f, 1.0f, settings.tone)) / rate));

        for (int index = 0; index < num; ++index)
        {
            const float mono = right != nullptr ? 0.5f * (left[index] + right[index]) : left[index];

            // The note being played: for In key, and for the grain length. A grain a whole number
            // of the note's cycles long keeps the shifted voice in tune; a fixed 35 ms grain left
            // it up to 70 cents out, which made the harmony sound sour.
            history[(size_t) historyAt] = mono;
            historyAt = (historyAt + 1) & historyMask;

            if (reader.push (mono))
            {
                const float hz = reader.pitchHz();

                if (hz > 50.0f && hz < 1200.0f && reader.confidence() > 0.5f)
                {
                    heldNote = 69.0 + 12.0 * std::log2 ((double) hz / 440.0);
                    const double period = refinePeriod (rate / (double) hz);
                    // An even count: the shifter's two read heads sit half a grain apart, so half
                    // the grain has to be whole cycles too, or the heads cancel and detune.
                    const double cycles = 2.0 * juce::jmax (1.0, std::round (0.035 * rate / period * 0.5));
                    grainSeconds = cycles * period / rate;
                }
            }

            float addLeft = 0.0f;
            float addRight = 0.0f;

            for (int which = 0; which < harmonyVoiceCount; ++which)
            {
                const auto& item = settings.voice[which];

                if (! item.on || item.level <= 0.0001f)
                    continue;

                double semis = juce::jlimit (-12.0, 12.0, (double) item.semis);

                if (inKey && heldNote > 0.0)
                    semis = keyShift (key, heldNote, (int) std::lround (semis));

                semis += spread[which] * detuneSemis;
                shift[which] += (semis - shift[which]) * glide;
                float voiced = shifters[which].process (mono, std::pow (2.0, shift[which] / 12.0), grainSeconds);

                if (toned)
                {
                    toneState[which] += tonePole * (voiced - toneState[which]);
                    voiced = toneState[which];
                }
                smoothedPan[which] += (juce::jlimit (-1.0f, 1.0f, item.pan) - smoothedPan[which]) * 0.001f;
                const float angle = (smoothedPan[which] + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
                const float level = item.level * mix;
                addLeft += voiced * std::cos (angle) * level;
                addRight += voiced * std::sin (angle) * level;
            }

            if (right != nullptr)
            {
                left[index] += addLeft;
                right[index] += addRight;
            }
            else
            {
                left[index] += 0.7071f * (addLeft + addRight);
            }
        }
    }

private:
    // The reader works on a 12 kHz copy, so its cycle length can be a percent out, and over a
    // grain of many cycles that is enough to detune. The cycle is measured again here on the
    // full-rate sound, near the reader's guess, to a fraction of a sample.
    double refinePeriod (double guess) const
    {
        constexpr int span = 1024;
        const int low = juce::jmax (2, (int) std::floor (guess * 0.96));
        const int high = juce::jmin (historyMask - span - 2, (int) std::ceil (guess * 1.04));

        if (high <= low + 1)
            return guess;

        const auto at = [this] (int back) { return history[(size_t) ((historyAt - 1 - back) & historyMask)]; };
        std::vector<double> score ((size_t) (high - low + 1), 0.0);
        int best = -1;

        for (int lag = low; lag <= high; ++lag)
        {
            double cross = 0.0, energyA = 0.0, energyB = 0.0;

            for (int index = 0; index < span; ++index)
            {
                const double a = at (index);
                const double b = at (index + lag);
                cross += a * b;
                energyA += a * a;
                energyB += b * b;
            }

            const double value = cross / std::sqrt (juce::jmax (1.0e-12, energyA * energyB));
            score[(size_t) (lag - low)] = value;

            if (best < 0 || value > score[(size_t) (best - low)])
                best = lag;
        }

        if (score[(size_t) (best - low)] < 0.6)
            return guess;

        double shiftBy = 0.0;

        if (best > low && best < high)
        {
            const double before = score[(size_t) (best - 1 - low)];
            const double here = score[(size_t) (best - low)];
            const double after = score[(size_t) (best + 1 - low)];
            const double bend = before - 2.0 * here + after;

            if (std::abs (bend) > 1.0e-12)
                shiftBy = juce::jlimit (-0.5, 0.5, 0.5 * (before - after) / bend);
        }

        return (double) best + shiftBy;
    }

    // Moves "steps" scale degrees from the note being played and returns the
    // distance in semitones, so the harmony stays in key.
    static double keyShift (const MidiFxSettings& key, double heard, int steps)
    {
        MidiFxSettings scale = key;
        scale.scaleOn = true;
        scale.snap = 0;
        int root = (int) std::lround (heard);
        root = juce::jlimit (0, 127, scale.snapNote (root) < 0 ? root : scale.snapNote (root));
        int at = root;
        int moved = 0;
        const int direction = steps >= 0 ? 1 : -1;

        while (moved < std::abs (steps) && at > 0 && at < 127)
        {
            at += direction;

            if (scale.inScale (at))
                ++moved;
        }

        return (double) at - heard;
    }

    double rate = 48000.0;
    PitchReader reader;
    GrainShifter shifters[harmonyVoiceCount];
    double shift[harmonyVoiceCount] {};
    float toneState[harmonyVoiceCount] {};
    float smoothedPan[harmonyVoiceCount] {};
    double heldNote = -1.0;
    double grainSeconds = 0.035;
    // The last 8192 samples of the input, for measuring the cycle at full rate.
    static constexpr int historyMask = 8191;
    std::vector<float> history = std::vector<float> ((size_t) historyMask + 1, 0.0f);
    int historyAt = 0;
};
