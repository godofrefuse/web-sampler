#pragma once

#include "Clip.h"
#include "MasterChain.h"

enum class ExportFormat
{
    wav,
    aiff,
    flac,
    ogg,
    mp3,
    opus
};

// 0 none, 1 rectangular, 2 triangular, 3 noise shaped.
enum class ExportDither
{
    none = 0,
    rectangular = 1,
    triangular = 2,
    shaped = 3
};

struct ExportRequest
{
    std::shared_ptr<juce::AudioBuffer<float>> audio;
    std::shared_ptr<juce::MemoryBlock> originalMp3;
    double sampleRate = 0.0;
    juce::String name;
    juce::String description;
    juce::String pageUrl;
    ExportFormat format = ExportFormat::wav;
    int bitsPerSample = 24;
    double outputSampleRate = 0.0;
    bool normalize = false;
    bool mono = false;
    // The Master device, last, when it is on: a saved clip goes out as it is heard.
    MasterSettings master;
    bool spread = false;
    ExportDither dither = ExportDither::none;
    float rolloffLow = 0.0f;
    float rolloffHigh = 0.0f;
    int rolloffCurve = 1;
    bool eqBands = false;
    bool eqPointOn[8] {};
    int eqPointType[8] {};
    float eqPointHz[8] {};
    float eqPointDb[8] {};
    float eqPointQ[8] {};
    int eqPointSlope[8] {};
    bool drive = false;
    float driveAmount = 0.35f;
    float driveFilter = 0.75f;
    float driveMix = 0.8f;
    int driveMode = 0;
    int driveWave = 0;
    // Color's Amp, Tape, and Exciter, after Drive.
    ColorSettings color;
    bool limit = false;
    float limitThreshold = -3.0f;
    float limitRelease = 80.0f;
    float limitCeiling = -0.3f;
    float limitGain = 0.0f;
    bool fx = false;
    int fxKind = 0;
    int fxType = 0;
    float fxMix = 0.28f;
    float fxA = 0.55f;
    float fxB = 0.35f;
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
    juce::String fxExtra;
    bool glitch = false;
    bool arp = false;
    int arpPattern = 0;
    int arpRate = 2;
    int arpOctaves = 2;
    float arpGate = 0.7f;
    int glitchKind = 0;
    float glitchA = 0.2f;
    float glitchB = 0.7f;
    float glitchC = 0.3f;
    // Crush only: how the bits are cut, the filter and where it sits, its cutoff, and the blend.
    int glitchStyle = 0;
    int glitchFilter = 0;
    float glitchTone = 0.7f;
    float glitchMix = 1.0f;
    juce::int64 glitchSteps = 0;
    double bpm = 120.0;
    bool comp = false;
    float compThreshold = -18.0f;
    float compRatio = 4.0f;
    float compAttack = 12.0f;
    float compRelease = 140.0f;
    float compMakeup = 0.0f;
    bool deEss = false;
    float deEssFreq = 6000.0f;
    float deEssThreshold = -30.0f;
    float deEssRange = 6.0f;
    // Room after the end for reverb, delay, and comp release to ring out. Trailing silence is trimmed.
    double tailSeconds = 0.0;
    juce::File directory;
};

struct ExportResult
{
    bool ok = false;
    juce::File file;
    juce::String error;
    juce::String note;
};

juce::String makeClipFileStem (juce::String name);
juce::String shortSampleRate (double rate);
juce::String savedClipStem (const juce::String& name, double rate);
bool writeWavFile (const juce::File& file,
                   const juce::AudioBuffer<float>& audio,
                   double sampleRate,
                   int bitsPerSample,
                   const juce::StringPairArray& metadata,
                   juce::String& error);
// The clip with every setting in the request applied, at the clip's own rate, before dither and encoding.
juce::AudioBuffer<float> renderClipAudio (const ExportRequest& request);
ExportResult exportClip (const ExportRequest& request);
