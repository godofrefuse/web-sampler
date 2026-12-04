#pragma once

#include "ToolUi.h"
#include <JuceHeader.h>
#include <atomic>
#include <cmath>

// The Filter tool: one resonant filter you play by dragging a dot on a grid.
// Left to right is the cutoff, bottom to top is the resonance. Poles set how
// steep it is: 1 pole is 6 dB per octave, 4 poles is 24. The circuit gives it a
// character (analog, tape, tube, digital), and an LFO wobbles the cutoff.

struct XyFilterSettings
{
    bool on = false;
    int mode = 0;          // 0 low pass, 1 high pass, 2 band pass, 3 notch
    int poles = 2;         // 1 to 4
    float cutoff = 0.75f;  // 0 to 1 across 20 Hz to 20 kHz, on a log scale
    float resonance = 0.2f;
    float drive = 0.0f;
    float mix = 1.0f;
    int target = 0;        // 0 everything, 1 the playing clip, 2 and up are Drums, Seq, Synth, Piano, Sampler, Looper, Vocoder
    int circuit = 0;       // 0 clean, 1 analog, 2 tape, 3 tube, 4 digital
    float lfoRate = 0.45f; // 0 to 1 across 0.05 Hz to 20 Hz, on a log scale
    float lfoDepth = 0.0f; // 0 is still, 1 swings the cutoff three octaves each way
    int lfoShape = 0;      // 0 sine, 1 triangle, 2 square, 3 random steps
    bool lfoSync = false;  // the rate is a note value at the tempo instead of Hz
    bool lfoOn = false;    // off, the cutoff stays where it is set, whatever the Depth
    double bpm = 120.0;    // set by the audio side each block, not saved

    static constexpr int circuitCount = 5;
    static constexpr int shapeCount = 4;

    static double lfoHz (float amount)
    {
        return 0.05 * std::pow (400.0, (double) juce::jlimit (0.0f, 1.0f, amount));
    }

    // Synced, the knob picks one of these, slowest first: how long one wobble takes.
    static constexpr int noteCount = 9;

    static const char* noteName (float amount)
    {
        static const char* names[noteCount] = { "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64" };
        return names[noteIndex (amount)];
    }

    static int noteIndex (float amount)
    {
        return juce::jlimit (0, noteCount - 1, juce::roundToInt (juce::jlimit (0.0f, 1.0f, amount) * (float) (noteCount - 1)));
    }

    static double noteHz (float amount, double tempo)
    {
        static const double quarters[noteCount] = { 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125, 0.0625 };
        const double beat = 60.0 / juce::jlimit (20.0, 300.0, tempo > 0.0 ? tempo : 120.0);
        return 1.0 / (quarters[noteIndex (amount)] * beat);
    }

    double lfoRateHz() const { return lfoSync ? noteHz (lfoRate, bpm) : lfoHz (lfoRate); }

    static double cutoffHz (float amount)
    {
        return 20.0 * std::pow (1000.0, (double) juce::jlimit (0.0f, 1.0f, amount));
    }

    bool active() const { return on && mix > 0.0001f; }

    juce::String pack() const
    {
        return juce::String (on ? 1 : 0) + "," + juce::String (mode) + "," + juce::String (poles) + ","
             + juce::String (cutoff, 4) + "," + juce::String (resonance, 4) + "," + juce::String (drive, 4) + ","
             + juce::String (mix, 4) + "," + juce::String (target) + "," + juce::String (circuit) + ","
             + juce::String (lfoRate, 4) + "," + juce::String (lfoDepth, 4) + "," + juce::String (lfoShape) + ","
             + juce::String (lfoSync ? 1 : 0) + "," + juce::String (lfoOn ? 1 : 0);
    }

    void unpack (const juce::String& text)
    {
        const auto parts = juce::StringArray::fromTokens (text, ",", "");

        if (parts.size() < 8)
            return;

        on = parts[0].getIntValue() != 0;
        mode = juce::jlimit (0, 3, parts[1].getIntValue());
        poles = juce::jlimit (1, 4, parts[2].getIntValue());
        cutoff = juce::jlimit (0.0f, 1.0f, parts[3].getFloatValue());
        resonance = juce::jlimit (0.0f, 1.0f, parts[4].getFloatValue());
        drive = juce::jlimit (0.0f, 1.0f, parts[5].getFloatValue());
        mix = juce::jlimit (0.0f, 1.0f, parts[6].getFloatValue());
        target = juce::jlimit (0, 8, parts[7].getIntValue());

        // Saved before the circuits and the LFO: clean and still.
        if (parts.size() >= 12)
        {
            circuit = juce::jlimit (0, circuitCount - 1, parts[8].getIntValue());
            lfoRate = juce::jlimit (0.0f, 1.0f, parts[9].getFloatValue());
            lfoDepth = juce::jlimit (0.0f, 1.0f, parts[10].getFloatValue());
            lfoShape = juce::jlimit (0, shapeCount - 1, parts[11].getIntValue());
        }

        lfoSync = parts.size() >= 13 && parts[12].getIntValue() != 0;
        // Saved before the LFO had its own On: it was on whenever it had any Depth.
        lfoOn = parts.size() >= 14 ? parts[13].getIntValue() != 0 : lfoDepth > 0.0001f;

        // The Synth (4) is set aside: a filter that was on it follows the Sampler (6).
        if (target == 4)
            target = 6;
    }
};

inline const char* xyFilterCircuitName (int circuit)
{
    static const char* names[] = { "Clean", "Analog", "Tape", "Tube", "Digital" };
    return names[juce::jlimit (0, XyFilterSettings::circuitCount - 1, circuit)];
}

inline const char* xyFilterShapeName (int shape)
{
    static const char* names[] = { "Sine", "Triangle", "Square", "Random" };
    return names[juce::jlimit (0, XyFilterSettings::shapeCount - 1, shape)];
}

inline const char* xyFilterTargetName (int target)
{
    static const char* names[] = { "Everything", "Loaded clip", "Drums", "Seq", "Synth", "Piano roll", "Sampler", "Looper", "Vocoder" };
    return names[juce::jlimit (0, 8, target)];
}

class XyFilterEngine
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        reset();
    }

    void reset()
    {
        path = {};
        fadePath = {};
        fadeLeft = 0;
        pathPoles = pathMode = pathCircuit = -1;

        smoothedHz = -1.0;
        smoothedRes = -1.0;
        mixNow = 0.0f;
        lfoSmoothed = 0.0;
        randomStep = 0.0;
        wowPhase = 0.0;
        flutterPhase = 0.0;
        holdCount = 0;

    }

    void process (juce::AudioBuffer<float>& buffer, int start, int num, const XyFilterSettings& settings)
    {
        if (num <= 0 || buffer.getNumChannels() <= 0)
            return;

        // The mix glides to zero when the filter turns off, so it never clicks.
        const float mixTarget = settings.on ? juce::jlimit (0.0f, 1.0f, settings.mix) : 0.0f;

        if (mixTarget <= 0.0001f && mixNow <= 0.0001f)
        {
            mixNow = 0.0f;
            return;
        }

        juce::ScopedNoDenormals noDenormals;
        const int channels = juce::jmin (2, buffer.getNumChannels());
        const double targetHz = juce::jlimit (20.0, rate * 0.45, XyFilterSettings::cutoffHz (settings.cutoff));
        const double targetRes = juce::jlimit (0.0, 1.0, (double) settings.resonance);

        if (smoothedHz < 0.0)
        {
            smoothedHz = targetHz;
            smoothedRes = targetRes;
        }

        const double glide = 1.0 - std::exp (-1.0 / (rate * 0.012));
        const int poles = juce::jlimit (1, 4, settings.poles);
        const int mode = juce::jlimit (0, 3, settings.mode);
        const int circuit = juce::jlimit (0, XyFilterSettings::circuitCount - 1, settings.circuit);

        if (pathPoles >= 0 && (poles != pathPoles || mode != pathMode || circuit != pathCircuit))
        {
            fadePath = path;
            fadePoles = pathPoles;
            fadeMode = pathMode;
            fadeCircuit = pathCircuit;
            fadeLength = juce::jmax (1, (int) std::lround (rate * 0.02));
            fadeLeft = fadeLength;
        }

        // Parts the old settings did not run held their state from whenever they last ran;
        // they start clear, under the fade.
        if (fadeLeft == fadeLength)
        {
            const bool onePoleOnly = fadePoles == 1 && fadeMode <= 1;

            if (onePoleOnly)
                path.stages[0][0] = path.stages[0][1] = {};

            if (onePoleOnly || fadePoles < 3)
                path.stages[1][0] = path.stages[1][1] = {};

            if (! onePoleOnly)
                path.onePole[0] = path.onePole[2] = 0.0;

            if (! (fadePoles == 3 && fadeMode <= 1))
                path.onePole[1] = path.onePole[3] = 0.0;

            if (fadeCircuit != circuit)
                for (int channel = 0; channel < 2; ++channel)
                    path.tapeLow[channel] = path.dcIn[channel] = path.dcOut[channel] = path.held[channel] = 0.0;
        }

        pathPoles = poles;
        pathMode = mode;
        pathCircuit = circuit;
        const float driveAmount = juce::jlimit (0.0f, 1.0f, settings.drive);
        const float drive = 1.0f + driveAmount * 7.0f;
        const float makeUp = 1.0f / std::sqrt (drive);
        const float mixGlide = 0.002f;

        // The LFO, in octaves either side of the cutoff. Its output is smoothed over a few
        // milliseconds so the square and the random steps move the cutoff without clicks.
        const double lfoStep = settings.lfoRateHz() / rate;
        const double lfoOctaves = settings.lfoOn ? 3.0 * juce::jlimit (0.0f, 1.0f, settings.lfoDepth) : 0.0;
        const int lfoShape = juce::jlimit (0, XyFilterSettings::shapeCount - 1, settings.lfoShape);
        const double lfoGlide = 1.0 - std::exp (-1.0 / (rate * 0.004));

        // Tape: wow and flutter wander the cutoff a little, and the highs roll off past 11 kHz.
        const double tapeLowG = 1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * juce::jmin (11000.0, rate * 0.45) / rate);
        // Tube: a DC blocker after the even harmonics.
        const double dcPole = 1.0 - 2.0 * juce::MathConstants<double>::pi * 10.0 / rate;
        // Digital: fewer bits and a held sample rate as the drive goes up.
        const double levels = std::pow (2.0, 11.0 - 7.0 * (double) driveAmount);
        const int holdFor = 1 + (int) std::lround (driveAmount * 11.0);

        for (int index = 0; index < num; ++index)
        {
            // Log-domain glide on the cutoff, so a fast drag sweeps instead of stepping.
            smoothedHz = std::exp (std::log (smoothedHz) + (std::log (targetHz) - std::log (smoothedHz)) * glide);
            smoothedRes += (targetRes - smoothedRes) * glide;
            mixNow += (mixTarget - mixNow) * mixGlide;

            double hz = smoothedHz;

            if (lfoOctaves > 0.0)
            {
                lfoPhase += lfoStep;

                if (lfoPhase >= 1.0)
                {
                    lfoPhase -= std::floor (lfoPhase);
                    randomStep = random.nextDouble() * 2.0 - 1.0;
                }

                lfoSmoothed += (lfoValue (lfoShape) - lfoSmoothed) * lfoGlide;
                hz *= std::exp2 (lfoSmoothed * lfoOctaves);
            }

            if (circuit == 2)
            {
                wowPhase += 0.7 / rate;
                flutterPhase += 6.3 / rate;
                wowPhase -= std::floor (wowPhase);
                flutterPhase -= std::floor (flutterPhase);
                hz *= 1.0 + 0.012 * std::sin (juce::MathConstants<double>::twoPi * wowPhase)
                          + 0.003 * std::sin (juce::MathConstants<double>::twoPi * flutterPhase);
            }

            hz = juce::jlimit (20.0, rate * 0.45, hz);
            const double g = std::tan (juce::MathConstants<double>::pi * hz / rate);
            const double q = 0.5 + smoothedRes * smoothedRes * 15.0;
            const double k = 1.0 / q;
            const double flatK = 1.4142135623730951;
            const double onePoleG = g / (1.0 + g);
            const bool holdNow = circuit == 4 && ++holdCount >= holdFor;

            if (holdNow)
                holdCount = 0;

            for (int channel = 0; channel < channels; ++channel)
            {
                float* data = buffer.getWritePointer (channel, start);
                const float dry = data[index];
                double x = run (path, channel, (double) dry, poles, mode, circuit, drive, makeUp, g, k, flatK, onePoleG,
                                tapeLowG, dcPole, levels, holdNow, holdFor);

                // A new slope, type, or circuit fades in over the old one, so switching never pops.
                if (fadeLeft > 0)
                {
                    const double old = run (fadePath, channel, (double) dry, fadePoles, fadeMode, fadeCircuit, drive, makeUp, g, k,
                                            flatK, onePoleG, tapeLowG, dcPole, levels, holdNow, holdFor);
                    const double t = 1.0 - (double) fadeLeft / (double) fadeLength;
                    x = old + (x - old) * t;
                }

                const float wet = (float) x;
                data[index] = dry + (wet - dry) * mixNow;
            }

            if (fadeLeft > 0)
                --fadeLeft;
        }
    }

    // Level in dB of the response at a frequency, for the drawing.
    static float responseDb (const XyFilterSettings& settings, double hz)
    {
        const double fc = XyFilterSettings::cutoffHz (settings.cutoff);
        const double w = hz / fc;
        const double q = 0.5 + settings.resonance * settings.resonance * 15.0;
        const auto second = [&] (double stageQ)
        {
            const double re = 1.0 - w * w;
            const double im = w / stageQ;
            const double denom = std::sqrt (re * re + im * im);

            switch (settings.mode)
            {
                case 1: return (w * w) / denom;
                case 2: return (w / stageQ) / denom;
                case 3: return std::abs (1.0 - w * w) / denom;
                default: return 1.0 / denom;
            }
        };
        const auto first = [&]
        {
            const double denom = std::sqrt (1.0 + w * w);
            return settings.mode == 1 ? w / denom : 1.0 / denom;
        };

        double gain = 1.0;
        const int poles = juce::jlimit (1, 4, settings.poles);
        const bool shelfModes = settings.mode == 0 || settings.mode == 1;

        if (poles == 1 && shelfModes)
            gain = first();
        else
        {
            gain = second (q);

            if (poles >= 3)
                gain *= second (0.7071);

            if (poles == 3 && shelfModes)
                gain *= first();
        }

        return (float) (20.0 * std::log10 (juce::jmax (1.0e-5, gain)));
    }

private:
    struct SvfState
    {
        double ic1 = 0.0;
        double ic2 = 0.0;
    };

    static double svf (SvfState& state, double x, double g, double k, int mode)
    {
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;
        const double v3 = x - state.ic2;
        const double v1 = a1 * state.ic1 + a2 * v3;
        const double v2 = state.ic2 + a2 * state.ic1 + a3 * v3;
        state.ic1 = 2.0 * v1 - state.ic1;
        state.ic2 = 2.0 * v2 - state.ic2;

        switch (mode)
        {
            case 1: return x - k * v1 - v2;
            case 2: return v1 * k;
            case 3: return x - k * v1;
            default: return v2;
        }
    }

    // The filter's state. While a change fades in, the old settings keep running on fadePath.
    struct FilterState
    {
        SvfState stages[2][2];
        double onePole[4] {};
        double tapeLow[2] {};
        double dcIn[2] {};
        double dcOut[2] {};
        double held[2] {};

        double& onePoleState (int channel, int which) { return onePole[(size_t) (channel * 2 + which)]; }
    };


    // One channel through the drive, the filter stages, and the circuit, on a path's own state.
    double run (FilterState& path, int channel, double x, int poles, int mode, int circuit, float drive, float makeUp,
                double g, double k, double flatK, double onePoleG, double tapeLowG, double dcPole, double levels,
                bool holdNow, int holdFor)
    {
        x = shapeIn (x, circuit, drive, makeUp);

        if (poles == 1 && (mode == 0 || mode == 1))
        {
            double& state = path.onePoleState (channel, 0);
            const double v = (x - state) * onePoleG;
            const double low = v + state;
            state = low + v;
            x = mode == 0 ? low : x - low;
        }
        else
        {
            // Two poles per resonant stage. The first stage carries the
            // resonance, the rest stay flat so the peak does not stack up.
            const int pairs = poles >= 3 ? 2 : 1;

            for (int stage = 0; stage < pairs; ++stage)
            {
                auto& state = path.stages[stage][channel];
                x = svf (state, x, g, stage == 0 ? k : flatK, mode);

                // Analog: the resonance saturates in the loop, so it sings and
                // swells instead of whistling, and loud input squashes it.
                if (circuit == 1 && stage == 0)
                    state.ic1 = 1.6 * std::tanh (state.ic1 / 1.6);
            }

            if (poles == 3 && (mode == 0 || mode == 1))
            {
                double& state = path.onePoleState (channel, 1);
                const double v = (x - state) * onePoleG;
                const double low = v + state;
                state = low + v;
                x = mode == 0 ? low : x - low;
            }
        }

        if (circuit == 2)
        {
            path.tapeLow[channel] += (x - path.tapeLow[channel]) * tapeLowG;
            x = path.tapeLow[channel];
        }
        else if (circuit == 3)
        {
            // A little second harmonic, then the DC it leaves is taken out.
            const double warm = x + 0.18 * x * x;
            path.dcOut[channel] = warm - path.dcIn[channel] + dcPole * path.dcOut[channel];
            path.dcIn[channel] = warm;
            x = path.dcOut[channel];
        }
        else if (circuit == 4)
        {
            if (holdNow || holdFor <= 1)
                path.held[channel] = std::round (juce::jlimit (-1.0, 1.0, x) * levels) / levels;

            x = path.held[channel];
        }

        return x;
    }

    // -1 to 1 for the LFO's shape at its phase.
    double lfoValue (int shape) const
    {
        switch (shape)
        {
            case 1:  return 1.0 - 4.0 * std::abs (lfoPhase - 0.5);
            case 2:  return lfoPhase < 0.5 ? 1.0 : -1.0;
            case 3:  return randomStep;
            default: return std::sin (juce::MathConstants<double>::twoPi * lfoPhase);
        }
    }

    // The drive stage, coloured by the circuit.
    static double shapeIn (double x, int circuit, float drive, float makeUp)
    {
        switch (circuit)
        {
            case 1: // Analog: always a touch of warmth, more with drive.
                return std::tanh (x * (double) drive * 1.15) / 1.15 * (double) makeUp;
            case 2: // Tape: soft and a little lopsided, rounding the peaks.
            {
                const double pushed = x * (double) drive;
                return (std::tanh (pushed * 1.1 + 0.08) - std::tanh (0.08)) / 1.1 * (double) makeUp;
            }
            case 3: // Tube: the top half squashes before the bottom.
            {
                const double pushed = x * (double) drive;
                return (pushed >= 0.0 ? std::tanh (pushed * 1.3) / 1.3 : std::tanh (pushed * 0.9) / 0.9) * (double) makeUp;
            }
            case 4: // Digital: a hard clip.
                return juce::jlimit (-1.0, 1.0, x * (double) drive) * (double) makeUp;
            default:
                return drive > 1.001f ? (double) std::tanh (x * drive) * makeUp : x;
        }
    }

    double rate = 48000.0;
    FilterState path, fadePath;
    int fadeLeft = 0;
    int fadeLength = 1;
    int pathPoles = -1, pathMode = -1, pathCircuit = -1;
    int fadePoles = 1, fadeMode = 0, fadeCircuit = 0;
    double smoothedHz = -1.0;
    double smoothedRes = -1.0;
    float mixNow = 0.0f;
    double lfoPhase = 0.0;
    double lfoSmoothed = 0.0;
    double randomStep = 0.0;
    double wowPhase = 0.0;
    double flutterPhase = 0.0;
    int holdCount = 0;
    juce::Random random;
};

// The grid. Drag the dot: across is cutoff, up is resonance.
class XyFilterPad : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    std::function<void (float cutoff, float resonance)> onMove;
    std::function<void()> onBegin;
    std::function<void()> onEnd;

    void setSettings (const XyFilterSettings& next)
    {
        shown = next;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colour (0xff0c0c0c));
        g.fillRoundedRectangle (area, 6.0f);
        g.setColour (juce::Colour (0xff22282a));

        for (double hz : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            const float x = area.getX() + area.getWidth() * (float) (std::log (hz / 20.0) / std::log (1000.0));
            g.drawVerticalLine ((int) x, area.getY() + 2.0f, area.getBottom() - 2.0f);
        }

        for (int line = 1; line < 4; ++line)
            g.drawHorizontalLine ((int) (area.getY() + area.getHeight() * (float) line / 4.0f), area.getX() + 2.0f, area.getRight() - 2.0f);

        g.setFont (juce::FontOptions (10.5f));
        g.setColour (juce::Colour (0xff6e7681));

        for (auto [hz, text] : { std::pair<double, const char*> { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } })
        {
            const float x = area.getX() + area.getWidth() * (float) (std::log (hz / 20.0) / std::log (1000.0));
            g.drawText (text, juce::Rectangle<float> (x + 3.0f, area.getBottom() - 15.0f, 30.0f, 12.0f), juce::Justification::centredLeft);
        }

        g.drawText ("Res", juce::Rectangle<float> (area.getX() + 4.0f, area.getY() + 3.0f, 30.0f, 12.0f), juce::Justification::centredLeft);

        // The response curve: 0 dB at the middle line, up to +24 and down to -48.
        juce::Path curve;
        const int steps = juce::jmax (8, (int) area.getWidth() / 3);

        for (int step = 0; step <= steps; ++step)
        {
            const float along = (float) step / (float) steps;
            const double hz = 20.0 * std::pow (1000.0, (double) along);
            const float db = juce::jlimit (-48.0f, 24.0f, XyFilterEngine::responseDb (shown, hz));
            const float y = area.getY() + area.getHeight() * (0.33f - db / 72.0f);
            const float x = area.getX() + area.getWidth() * along;

            if (step == 0)
                curve.startNewSubPath (x, y);
            else
                curve.lineTo (x, y);
        }

        g.setColour (shown.on ? juce::Colour (0xffe7e9ea).withAlpha (0.8f) : juce::Colour (0xff6e7681));
        g.strokePath (curve, juce::PathStrokeType (1.6f));

        const auto dot = dotPosition();

        g.setColour ((shown.on ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff9197a1)).withAlpha (0.25f));
        g.fillEllipse (juce::Rectangle<float> (26.0f, 26.0f).withCentre (dot));
        g.setColour (shown.on ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff9197a1));
        g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (dot));

        g.setColour (juce::Colour (0xff6e7681));
        g.drawRoundedRectangle (area, 6.0f, 1.0f);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (onBegin)
            onBegin();

        moveTo (event.position);
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        moveTo (event.position);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (onEnd)
            onEnd();
    }

private:
    juce::Point<float> dotPosition() const
    {
        auto area = getLocalBounds().toFloat().reduced (8.0f);
        return { area.getX() + area.getWidth() * shown.cutoff,
                 area.getBottom() - area.getHeight() * shown.resonance };
    }

    void moveTo (juce::Point<float> at)
    {
        auto area = getLocalBounds().toFloat().reduced (8.0f);
        shown.cutoff = juce::jlimit (0.0f, 1.0f, (at.x - area.getX()) / juce::jmax (1.0f, area.getWidth()));
        shown.resonance = juce::jlimit (0.0f, 1.0f, (area.getBottom() - at.y) / juce::jmax (1.0f, area.getHeight()));
        repaint();

        if (onMove)
            onMove (shown.cutoff, shown.resonance);
    }

    XyFilterSettings shown;
};

// The Filter section: power, shape, poles, the grid, and its knobs, where the
// filter goes, a clip to play through it, and a record button for the output.
class XyFilterPanel : public juce::Component,
                      public juce::DragAndDropTarget
{
public:
    std::function<void()> onChange;
    std::function<void()> onCommit;
    std::function<void()> onRecord;
    std::function<void (const juce::String& clipId)> onClipDrop;
    // Fills the clip menu: ids and the names to show.
    std::function<void (juce::StringArray& ids, juce::StringArray& names)> listClips;

    XyFilterPanel()
    {
        setOpaque (true);
        styleToolUiButton (powerButton);
        powerButton.setTooltip ("Turn the filter on or off. The dot and the knobs stay where they are.");
        powerButton.onClick = [this] { settings.on = powerButton.getToggleState(); refreshPower(); changed (true); };
        addAndMakeVisible (powerButton);

        const char* modeNames[] = { "Low", "High", "Band", "Notch" };
        const char* modeTips[] = { "Low pass. The cutoff takes away the highs above it.",
                                   "High pass. The cutoff takes away the lows below it.",
                                   "Band pass. Only the band around the cutoff is heard.",
                                   "Notch. The band around the cutoff is taken away." };

        for (int index = 0; index < 4; ++index)
        {
            auto& button = modeButtons[index];
            button.setButtonText (modeNames[index]);
            styleToolUiButton (button, false);
            button.setTooltip (modeTips[index]);
            button.onClick = [this, index] { settings.mode = index; refreshButtons(); changed (true); };
            addAndMakeVisible (button);
        }

        for (int index = 0; index < 4; ++index)
        {
            auto& button = poleButtons[index];
            button.setButtonText (juce::String ((index + 1) * 6) + " dB");
            styleToolUiButton (button, false);
            button.setTooltip (juce::String (index + 1) + (index == 0 ? " pole. The gentlest slope." : " poles. Steeper as the number goes up."));
            button.onClick = [this, index] { settings.poles = index + 1; refreshButtons(); changed (true); };
            addAndMakeVisible (button);
        }

        const char* circuitTips[] = { "Clean. The filter as it is, no colour.",
                                      "Analog. Warm, and the resonance saturates, so it sings and swells.",
                                      "Tape. Soft, rounded peaks, a little wow and flutter, and the very top rolled off.",
                                      "Tube. Lopsided warmth with even harmonics. Drive brings it forward.",
                                      "Digital. Hard clipping and crushed bits. Drive lowers the bits and the sample rate." };

        for (int index = 0; index < XyFilterSettings::circuitCount; ++index)
        {
            auto& button = circuitButtons[index];
            button.setButtonText (xyFilterCircuitName (index));
            styleToolUiButton (button, false);
            button.setTooltip (circuitTips[index]);
            button.onClick = [this, index] { settings.circuit = index; refreshButtons(); changed (true); };
            addAndMakeVisible (button);
        }

        styleToolUiButton (lfoButton, false);
        lfoButton.setButtonText ("LFO");
        lfoButton.setTooltip ("Turn the LFO on or off. On, it swings the cutoff by Depth at Rate.");
        lfoButton.onClick = [this]
        {
            settings.lfoOn = ! settings.lfoOn;
            refreshButtons();
            changed (true);
        };
        addAndMakeVisible (lfoButton);
        styleToolUiCombo (shapeBox);

        for (int index = 0; index < XyFilterSettings::shapeCount; ++index)
            shapeBox.addItem (xyFilterShapeName (index), index + 1);

        shapeBox.setTooltip ("The LFO's shape: sine, triangle, square, or random steps.");
        shapeBox.onChange = [this]
        {
            if (quiet)
                return;

            settings.lfoShape = juce::jlimit (0, XyFilterSettings::shapeCount - 1, shapeBox.getSelectedId() - 1);
            changed (true);
        };
        addAndMakeVisible (shapeBox);
        styleToolUiButton (syncButton, false);
        syncButton.setButtonText ("Sync");
        syncButton.setTooltip ("Rate as a note value at the tempo (1/4, 1/8, 1 bar) instead of Hz.");
        syncButton.onClick = [this]
        {
            settings.lfoSync = ! settings.lfoSync;
            refreshButtons();
            rateKnob.repaint();
            changed (true);
        };
        addAndMakeVisible (syncButton);

        styleToolUiCombo (targetBox);

        // 4, the Synth, is set aside with it.
        for (int index = 0; index <= 8; ++index)
            if (index != 4)
                targetBox.addItem (xyFilterTargetName (index), index + 1);

        targetBox.setTooltip ("What the filter changes: everything you hear, the clip loaded with Load clip, or one instrument.");
        targetBox.onChange = [this]
        {
            if (quiet)
                return;

            settings.target = juce::jlimit (0, 8, targetBox.getSelectedId() - 1);
            changed (true);
        };
        addAndMakeVisible (targetBox);

        styleToolUiButton (clipButton, false);
        clipButton.setButtonText ("Load clip");
        clipButton.setTooltip ("Pick a clip to loop through the filter. You can also drop a clip from the list onto this panel.");
        clipButton.onClick = [this] { showClipMenu(); };
        addAndMakeVisible (clipButton);

        recordButton.setTooltip ("Record the output while you move the filter or anything else. Click again to stop. The take is a new clip.");
        recordButton.onClick = [this] { if (onRecord) onRecord(); };
        addAndMakeVisible (recordButton);

        pad.setTooltip ("Drag the dot. Left and right is the cutoff, up and down is the resonance.");
        pad.onBegin = [this] { holding = true; };
        pad.onMove = [this] (float cutoff, float resonance)
        {
            settings.cutoff = cutoff;
            settings.resonance = resonance;
            quiet = true;
            cutoffKnob.setValue (cutoff, false);
            resonanceKnob.setValue (resonance, false);
            quiet = false;

            if (! settings.on)
            {
                settings.on = true;
                refreshPower();
            }

            changed (false);
        };
        pad.onEnd = [this] { holding = false; if (onCommit) onCommit(); };
        addAndMakeVisible (pad);

        const auto knob = [this] (ToolKnob& target, const juce::String& name, const juce::String& tip, float reset,
                                  std::function<juce::String (float)> text)
        {
            target.setNameText (name);
            target.setTooltip (tip);
            target.setRange (0.0f, 1.0f, reset);
            target.setValue (reset, false);
            target.format = std::move (text);
            target.onChange = [this] (float) { if (! quiet) fromKnobs(); };
            target.onCommit = [this] { if (onCommit) onCommit(); };
            addAndMakeVisible (target);
        };

        knob (cutoffKnob, "Cutoff", "Cutoff, the same as moving the dot across. A MIDI knob can play it.", 0.75f,
              [] (float shown)
              {
                  const double hz = XyFilterSettings::cutoffHz (shown);
                  return hz >= 1000.0 ? juce::String (hz / 1000.0, 1) + " kHz" : juce::String ((int) std::lround (hz)) + " Hz";
              });
        knob (resonanceKnob, "Res", "Resonance, the same as moving the dot up and down.", 0.2f,
              [] (float shown) { return juce::String (juce::roundToInt (shown * 100.0f)) + "%"; });
        knob (driveKnob, "Drive", "Pushes the sound into the filter for grit.", 0.0f,
              [] (float shown) { return juce::String (juce::roundToInt (shown * 100.0f)) + "%"; });
        knob (mixKnob, "Dry/Wet", "How much of the filtered sound you hear.", 1.0f,
              [] (float shown) { return juce::String (juce::roundToInt (shown * 100.0f)) + "%"; });
        knob (rateKnob, "Rate", "LFO rate: how fast the cutoff wobbles, from a slow sweep to a fast flutter. Sync makes it a note value.", 0.45f,
              [this] (float shown)
              {
                  if (settings.lfoSync)
                      return juce::String (XyFilterSettings::noteName (shown));

                  const double hz = XyFilterSettings::lfoHz (shown);
                  return juce::String (hz, hz < 1.0 ? 2 : 1) + " Hz";
              });
        knob (depthKnob, "Depth", "LFO depth: how far the cutoff wobbles, up to three octaves each way. 0 holds it still.", 0.0f,
              [] (float shown) { return juce::String (juce::roundToInt (shown * 100.0f)) + "%"; });

        refreshAll();
    }

    // Devices off: turns the filter off as its own Off button would; the dot and knobs stay.
    void switchOff() { if (settings.on) powerButton.triggerClick(); }

    void setSettings (const XyFilterSettings& next)
    {
        settings = next;
        refreshAll();
    }

    const XyFilterSettings& getSettings() const { return settings; }

    void setRecording (bool on)
    {
        recordButton.setArmed (on);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);

        if (dragOver)
        {
            g.setColour (juce::Colour (0xffe7e9ea));
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 6.0f, 1.5f);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8, 4);
        auto row = area.removeFromTop (26);
        powerButton.setBounds (row.removeFromLeft (44));
        row.removeFromLeft (8);

        for (auto& button : modeButtons)
        {
            button.setBounds (row.removeFromLeft (52));
            row.removeFromLeft (4);
        }

        row.removeFromLeft (6);
        recordButton.setBounds (row.removeFromRight (44));
        row.removeFromRight (6);
        clipButton.setBounds (row.removeFromRight (juce::jmin (90, juce::jmax (0, row.getWidth() / 2))));
        row.removeFromRight (6);
        targetBox.setBounds (row.removeFromRight (juce::jmin (130, juce::jmax (0, row.getWidth()))));

        area.removeFromTop (6);
        auto poles = area.removeFromTop (24);

        for (auto& button : poleButtons)
        {
            button.setBounds (poles.removeFromLeft (56));
            poles.removeFromLeft (4);
        }

        // The circuits share the pole row, and shrink to fit it.
        poles.removeFromLeft (8);
        const int circuitW = juce::jmin (62, juce::jmax (0, poles.getWidth() / XyFilterSettings::circuitCount - 4));

        for (auto& button : circuitButtons)
        {
            button.setBounds (poles.removeFromLeft (circuitW));
            poles.removeFromLeft (4);
        }

        area.removeFromTop (6);

        // Under the pad, one row of full-size knobs: the filter's four, then the LFO, with its
        // name, shape, and Sync stacked before its Rate and Depth.
        auto knobs = area.removeFromBottom (juce::jmin (72, juce::jmax (0, area.getHeight() / 2)));
        area.removeFromBottom (6);
        pad.setBounds (area);
        const int knobW = juce::jmin (76, juce::jmax (0, (knobs.getWidth() - 136) / 6));

        for (auto* item : { &cutoffKnob, &resonanceKnob, &driveKnob, &mixKnob })
            item->setBounds (knobs.removeFromLeft (knobW));

        knobs.removeFromLeft (14);
        // The LFO's On and Sync side by side, its shape under them, wide enough for "Triangle".
        auto lfo = knobs.removeFromLeft (122);
        auto lfoTop = lfo.removeFromTop (22);
        lfoButton.setBounds (lfoTop.removeFromLeft (56));
        lfoTop.removeFromLeft (8);
        syncButton.setBounds (lfoTop.removeFromLeft (56));
        lfo.removeFromTop (6);
        shapeBox.setBounds (lfo.removeFromTop (24));

        for (auto* item : { &rateKnob, &depthKnob })
            item->setBounds (knobs.removeFromLeft (knobW));
    }

    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        return details.description.toString().startsWith ("clip:");
    }

    void itemDragEnter (const SourceDetails&) override { dragOver = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dragOver = false; repaint(); }

    void itemDropped (const SourceDetails& details) override
    {
        dragOver = false;
        repaint();

        if (onClipDrop)
            onClipDrop (details.description.toString().fromFirstOccurrenceOf ("clip:", false, false));
    }

private:
    void changed (bool commit)
    {
        pad.setSettings (settings);

        if (onChange)
            onChange();

        if (commit && onCommit)
            onCommit();
    }

    void fromKnobs()
    {
        settings.cutoff = cutoffKnob.getValue();
        settings.resonance = resonanceKnob.getValue();
        settings.drive = driveKnob.getValue();
        settings.mix = mixKnob.getValue();
        settings.lfoRate = rateKnob.getValue();
        settings.lfoDepth = depthKnob.getValue();
        changed (false);
    }

    void refreshPower()
    {
        powerButton.setToggleState (settings.on, juce::dontSendNotification);
        powerButton.setButtonText (settings.on ? "On" : "Off");
    }

    void refreshButtons()
    {
        for (int index = 0; index < 4; ++index)
        {
            modeButtons[index].setToggleState (settings.mode == index, juce::dontSendNotification);
            poleButtons[index].setToggleState (settings.poles == index + 1, juce::dontSendNotification);
        }

        for (int index = 0; index < XyFilterSettings::circuitCount; ++index)
            circuitButtons[index].setToggleState (settings.circuit == index, juce::dontSendNotification);

        shapeBox.setSelectedId (settings.lfoShape + 1, juce::dontSendNotification);
        syncButton.setToggleState (settings.lfoSync, juce::dontSendNotification);
        lfoButton.setToggleState (settings.lfoOn, juce::dontSendNotification);

        // Off, the LFO's own controls rest.
        for (auto* part : { (juce::Component*) &shapeBox, (juce::Component*) &syncButton,
                            (juce::Component*) &rateKnob, (juce::Component*) &depthKnob })
            part->setAlpha (settings.lfoOn ? 1.0f : 0.45f);
    }

    void refreshAll()
    {
        quiet = true;
        refreshPower();
        refreshButtons();
        targetBox.setSelectedId (settings.target + 1, juce::dontSendNotification);
        cutoffKnob.setValue (settings.cutoff, false);
        resonanceKnob.setValue (settings.resonance, false);
        driveKnob.setValue (settings.drive, false);
        mixKnob.setValue (settings.mix, false);
        rateKnob.setValue (settings.lfoRate, false);
        depthKnob.setValue (settings.lfoDepth, false);
        pad.setSettings (settings);
        quiet = false;
    }

    void showClipMenu()
    {
        juce::StringArray ids, names;

        if (listClips)
            listClips (ids, names);

        juce::PopupMenu menu;
        menu.setLookAndFeel (&getLookAndFeel());

        if (ids.isEmpty())
            menu.addItem (-1, "No clips in the list", false);

        for (int index = 0; index < ids.size() && index < 400; ++index)
            menu.addItem (index + 1, names[index]);

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&clipButton),
                            [safe = juce::Component::SafePointer<XyFilterPanel> (this), ids] (int result)
                            {
                                if (safe == nullptr || result <= 0 || result > ids.size())
                                    return;

                                if (safe->onClipDrop)
                                    safe->onClipDrop (ids[result - 1]);
                            });
    }

    XyFilterSettings settings;
    juce::TextButton powerButton { "Off" };
    juce::TextButton modeButtons[4];
    juce::TextButton poleButtons[4];
    juce::TextButton circuitButtons[XyFilterSettings::circuitCount];
    juce::TextButton lfoButton;
    juce::ComboBox shapeBox;
    juce::TextButton syncButton;
    juce::ComboBox targetBox;
    juce::TextButton clipButton;
    RecordDot recordButton;
    XyFilterPad pad;
    ToolKnob cutoffKnob, resonanceKnob, driveKnob, mixKnob, rateKnob, depthKnob;
    bool quiet = false;
    bool holding = false;
    bool dragOver = false;
};
