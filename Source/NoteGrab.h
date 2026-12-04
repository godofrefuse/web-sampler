#pragma once

#include "MidiFx.h"
#include <JuceHeader.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

// Note Grabber: listens to a melodic sample and writes down its notes, then
// guesses the key and scale from them. Poly reads chords as well as single lines,
// Mono one line, and Chords names the chords of a full mix. Like any transcription
// it is a best guess: a busy mix, heavy effects, or drums make it less sure.
namespace NoteGrab
{
struct Note
{
    double start = 0.0;   // seconds
    double length = 0.0;  // seconds
    int pitch = 60;
    int velocity = 100;
};

struct KeyGuess
{
    int tonic = 0;
    bool minor = false;
    double score = 0.0;
};

// A chord found in Chords mode. root and bass are note names, 0 for C; bass is -1
// when the root is the lowest note.
struct Chord
{
    double start = 0.0;   // seconds
    double length = 0.0;  // seconds
    int root = 0;
    int quality = 0;      // into chordQualities
    int bass = -1;
};

struct ChordQuality
{
    const char* suffix;
    int mask;     // the notes counted up from the root, bit 0 the root
    float bias;   // the plainer chords win a close call
};

// The chords Chords mode tells apart. Sus2 and augmented are left out: each has the same
// notes as another chord on a different root.
inline constexpr ChordQuality chordQualities[] = {
    { "",     0b000010010001,  0.0f  },
    { "m",    0b000010001001,  0.0f  },
    { "7",    0b010010010001, -0.02f },
    { "maj7", 0b100010010001, -0.02f },
    { "m7",   0b010010001001, -0.02f },
    { "sus4", 0b000010100001, -0.04f },
    { "dim",  0b000001001001, -0.05f },
};

inline constexpr int chordQualityCount = (int) (sizeof (chordQualities) / sizeof (chordQualities[0]));

inline juce::String chordName (const Chord& chord)
{
    auto name = juce::String (midiKeyName (chord.root)) + chordQualities[chord.quality].suffix;

    if (chord.bass >= 0 && chord.bass != chord.root)
        name << "/" << midiKeyName (chord.bass);

    return name;
}

struct Result
{
    bool ok = false;
    juce::String message;
    std::vector<Note> notes;
    std::vector<Chord> chords;    // Chords mode only
    double chroma[12] {};         // how much each pitch class sounds, 0 to 1
    std::vector<KeyGuess> keys;   // best first
    int usedMask = 0;             // pitch classes heard, bit 0 is C
    int scaleIndex = -1;          // the closest scale in midiScale() for the best key
    double seconds = 0.0;
    double cents = 0.0;           // how far the sample's tuning sits from A440
    double bpm = 0.0;             // the sample's own tempo; 0 when it has no clear beat
};

inline juce::String keyText (const KeyGuess& key)
{
    return juce::String (midiKeyName (key.tonic)) + (key.minor ? " minor" : " major");
}

inline juce::String noteName (int pitch)
{
    return juce::String (midiKeyName (pitch)) + juce::String (pitch / 12 - 1);
}

// An in-place radix-2 complex FFT. size must be a power of two.
inline void fft (std::vector<float>& re, std::vector<float>& im)
{
    const int n = (int) re.size();

    for (int i = 1, j = 0; i < n; ++i)
    {
        int bit = n >> 1;

        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;

        j ^= bit;

        if (i < j)
        {
            std::swap (re[(size_t) i], re[(size_t) j]);
            std::swap (im[(size_t) i], im[(size_t) j]);
        }
    }

    for (int length = 2; length <= n; length <<= 1)
    {
        const double angle = -2.0 * juce::MathConstants<double>::pi / (double) length;
        const float wr = (float) std::cos (angle);
        const float wi = (float) std::sin (angle);

        for (int i = 0; i < n; i += length)
        {
            float cr = 1.0f, ci = 0.0f;

            for (int k = 0; k < length / 2; ++k)
            {
                const int a = i + k;
                const int b = a + length / 2;
                const float tr = re[(size_t) b] * cr - im[(size_t) b] * ci;
                const float ti = re[(size_t) b] * ci + im[(size_t) b] * cr;
                re[(size_t) b] = re[(size_t) a] - tr;
                im[(size_t) b] = im[(size_t) a] - ti;
                re[(size_t) a] += tr;
                im[(size_t) a] += ti;
                const float next = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = next;
            }
        }
    }
}

inline double correlate (const double* chroma, const double* profile, int shift)
{
    double meanA = 0.0, meanB = 0.0;

    for (int i = 0; i < 12; ++i)
    {
        meanA += chroma[i];
        meanB += profile[i];
    }

    meanA /= 12.0;
    meanB /= 12.0;
    double num = 0.0, ea = 0.0, eb = 0.0;

    for (int i = 0; i < 12; ++i)
    {
        const double a = chroma[i] - meanA;
        const double b = profile[(i - shift + 12) % 12] - meanB;
        num += a * b;
        ea += a * a;
        eb += b * b;
    }

    return ea > 1.0e-12 && eb > 1.0e-12 ? num / std::sqrt (ea * eb) : 0.0;
}

// The key from the notes: each pitch class weighted by how long and loud it sounds,
// matched against the Krumhansl-Kessler major and minor key profiles.
inline void guessKey (Result& result)
{
    for (auto& value : result.chroma)
        value = 0.0;

    for (const auto& note : result.notes)
        result.chroma[note.pitch % 12] += note.length * (0.3 + 0.7 * note.velocity / 127.0);

    double peak = 0.0;

    for (double value : result.chroma)
        peak = juce::jmax (peak, value);

    if (peak <= 0.0)
        return;

    result.usedMask = 0;

    for (int pc = 0; pc < 12; ++pc)
    {
        result.chroma[pc] /= peak;

        if (result.chroma[pc] >= 0.08)
            result.usedMask |= 1 << pc;
    }

    static const double major[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double minor[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    std::vector<KeyGuess> all;

    for (int tonic = 0; tonic < 12; ++tonic)
    {
        all.push_back ({ tonic, false, correlate (result.chroma, major, tonic) });
        all.push_back ({ tonic, true, correlate (result.chroma, minor, tonic) });
    }

    std::sort (all.begin(), all.end(), [] (const KeyGuess& a, const KeyGuess& b) { return a.score > b.score; });
    result.keys.assign (all.begin(), all.begin() + 3);

    // The closest named scale on the best key: covers the notes heard, with few extras.
    const auto& best = result.keys.front();
    double bestScore = -1.0e9;

    for (int index = 0; index < midiScaleCount - 2; ++index)
    {
        const int mask = midiScale (index).mask;
        double inside = 0.0, outside = 0.0;
        int unused = 0;

        for (int degree = 0; degree < 12; ++degree)
        {
            const double heard = result.chroma[(best.tonic + degree) % 12];
            const bool member = (mask & (1 << degree)) != 0;

            if (member)
            {
                inside += heard;

                if (heard < 0.08)
                    ++unused;
            }
            else
                outside += heard;
        }

        // A minor key leans to the minor scales and a major key to the major ones.
        const bool flatThird = (mask & (1 << 3)) != 0;
        const double modeFit = flatThird == best.minor ? 0.25 : 0.0;
        const double score = inside - 2.5 * outside - 0.12 * unused + modeFit;

        if (score > bestScore)
        {
            bestScore = score;
            result.scaleIndex = index;
        }
    }
}

inline std::vector<float> hannWindow (int size)
{
    std::vector<float> w ((size_t) size);

    for (int i = 0; i < size; ++i)
        w[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (size - 1));

    return w;
}

// The sound as one channel at about 22 kHz, up to ten minutes: plenty for pitch, and
// four times less work. length is how many samples there are; pad more zeros follow.
inline std::vector<float> mixDown (const juce::AudioBuffer<float>& audio, double rate, int pad, double& sr, int& length)
{
    const int channels = audio.getNumChannels();
    const int total = audio.getNumSamples();
    const int factor = juce::jmax (1, (int) std::floor (rate / 20000.0));
    sr = rate / factor;
    const int kept = juce::jmin (total, (int) (rate * 600.0));
    std::vector<float> mixed ((size_t) kept, 0.0f);

    for (int channel = 0; channel < channels; ++channel)
    {
        const float* data = audio.getReadPointer (channel);

        for (int i = 0; i < kept; ++i)
            mixed[(size_t) i] += data[i] / (float) channels;
    }

    if (factor > 1)
    {
        juce::IIRFilter first, second;
        const auto low = juce::IIRCoefficients::makeLowPass (rate, sr * 0.45);
        first.setCoefficients (low);
        second.setCoefficients (low);
        first.processSamples (mixed.data(), kept);
        second.processSamples (mixed.data(), kept);
    }

    length = kept / factor;
    std::vector<float> x ((size_t) juce::jmax (pad, length + pad), 0.0f);

    for (int i = 0; i < length; ++i)
        x[(size_t) i] = mixed[(size_t) (i * factor)];

    return x;
}

// Not every sample is tuned to A440: a pitched loop or an old record can sit a third
// of a semitone off, and then each note reads as two neighbouring keys. This finds the
// tuning, in cents, from the strongest peaks in the sound; 0 when there is no clear lean.
inline double estimateCents (const std::vector<float>& x, int length, double sr, const std::atomic<bool>& cancel)
{
    constexpr int fftSize = 4096;
    constexpr int hop = 256;
    const int frames = juce::jmax (1, (length - fftSize / 2) / hop + 1);
    const auto window = hannWindow (fftSize);
    std::vector<float> re ((size_t) fftSize), im ((size_t) fftSize), comp ((size_t) fftSize / 2);
    double sumCos = 0.0, sumSin = 0.0, weight = 0.0;
    const int every = juce::jmax (1, frames / 400);

    for (int frame = 0; frame < frames; frame += every)
    {
        if (cancel.load())
            return 0.0;

        for (int i = 0; i < fftSize; ++i)
        {
            const int at = frame * hop - fftSize / 2 + i;
            re[(size_t) i] = (at >= 0 && at < length ? x[(size_t) at] : 0.0f) * window[(size_t) i];
            im[(size_t) i] = 0.0f;
        }

        fft (re, im);
        float top = 0.0f;

        for (int bin = 0; bin < fftSize / 2; ++bin)
        {
            comp[(size_t) bin] = std::sqrt (re[(size_t) bin] * re[(size_t) bin] + im[(size_t) bin] * im[(size_t) bin]);
            top = juce::jmax (top, comp[(size_t) bin]);
        }

        const int firstBin = (int) std::ceil (100.0 / (sr / fftSize));

        for (int bin = juce::jmax (2, firstBin); bin < fftSize / 2 - 2; ++bin)
        {
            const float here = comp[(size_t) bin];

            if (here < top * 0.2f || here <= comp[(size_t) bin - 1] || here < comp[(size_t) bin + 1])
                continue;

            // The true peak lies between bins: a parabola through the three log levels finds it.
            const double a = std::log (comp[(size_t) bin - 1] + 1.0e-12);
            const double b = std::log (here + 1.0e-12);
            const double c = std::log (comp[(size_t) bin + 1] + 1.0e-12);
            const double bend = a - 2.0 * b + c;
            const double shift = bend < 0.0 ? juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / bend) : 0.0;
            const double cents = 1200.0 * std::log2 ((bin + shift) * sr / fftSize / 440.0);
            const double off = cents - 100.0 * std::round (cents / 100.0);
            const double angle = juce::MathConstants<double>::twoPi * off / 100.0;
            sumCos += here * std::cos (angle);
            sumSin += here * std::sin (angle);
            weight += here;
        }
    }

    // Only a clear lean counts; a sound with no steady pitch stays at A440.
    if (weight > 0.0 && std::sqrt (sumCos * sumCos + sumSin * sumSin) > 0.25 * weight)
        return std::atan2 (sumSin, sumCos) / juce::MathConstants<double>::twoPi * 100.0;

    return 0.0;
}

// The transcription. sensitivity is 0 to 1: higher keeps quieter notes. mono keeps
// only the strongest note at each moment, for a single line or a bass.
inline Result analyse (const juce::AudioBuffer<float>& audio, double rate, float sensitivity, bool mono,
                       const std::atomic<bool>& cancel)
{
    Result result;
    const int channels = audio.getNumChannels();
    const int total = audio.getNumSamples();

    if (channels <= 0 || rate < 4000.0 || total < (int) (rate * 0.1))
    {
        result.message = "That sample is too short to read.";
        return result;
    }

    // Two views of the spectrum. Low notes sit only a few hertz apart, so they are read
    // from a long window that tells them apart; higher notes from a shorter one that
    // keeps their timing sharp. A third, short window finds where notes start.
    constexpr int fftSize = 4096;
    constexpr int bigSize = 8192;
    constexpr int fluxSize = 1024;
    constexpr int hop = 256;
    constexpr int splitPitch = 48; // C3: below it, the long window
    double sr = 0.0;
    int length = 0;
    const auto x = mixDown (audio, rate, bigSize, sr, length);
    const int frames = juce::jmax (1, (length - fftSize / 2) / hop + 1);
    result.seconds = (double) total / rate;
    const auto window = hannWindow (fftSize);
    const auto bigWindow = hannWindow (bigSize);
    const auto fluxWindow = hannWindow (fluxSize);
    std::vector<float> re ((size_t) fftSize), im ((size_t) fftSize), comp ((size_t) fftSize / 2);
    result.cents = estimateCents (x, length, sr, cancel);

    if (cancel.load())
    {
        result.message = "Stopped.";
        return result;
    }

    // Candidate notes E1 to C7, each scored by its first eight harmonics.
    constexpr int lowPitch = 28;
    constexpr int highPitch = 96;
    constexpr int pitchCount = highPitch - lowPitch + 1;
    static constexpr int harmonics = 8;
    static constexpr int attackHarmonics = 4;
    int smallBin[pitchCount][harmonics];
    int bigBin[pitchCount][harmonics];
    int fluxBin[pitchCount][attackHarmonics];
    float harmonicWeight[harmonics];
    const double a4 = 440.0 * std::pow (2.0, result.cents / 1200.0);

    for (int h = 0; h < harmonics; ++h)
        harmonicWeight[h] = std::pow (0.84f, (float) h);

    for (int p = 0; p < pitchCount; ++p)
    {
        const double f0 = a4 * std::pow (2.0, (lowPitch + p - 69) / 12.0);

        for (int h = 0; h < harmonics; ++h)
        {
            const int small = (int) std::lround (f0 * (h + 1) / (sr / fftSize));
            const int big = (int) std::lround (f0 * (h + 1) / (sr / bigSize));
            smallBin[p][h] = small < fftSize / 2 - 3 ? small : -1;
            bigBin[p][h] = big < bigSize / 2 - 3 ? big : -1;
        }

        for (int h = 0; h < attackHarmonics; ++h)
        {
            const int bin = (int) std::lround (f0 * (h + 1) / (sr / fluxSize));
            fluxBin[p][h] = bin >= 1 && bin < fluxSize / 2 - 2 ? bin : -1;
        }
    }

    std::vector<float> activity ((size_t) frames * pitchCount, 0.0f);
    // How loud each pitch's own harmonics are in the short window, frame by frame. A key
    // played again shows here as a jump, even while the same pitch was already sounding.
    std::vector<float> pitchLevel ((size_t) frames * pitchCount, 0.0f);
    std::vector<float> fluxMag ((size_t) fluxSize / 2, 0.0f);
    std::vector<float> firstPick ((size_t) frames, 0.0f);
    std::vector<float> energy ((size_t) frames, 0.0f);
    std::vector<float> bigRe ((size_t) bigSize), bigIm ((size_t) bigSize), bigComp ((size_t) bigSize / 2);
    std::vector<float> fluxRe ((size_t) fluxSize), fluxIm ((size_t) fluxSize);
    const int maxPicks = mono ? 1 : 6;
    // A tone shows about the square root of twice as strong in a window twice as long.
    const float bigScale = 1.0f / std::sqrt (2.0f);

    // A view of the spectrum and its bins, so scoring and taking out work on either.
    struct View
    {
        std::vector<float>* comp;
        int (*bins)[harmonics];
        int size;
    };

    const View smallView { &comp, smallBin, fftSize / 2 };
    const View bigView { &bigComp, bigBin, bigSize / 2 };

    const auto peakAt = [] (const View& view, int bin)
    {
        const auto& c = *view.comp;
        return juce::jmax (c[(size_t) bin - 1], c[(size_t) bin], c[(size_t) bin + 1]);
    };

    // Takes a picked note out of a view: only as much of each harmonic as the note
    // itself would have, judged from its neighbouring harmonics (a real note's
    // harmonics change smoothly). Whatever is left belongs to the other notes of a chord.
    const auto takeOut = [&] (const View& view, int p)
    {
        float amplitude[harmonics] {};
        int count = 0;

        for (int h = 0; h < harmonics && view.bins[p][h] >= 1; ++h, ++count)
            amplitude[h] = peakAt (view, view.bins[p][h]);

        static const float spread[] = { 1.0f, 0.8f, 0.4f };

        for (int h = 0; h < count; ++h)
        {
            const float before = h > 0 ? amplitude[h - 1] : amplitude[h];
            const float after = h + 1 < count ? amplitude[h + 1] : amplitude[h];
            const float own = juce::jmin (amplitude[h], (before + amplitude[h] + after) / 3.0f);
            const int bin = view.bins[p][h];

            for (int offset = -2; offset <= 2; ++offset)
            {
                const int at = bin + offset;

                if (at < 0 || at >= view.size)
                    continue;

                auto& value = (*view.comp)[(size_t) at];
                value = juce::jmax (0.0f, value - own * spread[std::abs (offset)]);
            }
        }
    };

    for (int frame = 0; frame < frames; ++frame)
    {
        if ((frame & 63) == 0 && cancel.load())
        {
            result.message = "Stopped.";
            return result;
        }

        // Each frame is centred on frame * hop, so a frame's time is that point.
        const int centre = frame * hop;
        double frameEnergy = 0.0;

        for (int i = 0; i < fftSize; ++i)
        {
            const int at = centre - fftSize / 2 + i;
            const float sample = at >= 0 && at < length ? x[(size_t) at] : 0.0f;
            re[(size_t) i] = sample * window[(size_t) i];
            im[(size_t) i] = 0.0f;
            frameEnergy += (double) sample * sample;
        }

        energy[(size_t) frame] = (float) frameEnergy;
        fft (re, im);

        for (int bin = 0; bin < fftSize / 2; ++bin)
            comp[(size_t) bin] = std::sqrt (std::sqrt (re[(size_t) bin] * re[(size_t) bin] + im[(size_t) bin] * im[(size_t) bin]));

        for (int i = 0; i < bigSize; ++i)
        {
            const int at = centre - bigSize / 2 + i;
            bigRe[(size_t) i] = (at >= 0 && at < length ? x[(size_t) at] : 0.0f) * bigWindow[(size_t) i];
            bigIm[(size_t) i] = 0.0f;
        }

        fft (bigRe, bigIm);

        for (int bin = 0; bin < bigSize / 2; ++bin)
            bigComp[(size_t) bin] = bigScale * std::sqrt (std::sqrt (bigRe[(size_t) bin] * bigRe[(size_t) bin] + bigIm[(size_t) bin] * bigIm[(size_t) bin]));

        // A short window, so each pitch's attack is sharp in time.
        for (int i = 0; i < fluxSize; ++i)
        {
            const int at = centre - fluxSize / 2 + i;
            fluxRe[(size_t) i] = (at >= 0 && at < length ? x[(size_t) at] : 0.0f) * fluxWindow[(size_t) i];
            fluxIm[(size_t) i] = 0.0f;
        }

        fft (fluxRe, fluxIm);

        for (int bin = 1; bin < fluxSize / 2; ++bin)
            fluxMag[(size_t) bin] = std::sqrt (fluxRe[(size_t) bin] * fluxRe[(size_t) bin] + fluxIm[(size_t) bin] * fluxIm[(size_t) bin]);

        for (int p = 0; p < pitchCount; ++p)
        {
            float level = 0.0f;

            for (int h = 0; h < attackHarmonics && fluxBin[p][h] >= 1; ++h)
            {
                const auto bin = (size_t) fluxBin[p][h];
                level += juce::jmax (fluxMag[bin - 1], fluxMag[bin], fluxMag[bin + 1]);
            }

            pitchLevel[(size_t) frame * pitchCount + p] = level;
        }

        // Pick the strongest note, take its share of each harmonic out, and look again.
        // A note is picked once: a pure tone like a sine or a flute leaves some of itself
        // behind, and a second, weaker pick of it would overwrite the first.
        float strongest = 0.0f;
        bool picked[pitchCount] {};

        for (int pick = 0; pick < maxPicks; ++pick)
        {
            int bestPitch = -1;
            float bestScore = 0.0f;

            for (int p = 0; p < pitchCount; ++p)
            {
                if (picked[p])
                    continue;

                const auto& view = lowPitch + p < splitPitch ? bigView : smallView;
                float score = 0.0f;
                float loudestHarmonic = 0.0f;
                float fundamental = 0.0f;

                for (int h = 0; h < harmonics; ++h)
                {
                    const int bin = view.bins[p][h];

                    if (bin < 1)
                        break;

                    const float peak = peakAt (view, bin);
                    score += harmonicWeight[h] * peak;
                    loudestHarmonic = juce::jmax (loudestHarmonic, peak);

                    if (h == 0)
                        fundamental = peak;
                }

                // A note an octave under the real one shares its harmonics. Without its
                // own fundamental it is most likely not there.
                if (fundamental < 0.25f * loudestHarmonic)
                    score *= 0.35f;

                if (score > bestScore)
                {
                    bestScore = score;
                    bestPitch = p;
                }
            }

            if (bestPitch < 0 || (pick > 0 && bestScore < strongest * 0.32f))
                break;

            if (pick == 0)
            {
                strongest = bestScore;
                firstPick[(size_t) frame] = bestScore;
            }

            activity[(size_t) frame * pitchCount + bestPitch] = bestScore;
            picked[bestPitch] = true;
            takeOut (smallView, bestPitch);
            takeOut (bigView, bestPitch);
        }
    }

    // Leave out near-silent frames, then keep picks above a level set by Sensitivity.
    float loudest = 0.0f;

    for (float value : energy)
        loudest = juce::jmax (loudest, value);

    std::vector<float> loudPicks;

    for (int frame = 0; frame < frames; ++frame)
        if (energy[(size_t) frame] > loudest * 1.0e-5f && firstPick[(size_t) frame] > 0.0f)
            loudPicks.push_back (firstPick[(size_t) frame]);

    if (loudPicks.empty() || loudest <= 0.0f)
    {
        result.message = "No notes found. Try a sample with a clear melody or chords.";
        return result;
    }

    std::sort (loudPicks.begin(), loudPicks.end());
    const float reference = loudPicks[(size_t) ((loudPicks.size() - 1) * 95 / 100)];
    const float floor = reference * juce::jmap (juce::jlimit (0.0f, 1.0f, sensitivity), 0.55f, 0.12f);

    for (int frame = 0; frame < frames; ++frame)
        for (int p = 0; p < pitchCount; ++p)
        {
            auto& value = activity[(size_t) frame * pitchCount + p];

            if (value < floor || energy[(size_t) frame] <= loudest * 1.0e-5f)
                value = 0.0f;
        }

    // Each pitch smoothed over three frames: a chord note that drops out for one frame
    // stays one note, and a one-frame flicker is not a note.
    {
        std::vector<float> smoothed (activity.size(), 0.0f);

        for (int frame = 0; frame < frames; ++frame)
            for (int p = 0; p < pitchCount; ++p)
            {
                const float now = activity[(size_t) frame * pitchCount + p];
                const float before = frame > 0 ? activity[(size_t) (frame - 1) * pitchCount + p] : now;
                const float after = frame + 1 < frames ? activity[(size_t) (frame + 1) * pitchCount + p] : now;
                smoothed[(size_t) frame * pitchCount + p] = juce::jmax (juce::jmin (before, now), juce::jmin (juce::jmax (before, now), after));
            }

        activity = std::move (smoothed);
    }

    // A pitch an octave or a twelfth above a louder one is usually its harmonic.
    for (int frame = 0; frame < frames; ++frame)
    {
        float* row = activity.data() + (size_t) frame * pitchCount;

        for (int p = 0; p < pitchCount; ++p)
        {
            if (row[p] <= 0.0f)
                continue;

            for (int up : { 12, 19, 24 })
                if (p + up < pitchCount && row[p + up] > 0.0f && row[p + up] < row[p] * 0.55f)
                    row[p + up] = 0.0f;
        }
    }

    // Follow each pitch through time. Short gaps are bridged, a fresh attack starts a
    // new note, and blips under about 50 ms are dropped.
    const double frameSeconds = hop / sr;
    const int minFrames = juce::jmax (2, (int) std::ceil (0.05 / frameSeconds));
    constexpr int bridge = 2;
    // Two short windows this many frames apart do not overlap.
    constexpr int span = fluxSize / hop;
    float strongestNote = 0.0f, loudestLevel = 0.0f;

    for (float value : activity)
        strongestNote = juce::jmax (strongestNote, value);

    for (float value : pitchLevel)
        loudestLevel = juce::jmax (loudestLevel, value);

    const auto levelAt = [&] (int frame, int p)
    {
        return frame >= 0 && frame < frames ? pitchLevel[(size_t) frame * pitchCount + p] : 0.0f;
    };

    // How much a pitch's own harmonics grew since the window before.
    const auto jump = [&] (int frame, int p) { return juce::jmax (0.0f, levelAt (frame, p) - levelAt (frame - span, p)); };

    // A key struck again: its harmonics jump by at least a third, at the top of the jump,
    // and climb past anything the pitch reached in the quarter second before. A tremolo
    // or a vibrato swells and dips too, but only ever back to where it was.
    const int lookBack = (int) std::ceil (0.25 / (hop / sr));

    const auto isAttack = [&] (int frame, int p)
    {
        const float now = jump (frame, p);
        const float level = levelAt (frame, p);

        if (now <= 0.3f * level || level <= loudestLevel * 0.01f || now < jump (frame - 1, p) || now <= jump (frame + 1, p))
            return false;

        float before = 0.0f;

        for (int back = frame - span - lookBack; back <= frame - span; ++back)
            before = juce::jmax (before, levelAt (back, p));

        return level > before * 1.15f;
    };

    // The frame in a range where the pitch's harmonics climb fastest: its attack.
    const auto steepest = [&] (int from, int to, int p)
    {
        int best = -1;
        float most = 0.0f;

        for (int frame = juce::jmax (1, from); frame <= juce::jmin (frames - 1, to); ++frame)
        {
            const float climb = levelAt (frame, p) - levelAt (frame - 1, p);

            if (climb > most)
            {
                most = climb;
                best = frame;
            }
        }

        return best;
    };

    for (int p = 0; p < pitchCount; ++p)
    {
        // A note shows up as soon as the edge of its window reaches it, so its attack can
        // lie up to half a window later. The start moves onto that attack, and the end
        // comes in by about as much as the window carries the sound past its release.
        const int lead = (lowPitch + p < splitPitch ? bigSize : fftSize) / 2 / hop;
        const int tail = lead / 2;
        int start = -1;
        int lastOn = -1;
        float peak = 0.0f;

        const auto finish = [&] (int endFrame)
        {
            endFrame -= tail;

            if (start >= 0 && endFrame - start >= minFrames)
            {
                Note note;
                note.pitch = lowPitch + p;
                note.start = start * frameSeconds;
                note.length = (endFrame - start) * frameSeconds;
                note.velocity = juce::jlimit (1, 127, (int) std::lround (30.0 + 97.0 * std::sqrt (peak / juce::jmax (1.0e-9f, strongestNote))));
                result.notes.push_back (note);
            }

            start = -1;
            peak = 0.0f;
        };

        for (int frame = 0; frame < frames; ++frame)
        {
            const float value = activity[(size_t) frame * pitchCount + p];

            if (value > 0.0f)
            {
                if (start < 0)
                {
                    const int attack = steepest (frame - 2, frame + lead + 2, p);
                    start = attack >= 0 ? attack : frame;
                }
                // The same key played again while it still sounds.
                else if (frame > start + minFrames && isAttack (frame, p))
                {
                    const int attack = steepest (frame - span, frame, p);

                    if (attack > start + minFrames)
                    {
                        finish (attack + tail);
                        start = attack;
                    }
                }

                lastOn = frame;
                peak = juce::jmax (peak, value);
            }
            else if (start >= 0 && frame - lastOn > bridge)
            {
                finish (lastOn + 1);
            }
        }

        if (start >= 0)
            finish (lastOn + 1);
    }

    // In Poly, the burst at the start of a note lights up stray pitches for a few frames.
    // A note shorter than about 90 ms stays only if it is clearly played.
    if (! mono)
        result.notes.erase (std::remove_if (result.notes.begin(), result.notes.end(), [] (const Note& note)
        {
            return note.length < 0.09 && note.velocity < 85;
        }), result.notes.end());

    std::sort (result.notes.begin(), result.notes.end(), [] (const Note& a, const Note& b)
    {
        return a.start != b.start ? a.start < b.start : a.pitch < b.pitch;
    });

    if (result.notes.empty())
    {
        result.message = "No notes found. Raise Sensitivity, or try a sample with a clearer melody.";
        return result;
    }

    guessKey (result);
    result.ok = true;
    result.message = juce::String ((int) result.notes.size()) + " notes found.";
    return result;
}

// Chords mode: names the chord at each moment rather than writing down every note, so
// it holds up on a full mix. Each frame's notes are folded into the twelve note names
// and matched against the chord shapes; a path through the frames then keeps a chord
// until another fits clearly better for a while. sensitivity is 0 to 1: higher follows
// quicker changes. The notes returned are each chord as a block, with its bass under it.
inline Result analyseChords (const juce::AudioBuffer<float>& audio, double rate, float sensitivity,
                             const std::atomic<bool>& cancel)
{
    Result result;
    const int total = audio.getNumSamples();

    if (audio.getNumChannels() <= 0 || rate < 4000.0 || total < (int) (rate * 0.1))
    {
        result.message = "That sample is too short to read.";
        return result;
    }

    // A long window, so low notes a few hertz apart stay apart; a frame every 90 ms or so.
    constexpr int fftSize = 8192;
    constexpr int hop = 2048;
    double sr = 0.0;
    int length = 0;
    const auto x = mixDown (audio, rate, fftSize, sr, length);
    result.seconds = (double) total / rate;
    result.cents = estimateCents (x, length, sr, cancel);

    if (cancel.load())
    {
        result.message = "Stopped.";
        return result;
    }

    const int frames = juce::jmax (1, length / hop + 1);
    const double frameSeconds = hop / sr;
    const auto window = hannWindow (fftSize);
    std::vector<float> re ((size_t) fftSize), im ((size_t) fftSize), mag ((size_t) fftSize / 2);

    // Notes E1 to C7. Each note reads the strongest peak within its own semitone, so
    // the spread of a loud note's peak does not light up its neighbours.
    constexpr int lowPitch = 28;
    constexpr int highPitch = 96;
    constexpr int pitchCount = highPitch - lowPitch + 1;
    constexpr int bassTop = 52;     // E3: the bass is read below here
    constexpr int trebleLow = 40;   // E2: the chord is read above here
    const double a4 = 440.0 * std::pow (2.0, result.cents / 1200.0);
    const double binHz = sr / fftSize;
    int binLow[pitchCount], binHigh[pitchCount];

    for (int p = 0; p < pitchCount; ++p)
    {
        const double f = a4 * std::pow (2.0, (lowPitch + p - 69) / 12.0);
        binLow[p] = juce::jmax (1, (int) std::ceil (f * std::pow (2.0, -0.5 / 12.0) / binHz));
        binHigh[p] = juce::jmin (fftSize / 2 - 2, (int) std::floor (f * std::pow (2.0, 0.5 / 12.0) / binHz));
    }

    std::vector<float> chroma ((size_t) frames * 12, 0.0f);
    std::vector<int> lowest ((size_t) frames, -1);
    std::vector<float> energy ((size_t) frames, 0.0f);
    float salience[pitchCount];

    for (int frame = 0; frame < frames; ++frame)
    {
        if ((frame & 31) == 0 && cancel.load())
        {
            result.message = "Stopped.";
            return result;
        }

        const int centre = frame * hop;
        double frameEnergy = 0.0;

        for (int i = 0; i < fftSize; ++i)
        {
            const int at = centre - fftSize / 2 + i;
            const float sample = at >= 0 && at < length ? x[(size_t) at] : 0.0f;
            re[(size_t) i] = sample * window[(size_t) i];
            im[(size_t) i] = 0.0f;
            frameEnergy += (double) sample * sample;
        }

        energy[(size_t) frame] = (float) frameEnergy;
        fft (re, im);

        for (int bin = 0; bin < fftSize / 2; ++bin)
            mag[(size_t) bin] = std::sqrt (std::sqrt (re[(size_t) bin] * re[(size_t) bin] + im[(size_t) bin] * im[(size_t) bin]));

        for (int p = 0; p < pitchCount; ++p)
        {
            float best = 0.0f;

            for (int bin = binLow[p]; bin <= binHigh[p]; ++bin)
                if (mag[(size_t) bin] >= mag[(size_t) bin - 1] && mag[(size_t) bin] >= mag[(size_t) bin + 1])
                    best = juce::jmax (best, mag[(size_t) bin]);

            salience[p] = best;
        }

        // A note's own harmonics land an octave, a twelfth, two octaves, and a seventeenth
        // up, where they read as its fifth and third. Low to high, each note takes its
        // likely share off the notes above it.
        for (int p = 0; p < pitchCount; ++p)
        {
            static const int ups[] = { 12, 19, 24, 28, 31 };
            static const float shares[] = { 0.5f, 0.45f, 0.35f, 0.3f, 0.25f };

            for (int k = 0; k < 5; ++k)
                if (p + ups[k] < pitchCount)
                    salience[p + ups[k]] = juce::jmax (0.0f, salience[p + ups[k]] - shares[k] * salience[p]);
        }

        // The bass: the lowest clear note under E3, when there is one as strong as a
        // good part of the chord above it.
        float bassPeak = 0.0f, treblePeak = 0.0f;

        for (int p = 0; p < pitchCount; ++p)
        {
            auto& peak = p + lowPitch <= bassTop ? bassPeak : treblePeak;
            peak = juce::jmax (peak, salience[p]);
        }

        for (int p = 0; p + lowPitch <= bassTop; ++p)
            if (bassPeak > 0.3f * treblePeak && salience[p] >= 0.5f * bassPeak)
            {
                lowest[(size_t) frame] = (lowPitch + p) % 12;
                break;
            }

        for (int p = trebleLow - lowPitch; p < pitchCount; ++p)
            chroma[(size_t) frame * 12 + (size_t) ((lowPitch + p) % 12)] += salience[p] * (lowPitch + p > 84 ? 0.5f : 1.0f);
    }

    float loudest = 0.0f;

    for (float value : energy)
        loudest = juce::jmax (loudest, value);

    if (loudest <= 0.0f)
    {
        result.message = "No chords found. Try a sample with clear harmony.";
        return result;
    }

    // Each frame's notes as a unit vector, smoothed over its neighbours; quiet frames hold none.
    std::vector<bool> quiet ((size_t) frames, false);
    std::vector<float> unit ((size_t) frames * 12, 0.0f);
    double overall[12] {};

    for (int frame = 0; frame < frames; ++frame)
    {
        quiet[(size_t) frame] = energy[(size_t) frame] < loudest * 1.0e-4f;

        if (quiet[(size_t) frame])
            continue;

        float sum[12] {};

        for (int near = juce::jmax (0, frame - 1); near <= juce::jmin (frames - 1, frame + 1); ++near)
            for (int pc = 0; pc < 12; ++pc)
                sum[pc] += chroma[(size_t) near * 12 + (size_t) pc] * (near == frame ? 1.0f : 0.5f);

        float norm = 0.0f;

        for (float value : sum)
            norm += value * value;

        norm = std::sqrt (norm);

        if (norm <= 1.0e-9f)
        {
            quiet[(size_t) frame] = true;
            continue;
        }

        for (int pc = 0; pc < 12; ++pc)
        {
            unit[(size_t) frame * 12 + (size_t) pc] = sum[pc] / norm;
            overall[pc] += sum[pc] / norm;
        }
    }

    // The key from all of it. Chords that stay in the key win a close call.
    static const double majorProfile[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double minorProfile[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    int keyMask = 0xfff;
    {
        double bestScore = 0.5;   // a weak fit leaves every chord equal

        for (int tonic = 0; tonic < 12; ++tonic)
            for (bool minorKey : { false, true })
            {
                const double score = correlate (overall, minorKey ? minorProfile : majorProfile, tonic);

                if (score > bestScore)
                {
                    bestScore = score;
                    // Major, or natural minor with the raised seventh for its major V.
                    const int scale = minorKey ? 0b110110101101 : 0b101010110101;
                    keyMask = ((scale << tonic) | (scale >> (12 - tonic))) & 0xfff;
                }
            }
    }

    // Every chord as a unit vector over the twelve notes; the seventh counts a little less.
    const int states = 12 * chordQualityCount + 1;   // the last is no chord
    const int none = states - 1;
    std::vector<float> shape ((size_t) states * 12, 0.0f);
    std::vector<float> prior ((size_t) states, 0.0f);
    std::vector<int> toneMask ((size_t) states, 0);

    for (int q = 0; q < chordQualityCount; ++q)
        for (int root = 0; root < 12; ++root)
        {
            const int state = q * 12 + root;
            const int mask = chordQualities[q].mask;
            float norm = 0.0f;

            for (int step = 0; step < 12; ++step)
                if ((mask & (1 << step)) != 0)
                {
                    const float weight = step >= 10 ? 0.8f : 1.0f;
                    shape[(size_t) state * 12 + (size_t) ((root + step) % 12)] = weight;
                    norm += weight * weight;
                    toneMask[(size_t) state] |= 1 << ((root + step) % 12);
                }

            norm = std::sqrt (norm);

            for (int pc = 0; pc < 12; ++pc)
                shape[(size_t) state * 12 + (size_t) pc] /= norm;

            prior[(size_t) state] = chordQualities[q].bias
                                  + ((toneMask[(size_t) state] & ~keyMask) == 0 ? 0.03f : 0.0f);
        }

    // How well each chord fits each frame, then the best path through the frames: a
    // change costs switchCost, so a chord holds until another fits clearly better.
    // Below this fit a frame is no chord: drums, noise, or one bare note. Higher Sensitivity
    // names more of them.
    const float noChord = juce::jmap (juce::jlimit (0.0f, 1.0f, sensitivity), 0.85f, 0.65f);
    const float switchCost = juce::jmap (juce::jlimit (0.0f, 1.0f, sensitivity), 0.9f, 0.2f);
    std::vector<float> fit ((size_t) states);
    std::vector<float> path ((size_t) states, 0.0f), next ((size_t) states);
    std::vector<short> back ((size_t) frames * (size_t) states, 0);

    for (int frame = 0; frame < frames; ++frame)
    {
        const float* heard = unit.data() + (size_t) frame * 12;
        const int bass = lowest[(size_t) frame];

        for (int state = 0; state < none; ++state)
        {
            if (quiet[(size_t) frame])
            {
                fit[(size_t) state] = 0.0f;
                continue;
            }

            float dot = 0.0f;

            for (int pc = 0; pc < 12; ++pc)
                dot += heard[pc] * shape[(size_t) state * 12 + (size_t) pc];

            // The bass on the root is the commonest way to play a chord.
            fit[(size_t) state] = dot + prior[(size_t) state] + (bass == state % 12 ? 0.04f : 0.0f);
        }

        fit[(size_t) none] = quiet[(size_t) frame] ? 1.0f : noChord;
        int bestPrevious = 0;

        for (int state = 1; state < states; ++state)
            if (path[(size_t) state] > path[(size_t) bestPrevious])
                bestPrevious = state;

        for (int state = 0; state < states; ++state)
        {
            const float stay = path[(size_t) state];
            const float move = path[(size_t) bestPrevious] - switchCost;
            const bool stays = frame == 0 || stay >= move;
            next[(size_t) state] = (stays ? stay : move) + fit[(size_t) state];
            back[(size_t) frame * (size_t) states + (size_t) state] = (short) (stays ? state : bestPrevious);
        }

        std::swap (path, next);
    }

    std::vector<int> chosen ((size_t) frames, none);
    {
        int state = 0;

        for (int candidate = 1; candidate < states; ++candidate)
            if (path[(size_t) candidate] > path[(size_t) state])
                state = candidate;

        for (int frame = frames - 1; frame >= 0; --frame)
        {
            chosen[(size_t) frame] = state;
            state = back[(size_t) frame * (size_t) states + (size_t) state];
        }
    }

    // Runs of one chord become chords. A frame is centred on its time, so a run starts
    // half a frame before its first frame.
    float loudestRun = 0.0f;
    std::vector<std::pair<Chord, float>> runs;

    for (int frame = 0; frame < frames;)
    {
        const int state = chosen[(size_t) frame];
        int end = frame;
        double runEnergy = 0.0;
        int bassCount[12] {};
        int bassFrames = 0;

        while (end < frames && chosen[(size_t) end] == state)
        {
            runEnergy += energy[(size_t) end];

            if (lowest[(size_t) end] >= 0)
            {
                ++bassCount[lowest[(size_t) end]];
                ++bassFrames;
            }

            ++end;
        }

        const double start = juce::jmax (0.0, (frame - 0.5) * frameSeconds);
        const double stop = juce::jmin (result.seconds, (end - 0.5) * frameSeconds);

        if (state != none && stop - start >= 0.15)
        {
            Chord chord;
            chord.start = start;
            chord.length = stop - start;
            chord.root = state % 12;
            chord.quality = state / 12;
            // A chord tone under it most of the time, other than the root, is an inversion.
            const int commonest = (int) (std::max_element (bassCount, bassCount + 12) - bassCount);

            if (bassFrames > 0 && bassCount[commonest] * 2 > bassFrames && commonest != chord.root
                && (toneMask[(size_t) state] & (1 << commonest)) != 0)
                chord.bass = commonest;

            const float level = (float) std::sqrt (runEnergy / (end - frame));
            loudestRun = juce::jmax (loudestRun, level);
            runs.push_back ({ chord, level });
        }

        frame = end;
    }

    // A long window hears a new chord coming early, more so when the old one is fading,
    // so each change moves onto the sharpest attack within a quarter second of it.
    {
        constexpr int shortSize = 1024;
        constexpr int shortHop = 256;
        const auto shortWindow = hannWindow (shortSize);
        std::vector<float> shortRe ((size_t) shortSize), shortIm ((size_t) shortSize), before ((size_t) shortSize / 2);
        const int topBin = juce::jmin (shortSize / 2, (int) (5000.0 / (sr / shortSize)));

        const auto spectrum = [&] (int centre, std::vector<float>& into)
        {
            for (int i = 0; i < shortSize; ++i)
            {
                const int at = centre - shortSize / 2 + i;
                shortRe[(size_t) i] = (at >= 0 && at < length ? x[(size_t) at] : 0.0f) * shortWindow[(size_t) i];
                shortIm[(size_t) i] = 0.0f;
            }

            fft (shortRe, shortIm);

            for (int bin = 1; bin < topBin; ++bin)
                into[(size_t) bin] = std::log1p (std::sqrt (shortRe[(size_t) bin] * shortRe[(size_t) bin] + shortIm[(size_t) bin] * shortIm[(size_t) bin]));
        };

        const auto snap = [&] (double seconds)
        {
            const int from = juce::jmax (shortHop, (int) ((seconds - 0.25) * sr));
            const int to = juce::jmin (length, (int) ((seconds + 0.25) * sr));
            std::vector<float> now ((size_t) shortSize / 2, 0.0f);
            spectrum (from - shortHop, before);
            double best = seconds;
            float most = 0.0f;

            for (int centre = from; centre <= to; centre += shortHop)
            {
                spectrum (centre, now);
                float rise = 0.0f;

                for (int bin = 1; bin < topBin; ++bin)
                    rise += juce::jmax (0.0f, now[(size_t) bin] - before[(size_t) bin]);

                if (rise > most)
                {
                    most = rise;
                    best = (centre - shortHop / 2) / sr;   // the attack falls between the two windows
                }

                std::swap (before, now);
            }

            return best;
        };

        for (size_t index = 0; index < runs.size(); ++index)
        {
            auto& chord = runs[index].first;
            const double end = chord.start + chord.length;
            const double moved = juce::jmax (0.0, snap (chord.start));

            if (index > 0)
            {
                auto& previous = runs[index - 1].first;

                if (std::abs (previous.start + previous.length - chord.start) < 1.0e-6)
                {
                    if (moved - previous.start < 0.1)
                        continue;

                    previous.length = moved - previous.start;
                }
            }

            if (end - moved >= 0.1)
            {
                chord.start = moved;
                chord.length = end - moved;
            }
        }
    }

    // Each chord as a block: the bass in the octave below C3, and the chord close
    // above G3. Louder chords play harder.
    for (const auto& [chord, level] : runs)
    {
        result.chords.push_back (chord);
        const int velocity = juce::jlimit (1, 127, (int) std::lround (55.0 + 55.0 * std::sqrt (level / juce::jmax (1.0e-9f, loudestRun))));
        const int bass = chord.bass >= 0 ? chord.bass : chord.root;
        result.notes.push_back ({ chord.start, chord.length, 36 + bass, velocity });

        for (int step = 0; step < 12; ++step)
            if ((chordQualities[chord.quality].mask & (1 << step)) != 0)
            {
                const int pc = (chord.root + step) % 12;
                result.notes.push_back ({ chord.start, chord.length, 55 + (pc - 55 % 12 + 12) % 12, velocity });
            }
    }

    std::sort (result.notes.begin(), result.notes.end(), [] (const Note& a, const Note& b)
    {
        return a.start != b.start ? a.start < b.start : a.pitch < b.pitch;
    });

    if (result.chords.empty())
    {
        result.message = "No chords found. Raise Sensitivity, or try a sample with clearer harmony.";
        return result;
    }

    guessKey (result);
    result.ok = true;
    result.message = juce::String ((int) result.chords.size()) + (result.chords.size() == 1 ? " chord found." : " chords found.");
    return result;
}

// The note a one-note sample plays, for the Sampler's Root: the note that sounds longest
// and loudest in its first few seconds, and the sample's tuning in cents. False for drums,
// noise, or a sample that moves between notes, where no one note holds most of it.
inline bool findRoot (const juce::AudioBuffer<float>& audio, double rate, int& note, double& cents)
{
    const int count = juce::jmin (audio.getNumSamples(), (int) (rate * 4.0));

    if (count <= 0 || rate < 1000.0)
        return false;

    juce::AudioBuffer<float> head (audio.getNumChannels(), count);

    for (int channel = 0; channel < head.getNumChannels(); ++channel)
        head.copyFrom (channel, 0, audio, channel, 0, count);

    const std::atomic<bool> never { false };
    const auto found = analyse (head, rate, 0.5f, true, never);
    double weight[128] {};
    double seconds[128] {};
    double total = 0.0;

    for (const auto& n : found.notes)
    {
        const double w = n.length * n.velocity;
        weight[juce::jlimit (0, 127, n.pitch)] += w;
        seconds[juce::jlimit (0, 127, n.pitch)] += n.length;
        total += w;
    }

    const int best = (int) (std::max_element (weight, weight + 128) - weight);

    if (! found.ok || total <= 0.0 || weight[best] < 0.6 * total)
        return false;

    // The note must also last through a good part of the sound. Noise throws up short,
    // scattered notes, one of which can still outweigh the rest.
    const int block = juce::jmax (1, (int) (rate * 0.02));
    float loudest = 0.0f;
    std::vector<float> levels;

    for (int at = 0; at + block <= count; at += block)
    {
        float sum = 0.0f;

        for (int channel = 0; channel < head.getNumChannels(); ++channel)
            sum += head.getRMSLevel (channel, at, block);

        levels.push_back (sum);
        loudest = juce::jmax (loudest, sum);
    }

    const double sounding = (double) std::count_if (levels.begin(), levels.end(), [loudest] (float level) { return level > loudest * 0.03f; })
                          * block / rate;

    if (seconds[best] < 0.4 * sounding)
        return false;

    note = best;
    cents = juce::jlimit (-50.0, 50.0, found.cents);
    return true;
}

// A MIDI file of the notes at the given tempo, 960 ticks a beat.
inline juce::MidiFile toMidi (const std::vector<Note>& notes, double bpm)
{
    constexpr int ppq = 960;
    const double tempo = juce::jlimit (20.0, 300.0, bpm > 0.0 ? bpm : 120.0);
    const double ticksPerSecond = tempo / 60.0 * ppq;
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / tempo)), 0.0);
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);

    for (const auto& note : notes)
    {
        const double on = std::round (note.start * ticksPerSecond);
        const double off = juce::jmax (on + 1.0, std::round ((note.start + note.length) * ticksPerSecond));
        track.addEvent (juce::MidiMessage::noteOn (1, note.pitch, (juce::uint8) juce::jlimit (1, 127, note.velocity)), on);
        track.addEvent (juce::MidiMessage::noteOff (1, note.pitch), off);
    }

    track.updateMatchedPairs();
    track.sort();
    juce::MidiFile file;
    file.setTicksPerQuarterNote (ppq);
    file.addTrack (track);
    return file;
}
} // namespace NoteGrab
