#pragma once

#include <JuceHeader.h>
#include <cstdint>
#include <memory>

#include "plaits/dsp/voice.h"
#include "stmlib/utils/buffer_allocator.h"

// One Mutable Instruments Plaits voice, rendered in the module's 12-sample
// blocks at 48 kHz and read back at the device rate. MIT, Emilie Gillet.
class PlaitsTone
{
public:
    static constexpr int engineCount = 24;

    static const char* engineName (int index)
    {
        static const char* names[engineCount] = {
            "VA Filter", "Phase", "FM 1", "FM 2", "FM 3", "Terrain",
            "Strings", "Chiptune", "Analog", "Shaper", "FM", "Grain",
            "Additive", "Wavetable", "Chord", "Speech", "Swarm", "Noise",
            "Particle", "String", "Modal", "Kick", "Snare", "Hat"
        };

        if (index < 0 || index >= engineCount)
            return names[8];

        return names[index];
    }

    void setRate (double nextRate)
    {
        if (nextRate < 1000.0)
            nextRate = 48000.0;

        if (nextRate != hostRate)
        {
            hostRate = nextRate;
            hostRead = hostCount;
        }
    }

    float sample (int midiNote, int engine, float harmonics, float timbre, float morph, bool held)
    {
        note = midiNote;
        engineIndex = engine;
        harm = harmonics;
        tone = timbre;
        shape = morph;
        gate = held;

        if (hostRead >= hostCount)
            refill();

        if (hostCount <= 0 || hostRead >= hostCount)
            return 0.0f;

        return hostBlock[hostRead++];
    }

private:
    static constexpr int internalBlock = 12;

    void ensure()
    {
        if (ready)
            return;

        ram = std::make_unique<std::uint8_t[]> (65536);
        stmlib::BufferAllocator allocator;
        allocator.Init (ram.get(), 65536);
        voice.Init (&allocator);
        ready = true;
    }

    void refill()
    {
        ensure();
        plaits::Patch patch;
        const int engine = engineIndex < 0 ? 8 : engineIndex;
        const float span = (float) (engineCount - 1);
        patch.engine = (float) engine / span;
        patch.note = (float) note - 12.0f;
        patch.harmonics = harm;
        patch.timbre = tone;
        patch.morph = shape;
        patch.frequency_modulation_amount = 0.0f;
        patch.timbre_modulation_amount = 0.0f;
        patch.morph_modulation_amount = 0.0f;
        patch.decay = 0.55f;
        patch.lpg_colour = 0.5f;

        plaits::Modulations modulations {};
        modulations.trigger = gate ? 1.0f : 0.0f;
        modulations.level = 1.0f;
        modulations.trigger_patched = true;
        modulations.level_patched = true;

        plaits::Voice::Frame frames[internalBlock];
        voice.Render (patch, modulations, frames, (size_t) internalBlock);

        const int produced = juce::jlimit (1, 64, (int) std::lround (internalBlock * hostRate / 48000.0));
        hostCount = produced;
        hostRead = 0;

        for (int index = 0; index < produced; ++index)
        {
            const double pos = ((double) index + 0.5) * (double) internalBlock / (double) produced - 0.5;
            const int left = juce::jlimit (0, internalBlock - 1, (int) std::floor (pos));
            const int right = juce::jlimit (0, internalBlock - 1, left + 1);
            const float frac = (float) juce::jlimit (0.0, 1.0, pos - (double) left);
            const float main = ((float) frames[left].out + ((float) frames[right].out - (float) frames[left].out) * frac) / 32768.0f;
            const float aux = ((float) frames[left].aux + ((float) frames[right].aux - (float) frames[left].aux) * frac) / 32768.0f;
            hostBlock[index] = main * 0.75f + aux * 0.25f;
        }
    }

    plaits::Voice voice;
    std::unique_ptr<std::uint8_t[]> ram;
    bool ready = false;
    double hostRate = 48000.0;
    int note = 60;
    int engineIndex = 8;
    float harm = 0.5f;
    float tone = 0.5f;
    float shape = 0.5f;
    bool gate = false;
    float hostBlock[64] {};
    int hostCount = 0;
    int hostRead = 0;
};
