#pragma once

#include <JuceHeader.h>
#include <cmath>

// Crush: fewer bits in a chosen style, each step held for the rate, and a filter before or after.
// Once a Glitch kind; now a part of the Color device and of the Chain's Color block.
// Crush's flavours and filters, in menu order. Saved by number, so new ones go on the end.
inline constexpr int glitchCrushStyleCount = 6;
inline constexpr int glitchCrushFilterCount = 5;
inline const char* const glitchCrushStyles[glitchCrushStyleCount] = { "Classic", "Vintage", "Dirty", "Mu-law", "Dither", "Bit Flip" };
inline const char* const glitchCrushFilters[glitchCrushFilterCount] = { "No filter", "Low before", "Low after", "High after", "Band after" };

// Crush's bit depth from its knob: 1 bit at the bottom, 16 (clean) at the top.
inline int glitchCrushBits (float stored)
{
    return juce::jlimit (1, 16, 1 + juce::roundToInt (juce::jlimit (0.0f, 1.0f, stored) * 15.0f));
}

inline double glitchToneHz (float tone)
{
    return 200.0 * std::pow (100.0, (double) juce::jlimit (0.0f, 1.0f, tone));
}

class CrushEngine
{
public:
    void reset()
    {
        holdCount = 0;
        holdSample[0] = holdSample[1] = 0.0f;

        for (int channel = 0; channel < 2; ++channel)
        {
            for (auto& state : crushState[channel])
                state = {};

            dcIn[channel] = dcOut[channel] = 0.0f;
        }
    }

    // Crush: the bits are cut in the chosen style and each step is held for the rate.
    // The filter goes before the crush (a smoother, darker crunch) or after it (shaping
    // the steps it leaves).
    void process (juce::AudioBuffer<float>& buffer, int start, int num, float bitsStored, float rateStored,
                  int styleIn, int filterIn, float tone, float mixIn, double rate)
    {
        const int channels = juce::jmin (2, buffer.getNumChannels());
        const int bits = glitchCrushBits (bitsStored);
        const float steps = std::pow (2.0f, (float) bits);
        const int holdFor = 1 << juce::jlimit (0, 6, juce::roundToInt (juce::jlimit (0.0f, 1.0f, rateStored) * 6.0f));
        const int style = juce::jlimit (0, glitchCrushStyleCount - 1, styleIn);
        const int filter = juce::jlimit (0, glitchCrushFilterCount - 1, filterIn);
        const float mix = juce::jlimit (0.0f, 1.0f, mixIn);
        const float dcPole = (float) (1.0 - 2.0 * juce::MathConstants<double>::pi * 12.0 / rate);

        CrushSvf toneFilter, smooth;
        toneFilter.tune (rate, glitchToneHz (tone), filter == 4 ? 2.0 : 0.8);
        // Vintage: an anti-alias filter before the held steps and a reconstruction filter after,
        // just under the held rate's Nyquist, as an old 12-bit sampler had.
        smooth.tune (rate, juce::jlimit (1200.0, 16000.0, rate * 0.45 / (double) holdFor), 0.7);

        // Bit Flip: the low bits under the kept ones, toggled in a fixed pattern.
        const int flipBits = juce::jlimit (1, 13, 15 - bits);
        const int flipMask = ((1 << flipBits) - 1) & 0x5555;

        for (int index = 0; index < num; ++index)
        {
            float dry[2] {};
            float in[2] {};

            for (int channel = 0; channel < channels; ++channel)
            {
                dry[channel] = buffer.getSample (channel, start + index);
                float x = dry[channel];

                if (filter == 1)
                    x = toneFilter.tick (crushState[channel][0], x).low;

                if (style == 1)
                    x = smooth.tick (crushState[channel][1], std::tanh (x * 1.2f) / 1.2f).low;

                in[channel] = x;
            }

            if (holdCount <= 0)
            {
                for (int channel = 0; channel < channels; ++channel)
                    holdSample[(size_t) channel] = cut (juce::jlimit (-1.0f, 1.0f, in[channel]), steps, style, flipMask);

                holdCount = holdFor;
            }

            for (int channel = 0; channel < channels; ++channel)
            {
                float wet = holdSample[(size_t) channel];

                if (style == 1)
                    wet = smooth.tick (crushState[channel][2], wet).low;
                else if (style == 2)
                {
                    // Truncation leaves half a step of DC; it is taken out here.
                    dcOut[channel] = wet - dcIn[channel] + dcPole * dcOut[channel];
                    dcIn[channel] = wet;
                    wet = dcOut[channel];
                }

                if (filter >= 2)
                {
                    const auto out = toneFilter.tick (crushState[channel][3], wet);
                    wet = filter == 2 ? out.low : filter == 3 ? out.high : 1.3f * out.band;
                }

                buffer.setSample (channel, start + index, dry[channel] + (wet - dry[channel]) * mix);
            }

            --holdCount;
        }
    }

    // One sample cut to the bits in a style.
    float cut (float x, float steps, int style, int flipMask)
    {
        switch (style)
        {
            case 2: // Dirty: truncated, not rounded, so the error is lopsided and harsher.
                return std::floor (x * steps) / steps;
            case 3: // Mu-law: quiet parts keep their detail, loud parts get grainy, like an old phone line.
            {
                constexpr float mu = 255.0f;
                const float squeezed = std::copysign (std::log1p (mu * std::abs (x)) / std::log1p (mu), x);
                const float stepped = std::round (squeezed * steps) / steps;
                return std::copysign ((std::pow (1.0f + mu, std::abs (stepped)) - 1.0f) / mu, stepped);
            }
            case 4: // Dither: noise under the steps, so the crush turns to hiss instead of buzz.
            {
                const float noise = (random.nextFloat() - random.nextFloat()) / steps;
                return std::round ((x + noise) * steps) / steps;
            }
            case 5: // Bit Flip: some low bits toggled, a broken-chip rasp.
            {
                const int whole = (int) std::lround (x * 32767.0f) ^ flipMask;
                return std::round ((float) juce::jlimit (-32768, 32767, whole) / 32768.0f * steps) / steps;
            }
            default:
                return std::round (x * steps) / steps;
        }
    }

    struct CrushState
    {
        float ic1 = 0.0f, ic2 = 0.0f;
    };

    struct CrushOut
    {
        float low, band, high;
    };

    // A state-variable filter (trapezoidal).
    struct CrushSvf
    {
        float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f;

        void tune (double sampleRate, double hz, double q)
        {
            const double g = std::tan (juce::MathConstants<double>::pi * juce::jlimit (20.0, sampleRate * 0.45, hz) / sampleRate);
            k = (float) (1.0 / q);
            a1 = (float) (1.0 / (1.0 + g * (g + (double) k)));
            a2 = (float) g * a1;
            a3 = (float) g * a2;
        }

        CrushOut tick (CrushState& state, float x) const
        {
            const float v3 = x - state.ic2;
            const float v1 = a1 * state.ic1 + a2 * v3;
            const float v2 = state.ic2 + a2 * state.ic1 + a3 * v3;
            state.ic1 = 2.0f * v1 - state.ic1;
            state.ic2 = 2.0f * v2 - state.ic2;
            return { v2, v1 * k, x - k * v1 - v2 };
        }
    };

    CrushState crushState[2][4];
    float dcIn[2] {};
    float dcOut[2] {};
    juce::Random random;
    int holdCount = 0;
    float holdSample[2] = {};
};
