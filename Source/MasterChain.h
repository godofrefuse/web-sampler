#pragma once

#include <JuceHeader.h>
#include "Comp.h"
#include "Limit.h"
#include "ToneBiquad.h"
#include "Color.h"
#include "Fx.h"
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

// The Chain device: blocks on the finished mix before it leaves, in the order they are put in.
// Each block is an EQ, Dynamics (one band, or three squeezed on their own), Color (Amp, Tape,
// Exciter, or Crush, as the Color device has them), Width, a Limiter, or FX (Reverb, Delay, or Chorus,
// as the FX device has them), and can be turned off without losing its place. What comes out is measured for
// the LUFS and Scope devices, whether the chain is on or not.
struct ChainBlock
{
    // Saved by number: Color stands where the Saturator was.
    enum Type { eq, dynamics, color, width, limiter, fx, typeCount };

    int type = eq;
    bool on = true;
    // What each value means depends on the type; see the names below.
    std::array<float, 12> value {};

    // EQ: a low shelf, a bell, and a high shelf.
    enum { eqLowDb, eqLowHz, eqMidDb, eqMidHz, eqMidQ, eqHighDb, eqHighHz };
    // Dynamics: one band (threshold, ratio, attack, release, makeup) or three (squash and level each).
    // dynBands is the kind: 0 a compressor, 1 multiband, 2 a de-esser, 3 a gate.
    enum { dynBands, dynThreshold, dynRatio, dynAttack, dynRelease, dynMakeup,
           dynSquashLow, dynSquashMid, dynSquashHigh, dynLevelLow, dynLevelMid, dynLevelHigh };
    enum DynKind { dynCompressor, dynMultiband, dynDeEsser, dynGate, dynKindCount };
    // The de-esser keeps its frequency and range, and the gate its attack and release, in these places.
    enum { deEssHz = dynRatio, deEssRange = dynAttack, gateAttack = dynAttack, gateRelease = dynRelease };
    // Color: which part (a ColorSettings part), then its settings in the order the Color device lists them.
    enum { colorPart, colorA, colorB, colorC, colorD, colorE, colorF, colorG };
    // Width: how wide, and the lows kept in the middle.
    enum { widthAmount, widthMonoBass };
    // Limiter: how hard it is pushed, and the most the peaks may reach.
    enum { limitGain, limitCeiling };
    // FX: Reverb, Delay, or Chorus (0 to 2), its type, then the FX device's settings: Dry/Wet, its
    // two main knobs (Size and Tone, Time and Repeat, Rate and Depth), the reverb's pre-delay, decay,
    // low cut, width, and movement, whether Time or Rate follows the tempo, and the free delay time.
    enum { fxKind, fxType, fxMix, fxA, fxB, fxPre, fxDecay, fxLowCut, fxWidth, fxMod, fxSync, fxMs };

    static const char* name (int type)
    {
        static const char* const names[] = { "EQ", "Dynamics", "Color", "Width", "Limiter", "FX" };
        return juce::isPositiveAndBelow (type, (int) typeCount) ? names[type] : "";
    }

    static ChainBlock make (int type)
    {
        ChainBlock block;
        block.type = type;
        auto& v = block.value;

        switch (type)
        {
            case eq:
                v[eqLowHz] = 100.0f; v[eqMidHz] = 1000.0f; v[eqMidQ] = 0.8f; v[eqHighHz] = 8000.0f;
                break;
            case dynamics:
                setDynKind (block, dynCompressor);
                break;
            case color:
                setColorPart (block, ColorSettings::tape);
                break;
            case width:
                v[widthAmount] = 1.0f;
                break;
            case limiter:
                v[limitCeiling] = -1.0f;
                break;
            case fx:
                setFxKind (block, 0);
                break;
            default:
                break;
        }

        return block;
    }

    // An FX block set to Reverb, Delay, or Chorus, with the settings the FX device starts them at,
    // only lighter on the mix, as it is the whole song.
    static void setFxKind (ChainBlock& block, int kind)
    {
        const FxLayer fresh;
        auto& v = block.value;
        v = {};
        v[fxKind] = (float) juce::jlimit (0, 2, kind);
        v[fxType] = kind == 0 ? 1.0f : 0.0f;
        v[fxMix] = kind == 0 ? 0.15f : 0.2f;
        v[fxA] = fresh.a;
        v[fxB] = fresh.b;
        v[fxPre] = fresh.pre;
        v[fxDecay] = fresh.decay;
        v[fxLowCut] = fresh.lowCut;
        v[fxWidth] = fresh.width;
        v[fxMod] = fresh.mod;
        v[fxSync] = kind == 1 ? 1.0f : 0.0f;
        v[fxMs] = fresh.ms;
    }

    static int dynKindOf (const ChainBlock& block) { return juce::jlimit (0, (int) dynKindCount - 1, (int) std::lround (block.value[dynBands])); }

    // A Dynamics block set to a kind, with that kind's starting settings.
    static void setDynKind (ChainBlock& block, int kind)
    {
        auto& v = block.value;
        v = {};
        v[dynBands] = (float) juce::jlimit (0, (int) dynKindCount - 1, kind);

        if (kind == dynDeEsser)
        {
            v[dynThreshold] = -30.0f; v[deEssHz] = 6000.0f; v[deEssRange] = 6.0f;
        }
        else if (kind == dynGate)
        {
            v[dynThreshold] = -50.0f; v[gateAttack] = 2.0f; v[gateRelease] = 120.0f;
        }
        else if (kind == dynCompressor)
        {
            v[dynThreshold] = -18.0f; v[dynRatio] = 2.0f; v[dynAttack] = 20.0f; v[dynRelease] = 150.0f;
        }
    }

    static int fxKindOf (const ChainBlock& block) { return juce::jlimit (0, 2, (int) std::lround (block.value[fxKind])); }

    // An FX block as the FX engine takes it: one effect on.
    static FxSettings fxOf (const ChainBlock& block)
    {
        const auto& v = block.value;
        FxSettings s;
        s.on = true;
        s.kind = fxKindOf (block) + 1;
        s.type = juce::jlimit (0, s.kind == 1 ? 3 : 2, (int) std::lround (v[fxType]));
        s.mix = juce::jlimit (0.0f, 1.0f, v[fxMix]);
        s.a = juce::jlimit (0.0f, 1.0f, v[fxA]);
        s.b = juce::jlimit (0.0f, 1.0f, v[fxB]);
        s.reverb.pre = juce::jlimit (0.0f, 1.0f, v[fxPre]);
        s.reverb.decay = juce::jlimit (0.0f, 1.0f, v[fxDecay]);
        s.reverb.lowCut = juce::jlimit (0.0f, 1.0f, v[fxLowCut]);
        s.reverb.width = juce::jlimit (0.0f, 1.0f, v[fxWidth]);
        s.reverb.mod = juce::jlimit (0.0f, 1.0f, v[fxMod]);
        s.delay.sync = v[fxSync] > 0.5f;
        s.delay.rateSync = v[fxSync] > 0.5f;
        s.delay.ms = juce::jlimit (0.0f, 1.0f, v[fxMs]);
        return s;
    }

    // A Color block set to a part, with that part's settings as the Color device starts them.
    static void setColorPart (ChainBlock& block, int part)
    {
        const ColorSettings fresh;
        auto& v = block.value;
        v = {};
        v[colorPart] = (float) part;

        if (part == ColorSettings::amp)
        {
            v[colorA] = fresh.ampGain; v[colorB] = fresh.ampBass; v[colorC] = fresh.ampMid;
            v[colorD] = fresh.ampTreble; v[colorE] = fresh.ampLevelDb; v[colorF] = (float) fresh.ampCabinet; v[colorG] = fresh.ampMix;
        }
        else if (part == ColorSettings::tape)
        {
            v[colorA] = fresh.tapeDrive; v[colorB] = fresh.tapeWarmth; v[colorC] = fresh.tapeAge;
        }
        else if (part == ColorSettings::crush)
        {
            // Crush: bits, rate, tone, Dry/Wet, then its style and filter.
            v[colorA] = fresh.crushBits; v[colorB] = fresh.crushRate; v[colorC] = fresh.crushTone;
            v[colorD] = fresh.crushMix; v[colorE] = (float) fresh.crushStyle; v[colorF] = (float) fresh.crushFilter;
        }
        else
        {
            v[colorA] = fresh.exciterAmount; v[colorB] = fresh.exciterHz;
        }
    }

    // A Color block's part as the Color engine takes it: that part on, the others off.
    static ColorSettings colorOf (const ChainBlock& block)
    {
        ColorSettings s;
        const auto& v = block.value;
        const int part = juce::jlimit (0, (int) ColorSettings::partCount - 1, (int) std::lround (v[colorPart]));

        if (part == ColorSettings::amp)
        {
            s.ampOn = true;
            s.ampGain = v[colorA]; s.ampBass = v[colorB]; s.ampMid = v[colorC];
            s.ampTreble = v[colorD]; s.ampLevelDb = v[colorE];
            s.ampCabinet = juce::jlimit (0, ColorSettings::cabinetCount - 1, (int) std::lround (v[colorF]));
            s.ampMix = juce::jlimit (0.0f, 1.0f, v[colorG]);
        }
        else if (part == ColorSettings::tape)
        {
            s.tapeOn = true;
            s.tapeDrive = v[colorA]; s.tapeWarmth = v[colorB]; s.tapeAge = v[colorC];
        }
        else if (part == ColorSettings::crush)
        {
            s.crushOn = true;
            s.crushBits = juce::jlimit (0.0f, 1.0f, v[colorA]);
            s.crushRate = juce::jlimit (0.0f, 1.0f, v[colorB]);
            s.crushTone = juce::jlimit (0.0f, 1.0f, v[colorC]);
            s.crushMix = juce::jlimit (0.0f, 1.0f, v[colorD]);
            s.crushStyle = juce::jlimit (0, glitchCrushStyleCount - 1, (int) std::lround (v[colorE]));
            s.crushFilter = juce::jlimit (0, glitchCrushFilterCount - 1, (int) std::lround (v[colorF]));
        }
        else
        {
            s.exciterOn = true;
            s.exciterAmount = v[colorA]; s.exciterHz = juce::jlimit (1000.0f, 10000.0f, v[colorB]);
        }

        return s;
    }
};

// The Imager, Master's stereo stage: the width of the whole mix, and Stereoize, which opens a
// narrow or mono mix by adding to the sides only, so it still sums to mono as it was. It runs
// before the Chain's blocks, so a Limiter there still holds the peaks.
struct ImagerSettings
{
    bool on = false;
    float width = 1.0f;       // 0 mono, 1 as it is, 2 twice as wide
    bool stereoize = false;
    float amount = 0.5f;      // 0 to 1
    float delayMs = 8.0f;     // 1 to 20
    int mode = 0;             // I: one delay, warmer; II: two against each other, brighter and wider

    bool active() const { return on && (std::abs (width - 1.0f) > 0.001f || (stereoize && amount > 0.001f)); }
};

struct MasterSettings
{
    static constexpr int maxBlocks = 8;

    bool on = false;
    float targetLufs = -14.0f;
    ImagerSettings imager;
    int count = 0;
    std::array<ChainBlock, maxBlocks> blocks {};

    bool add (const ChainBlock& block)
    {
        if (count >= maxBlocks)
            return false;

        blocks[(size_t) count++] = block;
        return true;
    }

    void remove (int index)
    {
        if (index < 0 || index >= count)
            return;

        for (int i = index; i + 1 < count; ++i)
            blocks[(size_t) i] = blocks[(size_t) i + 1];

        --count;
    }

    void move (int from, int to)
    {
        if (from < 0 || from >= count || to < 0 || to >= count || from == to)
            return;

        const auto moving = blocks[(size_t) from];
        remove (from);

        for (int i = count; i > to; --i)
            blocks[(size_t) i] = blocks[(size_t) i - 1];

        blocks[(size_t) to] = moving;
        ++count;
    }

    // The last Limiter in the chain, or -1.
    int limiterIndex() const
    {
        for (int i = count - 1; i >= 0; --i)
            if (blocks[(size_t) i].type == ChainBlock::limiter)
                return i;

        return -1;
    }

    juce::String pack() const
    {
        juce::StringArray parts { "chain2", on ? "1" : "0", juce::String (targetLufs),
                                  "img:" + juce::StringArray { imager.on ? "1" : "0", juce::String (imager.width), imager.stereoize ? "1" : "0",
                                                               juce::String (imager.amount), juce::String (imager.delayMs), juce::String (imager.mode) }
                                               .joinIntoString (":") };

        for (int i = 0; i < count; ++i)
        {
            const auto& block = blocks[(size_t) i];
            juce::StringArray values;

            for (float each : block.value)
                values.add (juce::String (each));

            parts.add (juce::String (block.type) + ":" + (block.on ? "1" : "0") + ":" + values.joinIntoString (";"));
        }

        return parts.joinIntoString ("|");
    }

    static MasterSettings unpack (const juce::String& text)
    {
        MasterSettings s;
        const auto parts = juce::StringArray::fromTokens (text, "|", {});

        if (parts.size() < 3 || parts[0] != "chain2")
            return s;

        s.on = parts[1] == "1";
        s.targetLufs = juce::jlimit (-30.0f, -6.0f, parts[2].getFloatValue());

        for (int i = 3; i < parts.size(); ++i)
        {
            const auto fields = juce::StringArray::fromTokens (parts[i], ":", {});

            if (fields.size() == 7 && fields[0] == "img")
            {
                s.imager.on = fields[1] == "1";
                s.imager.width = juce::jlimit (0.0f, 2.0f, fields[2].getFloatValue());
                s.imager.stereoize = fields[3] == "1";
                s.imager.amount = juce::jlimit (0.0f, 1.0f, fields[4].getFloatValue());
                s.imager.delayMs = juce::jlimit (1.0f, 20.0f, fields[5].getFloatValue());
                s.imager.mode = juce::jlimit (0, 1, fields[6].getIntValue());
                continue;
            }

            if (fields.size() != 3)
                continue;

            ChainBlock block;
            block.type = juce::jlimit (0, (int) ChainBlock::typeCount - 1, fields[0].getIntValue());
            block.on = fields[1] == "1";
            const auto values = juce::StringArray::fromTokens (fields[2], ";", {});

            for (int v = 0; v < juce::jmin (values.size(), (int) block.value.size()); ++v)
                block.value[(size_t) v] = values[v].getFloatValue();

            s.add (block);
        }

        return s;
    }
};

// The chains to start from.
struct MasterChainPreset
{
    const char* name;
    MasterSettings settings;
};

inline std::vector<MasterChainPreset> masterChainPresets()
{
    std::vector<MasterChainPreset> list;
    const auto limiter = [] (float gain, float ceiling)
    {
        auto block = ChainBlock::make (ChainBlock::limiter);
        block.value[ChainBlock::limitGain] = gain;
        block.value[ChainBlock::limitCeiling] = ceiling;
        return block;
    };
    const auto tape = [] (float drive, float warmth, float age)
    {
        auto block = ChainBlock::make (ChainBlock::color);
        ChainBlock::setColorPart (block, ColorSettings::tape);
        block.value[ChainBlock::colorA] = drive;
        block.value[ChainBlock::colorB] = warmth;
        block.value[ChainBlock::colorC] = age;
        return block;
    };
    const auto exciter = [] (float amount, float hz)
    {
        auto block = ChainBlock::make (ChainBlock::color);
        ChainBlock::setColorPart (block, ColorSettings::exciter);
        block.value[ChainBlock::colorA] = amount;
        block.value[ChainBlock::colorB] = hz;
        return block;
    };
    const auto bands = [] (float low, float mid, float high)
    {
        auto block = ChainBlock::make (ChainBlock::dynamics);
        block.value[ChainBlock::dynBands] = 1.0f;
        block.value[ChainBlock::dynSquashLow] = low;
        block.value[ChainBlock::dynSquashMid] = mid;
        block.value[ChainBlock::dynSquashHigh] = high;
        return block;
    };
    const auto width = [] (float amount, bool monoBass)
    {
        auto block = ChainBlock::make (ChainBlock::width);
        block.value[ChainBlock::widthAmount] = amount;
        block.value[ChainBlock::widthMonoBass] = monoBass ? 1.0f : 0.0f;
        return block;
    };

    MasterSettings clean;
    clean.on = true;
    clean.add (limiter (0.0f, -1.0f));
    list.push_back ({ "Clean", clean });

    MasterSettings warm;
    warm.on = true;
    warm.add (tape (0.35f, 0.6f, 0.15f));
    warm.add (bands (0.3f, 0.2f, 0.15f));
    warm.add (limiter (2.0f, -1.0f));
    list.push_back ({ "Warm tape", warm });

    MasterSettings vintage;
    vintage.on = true;
    vintage.add (ChainBlock::make (ChainBlock::eq));
    vintage.blocks[0].value[ChainBlock::eqHighDb] = -2.0f;
    vintage.add (tape (0.45f, 0.5f, 0.5f));
    vintage.add (width (0.9f, true));
    vintage.add (limiter (1.5f, -1.0f));
    list.push_back ({ "Vintage", vintage });

    MasterSettings loud;
    loud.on = true;
    loud.targetLufs = -9.0f;
    loud.add (bands (0.6f, 0.55f, 0.5f));
    loud.add (exciter (0.25f, 4000.0f));
    loud.add (limiter (6.0f, -0.5f));
    list.push_back ({ "Loud", loud });

    MasterSettings wide;
    wide.on = true;
    wide.add (width (1.4f, true));
    wide.add (limiter (1.0f, -1.0f));
    list.push_back ({ "Wide", wide });

    MasterSettings podcast;
    podcast.on = true;
    podcast.targetLufs = -16.0f;
    podcast.add (ChainBlock::make (ChainBlock::eq));
    podcast.blocks[0].value[ChainBlock::eqLowDb] = -3.0f;
    podcast.add (bands (0.2f, 0.5f, 0.3f));
    podcast.add (width (0.6f, false));
    podcast.add (limiter (3.0f, -1.0f));
    list.push_back ({ "Podcast", podcast });
    return list;
}

// Splits into lows, mids, and highs that add back to the whole: fourth-order crossovers at
// 180 Hz and 2.5 kHz, the lows passed through the upper crossover's phase so the bands line up.
class MasterBands
{
public:
    void prepare (double rate)
    {
        lowA = lowB = MasterBiquad::lowPass (rate, 180.0);
        restA = restB = MasterBiquad::highPass (rate, 180.0);
        midA = midB = MasterBiquad::lowPass (rate, 2500.0);
        highA = highB = MasterBiquad::highPass (rate, 2500.0);
        alignLowA = alignLowB = MasterBiquad::lowPass (rate, 2500.0);
        alignHighA = alignHighB = MasterBiquad::highPass (rate, 2500.0);
        reset();
    }

    void reset()
    {
        for (auto* f : { &lowA, &lowB, &restA, &restB, &midA, &midB, &highA, &highB, &alignLowA, &alignLowB, &alignHighA, &alignHighB })
            f->reset();
    }

    void split (int channel, float in, float& low, float& mid, float& high)
    {
        low = lowB.run (channel, lowA.run (channel, in));
        const float rest = restB.run (channel, restA.run (channel, in));
        mid = midB.run (channel, midA.run (channel, rest));
        high = highB.run (channel, highA.run (channel, rest));
        // The upper crossover's all-pass, on the lows too.
        low = alignLowB.run (channel, alignLowA.run (channel, low)) + alignHighB.run (channel, alignHighA.run (channel, low));
    }

private:
    MasterBiquad lowA, lowB, restA, restB, midA, midB, highA, highB, alignLowA, alignLowB, alignHighA, alignHighB;
};

// What comes out, measured on the audio thread and read by the LUFS and Scope devices.
class MasterMeters
{
public:
    static constexpr int scopeSize = 2048;
    // 100 ms hops for an hour, for the integrated loudness.
    static constexpr int hopCapacity = 36000;

    MasterMeters() : hops ((size_t) hopCapacity, 0.0f) {}

    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        shelf = MasterBiquad::loudnessShelf (rate);
        highPass = MasterBiquad::loudnessHighPass (rate);
        hopLength = juce::jmax (1, (int) std::lround (rate * 0.1));
        reset();
    }

    void reset()
    {
        shelf.reset();
        highPass.reset();
        hopSum = 0.0;
        hopCount = 0;
        recent = {};
        recentAt = 0;
        hopsWritten.store (0);
        momentary.store (-120.0f);
        shortTerm.store (-120.0f);
        peakHold.store (0.0f);
        corrLR = corrLL = corrRR = 0.0;
    }

    void requestReset() { resetWanted.store (true); }

    void measure (const float* left, const float* right, int num)
    {
        if (resetWanted.exchange (false))
            reset();

        double sumLR = 0.0, sumLL = 0.0, sumRR = 0.0;
        float peak = 0.0f;
        int at = scopeWrite.load (std::memory_order_relaxed);

        for (int index = 0; index < num; ++index)
        {
            const float l = left[index];
            const float r = right != nullptr ? right[index] : l;
            peak = juce::jmax (peak, std::abs (l), std::abs (r));
            sumLR += (double) l * r;
            sumLL += (double) l * l;
            sumRR += (double) r * r;
            scopeL[(size_t) at] = l;
            scopeR[(size_t) at] = r;
            at = (at + 1) % scopeSize;

            const float wl = highPass.run (0, shelf.run (0, l));
            const float wr = highPass.run (1, shelf.run (1, r));
            hopSum += (double) wl * wl + (double) wr * wr;

            if (++hopCount >= hopLength)
                finishHop();
        }

        scopeWrite.store (at, std::memory_order_release);
        peakHold.store (juce::jmax (peakHold.load(), peak));
        // Correlation over about the last 300 ms, as a correlation meter shows it: one audio block
        // alone is a few milliseconds, and the reading jumped about with every beat.
        const double keep = std::exp (-(double) num / (rate * 0.3));
        corrLR = corrLR * keep + sumLR;
        corrLL = corrLL * keep + sumLL;
        corrRR = corrRR * keep + sumRR;
        const double norm = std::sqrt (corrLL * corrRR);
        correlation.store (norm > 1.0e-9 ? (float) juce::jlimit (-1.0, 1.0, corrLR / norm) : 0.0f);
    }

    // The last count left and right samples, oldest first.
    void scope (std::vector<float>& left, std::vector<float>& right, int count) const
    {
        count = juce::jlimit (0, scopeSize, count);
        left.resize ((size_t) count);
        right.resize ((size_t) count);
        const int end = scopeWrite.load (std::memory_order_acquire);

        for (int index = 0; index < count; ++index)
        {
            const int at = (end - count + index + scopeSize) % scopeSize;
            left[(size_t) index] = scopeL[(size_t) at];
            right[(size_t) index] = scopeR[(size_t) at];
        }
    }

    // How many 100 ms hops are kept, and the short-term loudness that ended at one: for the history.
    int hopCount100ms() const { return juce::jmin (hopsWritten.load (std::memory_order_acquire), hopCapacity); }

    float shortTermAt (int lastHop) const
    {
        if (lastHop < 0)
            return -120.0f;

        double sum = 0.0;
        int used = 0;

        for (int back = 0; back < 30 && lastHop - back >= 0; ++back, ++used)
            sum += hops[(size_t) (lastHop - back)];

        return used > 0 ? lufs (sum / used) : -120.0f;
    }

    // Integrated loudness from the start (or the last reset), gated as BS.1770 says.
    float integrated() const
    {
        const int count = hopCount100ms();

        if (count < 4)
            return -120.0f;

        // Each 400 ms block is four hops; blocks step by one hop.
        const auto blockPower = [this] (int last)
        {
            return 0.25 * ((double) hops[(size_t) last] + hops[(size_t) last - 1] + hops[(size_t) last - 2] + hops[(size_t) last - 3]);
        };
        double sum = 0.0;
        int kept = 0;

        for (int last = 3; last < count; ++last)
            if (const double power = blockPower (last); lufs (power) > -70.0f)
            {
                sum += power;
                ++kept;
            }

        if (kept == 0)
            return -120.0f;

        const float relative = lufs (sum / kept) - 10.0f;
        sum = 0.0;
        kept = 0;

        for (int last = 3; last < count; ++last)
            if (const double power = blockPower (last); lufs (power) > -70.0f && lufs (power) > relative)
            {
                sum += power;
                ++kept;
            }

        return kept > 0 ? lufs (sum / kept) : -120.0f;
    }

    float takePeak() { return peakHold.exchange (0.0f); }

    std::atomic<float> momentary { -120.0f }, shortTerm { -120.0f }, correlation { 0.0f };
    // The Limiter blocks' reduction, deepest of them, in dB.
    std::atomic<float> reductionDb { 0.0f };

private:
    static float lufs (double power) { return (float) (-0.691 + 10.0 * std::log10 (juce::jmax (1.0e-12, power))); }

    void finishHop()
    {
        const float power = (float) (hopSum / (double) hopLength);
        hopSum = 0.0;
        hopCount = 0;
        recent[(size_t) recentAt] = power;
        recentAt = (recentAt + 1) % (int) recent.size();

        const int written = hopsWritten.load (std::memory_order_relaxed);

        if (written < hopCapacity)
        {
            hops[(size_t) written] = power;
            hopsWritten.store (written + 1, std::memory_order_release);
        }

        const auto mean = [this] (int count)
        {
            double sum = 0.0;

            for (int back = 1; back <= count; ++back)
                sum += recent[(size_t) ((recentAt - back + (int) recent.size()) % (int) recent.size())];

            return sum / count;
        };
        momentary.store (lufs (mean (4)));
        shortTerm.store (lufs (mean (30)));
    }

    double rate = 48000.0;
    MasterBiquad shelf, highPass;
    int hopLength = 4800;
    double corrLR = 0.0, corrLL = 0.0, corrRR = 0.0;
    double hopSum = 0.0;
    int hopCount = 0;
    std::array<float, 30> recent {};
    int recentAt = 0;
    std::vector<float> hops;
    std::atomic<int> hopsWritten { 0 };
    std::array<float, scopeSize> scopeL {}, scopeR {};
    std::atomic<int> scopeWrite { 0 };
    std::atomic<float> peakHold { 0.0f };
    std::atomic<bool> resetWanted { false };
};

// The processing. Settings come from the Chain panel through set(); the audio thread takes the
// newest copy at the start of each block without waiting. Each place in the chain keeps its own
// filters and envelopes; a block moved to another place starts them fresh.
class MasterChain
{
public:
    void set (const MasterSettings& next)
    {
        // An FX block's place gets its engine here, off the audio thread, and keeps it: the
        // engine holds seconds of delay, so places without FX never carry one.
        for (int i = 0; i < next.count; ++i)
        {
            if (next.blocks[(size_t) i].type != ChainBlock::fx || fxEngines[(size_t) i].load() != nullptr)
                continue;

            auto engine = std::make_unique<FxEngine>();
            engine->prepare (rate);
            fxEngines[(size_t) i].store (engine.get());
            fxOwned[(size_t) i] = std::move (engine);
        }

        const juce::SpinLock::ScopedLockType hold (lock);
        pending = next;
        changed = true;
    }

    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;

        for (auto& slot : slots)
            slot.prepare (rate);

        for (auto& engine : fxOwned)
            if (engine != nullptr)
                engine->prepare (rate);

        imagerLine.assign ((size_t) std::ceil (rate * 0.034) + 2, 0.0f);
        imagerAt = 0;
        imagerLow = { 0.0f, 0.0f };
        meters.prepare (rate);
        prepared = true;
    }

    // The scratch for the bands, sized off the audio thread.
    void prepareBands (int maxBlock) { bandBuffer.setSize (6, juce::jmax (maxBlock, 8192)); }

    // bpm is for FX blocks whose Time or Rate follows the tempo.
    void process (juce::AudioBuffer<float>& buffer, int start, int num, double bpm = 120.0)
    {
        {
            const juce::SpinLock::ScopedTryLockType hold (lock);

            if (hold.isLocked() && changed)
            {
                // A block that is not the same kind as before in its place starts fresh.
                for (int i = 0; i < pending.count; ++i)
                    if (i >= current.count || current.blocks[(size_t) i].type != pending.blocks[(size_t) i].type)
                    {
                        slots[(size_t) i].reset();

                        if (auto* engine = fxEngines[(size_t) i].load())
                            engine->reset();
                    }

                current = pending;
                changed = false;
            }
        }

        if (! prepared || num <= 0 || buffer.getNumChannels() <= 0)
            return;

        auto* left = buffer.getWritePointer (0, start);
        auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1, start) : nullptr;
        float deepest = 0.0f;

        if (right != nullptr && current.imager.active())
            runImager (left, right, num, current.imager);

        if (current.on)
        {
            for (int i = 0; i < current.count; ++i)
            {
                const auto& block = current.blocks[(size_t) i];

                if (! block.on)
                    continue;

                if (block.type == ChainBlock::fx)
                {
                    if (auto* engine = fxEngines[(size_t) i].load())
                        engine->process (buffer, start, num, ChainBlock::fxOf (block), bpm);

                    continue;
                }

                deepest = juce::jmax (deepest, slots[(size_t) i].run (block, buffer, start, num, left, right, bandBuffer));
            }
        }

        meters.reductionDb.store (deepest);
        meters.measure (left, right, num);
    }

    MasterMeters meters;

private:
    void runImager (float* left, float* right, int num, const ImagerSettings& s)
    {
        if (imagerLine.size() < 4)
            return;

        const int size = (int) imagerLine.size();
        const int first = juce::jlimit (1, size - 2, (int) std::lround (s.delayMs * 0.001 * rate));
        const int second = juce::jlimit (1, size - 2, (int) std::lround (s.delayMs * 1.618 * 0.001 * rate));
        // The added side leaves the lows alone, so the bass stays in the middle.
        const float lowPole = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * 300.0 / rate));
        const float amount = s.stereoize ? s.amount * 0.7f : 0.0f;
        const float width = juce::jlimit (0.0f, 2.0f, s.width);

        for (int i = 0; i < num; ++i)
        {
            const float mid = 0.5f * (left[i] + right[i]);
            float side = 0.5f * (left[i] - right[i]) * width;
            imagerLine[(size_t) imagerAt] = mid;

            if (amount > 0.0f)
            {
                const float a = imagerLine[(size_t) ((imagerAt - first + size) % size)];
                imagerLow[0] += lowPole * (a - imagerLow[0]);
                float added = a - imagerLow[0];

                if (s.mode == 1)
                {
                    const float b = imagerLine[(size_t) ((imagerAt - second + size) % size)];
                    imagerLow[1] += lowPole * (b - imagerLow[1]);
                    added = 0.7f * (added - (b - imagerLow[1]));
                }

                side += amount * added;
            }

            imagerAt = (imagerAt + 1) % size;
            left[i] = mid + side;
            right[i] = mid - side;
        }
    }

    std::vector<float> imagerLine;
    int imagerAt = 0;
    std::array<float, 2> imagerLow {};

    struct Slot
    {
        MasterBiquad low, mid, high;
        CompEngine comp;
        MasterBands bands;
        std::array<CompEngine, 3> bandComps;
        LimitEngine limiter;
        ColorEngine colorEngine;
        float sideLow = 0.0f;
        float gateLevel = 0.0f, gateGain = 0.0f;
        int gateHold = 0;
        double rate = 48000.0;

        void prepare (double sampleRate)
        {
            rate = sampleRate;
            comp.prepare (rate);
            bands.prepare (rate);

            for (auto& each : bandComps)
                each.prepare (rate);

            limiter.prepare (rate);
            colorEngine.prepare (rate);
            reset();
        }

        void reset()
        {
            low.reset();
            mid.reset();
            high.reset();
            comp.reset();
            bands.reset();

            for (auto& each : bandComps)
                each.reset();

            limiter.reset();
            colorEngine.reset();
            sideLow = 0.0f;
            gateLevel = gateGain = 0.0f;
            gateHold = 0;
        }

        float pole (double hz) const { return (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * hz / rate)); }

        // A noise gate on the louder side: open over the attack above the threshold, held 10 ms
        // once the sound falls 4 dB under it, then closed over the release.
        void runGate (float** data, int channels, int num, float thresholdDb, float attackMs, float releaseMs)
        {
            const float open = juce::Decibels::decibelsToGain (juce::jlimit (-80.0f, 0.0f, thresholdDb));
            const float close = open * juce::Decibels::decibelsToGain (-4.0f);
            const float attackStep = (float) (1.0 - std::exp (-1.0 / (juce::jlimit (0.1f, 100.0f, attackMs) * 0.001 * rate)));
            const float releaseStep = (float) (1.0 - std::exp (-1.0 / (juce::jlimit (5.0f, 2000.0f, releaseMs) * 0.001 * rate)));
            const float followStep = (float) (1.0 - std::exp (-1.0 / (0.002 * rate)));
            const int holdFor = (int) std::lround (rate * 0.010);

            for (int index = 0; index < num; ++index)
            {
                float amp = 0.0f;

                for (int channel = 0; channel < channels; ++channel)
                    amp = juce::jmax (amp, std::abs (data[channel][index]));

                gateLevel = amp > gateLevel ? amp : gateLevel + (amp - gateLevel) * followStep;

                if (gateLevel >= open)
                    gateHold = holdFor;
                else if (gateLevel < close && gateHold > 0)
                    --gateHold;

                const bool opened = gateLevel >= open || gateHold > 0;
                gateGain += ((opened ? 1.0f : 0.0f) - gateGain) * (opened ? attackStep : releaseStep);

                for (int channel = 0; channel < channels; ++channel)
                    data[channel][index] *= gateGain;
            }
        }

        // Returns the limiter's reduction in dB, or 0.
        float run (const ChainBlock& block, juce::AudioBuffer<float>& buffer, int start, int num, float* left, float* right,
                   juce::AudioBuffer<float>& scratch)
        {
            const auto& v = block.value;
            const int channels = right != nullptr ? 2 : 1;
            float* data[2] = { left, right };

            switch (block.type)
            {
                case ChainBlock::eq:
                {
                    const double nyquist = rate * 0.45;
                    low.take (MasterBiquad::shelf (rate, juce::jlimit (20.0, nyquist, (double) v[ChainBlock::eqLowHz]), v[ChainBlock::eqLowDb], false));
                    mid.take (MasterBiquad::bell (rate, juce::jlimit (20.0, nyquist, (double) v[ChainBlock::eqMidHz]),
                                                  juce::jlimit (0.2, 8.0, (double) v[ChainBlock::eqMidQ]), v[ChainBlock::eqMidDb]));
                    high.take (MasterBiquad::shelf (rate, juce::jlimit (20.0, nyquist, (double) v[ChainBlock::eqHighHz]), v[ChainBlock::eqHighDb], true));

                    for (int channel = 0; channel < channels; ++channel)
                        for (int index = 0; index < num; ++index)
                            data[channel][index] = high.run (channel, mid.run (channel, low.run (channel, data[channel][index])));

                    return 0.0f;
                }

                case ChainBlock::dynamics:
                {
                    const int kind = ChainBlock::dynKindOf (block);

                    if (kind == ChainBlock::dynDeEsser)
                    {
                        CompSettings settings;
                        settings.on = false;
                        settings.deEssOn = true;
                        settings.deEssFreq = juce::jlimit (2000.0f, 16000.0f, v[ChainBlock::deEssHz]);
                        settings.deEssThresholdDb = juce::jlimit (-60.0f, 0.0f, v[ChainBlock::dynThreshold]);
                        settings.deEssRangeDb = juce::jlimit (0.0f, 24.0f, v[ChainBlock::deEssRange]);
                        comp.process (buffer, start, num, settings);
                        return 0.0f;
                    }

                    if (kind == ChainBlock::dynGate)
                    {
                        runGate (data, channels, num, v[ChainBlock::dynThreshold], v[ChainBlock::gateAttack], v[ChainBlock::gateRelease]);
                        return 0.0f;
                    }

                    if (kind == ChainBlock::dynCompressor)
                    {
                        CompSettings settings;
                        settings.on = true;
                        settings.thresholdDb = v[ChainBlock::dynThreshold];
                        settings.ratio = v[ChainBlock::dynRatio];
                        settings.attackMs = v[ChainBlock::dynAttack];
                        settings.releaseMs = v[ChainBlock::dynRelease];
                        settings.makeupDb = v[ChainBlock::dynMakeup];
                        comp.process (buffer, start, num, settings);
                        return 0.0f;
                    }

                    if (scratch.getNumSamples() < num || scratch.getNumChannels() < 6)
                        return 0.0f;

                    for (int channel = 0; channel < channels; ++channel)
                        for (int index = 0; index < num; ++index)
                        {
                            float lo, mi, hi;
                            bands.split (channel, data[channel][index], lo, mi, hi);
                            scratch.setSample (channel, index, lo);
                            scratch.setSample (2 + channel, index, mi);
                            scratch.setSample (4 + channel, index, hi);
                        }

                    for (int channel = 0; channel < channels; ++channel)
                        juce::FloatVectorOperations::clear (data[channel], num);

                    for (int band = 0; band < 3; ++band)
                    {
                        juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers() + band * 2, channels, num);
                        const float amount = juce::jlimit (0.0f, 1.0f, v[(size_t) ChainBlock::dynSquashLow + (size_t) band]);

                        if (amount > 0.001f)
                        {
                            CompSettings settings;
                            settings.on = true;
                            settings.thresholdDb = -6.0f - amount * 24.0f;
                            settings.ratio = 1.5f + amount * 4.5f;
                            settings.attackMs = band == 0 ? 20.0f : band == 1 ? 10.0f : 4.0f;
                            settings.releaseMs = band == 0 ? 180.0f : band == 1 ? 130.0f : 90.0f;
                            settings.makeupDb = amount * 6.0f;
                            bandComps[(size_t) band].process (view, 0, num, settings);
                        }

                        const float gain = juce::Decibels::decibelsToGain (v[(size_t) ChainBlock::dynLevelLow + (size_t) band]);

                        for (int channel = 0; channel < channels; ++channel)
                            juce::FloatVectorOperations::addWithMultiply (data[channel], view.getReadPointer (channel), gain, num);
                    }

                    return 0.0f;
                }

                case ChainBlock::color:
                    colorEngine.process (buffer, start, num, ChainBlock::colorOf (block));
                    return 0.0f;

                case ChainBlock::width:
                {
                    if (right == nullptr)
                        return 0.0f;

                    const float amount = juce::jlimit (0.0f, 2.0f, v[ChainBlock::widthAmount]);
                    const bool monoBass = v[ChainBlock::widthMonoBass] > 0.5f;
                    const float bassPole = pole (120.0);

                    for (int index = 0; index < num; ++index)
                    {
                        const float middle = 0.5f * (left[index] + right[index]);
                        float side = 0.5f * (left[index] - right[index]);
                        sideLow += bassPole * (side - sideLow);

                        if (monoBass)
                            side -= sideLow;

                        side *= amount;
                        left[index] = middle + side;
                        right[index] = middle - side;
                    }

                    return 0.0f;
                }

                case ChainBlock::limiter:
                {
                    LimitSettings settings;
                    settings.on = true;
                    settings.gainDb = juce::jlimit (0.0f, 18.0f, v[ChainBlock::limitGain]);
                    settings.ceilingDb = juce::jlimit (-3.0f, -0.1f, v[ChainBlock::limitCeiling]);
                    settings.thresholdDb = settings.ceilingDb;
                    settings.releaseMs = 80.0f;
                    return limiter.process (buffer, start, num, settings);
                }

                default:
                    return 0.0f;
            }
        }
    };

    juce::SpinLock lock;
    MasterSettings pending, current;
    bool changed = false;
    bool prepared = false;
    double rate = 48000.0;
    std::array<Slot, MasterSettings::maxBlocks> slots;
    // FX blocks' engines by place: made in set(), read by the audio thread.
    std::array<std::unique_ptr<FxEngine>, MasterSettings::maxBlocks> fxOwned;
    std::array<std::atomic<FxEngine*>, MasterSettings::maxBlocks> fxEngines {};
    juce::AudioBuffer<float> bandBuffer;
};

// The chain on a finished buffer, for export: the same blocks, start to end.
inline void applyMasterBuffer (juce::AudioBuffer<float>& audio, double sampleRate, const MasterSettings& settings, double bpm = 120.0)
{
    if (((! settings.on || settings.count == 0) && ! settings.imager.active()) || audio.getNumSamples() <= 0 || audio.getNumChannels() <= 0)
        return;

    auto chain = std::make_unique<MasterChain>();
    chain->prepare (sampleRate);
    chain->prepareBands (4096);
    chain->set (settings);
    const int total = audio.getNumSamples();

    for (int start = 0; start < total; start += 4096)
        chain->process (audio, start, juce::jmin (4096, total - start), bpm);
}
