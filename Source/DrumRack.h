#pragma once

#include <JuceHeader.h>
#include "MidiFx.h"
#include <array>
#include <atomic>
#include <memory>
#include <vector>

// Sixteen pads and a pattern of up to 32 bars. Length is how many bars play.
// Playback is mixed by the output, so a microphone take does not contain the kit.
class DrumRack : private juce::Timer
{
public:
    static constexpr int padCount = 16;
    static constexpr int barCount = 32;
    // Steps a bar may hold on a grid. No Grid uses finer steps, up to maxSteps.
    static constexpr int gridSteps = 32;
    static constexpr int maxSteps = 64;
    // The grid value that means No Grid, in the menus and the saved settings.
    static constexpr int noGrid = 128;
    static constexpr int defaultVelocity = 127;

    enum class ExportPart { pads, sequence };

    struct KitExport
    {
        int pads = 0;
        bool arrangement = false;
        juce::String error;
    };

    DrumRack();
    ~DrumRack() override;

    juce::Component* rackPanel();
    juce::Component* sequencePanel();
    juce::Component* editPanel();

    void setStorage (const juce::File& folder);
    void setFormatManager (juce::AudioFormatManager* formats);
    void load();

    void assignAudio (int pad, const juce::AudioBuffer<float>& audio, double sampleRate, const juce::String& name,
                      const juce::String& clipId = {});
    bool assignFile (int pad, const juce::File& file, juce::String& error);
    void clearPad (int pad);
    // Empties every pad in one undo step.
    void clearAllPads();
    void movePad (int from, int to);

    struct PadSnapshot
    {
        std::shared_ptr<juce::AudioBuffer<float>> audio;
        double sampleRate = 0.0;
        juce::String name;
        float volume = 1.0f;
        int pitch = 0;
        // Fine tuning on top of the semitones, in cents (-100 to 100).
        float fine = 0.0f;
        bool reverse = false;
        float regionStart = 0.0f;
        float length = 1.0f;
        float attack = 0.0f;
        float decay = 0.0f;
        float sustain = 1.0f;
        float release = 0.0f;
        float low = 0.0f;
        float high = 0.0f;
        float pan = 0.0f;
        bool mono = false;
        juce::String sourceId;
    };

    struct Pattern
    {
        bool steps[padCount][barCount][maxSteps] {};
        juce::uint16 stepLength[padCount][barCount][maxSteps] {};
        juce::uint8 stepVelocity[padCount][barCount][maxSteps] {};
    };

    // The pattern sits on the heap: undo keeps fifty of these, and copies pass through the stack.
    struct Snapshot
    {
        std::array<PadSnapshot, padCount> pads;
        std::shared_ptr<const Pattern> pattern;
        int grid = 16;
        bool sequenceLoop = true;
        int selected = 0;
    };

    Snapshot captureEdit() const;
    void restoreEdit (const Snapshot& snapshot);
    void beginEdit();
    void endEdit();
    std::function<void (const Snapshot&)> onEdited;

    void mix (juce::AudioBuffer<float>& buffer, int startSample, int numSamples, double sampleRate, double bpm,
              juce::AudioBuffer<float>* sequenceSink = nullptr,
              juce::AudioBuffer<float>* drumSink = nullptr);
    bool isSequencePlaying() const;
    void setSequencePlaying (bool on);
    // Back to the first step: at once when nothing else keeps time, else on the next step.
    void rewindSequence();
    bool isRecording() const;
    // Asked before a take starts, with the start to run once the count-in is over.
    std::function<void (std::function<void()> start)> onCountIn;
    void setRecording (bool on);
    std::atomic<int> padNotes[padCount] { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
    void trigger (int pad, float velocity = 1.0f);
    void release (int pad);

    KitExport exportKit (const juce::File& folder, double bpm, ExportPart part);
    bool renderSequence (juce::AudioBuffer<float>& dest, double bpm, int onlyPad = -1);
    int sequencePadState (int pad) const;
    juce::String sequencePadName (int pad) const;
    bool exportSequenceMidi (const juce::File& file, double bpm, int noteBase, juce::String& error) const;
    bool hasPadAudio() const;
    bool hasSequence() const;

    std::function<void (int pad, const juce::String& clipId)> onClipDrop;
    std::function<void (bool playing)> onSequence;
    std::function<void (int mode)> onSequenceBounce;
    std::function<void (const juce::String&)> onStatus;
    // The pen was turned on or off here, so the piano roll can follow.
    std::function<void (bool armed)> onPencil;
    std::function<void (int pad)> onPadSelected;
    std::function<void (int pad)> onPadEdit;
    // MIDI notes chosen for single pads. -1 leaves a pad on the MIDI tool's drum keys.
    // Read on the MIDI thread, set on the message thread.
    std::function<void (int pad)> onLearnPadNote;
    std::function<void()> onPadNotesChanged;
    int padNote (int pad) const { return juce::isPositiveAndBelow (pad, padCount) ? padNotes[pad].load() : -1; }
    void setPadNote (int pad, int note);
    // The pad a note plays: a pad given that note first, then base upward when the drum
    // keys are on. -1 when the note is not for the pads.
    int padForNote (int note, int base, bool keysOn) const;
    juce::String padNotesText() const;
    void setPadNotesText (const juce::String& text);
    std::function<void()> onRegion;
    std::function<void (int grid)> onGrid;
    // Undo or redo put back a different grid.
    std::function<void (int grid)> onGridRestored;
    // keepTiming moves the steps when the grid turns No Grid on or off, so they play at the same moments.
    void setMeter (int beats, int unit, int grid, bool keepTiming = false);
    int gridCode() const { return freeGrid ? noGrid : gridDivision; }
    void setBusGain (float gain);
    void setSequenceGain (float gain);
    float drumPeak() const { return drumBlock.load(); }
    float sequencePeak() const { return seqBlock.load(); }
    void setAuditionIcon (const juce::Image& image);
    void setPencilIcon (const juce::Image& penImage);
    void setPencilImage (const juce::Image& penImage);
    void setPencil (bool on);
    bool isPencil() const { return pencil.load(); }
    const juce::MouseCursor& toolCursor() const { return pencilCursor; }
    int getSelectedPad() const { return selected; }
    int pitchOf (int pad) const;
    float volumeOf (int pad) const;
    void setVolume (int pad, float volume);
    juce::String sourceOf (int pad) const;
    struct SampleEdit
    {
        float volume = 1.0f;
        float attack = 0.0f;
        float decay = 0.0f;
        float sustain = 1.0f;
        float release = 0.0f;
        int pitch = 0;
        // Fine tuning on top of the semitones, in cents (-100 to 100).
        float fine = 0.0f;
        float length = 1.0f;
        float low = 0.0f;
        float high = 0.0f;
        float pan = 0.0f;
        float width = 1.0f;
        bool reverse = false;
    };

    std::function<bool()> pitchEditsClip;
    std::function<int()> shownPitch;
    std::function<SampleEdit()> clipEdit;
    std::function<void()> onClipEditBegin;
    std::function<void (SampleEdit)> onClipEdit;
    std::function<void()> onClipEditCommit;
    // Edit's On/Off for a clip: off plays the clip without its edits, which are kept to come back.
    std::function<bool()> clipEditOn;
    std::function<void (bool)> onClipEditPower;
    bool resetEditsForClip (const juce::String& clipId, const juce::String& clipName);
    std::function<juce::String()> editTitle;
    std::function<void (const juce::String&)> onListClip;
    std::function<void()> onClipPitchBegin;
    std::function<void (int semis)> onClipPitch;
    std::function<void()> onClipPitchCommit;
    void setRegion (int pad, float start, float span);
    void setFades (int pad, float attackSeconds, float releaseSeconds);
    void refreshEdit();
    bool hasStepSelection() const;
    bool hasStepClipboard() const;
    bool copyStepSelection();
    bool cutStepSelection();
    bool pasteSteps();
    bool duplicateStepSelection();
    void setStepSelection (int row0, int row1, int col0, int col1);
    void clearStepSelection();
    // The Mono tick under the wave, while a pad's sample is shown there.
    bool padMono (int pad) const;
    void setPadMono (int pad, bool on);
    bool copyPadAudio (int pad, juce::AudioBuffer<float>& dest, double& rate, juce::String& name,
                       float& start, float& span, float& attack, float& release) const;
    // Where a pad's sound is, 0 to 1 of its whole sample, or -1 while it is silent.
    float padPosition (int pad) const;
    // Stops a pad's sound over 5 ms, so a long loop on a pad can be stopped.
    void stopPad (int pad);
    void stopAllPads();

private:
    struct Pad
    {
        std::shared_ptr<juce::AudioBuffer<float>> audio;
        double sampleRate = 0.0;
        juce::String name;
        float volume = 1.0f;
        int pitch = 0;
        // Fine tuning on top of the semitones, in cents (-100 to 100).
        float fine = 0.0f;
        bool reverse = false;
        // Where the hit starts in the sample, as a fraction. length is how much plays after that.
        float regionStart = 0.0f;
        float length = 1.0f;
        float attack = 0.0f;
        float decay = 0.0f;
        float sustain = 1.0f;
        float release = 0.0f;
        // 0 is off. Low opens a high-pass, high closes a low-pass.
        float low = 0.0f;
        float high = 0.0f;
        float pan = 0.0f;
        // Both sides play the sample's channels mixed together.
        bool mono = false;
        juce::String sourceId;
        // The sample brought to the device rate with a high-quality filter, so a
        // pad at its own pitch plays the exact sound instead of an interpolated one.
        std::shared_ptr<juce::AudioBuffer<float>> rateAudio;
        std::shared_ptr<juce::AudioBuffer<float>> rateSource;
        double rateAudioRate = 0.0;
    };

    struct Voice
    {
        std::shared_ptr<juce::AudioBuffer<float>> audio;
        double cursor = 0.0;
        double increment = 1.0;
        double stop = 0.0;
        float gain = 1.0f;
        float velocity = 1.0f;
        float env = 1.0f;
        float sustainLevel = 1.0f;
        float releaseFrom = 0.0f;
        double attackSamples = 0.0;
        double decaySamples = 0.0;
        double releaseSamples = 0.0;
        double attackPos = 0.0;
        double decayPos = 0.0;
        double releasePos = 0.0;
        double played = 0.0;
        double lengthSamples = 0.0;
        int stage = 2;
        bool reverse = false;
        bool releasing = false;
        bool on = false;
        bool sequenced = false;
        // Samples left before a stretched step lets go. 0 plays the hit through.
        double gateLeft = 0.0;
        // A short fade in when the hit starts in the middle of the wave, counted in samples.
        double fadeInSamples = 0.0;
        double age = 0.0;
        float pan = 0.0f;
        bool mono = false;
        float lowHz = 0.0f;
        float highHz = 0.0f;
        double filterRate = 48000.0;
        float hp[2][2] {};
        float lp[2][2] {};
    };

    class PadButton;
    class RackPanel;
    class SeqPanel;
    class EditPanel;

    void timerCallback() override;
    void select (int pad);
    void setPitch (int pad, int semitones);
    void setFine (int pad, float cents);
    void setReverse (int pad, bool on);
    void setLength (int pad, float amount);
    void setAttack (int pad, float seconds);
    void setDecay (int pad, float seconds);
    void setSustain (int pad, float level);
    void setRelease (int pad, float seconds);
    void setLow (int pad, float amount);
    void setHigh (int pad, float amount);
    void setPan (int pad, float pan);
    static float filterSample (Voice& voice, int channel, float sample);
    static void shapeEnvelope (Voice& voice, const Pad& pad, double rate);
    static void prepareEnvelope (Voice& voice, const Pad& pad, double rate, double lengthSamples);
    static void advanceEnvelope (Voice& voice);
    void toggleStep (int pad, int bar, int step);
    bool stepIsOn (int pad, int bar, int step) const;
    void setStep (int pad, int bar, int step, bool on);
    // A step covering an absolute column: the one starting there, or a stretched one reaching it.
    bool stepSpanAt (int pad, int col, int& startCol, int& length) const;
    // Rebuilds the row from the steps held when the drag began. Steps the
    // stretched one passes over are removed, and come back if it shrinks again.
    bool resizeStepOver (const bool baseSteps[barCount][maxSteps], const juce::uint16 baseLength[barCount][maxSteps],
                         const juce::uint8 baseVelocity[barCount][maxSteps],
                         int pad, int fromCol, int newStart, int newLength, int& appliedStart, int& appliedLength);
    struct StepRef
    {
        int pad = 0;
        int col = 0;
    };
    void setStepVelocities (const std::vector<StepRef>& targets, int velocity);
    // Rebuilds the pattern from the one held when the move began, with "items" shifted.
    // The caller keeps the shift inside the pattern.
    void moveStepsOver (const Pattern& base, const std::vector<StepRef>& items, int rowShift, int colShift);
    // Columns a step covers. A one-shot (length 0) covers one cell of the drawn grid.
    int coverOf (int length) const { return length > 0 ? length : cellSteps; }
    void rescalePattern (int fromBarSteps, int toBarSteps);
    static int freeDivision (int beats, int unit);
    void setAudition (bool on);
    void applyPencilCursor();
    void previewPad (int pad);
    void clearBar (int bar);
    void clearVisible();
    void setSequenceLoop (bool on);
    void edit (const std::function<void()>& change);
    bool sameEdit (const Snapshot& before, const Snapshot& after) const;
    int editDepth = 0;
    bool restoringEdit = false;
    // A save asked for during a held edit (a drag): written once when it ends.
    bool saveWanted = false;
    Snapshot editHeld;
    void setViewBar (int bar);
    void setViewBars (int bars);
    void setLengthBars (int bars);
    void saveJson();
    void savePadAudio (int pad);
    void startVoice (Voice& voice, const Pad& pad, double deviceRate, float velocity = 1.0f, int padIndex = 0);
    void addVoice (Voice& voice, float* const* dest, int destChannels, int index, float* peak = nullptr);
    juce::AudioBuffer<float> renderPad (const Pad& pad) const;
    bool anyStep() const;
    int firstFilledBar() const;
    int lastFilledBar() const;

    std::array<Pad, padCount> pads;
    bool steps[padCount][barCount][maxSteps] {};
    // Columns a stretched step lasts. 0 is a one-shot that plays the whole hit.
    juce::uint16 stepLength[padCount][barCount][maxSteps] {};
    // 1 to 127. Only read while the step is on.
    juce::uint8 stepVelocity[padCount][barCount][maxSteps] {};
    int stepsPerBar = 16;
    // Set when the sequence starts: its first step joins the shared beat clock.
    bool sequenceJoin = false;
    bool countedIn = false;
    int stepsPerBeat = 4;
    int gridDivision = 16;
    bool freeGrid = false;
    // Steps in one drawn cell. Above 1 only for No Grid, which draws a 1/16 grid over finer steps.
    int cellSteps = 1;
    bool velocityLane = false;
    int meterBeats = 4;
    int meterUnit = 4;
    Voice voices[padCount];
    // A hit cut off by the next hit on the same pad fades out here instead of stopping dead.
    Voice tails[padCount];
    void refreshRateAudio();
    mutable juce::SpinLock lock;
    std::atomic<double> liveRate { 48000.0 };
    std::atomic<float> drumBus { 1.0f };
    std::atomic<float> seqBus { 1.0f };
    std::atomic<float> drumBlock { 0.0f };
    std::atomic<float> seqBlock { 0.0f };
    bool sequenceOn = false;
    bool sequenceFinishing = false;
    bool sequenceLoop = true;
    bool audition = true;
    std::atomic<bool> pencil { true };
    juce::Image pencilImage;
    juce::MouseCursor pencilCursor { juce::MouseCursor::CrosshairCursor };
    std::atomic<bool> recording { false };
    std::atomic<bool> recordDirty { false };
    // Recorded hits are saved two seconds after the first unsaved one, or when recording
    // stops, instead of on every timer tick: each save writes rack.json to disk.
    bool recordSavePending = false;
    double recordSaveSince = 0.0;
    bool recordEdit = false;
    int playBar = 0;
    int playStep = 0;
    double samplesLeft = 0.0;
    double lastStepSamples = 0.0;
    // A live hit written onto the next step already sounded, so that step skips it once.
    int skipOnce[padCount] { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
    int viewBar = 0;
    int viewBars = 1;
    int lengthBars = 1;
    int songBars() const { return juce::jlimit (1, barCount, lengthBars); }
    int selected = 0;
    struct StepHit
    {
        int pad = 0;
        int rel = 0;
        int length = 0;
        int velocity = defaultVelocity;
    };
    bool stepBoxOn = false;
    int stepRow0 = 0;
    int stepRow1 = 0;
    int stepCol0 = 0;
    int stepCol1 = 0;
    std::vector<StepHit> stepClipboard;
    std::vector<StepHit> litStepHits() const;
    int flash[padCount] {};
    std::atomic<juce::uint16> hits { 0 };
    std::atomic<int> heardBar { 0 };
    std::atomic<int> heardStep { -1 };
    bool wasPlaying = false;
    juce::File storage;
    juce::AudioFormatManager* formats = nullptr;
    std::unique_ptr<RackPanel> rack;
    std::unique_ptr<SeqPanel> sequence;
    std::unique_ptr<EditPanel> editor;
};

// A clip's Edit settings as text, kept while Edit is off.
inline juce::String sampleEditText (const DrumRack::SampleEdit& edit)
{
    juce::StringArray parts;

    for (const float value : { edit.volume, edit.attack, edit.decay, edit.sustain, edit.release, (float) edit.pitch,
                               edit.length, edit.low, edit.high, edit.pan, edit.width, edit.reverse ? 1.0f : 0.0f, edit.fine })
        parts.add (juce::String (value, 6));

    return parts.joinIntoString (",");
}

inline DrumRack::SampleEdit sampleEditFromText (const juce::String& text)
{
    DrumRack::SampleEdit edit;
    juce::StringArray parts;
    parts.addTokens (text, ",", {});

    if (parts.size() < 12)
        return edit;

    const auto at = [&parts] (int index) { return parts[index].getFloatValue(); };
    edit.volume = at (0);
    edit.attack = at (1);
    edit.decay = at (2);
    edit.sustain = at (3);
    edit.release = at (4);
    edit.pitch = juce::roundToInt (at (5));
    edit.length = at (6);
    edit.low = at (7);
    edit.high = at (8);
    edit.pan = at (9);
    edit.width = at (10);
    edit.reverse = at (11) > 0.5f;
    edit.fine = parts.size() > 12 ? juce::jlimit (-100.0f, 100.0f, at (12)) : 0.0f;
    return edit;
}
