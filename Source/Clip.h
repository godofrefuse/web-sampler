#pragma once

#include <JuceHeader.h>
#include "Color.h"
#include <memory>
#include <vector>

// One line of text stored inside a sound file (artist, album, comment, and so on).
struct FileTag
{
    juce::String label;
    juce::String value;
};

struct Clip
{
    juce::String id;
    juce::String name;
    bool nameEdited = false;
    bool normalize = false;
    bool mono = false;
    bool spread = false;
    int dither = 0;
    float eqLowHz = 0.0f;
    float eqHighHz = 0.0f;
    int eqCurve = 1;
    bool eqOn = true;
    int eqPointShown = 0;
    bool eqPointOn[8] {};
    int eqPointType[8] { 2, 0, 0, 0, 0, 0, 5, 3 };
    float eqPointHz[8] { 60.0f, 150.0f, 400.0f, 1000.0f, 2500.0f, 5000.0f, 8000.0f, 12000.0f };
    float eqPointDb[8] {};
    float eqPointQ[8] { 0.7f, 0.7f, 0.7f, 0.7f, 0.7f, 0.7f, 0.7f, 0.7f };
    int eqPointSlope[8] { 12, 12, 12, 12, 12, 12, 12, 12 };
    bool limitOn = false;
    float limitThreshold = -3.0f;
    float limitRelease = 80.0f;
    float limitCeiling = -0.3f;
    float limitGain = 0.0f;
    bool driveOn = false;
    float driveAmount = 0.35f;
    float driveFilter = 0.75f;
    float driveMix = 0.8f;
    int driveMode = 0;
    int driveWave = 0;
    // Color's Amp, Tape, and Exciter, after Drive.
    ColorSettings color;
    int fxKind = 0;
    int fxType = 0;
    float fxMix = 0.28f;
    float fxA = 0.55f;
    float fxB = 0.35f;
    bool fxOn = false;
    int fxShown = 1;
    bool fxReverbOn = false;
    float fxReverbMix = 0.28f;
    float fxReverbA = 0.55f;
    float fxReverbB = 0.35f;
    bool fxDelayOn = false;
    float fxDelayMix = 0.28f;
    float fxDelayA = 0.55f;
    float fxDelayB = 0.35f;
    bool fxChorusOn = false;
    float fxChorusMix = 0.28f;
    float fxChorusA = 0.55f;
    float fxChorusB = 0.35f;
    // Delay and chorus types and the Harmonizer, packed (see packFxExtra).
    juce::String fxExtra;
    int glitchKind = 0;
    float glitchA = 0.2f;
    float glitchB = 0.7f;
    // The Gate's attack (glitchA is its threshold, glitchB its release).
    float glitchC = 0.3f;
    // Crush only: how the bits are cut, the filter and where it sits, its cutoff, and the blend.
    int glitchStyle = 0;
    int glitchFilter = 0;
    float glitchTone = 0.7f;
    float glitchMix = 1.0f;
    // Stutter's pattern: 16 steps, four bits each. 0 is the plain stutter.
    juce::int64 glitchSteps = 0;
    bool glitchOn = false;
    bool compOn = false;
    float compThreshold = -18.0f;
    float compRatio = 4.0f;
    float compAttack = 12.0f;
    float compRelease = 140.0f;
    float compMakeup = 0.0f;
    bool deEssOn = false;
    float deEssFreq = 6000.0f;
    float deEssThreshold = -30.0f;
    float deEssRange = 6.0f;
    juce::String description;
    juce::String pageUrl;
    juce::String pageTitle;
    std::vector<FileTag> fileTags;
    juce::String kind;
    bool kindEdited = false;
    juce::String status;
    double sampleRate = 0.0;
    int bitDepth = 0;
    bool bitFloat = false;
    juce::String lengthText;
    juce::String rateText;
    juce::String bitText;
    // What was grabbed: the codec, bitrate, and rate of the stream, such as
    // "MP3 64k 24kHz LQ preview". Shown in the Quality column.
    juce::String quality;
    int channels = 0;
    double seconds = 0.0;
    double bpm = 0.0;
    bool bpmEdited = false;
    juce::String key;
    bool keyEdited = false;
    bool analysisDetailed = false;
    juce::uint32 analysisToken = 0;
    bool loop = false;
    int cropStart = 0;
    int cropEnd = -1;
    int fadeIn = 0;
    int fadeOut = 0;
    int pitch = 0;
    // Edit's Fine: cents on top of the semitones, -100 to 100.
    float fine = 0.0f;
    float editVolume = 1.0f;
    // Edit's envelope, in seconds (Sustain a level): it shapes the clip on top of its fades,
    // which are the wave's own and set apart from it.
    float editAttack = 0.0f;
    float editDecay = 0.0f;
    float editSustain = 1.0f;
    float editRelease = 0.0f;
    float editLength = 1.0f;
    float editLow = 0.0f;
    float editHigh = 0.0f;
    float editPan = 0.0f;
    // Stereo width: 0 mono, 1 as recorded, 2 twice as wide. Past 1 a mono sound opens up too.
    float editWidth = 1.0f;
    bool editReverse = false;
    // Edit turned off: the clip plays as it was, and its edits wait here to come back with On.
    bool editOff = false;
    juce::String editStash;
    std::vector<float> overviewPeaks;
    juce::File savedFile;
    juce::File sessionAudio;
    bool sessionDirty = true;
    std::shared_ptr<juce::AudioBuffer<float>> audio;
    std::shared_ptr<juce::MemoryBlock> originalMp3;
    std::vector<float> livePeaks;
};

// Edit's envelope at `pos` of a `length`-long clip, all in samples: 0 to 1 over the attack,
// 1 to the sustain level over the decay, and down to 0 over the release at the end.
inline float clipEnvelopeGain (juce::int64 pos, juce::int64 length, int attack, int decay, float sustain, int release)
{
    float level = sustain;

    if (attack > 0 && pos < attack)
        level = (float) (pos + 1) / (float) attack;
    else if (decay > 0 && pos < (juce::int64) attack + decay)
        level = 1.0f - (1.0f - sustain) * (float) (pos - attack) / (float) decay;

    if (release > 0)
    {
        const juce::int64 remain = length - pos;

        if (remain < release)
            level *= juce::jmax (0.0f, (float) remain / (float) release);
    }

    return level;
}

// How much faster the clip plays for its Transpose and Fine: 1 is as recorded.
inline double clipPitchRatio (const Clip& clip)
{
    return std::pow (2.0, ((double) clip.pitch + (double) clip.fine / 100.0) / 12.0);
}

inline bool clipRetuned (const Clip& clip)
{
    return clip.pitch != 0 || std::abs (clip.fine) >= 0.5f;
}

// Crush moved from Glitch to Color. A clip saved with Glitch set to Crush keeps it, in Color.
inline void moveGlitchCrushToColor (Clip& clip)
{
    if (clip.glitchKind != 3)
        return;

    clip.color.crushOn = clip.glitchOn;
    clip.color.crushBits = clip.glitchA;
    clip.color.crushRate = clip.glitchB;
    clip.color.crushStyle = clip.glitchStyle;
    clip.color.crushFilter = clip.glitchFilter;
    clip.color.crushTone = clip.glitchTone;
    clip.color.crushMix = clip.glitchMix;
    clip.glitchKind = 1;
    clip.glitchOn = false;
    clip.glitchA = 0.2f;
    clip.glitchB = 0.7f;
}

