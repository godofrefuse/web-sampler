#pragma once

#include "Eq.h"
#include "Fx.h"
#include "Drive.h"
#include "Glitch.h"
#include "Comp.h"
#include "Limit.h"
#include "Arp.h"
#include <vector>

// One insert rack for Drums, Seq, Synth, Piano, Sampler, Beat, or Vocoder.
// Clip effects stay on the clip. These do not share that state.

inline constexpr int effectBusCount = 7;
inline constexpr int routeEq = 0;
inline constexpr int routeFx = 1;
inline constexpr int routeDrive = 2;
inline constexpr int routeGlitch = 3;
inline constexpr int routeDyn = 4;
inline constexpr int routeArp = 5;
inline constexpr int routeCount = 6;

inline const char* effectBusName (int channel)
{
    static const char* names[] = { "Drums", "Seq", "Synth", "Piano roll", "Sampler", "Looper", "Vocoder" };
    return names[juce::jlimit (0, effectBusCount - 1, channel)];
}

struct BusRack
{
    EqSettings eq;
    FxSettings fx;
    int fxShown = 1;
    DriveSettings drive;
    GlitchSettings glitch;
    CompSettings comp;
    LimitSettings limit;
    ArpSettings arp;

    BusRack()
    {
        defaultEqPoints (eq.point);
        arp.on = false;
        arp.sample = false;
        arp.synth = false;
        arp.sampler = false;
    }

    bool audioActive() const
    {
        return eq.active() || fx.active() || drive.active() || glitch.active()
            || comp.active() || limit.active() || arp.on;
    }
};

struct EffectRoute
{
    int bus = -1;
    juce::String clipId;
    juce::StringArray pinned;
};

struct ClipArpState
{
    juce::String id;
    ArpSettings settings;
};

inline juce::String packBusRack (const BusRack& rack)
{
    juce::StringArray lines;
    lines.add ("v1");
    lines.add ("eq=" + juce::String (rack.eq.on ? 1 : 0));

    for (int index = 0; index < eqPointCount; ++index)
    {
        const auto& band = rack.eq.point[index];
        lines.add ("p" + juce::String (index) + "="
                   + juce::String (band.on ? 1 : 0) + ","
                   + juce::String (band.type) + ","
                   + juce::String (band.hz, 2) + ","
                   + juce::String (band.gainDb, 2) + ","
                   + juce::String (band.q, 3) + ","
                   + juce::String (eqNormalizeSlope (band.slope)));
    }

    const auto layer = [] (const char* name, const FxLayer& shown)
    {
        return juce::String (name) + "="
             + juce::String (shown.on ? 1 : 0) + ","
             + juce::String (shown.type) + ","
             + juce::String (shown.mix, 4) + ","
             + juce::String (shown.a, 4) + ","
             + juce::String (shown.b, 4);
    };

    lines.add ("fxs=" + juce::String (juce::jlimit (1, 3, rack.fxShown)));
    lines.add (layer ("rev", rack.fx.reverb));
    lines.add (layer ("del", rack.fx.delay));
    lines.add (layer ("cho", rack.fx.chorus));
    lines.add ("revx=" + rack.fx.reverb.packMore());
    lines.add ("delx=" + rack.fx.delay.packMore());
    lines.add ("chox=" + rack.fx.chorus.packMore());
    lines.add ("drv=" + juce::String (rack.drive.on ? 1 : 0) + ","
               + juce::String (rack.drive.drive, 4) + ","
               + juce::String (rack.drive.filter, 4) + ","
               + juce::String (rack.drive.mix, 4) + ","
               + juce::String (rack.drive.mode) + ","
               + juce::String (rack.drive.wave));
    lines.add ("clr=" + rack.drive.color.pack());
    lines.add ("gl=" + juce::String (rack.glitch.kind) + ","
               + juce::String (rack.glitch.a, 4) + ","
               + juce::String (rack.glitch.b, 4) + ","
               + juce::String (rack.glitch.on ? 1 : 0) + ","
               + juce::String (rack.glitch.c, 4) + ","
               + juce::String (rack.glitch.style) + ","
               + juce::String (rack.glitch.filter) + ","
               + juce::String (rack.glitch.tone, 4) + ","
               + juce::String (rack.glitch.mix, 4) + ","
               + juce::String (rack.glitch.steps));
    lines.add ("cmp=" + juce::String (rack.comp.on ? 1 : 0) + ","
               + juce::String (rack.comp.thresholdDb, 2) + ","
               + juce::String (rack.comp.ratio, 2) + ","
               + juce::String (rack.comp.attackMs, 2) + ","
               + juce::String (rack.comp.releaseMs, 2) + ","
               + juce::String (rack.comp.makeupDb, 2));
    lines.add ("des=" + juce::String (rack.comp.deEssOn ? 1 : 0) + ","
               + juce::String (rack.comp.deEssFreq, 1) + ","
               + juce::String (rack.comp.deEssThresholdDb, 2) + ","
               + juce::String (rack.comp.deEssRangeDb, 2));
    lines.add ("lim=" + juce::String (rack.limit.on ? 1 : 0) + ","
               + juce::String (rack.limit.thresholdDb, 2) + ","
               + juce::String (rack.limit.releaseMs, 2) + ","
               + juce::String (rack.limit.ceilingDb, 2) + ","
               + juce::String (rack.limit.gainDb, 2));
    lines.add ("har=" + rack.fx.harmony.pack());
    lines.add ("arp=" + juce::String (rack.arp.on ? 1 : 0) + ","
               + juce::String (rack.arp.pattern) + ","
               + juce::String (rack.arp.rate) + ","
               + juce::String (rack.arp.octaves) + ","
               + juce::String (rack.arp.gate, 3));
    return lines.joinIntoString (";");
}

inline void unpackBusRack (const juce::String& packed, BusRack& rack)
{
    if (packed.isEmpty())
        return;

    const auto lines = juce::StringArray::fromTokens (packed, ";", "");

    for (const auto& line : lines)
    {
        if (! line.contains ("="))
            continue;

        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim();
        const auto body = line.fromFirstOccurrenceOf ("=", false, false).trim();
        const auto field = juce::StringArray::fromTokens (body, ",", "");

        const auto takeF = [&field] (int index, float fallback)
        {
            if (index < 0 || index >= field.size())
                return fallback;

            return field[index].getFloatValue();
        };
        const auto takeI = [&field] (int index, int fallback)
        {
            if (index < 0 || index >= field.size())
                return fallback;

            return field[index].getIntValue();
        };
        const auto takeLayer = [&] (FxLayer& layer)
        {
            if (field.size() < 5)
                return;

            layer.on = takeI (0, layer.on ? 1 : 0) != 0;
            layer.type = juce::jlimit (0, 3, takeI (1, layer.type));
            layer.mix = juce::jlimit (0.0f, 1.0f, takeF (2, layer.mix));
            layer.a = juce::jlimit (0.0f, 1.0f, takeF (3, layer.a));
            layer.b = juce::jlimit (0.0f, 1.0f, takeF (4, layer.b));
        };

        if (key == "eq")
            rack.eq.on = body.getIntValue() != 0;
        else if (key.length() == 2 && key[0] == 'p' && key[1] >= '0' && key[1] <= '7')
        {
            const int index = key[1] - '0';

            if (field.size() < 6)
                continue;

            auto& band = rack.eq.point[index];
            band.on = takeI (0, 0) != 0;
            band.type = juce::jlimit (0, 5, takeI (1, band.type));
            band.hz = juce::jlimit (20.0f, 20000.0f, takeF (2, band.hz));
            band.gainDb = juce::jlimit (-eqMaxGainDb, eqMaxGainDb, takeF (3, band.gainDb));
            band.q = juce::jlimit (0.2f, 12.0f, takeF (4, band.q));
            band.slope = eqNormalizeSlope (takeI (5, band.slope));
        }
        else if (key == "fxs")
            rack.fxShown = juce::jlimit (1, 3, body.getIntValue());
        else if (key == "rev")
            takeLayer (rack.fx.reverb);
        else if (key == "del")
            takeLayer (rack.fx.delay);
        else if (key == "cho")
            takeLayer (rack.fx.chorus);
        else if (key == "revx")
            rack.fx.reverb.unpackMore (body);
        else if (key == "delx")
            rack.fx.delay.unpackMore (body);
        else if (key == "chox")
            rack.fx.chorus.unpackMore (body);
        else if (key == "drv" && field.size() >= 6)
        {
            rack.drive.on = takeI (0, 0) != 0;
            rack.drive.drive = juce::jlimit (0.0f, 1.0f, takeF (1, rack.drive.drive));
            rack.drive.filter = juce::jlimit (0.0f, 1.0f, takeF (2, rack.drive.filter));
            rack.drive.mix = juce::jlimit (0.0f, 1.0f, takeF (3, rack.drive.mix));
            rack.drive.mode = juce::jlimit (0, driveFilterCount - 1, takeI (4, rack.drive.mode));
            rack.drive.wave = juce::jlimit (0, driveWaveCount - 1, takeI (5, rack.drive.wave));
        }
        else if (key == "clr")
            rack.drive.color = ColorSettings::unpack (body);
        else if (key == "gl" && field.size() >= 4)
        {
            rack.glitch.kind = juce::jlimit (0, 4, takeI (0, rack.glitch.kind));
            rack.glitch.a = juce::jlimit (0.0f, 1.0f, takeF (1, rack.glitch.a));
            rack.glitch.b = juce::jlimit (0.0f, 1.0f, takeF (2, rack.glitch.b));
            rack.glitch.on = takeI (3, 0) != 0;

            if (field.size() >= 5)
                rack.glitch.c = juce::jlimit (0.0f, 1.0f, takeF (4, rack.glitch.c));

            if (field.size() >= 9)
            {
                rack.glitch.style = juce::jlimit (0, glitchCrushStyleCount - 1, takeI (5, rack.glitch.style));
                rack.glitch.filter = juce::jlimit (0, glitchCrushFilterCount - 1, takeI (6, rack.glitch.filter));
                rack.glitch.tone = juce::jlimit (0.0f, 1.0f, takeF (7, rack.glitch.tone));
                rack.glitch.mix = juce::jlimit (0.0f, 1.0f, takeF (8, rack.glitch.mix));
            }

            if (field.size() >= 10)
                rack.glitch.steps = field[9].trim().getLargeIntValue();
        }
        else if (key == "cmp" && field.size() >= 6)
        {
            rack.comp.on = takeI (0, 0) != 0;
            rack.comp.thresholdDb = juce::jlimit (-48.0f, 0.0f, takeF (1, rack.comp.thresholdDb));
            rack.comp.ratio = juce::jlimit (1.0f, 20.0f, takeF (2, rack.comp.ratio));
            rack.comp.attackMs = juce::jlimit (0.2f, 80.0f, takeF (3, rack.comp.attackMs));
            rack.comp.releaseMs = juce::jlimit (10.0f, 500.0f, takeF (4, rack.comp.releaseMs));
            rack.comp.makeupDb = juce::jlimit (0.0f, 24.0f, takeF (5, rack.comp.makeupDb));
        }
        else if (key == "des" && field.size() >= 4)
        {
            rack.comp.deEssOn = takeI (0, 0) != 0;
            rack.comp.deEssFreq = juce::jlimit (2000.0f, 16000.0f, takeF (1, rack.comp.deEssFreq));
            rack.comp.deEssThresholdDb = juce::jlimit (-60.0f, 0.0f, takeF (2, rack.comp.deEssThresholdDb));
            rack.comp.deEssRangeDb = juce::jlimit (0.0f, 24.0f, takeF (3, rack.comp.deEssRangeDb));
        }
        else if (key == "lim" && field.size() >= 4)
        {
            rack.limit.on = takeI (0, 0) != 0;
            rack.limit.thresholdDb = juce::jlimit (-24.0f, 0.0f, takeF (1, rack.limit.thresholdDb));
            rack.limit.releaseMs = juce::jlimit (10.0f, 500.0f, takeF (2, rack.limit.releaseMs));
            rack.limit.ceilingDb = juce::jlimit (-12.0f, 0.0f, takeF (3, rack.limit.ceilingDb));
            rack.limit.gainDb = juce::jlimit (0.0f, 24.0f, takeF (4, 0.0f));
        }
        else if (key == "har")
            rack.fx.harmony.unpack (body);
        else if (key == "arp" && field.size() >= 5)
        {
            rack.arp.on = takeI (0, 0) != 0;
            rack.arp.pattern = juce::jlimit (0, arpPatternCount - 1, takeI (1, rack.arp.pattern));
            rack.arp.rate = juce::jlimit (0, arpRateCount - 1, takeI (2, rack.arp.rate));
            rack.arp.octaves = juce::jlimit (1, 4, takeI (3, rack.arp.octaves));
            rack.arp.gate = juce::jlimit (0.15f, 1.0f, takeF (4, rack.arp.gate));
            rack.arp.sample = false;
            rack.arp.synth = false;
            rack.arp.sampler = false;
        }
    }

    rack.fx.on = rack.fx.layered();
    rack.eq.on = false;

    for (int index = 0; index < eqPointCount; ++index)
        rack.eq.on = rack.eq.on || rack.eq.point[index].on;
}

inline std::vector<ClipArpState> unpackClipArps (const juce::String& packed)
{
    std::vector<ClipArpState> found;

    if (packed.isEmpty())
        return found;

    const auto parts = juce::StringArray::fromTokens (packed, "|", "");

    for (const auto& part : parts)
    {
        if (! part.contains ("="))
            continue;

        ClipArpState entry;
        entry.id = part.upToFirstOccurrenceOf ("=", false, false).trim();

        if (entry.id.isEmpty() || entry.id.contains ("|"))
            continue;

        const auto field = juce::StringArray::fromTokens (part.fromFirstOccurrenceOf ("=", false, false), ",", "");

        if (field.size() < 5)
            continue;

        entry.settings.on = field[0].getIntValue() != 0;
        entry.settings.sample = entry.settings.on;
        entry.settings.synth = false;
        entry.settings.sampler = false;
        entry.settings.pattern = juce::jlimit (0, arpPatternCount - 1, field[1].getIntValue());
        entry.settings.rate = juce::jlimit (0, arpRateCount - 1, field[2].getIntValue());
        entry.settings.octaves = juce::jlimit (1, 4, field[3].getIntValue());
        entry.settings.gate = juce::jlimit (0.15f, 1.0f, field[4].getFloatValue());
        found.push_back (entry);
    }

    return found;
}
