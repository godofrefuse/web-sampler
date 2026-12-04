#pragma once

#include <JuceHeader.h>
#include <cmath>

// Session vocoder. The input (mic, sequencer, or piano roll) opens bands on the
// carrier (the Sampler as it plays). Each carrier band is levelled first, so a dark
// carrier still speaks clearly, and the input level is tracked so a quiet mic and
// loud drums open the bands the same way. Sustain holds a fading sample at a steady
// level while it sounds; Fill adds harmonics and air so a thin sample has every band.
// Formant moves the voice's shape up or down the carrier's bands without changing the
// notes: up sounds smaller and brighter, down bigger and deeper.

// Sharp is the band width. Shown on the panel as the band Q.
inline float vocoderBandQ (float sharp)
{
    const float t = juce::jlimit (0.0f, 1.0f, sharp);
    return 2.5f + t * 9.5f;
}

class VocoderEngine
{
public:
    static constexpr int bandCount = 22;

    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        const float top = (float) juce::jmin (9000.0, rate * 0.42);
        const float low = 110.0f;

        for (int band = 0; band < bandCount; ++band)
        {
            const float t = (float) band / (float) (bandCount - 1);
            bandHz[band] = low * std::pow (top / low, t);
        }

        lastQ = -1.0f;
        attack = follower (0.0015);
        release = follower (0.030);
        carrierAttack = follower (0.004);
        carrierRelease = follower (0.060);
        levelAttack = follower (0.008);
        levelRelease = follower (0.300);
        outAttack = follower (0.001);
        outRelease = follower (0.150);
        reset();
    }

    void reset()
    {
        for (int band = 0; band < bandCount; ++band)
        {
            for (auto& stage : inputFilter[band]) stage.clear();
            for (auto& stage : carrierFilter[band]) stage.clear();
            inputEnv[band] = 0.0f;
            carrierEnv[band] = 0.0f;
        }

        inputLevel = 0.0f;
        carrierLevel = 0.0f;
        outLevel = 0.0f;
        limitGain = 1.0f;
        hissHp.clear();
        noise = 22222u;
    }

    // input: one or two channels of the modulator. carrier: mono. out: mono wet signal.
    void process (const float* inputL, const float* inputR, const float* carrier, float* out, int num, float sharp,
                  float sustain = 0.0f, float fill = 0.0f, float formant = 0.0f)
    {
        if (out == nullptr || num <= 0)
            return;

        if (inputL == nullptr || carrier == nullptr)
        {
            juce::FloatVectorOperations::clear (out, num);
            return;
        }

        retune (vocoderBandQ (sharp));
        juce::ScopedNoDenormals noDenormals;
        sustain = juce::jlimit (0.0f, 1.0f, sustain);
        fill = juce::jlimit (0.0f, 1.0f, fill);
        const float noiseAmount = 0.06f + 0.3f * fill;
        // Up to four bands either way: about an octave and a third.
        const float shift = 4.0f * juce::jlimit (-1.0f, 1.0f, formant);

        for (int index = 0; index < num; ++index)
        {
            const float in = inputR != nullptr ? 0.5f * (inputL[index] + inputR[index]) : inputL[index];
            const float car = carrier[index];

            const float inMag = std::fabs (in);
            inputLevel += (inMag - inputLevel) * (inMag > inputLevel ? levelAttack : levelRelease);
            const float carMag = std::fabs (car);
            carrierLevel += (carMag - carrierLevel) * (carMag > carrierLevel ? carrierAttack : carrierRelease);

            // A little noise rides on the carrier at its own level so S and T sounds come through
            // even on a sine. The band levelling below lifts it only where the carrier is thin.
            float carrierIn = car + nextNoise() * carrierLevel * noiseAmount;

            // Fill: the carrier pushed into a soft clip (odd harmonics) and folded (even ones),
            // at the carrier's own level, so a sine-like pad or a dull sample reaches the top bands.
            if (fill > 0.0f && carrierLevel > 1.0e-5f)
            {
                const float unit = car / carrierLevel;
                const float rich = std::tanh (unit * 1.5f) * 0.6f + (std::fabs (unit) - 1.0f) * 0.35f;
                carrierIn += fill * rich * carrierLevel;
            }

            // Sustain: how far the bands hold a steady level instead of following the sample down.
            // Below about -68 dB the carrier counts as stopped, so a released key still ends the sound.
            const float open = carrierLevel / (carrierLevel + 0.0004f);
            const float speakLevel = carrierLevel + sustain * (0.22f * open - carrierLevel);

            // Louder than about -34 dB is levelled to the same opening. Quieter fades out naturally.
            const float inputScale = 1.0f / juce::jmax (inputLevel, 0.02f);
            // The gate opens between about -48 and -36 dB of input, so a mic's hiss or the room
            // stays quiet. It opened at -64 dB, and the levelling then lifted room noise to full
            // level, so every carrier note came out loud and distorted.
            const float gateOpen = juce::jlimit (0.0f, 1.0f, (inputLevel - 0.004f) / 0.012f);
            const float gate = gateOpen * gateOpen * (3.0f - 2.0f * gateOpen);
            // Fill also lets the levelling lift quieter bands, where a thin carrier has little.
            const float carrierFloor = juce::jmax (carrierLevel * (0.05f - 0.042f * fill), 1.0e-5f);
            float sum = 0.0f;

            // The voice's level in every band first, so Formant can read a neighbour's.
            for (int band = 0; band < bandCount; ++band)
            {
                const float shaped = inputFilter[band][1].tick (inputFilter[band][0].tick (in));
                const float energy = std::fabs (shaped);
                float& env = inputEnv[band];
                env += (energy - env) * (energy > env ? attack : release);
            }

            for (int band = 0; band < bandCount; ++band)
            {
                // With Formant at 0 each carrier band takes its own band's level. Shifted, it takes
                // the level from lower or higher bands, blended between the two nearest.
                float env = inputEnv[band];

                if (shift != 0.0f)
                {
                    const float from = (float) band - shift;

                    if (from < 0.0f || from > (float) (bandCount - 1))
                        env = 0.0f;
                    else
                    {
                        const int below = juce::jmin (bandCount - 2, (int) from);
                        const float t = from - (float) below;
                        env = inputEnv[below] + (inputEnv[below + 1] - inputEnv[below]) * t;
                    }
                }

                const float tone = carrierFilter[band][1].tick (carrierFilter[band][0].tick (carrierIn));
                const float toneMag = std::fabs (tone);
                float& toneEnv = carrierEnv[band];
                toneEnv += (toneMag - toneEnv) * (toneMag > toneEnv ? carrierAttack : carrierRelease);

                const float flat = tone * (juce::jmax (0.0f, speakLevel) / juce::jmax (toneEnv, carrierFloor));
                sum += flat * env * inputScale;
            }

            // Ess sounds from the input itself, opened by the carrier so they stop with the notes.
            const float hiss = hissHp.tick (in) * inputScale * juce::jmin (1.0f, juce::jmax (carrierLevel * 6.0f, sustain * open)) * 0.12f;
            float wet = (sum * 1.5f + hiss) * gate;

            // The limit: the vocoded sound is held at or under the carrier's own level (or the
            // level Sustain holds), so it is never louder than the Sampler played on its own.
            const float wetMag = std::fabs (wet);
            outLevel += (wetMag - outLevel) * (wetMag > outLevel ? outAttack : outRelease);
            const float ceiling = 1.4f * juce::jmax (carrierLevel, speakLevel) + 1.0e-5f;
            const float wanted = outLevel > ceiling ? ceiling / outLevel : 1.0f;
            limitGain += (wanted - limitGain) * (wanted < limitGain ? 0.2f : outRelease);
            wet *= limitGain;
            out[index] = std::tanh (wet * 1.1f) / 1.1f;
        }
    }

private:
    // Band-pass with 0 dB at the centre. Two in series give each band steeper sides.
    struct Biquad
    {
        float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1 = 0.0f, z2 = 0.0f;

        void clear() { z1 = z2 = 0.0f; }

        void bandPass (double rate, float hz, float q)
        {
            const double w0 = juce::MathConstants<double>::twoPi * (double) hz / rate;
            const double alpha = std::sin (w0) / (2.0 * (double) q);
            const double a0 = 1.0 + alpha;
            b0 = (float) (alpha / a0);
            b1 = 0.0f;
            b2 = (float) (-alpha / a0);
            a1 = (float) (-2.0 * std::cos (w0) / a0);
            a2 = (float) ((1.0 - alpha) / a0);
        }

        void highPass (double rate, float hz)
        {
            const double w0 = juce::MathConstants<double>::twoPi * (double) hz / rate;
            const double alpha = std::sin (w0) / (2.0 * 0.7071);
            const double cosW = std::cos (w0);
            const double a0 = 1.0 + alpha;
            b0 = (float) ((1.0 + cosW) * 0.5 / a0);
            b1 = (float) (-(1.0 + cosW) / a0);
            b2 = b0;
            a1 = (float) (-2.0 * cosW / a0);
            a2 = (float) ((1.0 - alpha) / a0);
        }

        float tick (float x)
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    float follower (double seconds) const
    {
        return (float) (1.0 - std::exp (-1.0 / (seconds * rate)));
    }

    void retune (float q)
    {
        if (std::abs (q - lastQ) < 0.01f)
            return;

        lastQ = q;

        for (int band = 0; band < bandCount; ++band)
        {
            for (auto& stage : inputFilter[band]) stage.bandPass (rate, bandHz[band], q);
            for (auto& stage : carrierFilter[band]) stage.bandPass (rate, bandHz[band], q * 0.8f);
        }

        hissHp.highPass (rate, (float) juce::jmin (7000.0, rate * 0.4));
    }

    float nextNoise()
    {
        noise = noise * 1664525u + 1013904223u;
        return (float) ((int) ((noise >> 16) & 65535) - 32768) / 32768.0f;
    }

    double rate = 48000.0;
    float bandHz[bandCount] {};
    Biquad inputFilter[bandCount][2];
    Biquad carrierFilter[bandCount][2];
    Biquad hissHp;
    float inputEnv[bandCount] {};
    float carrierEnv[bandCount] {};
    float inputLevel = 0.0f;
    float carrierLevel = 0.0f;
    float lastQ = -1.0f;
    float attack = 0.0f, release = 0.0f;
    float carrierAttack = 0.0f, carrierRelease = 0.0f;
    float levelAttack = 0.0f, levelRelease = 0.0f;
    float outAttack = 0.0f, outRelease = 0.0f;
    float outLevel = 0.0f;
    float limitGain = 1.0f;
    juce::uint32 noise = 22222u;
};
