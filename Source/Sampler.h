#pragma once

#include <JuceHeader.h>
#include "MidiFx.h"
#include "PerformanceWheel.h"
#include <atomic>
#include <memory>
#include <vector>

// A small square button showing an icon, lit while it is on.
class IconToggle : public juce::Button
{
public:
    IconToggle() : juce::Button ({}) { setMouseClickGrabsKeyboardFocus (false); }

    void setIcon (const juce::Image& next) { icon = next; repaint(); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto area = getLocalBounds().toFloat().reduced (0.5f);
        const bool on = getToggleState();
        g.setColour (on ? juce::Colour (0xff22282a) : juce::Colour (0xff0c0c0c));
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (on ? juce::Colour (0xffe7e9ea) : over || down ? juce::Colour (0xff9197a1) : juce::Colour (0xff6e7681));
        g.drawRoundedRectangle (area, 4.0f, 1.0f);

        if (icon.isValid())
        {
            g.setOpacity (on ? 1.0f : over ? 0.8f : 0.55f);
            const auto box = area.reduced (5.0f);
            g.drawImageWithin (icon, (int) box.getX(), (int) box.getY(), (int) box.getWidth(), (int) box.getHeight(),
                               juce::RectanglePlacement::centred);
        }
    }

private:
    juce::Image icon;
};

// A short piano that plays one loaded sample at the pitch of each key.
class SamplePiano : public juce::Component,
                      public juce::FileDragAndDropTarget,
                      public juce::DragAndDropTarget,
                      private juce::Timer
{
public:
    SamplePiano();
    ~SamplePiano() override;

    void setStorage (const juce::File& folder);
    void setFormatManager (juce::AudioFormatManager* formats);
    void load();
    bool assignFile (const juce::File& file, juce::String& error);
    void assignAudio (const juce::AudioBuffer<float>& audio, double sampleRate, const juce::String& name);

    void mix (juce::AudioBuffer<float>& buffer, int startSample, int numSamples, double rate, double bpm = 120.0);
    void setBusGain (float gain);
    float busPeak() const { return mixPeak.load(); }
    // A played key. With a note map set (MIDI > Chord and Scale) one key can sound several notes.
    void noteOn (int note, float velocity);
    void noteOff (int note);
    // The pitch wheel, -1 to 1 (two semitones each way), and the mod wheel, 0 to 1
    // (vibrato). They bend the keys' notes, not the roll's. Any thread.
    void setBend (float amount) { bendAmount.store (juce::jlimit (-1.0f, 1.0f, amount)); }
    void setModWheel (float amount) { modAmount.store (juce::jlimit (0.0f, 1.0f, amount)); }
    float getBend() const { return bendAmount.load(); }
    // The sustain pedal (MIDI CC 64). While it is down, keys let go keep sounding until it
    // comes up, as on a piano. A key played again while it rings starts over. Any thread.
    void setSustainPedal (bool down);
    float getModWheel() const { return modAmount.load(); }
    void setLiveNoteMap (LiveNoteMap* map) { liveMap.store (map); }
    // While on, the arp's notes are reported to onLiveNote instead of the held keys.
    void setRecordArp (bool on) { recordArp.store (on); }
    // Every note that starts or stops sounding from a key or the arp, so the piano roll can record it.
    std::function<void (int note, float velocity, bool down)> onLiveNote;
    // forKeys: the keys played here go through the arp (the Sampler's own Arp). forRoll: the
    // piano roll's notes do (the Piano roll's Arp). One leaves the other's notes as they are.
    void setArp (bool enabled, int pattern, int rateIndex, int octaveCount, float gateAmount,
                 bool forKeys = true, bool forRoll = true);

    struct PlayedNote
    {
        int start = 0;
        int length = 1;
        int pitch = 60;
        int velocity = 108;
    };

    // Roll notes use the sampler sound and stay off the Sampler fader.
    void rollNote (int note, float velocity, bool down);
    void releaseRoll();
    float renderRoll (double rate);
    bool hasAudio();
    bool bounceNotes (const PlayedNote* notes, int count, double rate, double bpm, int grid,
                      float rollGain, juce::AudioBuffer<float>& dest);

    std::function<void (const juce::String&)> onStatus;
    // Called when the sample or its settings change, so the main waveform can follow.
    std::function<void()> onSampleChanged;
    // The loaded sample, its rate and name, and where playback starts (0 to 0.9 of it).
    bool copySample (std::shared_ptr<juce::AudioBuffer<float>>& sample, double& rate, juce::String& name, float& start);
    // Moves the start point, as if the Start knob were turned.
    void setStartPoint (float start);
    // Where the newest sounding note is in the sample, 0 to 1, or -1 when none plays.
    // The main wave draws its playhead here while it shows the Sampler's sample.
    float playPosition() const;
    // The same, with how fast it moves (of the sample, a second) and when the audio side
    // last stamped it, so the line can run smoothly between blocks. False when none plays.
    bool playClock (float& position, double& perSecond, double& stampMs) const;

    // Loop, as the Loop button and the tick on the main wave set it.
    bool loopOn() const { return live.loop; }
    void setLoop (bool on);
    // Forward, Reverse, and Back and forth: their icons, drawn by the window.
    void setDirectionIcons (const juce::Image& forward, const juce::Image& reverse, const juce::Image& bounce);
    // The End knob, 0.1 to 1 of the sample. The right handle on the main wave moves it.
    float endPoint() const;
    void setEndPoint (float end);
    // Off silences the keys and gives the main wave back to the clip.
    bool isOn() const { return powered.load(); }
    void setOn (bool on);
    std::function<void (bool on)> onPower;

    // Slice: the sample cut at its hits (or on a beat grid, or in equal parts), shown on the main
    // wave, where the cuts can be moved; To Drums puts each slice on a Drum rack pad.
    bool isSlicing() const { return slicing; }
    const std::vector<int>& slicePoints() const { return slices; }
    void setSlicePoints (std::vector<int> next);
    std::function<void()> onSlicesChanged;
    // The slices' sample, its rate and name, the cuts, and where the last slice ends.
    std::function<void (std::shared_ptr<juce::AudioBuffer<float>>, double, const juce::String&, const std::vector<int>&, int)> onSliceToDrums;
    // The tempo the beat grid follows.
    std::function<double()> sliceTempo;
    // The Level knob, 0 to 1. The volume bar under the waveform moves it while the Sampler is shown.
    float levelValue() const;
    void setLevel (float level);
    std::function<void (const juce::String& clipId)> onClip;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    bool isInterestedInDragSource (const SourceDetails& details) override;
    void itemDragEnter (const SourceDetails& details) override;
    void itemDragExit (const SourceDetails& details) override;
    void itemDropped (const SourceDetails& details) override;

private:
    struct Voice
    {
        bool on = false;
        bool held = false;
        bool arp = false;
        bool fromRoll = false;
        int note = -1;
        int age = 0;
        double cursor = -1.0;
        float envelope = 0.0f;
        float velocity = 0.0f;
        int stage = 0;
        // The filter's two stages, each with its two states.
        float svf[2][2] {};
        // Back and forth: which way the voice is going now.
        bool backward = false;
        // The pitch now, in semitones, gliding toward the note; below -500 starts it on the note.
        double pitch = -1000.0;
        double lfoPhase = 0.0;
        // How far the cursor moved on the last sample, backwards below 0.
        double lastStep = 0.0;
        // The key is up, and the sustain pedal holds the note.
        bool pedalled = false;
        // Tone's two filter stages.
        float tone[2] {};
    };

    struct Settings
    {
        float level = 0.8f;
        float start = 0.0f;
        // Where playback stops, or where a loop wraps back to the start (0.1 to 1 of the sample).
        float end = 1.0f;
        bool on = true;
        int tune = 0;
        // The note the sample plays, and how far off it is in cents. Found when a sample loads.
        int root = 60;
        float rootCents = 0.0f;
        float attack = 0.01f;
        float decay = 0.12f;
        float sustain = 0.8f;
        float release = 0.3f;
        float fine = 0.0f;           // cents, -100 to 100
        float velocity = 0.8f;       // how much a soft note plays quieter, 0 to 1
        float tone = 0.0f;           // how much darker a soft note is, 0 to 1
        int voiceMode = 0;           // 0 poly, 1 mono (legato)
        float glide = 0.0f;          // seconds, 0 to 1
        // The filter: low, high, band, or notch; 12 or 24 dB a slope.
        bool filterOn = false;       // off, the sound goes straight through
        int filterType = 0;
        int slope = 0;
        float cutoff = 20000.0f;     // Hz; a low-pass at the top is open
        float resonance = 0.0f;      // 0 to 1
        float filterEnv = 0.0f;      // -1 to 1: the envelope moves the cutoff up to five octaves
        float keyTrack = 0.0f;       // 0 to 1: higher notes open the filter
        float drive = 0.0f;          // 0 to 1: warmth and grit before the filter
        // The LFO, restarted on each note: its speed, depth, and what it moves.
        float lfoRate = 5.0f;        // Hz, 0.1 to 20
        float lfoDepth = 0.0f;       // 0 to 1
        int lfoTarget = -1;          // -1 off, 0 pitch (Vib), 1 filter, 2 level (Trem)
        bool lfoSync = false;        // Speed is a note value at the tempo instead of Hz
        float lfoNote = 0.5f;        // the Speed knob's place, read as a note value when synced
        bool loop = false;
        bool reverse = false;
        // Back and forth: forward to the end, then back. With Loop it keeps going.
        bool bounce = false;
    };

    class Knob;
    class EnvGraph;
    class FilterGraph;
    std::unique_ptr<EnvGraph> envGraph;
    std::unique_ptr<FilterGraph> filterGraph;
    // A filter type clicked: lit turns it off, unlit turns it on as that type.
    void chooseFilter (int type);
    void save();
    void saveSettings();
    void refreshName();
    void chooseSample();
    // Every knob and switch back to its starting place. The sample, its Root, power, and the
    // keyboard's octave stay. A new sample gets this too, so it starts clean.
    void resetSettings();
    // Takes the sample out: the keys go quiet and the settings start fresh.
    void clearSample();
    // The knobs and switches set from live.
    void showSettings();
    void playAt (juce::Point<float> position);
    int noteAt (juce::Point<float> position) const;
    struct VoiceEnv
    {
        float attackStep = 0.0f;
        float decayStep = 0.0f;
        float releaseStep = 0.0f;
        float arpReleaseStep = 0.0f;
        float pole = 1.0f;
        int poles = 0;
        int length = 0;
        double startPos = 0.0;
        // One past the last sample that plays.
        double endPos = 0.0;
    };

    VoiceEnv makeEnv (const Settings& sound, double deviceRate, int length) const;
    // The sample at half, quarter, and smaller rates, each filtered first. A note far
    // above the root reads from these, so skipping samples does not alias into grit.
    using Octaves = std::vector<std::shared_ptr<juce::AudioBuffer<float>>>;
    static Octaves buildOctaves (const juce::AudioBuffer<float>& source);
    Octaves octaves;
    float advanceVoice (Voice& voice, const Settings& sound, const juce::AudioBuffer<float>& clip, const Octaves& levels,
                        double sourceRate, double deviceRate, const VoiceEnv& env) const;
    float takeVoices (double deviceRate, bool rollVoices);
    void startVoice (int note, float velocity, bool fromArp, bool fromRoll = false);
    void releaseVoice (int note);
    void stepArp (double sampleRate, double bpm);
    // Turns the arp off with the lock held; the notes it held sound again as they are.
    void stopArpLocked();
    void mixLocked (juce::AudioBuffer<float>& buffer, int startSample, int numSamples, double rate, double bpm);
    void playLive (int note, float velocity);
    void stopLive (int note);
    void queueArpEvent (int note, float velocity, bool down);
    juce::Rectangle<int> keyArea() const;
    juce::Rectangle<int> keyRow() const;
    int shownOctaves() const;
    // The highest the keyboard can start with as many octaves as fit.
    int topKeyBase() const;
    // The first key drawn: the octave chosen, held back near the top so the last key stays a note.
    int shownBase() const;
    void timerCallback() override;
    Settings settings() const;
    void setKeyBase (int note);
    void refreshKeyLabel();

    // The same keyboard as the synth: as many octaves as fit, with the wheels on the left.
    // The start note moves an octave at a time.
    static constexpr int keySpan = 12;
    static constexpr int maxKeyHeight = 148;
    static constexpr int whiteKeyW = 24;
    static constexpr int wheelW = 26;
    static constexpr int wheelGap = 4;
    PerformanceWheel pitchWheel { "Pitch" };
    PerformanceWheel modWheel { "Mod" };
    std::atomic<float> bendAmount { 0.0f };
    std::atomic<float> modAmount { 0.0f };
    double vibratoPhase = 0.0;
    double liveBend = 1.0;
    int keyBase = 48;

    juce::File storage;
    juce::AudioFormatManager* formats = nullptr;
    mutable juce::SpinLock lock;
    std::shared_ptr<juce::AudioBuffer<float>> audio;
    double fileRate = 0.0;
    juce::String sampleName;
    Settings live;
    // Enough for chords held on the sustain pedal.
    static constexpr int voiceCount = 32;
    Voice voices[voiceCount];
    bool pedalDown = false;
    // Reads the note a newly loaded sample plays and sets Root to it.
    void findRoot();
    // The last note started from the keys and from the roll, where glide starts from.
    int lastNote[2] { -1, -1 };
    int ageClock = 0;
    int mouseNote = -1;
    int keysTop = 0;
    bool arpEnabled = false;
    bool arpKeys = true;
    bool arpRoll = true;
    bool arpLatched[128] = {};
    // Of those, the ones the piano roll is holding.
    bool rollLatched[128] = {};
    float arpLatchVel[128] = {};
    int arpPattern = 0;
    int arpRate = 2;
    int arpOctaves = 2;
    float arpGate = 0.7f;
    int arpNote = -1;
    int arpWant = -1;
    int arpStep = 0;
    double arpInto = 0.0;
    int arpBlockIndex = 0;   // the sample inside the block, for the shared beat clock
    juce::uint32 arpRng = 1;

    void findSlices();
    void refreshSliceControls();
    int sliceEnd() const;
    bool slicing = false;
    std::vector<int> slices;
    juce::TextButton sliceButton { "Slice" };
    juce::ComboBox sliceModeBox;
    juce::Slider sliceSensitivity;
    juce::Label sliceCountLabel;
    juce::TextButton sliceDrumsButton { "To Drums" };
    juce::TextButton loadButton { "Load" };
    juce::TextButton resetButton { "Reset" };
    juce::TextButton clearButton { "Clear" };
    juce::TextButton lfoSyncButton { "Sync" };
    // The tempo the synced LFO follows, set by the audio side.
    std::atomic<double> lfoTempo { 120.0 };
    juce::TextButton powerButton { "On" };
    juce::ToggleButton loopButton { "Loop" };
    juce::Label nameLabel;
    std::unique_ptr<Knob> levelKnob;
    std::unique_ptr<Knob> startKnob;
    std::unique_ptr<Knob> endKnob;
    std::unique_ptr<Knob> tuneKnob;
    std::unique_ptr<Knob> attackKnob;
    std::unique_ptr<Knob> decayKnob;
    std::unique_ptr<Knob> sustainKnob;
    std::unique_ptr<Knob> releaseKnob;
    std::unique_ptr<Knob> fineKnob;
    std::unique_ptr<Knob> rootKnob;
    std::unique_ptr<Knob> toneKnob;
    std::unique_ptr<Knob> velocityKnob;
    std::unique_ptr<Knob> glideKnob;
    std::unique_ptr<Knob> cutKnob;
    std::unique_ptr<Knob> resonanceKnob;
    std::unique_ptr<Knob> filterEnvKnob;
    std::unique_ptr<Knob> keyTrackKnob;
    std::unique_ptr<Knob> driveKnob;
    std::unique_ptr<Knob> lfoRateKnob;
    std::unique_ptr<Knob> lfoDepthKnob;
    // Small choice buttons: Poly or Mono, the filter's type and slope, and the LFO's target.
    juce::TextButton polyButton { "Poly" }, monoButton { "Mono" };
    juce::TextButton filterButtons[4] { juce::TextButton ("Low"), juce::TextButton ("High"), juce::TextButton ("Band"), juce::TextButton ("Notch") };
    juce::TextButton slopeButtons[2] { juce::TextButton ("12 dB"), juce::TextButton ("24 dB") };
    juce::TextButton lfoButtons[3] { juce::TextButton ("Vib"), juce::TextButton ("Filter"), juce::TextButton ("Trem") };
    void refreshChoices();
    juce::Rectangle<int> captionArea;
    juce::StringArray captions;
    std::vector<juce::Rectangle<int>> captionRects;
    IconToggle forwardButton, reverseButton, bounceButton;
    void chooseDirection (int direction);
    juce::TextButton downButton { juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbc")) };
    juce::TextButton upButton { juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb2")) };
    juce::Label startLabel;
    juce::Rectangle<int> dropBox;
    bool dragOver = false;
    std::shared_ptr<juce::FileChooser> chooser;
    bool choosing = false;
    std::atomic<LiveNoteMap*> liveMap { nullptr };
    std::atomic<bool> recordArp { false };
    struct ArpEvent
    {
        int note = 0;
        float velocity = 0.0f;
        bool down = false;
    };
    ArpEvent arpEvents[64];
    int arpEventCount = 0;
    std::atomic<float> busGain { 1.0f };
    std::atomic<bool> powered { true };
    std::atomic<float> mixPeak { 0.0f };
    // The playhead's stamp, written after each block under the lock.
    float clockPosition = -1.0f;
    double clockPerSecond = 0.0;
    double clockStampMs = 0.0;
};
