#pragma once

#include <JuceHeader.h>
#include <cmath>

// Eight parametric bands for one clip. The stored sample stays dry.
// Type 0 bell, 1 notch, 2 low cut, 3 high cut, 4 low shelf, 5 high shelf.

inline constexpr int eqPointCount = 8;

struct EqPoint
{
    bool on = false;
    int type = 0;
    float hz = 1000.0f;
    float gainDb = 0.0f;
    float q = 0.7f;
    int slope = 12;
};

struct EqSettings
{
    bool on = false;
    EqPoint point[eqPointCount];

    bool active() const
    {
        if (! on)
            return false;

        for (int index = 0; index < eqPointCount; ++index)
            if (point[index].on)
                return true;

        return false;
    }
};

inline void defaultEqPoints (EqPoint* point)
{
    const float hz[eqPointCount] = { 60.0f, 150.0f, 400.0f, 1000.0f, 2500.0f, 5000.0f, 8000.0f, 12000.0f };
    const int type[eqPointCount] = { 2, 0, 0, 0, 0, 0, 5, 3 };

    for (int index = 0; index < eqPointCount; ++index)
    {
        point[index].on = false;
        point[index].type = type[index];
        point[index].hz = hz[index];
        point[index].gainDb = 0.0f;
        point[index].q = 0.7f;
        point[index].slope = 12;
    }
}

inline int eqNormalizeSlope (int slope)
{
    if (slope >= 96)
        return 96;

    if (slope >= 24)
        return 24;

    return 12;
}

// Low cut and high cut only. 12 dB is one biquad, 24 dB is two, 96 dB is eight.
inline int eqCutPasses (const EqPoint& point)
{
    const int type = juce::jlimit (0, 5, point.type);

    if (type != 2 && type != 3)
        return 1;

    const int slope = eqNormalizeSlope (point.slope);

    if (slope >= 96)
        return 8;

    if (slope >= 24)
        return 2;

    return 1;
}

inline const char* eqTypeName (int type)
{
    switch (juce::jlimit (0, 5, type))
    {
        case 1: return "Notch";
        case 2: return "Low cut";
        case 3: return "High cut";
        case 4: return "Low shelf";
        case 5: return "High shelf";
        default: return "Bell";
    }
}

struct EqBiquad
{
    float b0 = 1.0f;
    float b1 = 0.0f;
    float b2 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
};

inline void setEqBiquad (EqBiquad& stage, double b0, double b1, double b2, double a0, double a1, double a2)
{
    const double inv = a0 == 0.0 ? 1.0 : 1.0 / a0;
    stage.b0 = (float) (b0 * inv);
    stage.b1 = (float) (b1 * inv);
    stage.b2 = (float) (b2 * inv);
    stage.a1 = (float) (a1 * inv);
    stage.a2 = (float) (a2 * inv);
}

inline constexpr float eqMaxGainDb = 12.0f;

// Poles placed where the analog filter has them (Vicanek, "Matched Second Order Digital Filters").
// The usual bilinear design squeezes every curve toward the top octave; these keep the analog shape up to 20 kHz.
struct EqMatched
{
    double a1 = 0.0, a2 = 0.0;
    double A0 = 1.0, A1 = 1.0, A2 = 0.0;
    double p0 = 1.0, p1 = 0.0, p2 = 0.0;

    EqMatched (double w0, double zeta)
    {
        const double decay = std::exp (-zeta * w0);
        a1 = zeta <= 1.0 ? -2.0 * decay * std::cos (w0 * std::sqrt (1.0 - zeta * zeta))
                         : -2.0 * decay * std::cosh (w0 * std::sqrt (zeta * zeta - 1.0));
        a2 = decay * decay;
        A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2);
        A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2);
        A2 = -4.0 * a2;
        p1 = std::sin (w0 * 0.5) * std::sin (w0 * 0.5);
        p0 = 1.0 - p1;
        p2 = 4.0 * p0 * p1;
    }

    double poleSquared() const { return A0 * p0 + A1 * p1 + A2 * p2; }
};

inline EqBiquad designEqPoint (double sampleRate, const EqPoint& point)
{
    EqBiquad stage;
    const double rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
    const double hz = juce::jlimit (20.0, rate * 0.45, (double) point.hz);
    const double q = juce::jlimit (0.2, 12.0, (double) point.q);
    const double gain = juce::jlimit (-(double) eqMaxGainDb, (double) eqMaxGainDb, (double) point.gainDb);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * hz / rate;
    const double cosine = std::cos (w0);
    const double sine = std::sin (w0);
    const double alpha = sine / (2.0 * q);
    const double A = std::pow (10.0, gain / 40.0);
    const int type = juce::jlimit (0, 5, point.type);

    if (type == 1)
    {
        const EqMatched m (w0, 0.5 / q);
        const double k = (1.0 + m.a1 + m.a2) / juce::jmax (1.0e-12, 2.0 - 2.0 * cosine);
        setEqBiquad (stage, k, -2.0 * cosine * k, k, 1.0, m.a1, m.a2);
    }
    else if (type == 2)
    {
        const EqMatched m (w0, 0.5 / q);
        const double b0 = q * std::sqrt (juce::jmax (0.0, m.poleSquared())) / (4.0 * juce::jmax (1.0e-12, m.p1));
        setEqBiquad (stage, b0, -2.0 * b0, b0, 1.0, m.a1, m.a2);
    }
    else if (type == 3)
    {
        const EqMatched m (w0, 0.5 / q);
        const double B0 = m.A0;
        const double B1 = juce::jmax (0.0, (m.poleSquared() * q * q - B0 * m.p0) / juce::jmax (1.0e-12, m.p1));
        const double b0 = 0.5 * (std::sqrt (B0) + std::sqrt (B1));
        setEqBiquad (stage, b0, std::sqrt (B0) - b0, 0.0, 1.0, m.a1, m.a2);
    }
    else if (type == 0)
    {
        // Analog bell (s^2 + s*A/Q + 1) / (s^2 + s/(A*Q) + 1), matched at DC, the centre, and Nyquist.
        const EqMatched m (w0, 0.5 / (A * q));
        const double nyquist = rate * 0.5 / hz;
        const double edge = (1.0 - nyquist * nyquist) * (1.0 - nyquist * nyquist);
        const double atNyquist = (edge + std::pow (nyquist * A / q, 2.0)) / (edge + std::pow (nyquist / (A * q), 2.0));
        const double B0 = m.A0;
        const double B1 = m.A1 * atNyquist;
        const double B2 = (A * A * A * A * m.poleSquared() - B0 * m.p0 - B1 * m.p1) / juce::jmax (1.0e-12, m.p2);
        const double W = 0.5 * (std::sqrt (B0) + std::sqrt (B1));
        const double room = W * W + B2;

        if (room >= 0.0 && W > 1.0e-12)
        {
            const double b0 = 0.5 * (W + std::sqrt (room));
            setEqBiquad (stage, b0, 0.5 * (std::sqrt (B0) - std::sqrt (B1)), -B2 / (4.0 * b0), 1.0, m.a1, m.a2);
        }
        else
        {
            setEqBiquad (stage, 1.0 + alpha * A, -2.0 * cosine, 1.0 - alpha * A,
                         1.0 + alpha / A, -2.0 * cosine, 1.0 - alpha / A);
        }
    }
    else if (type == 4 || type == 5)
    {
        const double slope = juce::jlimit (0.5, 1.0, q / 0.7);
        const double inside = (A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0;
        const double shelf = sine * 0.5 * std::sqrt (juce::jmax (0.0, inside));
        const double twoSqrtA = 2.0 * std::sqrt (A) * shelf;
        const double aPlus = A + 1.0;
        const double aMinus = A - 1.0;

        if (type == 4)
            setEqBiquad (stage,
                         A * (aPlus - aMinus * cosine + twoSqrtA),
                         2.0 * A * (aMinus - aPlus * cosine),
                         A * (aPlus - aMinus * cosine - twoSqrtA),
                         aPlus + aMinus * cosine + twoSqrtA,
                         -2.0 * (aMinus + aPlus * cosine),
                         aPlus + aMinus * cosine - twoSqrtA);
        else
            setEqBiquad (stage,
                         A * (aPlus + aMinus * cosine + twoSqrtA),
                         -2.0 * A * (aMinus + aPlus * cosine),
                         A * (aPlus + aMinus * cosine - twoSqrtA),
                         aPlus - aMinus * cosine + twoSqrtA,
                         2.0 * (aMinus - aPlus * cosine),
                         aPlus - aMinus * cosine - twoSqrtA);
    }

    return stage;
}

inline EqBiquad designEqCut (double sampleRate, int type, double hz, double q)
{
    EqPoint point;
    point.type = type == 3 ? 3 : 2;
    point.hz = (float) hz;
    point.q = (float) q;
    return designEqPoint (sampleRate, point);
}

// Butterworth section Q. These ratios stay flat in the passband. Scaling them
// up with the Q knob stacked a peak (about +60 dB at Q 4 on a 96 dB cut).
inline double eqWallQ (int pass, int passes)
{
    const double order = (double) passes * 2.0;
    const double angle = (2.0 * pass + 1.0) * juce::MathConstants<double>::pi / (2.0 * order);
    const double butter = 1.0 / (2.0 * std::sin (juce::jmax (1.0e-4, angle)));
    return juce::jlimit (0.5, 12.0, butter);
}

inline double eqCutSectionQ (const EqPoint& point, int pass, int passes)
{
    const double user = juce::jlimit (0.2, 12.0, (double) point.q);

    // One section peaks once Q passes 0.707. Hold it there so the corner
    // can sharpen but the level stays on the gain knob.
    if (passes <= 1)
        return juce::jmin (user, 0.7071067811865476);

    const double ease = user < 0.7 ? user / 0.7 : 1.0;
    return juce::jlimit (0.5, 12.0, eqWallQ (pass, passes) * ease);
}

inline EqBiquad designEqPass (double sampleRate, const EqPoint& point, int pass, int passes)
{
    const int type = juce::jlimit (0, 5, point.type);

    if (type != 2 && type != 3)
        return designEqPoint (sampleRate, point);

    auto stage = designEqCut (sampleRate, type, point.hz, eqCutSectionQ (point, pass, passes));

    // Gain is the level of the sound the cut keeps. One section carries it,
    // or an 8-deep wall would apply it eight times.
    if (pass == 0)
    {
        const double level = std::pow (10.0, juce::jlimit (-(double) eqMaxGainDb, (double) eqMaxGainDb, (double) point.gainDb) / 20.0);
        stage.b0 = (float) (stage.b0 * level);
        stage.b1 = (float) (stage.b1 * level);
        stage.b2 = (float) (stage.b2 * level);
    }

    return stage;
}

inline float tickEqBiquad (const EqBiquad& stage, float& z1, float& z2, float sample)
{
    const float y = stage.b0 * sample + z1;
    z1 = stage.b1 * sample - stage.a1 * y + z2;
    z2 = stage.b2 * sample - stage.a2 * y;
    return y;
}

inline double eqBiquadMagnitude (const EqBiquad& stage, double radians)
{
    const double cw = std::cos (radians);
    const double sw = std::sin (radians);
    const double cw2 = std::cos (radians * 2.0);
    const double sw2 = std::sin (radians * 2.0);
    const double realNum = stage.b0 + stage.b1 * cw + stage.b2 * cw2;
    const double imagNum = -(stage.b1 * sw + stage.b2 * sw2);
    const double realDen = 1.0 + stage.a1 * cw + stage.a2 * cw2;
    const double imagDen = -(stage.a1 * sw + stage.a2 * sw2);
    const double den = realDen * realDen + imagDen * imagDen;
    if (den < 1.0e-12)
        return 1.0;

    return std::sqrt ((realNum * realNum + imagNum * imagNum) / den);
}

inline double eqPointGain (const EqSettings& settings, double hz)
{
    if (! settings.on || hz <= 1.0)
        return 1.0;

    double gain = 1.0;
    constexpr double rate = 48000.0;

    for (int index = 0; index < eqPointCount; ++index)
    {
        if (! settings.point[index].on)
            continue;

        const int passes = eqCutPasses (settings.point[index]);
        const double w = 2.0 * juce::MathConstants<double>::pi * juce::jlimit (20.0, 20000.0, hz) / rate;

        for (int pass = 0; pass < passes; ++pass)
        {
            const auto stage = designEqPass (rate, settings.point[index], pass, passes);
            gain *= eqBiquadMagnitude (stage, w);
        }
    }

    return gain;
}

// The response in dB at count points spaced evenly in log frequency from 20 Hz to 20 kHz.
inline void eqCurveDb (const EqSettings& settings, double sampleRate, double* db, int count)
{
    constexpr int maxPasses = 8;
    EqBiquad stage[eqPointCount][maxPasses];
    int passes[eqPointCount] {};

    for (int band = 0; band < eqPointCount; ++band)
    {
        passes[band] = settings.on && settings.point[band].on ? juce::jmin (maxPasses, eqCutPasses (settings.point[band])) : 0;

        for (int pass = 0; pass < passes[band]; ++pass)
            stage[band][pass] = designEqPass (sampleRate, settings.point[band], pass, passes[band]);
    }

    for (int index = 0; index < count; ++index)
    {
        const double t = count > 1 ? (double) index / (double) (count - 1) : 0.0;
        const double hz = 20.0 * std::pow (1000.0, t);
        const double w = 2.0 * juce::MathConstants<double>::pi * juce::jmin (hz, sampleRate * 0.4999) / sampleRate;
        double gain = 1.0;

        for (int band = 0; band < eqPointCount; ++band)
            for (int pass = 0; pass < passes[band]; ++pass)
                gain *= eqBiquadMagnitude (stage[band][pass], w);

        db[index] = 20.0 * std::log10 (juce::jmax (1.0e-9, gain));
    }
}

class EqEngine
{
public:
    void reset()
    {
        for (int band = 0; band < eqPointCount; ++band)
            for (int channel = 0; channel < 2; ++channel)
                for (int pass = 0; pass < eqMaxPasses; ++pass)
                {
                    z1[band][channel][pass] = 0.0f;
                    z2[band][channel][pass] = 0.0f;
                }
    }

    void process (juce::AudioBuffer<float>& buffer, int start, int num, const EqSettings& settings, double sampleRate)
    {
        if (num <= 0 || buffer.getNumChannels() <= 0 || ! settings.active())
            return;

        juce::ScopedNoDenormals noDenormals;
        EqBiquad stage[eqPointCount][eqMaxPasses];
        int passes[eqPointCount] {};

        for (int band = 0; band < eqPointCount; ++band)
        {
            passes[band] = settings.point[band].on ? eqCutPasses (settings.point[band]) : 0;

            for (int pass = 0; pass < passes[band]; ++pass)
                stage[band][pass] = designEqPass (sampleRate, settings.point[band], pass, passes[band]);
        }

        const int channels = juce::jmin (2, buffer.getNumChannels());

        for (int index = 0; index < num; ++index)
        {
            for (int channel = 0; channel < channels; ++channel)
            {
                float sample = buffer.getSample (channel, start + index);

                for (int band = 0; band < eqPointCount; ++band)
                    for (int pass = 0; pass < passes[band]; ++pass)
                        sample = tickEqBiquad (stage[band][pass], z1[band][channel][pass], z2[band][channel][pass], sample);

                buffer.getWritePointer (channel, start)[index] = sample;
            }
        }
    }

private:
    static constexpr int eqMaxPasses = 8;
    float z1[eqPointCount][2][eqMaxPasses] {};
    float z2[eqPointCount][2][eqMaxPasses] {};
};

inline void applyEqBuffer (juce::AudioBuffer<float>& audio, double sampleRate, const EqSettings& settings)
{
    if (! settings.active() || audio.getNumSamples() <= 0)
        return;

    EqEngine engine;
    const int total = audio.getNumSamples();

    for (int done = 0; done < total;)
    {
        const int block = juce::jmin (4096, total - done);
        engine.process (audio, done, block, settings, sampleRate);
        done += block;
    }
}
