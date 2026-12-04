#pragma once

#include <JuceHeader.h>
#include "MidiFx.h"
#include "Mega.h"
#include "Sh101.h"
#include <atomic>
#include <memory>
#include <vector>

class PlaitsTone;
class SamplePiano;

// Plaits engines, a filter, and a loaded sample. The roll draws notes for that sound.
class KeyboardSynth : private juce::Timer
{
public:
    enum class Tone { piano = 0, synth = 1, bass = 2, bell = 3, organ = 4, sample = 5 };

    // 0 is off. 1 sine, 2 triangle, 3 saw, 4 square, 5 noise.
    // semi is the oscillator tune in semitones, from -36 to +36.
    struct Oscillator
    {
        int shape = 3;
        int semi = 0;
        float level = 0.7f;
        float detune = 0.0f;
    };

    // The defaults are the Init preset.
    struct Patch
    {
        Oscillator a { 3, 0, 1.0f, 0.0f };
        Oscillator b { 3, 0, 0.5f, 7.0f };
        float cutoff = 6500.0f;
        float resonance = 0.1f;
        // How far the envelope opens the cutoff, 0 to 1. 1 is four octaves at the envelope peak.
        float filterEnv = 0.2f;
        int filter = 0; // 0 low, 1 high, 2 band, 3 notch
        int unison = 1; // 1, 2, 4, or 8 copies
        int polyphony = 16; // notes at once, from 1 to 16
        float noise = 0.0f; // extra noise mixed with the oscillators, 0 to 1
        float attack = 0.005f;
        float decay = 0.35f;
        float sustain = 0.75f;
        float release = 0.3f;
        float sampleLevel = 0.0f;
        float sampleStart = 0.0f;
        bool sampleLoop = false;
        int tune = 0;
        int engine = 8;
        float harmonics = 0.5f;
        float timbre = 0.5f;
        float morph = 0.5f;
        bool tone = true;

        // Filter slope: 0 is 12 dB per octave, 1 is 24 dB.
        int slope = 0;
        // Saturation before the filter, 0 is clean.
        float drive = 0.0f;
        // How far the cutoff follows the key played, 0 to 1 (1 is one octave per octave).
        float keyTrack = 0.0f;
        // How much a soft note darkens the filter, and how much it lowers the level.
        float velCutoff = 0.0f;
        float velAmp = 1.0f;
        // The filter's own envelope. Env sets how far it opens the cutoff.
        float fAttack = 0.005f;
        float fDecay = 0.35f;
        float fSustain = 0.75f;
        float fRelease = 0.3f;
        // Seconds to slide from the last note to the next.
        float glide = 0.0f;
        // A square one octave under oscillator A.
        float sub = 0.0f;
        // Duty of the square wave, 0.05 to 0.95.
        float pulseWidth = 0.5f;
        // Unison detune (0 to 1 is 0 to 50 cents across the stack) and stereo width.
        float spread = 0.3f;
        float width = 0.5f;
        // One LFO per note, restarted on each note. Shapes: sine, triangle, saw, square, random.
        // Targets: pitch, cutoff, level, pulse width.
        int lfoShape = 0;
        float lfoRate = 4.0f;
        float lfoDepth = 0.0f;
        int lfoTarget = 0;
        // Which engine plays: 1 the 101, 2 Mega (FM). Each keeps its own settings, so
        // switching back finds the sound as it was. Old classic patches load on the 101.
        int model = 1;
        Sh101::Settings sh;
        Mega::Settings mega = Mega::preset (0);
    };

    KeyboardSynth();
    ~KeyboardSynth() override;

    juce::Component* panel();
    juce::Component* rollPanel();

    void setStorage (const juce::File& folder);
    void setFormatManager (juce::AudioFormatManager* formats);
    void load();

    // samplerRollSink: where the roll's notes on the Sampler go, so they play through the
    // Sampler's own channel (its fader and effects) exactly as its keys do.
    void mix (juce::AudioBuffer<float>& buffer, int startSample, int numSamples, double sampleRate, double bpm, bool audible = true,
              juce::AudioBuffer<float>* synthSink = nullptr, juce::AudioBuffer<float>* pianoSink = nullptr, juce::AudioBuffer<float>* samplerRollSink = nullptr);
    // A played key. With a note map set (the MIDI tool's Chord and Scale), one
    // key can sound several notes. The roll records the notes that sound.
    void noteOn (int note, float velocity);
    void noteOff (int note);
    // The pitch wheel, -1 to 1, and the mod wheel, 0 to 1: from the wheels beside
    // the keys, a MIDI keyboard's wheels, or a mapped control. Any thread.
    void setBend (float amount) { bendAmount.store (juce::jlimit (-1.0f, 1.0f, amount)); }
    void setModWheel (float amount) { modAmount.store (juce::jlimit (0.0f, 1.0f, amount)); }
    float getBend() const { return bendAmount.load(); }
    float getModWheel() const { return modAmount.load(); }
    void setLiveNoteMap (LiveNoteMap* map) { liveMap.store (map); }
    // Writes a note played somewhere else (the Sampler keys) into the roll while it records.
    void recordLiveNote (int note, float velocity, bool down);
    // While the roll records with the arp on, write the arp's notes instead of the held keys.
    void setRecordArp (bool on) { recordArp.store (on); }
    bool recordsArp() const { return recordArp.load(); }
    // Every key that sounds, for MIDI > Scale > Learn.
    std::function<void (int note)> onKeyPlayed;
    void setLevel (float level);
    void setRollLevel (float level);
    void setRollPiano (SamplePiano* piano);
    void setRollSound (bool useSampler);
    bool rollPlaysSampler() const { return rollSampler.load(); }
    float getLevel() const { return level.load(); }
    float getRollLevel() const { return rollLevel.load(); }
    float busPeak() const { return mixPeak.load(); }
    float synthPeak() const { return keysPeak.load(); }
    void setTone (Tone tone);
    void setOctave (int octave);
    void setPencil (bool on);
    void setPencilImage (const juce::Image& image);
    void setToolIcons (const juce::Image& penImage, const juce::Image& headphones);
    void setPencilIcon (const juce::Image& penImage);
    void setAudition (bool on);
    void setArp (bool enabled, int pattern, int rateIndex, int octaveCount, float gateAmount);

    void assignAudio (const juce::AudioBuffer<float>& audio, double sampleRate, const juce::String& name);
    bool assignFile (const juce::File& file, juce::String& error);

    struct NoteSnapshot
    {
        int start = 0;
        int length = 1;
        int pitch = 60;
        int velocity = 108;
    };

    // One dot on the piano roll's transpose lane: a place in bars and a shift
    // in semitones. Between dots the shift follows the line joining them.
    struct TransposePoint
    {
        double bar = 0.0;
        int semis = 0;
    };

    static constexpr int transposeRange = 24;

    struct Snapshot
    {
        float level = 0.75f;
        float rollLevel = 0.75f;
        int tone = 0;
        int octave = 2;
        int keyOctaves = 2;
        Patch patch;
        bool rollLoop = true;
        // The notes are in this grid's steps.
        int grid = 16;
        std::vector<NoteSnapshot> notes;
        std::vector<TransposePoint> transpose;
        std::shared_ptr<juce::AudioBuffer<float>> sample;
        double sampleRate = 0.0;
        juce::String sampleName;
    };

    Snapshot captureEdit() const;
    void restoreEdit (const Snapshot& snapshot);
    void beginEdit();
    void endEdit();
    std::function<void (const Snapshot&)> onEdited;

    Tone getTone() const { return (Tone) tone.load(); }
    int getOctave() const { return octave.load(); }
    int getKeyOctaves() const { return keyOctaves; }
    int keyStart() const;
    void setKeyOctaves (int count);
    Patch getPatch() const;
    void setLivePatch (const Patch& next);
    void replacePatch (const Patch& next);
    void loadFactory (int index);
    void loadUserPreset (const juce::String& name);
    void previewUserPreset (const juce::String& name);
    bool savePreset (const juce::String& name);
    void deletePreset (const juce::String& name);
    juce::StringArray userPresetNames() const;
    // The vocoder's held tone: both oscillators on the held keys, or on C4 with none held.
    void fillCarrier (float* dest, int num, double rate);
    bool isHeld (int note) const;
    void copyHeld (juce::uint64 dest[2]) const;
    bool isPencil() const { return pencil.load(); }
    bool isRollPlaying() const;
    bool isRollRecording() const;
    // Asked before a take starts, with the start to run once the count-in is over.
    std::function<void (std::function<void()> start)> onCountIn;
    void setRollRecording (bool on);
    const juce::MouseCursor& toolCursor() const { return pencilCursor; }
    juce::String midiNoteName (int note) const;

    std::function<void (const juce::String& clipId)> onClipDrop;
    std::function<void (const juce::String&)> onStatus;
    std::function<void (bool playing)> onRoll;
    // Rec on the piano roll started or stopped, so the metronome can follow it.
    std::function<void (bool recording)> onRollRecord;
    std::function<void (int mode)> onRollBounce;
    std::function<void (bool armed)> onPencil;
    std::function<void (int grid)> onGrid;
    // Undo or redo put back a different grid.
    std::function<void (int grid)> onGridRestored;
    // The grid value that means No Grid, in the menus and the saved settings.
    static constexpr int noGrid = 128;
    // keepTiming moves the notes when the grid turns No Grid on or off, so they play at the same moments.
    void setMeter (int beats, int unit, int grid, bool keepTiming = false);
    int gridCode() const { return freeGrid ? noGrid : gridDivision; }
    bool hasRollNotes();
    bool bounceRoll (juce::AudioBuffer<float>& dest, double rate, double bpm);
    bool exportRollMidi (const juce::File& file, double bpm, juce::String& error) const;
    bool hasRollSelection() const;
    bool hasRollClipboard() const;
    bool copyRollSelection();
    bool cutRollSelection();
    bool pasteRollNotes();
    bool duplicateRollSelection();

private:
    struct Voice
    {
        bool on = false;
        bool held = false;
        bool decaying = false;
        bool useSample = false;
        bool fromRoll = false;
        bool fromArp = false;
        bool arpCut = false;
        int sound = 0;
        int note = -1;
        int age = 0;
        double phase = 0.0;
        double subPhase = 0.0;
        double bellPhase[3] {};
        double frequency = 0.0;
        float smooth = 0.0f;
        double cursor = 0.0;
        double increment = 1.0;
        double sampleStop = 0.0;
        float velocity = 0.0f;
        float envelope = 0.0f;
        float hammer = 0.0f;
        int stage = 0;
        juce::uint32 noise = 1;
        juce::uint32 noiseB = 1;
        juce::uint32 noiseMix = 1;
        double phaseB = 0.0;
        double uniA[8] {};
        double uniB[8] {};
        float filtLow = 0.0f;
        float filtBand = 0.0f;
        // The right channel's filter, and the second stage for a 24 dB slope.
        float filtLowR = 0.0f;
        float filtBandR = 0.0f;
        float filt2Low = 0.0f;
        float filt2Band = 0.0f;
        float filt2LowR = 0.0f;
        float filt2BandR = 0.0f;
        float filterEnvelope = 0.0f;
        int filterStage = 0;
        // The pitch now, in MIDI notes, which slides toward note with glide.
        double pitchNow = 60.0;
        float drift = 0.0f;
        double lfoPhase = 0.0;
        float lfoHeld = 0.0f;
        double subOsc = 0.0;
        std::shared_ptr<juce::AudioBuffer<float>> sample;
        PlaitsTone* tone = nullptr;
    };

public:
    // A note in seconds, from the Note Grabber.
    struct TimedNote
    {
        double start = 0.0;
        double length = 0.0;
        int pitch = 60;
        int velocity = 100;
    };

    // Puts the notes on the roll at the playhead, on its steps at this tempo.
    bool pasteTimedNotes (const std::vector<TimedNote>& notes, double bpm);

    // The patch library: a folder of .wspatch files, with a starting folder for each kind
    // of sound, and any folders people add inside. The 101 and Mega each have their own;
    // these follow the engine playing now. It lives in the app's data folder unless
    // another folder is chosen.
    static constexpr const char* patchExtension = ".wspatch";
    juce::File patchRoot() const;
    bool hasCustomPatchRoot() const;
    void setPatchRoot (const juce::File& folder);   // an empty File goes back to the default
    void preparePatchRoot() const;
    bool savePatchTo (const juce::File& folder, const juce::String& name, juce::File& saved);
    bool writePatchFile (const juce::File& file) const;
    bool writePatchFile (const juce::File& file, const Patch& sound) const;
    bool readPatchFile (const juce::File& file);

private:
    struct RollNote
    {
        int start = 0;
        int length = 1;
        int pitch = 60;
        // MIDI velocity, 1-127. 108 matches the fixed level notes played at before.
        int velocity = 108;
    };

    class KeysPanel;
    class RollPanel;

    void timerCallback() override;
    void playLive (int note, float velocity);
    void stopLive (int note);
    void arpRecordOn (int note);
    void arpRecordOff (int note);
    void flushRecordedNotes();
    void triggerNote (int note, float velocity, bool fromRoll = false, bool fromArp = false);
    Voice* claimVoice (Voice* list, int count, int note, int limit);
    void applyPolyphony();
    void releaseNote (int note);
    void releaseArpNote (int note);
    void setHeldBit (int note, bool on);
    void stepArp (double sampleRate, double bpm);
    void advanceRoll (double sampleRate, double bpm);
    void releaseRoll();
    // The SH-101 style engine, and the engine that played last, so a switch stops the other.
    Sh101::Engine sh101;
    Mega::Engine megaEngine;
    int appliedModel = -1;
    void rollKeyOn (int note, float velocity);
    void rollKeyOff (int note);
    // The keyboard lock is already held.
    void startRollPitch (int pitch, int velocity = 108);
    void stopRollPitch (int pitch);
    void setRollPlaying (bool on);
    // Back to the first step: at once when nothing else keeps time, else on the next step.
    void rewindRoll();
    void setRollLoop (bool on);
    void nudgeBar (int delta);
    void setViewBars (int bars);
    void setLengthBars (int bars);
    void setFold (bool on);
    void nudgeLow (int delta);
    void zoomRows (bool inward, int anchorPitch);
    void zoomBars (bool inward);
    void setViewLow (int low);
    void commitRoll (int start, int length, int pitch, bool store = true);
    void finishRecordedNote (int start, int endStep, int pitch);
    void eraseRoll (int step, int pitch);
    bool rollHits (int step, int pitch) const;
    bool noteSpan (int step, int pitch, int& start, int& length) const;
    bool resizeRollNote (int pitch, int fromStart, int newStart, int newLength, int& appliedStart, int& appliedLength);
    // Rebuilds the roll from the notes held when the resize began, so a note
    // the drag passes over comes back if the drag returns.
    bool resizeRollOver (const std::vector<RollNote>& base, int pitch, int fromStart, int newStart, int newLength,
                         int& appliedStart, int& appliedLength);
    // Same idea for a move: "moving" leaves the base and "placed" goes in, cutting into what it covers.
    void moveRollOver (const std::vector<RollNote>& base, const std::vector<RollNote>& moving,
                       const std::vector<RollNote>& placed);
    void setRollVelocity (const std::vector<RollNote>& targets, int velocity);
    bool velocityLane = false;
    bool transposeLane = false;
    // Guarded by lock. Sorted by bar.
    std::vector<TransposePoint> transposePoints;
    // The shift, in whole semitones, for a note that starts on this step. Hold the lock.
    int transposeAtStep (int step) const;
    std::vector<TransposePoint> getTransposePoints() const;
    void setTransposePoints (std::vector<TransposePoint> points);
    bool liftRoll (int step, int pitch, int& removedStart, int& removedLength);
    bool carveRoll (int step, int pitch);
    void clearRollBar();
    void edit (const std::function<void()>& change);
    bool sameEdit (const Snapshot& before, const Snapshot& after) const;
    int editDepth = 0;
    bool restoringEdit = false;
    Snapshot editHeld;
    void saveRoll();
    void saveSample();
    void renderVoice (Voice& voice, const Patch& sound, double deviceRate, double fileRate, int root,
                      float& left, float& right) const;
    // Sets up a voice for a new note. glideFrom is the pitch to slide from, or below 0 for none.
    static void startVoice (Voice& voice, const Patch& sound, int note, float velocity, bool keepWave,
                            double glideFrom, juce::uint32& random);
    double lastGlidePitch = -1.0;
    juce::uint32 voiceRandom = 0x9e3779b9u;
    void applyPencilCursor();
    void previewPitch (int pitch);
    void endPreview();

    static constexpr int voicesCount = 16;
    static constexpr int barCount = 32;
    static constexpr int maxSteps = 32;
    // Steps a bar may hold with No Grid.
    static constexpr int freeSteps = 128;
    static constexpr int defaultRows = 24;
    static constexpr int minRows = 8;
    static constexpr int maxRows = 72;
    int visibleRows = defaultRows;
    static constexpr int pianoLow = 21;
    static constexpr int pianoHigh = 108;
    static constexpr int pianoKeys = 88;
    int keyOctaves = 2;
    Patch patch;
    int stepsPerBar = 16;
    int stepsPerBeat = 4;
    int gridDivision = 16;
    bool freeGrid = false;
    // Steps in one drawn cell. Above 1 only for No Grid, which draws a 1/16 grid over finer steps.
    int cellSteps = 1;
    int meterBeats = 4;
    int meterUnit = 4;
    void rescaleNotes (int fromBarSteps, int toBarSteps);
    static int freeDivision (int beats, int unit);

    struct PlaitsBank;
    std::unique_ptr<PlaitsBank> plaitsBank;
    double carrierPhaseA = 0.0;
    double carrierPhaseB = 0.0;
    juce::uint32 carrierNoiseA = 1;
    juce::uint32 carrierNoiseB = 1;
    Voice voices[voicesCount];
    std::vector<RollNote> rollNotes;
    std::vector<RollNote> rollPicked;
    // Clipboard starts are steps after the leftmost copied note.
    std::vector<RollNote> rollClipboard;
    std::vector<RollNote> liveRollPicked() const;
    bool rollHeld[128] {};
    bool rollOn = false;
    bool rollLoop = true;
    // The roll plays the Sampler: the synth engines are set aside.
    std::atomic<bool> rollSampler { true };
    // Set when the roll starts: its first step joins the shared beat clock.
    bool rollJoin = false;
    bool countedIn = false;
    std::atomic<SamplePiano*> rollPiano { nullptr };
    bool rollRecord = false;
    bool recordEdit = false;
    int recordStart[128];
    int arpRecordStart[128];
    struct PendingNote
    {
        int start = 0;
        int end = 0;
        int pitch = 60;
    };
    PendingNote pendingNotes[256];
    int pendingCount = 0;
    std::atomic<LiveNoteMap*> liveMap { nullptr };
    std::atomic<bool> recordArp { false };
    std::atomic<bool> rollDirty { false };
    // Recorded notes are saved two seconds after the first unsaved one, or when recording
    // stops, instead of on every timer tick: each save writes roll.json to disk.
    bool rollSavePending = false;
    double rollSaveSince = 0.0;
    int playCursor = 0;
    double samplesLeft = 0.0;
    int viewBar = 0;
    int viewBars = 4;
    int lengthBars = barCount;
    int songBars() const { return juce::jlimit (1, barCount, lengthBars); }
    int songSteps() const { return songBars() * juce::jmax (1, stepsPerBar); }
    int viewLow = 48;
    bool fold = false;
    bool audition = true;
    int previewNote = -1;
    juce::uint32 previewUntilMs = 0;
    std::atomic<int> heardStep { -1 };
    // When that step began and how long a step lasts, so the playhead glides across it.
    std::atomic<double> heardStepMs { 0.0 }, stepLengthMs { 125.0 };
    // When the rows were last scrolled by hand: playback leaves them alone for a while after.
    double pitchScrolledMs = -1.0e9;
    bool wasPlaying = false;

    mutable juce::SpinLock lock;
    std::atomic<float> level { 0.75f };
    std::atomic<float> bendAmount { 0.0f };
    std::atomic<float> modAmount { 0.0f };
    std::atomic<float> rollLevel { 0.75f };
    std::atomic<float> mixPeak { 0.0f };
    std::atomic<float> keysPeak { 0.0f };
    std::atomic<int> tone { 0 };
    std::atomic<int> octave { 2 };
    std::atomic<int> ageClock { 1 };
    std::atomic<bool> pencil { false };
    std::atomic<double> liveRate { 48000.0 };
    juce::uint64 heldBits[2] {};
    bool arpEnabled = false;
    int arpPattern = 0;
    int arpRate = 2;
    int arpOctaves = 2;
    float arpGate = 0.7f;
    bool arpLatched[128] {};
    float arpLatchVel[128] {};
    int arpNote = -1;
    int arpWant = -1;
    int arpStep = 0;
    double arpInto = 0.0;
    juce::uint32 arpRng = 1;

    std::shared_ptr<juce::AudioBuffer<float>> sampleAudio;
    double sampleRateHz = 0.0;
    juce::String sampleName;
    int sampleRoot = 60;

    juce::Image pencilImage;
    juce::MouseCursor pencilCursor { juce::MouseCursor::CrosshairCursor };
    juce::File storage;
    juce::AudioFormatManager* formats = nullptr;
    std::unique_ptr<KeysPanel> keys;
    std::unique_ptr<RollPanel> roll;
};
