#include "MainShared.h"

// MainComponent: The tuner and the spectrum.

// The tuner's pitch tracker, kept between readings.
namespace
{
dywapitchtracker tunerPitchTracker {};
bool tunerPitchReady = false;

void ensureTunerPitchTracker()
{
    if (tunerPitchReady)
        return;

    dywapitch_inittracking (&tunerPitchTracker, 4096);
    tunerPitchReady = true;
}

void resetTunerPitchTracker()
{
    ensureTunerPitchTracker();
    tunerPitchTracker._prevPitch = -1.0;
    tunerPitchTracker._pitchConfidence = -1;
}
} // namespace

namespace
{
void fftRadix2 (std::vector<float>& re, std::vector<float>& im)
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

    for (int len = 2; len <= n; len <<= 1)
    {
        const double angle = -2.0 * juce::MathConstants<double>::pi / (double) len;
        const float wLenRe = (float) std::cos (angle);
        const float wLenIm = (float) std::sin (angle);

        for (int i = 0; i < n; i += len)
        {
            float wRe = 1.0f;
            float wIm = 0.0f;

            for (int k = 0; k < len / 2; ++k)
            {
                const int a = i + k;
                const int b = a + len / 2;
                const float uRe = re[(size_t) a];
                const float uIm = im[(size_t) a];
                const float vRe = re[(size_t) b] * wRe - im[(size_t) b] * wIm;
                const float vIm = re[(size_t) b] * wIm + im[(size_t) b] * wRe;
                re[(size_t) a] = uRe + vRe;
                im[(size_t) a] = uIm + vIm;
                re[(size_t) b] = uRe - vRe;
                im[(size_t) b] = uIm - vIm;
                const float nextRe = wRe * wLenRe - wIm * wLenIm;
                wIm = wRe * wLenIm + wIm * wLenRe;
                wRe = nextRe;
            }
        }
    }
}

struct SpectrumReading
{
    std::vector<float> db;
    double minHz = 20.0;
    double maxHz = 20000.0;
    double peakHz = 0.0;
    bool ok = false;
};

// Averaged spectrum of the kept section, in dB relative to its strongest frequency.
// A live spectrum of the newest samples: one Hann-windowed FFT, folded into
// log-spaced columns, in dB below full scale. Narrow columns at the bottom read
// between bins; wide ones at the top take their loudest bin.
std::vector<float> liveSpectrumColumns (const float* samples, int count, double sampleRate, int columns,
                                        double lowHz, double highHz)
{
    std::vector<float> out ((size_t) juce::jmax (1, columns), -100.0f);

    if (samples == nullptr || sampleRate < 1000.0 || count < 512)
        return out;

    int size = 512;

    while (size * 2 <= count && size < 8192)
        size *= 2;

    std::vector<float> re ((size_t) size);
    std::vector<float> im ((size_t) size, 0.0f);
    const float* first = samples + (count - size);
    double windowSum = 0.0;

    for (int index = 0; index < size; ++index)
    {
        const double w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) index / (double) (size - 1));
        re[(size_t) index] = (float) ((double) first[index] * w);
        windowSum += w;
    }

    fftRadix2 (re, im);
    const int bins = size / 2;
    std::vector<float> magnitude ((size_t) bins);
    const double scale = 2.0 / juce::jmax (1.0, windowSum);

    for (int bin = 0; bin < bins; ++bin)
        magnitude[(size_t) bin] = (float) (std::sqrt ((double) re[(size_t) bin] * re[(size_t) bin]
                                                      + (double) im[(size_t) bin] * im[(size_t) bin]) * scale);

    const double binHz = sampleRate / (double) size;
    const double top = juce::jmin (highHz, sampleRate * 0.5);
    const double ratio = top / juce::jmax (1.0, lowHz);

    for (int column = 0; column < columns; ++column)
    {
        const double from = lowHz * std::pow (ratio, (double) column / (double) columns);
        const double to = lowHz * std::pow (ratio, (double) (column + 1) / (double) columns);
        const double fromBin = from / binHz;
        const double toBin = to / binHz;
        float value = 0.0f;

        if (toBin - fromBin < 1.0)
        {
            const double centre = juce::jlimit (0.0, (double) bins - 1.001, 0.5 * (fromBin + toBin));
            const int below = (int) centre;
            const float t = (float) (centre - (double) below);
            value = magnitude[(size_t) below] + (magnitude[(size_t) below + 1] - magnitude[(size_t) below]) * t;
        }
        else
        {
            const int a = juce::jlimit (0, bins - 1, (int) std::floor (fromBin));
            const int b = juce::jlimit (a, bins - 1, (int) std::ceil (toBin));

            for (int bin = a; bin <= b; ++bin)
                value = juce::jmax (value, magnitude[(size_t) bin]);
        }

        out[(size_t) column] = juce::jlimit (-100.0f, 6.0f, 20.0f * std::log10 (value + 1.0e-9f));
    }

    return out;
}

SpectrumReading measureSpectrum (const juce::AudioBuffer<float>& audio, double sampleRate, int regionStart, int regionEnd)
{
    SpectrumReading reading;
    constexpr int columns = 168;
    reading.db.assign ((size_t) columns, -72.0f);

    if (sampleRate < 1000.0 || audio.getNumChannels() <= 0 || audio.getNumSamples() <= 0)
        return reading;

    int start = juce::jlimit (0, audio.getNumSamples(), regionStart);
    int end = juce::jlimit (start, audio.getNumSamples(), regionEnd);
    const int available = end - start;

    if (available < 2048)
        return reading;

    const int window = juce::jmin (available, (int) std::llround (sampleRate * 8.0));
    end = start + window;

    int fftSize = 2048;

    if (window >= 16384)
        fftSize = 16384;
    else if (window >= 8192)
        fftSize = 8192;
    else if (window >= 4096)
        fftSize = 4096;

    int hop = fftSize / 2;
    int frames = 1 + (window - fftSize) / hop;

    if (frames > 48)
    {
        hop = juce::jmax (hop, (window - fftSize) / 47);
        frames = 1 + (window - fftSize) / hop;
    }

    if (frames < 1)
        return reading;

    const int channels = audio.getNumChannels();
    std::vector<float> re ((size_t) fftSize);
    std::vector<float> im ((size_t) fftSize);
    std::vector<float> hann ((size_t) fftSize);
    std::vector<double> power ((size_t) (fftSize / 2), 0.0);

    for (int i = 0; i < fftSize; ++i)
        hann[(size_t) i] = 0.5f * (1.0f - (float) std::cos (2.0 * juce::MathConstants<double>::pi * (double) i / (double) fftSize));

    const double binHz = sampleRate / (double) fftSize;
    const int maxBin = fftSize / 2 - 1;

    for (int frame = 0; frame < frames; ++frame)
    {
        const int first = start + frame * hop;
        std::fill (im.begin(), im.end(), 0.0f);

        for (int i = 0; i < fftSize; ++i)
        {
            double sample = 0.0;

            for (int channel = 0; channel < channels; ++channel)
                sample += audio.getSample (channel, first + i);

            re[(size_t) i] = hann[(size_t) i] * (float) (sample / (double) channels);
        }

        fftRadix2 (re, im);

        for (int bin = 1; bin <= maxBin; ++bin)
        {
            const float real = re[(size_t) bin];
            const float imag = im[(size_t) bin];
            power[(size_t) bin] += (double) real * real + (double) imag * imag;
        }
    }

    const double nyquist = sampleRate * 0.5;
    reading.minHz = 20.0;
    reading.maxHz = juce::jmin (20000.0, nyquist * 0.98);

    if (reading.maxHz <= reading.minHz * 1.5)
        return reading;

    const int minPeakBin = juce::jmax (1, (int) std::ceil (reading.minHz / binHz));
    const int maxPeakBin = juce::jmin (maxBin, (int) std::floor (reading.maxHz / binHz));
    int peakBin = minPeakBin;
    double peakPower = 0.0;

    for (int bin = minPeakBin; bin <= maxPeakBin; ++bin)
    {
        if (power[(size_t) bin] > peakPower)
        {
            peakPower = power[(size_t) bin];
            peakBin = bin;
        }
    }

    if (peakPower < 1.0e-12)
        return reading;

    double peakFrac = 0.0;

    if (peakBin > minPeakBin && peakBin < maxPeakBin)
    {
        const double left = std::log (power[(size_t) (peakBin - 1)] + 1.0e-20);
        const double mid = std::log (power[(size_t) peakBin] + 1.0e-20);
        const double right = std::log (power[(size_t) (peakBin + 1)] + 1.0e-20);
        const double denom = left - 2.0 * mid + right;

        if (std::abs (denom) > 1.0e-12)
            peakFrac = juce::jlimit (-0.5, 0.5, 0.5 * (left - right) / denom);
    }

    reading.peakHz = binHz * ((double) peakBin + peakFrac);

    const double logMin = std::log (reading.minHz);
    const double logMax = std::log (reading.maxHz);
    std::vector<double> columnPower ((size_t) columns, 0.0);

    for (int column = 0; column < columns; ++column)
    {
        const double startT = (double) column / (double) columns;
        const double endT = (double) (column + 1) / (double) columns;
        const double hz0 = std::exp (logMin + startT * (logMax - logMin));
        const double hz1 = std::exp (logMin + endT * (logMax - logMin));
        int firstBin = juce::jlimit (1, maxBin, (int) std::floor (hz0 / binHz));
        int lastBin = juce::jlimit (1, maxBin, (int) std::ceil (hz1 / binHz));

        if (lastBin < firstBin)
            lastBin = firstBin;

        double best = 0.0;

        for (int bin = firstBin; bin <= lastBin; ++bin)
            best = juce::jmax (best, power[(size_t) bin]);

        columnPower[(size_t) column] = best;
    }

    double columnPeak = 0.0;

    for (double value : columnPower)
        columnPeak = juce::jmax (columnPeak, value);

    if (columnPeak < 1.0e-12)
        return reading;

    for (int column = 0; column < columns; ++column)
    {
        const double ratio = columnPower[(size_t) column] / columnPeak;
        const double db = ratio > 1.0e-12 ? 10.0 * std::log10 (ratio) : -72.0;
        reading.db[(size_t) column] = (float) juce::jlimit (-72.0, 0.0, db);
    }

    reading.ok = true;
    return reading;
}

struct PitchMark
{
    juce::String note;
    int cents = 0;
    double midi = 0.0;
    bool ok = false;
};

juce::String noteNameForMidi (int midiNote)
{
    const char* names[12] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    auto pitchClass = midiNote % 12;

    if (pitchClass < 0)
        pitchClass += 12;

    return juce::String (names[pitchClass]) + juce::String (midiNote / 12 - 1);
}

// Nearest note for a frequency, at the tuner's concert pitch. Cents are omitted when the peak sits on the note.
juce::String noteTextForHz (double hz, double concertPitch)
{
    if (hz <= 1.0 || concertPitch < 1.0)
        return {};

    const double midi = 69.0 + 12.0 * std::log2 (hz / concertPitch);

    if (! std::isfinite (midi))
        return {};

    const int rounded = (int) std::lround (midi);
    const int cents = juce::jlimit (-50, 50, (int) std::lround ((midi - (double) rounded) * 100.0));
    juce::String text = noteNameForMidi (rounded);

    if (cents > 0)
        text += " +" + juce::String (cents) + " ct";
    else if (cents < 0)
        text += " " + juce::String (cents) + " ct";

    return text;
}

// Mono mix of a stretch of the audio, as RMS.
double stretchRms (const juce::AudioBuffer<float>& audio, int from, int length)
{
    const int channels = audio.getNumChannels();
    double sum = 0.0;

    for (int index = 0; index < length; ++index)
    {
        double mixed = 0.0;

        for (int channel = 0; channel < channels; ++channel)
            mixed += (double) audio.getSample (channel, from + index);

        mixed /= (double) juce::jmax (1, channels);
        sum += mixed * mixed;
    }

    return length > 0 ? std::sqrt (sum / (double) length) : 0.0;
}

// The pitch of a low tone (a kick, a sub, a bass note), 25 to 500 Hz. The wavelet reader
// sees only a few cycles of a 40 Hz kick in its window, so this reads a quarter second,
// thinned to about 4 kHz, with YIN. Returns 0 when it finds no clear pitch.
double lowPitchHz (const juce::AudioBuffer<float>& audio, double sampleRate, int from, int length)
{
    const int thin = juce::jmax (1, (int) (sampleRate / 4000.0));
    const double rate = sampleRate / (double) thin;
    const int n = length / thin;
    const int tauMin = juce::jmax (2, (int) (rate / 500.0));
    const int tauMax = juce::jmin ((int) (rate / 25.0), n / 2);

    if (n < 64 || tauMax <= tauMin + 2)
        return 0.0;

    const int channels = audio.getNumChannels();
    std::vector<double> x ((size_t) n);
    double mean = 0.0;

    for (int i = 0; i < n; ++i)
    {
        double sum = 0.0;

        for (int k = 0; k < thin; ++k)
            for (int channel = 0; channel < channels; ++channel)
                sum += (double) audio.getSample (channel, from + i * thin + k);

        x[(size_t) i] = sum / (double) (thin * juce::jmax (1, channels));
        mean += x[(size_t) i];
    }

    mean /= (double) n;

    for (auto& value : x)
        value -= mean;

    const int window = n - tauMax;
    std::vector<double> cmnd ((size_t) tauMax + 1, 1.0);
    double running = 0.0;

    for (int tau = 1; tau <= tauMax; ++tau)
    {
        double diff = 0.0;

        for (int j = 0; j < window; ++j)
        {
            const double d = x[(size_t) j] - x[(size_t) (j + tau)];
            diff += d * d;
        }

        running += diff;
        cmnd[(size_t) tau] = running > 0.0 ? diff * (double) tau / running : 1.0;
    }

    int best = -1;

    for (int tau = tauMin; tau < tauMax; ++tau)
    {
        if (cmnd[(size_t) tau] < 0.2)
        {
            while (tau + 1 < tauMax && cmnd[(size_t) (tau + 1)] < cmnd[(size_t) tau])
                ++tau;

            best = tau;
            break;
        }
    }

    if (best < 0)
    {
        for (int tau = tauMin; tau < tauMax; ++tau)
            if (best < 0 || cmnd[(size_t) tau] < cmnd[(size_t) best])
                best = tau;

        if (best < 0 || cmnd[(size_t) best] > 0.35)
            return 0.0;
    }

    double shift = 0.0;

    if (best > 1 && best < tauMax)
    {
        const double a = cmnd[(size_t) (best - 1)], b = cmnd[(size_t) best], c = cmnd[(size_t) (best + 1)];
        const double bend = a - 2.0 * b + c;

        if (std::abs (bend) > 1.0e-12)
            shift = juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / bend);
    }

    return rate / ((double) best + shift);
}

PitchMark measurePitch (const juce::AudioBuffer<float>& audio, double sampleRate, int regionStart, int regionEnd,
                        double concertA)
{
    PitchMark mark;

    if (sampleRate < 1000.0 || concertA < 1.0 || audio.getNumChannels() <= 0)
        return mark;

    constexpr int count = 4096;
    const int start = juce::jlimit (0, audio.getNumSamples(), regionStart);
    const int end = juce::jlimit (start, audio.getNumSamples(), regionEnd);
    const int available = end - start;
    const double srcSpan = (double) count * sampleRate / 44100.0;

    if ((double) available < srcSpan + 2.0)
        return mark;

    ensureTunerPitchTracker();
    double origin = (double) start + ((double) available - srcSpan) * 0.5;

    // The middle of a one-shot is often its quiet tail. Then the loudest stretch is read.
    if (stretchRms (audio, (int) origin, (int) srcSpan) < 0.0025)
    {
        const int span = (int) srcSpan;
        const int hop = juce::jmax (span / 2, (available - span) / 200);
        double loudest = 0.0;

        for (int at = start; at + span + 2 <= end; at += hop)
        {
            const double level = stretchRms (audio, at, span);

            if (level > loudest)
            {
                loudest = level;
                origin = (double) at;
            }
        }
    }

    const double step = sampleRate / 44100.0;
    const int channels = audio.getNumChannels();
    std::vector<const float*> channelData ((size_t) channels);

    for (int channel = 0; channel < channels; ++channel)
        channelData[(size_t) channel] = audio.getReadPointer (channel);

    std::vector<double> samples ((size_t) count);
    double sumSq = 0.0;

    for (int i = 0; i < count; ++i)
    {
        const double pos = origin + (double) i * step;
        const int i0 = (int) pos;
        const double frac = pos - (double) i0;

        if (i0 < 0 || i0 + 1 >= audio.getNumSamples())
            return mark;

        double mixed = 0.0;

        for (int channel = 0; channel < channels; ++channel)
        {
            const float* data = channelData[(size_t) channel];
            mixed += (double) data[i0] * (1.0 - frac) + (double) data[i0 + 1] * frac;
        }

        mixed /= (double) channels;
        samples[(size_t) i] = mixed;
        sumSq += mixed * mixed;
    }

    if (std::sqrt (sumSq / (double) count) < 0.0025)
    {
        tunerPitchTracker._prevPitch = -1.0;
        tunerPitchTracker._pitchConfidence = -1;
        return mark;
    }

    double hz = dywapitch_computepitch (&tunerPitchTracker, samples.data());

    // Low or missing: read a longer stretch for a low tone, centred on the same place.
    if (! (hz >= 80.0 && hz <= 2000.0))
    {
        const int lowLength = juce::jmin (available, (int) (sampleRate * 0.25));
        const int centre = (int) (origin + srcSpan * 0.5);
        const int lowFrom = juce::jlimit (start, juce::jmax (start, end - lowLength), centre - lowLength / 2);
        const double low = lowPitchHz (audio, sampleRate, lowFrom, lowLength);

        if (low >= 25.0 && low <= 500.0)
            hz = low;
    }

    if (hz < 25.0 || hz > 2000.0)
        return mark;

    const double midi = 69.0 + 12.0 * std::log2 (hz / concertA);

    if (! std::isfinite (midi))
        return mark;

    const int rounded = (int) std::lround (midi);
    mark.ok = true;
    mark.midi = midi;
    mark.cents = juce::jlimit (-50, 50, (int) std::lround ((midi - (double) rounded) * 100.0));
    mark.note = noteNameForMidi (rounded);
    return mark;
}

// A reading moved by a clip's Pitch edit, which plays the clip faster or slower.
PitchMark transposeMark (PitchMark mark, int semis)
{
    if (! mark.ok || semis == 0)
        return mark;

    mark.midi += (double) semis;
    const int rounded = (int) std::lround (mark.midi);
    mark.cents = juce::jlimit (-50, 50, (int) std::lround ((mark.midi - (double) rounded) * 100.0));
    mark.note = noteNameForMidi (rounded);
    return mark;
}

// A key from the list ("Eb", "F#m") moved by semitones. A key typed some other way stays as it is.
juce::String transposeKey (const juce::String& key, int semis)
{
    if (semis == 0)
        return key;

    for (int index = 0; index < 24; ++index)
        if (key == tkKeyNames[index])
            return tkKeyNames[(index / 12) * 12 + (((index % 12) + semis) % 12 + 12) % 12];

    return key;
}

} // namespace

// Static spectrum columns (relative to the loudest frequency) spread over 20 Hz to 20 kHz.
static std::vector<float> spreadSpectrum (const SpectrumReading& reading, int count)
{
    std::vector<float> out ((size_t) count, -100.0f);

    if (! reading.ok || reading.db.empty() || reading.maxHz <= reading.minHz)
        return out;

    const double logLow = std::log (reading.minHz);
    const double logSpan = std::log (reading.maxHz) - logLow;

    for (int index = 0; index < count; ++index)
    {
        const double hz = 20.0 * std::pow (1000.0, ((double) index + 0.5) / (double) count);
        const double t = (std::log (hz) - logLow) / logSpan;

        if (t < 0.0 || t >= 1.0)
            continue;

        out[(size_t) index] = reading.db[(size_t) juce::jlimit (0, (int) reading.db.size() - 1,
                                                                (int) (t * (double) reading.db.size()))];
    }

    return out;
}

void MainComponent::TunerPanel::setAutoPage (juce::Component* page, bool shown)
{
    if (page != autoPage)
    {
        autoPage = page;

        if (page != nullptr)
            addChildComponent (page);
    }

    autoShown = shown && page != nullptr;
    tunerMode.setToggleState (! autoShown, juce::dontSendNotification);
    autoMode.setToggleState (autoShown, juce::dontSendNotification);
    // The A reference stays on the Auto-Tune page: Auto-Tune tunes to it too.
    pitchCaption.setVisible (true);
    pitchBox.setVisible (true);
    sourceBox.setVisible (! autoShown);
    keyReadout.setVisible (! autoShown);

    if (autoPage != nullptr)
        autoPage->setVisible (autoShown);

    resized();
    repaint();
}

void MainComponent::TunerPanel::parkAtA()
{
    latchedNote = 69;
    note = "A4";
    smoothedCents = 0.0;
    targetCents = 0.0;
    havePitch = false;
    misses = 0;
    pendingNote = -1;
    pendingFrames = 0;
    repaint();
}

void MainComponent::TunerPanel::setReading (const juce::String& nextNote, int centsOff, const juce::String& keyName, double midi)
{
    juce::ignoreUnused (centsOff);
    keyReadout.setText (keyName.isNotEmpty() ? "Key  " + keyName : "Key  -", juce::dontSendNotification);

    if (nextNote.isEmpty() || midi < 0.0)
    {
        if (++misses < 8 && havePitch)
        {
            repaint();
            return;
        }

        havePitch = false;
        latchedNote = 69;
        note = "A4";
        targetCents = 0.0;
        misses = 0;
        pendingNote = -1;
        pendingFrames = 0;

        if (! isTimerRunning())
            startTimerHz (30);

        repaint();
        return;
    }

    misses = 0;
    havePitch = true;
    const int nearest = (int) std::lround (midi);

    if (pendingNote < 0)
        latchedNote = nearest;

    if (nearest == latchedNote)
    {
        pendingNote = nearest;
        pendingFrames = 0;
    }
    else
    {
        if (pendingNote != nearest)
        {
            pendingNote = nearest;
            pendingFrames = 1;
        }
        else
            ++pendingFrames;

        const int distance = std::abs (nearest - latchedNote);
        const int need = distance > 7 ? 6 : 4;

        if (pendingFrames >= need)
        {
            latchedNote = nearest;
            pendingNote = nearest;
            pendingFrames = 0;
        }
    }

    note = noteNameForMidi (latchedNote);
    targetCents = juce::jlimit (-50.0, 50.0, (midi - (double) latchedNote) * 100.0);

    if (! isTimerRunning())
        startTimerHz (30);

    repaint();
}

void MainComponent::TunerPanel::timerCallback()
{
    const double goal = havePitch ? targetCents : 0.0;
    smoothedCents += (goal - smoothedCents) * 0.18;

    if (std::abs (goal - smoothedCents) < 0.2)
        smoothedCents = goal;

    repaint();

    if (! havePitch && latchedNote == 69 && std::abs (smoothedCents) < 0.3)
        stopTimer();
}

void MainComponent::TunerPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    if (autoShown)
        return;

    auto area = getLocalBounds().toFloat().reduced (8.0f, 2.0f);
    area.removeFromTop (30.0f);

    auto meter = area.removeFromBottom (26.0f);
    area.removeFromBottom (2.0f);
    auto noteRow = area.removeFromTop (32.0f);
    auto rail = area;

    const int shownCents = havePitch ? juce::jlimit (-50, 50, (int) std::lround (smoothedCents)) : 0;
    const bool locked = havePitch && std::abs (shownCents) <= 5;
    const auto ink = (! havePitch || locked) ? juce::Colour (0xffe7e9ea) : Accents::get (Accents::tuner);
    const int centreNote = havePitch ? latchedNote : 69;
    g.setColour (ink);
    g.setFont (juce::Font (juce::FontOptions (26.0f).withStyle ("Bold")));
    g.drawText (noteNameForMidi (centreNote), noteRow, juce::Justification::centred, false);

    const float centre = rail.getCentreX();
    g.setColour (juce::Colour (0xff2a2e32));
    g.fillRect (rail.getX(), rail.getCentreY(), rail.getWidth(), 1.0f);

    const double span = 7.0;
    const auto xFor = [&] (double midi)
    {
        const double t = (midi - ((double) centreNote - span)) / (span * 2.0);
        return rail.getX() + (float) t * rail.getWidth();
    };

    g.setFont (juce::FontOptions (12.0f));
    const int nearest = centreNote;
    g.setFont (juce::FontOptions (13.0f));

    for (int midi = nearest - 6; midi <= nearest + 6; ++midi)
    {
        const float x = xFor ((double) midi);

        if (x < rail.getX() + 10.0f || x > rail.getRight() - 10.0f)
            continue;

        const bool here = midi == nearest;
        g.setColour (here ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
        g.setFont (juce::Font (juce::FontOptions (here ? 14.0f : 12.0f).withStyle (here ? "Bold" : "Plain")));
        g.drawText (noteNameForMidi (midi),
                    juce::Rectangle<float> (x - 18.0f, rail.getY(), 36.0f, rail.getHeight() - 2.0f),
                    juce::Justification::centred, false);
    }

    // The centre line and the cents marker always use the Tuner colour, so they show on
    // black even when the note is in tune or nothing is heard (when the note text turns white).
    const auto line = Accents::get (Accents::tuner);
    g.setColour (line);
    g.fillRect (centre - 1.0f, rail.getY(), 2.0f, rail.getHeight());

    const float meterMid = meter.getCentreY();
    g.setColour (juce::Colour (0xff2a2e32));
    g.fillRoundedRectangle (meter.getX(), meterMid - 3.0f, meter.getWidth(), 6.0f, 2.0f);
    const float zone = meter.getWidth() * (5.0f / 100.0f);
    g.setColour (juce::Colour (0xff1a1a1a));
    g.fillRoundedRectangle (meter.getCentreX() - zone, meterMid - 3.0f, zone * 2.0f, 6.0f, 2.0f);
    g.setColour (juce::Colour (0xff6e7681));
    g.fillRect (meter.getCentreX() - 0.5f, meter.getY() + 4.0f, 1.0f, meter.getHeight() - 8.0f);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("-50", juce::Rectangle<float> (meter.getX(), meter.getBottom() - 12.0f, 28.0f, 12.0f), juce::Justification::centredLeft, false);
    g.drawText ("+50", juce::Rectangle<float> (meter.getRight() - 28.0f, meter.getBottom() - 12.0f, 28.0f, 12.0f), juce::Justification::centredRight, false);

    const float x = meter.getCentreX() + meter.getWidth() * 0.5f * ((float) shownCents / 50.0f);
    const auto sign = shownCents > 0 ? juce::String ("+") : juce::String();
    g.setColour (line);
    g.fillRoundedRectangle (x - 1.5f, meter.getY() + 1.0f, 3.0f, meter.getHeight() - 14.0f, 1.0f);
    g.setColour (ink);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (sign + juce::String (shownCents) + " ct",
                juce::Rectangle<float> (noteRow.getCentreX() + 36.0f, noteRow.getY(), 64.0f, noteRow.getHeight()),
                juce::Justification::centredLeft, false);
}

void MainComponent::TunerPanel::resized()
{
    auto row = getLocalBounds().reduced (8, 4).removeFromTop (26);
    // The pages first, as the other devices' tabs are: Tuner and Auto-Tune. Then, on the Tuner
    // page, its On/Off; on both, the A pitch and the source they read. Auto-Tune has its own
    // On/Off on the row under these.
    tunerMode.setBounds (row.removeFromLeft (64));
    row.removeFromLeft (4);
    autoMode.setBounds (row.removeFromLeft (88));
    row.removeFromLeft (14);
    powerButton.setVisible (! autoShown);

    if (! autoShown)
    {
        powerButton.setBounds (row.removeFromLeft (48));
        row.removeFromLeft (10);
    }

    const int boxH = juce::jmin (26, row.getHeight());
    pitchCaption.setBounds (row.removeFromLeft (16));
    row.removeFromLeft (4);
    pitchBox.setBounds (row.removeFromLeft (78).withSizeKeepingCentre (78, boxH));
    row.removeFromLeft (8);
    // The source list keeps room for its text; the key readout on the right gives way first.
    const int keyW = juce::jlimit (0, 120, row.getWidth() - 140);
    const int sourceW = juce::jlimit (juce::jmin (70, juce::jmax (0, row.getWidth())), 140, row.getWidth() - keyW - 8);
    sourceBox.setBounds (row.removeFromLeft (sourceW).withSizeKeepingCentre (sourceW, boxH));
    row.removeFromLeft (8);
    keyReadout.setBounds (row.removeFromRight (juce::jmin (keyW, juce::jmax (0, row.getWidth()))));

    if (autoPage != nullptr)
        autoPage->setBounds (getLocalBounds().withTrimmedTop (32));
}

void MainComponent::followTuner()
{
    if (! tunerOpen)
        return;

    const auto now = juce::Time::getMillisecondCounterHiRes();

    if (now - tunerFollowMs < 70.0)
        return;

    tunerFollowMs = now;
    refreshTuner();
}

void MainComponent::refreshTuner()
{
    if (! tunerOpen || ! tunerPanel.isOn())
        return;

    // An instrument or the microphone has the tuner; tickTuner reads it.
    if (tunerLiveSource > LiveTaps::clip)
        return;

    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].audio == nullptr
        || clips[(size_t) row].sampleRate <= 0.0)
    {
        tunerPanel.setReading ({}, 0, {}, -1.0);
        return;
    }

    const auto& clip = clips[(size_t) row];
    const int start = keptStart (clip);
    const int end = keptEnd (clip);
    int toneStart = start;
    int toneEnd = end;
    const bool follow = playingRow == row && playheadShown >= 0.0 && transport.isPlaying();

    if (follow)
    {
        const int at = start + (int) std::llround (playheadShown * clip.sampleRate);
        // Enough for the pitch reader at this rate (it wants 4096 samples at 44.1 kHz), and a
        // quarter second so a kick or a bass note shows enough cycles.
        const int window = juce::jmax ((int) std::ceil (4096.0 * clip.sampleRate / 44100.0) + 8,
                                       (int) std::llround (clip.sampleRate * 0.25));
        toneStart = juce::jlimit (start, juce::jmax (start, end - 1), at - window / 2);
        toneEnd = juce::jlimit (toneStart + 1, end, toneStart + window);
    }

    // The audio is read as recorded, then moved by the clip's Pitch edit to what is heard.
    const auto tone = transposeMark (measurePitch (*clip.audio, clip.sampleRate, toneStart, toneEnd, (double) concertA),
                                     clip.pitch);

    if (tunerClipId != clip.id)
    {
        tunerPanel.parkAtA();
        resetTunerPitchTracker();
        tunerClipId = clip.id;
    }

    // The clip list's key, found by analysis or typed in, is the one shown, so the two agree.
    // Without one, the tuner works it out once per clip and kept region, away from the message
    // thread, and writes it into the list. A clip with no clear key (drums, noise) is
    // remembered as blank instead of being tried again while it plays.
    if (clip.key.isNotEmpty())
    {
        tunerKey = clip.key;
        tunerKeyTag = "list|" + clip.id + "|" + clip.key;
    }
    else
    {
        const auto tag = clip.id + "|" + juce::String (start) + "|" + juce::String (end) + "|" + juce::String (concertA)
                       + "|" + juce::String ((juce::pointer_sized_int) clip.audio.get());

        if (tag != tunerKeyTag)
        {
            tunerKeyTag = tag;
            tunerKey.clear();
            const auto generation = ++tunerKeyGeneration;
            const auto audio = clip.audio;
            const auto rate = clip.sampleRate;
            const auto a = (double) concertA;
            const auto id = clip.id;

            analysis.addJob (new FnJob ([safe = juce::Component::SafePointer<MainComponent> (this), audio, rate, start, end, a, tag, generation, id]
            {
                const auto key = detectKey (*audio, rate, start, end, a);

                juce::MessageManager::callAsync ([safe, key, tag, generation, id, audio, start, end]
                {
                    if (safe == nullptr || ! safe->alive)
                        return;

                    const int index = safe->indexOf (id);

                    if (key.isNotEmpty() && index >= 0)
                    {
                        auto& current = safe->clips[(size_t) index];

                        if (current.key.isEmpty() && ! current.keyEdited && current.audio == audio
                            && keptStart (current) == start && keptEnd (current) == end)
                        {
                            current.key = key;
                            syncFieldTags (current);
                            safe->table.repaint();
                            safe->storeClipList();
                        }
                    }

                    if (safe->tunerKeyGeneration != generation || safe->tunerKeyTag != tag)
                        return;

                    safe->tunerKey = key;
                    safe->refreshTuner();
                });
            }), true);
        }
    }

    tunerPanel.setReading (tone.ok ? tone.note : juce::String(), tone.cents, transposeKey (tunerKey, clip.pitch),
                           tone.ok ? tone.midi : -1.0);
}

MainComponent::SpectrumPanel::SpectrumPanel()
{
    for (auto* button : { &clipMode, &liveMode })
    {
        styleMetaButton (*button);
        button->setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
        button->setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
        button->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    styleMetaButton (powerButton);
    powerButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    powerButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    powerButton.setMouseClickGrabsKeyboardFocus (false);
    powerButton.setClickingTogglesState (true);
    powerButton.setToggleState (true, juce::dontSendNotification);
    powerButton.onClick = [this]
    {
        powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");

        if (onPower)
            onPower (powerButton.getToggleState());
    };
    addAndMakeVisible (powerButton);
    powerButton.setTooltip ("Turn the spectrum on or off. Off, it stops reading.");
    clipMode.setToggleState (true, juce::dontSendNotification);
    clipMode.setTooltip ("Clip. The averaged spectrum of the selected clip, standing still.");
    liveMode.setTooltip ("Live. The spectrum of what is playing right now, moving with the sound.");
    clipMode.onClick = [this] { chooseLive (false); };
    liveMode.onClick = [this] { chooseLive (true); };

    const auto names = LiveTaps::sourceNames();

    for (int index = 0; index < names.size(); ++index)
        if (index != LiveTaps::synth)
            sourceBox.addItem (names[index], index + 1);

    sourceBox.setSelectedId (LiveTaps::output + 1, juce::dontSendNotification);
    sourceBox.setTooltip ("What the live spectrum listens to: the whole output, or one part of the mix.");
    sourceBox.setMouseClickGrabsKeyboardFocus (false);
    sourceBox.onChange = [this]
    {
        liveShown.clear();
        livePeak.clear();

        if (onModeChange)
            onModeChange();

        repaint();
    };
    addChildComponent (sourceBox);
}

void MainComponent::SpectrumPanel::chooseLive (bool on)
{
    live = on;
    clipMode.setToggleState (! on, juce::dontSendNotification);
    liveMode.setToggleState (on, juce::dontSendNotification);
    sourceBox.setVisible (on);
    liveShown.clear();
    livePeak.clear();
    resized();

    if (onModeChange)
        onModeChange();

    repaint();
}

void MainComponent::SpectrumPanel::setLive (const std::vector<float>& shownDb, const std::vector<float>& peakDb)
{
    liveShown = shownDb;
    livePeak = peakDb;
    repaint();
}

void MainComponent::SpectrumPanel::resized()
{
    auto row = getLocalBounds().reduced (8, 4).removeFromTop (22);
    powerButton.setBounds (row.removeFromLeft (44));
    liveMode.setBounds (row.removeFromRight (48));
    row.removeFromRight (4);
    clipMode.setBounds (row.removeFromRight (48));
    row.removeFromRight (6);

    if (live)
        sourceBox.setBounds (row.removeFromRight (juce::jmin (112, juce::jmax (0, row.getWidth() / 2))));
}

void MainComponent::SpectrumPanel::setReading (const std::vector<float>& db, double low, double high, double peak, bool ok)
{
    columns = db;
    lowHz = low;
    highHz = juce::jmax (low + 1.0, high);
    peakHz = peak;
    haveSpectrum = ok && ! columns.empty();
    repaint();
}

void MainComponent::SpectrumPanel::setConcert (int hz)
{
    concertPitch = hz >= 400 && hz <= 480 ? hz : 440;
    repaint();
}

juce::Rectangle<float> MainComponent::SpectrumPanel::plotBounds() const
{
    auto area = getLocalBounds().toFloat().reduced (8.0f, 4.0f);
    area.removeFromTop (26.0f);
    area.removeFromBottom (16.0f);
    return area.reduced (0.0f, 2.0f);
}

double MainComponent::SpectrumPanel::hzForX (float x) const
{
    const auto plot = plotBounds();
    const float width = juce::jmax (1.0f, plot.getWidth());
    const float t = juce::jlimit (0.0f, 1.0f, (x - plot.getX()) / width);
    const double low = live ? 20.0 : lowHz;
    const double high = live ? 20000.0 : highHz;
    const double logMin = std::log (juce::jmax (1.0, low));
    const double logMax = std::log (juce::jmax (low + 1.0, high));
    return std::exp (logMin + (double) t * (logMax - logMin));
}

int MainComponent::SpectrumPanel::columnForX (float x) const
{
    const auto& shown = live ? liveShown : columns;

    if (shown.empty())
        return 0;

    const auto plot = plotBounds();
    const float width = juce::jmax (1.0f, plot.getWidth());
    const float t = juce::jlimit (0.0f, 0.9999f, (x - plot.getX()) / width);
    return juce::jlimit (0, (int) shown.size() - 1, (int) std::floor (t * (float) shown.size()));
}

void MainComponent::SpectrumPanel::mouseMove (const juce::MouseEvent& event)
{
    hovering = true;
    hoverX = event.position.x;
    repaint();
}

void MainComponent::SpectrumPanel::mouseExit (const juce::MouseEvent&)
{
    hovering = false;
    repaint();
}

void MainComponent::SpectrumPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));
    auto area = getLocalBounds().toFloat().reduced (8.0f, 4.0f);
    auto heading = area.removeFromTop (22.0f).toNearestInt();
    heading.setRight (live ? sourceBox.getX() - 8 : clipMode.getX() - 8);
    area.removeFromTop (4.0f);
    auto axis = area.removeFromBottom (16.0f);
    const auto plot = plotBounds();

    const auto& shown = live ? liveShown : columns;
    const bool haveData = live ? ! liveShown.empty() : haveSpectrum;
    const double low = live ? 20.0 : lowHz;
    const double high = live ? 20000.0 : highHz;
    // Clip mode is relative to the loudest frequency; live mode reads dB below full scale.
    const float floorDb = live ? -96.0f : -72.0f;
    const float ceilingDb = 0.0f;
    double peak = peakHz;

    if (live && haveData)
    {
        int loudest = 0;

        for (int i = 1; i < (int) shown.size(); ++i)
            if (shown[(size_t) i] > shown[(size_t) loudest])
                loudest = i;

        peak = shown[(size_t) loudest] > -70.0f
                   ? low * std::pow (high / low, ((double) loudest + 0.5) / (double) shown.size())
                   : 0.0;
    }

    const auto font = juce::Font (juce::FontOptions (14.5f));
    g.setFont (font);
    const auto peakNote = haveData && peak > 0.0 ? noteTextForHz (peak, (double) concertPitch) : juce::String();
    const juce::String peakFreq = haveData && peak > 0.0 ? frequencyText (peak) : juce::String();
    const float noteW = peakNote.isEmpty() ? 0.0f : juce::GlyphArrangement::getStringWidth (font, peakNote);
    const float gapW = peakNote.isEmpty() ? 0.0f : juce::GlyphArrangement::getStringWidth (font, "  ");
    const float freqW = peakFreq.isEmpty() ? 0.0f : juce::GlyphArrangement::getStringWidth (font, peakFreq);

    auto peakArea = heading;

    if (hovering && haveData)
    {
        const int reserved = juce::jmin (heading.getWidth() - 80, (int) std::ceil (noteW + gapW + freqW) + 12);
        peakArea = heading.removeFromLeft (juce::jmax (80, reserved));
    }

    float textX = (float) peakArea.getX();
    const float textY = (float) peakArea.getY();
    const float textH = (float) peakArea.getHeight();
    const float textRight = (float) peakArea.getRight();

    auto piece = [&] (const juce::String& text, float width, juce::Colour colour)
    {
        if (width <= 0.0f || textX >= textRight - 1.0f)
            return;

        g.setColour (colour);
        g.drawText (text, juce::Rectangle<float> (textX, textY, juce::jmin (width, textRight - textX), textH),
                    juce::Justification::centredLeft, false);
        textX += width;
    };

    piece (peakNote, noteW, Accents::get (Accents::spectrum));
    piece ("  ", gapW, juce::Colour (0xffe7e9ea));
    piece (peakFreq, freqW, juce::Colour (0xffe7e9ea));

    if (hovering && haveData)
    {
        const double hz = hzForX (hoverX);
        const int db = juce::roundToInt (shown[(size_t) columnForX (hoverX)]);
        const auto hoverNote = noteTextForHz (hz, (double) concertPitch);
        juce::String readout = frequencyText (hz) + "   " + juce::String (db) + " dB";

        if (hoverNote.isNotEmpty())
            readout = hoverNote + "   " + readout;

        g.setColour (juce::Colour (0xffe7e9ea));
        g.drawText (readout, heading, juce::Justification::centredRight, true);
    }

    const double logMin = std::log (juce::jmax (1.0, low));
    const double logSpan = std::log (juce::jmax (low + 1.0, high)) - logMin;
    const struct
    {
        double hz;
        const char* text;
    } marks[] = {
        { 50.0, "50" }, { 100.0, "100" }, { 200.0, "200" }, { 500.0, "500" },
        { 1000.0, "1k" }, { 2000.0, "2k" }, { 5000.0, "5k" }, { 10000.0, "10k" }
    };
    float lastLabel = -100.0f;

    for (const auto& mark : marks)
    {
        if (logSpan <= 0.0 || mark.hz < low || mark.hz > high)
            continue;

        const float t = (float) ((std::log (mark.hz) - logMin) / logSpan);
        const float x = plot.getX() + t * plot.getWidth();

        if (x < plot.getX() + 6.0f || x > plot.getRight() - 6.0f)
            continue;

        g.setColour (juce::Colour (0xff2a2e32));
        g.fillRect (x, plot.getY(), 1.0f, plot.getHeight());

        if (x - lastLabel < 28.0f)
            continue;

        lastLabel = x;
        g.setColour (juce::Colour (0xff6e7681));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (mark.text, juce::Rectangle<int> ((int) std::lround (x) - 18, (int) axis.getY(), 36, (int) axis.getHeight()),
                    juce::Justification::centred, false);
    }

    const auto yFor = [&] (float db)
    {
        const float raised = juce::jlimit (0.0f, 1.0f, (db - floorDb) / (ceilingDb - floorDb));
        return plot.getBottom() - raised * juce::jmax (1.0f, plot.getHeight() - 1.0f);
    };

    if (live)
    {
        // Level lines every 24 dB.
        g.setFont (juce::FontOptions (10.0f));

        for (float db = -24.0f; db > floorDb; db -= 24.0f)
        {
            const float y = std::round (yFor (db));
            g.setColour (juce::Colour (0xff1c2024));
            g.fillRect (plot.getX(), y, plot.getWidth(), 1.0f);
            g.setColour (juce::Colour (0xff545d63));
            g.drawText (juce::String ((int) db), juce::Rectangle<float> (plot.getRight() - 30.0f, y - 12.0f, 28.0f, 11.0f),
                        juce::Justification::centredRight, false);
        }
    }

    if (! haveData)
    {
        g.setColour (juce::Colour (0xff6e7681));
        g.setFont (juce::FontOptions (14.5f));
        g.drawText (live ? "Play something" : "No reading", plot.toNearestInt(), juce::Justification::centred, false);
        return;
    }

    const auto pathFor = [&] (const std::vector<float>& values, float& firstX, float& lastX)
    {
        juce::Path curve;

        for (int i = 0; i < (int) values.size(); ++i)
        {
            const float t = ((float) i + 0.5f) / (float) values.size();
            const float x = plot.getX() + t * plot.getWidth();
            const float y = yFor (values[(size_t) i]);

            if (i == 0)
            {
                firstX = x;
                curve.startNewSubPath (x, y);
            }
            else
                curve.lineTo (x, y);

            lastX = x;
        }

        return curve;
    };

    float firstX = plot.getX();
    float lastX = plot.getRight();
    const auto curve = pathFor (shown, firstX, lastX);
    juce::Path fill (curve);
    fill.lineTo (lastX, plot.getBottom());
    fill.lineTo (firstX, plot.getBottom());
    fill.closeSubPath();
    g.setColour (live ? juce::Colour (0xff23262b) : juce::Colour (0xff16181a));
    g.fillPath (fill);
    g.setColour (juce::Colour (0xffe7e9ea));
    g.strokePath (curve, juce::PathStrokeType (1.25f));

    if (live && livePeak.size() == shown.size())
    {
        float peakFirst = 0.0f;
        float peakLast = 0.0f;
        g.setColour (Accents::get (Accents::spectrum).withAlpha (0.55f));
        g.strokePath (pathFor (livePeak, peakFirst, peakLast), juce::PathStrokeType (1.0f));
    }

    if (hovering)
    {
        const float x = juce::jlimit (plot.getX(), plot.getRight(), hoverX);
        g.setColour (juce::Colour (0xff9197a1));
        g.fillRect (x, plot.getY(), 1.0f, plot.getHeight());
    }

    if (peak >= low && peak <= high && logSpan > 0.0)
    {
        const float t = (float) ((std::log (peak) - logMin) / logSpan);
        const float x = plot.getX() + juce::jlimit (0.0f, 1.0f, t) * plot.getWidth();
        g.setColour (Accents::get (Accents::spectrum));
        g.fillRect (x - 1.0f, plot.getY(), 2.0f, plot.getHeight());
    }
}

void MainComponent::tickLive()
{
    finishStalledTakes();

    const auto& taps = outputLevel.liveTaps();
    const double rate = taps.getRate();

    if (spectrumOpen && spectrumPanel.isOn() && spectrumPanel.isLive() && spectrumPanel.isShowing())
    {
        std::vector<float> recent (4096);
        const int source = spectrumPanel.liveSource();
        const auto written = taps.written (source);
        // A source that stopped delivering shows nothing rather than its last sound frozen.
        const int have = written != spectrumWritten ? taps.read (source, recent.data(), (int) recent.size()) : 0;
        spectrumWritten = written;
        spectrumSmooth.feed (liveSpectrumColumns (recent.data(), have, rate, 168, 20.0, 20000.0));
        spectrumPanel.setLive (spectrumSmooth.shown, spectrumSmooth.peak);
    }

    if (eqOpen && eqPanel.isShowing())
    {
        // The EQ works on a mix channel or on a clip; the analyzer listens to the same thing.
        static constexpr int tapForChannel[] = { LiveTaps::drums, LiveTaps::sequencer, LiveTaps::synth, LiveTaps::roll,
                                                 LiveTaps::sampler, LiveTaps::looper, LiveTaps::vocoder };
        const int channel = effectRoute[routeEq].bus;
        const bool onChannel = channel >= 0 && channel < effectBusCount;
        const int row = onChannel ? -1 : effectClipRow (routeEq);
        const bool playing = onChannel || (transport.isPlaying() && playingRow >= 0 && playingRow == row);

        if (playing)
        {
            std::vector<float> recent (4096);
            const int have = taps.read (onChannel ? tapForChannel[channel] : (int) LiveTaps::clip,
                                        recent.data(), (int) recent.size());
            eqSmooth.feed (liveSpectrumColumns (recent.data(), have, rate, 200, 20.0, 20000.0), 3.0f);
            eqPanel.setAnalyzer (eqSmooth.shown, true);
            eqStaticId.clear();
        }
        else if (row >= 0 && row < (int) clips.size() && clips[(size_t) row].audio != nullptr)
        {
            const auto& clip = clips[(size_t) row];
            const auto id = clip.id + ":" + juce::String (keptStart (clip)) + ":" + juce::String (keptEnd (clip));

            if (id != eqStaticId)
            {
                eqStaticId = id;
                eqSmooth.clear();
                eqPanel.setAnalyzer (spreadSpectrum (measureSpectrum (*clip.audio, clip.sampleRate, keptStart (clip), keptEnd (clip)), 200),
                                     false);
            }
        }
        else if (eqStaticId.isNotEmpty() || ! eqSmooth.shown.empty())
        {
            eqStaticId.clear();
            eqSmooth.clear();
            eqPanel.setAnalyzer ({}, false);
        }
    }

    tickTuner();
}

int MainComponent::resolveTunerSource()
{
    const int chosen = tunerPanel.chosenSource();

    if (chosen >= 0)
        return chosen;

    // Auto: an instrument that is playing, then the open microphone, then the clip.
    const auto& taps = outputLevel.liveTaps();
    const double now = juce::Time::getMillisecondCounterHiRes();
    constexpr float audible = 0.003f;

    for (const int source : { (int) LiveTaps::sampler, (int) LiveTaps::synth, (int) LiveTaps::roll, (int) LiveTaps::mic })
    {
        if (source == LiveTaps::mic)
        {
            // Only a microphone that is still delivering counts.
            const auto written = taps.written (LiveTaps::mic);
            const bool moving = written != tunerMicWritten;
            tunerMicWritten = written;

            if (! moving)
                continue;
        }

        if (taps.level (source) > audible)
        {
            tunerHeldMs = now;
            return source;
        }
    }

    // Hold a live source through short gaps between notes.
    if (tunerLiveSource > LiveTaps::clip && now - tunerHeldMs < 1500.0)
        return tunerLiveSource;

    return LiveTaps::clip;
}

bool MainComponent::analysisWantsMic() const
{
    return (tunerOpen && tunerPanel.isOn() && ! tunerPanel.showsAuto() && tunerPanel.chosenSource() == LiveTaps::mic)
        || (spectrumOpen && spectrumPanel.isOn() && spectrumPanel.isLive() && spectrumPanel.liveSource() == LiveTaps::mic);
}

void MainComponent::refreshTunerMic()
{
    const bool wantsMic = analysisWantsMic();
    outputLevel.setTunerMic (wantsMic);

    if (wantsMic == analysisMicArmed)
        return;

    analysisMicArmed = wantsMic;

    // Only an input this opened is closed again; releasing leaves it open while anything else wants it.
    if (wantsMic)
        armVocoderInput (true);
    else
        releaseVocoderInput();
}

void MainComponent::tickTuner()
{
    if (! tunerOpen || ! tunerPanel.isOn() || tunerPanel.showsAuto() || ! tunerPanel.isShowing())
        return;

    const auto& taps = outputLevel.liveTaps();
    const int source = resolveTunerSource();

    if (source != tunerLiveSource)
    {
        tunerLiveSource = source;
        tunerHistoryFill = 0;
        tunerHistoryAt = 0;
        tunerSeen = taps.written (source);
        tunerKey.clear();
        tunerKeyTag.clear();
        ++tunerKeyGeneration;
        tunerKeyTicks = 0;
        tunerQuietTicks = 0;
        tunerPanel.parkAtA();
        resetTunerPitchTracker();

        if (source == LiveTaps::clip)
        {
            tunerClipId.clear();
            refreshTuner();
        }
    }

    if (source == LiveTaps::clip)
        return;

    const double rate = taps.getRate();
    const int historySize = juce::jmax (1, (int) (rate * 8.0));

    if ((int) tunerHistory.size() != historySize)
    {
        tunerHistory.assign ((size_t) historySize, 0.0f);
        tunerHistoryAt = 0;
        tunerHistoryFill = 0;
    }

    // Keep the last eight seconds that sounded, for the key.
    const juce::uint32 written = taps.written (source);
    // Stay clear of the block the audio thread is writing.
    const int fresh = (int) juce::jmin ((juce::uint32) (LiveTaps::ringSize - 4096), written - tunerSeen);
    const bool moving = written != tunerSeen;
    tunerSeen = written;
    // The pitch reader wants about 4096 samples at 44.1 kHz, more at higher rates.
    std::vector<float> recent ((size_t) juce::jlimit (8192, LiveTaps::ringSize - 4096,
                                                      (int) std::ceil (4096.0 * rate / 44100.0) + 64));
    const int have = taps.read (source, recent.data(), (int) recent.size());
    double sum = 0.0;
    const int tail = juce::jmin (have, 2048);

    for (int index = have - tail; index < have; ++index)
        sum += (double) recent[(size_t) index] * (double) recent[(size_t) index];

    const float rms = tail > 0 ? (float) std::sqrt (sum / (double) tail) : 0.0f;

    // A source that stopped delivering (a closed mic, the vocoder turned off) counts as quiet.
    if (rms < 0.002f || ! moving)
    {
        if (++tunerQuietTicks > 8)
            tunerPanel.setReading ({}, 0, tunerKey, -1.0);

        return;
    }

    tunerQuietTicks = 0;

    if (fresh > 0)
    {
        std::vector<float> chunk ((size_t) fresh);
        const int got = taps.read (source, chunk.data(), fresh);

        for (int index = 0; index < got; ++index)
        {
            tunerHistory[(size_t) tunerHistoryAt] = chunk[(size_t) index];
            tunerHistoryAt = (tunerHistoryAt + 1) % historySize;
        }

        tunerHistoryFill = juce::jmin (historySize, tunerHistoryFill + got);
    }

    juce::AudioBuffer<float> heard (1, juce::jmax (1, have));
    heard.copyFrom (0, 0, recent.data(), have);
    const auto tone = measurePitch (heard, rate, 0, have, (double) concertA);

    // Once a second, the key of the last eight seconds, worked out on the analysis thread.
    if (++tunerKeyTicks >= 30 && tunerHistoryFill >= (int) (rate * 1.5) && ! tunerKeyBusy)
    {
        tunerKeyTicks = 0;
        auto history = std::make_shared<juce::AudioBuffer<float>> (1, tunerHistoryFill);
        const int first = (tunerHistoryAt - tunerHistoryFill + historySize) % historySize;
        const int before = juce::jmin (tunerHistoryFill, historySize - first);
        history->copyFrom (0, 0, tunerHistory.data() + first, before);

        if (before < tunerHistoryFill)
            history->copyFrom (0, before, tunerHistory.data(), tunerHistoryFill - before);

        tunerKeyBusy = true;
        const auto generation = tunerKeyGeneration;
        const auto a = (double) concertA;

        analysis.addJob (new FnJob ([safe = juce::Component::SafePointer<MainComponent> (this), history, rate, a, generation]
        {
            const auto key = detectKey (*history, rate, 0, history->getNumSamples(), a);

            juce::MessageManager::callAsync ([safe, key, generation]
            {
                if (safe == nullptr || ! safe->alive)
                    return;

                safe->tunerKeyBusy = false;

                if (safe->tunerKeyGeneration == generation && key.isNotEmpty())
                    safe->tunerKey = key;
            });
        }), true);
    }

    tunerPanel.setReading (tone.ok ? tone.note : juce::String(), tone.cents, tunerKey, tone.ok ? tone.midi : -1.0);
}

void MainComponent::refreshSpectrum()
{
    if (! spectrumOpen)
        return;

    if (! spectrumPanel.isOn())
    {
        spectrumPanel.setReading ({}, 20.0, 20000.0, 0.0, false);
        return;
    }

    const int row = activeRow();

    if (row < 0 || row >= (int) clips.size() || clips[(size_t) row].audio == nullptr
        || clips[(size_t) row].sampleRate <= 0.0)
    {
        spectrumPanel.setReading ({}, 20.0, 20000.0, 0.0, false);
        return;
    }

    const auto& clip = clips[(size_t) row];
    const auto reading = measureSpectrum (*clip.audio, clip.sampleRate, keptStart (clip), keptEnd (clip));
    spectrumPanel.setReading (reading.db, reading.minHz, reading.maxHz, reading.peakHz, reading.ok);
}

MainComponent::EqPanel::EqPanel()
{
    setOpaque (true);
    quiet = true;

    auto styleCaption = [] (juce::Label& label, const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (juce::FontOptions (14.5f));
        label.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
        label.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        label.setJustificationType (juce::Justification::centredRight);
        label.setInterceptsMouseClicks (false, false);
    };

    auto styleReadout = [] (juce::Label& label)
    {
        label.setFont (juce::FontOptions (14.5f));
        label.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
        label.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        label.setJustificationType (juce::Justification::centredLeft);
        label.setInterceptsMouseClicks (false, false);
    };

    styleCaption (lowCaption, "Low");
    styleCaption (highCaption, "High");
    styleReadout (lowReadout);
    styleReadout (highReadout);
    addAndMakeVisible (lowCaption);
    addAndMakeVisible (highCaption);
    addAndMakeVisible (lowReadout);
    addAndMakeVisible (highReadout);
    wireSlider (lowSlider);
    wireSlider (highSlider);
    addAndMakeVisible (lowSlider);
    addAndMakeVisible (highSlider);
    curveBox.addItem ("Gentle", 1);
    curveBox.addItem ("Smooth", 2);
    curveBox.addItem ("Steep", 3);
    curveBox.setSelectedId (2, juce::dontSendNotification);
    curveBox.setMouseClickGrabsKeyboardFocus (false);
    addAndMakeVisible (curveBox);
    styleMetaButton (powerButton);
    powerButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    powerButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    powerButton.setMouseClickGrabsKeyboardFocus (false);
    powerButton.setClickingTogglesState (true);
    powerButton.setToggleState (true, juce::dontSendNotification);
    powerButton.onClick = [this]
    {
        if (quiet)
            return;

        powerButton.setButtonText (powerButton.getToggleState() ? "On" : "Off");

        if (onBegin)
            onBegin();

        refreshReadout();
        repaint();

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };
    addAndMakeVisible (powerButton);
    powerButton.setVisible (false);
    defaultEqPoints (point);

    for (int index = 0; index < eqPointCount; ++index)
    {
        pointButton[index].setButtonText (juce::String (index + 1));
        styleMetaButton (pointButton[index]);
        pointButton[index].setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
        pointButton[index].setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
        pointButton[index].setMouseClickGrabsKeyboardFocus (false);
        pointButton[index].setClickingTogglesState (false);
        pointButton[index].onClick = [this, index] { pickPoint (index); };
        pointButton[index].setTooltip ("Turn this filter on or off. With every number off, EQ is off. A dot shows only while it is on.");
        addAndMakeVisible (pointButton[index]);
    }

    styleMetaButton (masterButton);
    masterButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9197a1));
    masterButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
    masterButton.setMouseClickGrabsKeyboardFocus (false);
    masterButton.setClickingTogglesState (false);
    masterButton.setTooltip ("Turn EQ on or off. Off turns every number off; On brings back the ones that were on.");
    masterButton.onClick = [this] { togglePoints(); };
    addAndMakeVisible (masterButton);

    typeBox.addItem ("Bell", 1);
    typeBox.addItem ("Notch", 2);
    typeBox.addItem ("Low cut", 3);
    typeBox.addItem ("High cut", 4);
    typeBox.addItem ("Low shelf", 5);
    typeBox.addItem ("High shelf", 6);
    typeBox.setMouseClickGrabsKeyboardFocus (false);
    typeBox.setTooltip ("Filter shape for the selected point.");
    typeBox.onChange = [this]
    {
        if (quiet)
            return;

        const int id = typeBox.getSelectedId();

        if (id <= 0)
            return;

        if (onBegin)
            onBegin();

        point[shownPointIndex].type = juce::jlimit (0, 5, id - 1);
        refreshReadout();
        repaint();

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };
    addAndMakeVisible (typeBox);
    slopeBox.addItem ("12 dB", 1);
    slopeBox.addItem ("24 dB", 2);
    slopeBox.addItem ("96 dB", 3);
    slopeBox.setMouseClickGrabsKeyboardFocus (false);
    slopeBox.setTooltip ("How steep a low cut or high cut is. 96 dB per octave is a steep drop. It does not raise the level.");
    slopeBox.onChange = [this]
    {
        if (quiet)
            return;

        if (onBegin)
            onBegin();

        const int choice = slopeBox.getSelectedId();
        point[shownPointIndex].slope = choice == 3 ? 96 : choice == 2 ? 24 : 12;
        refreshReadout();
        repaint();

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };
    addAndMakeVisible (slopeBox);
    const auto setupKnob = [this] (CompKnob& knob, const juce::String& name, float resetValue, const juce::String& tip)
    {
        knob.setNameText (name);
        knob.setTooltip (tip);
        knob.setRange (0.0f, 1.0f, 0.01f, resetValue);
        armKnob (knob);
        addAndMakeVisible (knob);
    };
    setupKnob (freqKnob, "Freq", 0.566f, "Frequency of the selected filter, from 20 Hz to 20 kHz. Drag up or down.");
    setupKnob (gainKnob, "Gain", 0.5f, "Gain of the selected filter, from -12 dB to +12 dB. A notch has no gain. On a low cut or high cut this is the level of the sound you keep. Drag up or down. Double-click returns to 0.");
    setupKnob (qKnob, "Q", 0.26f, "Width of a bell. On a low cut or high cut it sharpens the corner and does not raise the level. Drag up or down.");
    freqKnob.format = [] (float shown)
    {
        const double hz = 20.0 * std::pow (1000.0, juce::jlimit (0.0, 1.0, (double) shown));
        return frequencyText (hz);
    };
    gainKnob.format = [] (float shown)
    {
        const double db = eqMaxGainDb * (juce::jlimit (0.0, 1.0, (double) shown) * 2.0 - 1.0);
        return juce::String (db, 1) + " dB";
    };
    qKnob.format = [] (float shown)
    {
        const double q = 0.3 * std::pow (8.0 / 0.3, juce::jlimit (0.0, 1.0, (double) shown));
        return juce::String (q, 2);
    };
    loadPoint();
    curveBox.onChange = [this]
    {
        if (quiet)
            return;

        if (onBegin)
            onBegin();

        refreshReadout();
        repaint();

        if (onChange)
            onChange();

        if (onEnd)
            onEnd();
    };
    lowSlider.setValue (0.0, juce::dontSendNotification);
    highSlider.setValue (1.0, juce::dontSendNotification);
    clipChip.setTooltip ("Choose Drums, Seq, Synth, Piano, Sampler, Looper, Vocoder, or a clip. Drop a clip to give it its own settings. Switching back keeps what you set.");
    clipChip.onDrop = [this] (const juce::String& id) { if (onClipDrop) onClipDrop (id); };
    clipChip.onPick = [this] (const juce::String& id) { if (onPick) onPick (id); };
    addAndMakeVisible (clipChip);
    refreshReadout();
    quiet = false;
}
