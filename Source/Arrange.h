#pragma once

#include <JuceHeader.h>
#include <atomic>
#include "Eq.h"
#include "Drive.h"
#include "Limit.h"
#include "Fx.h"
#include "Glitch.h"
#include "Arp.h"

// Eight arrange tracks. Regions stay on the clip. Playback does not rewrite it.
// Track tools run on the sum of that track. The clip stays dry.

inline constexpr int arrangeTracks = 8;
inline constexpr int arrangePerTrack = 16;
inline constexpr int arrangeVoiceCap = arrangeTracks * arrangePerTrack;
inline constexpr int arrangeBars = 32;
inline constexpr int arrangeGutter = 372;
inline constexpr int arrangeToolCount = 7;

struct TrackInsert
{
    TrackInsert()
    {
        defaultEqPoints (eq.point);
    }

    EqSettings eq;
    FxSettings fx;
    GlitchSettings glitch;
    CompSettings comp;
    LimitSettings limit;
    DriveSettings drive;
    ArpSettings arp;

    bool toolOn (int tool) const
    {
        switch (tool)
        {
            case 0: return eq.on;
            case 1: return fx.reverb.on || fx.delay.on || fx.chorus.on;
            case 2: return glitch.on;
            case 3: return comp.on;
            case 4: return limit.on;
            case 5: return drive.on;
            case 6: return arp.on;
            default: return false;
        }
    }
};

struct ArrangeRegion
{
    juce::String id;
    juce::String clipId;
    juce::String name;
    int track = 0;
    double startBeat = 0.0;
};

struct ArrangeSlot
{
    std::shared_ptr<juce::AudioBuffer<float>> audio;
    double rate = 48000.0;
    double startBeat = 0.0;
    double durationSeconds = 0.0;
    int cropStart = 0;
    int cropEnd = 0;
    int track = 0;
    bool used = false;
};

class ArrangeEngine
{
public:
    ArrangeEngine()
    {
        for (int track = 0; track < arrangeTracks; ++track)
        {
            gain[(size_t) track].store (1.0f);
            audible[(size_t) track].store (true);
        }

        prepare (48000.0, 8192);
    }

    void prepare (double sampleRate, int samples)
    {
        const double rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        const int block = juce::jmax (1, samples);

        if (bus.getNumChannels() < 2 || bus.getNumSamples() < block)
            bus.setSize (2, block, false, false, true);

        for (int track = 0; track < arrangeTracks; ++track)
        {
            driveEng[(size_t) track].prepare (rate);
            compEng[(size_t) track].prepare (rate);
            fxEng[(size_t) track].prepare (rate);
            limitEng[(size_t) track].prepare (rate);
            glitchEng[(size_t) track].prepare (rate);
            arpEng[(size_t) track].prepare (rate);
        }
    }

    void setInserts (const TrackInsert* values)
    {
        if (values == nullptr)
            return;

        juce::SpinLock::ScopedLockType guard (lock);

        for (int track = 0; track < arrangeTracks; ++track)
            insert[(size_t) track] = values[track];
    }

    void setPlaying (bool on) { playing.store (on); }
    void stop()
    {
        playing.store (false);
        beat.store (0.0);
    }

    bool isPlaying() const { return playing.load(); }
    void setLoop (bool on) { loop.store (on); }
    void setLoopRange (double from, double to)
    {
        loopFrom.store (juce::jmax (0.0, from));
        loopTo.store (juce::jmax (0.0, to));
    }
    void locate (double next) { beat.store (juce::jmax (0.0, next)); }
    void setAudible (const bool* values)
    {
        if (values == nullptr)
            return;

        for (int track = 0; track < arrangeTracks; ++track)
            audible[(size_t) track].store (values[track]);
    }
    void setMono (const bool* values)
    {
        if (values == nullptr)
            return;

        for (int track = 0; track < arrangeTracks; ++track)
            monoTrack[(size_t) track].store (values[track]);
    }
    void setBpm (double next) { bpm.store (juce::jlimit (20.0, 300.0, next)); }
    void setBarBeats (double beats) { barBeats.store (juce::jmax (0.25, beats)); }
    double playhead() const { return beat.load(); }

    float peak (int track) const
    {
        if (track < 0 || track >= arrangeTracks)
            return 0.0f;

        return blockPeak[(size_t) track].load();
    }

    void setGains (const float* values)
    {
        if (values == nullptr)
            return;

        for (int track = 0; track < arrangeTracks; ++track)
            gain[(size_t) track].store (juce::jlimit (0.0f, 2.0f, values[track])); // up to +6 dB from the mixer
    }

    void setVoices (const ArrangeSlot* incoming, int count)
    {
        juce::SpinLock::ScopedLockType guard (lock);
        used = juce::jlimit (0, arrangeVoiceCap, count);

        for (int index = 0; index < arrangeVoiceCap; ++index)
        {
            if (incoming != nullptr && index < used)
                slot[(size_t) index] = incoming[index];
            else
                slot[(size_t) index] = {};
        }
    }

    void process (juce::AudioBuffer<float>& buffer, int start, int num, double deviceRate)
    {
        for (int track = 0; track < arrangeTracks; ++track)
            blockPeak[(size_t) track].store (0.0f);

        if (! playing.load() || num <= 0 || deviceRate < 1000.0 || buffer.getNumChannels() <= 0)
            return;

        ArrangeSlot local[arrangeVoiceCap];
        TrackInsert localInsert[arrangeTracks];
        int count = 0;

        {
            juce::SpinLock::ScopedLockType guard (lock);
            count = used;

            for (int index = 0; index < count; ++index)
                local[(size_t) index] = slot[(size_t) index];

            for (int track = 0; track < arrangeTracks; ++track)
                localInsert[(size_t) track] = insert[(size_t) track];
        }

        const double tempo = juce::jlimit (20.0, 300.0, bpm.load());
        const double secondsPerBeat = 60.0 / tempo;
        const double origin = beat.load();
        const int channels = juce::jmin (2, buffer.getNumChannels());
        float gainNow[arrangeTracks];
        float hold[arrangeTracks] {};
        const int blockCap = juce::jmax (1, bus.getNumSamples());

        for (int track = 0; track < arrangeTracks; ++track)
            gainNow[track] = gain[(size_t) track].load();

        double endBeat = juce::jmax (1.0, barBeats.load()) * 4.0;

        for (int voice = 0; voice < count; ++voice)
        {
            const auto& item = local[(size_t) voice];

            if (! item.used)
                continue;

            endBeat = juce::jmax (endBeat, item.startBeat + item.durationSeconds / secondsPerBeat);
        }

        if (bus.getNumChannels() >= 2)
        {
            for (int offset = 0; offset < num;)
            {
                const int countNow = juce::jmin (blockCap, num - offset);

                for (int track = 0; track < arrangeTracks; ++track)
                {
                    const float amount = gainNow[track];

                    if (amount <= 0.0005f || ! audible[(size_t) track].load())
                        continue;

                    bus.clear (0, countNow);
                    const bool mono = monoTrack[(size_t) track].load();
                    float* outL = bus.getWritePointer (0);
                    float* outR = bus.getWritePointer (1);

                    for (int voice = 0; voice < count; ++voice)
                    {
                        const auto& item = local[(size_t) voice];

                        if (! item.used || item.track != track || item.audio == nullptr
                            || item.rate < 1000.0 || item.audio->getNumChannels() <= 0)
                            continue;

                        const int audioChannels = item.audio->getNumChannels();
                        const float* left = item.audio->getReadPointer (0);
                        const float* right = audioChannels > 1 ? item.audio->getReadPointer (1) : left;
                        const int samples = item.audio->getNumSamples();
                        const int last = item.cropEnd > item.cropStart ? item.cropEnd : samples;

                        for (int index = 0; index < countNow; ++index)
                        {
                            const double now = origin + (double) (offset + index) * tempo / (60.0 * deviceRate);
                            const double into = (now - item.startBeat) * secondsPerBeat;

                            if (into < 0.0)
                                continue;

                            const int readAt = item.cropStart + (int) (into * item.rate);

                            if (readAt < item.cropStart || readAt >= last || readAt >= samples)
                                continue;

                            float sampleL = left[readAt];
                            float sampleR = right[readAt];

                            if (mono)
                                sampleL = sampleR = 0.5f * (sampleL + sampleR);

                            outL[index] += sampleL;
                            outR[index] += sampleR;
                        }
                    }

                    const auto& settings = localInsert[(size_t) track];
                    arpEng[(size_t) track].process (bus, 0, countNow, settings.arp, tempo);
                    eqEng[(size_t) track].process (bus, 0, countNow, settings.eq, deviceRate);
                    driveEng[(size_t) track].process (bus, 0, countNow, settings.drive);
                    compEng[(size_t) track].process (bus, 0, countNow, settings.comp);
                    fxEng[(size_t) track].process (bus, 0, countNow, settings.fx, tempo);
                    glitchEng[(size_t) track].process (bus, 0, countNow, settings.glitch, tempo);
                    limitEng[(size_t) track].process (bus, 0, countNow, settings.limit);

                    if (mono)
                    {
                        for (int index = 0; index < countNow; ++index)
                        {
                            const float mid = 0.5f * (outL[index] + outR[index]);
                            outL[index] = mid;
                            outR[index] = mid;
                        }
                    }

                    if (amount < 0.9995f)
                        bus.applyGain (0, countNow, amount);

                    buffer.addFrom (0, start + offset, bus, 0, 0, countNow);

                    if (channels > 1)
                        buffer.addFrom (1, start + offset, bus, 1, 0, countNow);

                    hold[track] = juce::jmax (hold[track], bus.getMagnitude (0, 0, countNow),
                                              bus.getMagnitude (1, 0, countNow));
                }

                offset += countNow;
            }
        }

        double next = origin + (double) num * tempo / (60.0 * deviceRate);
        const double from = loopFrom.load();
        const double to = loopTo.load();

        if (loop.load() && to > from + 0.25)
        {
            const double span = to - from;

            while (next >= to)
                next -= span;

            if (next < from)
                next = from;
        }
        else if (loop.load())
        {
            while (next >= endBeat)
                next -= endBeat;
        }
        else if (next >= endBeat)
        {
            next = 0.0;
            playing.store (false);
        }

        beat.store (next);

        for (int track = 0; track < arrangeTracks; ++track)
            blockPeak[(size_t) track].store (hold[track]);
    }

private:
    ArrangeSlot slot[arrangeVoiceCap];
    int used = 0;
    juce::SpinLock lock;
    std::atomic<bool> playing { false };
    std::atomic<bool> loop { true };
    std::atomic<double> beat { 0.0 };
    std::atomic<double> bpm { 120.0 };
    std::atomic<double> barBeats { 4.0 };
    std::atomic<double> loopFrom { 0.0 };
    std::atomic<double> loopTo { 0.0 };
    std::atomic<float> gain[arrangeTracks];
    std::atomic<bool> audible[arrangeTracks];
    std::atomic<bool> monoTrack[arrangeTracks];
    std::atomic<float> blockPeak[arrangeTracks];
    TrackInsert insert[arrangeTracks];
    juce::AudioBuffer<float> bus;
    EqEngine eqEng[arrangeTracks];
    DriveEngine driveEng[arrangeTracks];
    CompEngine compEng[arrangeTracks];
    FxEngine fxEng[arrangeTracks];
    GlitchEngine glitchEng[arrangeTracks];
    ArpEngine arpEng[arrangeTracks];
    LimitEngine limitEng[arrangeTracks];
};
