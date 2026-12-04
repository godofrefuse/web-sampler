#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>

// A two-pole filter, as the EQ, the band splits, and the loudness weighting use.
struct ToneBiquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    std::array<double, 2> z1 {}, z2 {};

    void reset() { z1 = {}; z2 = {}; }

    // New coefficients, keeping what is in the filter, so a turned knob does not click.
    void take (const ToneBiquad& other) { b0 = other.b0; b1 = other.b1; b2 = other.b2; a1 = other.a1; a2 = other.a2; }

    float run (int channel, float in)
    {
        const double x = in;
        const double y = b0 * x + z1[(size_t) channel];
        z1[(size_t) channel] = b1 * x - a1 * y + z2[(size_t) channel];
        z2[(size_t) channel] = b2 * x - a2 * y;
        return (float) y;
    }

    static ToneBiquad normalised (double b0, double b1, double b2, double a0, double a1, double a2)
    {
        ToneBiquad f;
        f.b0 = b0 / a0; f.b1 = b1 / a0; f.b2 = b2 / a0; f.a1 = a1 / a0; f.a2 = a2 / a0;
        return f;
    }

    static ToneBiquad lowPass (double rate, double freq)
    {
        const double w = 2.0 * juce::MathConstants<double>::pi * freq / rate, c = std::cos (w), a = std::sin (w) / std::sqrt (2.0);
        return normalised ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + a, -2 * c, 1 - a);
    }

    static ToneBiquad highPass (double rate, double freq)
    {
        const double w = 2.0 * juce::MathConstants<double>::pi * freq / rate, c = std::cos (w), a = std::sin (w) / std::sqrt (2.0);
        return normalised ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + a, -2 * c, 1 - a);
    }

    static ToneBiquad bell (double rate, double freq, double q, double db)
    {
        const double A = std::pow (10.0, db / 40.0);
        const double w = 2.0 * juce::MathConstants<double>::pi * freq / rate, c = std::cos (w), a = std::sin (w) / (2.0 * q);
        return normalised (1 + a * A, -2 * c, 1 - a * A, 1 + a / A, -2 * c, 1 - a / A);
    }

    static ToneBiquad shelf (double rate, double freq, double db, bool high)
    {
        const double A = std::pow (10.0, db / 40.0);
        const double w = 2.0 * juce::MathConstants<double>::pi * freq / rate, c = std::cos (w);
        const double a = std::sin (w) / std::sqrt (2.0), root = 2.0 * std::sqrt (A) * a;

        if (high)
            return normalised (A * ((A + 1) + (A - 1) * c + root), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - root),
                               (A + 1) - (A - 1) * c + root, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - root);

        return normalised (A * ((A + 1) - (A - 1) * c + root), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - root),
                           (A + 1) + (A - 1) * c + root, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - root);
    }

    // BS.1770 stage one: the head's high shelf, about +4 dB above 1.5 kHz.
    static ToneBiquad loudnessShelf (double rate)
    {
        const double db = 3.999843853973347, f0 = 1681.974450955533, q = 0.7071752369554196;
        const double k = std::tan (juce::MathConstants<double>::pi * f0 / rate);
        const double vh = std::pow (10.0, db / 20.0);
        const double vb = std::pow (vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;
        ToneBiquad f;
        f.b0 = (vh + vb * k / q + k * k) / a0;
        f.b1 = 2.0 * (k * k - vh) / a0;
        f.b2 = (vh - vb * k / q + k * k) / a0;
        f.a1 = 2.0 * (k * k - 1.0) / a0;
        f.a2 = (1.0 - k / q + k * k) / a0;
        return f;
    }

    // BS.1770 stage two: the lows under about 38 Hz count less.
    static ToneBiquad loudnessHighPass (double rate)
    {
        const double f0 = 38.13547087602444, q = 0.5003270373238773;
        const double k = std::tan (juce::MathConstants<double>::pi * f0 / rate);
        const double a0 = 1.0 + k / q + k * k;
        ToneBiquad f;
        f.b0 = 1.0;
        f.b1 = -2.0;
        f.b2 = 1.0;
        f.a1 = 2.0 * (k * k - 1.0) / a0;
        f.a2 = (1.0 - k / q + k * k) / a0;
        return f;
    }
};

// The name the Chain uses.
using MasterBiquad = ToneBiquad;
