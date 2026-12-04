// Analysis tests. Each case makes sound with known notes or chords, runs the app's own
// analysis on it, and scores the result. The run fails when a total falls under its floor,
// so a change that makes the Note Grabber worse is caught before it ships.
//
//   AnalysisTests        the table and the totals
//   AnalysisTests -v     what each case found
#include <JuceHeader.h>
#include "NoteGrab.h"
#include <cstdio>
#include <random>

namespace
{
bool verbose = false;

struct TrueNote { double start, length; int pitch; int velocity; };

enum class Timbre { piano, saw, sine, weakFund, organ, vibrato, tremolo };

juce::AudioBuffer<float> render (const std::vector<TrueNote>& notes, double sr, Timbre timbre, double cents, double noiseDb,
                                 unsigned seed)
{
    double end = 0.0;

    for (auto& n : notes)
        end = std::max (end, n.start + n.length);

    const int total = (int) ((end + 0.6) * sr);
    juce::AudioBuffer<float> out (1, total);
    out.clear();
    auto* d = out.getWritePointer (0);
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> phase (0.0, juce::MathConstants<double>::twoPi);

    for (auto& n : notes)
    {
        const double f0 = 440.0 * std::pow (2.0, (n.pitch - 69 + cents / 100.0) / 12.0);
        const double amp = 0.18 * n.velocity / 127.0;
        const int s0 = (int) (n.start * sr);
        const double release = 0.08;
        const int len = (int) ((n.length + release) * sr);

        for (int h = 1; h <= 30; ++h)
        {
            const double f = f0 * h * (timbre == Timbre::piano ? std::sqrt (1.0 + 0.0004 * h * h) : 1.0);

            if (f > sr * 0.45)
                break;

            double a = 0.0;

            switch (timbre)
            {
                case Timbre::piano:    a = std::pow (h, -1.1) * std::exp (-0.08 * h); break;
                case Timbre::saw:      a = 1.0 / h; break;
                case Timbre::sine:     a = h == 1 ? 1.0 : 0.0; break;
                case Timbre::weakFund: a = h == 1 ? 0.15 : std::pow (h, -1.0); break;
                case Timbre::organ:    a = (h == 1 || h == 2 || h == 4) ? 0.7 : (h == 3 ? 0.3 : 0.0); break;
                case Timbre::vibrato:  a = 1.0 / h; break;
                case Timbre::tremolo:  a = 1.0 / h; break;
            }

            if (a <= 0.0)
                continue;

            const double ph = phase (rng);
            const double w = juce::MathConstants<double>::twoPi * f / sr;
            const double decay = timbre == Timbre::piano ? 1.2 + 0.25 * h : 0.0;

            for (int i = 0; i < len && s0 + i < total; ++i)
            {
                const double t = i / sr;
                double env = std::min (1.0, t / 0.004);

                if (decay > 0.0)
                    env *= std::exp (-decay * t);

                if (t > n.length)
                    env *= std::max (0.0, 1.0 - (t - n.length) / release);

                if (timbre == Timbre::tremolo)
                    env *= 0.7 + 0.3 * std::sin (juce::MathConstants<double>::twoPi * 6.0 * t);

                // Vibrato: 5.5 Hz, 30 cents each way, as a phase offset.
                const double wobble = timbre == Timbre::vibrato
                    ? h * f0 * 0.0175 / 5.5 * -std::cos (juce::MathConstants<double>::twoPi * 5.5 * t) : 0.0;
                d[s0 + i] += (float) (amp * a * env * std::sin (w * i + ph + wobble));
            }
        }
    }

    if (noiseDb > -200.0)
    {
        std::normal_distribution<double> g (0.0, 0.18 * std::pow (10.0, noiseDb / 20.0));

        for (int i = 0; i < total; ++i)
            d[i] += (float) g (rng);
    }

    return out;
}

void addDrums (juce::AudioBuffer<float>& audio, double sr, double bpm, unsigned seed)
{
    std::mt19937 rng (seed);
    std::normal_distribution<double> g (0.0, 1.0);
    auto* d = audio.getWritePointer (0);
    const double beat = 60.0 / bpm;

    for (double t = 0.2; t < audio.getNumSamples() / sr; t += beat / 2)
    {
        const int eighth = (int) std::lround ((t - 0.2) / (beat / 2));
        const int s0 = (int) (t * sr);
        const bool kick = eighth % 4 == 0, snare = eighth % 4 == 2;

        for (int i = 0; i < (int) (0.2 * sr) && s0 + i < audio.getNumSamples(); ++i)
        {
            const double tt = i / sr;
            double v = 0.05 * g (rng) * std::exp (-tt * 60);   // hat

            if (kick)
                v += 0.5 * std::sin (juce::MathConstants<double>::twoPi * (50.0 + 80.0 * std::exp (-tt * 30)) * tt) * std::exp (-tt * 12);

            if (snare)
                v += 0.18 * g (rng) * std::exp (-tt * 18);

            d[s0 + i] += (float) v;
        }
    }
}

// ---------------------------------------------------------------- notes

struct Score { int tp = 0, fp = 0, fn = 0; };

double fScore (const Score& s)
{
    const double p = (double) s.tp / std::max (1, s.tp + s.fp);
    const double r = (double) s.tp / std::max (1, s.tp + s.fn);
    return p + r > 0.0 ? 2.0 * p * r / (p + r) : 0.0;
}

// A note counts when one of the same pitch starts within 60 ms of it.
Score scoreNotes (const std::vector<TrueNote>& truth, const std::vector<NoteGrab::Note>& found)
{
    Score s;
    std::vector<bool> used (found.size(), false);

    for (auto& t : truth)
    {
        int best = -1;
        double bestDiff = 1.0e9;

        for (size_t i = 0; i < found.size(); ++i)
            if (! used[i] && found[i].pitch == t.pitch)
            {
                const double diff = std::abs (found[i].start - t.start);

                if (diff <= 0.06 && diff < bestDiff)
                {
                    bestDiff = diff;
                    best = (int) i;
                }
            }

        if (best >= 0)
        {
            used[(size_t) best] = true;
            ++s.tp;
        }
        else
            ++s.fn;
    }

    for (bool u : used)
        if (! u)
            ++s.fp;

    return s;
}

std::vector<TrueNote> line (const std::vector<int>& pitches, double step)
{
    std::vector<TrueNote> v;
    double t = 0.2;

    for (int p : pitches)
    {
        v.push_back ({ t, step * 0.92, p, 100 });
        t += step;
    }

    return v;
}

std::vector<TrueNote> blocks (const std::vector<std::vector<int>>& chords, double step)
{
    std::vector<TrueNote> v;
    double t = 0.2;

    for (auto& c : chords)
    {
        for (int p : c)
            v.push_back ({ t, step * 0.95, p, 95 });

        t += step;
    }

    return v;
}

double runNotes()
{
    const double sr = 44100.0;
    const std::vector<int> scale = { 60, 62, 64, 65, 67, 69, 71, 72, 71, 69, 67, 65, 64, 62, 60 };
    const std::vector<int> tune = { 57, 60, 64, 62, 60, 59, 57, 64, 69, 67, 65, 64, 62, 60, 59, 57, 76, 72 };
    const std::vector<int> bass = { 28, 31, 33, 35, 36, 38, 40, 43, 45, 40, 36, 33, 31, 28, 33, 35 };
    const std::vector<int> high = { 84, 86, 88, 89, 91, 93, 95, 96, 93, 91, 88, 84 };
    std::vector<int> run;

    for (int i = 0; i < 24; ++i)
        run.push_back (60 + (i < 12 ? i * 2 % 15 : (24 - i) * 2 % 15));

    const std::vector<std::vector<int>> triads = { {60,64,67}, {57,60,64}, {53,57,60}, {55,59,62}, {60,64,67,71}, {62,65,69,72}, {55,59,62,65}, {48,55,64} };
    const std::vector<std::vector<int>> octaves = { {48,60}, {52,64}, {55,67}, {45,57}, {50,62,69} };
    std::vector<TrueNote> repeats;

    for (int i = 0; i < 8; ++i)
        repeats.push_back ({ 0.2 + i * 0.3, 0.3, 64, i % 2 ? 80 : 110 });

    std::vector<TrueNote> mixedLengths;
    {
        double t = 0.2;
        const double lengths[] = { 0.25, 0.5, 0.125, 0.75, 0.25, 0.25, 1.0, 0.125, 0.125, 0.5 };

        for (int i = 0; i < 10; ++i)
        {
            mixedLengths.push_back ({ t, lengths[i] * 0.9, tune[(size_t) i], 70 + (i * 13) % 50 });
            t += lengths[i];
        }
    }

    struct Case { const char* name; std::vector<TrueNote> notes; Timbre timbre; double cents; double noiseDb; bool mono; };
    const std::vector<Case> cases = {
        { "melody piano",        line (scale, 0.5),  Timbre::piano, 0, -300, false },
        { "melody piano mono",   line (scale, 0.5),  Timbre::piano, 0, -300, true },
        { "tune saw",            line (tune, 0.35),  Timbre::saw,   0, -300, false },
        { "tune saw mono",       line (tune, 0.35),  Timbre::saw,   0, -300, true },
        { "mixed lengths piano", mixedLengths,       Timbre::piano, 0, -300, false },
        { "bass piano",          line (bass, 0.5),   Timbre::piano, 0, -300, false },
        { "bass piano mono",     line (bass, 0.5),   Timbre::piano, 0, -300, true },
        { "bass weak fund mono", line (bass, 0.5),   Timbre::weakFund, 0, -300, true },
        { "bass saw mono",       line (bass, 0.4),   Timbre::saw,   0, -300, true },
        { "high sine",           line (high, 0.3),   Timbre::sine,  0, -300, false },
        { "fast run saw mono",   line (run, 0.107),  Timbre::saw,   0, -300, true },
        { "fast run piano",      line (run, 0.107),  Timbre::piano, 0, -300, false },
        { "repeats piano",       repeats,            Timbre::piano, 0, -300, false },
        { "repeats organ",       repeats,            Timbre::organ, 0, -300, false },
        { "chords piano",        blocks (triads, 1.0), Timbre::piano, 0, -300, false },
        { "chords saw",          blocks (triads, 1.0), Timbre::saw,   0, -300, false },
        { "chords organ",        blocks (triads, 1.0), Timbre::organ, 0, -300, false },
        { "octaves piano",       blocks (octaves, 1.0), Timbre::piano, 0, -300, false },
        { "melody +35c",         line (scale, 0.5),  Timbre::piano, 35, -300, false },
        { "tune -45c mono",      line (tune, 0.35),  Timbre::saw, -45, -300, true },
        { "chords -40c",         blocks (triads, 1.0), Timbre::piano, -40, -300, false },
        { "chords +30c saw",     blocks (triads, 1.0), Timbre::saw, 30, -300, false },
        { "long vibrato",        line ({ 60, 64, 67, 72 }, 2.0), Timbre::vibrato, 0, -300, false },
        { "long tremolo",        line ({ 60, 64, 67, 72 }, 2.0), Timbre::tremolo, 0, -300, false },
        { "long vibrato chords", blocks ({ { 60, 64, 67 }, { 57, 60, 64 } }, 3.0), Timbre::vibrato, 0, -300, false },
        { "melody noise -18dB",  line (scale, 0.5),  Timbre::piano, 0, -18, false },
        { "chords noise -20dB",  blocks (triads, 1.0), Timbre::saw, 0, -20, false },
    };

    std::atomic<bool> cancel { false };
    Score total;
    unsigned seed = 1;
    std::printf ("Notes\n%-22s %5s   %4s %4s %4s\n", "case", "notes", "P", "R", "F");

    for (auto& c : cases)
    {
        const auto audio = render (c.notes, sr, c.timbre, c.cents, c.noiseDb, seed++);
        const auto found = NoteGrab::analyse (audio, sr, 0.5f, c.mono, cancel);
        const auto s = scoreNotes (c.notes, found.notes);
        const double p = (double) s.tp / std::max (1, s.tp + s.fp), r = (double) s.tp / std::max (1, s.tp + s.fn);
        std::printf ("%-22s %5d   %.2f %.2f %.2f\n", c.name, (int) c.notes.size(), p, r, fScore (s));

        if (verbose)
        {
            std::printf ("   found:");

            for (auto& n : found.notes)
                std::printf (" %d@%.2f", n.pitch, n.start);

            std::printf ("\n");
        }

        total.tp += s.tp;
        total.fp += s.fp;
        total.fn += s.fn;
    }

    return fScore (total);
}

// ---------------------------------------------------------------- chords

struct TrueChord { double start, length; int root, quality, bass; };

// The chord's notes near middle C, in root position or an inversion, and a bass note.
std::vector<TrueNote> voice (const std::vector<TrueChord>& progression, int inversionEvery, bool spread)
{
    std::vector<TrueNote> notes;
    int index = 0;

    for (auto& c : progression)
    {
        std::vector<int> pcs;

        for (int step = 0; step < 12; ++step)
            if ((NoteGrab::chordQualities[c.quality].mask & (1 << step)) != 0)
                pcs.push_back ((c.root + step) % 12);

        const int inversion = inversionEvery > 0 ? (index % inversionEvery) % (int) pcs.size() : 0;
        std::rotate (pcs.begin(), pcs.begin() + inversion, pcs.end());
        int last = 52;

        for (int pc : pcs)
        {
            int p = last + 1;

            while (p % 12 != pc)
                ++p;

            notes.push_back ({ c.start, c.length * 0.97, spread && pc == pcs.back() ? p + 12 : p, 90 });
            last = p;
        }

        notes.push_back ({ c.start, c.length * 0.97, 36 + (c.bass >= 0 ? c.bass : c.root), 100 });
        ++index;
    }

    return notes;
}

std::vector<TrueChord> progression (const std::vector<std::pair<int, int>>& chords, double each)
{
    std::vector<TrueChord> v;
    double t = 0.2;

    for (auto& [root, quality] : chords)
    {
        v.push_back ({ t, each, root, quality, -1 });
        t += each;
    }

    return v;
}

double runChords()
{
    const double sr = 44100.0;
    enum { M = 0, m = 1, D7 = 2, M7 = 3, m7 = 4, S4 = 5, dim = 6 };
    const auto pop = progression ({ {9,m}, {5,M}, {0,M}, {7,M}, {9,m}, {5,M}, {0,M}, {7,M} }, 2.0);
    const auto jazz = progression ({ {2,m7}, {7,D7}, {0,M7}, {9,m7}, {2,m7}, {7,D7}, {0,M7}, {0,M7} }, 2.0);
    const auto fast = progression ({ {0,M}, {9,m}, {5,M}, {7,M}, {0,M}, {9,m}, {5,M}, {7,M}, {0,M}, {4,m}, {5,M}, {7,D7} }, 1.0);
    const auto mixed = progression ({ {0,M}, {5,S4}, {5,M}, {11,dim}, {0,M}, {4,m}, {2,D7}, {7,M} }, 1.5);
    const auto blues = progression ({ {7,D7}, {0,D7}, {7,D7}, {7,D7}, {0,D7}, {0,D7}, {7,D7}, {7,D7}, {2,D7}, {0,D7}, {7,D7}, {2,D7} }, 1.2);
    auto slash = pop;
    slash[1].bass = 9;    // F/A
    slash[3].bass = 11;   // G/B
    slash[5].bass = 9;
    slash[7].bass = 11;

    struct Case { const char* name; std::vector<TrueChord> chords; Timbre timbre; int inversions; bool spread; double cents; double noiseDb; bool drums; };
    const std::vector<Case> cases = {
        { "pop piano",           pop,   Timbre::piano, 0, false, 0, -300, false },
        { "pop saw inversions",  pop,   Timbre::saw,   3, true,  0, -300, false },
        { "pop organ",           pop,   Timbre::organ, 0, false, 0, -300, false },
        { "pop slash bass",      slash, Timbre::piano, 0, false, 0, -300, false },
        { "jazz 7ths piano",     jazz,  Timbre::piano, 0, false, 0, -300, false },
        { "jazz 7ths saw",       jazz,  Timbre::saw,   2, true,  0, -300, false },
        { "fast changes piano",  fast,  Timbre::piano, 0, false, 0, -300, false },
        { "mixed qualities saw", mixed, Timbre::saw,   0, false, 0, -300, false },
        { "blues 7ths organ",    blues, Timbre::organ, 0, false, 0, -300, false },
        { "pop -40c",            pop,   Timbre::piano, 0, false, -40, -300, false },
        { "jazz +30c saw",       jazz,  Timbre::saw,   0, false, 30, -300, false },
        { "pop noise -15dB",     pop,   Timbre::saw,   0, false, 0, -15, false },
        { "pop drums",           pop,   Timbre::piano, 0, false, 0, -300, true },
        { "fast drums saw",      fast,  Timbre::saw,   1, true,  0, -300, true },
        { "jazz drums+noise",    jazz,  Timbre::piano, 0, false, 0, -20, true },
    };

    std::atomic<bool> cancel { false };
    int allRight = 0, allCount = 0;
    unsigned seed = 11;
    std::printf ("\nChords (right chord, every 50 ms)\n");

    for (auto& c : cases)
    {
        auto audio = render (voice (c.chords, c.inversions, c.spread), sr, c.timbre, c.cents, c.noiseDb, seed++);

        if (c.drums)
            addDrums (audio, sr, 120.0, seed);

        const auto found = NoteGrab::analyseChords (audio, sr, 0.5f, cancel);
        int right = 0, count = 0;

        for (double t = c.chords.front().start; t < c.chords.back().start + c.chords.back().length; t += 0.05)
        {
            const TrueChord* truth = nullptr;
            const NoteGrab::Chord* got = nullptr;

            for (auto& chord : c.chords)
                if (t >= chord.start && t < chord.start + chord.length)
                    truth = &chord;

            for (auto& chord : found.chords)
                if (t >= chord.start && t < chord.start + chord.length)
                    got = &chord;

            if (truth == nullptr)
                continue;

            ++count;

            if (got != nullptr && got->root == truth->root && got->quality == truth->quality)
                ++right;
        }

        allRight += right;
        allCount += count;
        std::printf ("%-22s %5.1f%%\n", c.name, 100.0 * right / std::max (1, count));

        if (verbose)
        {
            std::printf ("   found:");

            for (auto& chord : found.chords)
                std::printf (" %s@%.2f", NoteGrab::chordName (chord).toRawUTF8(), chord.start);

            std::printf ("\n");
        }
    }

    return (double) allRight / std::max (1, allCount);
}
// ---------------------------------------------------------------- the Sampler's root

// One note held for two seconds at many pitches, sounds, and tunings: Root must find the
// note and the tuning. A drum hit, noise, and a tune of several notes must find none.
double runRoots()
{
    const double sr = 44100.0;
    int right = 0, count = 0;
    unsigned seed = 101;
    std::printf ("\nSampler root\n");

    for (const auto timbre : { Timbre::piano, Timbre::saw, Timbre::organ })
        for (const int pitch : { 33, 40, 45, 52, 57, 60, 64, 69, 76, 84, 91 })
            for (const double cents : { 0.0, 22.0, -37.0 })
            {
                const auto audio = render ({ { 0.0, 2.0, pitch, 110 } }, sr, timbre, cents, -300, seed++);
                int note = -1;
                double found = 0.0;
                const bool ok = NoteGrab::findRoot (audio, sr, note, found) && note == pitch && std::abs (found - cents) <= 6.0;
                ++count;
                right += ok ? 1 : 0;

                if (! ok || verbose)
                    std::printf ("   %s %d %+.0fc: %s %d %+.1fc\n", timbre == Timbre::piano ? "piano" : timbre == Timbre::saw ? "saw" : "organ",
                                 pitch, cents, ok ? "ok" : "MISSED", note, found);
            }

    // None of these has one note to find.
    juce::AudioBuffer<float> drum (1, (int) sr);
    drum.clear();
    addDrums (drum, sr, 120.0, 9);
    const auto noise = render ({ { 0.0, 1.0, 60, 1 } }, sr, Timbre::sine, 0, 0.0, 8);
    const auto tune = render (line ({ 60, 64, 67, 72, 67, 64 }, 0.3), sr, Timbre::piano, 0, -300, 10);

    const juce::AudioBuffer<float>* noOneNote[] = { &drum, &noise, &tune };

    for (const auto* audio : noOneNote)
    {
        int note = -1;
        double found = 0.0;
        const bool none = ! NoteGrab::findRoot (*audio, sr, note, found);
        ++count;
        right += none ? 1 : 0;

        if (! none)
            std::printf ("   found %d where there is no one note\n", note);
    }

    std::printf ("%d of %d right\n", right, count);
    return (double) right / std::max (1, count);
}
} // namespace

int main (int argc, char** argv)
{
    verbose = argc > 1 && std::string (argv[1]) == "-v";

    // Floors a little under today's results (notes F 0.926, chords 98.8%, root 100%), so
    // noise in a small change passes and a real step back fails.
    constexpr double noteFloor = 0.90;
    constexpr double chordFloor = 0.95;
    constexpr double rootFloor = 0.95;
    const double notes = runNotes();
    const double chords = runChords();
    const double roots = runRoots();
    const bool notesOk = notes >= noteFloor;
    const bool chordsOk = chords >= chordFloor;
    const bool rootsOk = roots >= rootFloor;

    std::printf ("\nNotes F   %.3f  (floor %.2f)  %s\n", notes, noteFloor, notesOk ? "ok" : "FAILED");
    std::printf ("Chords    %.1f%%  (floor %.0f%%)  %s\n", 100.0 * chords, 100.0 * chordFloor, chordsOk ? "ok" : "FAILED");
    std::printf ("Root      %.1f%%  (floor %.0f%%)  %s\n", 100.0 * roots, 100.0 * rootFloor, rootsOk ? "ok" : "FAILED");
    return notesOk && chordsOk && rootsOk ? 0 : 1;
}
