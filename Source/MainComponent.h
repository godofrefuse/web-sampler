#pragma once

#include "TickBox.h"
#include "AppName.h"
#include "Clip.h"
#include "FlatKnob.h"
#include "LiveTap.h"
#include "Exporter.h"
#include "Rolloff.h"
#include "Eq.h"
#include "Limit.h"
#include "Drive.h"
#include "Arrange.h"
#include "Fx.h"
#include "StereoWidth.h"
#include "StutterGrid.h"
#include "Glitch.h"
#include "Vocoder.h"
#include "Comp.h"
#include "MasterChain.h"
#include "BusRack.h"
#include "DrumRack.h"
#include "KeyboardSynth.h"
#include "Sampler.h"
#include "ChannelMeter.h"
#include "MidiFx.h"
#include "MidiMap.h"
#include "MidiTools.h"
#include "NoteGrabber.h"
#include "PitchFx.h"
#include "PitchPanels.h"
#include "Looper.h"
#include "XyFilter.h"
#include "HqResample.h"
#include "Main/McpServer.h"
#include "IconButton.h"
#include "IconTick.h"
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <vector>

class MixerLink;
class DesktopLoopback;
class AudioSettingsPanel;
class AudioSettingsWindow;
class HotkeysPanel;
class HotkeysWindow;
class AboutWindow;
class MetadataPanel;
class MidiPanel;
class MidiWindow;
class MidiCatch;
class MetadataWindow;

#if JUCE_MAC
juce::File samplerChromiumProfileFolder();
#endif

// Shown after "Web Sampler". 1.0.0 is "v1.0.0". A pre-release 0.0.0.118 was "v0.118".
inline juce::String shortBuildLabel()
{
    const auto parts = juce::StringArray::fromTokens (juce::String (JUCE_APPLICATION_VERSION_STRING), ".", "");
    const int major = parts.size() > 0 ? parts[0].getIntValue() : 0;

    if (major > 0)
    {
        const int minor = parts.size() > 1 ? parts[1].getIntValue() : 0;
        const int patch = parts.size() > 2 ? parts[2].getIntValue() : 0;
        return "v" + juce::String (major) + "." + juce::String (minor) + "." + juce::String (patch);
    }

    int build = 0;

    for (int i = parts.size(); --i >= 0;)
    {
        if (parts[i].isNotEmpty())
        {
            build = parts[i].getIntValue();
            break;
        }
    }

    auto digits = juce::String (juce::jmax (0, build));

    while (digits.length() < 3)
        digits = "0" + digits;

    return "v0." + digits;
}

class MixerPanel;
class ArrangeView;

class MainComponent : public juce::Component,
                      public juce::DragAndDropContainer,
                      public juce::DragAndDropTarget,
                      public juce::FileDragAndDropTarget,
                      private juce::MenuBarModel,
                      private juce::TableListBoxModel,
                      private juce::ChangeListener,
                      private juce::ScrollBar::Listener,
                      private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    bool isInterestedInDragSource (const juce::DragAndDropTarget::SourceDetails& details) override;
    void itemDragEnter (const juce::DragAndDropTarget::SourceDetails& details) override;
    void itemDragMove (const juce::DragAndDropTarget::SourceDetails& details) override;
    void itemDragExit (const juce::DragAndDropTarget::SourceDetails& details) override;
    void itemDropped (const juce::DragAndDropTarget::SourceDetails& details) override;
    void dragOperationEnded (const juce::DragAndDropTarget::SourceDetails&) override;
    void dragOperationStarted (const juce::DragAndDropTarget::SourceDetails&) override;
    // While a clip is dragged, holding it near the top or bottom of the work area
    // scrolls it, so a device out of view can be reached.
    struct DragScroll : public juce::Timer
    {
        std::function<void()> tick;
        void timerCallback() override { if (tick) tick(); }
    };
    DragScroll dragScroll;
    void dragScrollTick();
    bool keyPressed (const juce::KeyPress& key) override;
    bool keyStateChanged (bool isKeyDown) override;
    bool isWindowDragPoint (juce::Point<int> point) const;
    bool isWindowZoomed() const;
    void showNotice (const juce::String& text) { setStatus (text); }
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void timerCallback() override;

private:
    struct Incoming
    {
        juce::String id;
        juce::String name;
        juce::String pageUrl;
        juce::String pageTitle;
        juce::String sourceUrl;
        juce::String format;
        juce::String mime;
        juce::String quality;
        // The page's description of the sound, for the Description column.
        juce::String description;
        double sampleRate = 0.0;
        int bitDepth = 0;
        bool bitFloat = false;
        int channels = 0;
        juce::int64 frames = 0;
        bool loop = false;
        bool ended = false;
        bool done = false;
        int expected = -1;
        // When the page last sent a begin or a chunk for this take.
        juce::uint32 heardMs = 0;
        std::map<int, juce::MemoryBlock> chunks;
    };

   #if JUCE_MAC
    // Navigation methods on WebBrowserComponent are not virtual, so the Mac
    // page is its own component and hosts Chromium directly.
    class BugBrowser : public juce::Component
    {
    public:
        BugBrowser (const juce::WebBrowserComponent::Options& options,
                    std::function<void (const juce::String&)> onPage);
        ~BugBrowser() override;

        void goToURL (const juce::String& url);
        void goBack();
        void goForward();
        void refresh();
        void evaluateJavascript (const juce::String& script,
                                 juce::WebBrowserComponent::EvaluationCallback callback = nullptr);

        void paint (juce::Graphics& g) override;
        void resized() override;
        void moved() override;
        void visibilityChanged() override;
        void parentHierarchyChanged() override;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };
   #else
    class BugBrowser : public juce::WebBrowserComponent
    {
    public:
        BugBrowser (const Options& options, std::function<void (const juce::String&)> onPage)
            : WebBrowserComponent (options), pageLoaded (std::move (onPage)) {}

        void pageFinishedLoading (const juce::String& url) override
        {
            juce::WebBrowserComponent::pageFinishedLoading (url);
            if (pageLoaded)
                pageLoaded (url);
        }

        bool pageAboutToLoad (const juce::String& newURL) override;

        // A failed load must not replace the site with the data page that
        // says "Error code". The host retries the address once.
        bool pageLoadHadNetworkError (const juce::String&) override
        {
            if (pageFailed)
                pageFailed();

            return false;
        }

        void paint (juce::Graphics& g) override
        {
            juce::WebBrowserComponent::paint (g);
            g.fillAll (juce::Colour (0xff000000));
        }

        void newWindowAttemptingToLoad (const juce::String& newURL) override
        {
            const auto url = newURL.trim();
            if (url.isEmpty() || url.startsWithIgnoreCase ("about:"))
                return;

            if (url.startsWithIgnoreCase ("data:") && url.containsIgnoreCase ("Error code:"))
                return;

            goToURL (url);
        }

        std::function<void (const juce::String&)> pageLoaded;
        std::function<void()> pageFailed;
    };
   #endif

    int getNumRows() override;
    void paintRowBackground (juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell (juce::Graphics&, int row, int columnId, int width, int height, bool selected) override;
    juce::String getCellTooltip (int rowNumber, int columnId) override;
    // Auto-size this column and Auto-size all columns fit the widest cell and the title.
    int getColumnAutoSizeWidth (int columnId) override;
    juce::String cellText (int row, int columnId) const;
    void cellClicked (int row, int columnId, const juce::MouseEvent&) override;
    void cellDoubleClicked (int row, int columnId, const juce::MouseEvent&) override;
    void backgroundClicked (const juce::MouseEvent&) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void deleteKeyPressed (int lastRowSelected) override;
    juce::Component* refreshComponentForCell (int rowNumber, int columnId, bool isRowSelected,
                                              juce::Component* existingComponentToUpdate) override;

    void handlePayload (const juce::var& payload);
    void noteBegin (const juce::DynamicObject& object);
    void noteChunk (const juce::DynamicObject& object);
    void noteEnd (const juce::DynamicObject& object);
    void noteUrl (const juce::DynamicObject& object);
    void tryFinish (const juce::String& id);
    void publishAudio (const Incoming& meta, std::shared_ptr<juce::AudioBuffer<float>> audio,
                       std::shared_ptr<juce::MemoryBlock> mp3, std::vector<FileTag> fileTags);
    void showMetadata (const juce::String& id, bool edit = true);
    void updateFoundMetadata (const std::vector<juce::String>& ids);
    void closeMetadata (bool announce);
    void discardMetadata();
    void finishDownload (Incoming meta, juce::MemoryBlock bytes, juce::String error);
    void saveById (const juce::String& id);
    ExportRequest clipRequest (const Clip& clip) const;
    void onExported (const juce::String& id, const juce::File& file, const juce::String& error, const juce::String& note);
    void previewRow (int row, double startSeconds = 0.0);
    void seekWaveform (int sample);
    void setClipSource (juce::PositionableAudioSource* next, double rate);
    void previewClicked();
    void updatePreviewButton();
    void stopCapture (const juce::String& id);
    void appendLivePeaks (const juce::String& id, const juce::MemoryBlock& block);
    void updateWaveform();
    void setWaveformHeight (int height);
    void applyCrop (int start, int end);
    void applyLoop (bool on);
    void undoClipEdit();
    void redoClipEdit();
    void pushEditKeys();
    void zoomWaveform (int sample, bool inward);
    void panWaveform (int sampleDelta);
    void refreshVisiblePeaks();
    void showTrimFields();
    void applyTrimEdge (bool startEdge);
    void showHotkeys();
    void closeHotkeys();
    // Options > Colors: notes, playhead, EQ / Spectrum, and Tuner colours.
    void showColors();
    void closeColors();
    void loadAccents();
    void loadWaveKeys();
    void storeWaveKeys();
    juce::String waveKeyLabel (const juce::String& stored) const;
    void assignWaveKey (int which, const juce::MouseEvent& event);
    void assignWaveWheel (int which, const juce::MouseEvent& event, float wheelUp);
    void storeWaveBinding (int which, const juce::String& stored);
    juce::String editKeyLabel (const juce::String& stored) const;
    bool editKeyMatches (const juce::String& stored, const juce::KeyPress& key) const;
    // Every keyboard shortcut, each changeable in Options > Hotkeys. Stored as "command+z":
    // command is Ctrl on Windows and Cmd on a Mac. Empty is no key.
    enum HotkeyAction { hkPlay, hkUndo, hkRedo, hkRename, hkCopy, hkCut, hkPaste, hkDuplicate, hkPen,
                        hkFind, hkBack, hkForward, hkTap, hkScreenshot, hkEffectsOff, hotkeyCount };
    juce::String hotkeys[hotkeyCount];
    static const char* hotkeyName (int action);
    static const char* hotkeyGroup (int action);
    static juce::String hotkeyDefault (int action);
    // Its key as shown, or "None".
    juce::String hotkeyLabel (int action) const;
    bool hotkeyMatches (int action, const juce::KeyPress& key) const;
    // With a modifier or on an F key it works while typing; a plain letter would take the typing.
    bool hotkeyWhileTyping (int action) const;
    // Its key is still down, so holding it does not repeat the action.
    bool hotkeyHeld (int action) const;
    void assignHotkey (int action, const juce::KeyPress& key);
    void setHotkey (int action, const juce::String& stored);
    void resetWaveKeys();
    bool waveKeyMatches (const juce::String& stored, const juce::MouseEvent& event) const;
    int wheelGesture (const juce::ModifierKeys& mods, float wheelUp) const;
    bool waveZoomHeld() const;
    void refreshPlaybackDevices();
    void choosePlaybackDevice();
    void saveAudioDevice();
    void refreshInputDevices();
    void chooseInputSource();
    bool asioActive() const;
    // ASIO on Windows and Core Audio on macOS list output pairs and interfaces in Out.
    bool pairedOutputs() const;
    void rebuildAsioChoices();
    void ensureConnectedAsioDevice();
    void applyAsioOutput (int index);
    int activeAsioOutputIndex() const;
    int matchingAsioInputIndex (const juce::String& name) const;
    void showAudioSettings();
    void closeAudioSettings();
    void showMidi();
    void closeMidi();
    void handleMidi (const juce::MidiMessage& message);
    void openMidiDevice (const juce::String& identifier, bool announce);
    void armMidiLearn (int which);
    void refreshMidiPanel();
    void storeMidi();
    juce::String restartPlayback (bool changeOutput, const juce::String& outputName,
                                  bool changeRate, double sampleRate,
                                  bool changeBuffer, int bufferSize);
    juce::String applyAudioDriver (const juce::String& type);
    void setPreferredInput (const juce::String& name);
    void recordClicked();
    void stopClicked();
    void pauseClicked();
    void playClicked();
    void skipBackClicked();
    void startInputRecording();
    void startResampleRecording();
    void stopResampleTap();
    void finishInputRecording();
    void cancelInputTake();
    juce::String closeInputDevice();
    void drainInput (bool allowFinish);
    bool takeInputFrames (int start, int num);
    void updateRecordIcon();
    void loadSavedClips();
    bool storeClipList();
    void beginRename (const juce::String& id);
    void beginFieldEdit (const juce::String& id, int columnId);
    void applyFieldEdit (const juce::String& id, int columnId, const juce::String& text);
    void quickRename();
    void setNormalize (const std::vector<juce::String>& ids, bool on);
    void resetSampleEdits (const std::vector<juce::String>& ids);
    void setMono (const std::vector<juce::String>& ids, bool on);
    void setSpread (const std::vector<juce::String>& ids, bool on);
    void setDither (const std::vector<juce::String>& ids, int kind);
    void applyMetronomeBpm();
    void setMetronomeTempo (double bpm, bool store);
    void applyMeter();
    void applyDrumGrid (int grid);
    void applyRollGrid (int grid);
    void setMetronomeOn (bool on);
    void setMetronomeLevel (float level, bool store);
    void tapTempo();
    void setTapEnabled (bool on);
    void refreshTuner();
    void followTuner();
    void refreshSpectrum();
    void refreshEqPanel();
    void publishRolloff (bool resetState);
    void publishEqBands (bool resetState);
    void publishDrive (bool resetState);
    void publishEffectRoutes();
    void publishChannelStrip();
    void setMixerInsert (int channel, int slot, int effect);
    void setChannelStrip (int channel, int kind, bool on, float mix, bool store);
    void selectMixerChannel (int channel);
    bool effectOnClip (int effectId) const;
    void refreshClipTargets();
    void chooseClipById (const juce::String& id, bool reveal = true);
    void publishLimit (bool resetState);
    void beginEqEdit();
    void endEqEdit();
    void applyEqFromPanel();
    void refreshFxPanel();
    void publishFx (bool resetState);
    void beginFxEdit();
    void endFxEdit();
    void applyFxFromPanel();
    void refreshGlitchPanel();
    void publishGlitch (bool resetState);
    void refreshDynamicsGate();
    void applyGateFromDynamics();
    void beginGlitchEdit();
    void endGlitchEdit();
    void applyGlitchFromPanel();
    void publishVocoder (bool resetState);
    void applyVocoderFromPanel();
    void armVocoderInput (bool announce);
    void releaseVocoderInput();
    void keepVocoderInput();
    bool preferredMicIsOpen() const;
    void refreshCompPanel();
    void publishComp (bool resetState);
    void beginCompEdit();
    void endCompEdit();
    void applyCompFromPanel();
    void refreshLimitPanel();
    void beginLimitEdit();
    void endLimitEdit();
    void applyLimitFromPanel();
    void refreshDrivePanel();
    void beginDriveEdit();
    void endDriveEdit();
    void applyDriveFromPanel();
    void publishArp (bool resetState);
    void applyArpFromPanel (bool store);
    void loadBuses();
    void loadRoutes();
    void publishBus (int channel, bool reset);
    // One mixer channel's effects and Arp off.
    void busEffectsOff (int channel);
    void storeRack (int channel);
    void storeClipArps();
    int effectClipRow (int which) const;
    bool effectFollowsClip (int which) const;
    bool effectRoutesShare (int left, int right) const;
    void pickEffectTarget (int which, const juce::String& id);
    void pinEffectClip (int which, const juce::String& id);
    void rememberRoute (int which);
    void refreshRoutedPanel (int which);
    void refreshFollowingEffects();
    void refreshArpPanel();
    void beginGateEdit();
    void endGateEdit();
    ArpSettings* findClipArp (const juce::String& id);
    void loadSavedBeat();
    void loadBeatFile (const juce::File& file, bool announce);
    void loadBeatClip (const juce::String& id);
    void publishBeat (bool resetPosition);
    void toggleBeat();
    void refreshBeatButton();
    void refreshDrumButtons();
    void togglePencil();
    void exportDrumKit (DrumRack::ExportPart part);
    void exportPianoRoll();
    void exportSequenceMidi();
    void exportRollMidi();
    juce::String addBouncedClip (const juce::String& baseName, juce::AudioBuffer<float> audio, double rate, bool announce = true);
    void bounceSequenceClip();
    void bounceSequencePads();
    void bounceSequenceMidi();
    void bounceRollClip();
    void bounceRollMidi();
    void publishArrange();
    void loadArrange();
    void readArrangeRegions (const juce::Array<juce::var>* rows);
    void storeArrange();
    void toggleArrange();
    void stopArrange();
    void refreshArrangeButton();
    void toggleArrangeRecord();
    void beginArrangeRecord();
    void finishArrangeRecord (bool keep = true);
    void drainArrange();
    int commitArrangeLayer();
    void toggleTrackArm (int track);
    void toggleTrackMute (int track);
    void toggleTrackSolo (int track);
    void toggleTrackMono (int track);
    void openTrackTool (int track, int tool);
    void setTrackTool (int track, int tool, bool on);
    void editTrackKnob (int knob, float value);
    void commitTrackTools();
    void setArrangeLoopRange (double from, double to, bool store = true);
    bool arrangeTrackHasAudio (int track) const;
    void exportArrange (int mode);
    juce::AudioBuffer<float> renderArrangeBuffer (int onlyTrack) const;
    bool handleExportCommand (int result);
    int mixerStripHeight() const;
    juce::PopupMenu makeExportMenu (bool singleReady);
    bool startDesktopCapture (juce::String& error, const juce::String& endpointHint = {}, bool sideChain = false);
    void stopDesktopCapture();
    void openRename (const juce::String& id);
    void cancelRename();
    void applyRename (const juce::String& id, const juce::String& newName);
    bool moveSavedFile (Clip& clip, juce::String& error);
    int activeRow() const;
    std::vector<juce::String> selectedClipIds() const;
    void saveClips (const std::vector<juce::String>& ids);
    void exportAll();
    void openWork();
    void saveWork();
    void saveWorkAs();
    void writeWorkFile (const juce::File& file, bool announce = true);
    void offerCrashRestore();
    void scheduleWorkAutosave();
    void runWorkAutosave();
    juce::File workAutosaveTarget() const;
    void readWorkFile (const juce::File& file);
    void replaceWithWork (const juce::File& file, std::vector<Clip> loaded, int skipped);
    void importAudio();
    void importFiles (const juce::Array<juce::File>& files);
    void measureBpm (Clip& clip);
    void queueDetailedAnalysis (Clip& clip, juce::uint32 announceGeneration);
    void analyzeClips (const std::vector<juce::String>& ids);
    void finishAnalysis (juce::uint32 generation, bool applied, const juce::String& name,
                         double beforeBpm, const juce::String& beforeKey, double bpm, const juce::String& key);
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int topLevelMenuIndex, const juce::String& menuName) override;
    void menuItemSelected (int menuItemID, int topLevelMenuIndex) override;
    void removeClip (const juce::String& id);
    void removeClips (const std::vector<juce::String>& ids);
    void duplicateClips (const std::vector<juce::String>& ids);
    void cropClips (const std::vector<juce::String>& ids);
    // Edit's changes to a clip that play but are not yet in its audio: pitch, length, the
    // attack and release fades, volume, and pan. Crop writes them in.
    bool editsPending (const Clip& clip) const;
    // EQ, Drive, Dynamics, FX, or Glitch on the clip itself (not on a Mixer insert). Crop writes them in.
    bool devicesPending (const Clip& clip) const;
    void clearClips();
    void stopPreview();
    double outputLatencySeconds() const;
    double playingRegionSeconds (const Clip& clip) const;
    int playingOriginSample (const Clip& clip) const;
    void advanceMovingPlayhead (double timestampMs = -1.0);
    static double playheadPull (double sinceLastMs);
    void showPlayhead (const Clip& clip, double secondsIntoKept, bool force = false);
    void goToAddress (bool fetchMedia = false);
    // description is the page's own text for the sound, used when the link brings none.
    void fetchLink (const juce::String& url, const juce::String& description = {});
    void downloadCurrentPage();
    bool directTake() const;
    bool videoTake() const;
    juce::String videoFormat() const;
    void pushTakeMode();
    void showFind();
    void hideFind();
    void findOnPage (bool backwards);
    void goBack();
    void goForward();
    void reloadPage();
    void chooseFolder();
    void openSaveFolder();
    void applySavePath();
    void toggleRecord();
    void setRecordingUi (bool on);
    void chooseClipLength();
    void pushMaxLength();
    void pushPageVolume();
    void refreshVolumeIcons();
    void applyClipGain();
    double matchedLevel() const;
    void setMatchTrim (double outGain, bool store);
    void logPlayback (const Clip& clip, double previewRate);
    void setVolumeTarget (bool input);
    void publishInputGain();
    void publishDesktopGain();
    void requestPlayerVolume();
    void togglePageMute();
    void toggleOutputMute();
    void toggleInputMute();
    void toggleDesktopMute();
    juce::String clipLengthName() const;
    void injectCapture();
    void refreshList();
    void resetView();
    void applyPenColour();
    bool viewIsUsual();
    void applyPageCrop();
    void restorePageCrop();
    void commitPageCrop();
    void setPageCropFromDrag (int pixels);
    int maxPageCrop() const;
    juce::String pageHost() const;
    void revealBrowser();
    void showHome();
    void hideHome();
    void returnHome();
    // Show in > Browser opens the page a clip came from; Show in > Folder selects its saved file.
    void showClipPage (const juce::String& id);
    void showClipFile (const juce::String& id);
    juce::String startPageUrl() const;
    void setStartPage (const juce::String& url);
    void saveOrForgetPage();
    void showBookmarks();
    void addBookmark (const juce::String& url, const juce::String& title);
    void removeBookmark (const juce::String& url);
    void loadBookmarks();
    void storeBookmarks();
    void publishBookmarks();
    void reportBug();
    void openLogs();
    void showAbout();
    void closeAbout();
    void checkForUpdate (bool announce = false);
    void offerUpdate (const juce::String& version, const juce::String& fileUrl);
    void installUpdate();
    juce::String cleanFolderName (const juce::String& name) const;
    bool bookmarkFolderExists (const juce::String& name) const;
    juce::String createBookmarkFolder (const juce::String& name);
    juce::String renameBookmarkFolder (const juce::String& from, const juce::String& to);
    void deleteBookmarkFolder (const juce::String& name);
    void moveBookmark (const juce::String& url, const juce::String& folder);
    void updateStar();
    bool pageIsSaved (const juce::String& url) const;
    juce::String currentPageUrl() const;
    void noteLiveLocation (const juce::String& url);
    void applyLiveLocation();
    juce::File bookmarkFile() const;
    void setStatus (const juce::String& text);
    void showHint (const juce::String& text);
    void clearHint();
    bool statusUsesMark() const;
    void refreshStatusLayout();
    void placeStatusLine();
    void hintOnHover (juce::Component& component, juce::String text);
    void noteFetchProgress (double fraction);
    void updateWorkBar();
    void revealAnalysisNote();
    void refresh();
    int indexOf (const juce::String& id) const;
    ExportFormat currentFormat() const;
    void updateExportControls();

    class Theme;
    std::unique_ptr<Theme> theme;

    juce::AudioFormatManager formatManager;
    juce::AudioDeviceManager deviceManager;
    std::unique_ptr<MixerLink> mixerLink;
    juce::AudioSourcePlayer sourcePlayer;
    juce::AudioTransportSource transport;
    std::unique_ptr<juce::AudioFormatReaderSource> readerSource;
    // Saves and the like, one at a time, so two saves never pick the same file name.
    juce::ThreadPool jobs { 1 };
    // Downloads, three at once, so a long one does not hold up the others or a save.
    juce::ThreadPool downloads { 3 };
    juce::ThreadPool analysis { 1 };
    juce::uint32 analysisGeneration = 0;
    int analysisWaiting = 0;
    int analysisApplied = 0;
    int analysisBatchCount = 0;
    struct AnalysisFact
    {
        juce::String name;
        double beforeBpm = 0.0;
        juce::String beforeKey;
        double bpm = 0.0;
        juce::String key;
        bool applied = false;
    };
    std::vector<AnalysisFact> analysisFacts;
    juce::String analysisNote;
    int analysisNoteTicket = 0;
    juce::Label analysisNoteLabel;
    // Left of the loading bar: what it is waiting on, so it does not look stuck.
    juce::Label workLabel;
    // Beside the loading bar while something is being grabbed: stops every grab.
    juce::TextButton workStop { "Stop" };
    void cancelGrabs();
    // Export All is running, so the loading bar says so until its last clip is written.
    bool exportingAll = false;
    // Clip list menus open upward at the mouse, their bottom on the list's bottom edge.
    juce::PopupMenu::Options clipMenuOptions();
    // Sounds the page is downloading before it hands them over, by the page's id.
    std::map<juce::String, juce::String> pageLoads;
    juce::File outputFolder;
    juce::File workFile;
    bool choosingFolder = false;
    bool choosingDrum = false;
    bool choosingImport = false;
    bool choosingWork = false;
    bool workBusy = false;
    bool acceptWorkAutosave = false;
    bool closing = false;
    bool writingWorkSnapshot = false;
    bool workDirty = false;
    bool pendingWorkAnnounce = false;
    bool showingAutosaveStatus = false;
    juce::uint32 workAutosaveGeneration = 0;
    juce::MenuBarComponent menuBar;
    class CaptionButton : public juce::Button
    {
    public:
        enum class Kind { minimise, maximise, close };

        CaptionButton (Kind kindIn, MainComponent& ownerIn)
            : juce::Button ({}), kind (kindIn), owner (ownerIn) {}

        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    private:
        Kind kind;
        MainComponent& owner;
    };

    CaptionButton minimiseButton { CaptionButton::Kind::minimise, *this };
    CaptionButton maximiseButton { CaptionButton::Kind::maximise, *this };
    CaptionButton closeButton { CaptionButton::Kind::close, *this };
    juce::Rectangle<int> leftChrome;
    // Holds the browser's place in a Modular zone. The address bar, the folder row, and the
    // page itself are laid out over it; it draws nothing and takes no clicks.
    juce::Component browserSlot;
    // Holds the wave and the video editor while they sit in a Modular zone.
    struct Dock : public juce::Component
    {
        std::function<void()> onResize;
        void resized() override
        {
            if (onResize != nullptr)
                onResize();
        }
    };
    Dock waveDock;
    // Holds the input, output, and format rows while they sit in a Modular zone.
    Dock ioDock;
    Dock exportDock;
    // Holds the playback row while it sits in a Modular zone.
    Dock transportDock;
    // The playback row's parts laid over `transport` of their parent; empty puts them away.
    void placeTransportRow (juce::Rectangle<int> transport);
    // The input and output row, then the format row, laid over `area` of their parent.
    // What is left of the format row is returned, for the loading bar.
    // Inputs and outputs, a device: where sound comes in and goes out.
    void placeIoRows (juce::Rectangle<int> area);
    static constexpr int ioRowsHeight = 32;
    // Export, a device under it: Web / Direct and Audio / Video, then the save format, or with
    // Video picked the video's render settings.
    void placeExportRows (juce::Rectangle<int> area);
    static constexpr int exportRowsHeight = 32 * 2 + 8;
    // The wave, the video editor, or both (Video mode with Sound), laid out over `area`
    // of their parent.
    void placeWaveParts (juce::Rectangle<int> area);
    int waveSectionHeight();
    bool sectionShown (int section);
    juce::TextButton* sectionButton (int section);
    void closeSection (int section);
    bool browserInZone() const { return ! browserHidden && inZone (sectionBrowser); }
    juce::Rectangle<int> topRow;
    void windowMinimise();
    void windowMaximise();
    void windowClose();
    std::vector<Clip> clips;
    std::map<juce::String, Incoming> incoming;
    // Finishes a page take that stopped sending, so the loading bar does not stay up.
    void finishStalledTakes();
    juce::uint32 stallCheckMs = 0;
    class IconButton : public juce::DrawableButton
    {
    public:
        explicit IconButton (const juce::String& name, bool shadedPlate = false,
                             juce::BoundsToEnclose enclose = juce::BoundsToEnclose::drawableBounds)
            : juce::DrawableButton (name, juce::DrawableButton::ImageFitted, enclose), plate (shadedPlate) {}

        juce::Rectangle<float> getImageBounds() const override
        {
            const int inset = getWidth() < 28 ? 3 : 6;
            return getLocalBounds().reduced (inset).toFloat();
        }

        // Drawn in this button. DrawableButton fits a child to the image
        // area, and the moth's art sits in the middle of a larger box, so
        // that child was clipped down to an empty corner.
        void setFittedDrawables (std::unique_ptr<juce::Drawable> normalIn,
                                 std::unique_ptr<juce::Drawable> overIn)
        {
            fittedNormal = std::move (normalIn);
            fittedOver = std::move (overIn);
            repaint();
        }

        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    private:
        bool plate = false;
        std::unique_ptr<juce::Drawable> fittedNormal;
        std::unique_ptr<juce::Drawable> fittedOver;
    };

    class PaneSplitter : public juce::Component
    {
    public:
        explicit PaneSplitter (MainComponent& ownerIn);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        MainComponent& owner;
        int anchor = 0;
    };

    // One open tool section. 0 means the built-in height.
    enum
    {
        sectionTempo = 0,
        sectionTuner,
        sectionSpectrum,
        sectionEq,
        sectionFx,
        sectionGlitch,
        sectionVocoder,
        sectionComp,
        sectionLimit,
        sectionDrive,
        sectionArp,
        sectionBeat,
        sectionArrange,
        sectionMixer,
        sectionDrums,
        sectionEdit,
        sectionSeq,
        sectionSynth,
        sectionRoll,
        sectionDynamics,
        sectionSampler,
        sectionFilter,
        // The browser, in Modular mode: in a zone it is laid out over browserSlot; in the
        // middle it is the page beside the work column as always. Last, so saved zones keep
        // their numbers.
        sectionBrowser,
        // The clip list, and the wave, so they move to zones too.
        sectionClips,
        sectionWave,
        // Retired sections (Video, Photo, Record, Text, Presentation; on the backup/full-app
        // branch) keep their numbers, so saved zones and heights stay with the right section.
        retiredPreview,
        // The input, output, and save format rows.
        sectionIo,
        retiredRender,
        // The playback row: the transport, the start and end fields, and the clip's volume.
        sectionTransport,
        retiredPhoto,
        // Master (Chain, LUFS, and Scope), under the Mixer. A device, though it comes after the browser.
        sectionMaster,
        // Export: how pages are taken and what is saved, under Inputs and outputs.
        sectionExport,
        retiredRecord,
        retiredText,
        retiredPresentation,
        sectionCount
    };

    // The bottom edge of a tool section. Drag up or down to change its height.
    class SectionGrip : public juce::Component
    {
    public:
        SectionGrip (MainComponent& ownerIn, int sectionIn);
        void paint (juce::Graphics&) override;
        void mouseEnter (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

    private:
        MainComponent& owner;
        int section = 0;
        int anchorY = 0;
        int anchorHeight = 0;
        bool moved = false;
    };

    int sectionH (int section, int fallback) const;
    int sectionMin (int section) const;
    int sectionMax (int section) const;
    const char* sectionKey (int section) const;
    std::unique_ptr<SectionGrip> sectionGrip[sectionCount];
    int sectionHeight[sectionCount] {};
    int sectionLive[sectionCount] {};

    // Modular mode: the window is nine zones, three across and three down. Middle is the
    // usual workspace; a device dragged by its title bar to another zone opens there.
    enum
    {
        zoneTopLeft = 0, zoneTop, zoneTopRight,
        zoneLeft, zoneMiddle, zoneRight,
        zoneBottomLeft, zoneBottom, zoneBottomRight,
        zoneCount
    };

    // A device's title bar in Modular mode: drag it to a zone, or right-click for a list.
    class ModuleHandle : public juce::Component
    {
    public:
        ModuleHandle (MainComponent& ownerIn, int sectionIn);
        void paint (juce::Graphics&) override;
        void mouseEnter (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;

    private:
        // The browser does not fold in the middle; it is the page.
        juce::Rectangle<int> foldArea() const
        {
            return getLocalBounds().removeFromRight (22);
        }
        MainComponent& owner;
        int section = 0;
        bool dragging = false;
        bool overFold = false;
    };

    // The edge between a side zone and the middle. which: 0 left, 1 right, 2 top, 3 bottom.
    class ZoneEdge : public juce::Component
    {
    public:
        ZoneEdge (MainComponent& ownerIn, int whichIn);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

    private:
        MainComponent& owner;
        int which = 0;
        int anchor = 0;
        int anchorSize = 0;
    };

    // Drawn over the window while a device is dragged: the nine zones, the one under the mouse lit.
    class ZoneDrop : public juce::Component
    {
    public:
        explicit ZoneDrop (MainComponent& ownerIn);
        void paint (juce::Graphics&) override;
        int hovered = -1;
        int section = -1;

    private:
        MainComponent& owner;
    };

    struct ZoneViewport : public juce::Viewport
    {
        std::function<void()> onScroll;

        void visibleAreaChanged (const juce::Rectangle<int>&) override
        {
            if (onScroll != nullptr)
                onScroll();
        }
    };

    struct ZoneView
    {
        ZoneViewport view;
        juce::Component body;
    };

    bool placingZones = false;

    static constexpr int moduleHandleH = 18;
    // The middle never gets narrower than this; the side columns give way first.
    // The least the middle keeps in Modular mode; narrower, its work area scrolls sideways.
    static constexpr int middleMinWidth = 360;
    // The least a side column keeps.
    static constexpr int columnMinWidth = 160;
    bool modularMode = false;
    bool sectionFolded[sectionCount] {};
    // When each device was last opened. The newest sits at the top of the column, so a device
    // opens above the one opened before it. Kept between runs.
    int sectionOpened[sectionCount] {};
    bool sectionSeenOpen[sectionCount] {};
    bool sectionStampsReady = false;
    int sectionOpenClock = 0;
    void stampOpenedSections();
    void toggleFold (int section);
    int zoneContentHeight (int zone);
    int sectionZone[sectionCount] {};
    int zoneSize[4] { 420, 420, 300, 300 };
    // The Top and Bottom zones' widths after their sides are dragged; 0 is the window's width.
    int zoneWidth[2] { 0, 0 };
    // Their sides: Top left, Top right, Bottom left, Bottom right.
    class SideGrip;
    std::unique_ptr<SideGrip> zoneSide[4];
    std::unique_ptr<ModuleHandle> moduleHandle[sectionCount];
    std::unique_ptr<ZoneView> zoneView[zoneCount];
    std::unique_ptr<ZoneEdge> zoneEdge[4];
    std::unique_ptr<ZoneDrop> zoneDrop;

    // A right-click on blank space in a device panel or a Modular zone opens the window
    // menu (Hide, Modular mode, Reset view). Controls with their own menus keep them.
    struct DeviceBackgroundClicks : public juce::MouseListener
    {
        explicit DeviceBackgroundClicks (MainComponent& ownerIn) : owner (ownerIn) {}
        void mouseDown (const juce::MouseEvent& event) override;
        MainComponent& owner;
    };

    DeviceBackgroundClicks deviceBackgroundClicks { *this };
    bool isDeviceBackground (const juce::Component* component);
    juce::Rectangle<int> zoneArea;
    juce::Rectangle<int> zoneRect[zoneCount];
    juce::Rectangle<int> zoneEdgeRect[4];
    // The work column's up-down bar: this wide, against the window's right edge, or a Modular right column.
    static constexpr int workBarW = 17;
    int workBarRight() const { return zoneEdgeRect[1].isEmpty() ? getWidth() : zoneEdgeRect[1].getX(); }

    // Modular mode is one canvas, as tall as its tallest column, scrolled by one bar at the
    // window's right edge (modularBar). Its top, how far it is scrolled, how tall the window
    // shows it, and how tall its columns asked to be at the last layout.
    int canvasTop = 0;
    int modularScrollY = 0;
    int modularVisibleH = 0;
    int modularNeededH = 0;
    int middleNeededH = 0;
    int modularRelayouts = 0;
    juce::ScrollBar modularBar { true };
    // Over the menu row while the canvas is scrolled, so devices passing under it stay hidden.
    struct MenuBackdrop : juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colours::black);
            g.setColour (juce::Colour (0xff22282a));
            g.fillRect (0, getHeight() - 1, getWidth(), 1);
        }
    } menuBackdrop;
    void scrollModular (int pixels);
    bool inZone (int section) const { return modularMode && sectionZone[section] != zoneMiddle; }
    juce::Component* sectionPanel (int section);
    bool sectionIsOpen (int section);
    int sectionFallback (int section);
    int sectionInset (int section) const;
    int sectionPanelHeight (int section);
    juce::String sectionTitle (int section);
    juce::String zoneName (int zone) const;
    void setModularMode (bool on);
    juce::Rectangle<int> layoutZones (juce::Rectangle<int> full);
    void placeZones();
    int zoneAt (juce::Point<int> point) const;
    void moveSection (int section, int zone);
    void fitZoneToSection (int section);
    void showModuleMenu (int section);
    void dragModule (int section, juce::Point<int> point);
    void dropModule (int section, juce::Point<int> point);

    // Either edge of the work column while the browser is hidden, or of the Top or Bottom
    // zone in Modular mode (zone 0 or 1). edge is -1 on the left and 1 on the right. What
    // it sizes stays centred.
    class SideGrip : public juce::Component
    {
    public:
        SideGrip (MainComponent& ownerIn, int edgeIn, int zoneIn = -1);
        void paint (juce::Graphics&) override;
        void mouseEnter (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

    private:
        MainComponent& owner;
        int edge = 1;
        int zone = -1;
        int anchor = 0;
        int dragWidth = 0;
    };

    // Sits above the web view. That native window is painted over any control
    // inside its bounds, so the grip cannot overlap the page.
    class PageCropper : public juce::Component
    {
    public:
        explicit PageCropper (MainComponent& ownerIn);
        void paint (juce::Graphics&) override;
        void mouseEnter (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

    private:
        MainComponent& owner;
        int anchorCrop = 0;
        bool moved = false;
    };

    class WaveformStrip : public juce::Component
    {
    public:
        WaveformStrip();
        void setLive (std::vector<float> next);
        void setEditor (std::vector<float> next, int sampleCount, int start, int end, bool loop,
                        const juce::String& caption, bool keepView = false, bool showLoop = true);
        bool loopChecked() const;
        void clear();
        void setCrop (int start, int end, const juce::String& caption);
        void setPeaks (std::vector<float> next);
        // The audio behind an editor view. With it the wave is drawn per screen pixel.
        void setSource (std::shared_ptr<juce::AudioBuffer<float>> audio);
        void setView (int start, int span);
        int shownStart() const;
        int shownSpan() const;
        int sampleCount() const;
        bool isZoomed() const;
        void setPlayhead (float normalised, bool force = false);
        void setPlayheadHidden (bool hidden) { playheadHidden = hidden; }
        // How many live peaks a recording keeps: one for each screen pixel across the wave, so
        // a wide wave stays as fine as a narrow one. Never fewer than 480.
        int livePeakCount() const { return juce::jmax (480, juce::roundToInt (waveArea().getWidth() * pixelScale())); }
        // Loop lives on the transport now; the wave keeps the clip's loop for it.
        void setLoopState (bool on) { loopButton.setToggleState (on, juce::dontSendNotification); }
        // Trim: the edges drag the clip's start and end. Off keeps them where they are.
        void setTrim (bool on);
        std::function<void (bool on)> onTrim;

        std::function<void (int start, int end)> onCrop;
        std::function<void()> onCropFinished;
        std::function<void (bool loop)> onLoop;
        std::function<void (bool fades)> onFadeView;
        // The Mono tick, left of Fade: the clip plays and exports in mono.
        std::function<void (bool mono)> onMono;
        void setMono (bool on, bool enabled)
        {
            monoButton.setToggleState (on, juce::dontSendNotification);
            monoButton.setEnabled (enabled);
        }
        std::function<void (int fadeIn, int fadeOut)> onFades;
        std::function<void()> onFadeFinished;
        void setFades (int fadeInSamples, int fadeOutSamples);
        std::function<void (int sample)> onSeek;
        std::function<int (const juce::MouseEvent&)> onGesture;
        std::function<int (const juce::ModifierKeys&, float wheelUp)> onWheel;
        std::function<void (int sample, bool inward)> onZoom;
        std::function<void (int sampleDelta)> onPan;
        std::function<bool()> onZoomHeld;
        // A right-click on the wave: the menu to hide parts of the work column.
        std::function<void()> onMenu;
        // Slice markers (the Sampler's Slice), as sample positions: drag one to move it,
        // double-click the wave to add one, right-click one to remove it. The first stays put.
        void setSlices (std::vector<int> next);
        std::function<void (std::vector<int>)> onSlices;

        void paint (juce::Graphics&) override;
        void resized() override;
        juce::MouseCursor getMouseCursor() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    private:
        juce::Rectangle<float> waveArea() const;
        // The marker under x (not the first), or -1.
        int sliceAt (float x) const;
        void paintSlices (juce::Graphics& g) const;
        std::vector<int> slices;
        int sliceDragged = -1;
        void paintPlayhead (juce::Graphics& g, juce::Rectangle<float> area) const;
        float sampleToX (int sample) const;
        int xToSample (float x) const;
        int xToSampleRaw (float x) const;
        float edgeX (int sample, bool start) const;
        int handleAt (float x) const;
        void paintWave (juce::Graphics& g);
        bool playheadLocalX (float& x) const;
        juce::Rectangle<int> playheadRepaint (int deviceX) const;
        void touchWave();
        float pixelScale() const;
        juce::Point<float> pixelOrigin() const;
        bool paintDetail (juce::Graphics& g, juce::Rectangle<float> area);

        std::vector<float> peaks;
        std::shared_ptr<juce::AudioBuffer<float>> source;
        std::vector<float> columnLow, columnHigh;
        const juce::AudioBuffer<float>* columnAudio = nullptr;
        int columnStart = -1;
        int columnSpan = -1;
        int columnCount = -1;
        bool editor = false;
        int numSamples = 0;
        int viewStart = 0;
        int viewSpan = 0;
        int cropStart = 0;
        int cropEnd = 0;
        int fadeIn = 0;
        int fadeOut = 0;
        bool fadeView = false;
        float playhead = -1.0f;
        // Hide > Playhead: the moving line is not drawn.
        bool playheadHidden = false;
        int playheadDeviceX = -1;
        // Where the line is, in screen pixels, between pixels too, so it glides.
        float playheadDevice = -1.0f;
        juce::Image waveImage;
        float waveImageScale = 1.0f;
        bool waveImageDirty = true;
        int drag = 0;
        bool cropDragged = false;
        float panX = 0.0f;
        float wheelCarry = 0.0f;
        juce::String caption;
        juce::ToggleButton fadeButton { "Fade" };
        juce::ToggleButton loopButton { "Loop" };
        juce::ToggleButton monoButton { "Mono" };
        juce::ToggleButton trimButton { "Trim" };
        bool loopShown = false;
        bool trimOn = true;
        // With no clip the ticks still show, greyed, so the strip looks the same.
        void showIdleTicks();
    };

    std::shared_ptr<juce::FileChooser> chooser;
    WaveformStrip waveform;
    int waveformHeight = 152;

    // Trim: the wave's edges drag a clip's start and end.
    bool trimEdges = true;
    void setTrimEdges (bool on);
    // The audio tools always show. Video and Photo once hid them; the layout still asks.
    bool audioHidden() const { return false; }
    // At the right of the menu bar: the device buttons, the clip list, Inputs and outputs,
    // Export, Modular, and the Browser.
    IconTick devicesTick { "Devices", "sliders-horizontal.svg", false };
    IconTick clipsTick { "Clips", "paperclip.svg", false };
    IconTick ioTick { "Inputs and outputs", "cable.svg", false };
    IconTick exportTick { "Export", "share.svg", false };
    IconTick modularTick { "Modular", "layout-dashboard.svg", false };
    IconTick browserTick { "Browser", "globe.svg", false };

public:
    // AI control (AiControl.cpp): Options > AI control (MCP). The window's page reads and sets these.
    void showAiControl();
    bool aiControlOn() const;
    int aiControlPort() const;
    juce::String aiControlKey();
    void newAiControlKey();
    void setAiControlPort (int port);
    juce::String aiControlSetupCommand();
    juce::String aiControlStatus() const;
    void setAiControl (bool on);
    void setupAiControl();
    std::unique_ptr<juce::DocumentWindow> aiWindow;

private:
    std::vector<McpServer::Tool> aiControlTools();
    std::unique_ptr<McpServer> mcp;
    juce::String aiControlError;
    void setupModeTicks();
    // The menu bar ticks follow what is shown.
    void syncModeTicks();
    // The menu row's ticks, Trim, and Loop (Modes.cpp).
    void setupModes();
    // A video file's sound comes in as a clip; the video file itself stays where it is.
    void importVideoFiles (const juce::Array<juce::File>& files);
    int playingRow = -1;
    // Puts a clip into the list at a row. The clip that is playing keeps its place: its row
    // moves down with it, so a new take does not hand the player another clip.
    void insertClip (int at, Clip clip);
    int playingOrigin = 0;
    int playingLength = 0;
    juce::String recordingId;
    bool recording = false;
    bool alive = true;
    bool layingOut = false;
    bool fileDragActive = false;
    bool splitterHeld = false;
    bool applyBrowserGrowth = false;
    bool homeOpen = false;
    bool browserReady = false;
    int layoutGeneration = 0;
    // Wide enough for both tool rows, so Looper and Filter show after Reset view.
    // 0: the work column takes three fifths of the width beside the browser, and at least
    // workColumnLeast. A drag of the splitter sets it in pixels.
    static constexpr int defaultClipListWidth = 0;
    static constexpr int workColumnLeast = 692;
    int clipListWidth = defaultClipListWidth;
    // The work column's width as last laid out beside the browser, where a splitter drag starts.
    int listWidthShown = 0;
    int focusWidth = 0;
    int focusShown = 0;
    juce::Rectangle<int> focusColumn;
    int pageCrop = 0;
    int pageCropGeneration = 0;

    struct PageLink
    {
        juce::String url;
        juce::String title;
        juce::String folder;
    };

    std::vector<PageLink> bookmarks;
    std::vector<juce::String> bookmarkFolders;
    juce::String openBookmarkFolder;
    juce::Component::SafePointer<juce::CallOutBox> bookmarkPop;
    juce::String renamingId;
    int renamingColumn = 0;
    juce::String pendingRenameId;
    int pendingRenameColumn = 0;
    juce::String renameDraft;
    juce::Component::SafePointer<juce::TextEditor> nameEditor;

    std::unique_ptr<BugBrowser> browser;
    std::unique_ptr<juce::Component> homePanel;
    class FindField : public juce::TextEditor
    {
    public:
        std::function<void()> onNext;
        std::function<void()> onPrevious;
        std::function<void()> onDismiss;
        // Find's own key, pressed again in the box, selects what is typed.
        std::function<bool (const juce::KeyPress&)> isFindKey;
        bool keyPressed (const juce::KeyPress& key) override;
    };

    // Long addresses stay parked at the left, so https:// does not slide away
    // when a page loads. Editing still follows the caret until focus leaves.
    class AddressField : public juce::TextEditor
    {
    public:
        void showFromStart()
        {
            if (getCaretPosition() != 0)
                setCaretPosition (0);
            else
                scrollEditorToPositionCaret (0, 0);
        }

        void focusLost (juce::Component::FocusChangeType cause) override
        {
            juce::TextEditor::focusLost (cause);
            showFromStart();

            if (onFocusLeft != nullptr)
                onFocusLeft();
        }

        std::function<void()> onFocusLeft;
    };

    // A plain label ignores clicks. This one opens Home.
    class Wordmark : public juce::Label
    {
    public:
        explicit Wordmark (const juce::String& name = appTitle()) : juce::Label ({}, name)
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setInterceptsMouseClicks (true, false);
        }

        std::function<void()> onClick;

        void mouseUp (const juce::MouseEvent& event) override
        {
            if (onClick != nullptr && event.mouseWasClicked() && ! event.mods.isPopupMenu())
                onClick();
        }

        void mouseEnter (const juce::MouseEvent&) override
        {
            setColour (juce::Label::textColourId, juce::Colours::white);
        }

        void mouseExit (const juce::MouseEvent&) override
        {
            setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
        }

        void paint (juce::Graphics& g) override
        {
            const auto text = getText();

            if (! text.contains ("\n"))
            {
                g.setColour (findColour (juce::Label::textColourId));
                g.setFont (getFont());
                g.drawText (text, getLocalBounds(), juce::Justification::centredLeft, false);
                return;
            }

            // A newline still draws one word per row. The live title is one line.
            g.setColour (findColour (juce::Label::textColourId));
            g.setFont (getFont());
            auto lines = juce::StringArray::fromLines (text);
            auto area = getBorderSize().subtractedFrom (getLocalBounds());
            const int rowH = juce::jmax (1, area.getHeight() / juce::jmax (1, lines.size()));

            for (auto& line : lines)
                g.drawFittedText (line, area.removeFromTop (rowH), juce::Justification::centredLeft, 1);
        }
    };

    AddressField address;
    juce::String pendingLiveUrl;
    bool findOpen = false;
    FindField findBox;
    juce::TextButton findPrev { "Previous" };
    juce::TextButton findNext { "Next" };
    juce::TextButton findClose { "Close" };
    IconButton mothButton { "Home" };
    Wordmark logoWord;
    Wordmark appName { appTitle() };
    IconButton backButton { "Back" };
    IconButton forwardButton { "Forward" };
    IconButton refreshButton { "Refresh" };
    IconButton starButton { "Save page" };
    IconButton menuButton { "Saved pages" };

    class PlaybackCombo : public juce::ComboBox
    {
    public:
        std::function<void()> onBeforeShow;
        std::function<void(juce::PopupMenu&)> fillMenu;
        std::function<bool(int result)> handleResult;

        void showPopup() override
        {
            if (onBeforeShow)
                onBeforeShow();

            if (! fillMenu)
            {
                juce::ComboBox::showPopup();
                return;
            }

            if (! isEnabled())
                return;

            juce::PopupMenu menu;
            fillMenu (menu);
            juce::Label dummy;
            auto& lf = getLookAndFeel();
            menu.setLookAndFeel (&lf);
            menu.showMenuAsync (lf.getOptionsForComboBoxPopupMenu (*this, dummy),
                                [safe = juce::Component::SafePointer<PlaybackCombo> (this)] (int result)
                                {
                                    if (safe == nullptr)
                                        return;

                                    safe->hidePopup();

                                    if (result == 0)
                                        return;

                                    if (safe->handleResult && safe->handleResult (result))
                                        return;

                                    safe->setSelectedId (result);
                                });
        }
    };

    void wireInputMenu (PlaybackCombo& box);
    void fillInputBox (juce::ComboBox& box);
    void fillInputPopup (juce::ComboBox& box, juce::PopupMenu& menu);
    bool handleInputPopupResult (int result);
    juce::String inputMenuLabel (const juce::String& deviceName, bool selected) const;

    friend class DesktopLoopback;

    class DeviceOutput : public juce::AudioIODeviceCallback
    {
    public:
        void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                               int numInputChannels,
                                               float* const* outputChannelData,
                                               int numOutputChannels,
                                               int numSamples,
                                               const juce::AudioIODeviceCallbackContext& context) override;
        void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
        void audioDeviceStopped() override;

        MainComponent* owner = nullptr;
    };

    DeviceOutput deviceOutput;

    class InputTap : public juce::AudioIODeviceCallback
    {
    public:
        InputTap() : fifo (192000), desktopFifo (192000)
        {
            ring.setSize (2, 192000);
            desktopRing.setSize (2, 192000);
            mixScratch.setSize (2, 8192);
            deskBlock.setSize (2, 48000);
        }

        void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                               int numInputChannels,
                                               float* const* outputChannelData,
                                               int numOutputChannels,
                                               int numSamples,
                                               const juce::AudioIODeviceCallbackContext& context) override;
        void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
        void audioDeviceStopped() override;
        void push (const float* const* inputChannelData, int numInputChannels, int numSamples);
        void pushDesktop (const float* const* inputChannelData, int numInputChannels, int numSamples);
        void pushDesktopInput (const float* const* inputChannelData, int numInputChannels, int numSamples);
        void raiseLine (float value);
        void raiseDesk (float value);
        float takeLine();
        float takeDesk();
        void prepareDesktopMix (double micRate);
        void clearDesktopMix();

        juce::AbstractFifo fifo;
        juce::AudioBuffer<float> ring;
        std::atomic<bool> active { false };
        std::atomic<bool> paused { false };
        std::atomic<bool> resample { false };
        std::atomic<bool> ignoreGain { false };
        std::atomic<float> gain { 1.0f };
        std::atomic<float> deskGain { 1.0f };
        std::atomic<float> linePeak { 0.0f };
        std::atomic<float> deskPeak { 0.0f };
        ChannelMeter lineMeter;
        ChannelMeter deskMeter;
        std::atomic<int> channels { 1 };
        std::atomic<bool> mixDesktop { false };
        std::atomic<double> deviceRate { 48000.0 };
        std::atomic<double> desktopRate { 0.0 };

    private:
        void writeRing (const float* const* inputChannelData, int numInputChannels, int numSamples, float forcedGain);
        void pushMixed (const float* const* inputChannelData, int numInputChannels, int numSamples);
        void addDesktop (juce::AudioBuffer<float>& dest, int numSamples);

        juce::AbstractFifo desktopFifo;
        juce::AudioBuffer<float> desktopRing;
        juce::AudioBuffer<float> mixScratch;
        juce::AudioBuffer<float> deskBlock;
        double desktopPhase = 0.0;
    };

    juce::ComboBox formatBox;
    juce::ComboBox depthBox;
    juce::ToggleButton matchPageButton { "Match browser volume" };
    bool matchPageVolume = false;
    float mediaOwnGain = 1.0f;
    bool mediaOwnLive = false;
    juce::ComboBox rateBox;
    PlaybackCombo playbackBox;
    bool updatingPlayback = false;
    PlaybackCombo sourceBox;
    bool updatingSource = false;
    bool recordDesktopAudio = false;
    juce::String preferredInput;

    // An ASIO driver is one device. These are its channel pairs, or another
    // connected interface when device is set.
    struct AsioChoice
    {
        juce::String label;
        juce::String device;
        int start = 0;
        int count = 0;
    };

    std::vector<AsioChoice> outputChoices;
    std::vector<AsioChoice> inputChoices;
    friend class ::AudioSettingsPanel;
    friend class ::AudioSettingsWindow;
    friend class ::HotkeysPanel;
    friend class ::HotkeysWindow;
    friend class ::AboutWindow;
    friend class ::MetadataPanel;
    friend class ::MetadataWindow;
    friend class ::MidiPanel;
    friend class ::MidiWindow;
    friend class ::MidiCatch;
    ::AudioSettingsPanel* audioSettingsPanel = nullptr;
    std::unique_ptr<::AudioSettingsWindow> audioSettingsWindow;
    ::HotkeysPanel* hotkeysPanel = nullptr;
    std::unique_ptr<::HotkeysWindow> hotkeysWindow;
    std::unique_ptr<juce::DocumentWindow> colorsWindow;
    ::MidiPanel* midiPanel = nullptr;
    std::unique_ptr<::MidiWindow> midiWindow;
    std::unique_ptr<::AboutWindow> aboutWindow;
    std::unique_ptr<::MetadataWindow> metadataWindow;
    juce::String waveZoomInKey { "command+wheelup" };
    juce::String waveZoomOutKey { "command+wheeldown" };
    juce::String wavePanKey { "middle" };

    struct ClipMemento
    {
        juce::String id;
        juce::String name;
        bool nameEdited = false;
        juce::String description;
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
        juce::String fxExtra;
        int glitchKind = 0;
        float glitchA = 0.2f;
        float glitchB = 0.7f;
        float glitchC = 0.3f;
        int glitchStyle = 0;
        int glitchFilter = 0;
        float glitchTone = 0.7f;
        float glitchMix = 1.0f;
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
        juce::String kind;
        bool kindEdited = false;
        bool loop = false;
        int cropStart = 0;
        int cropEnd = -1;
        int fadeIn = 0;
        int fadeOut = 0;
        int pitch = 0;
        float fine = 0.0f;
        float editVolume = 1.0f;
        float editAttack = 0.0f;
        float editDecay = 0.0f;
        float editSustain = 1.0f;
        float editRelease = 0.0f;
        float editLength = 1.0f;
        float editLow = 0.0f;
        float editHigh = 0.0f;
        float editPan = 0.0f;
        float editWidth = 1.0f;
        bool editReverse = false;
        bool editOff = false;
        juce::String editStash;
        double seconds = 0.0;
        juce::String lengthText;
        juce::String rateText;
        juce::String bitText;
        double bpm = 0.0;
        bool bpmEdited = false;
        juce::String key;
        bool keyEdited = false;
        bool analysisDetailed = false;
        std::vector<FileTag> fileTags;
        std::shared_ptr<juce::AudioBuffer<float>> audio;
        std::shared_ptr<juce::MemoryBlock> originalMp3;
    };

    ClipMemento mementoOf (const Clip&) const;
    bool sameClipEdit (const ClipMemento&, const Clip&) const;
    void armClipHistory (const Clip&);
    void commitClipHistory (const Clip&);
    void flushClipHistory();
    void restoreClip (Clip&, const ClipMemento&);
    void showRestoredClip (int row, bool restartPlayback, const juce::String& statusText);
    struct WorkEdit
    {
        enum class Kind { clip, drums, keys };
        Kind kind = Kind::clip;
        ClipMemento clip;
        DrumRack::Snapshot drums;
        KeyboardSynth::Snapshot keys;
    };
    void pushWork (WorkEdit record);
    std::vector<WorkEdit> undoStack;
    std::vector<WorkEdit> redoStack;
    ClipMemento historyBefore;
    bool historyArmed = false;
    bool applyingHistory = false;
    bool drumWaveEdit = false;
    juce::String waveformClipId;
    int wavePad = -1;
    int wavePadSamples = 0;
    double wavePadRate = 0.0;
    void showPadWaveform();
    void applyWaveFades (int fadeInSamples, int fadeOutSamples);
    void pushClipFades();
    void pushClipEditGain();
    void pushClipPan();
    juce::String trimClipId;
    bool updatingTrim = false;
    bool inputRecording = false;
    bool inputPaused = false;
    bool inputFinishing = false;
    bool inputTapAdded = false;
    bool desktopCapture = false;
    std::unique_ptr<DesktopLoopback> desktopLoopback;
    bool pausedPlayback = false;
    bool spacePlayHeld = false;
    bool selectionKeepsPlayback = false;
    bool selectionKeepsPad = false;
    bool playheadClock = false;
    bool playheadDraining = false;
    bool playheadWrapping = false;
    double playheadFrom = 0.0;
    double playheadFromMs = 0.0;
    double playheadShown = -1.0;
    double playheadUiMs = 0.0;
    // The clock the line follows, locked to the audio side's stamps (see advanceMovingPlayhead),
    // and the last place it was drawn, before any loop wrap, so it never steps back.
    double playheadLockPos = 0.0;
    double playheadLockMs = 0.0;
    double playheadStampMs = 0.0;
    double playheadDrawn = -1.0;
    double samplerLockPos = 0.0;
    double samplerLockMs = 0.0;
    double samplerStampMs = 0.0;
    double samplerDrawn = -1.0;
    double playheadSpeed = 1.0;
    double playheadLag = 0.0;
    double playingPitchRatio = 1.0;
    void beginClipPitchEdit();
    void setClipPitch (int semis);
    void commitClipPitchEdit();
    void commitSampleEdit();
    void applySampleEdit (DrumRack::SampleEdit edit);
    void retunePlayingClip();
    // The playing clip's Edit envelope to the audio side.
    void pushClipEnvelope();
    double playheadReported = -1.0;
    double playheadVBlankMs = 0.0;
    juce::VBlankAttachment playheadVBlank;
    juce::String inputTakeId;
    double inputRate = 0.0;
    int inputChannels = 0;
    int inputSamples = 0;
    InputTap inputTap;
    juce::Label lengthLabel { {}, "Max seconds" };
    juce::TextEditor lengthBox;
    juce::TextEditor startBox;
    juce::TextEditor endBox;
    double clipLengthLimit = 0.0;
    IconButton folderButton { "Set save folder" };
    IconButton openFolderButton { "Open folder" };
    juce::TextEditor savePath;
    juce::ComboBox takeModeBox;
    juce::ComboBox takeKindBox;
    juce::ComboBox videoFormatBox;
    IconButton downloadButton { "Download" };
    IconButton pageVolumeButton { "Page volume", false, juce::BoundsToEnclose::contentBounds };
    juce::Label pageVolumePercent;
    bool pageVolumePercentLive = false;
    int pageVolumePercentTicket = 0;
    void placePageVolume();
    void armPageVolumePercentHide();
    double pageVolumeHeld = 1.0;
    bool pageMuted = false;
    juce::String pageVolumeIcon;
    bool updatingTake = false;
    juce::String directPendingUrl;
    IconButton skipBackButton { "Rewind" };
    IconButton playButton { "Play" };
    IconButton pauseButton { "Pause" };
    IconButton recordButton { "Record" };
    IconButton stopButton { "Stop" };
    // Loop, next to Record: the picked clip, or in Video mode the video, plays over and over.
    IconButton loopTransportButton { "Loop" };
    void loopTransportClicked();
    void syncLoopButton();
    class TempoPanel : public juce::Component
    {
    public:
        TempoPanel() { setOpaque (true); }
        void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }
    };

    TempoPanel tempoPanel;
    juce::TextButton tempoButton { "Tempo" };
    bool tempoOpen = false;

    // Type a tempo, or drag up and down. Up is faster. Each pixel is 0.1 BPM.
    class TempoBox : public juce::TextEditor
    {
    public:
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

        std::function<void (double bpm, bool store)> onScrub;
        double shown = 120.0;

    private:
        bool dragged = false;
        double origin = 120.0;
    };

    TempoBox tempoBox;
    juce::TextEditor beatsBox;
    juce::TextEditor unitBox;
    juce::Label meterSlash { {}, "/" };
    int meterBeats = 4;
    int meterUnit = 4;
    int gridDivision = 16;
    int rollGridDivision = 16;

    // Ableton-style rotary. Drag up or down to change the click level.
    // A click without a drag turns the metronome on or off.
    class MetronomeKnob : public juce::Component,
                          public MidiMappable
    {
    public:
        KnobHand knobHand { *this };
        float midiValue() const override { return level; }
        void midiBegin() override {}
        void midiMove (float normalised) override { setLevel (normalised); if (onLevel) onLevel (level); }
        void midiEnd() override { if (onCommit) onCommit(); }
        void setOn (bool next);
        void setLevel (float next);
        bool isOn() const { return on; }
        float getLevel() const { return level; }

        std::function<void (bool)> onToggle;
        std::function<void (float)> onLevel;
        std::function<void()> onCommit;

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        bool on = false;
        float level = 0.46f;
        float dragOrigin = 0.46f;
        bool dragged = false;
        bool doubled = false;
        bool toggled = false;
        juce::uint32 lastClick = 0;
    };

    class TapButton : public juce::TextButton
    {
    public:
        TapButton() : juce::TextButton ("Tap") {}

        std::function<void (bool)> onPressed;

        void mouseDown (const juce::MouseEvent& event) override
        {
            rightClick = event.mods.isPopupMenu();
            juce::TextButton::mouseDown (event);
        }

        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

        void clicked (const juce::ModifierKeys&) override
        {
            if (onPressed)
                onPressed (rightClick);
        }

    private:
        bool rightClick = false;
    };

    MetronomeKnob metronomeKnob;
    TapButton tapButton;

    class TunerPanel : public juce::Component,
                       private juce::Timer
    {
    public:
        TunerPanel();
        void setReading (const juce::String& note, int centsOff, const juce::String& keyName, double midi);
        void parkAtA();

        juce::ComboBox pitchBox;
        // What the tuner listens to. Auto follows whatever instrument is playing, else the clip.
        juce::ComboBox sourceBox;
        // -1 is Auto; otherwise a LiveTaps source (0 is the clip).
        int chosenSource() const { return sourceBox.getSelectedId() <= 1 ? -1 : sourceBox.getSelectedId() - 2; }
        // Tuner reads the selected clip. Auto-Tune tunes the microphone live.
        juce::TextButton tunerMode { "Tuner" };
        juce::TextButton autoMode { "Auto-Tune" };
        // On/Off: off, it stops listening and shows nothing; its settings stay.
        juce::TextButton powerButton { "On" };
        bool isOn() const { return powerButton.getToggleState(); }
        void setPower (bool on)
        {
            powerButton.setToggleState (on, juce::dontSendNotification);
            powerButton.setButtonText (on ? "On" : "Off");
        }
        std::function<void (bool)> onPower;
        void setAutoPage (juce::Component* page, bool shown);
        bool showsAuto() const { return autoShown; }

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void timerCallback() override;

        juce::Component* autoPage = nullptr;
        bool autoShown = false;
        juce::Label pitchCaption;
        juce::Label keyReadout;
        juce::String note { "A4" };
        int latchedNote = 69;
        double smoothedCents = 0.0;
        double targetCents = 0.0;
        bool havePitch = false;
        int misses = 0;
        int pendingNote = -1;
        int pendingFrames = 0;
    };

    TunerPanel tunerPanel;
    juce::TextButton tuneButton { "Tuner" };
    bool tunerOpen = false;
    double tunerFollowMs = 0.0;
    juce::String tunerClipId;
    juce::String tunerKey;
    // What the key was worked out for (clip, kept region, A, audio), so it is found once,
    // on the analysis thread, even when it comes out blank. The live key is found there too.
    juce::String tunerKeyTag;
    int tunerKeyGeneration = 0;
    bool tunerKeyBusy = false;
    // Live tuner: the source heard last, recent samples for the key, and when the key was last read.
    int tunerLiveSource = -1;
    std::vector<float> tunerHistory;
    int tunerHistoryAt = 0;
    int tunerHistoryFill = 0;
    juce::uint32 tunerSeen = 0;
    int tunerKeyTicks = 0;
    int tunerQuietTicks = 0;
    int resolveTunerSource();
    double tunerHeldMs = 0.0;
    juce::uint32 tunerMicWritten = 0;
    // The tuner or the live spectrum listens to the microphone.
    bool analysisWantsMic() const;
    bool analysisMicArmed = false;
    void tickTuner();
    void refreshTunerMic();
    bool updatingConcert = false;
    int concertA = 440;

    // Log-frequency spectrum of the selected clip. The curve is relative to
    // the strongest frequency. The peak names the note of that frequency,
    // and the cursor reads the note and frequency under it.
    class SpectrumPanel : public juce::Component
    {
    public:
        SpectrumPanel();
        void setReading (const std::vector<float>& db, double lowHz, double highHz, double peak, bool ok);
        void setConcert (int hz);
        // Live mode shows what is playing now, from the chosen source, in dB below full scale.
        bool isLive() const { return live; }
        int liveSource() const { return juce::jmax (0, sourceBox.getSelectedId() - 1); }
        void setLive (const std::vector<float>& shownDb, const std::vector<float>& peakDb);
        std::function<void()> onModeChange;
        // On/Off: off, it stops listening and shows nothing; its settings stay.
        juce::TextButton powerButton { "On" };
        bool isOn() const { return powerButton.getToggleState(); }
        void setPower (bool on)
        {
            powerButton.setToggleState (on, juce::dontSendNotification);
            powerButton.setButtonText (on ? "On" : "Off");
        }
        std::function<void (bool)> onPower;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;

    private:
        void chooseLive (bool on);
        juce::TextButton clipMode { "Clip" };
        juce::TextButton liveMode { "Live" };
        juce::ComboBox sourceBox;
        bool live = false;
        std::vector<float> liveShown;
        std::vector<float> livePeak;

        juce::Rectangle<float> plotBounds() const;
        double hzForX (float x) const;
        int columnForX (float x) const;

        std::vector<float> columns;
        double lowHz = 20.0;
        double highHz = 20000.0;
        double peakHz = 0.0;
        int concertPitch = 440;
        bool haveSpectrum = false;
        bool hovering = false;
        float hoverX = 0.0f;
    };

    // The top waveform shows the Sampler's sample while the Sampler is open,
    // and its crop start moves the Sampler's start point.
    bool waveSampler = false;
    bool samplerWaveApplying = false;
    std::shared_ptr<juce::AudioBuffer<float>> samplerShownAudio;
    float samplerShownStart = -1.0f;
    float samplerShownEnd = -1.0f;
    std::vector<float> samplerPeaks;
    std::shared_ptr<juce::AudioBuffer<float>> samplerPeaksFor;
    // The audio the waveform shows when it is not a clip (a pad or the Sampler), for zoomed peaks.
    std::shared_ptr<juce::AudioBuffer<float>> waveAltAudio;
    void showSamplerWaveform();
    // The top waveform shows the Looper's beat while the Looper is open and has one,
    // and Play, Pause, Stop, and the playhead follow it.
    bool waveBeat = false;
    void showBeatWaveform();
    // Play, Pause, Stop, and back act on the pad or the beat when the wave shows it.
    bool transportOnPad (int action);
    float shownPadHead = -1.0f;
    // Loop on a pad's wave: Play plays the pad again each time it ends, until Stop.
    bool padLoopOn = false;
    bool padLooping = false;
    int padLoopPad = -1;
    double padLoopTriggerMs = 0.0;
    float shownBeatHead = -1.0f;
    float shownSamplerHead = -1.0f;
    SpectrumPanel spectrumPanel;
    // Live analysis for the spectrum, the EQ, and the tuner, about 30 times a second.
    LiveTicker liveTicker;
    LiveSpectrumSmoother spectrumSmooth;
    LiveSpectrumSmoother eqSmooth;
    juce::uint32 spectrumWritten = 0;
    std::vector<float> eqStaticSpectrum;
    juce::String eqStaticId;
    void tickLive();
    juce::TextButton spectrumButton { "Spectrum" };
    bool spectrumOpen = false;

    // Shared circular knob. Drag up or down. Double-click resets. Scrolling does not change it.
    class CompKnob : public juce::Component,
                     public juce::SettableTooltipClient,
                     public MidiMappable
    {
    public:
        KnobHand knobHand { *this };
        CompKnob();
        float midiValue() const override { return (value - minimum) / juce::jmax (0.0001f, maximum - minimum); }
        void midiBegin() override { if (onBegin) onBegin(); }
        void midiMove (float normalised) override { setValue (minimum + juce::jlimit (0.0f, 1.0f, normalised) * (maximum - minimum), true); }
        void midiEnd() override { if (onCommit) onCommit(); }
        void setNameText (const juce::String& text);
        void setRange (float minValue, float maxValue, float wheelStep, float resetValue);
        void setSnap (float step);
        void setStepped (bool on);
        void setValue (float shown, bool notify);
        float getValue() const { return value; }

        std::function<void (float)> onChange;
        std::function<void()> onBegin;
        std::function<void()> onCommit;
        std::function<juce::String (float)> format;

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        juce::String nameText;
        float minimum = 0.0f;
        float maximum = 1.0f;
        float wheelStep = 0.1f;
        float snap = 0.0f;
        float reset = 0.0f;
        float value = 0.0f;
        float origin = 0.0f;
        bool adjusting = false;
        bool doubled = false;
        bool stepped = false;
        juce::uint32 lastClick = 0;
    };

    // EQ for the selected clip. A numbered button turns one filter on.
    // Only an enabled filter draws a dot.
    class ClipChip : public juce::Component,
                     public juce::DragAndDropTarget,
                     public juce::SettableTooltipClient
    {
    public:
        std::function<void (const juce::String&)> onDrop;
        std::function<void (const juce::String&)> onPick;
        std::function<void()> onClick;

        void setClipName (const juce::String& name)
        {
            if (name == clipName && caption == name)
                return;

            clipName = name;
            caption = name;
            repaint();
        }

        void setMenu (const juce::StringArray& ids, const juce::StringArray& labels,
                      const juce::String& selected, const juce::String& captionIn)
        {
            menuIds = ids;
            menuLabels = labels;
            menuSelected = selected;
            caption = captionIn;
            clipName = captionIn;
            repaint();
        }

        void setLit (bool on)
        {
            if (lit == on)
                return;

            lit = on;
            repaint();
        }

        bool isLit() const { return lit; }

        void paint (juce::Graphics& g) override
        {
            auto bounds = getLocalBounds().toFloat().reduced (1.0f, 1.0f);
            g.setColour (juce::Colour (0xff0c0c0c));
            g.fillRoundedRectangle (bounds, 6.0f);
            g.setColour (lit ? juce::Colour (0xffe7e9ea)
                             : isMouseOver (true) ? juce::Colour (0xff9197a1)
                                                  : juce::Colour (0xff6e7681));
            g.drawRoundedRectangle (bounds, 6.0f, 1.0f);
            const auto label = caption.isNotEmpty() ? caption : juce::String ("Clip");
            g.setColour (label == "Clip" ? juce::Colour (0xff9197a1) : juce::Colour (0xffe7e9ea));
            g.setFont (juce::FontOptions (12.0f));
            auto words = bounds.reduced (8.0f, 1.0f);
            words.removeFromRight (14.0f);
            g.drawFittedText (label, words.getSmallestIntegerContainer(),
                              juce::Justification::centredLeft, 1, 1.0f);
            juce::Path mark;
            const float x = bounds.getRight() - 14.0f;
            const float y = bounds.getCentreY();
            mark.startNewSubPath (x, y - 2.0f);
            mark.lineTo (x + 4.0f, y + 2.0f);
            mark.lineTo (x + 8.0f, y - 2.0f);
            g.setColour (lit ? juce::Colour (0xffe7e9ea)
                             : isMouseOver (true) ? juce::Colour (0xff9197a1)
                                                  : juce::Colour (0xff6e7681));
            g.strokePath (mark, juce::PathStrokeType (1.2f));
        }

        bool isInterestedInDragSource (const SourceDetails& details) override
        {
            return details.description.toString().startsWith ("clip:");
        }

        void itemDropped (const SourceDetails& details) override
        {
            if (onDrop)
                onDrop (details.description.toString().fromFirstOccurrenceOf ("clip:", false, false));
        }

        void mouseUp (const juce::MouseEvent& event) override
        {
            if (! event.mouseWasClicked() || event.mods.isPopupMenu())
                return;

            if (menuIds.isEmpty())
            {
                if (onClick)
                    onClick();

                return;
            }

            juce::PopupMenu menu;
            menu.setLookAndFeel (&getLookAndFeel());

            for (int index = 0; index < menuIds.size(); ++index)
            {
                if (menuIds[index] == "|")
                    menu.addSeparator();
                else
                    menu.addItem (index + 1, index < menuLabels.size() ? menuLabels[index] : menuIds[index],
                                  true, menuIds[index] == menuSelected);
            }

            const auto ids = menuIds;
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                                         .withMinimumWidth (getWidth()),
                                [this, ids] (int result)
                                {
                                    if (result <= 0 || onPick == nullptr)
                                        return;

                                    const int index = result - 1;

                                    if (index < 0 || index >= ids.size() || ids[index] == "|")
                                        return;

                                    onPick (ids[index]);
                                });
        }

    private:
        juce::String clipName;
        juce::String caption;
        juce::StringArray menuIds;
        juce::StringArray menuLabels;
        juce::String menuSelected;
        bool lit = false;
    };

    class EqPanel : public juce::Component
    {
    public:
        EqPanel();
        void setReading (float lowHz, float highHz, int curve, bool enabled, bool on);
        void setPoints (const EqSettings& settings, bool enabled);
        EqSettings points() const;
        double lowCut() const;
        double highCut() const;
        int curve() const;
        bool isOn() const;
        // Devices off: turns this off as its own Off button would; its settings stay.
        void switchOff() { if (isOn() && masterButton.isEnabled()) togglePoints(); }
        // An analyzer behind the curve: 20 Hz to 20 kHz on the same log scale, in dB below full scale.
        // live is false when the clip is not playing and the columns are its averaged spectrum.
        void setAnalyzer (const std::vector<float>& db, bool live);
        void setClipName (const juce::String& name) { clipChip.setClipName (name); }
        void setTargetMenu (const juce::StringArray& ids, const juce::StringArray& labels,
                            const juce::String& selected, const juce::String& caption, bool pinned)
        {
            clipChip.setMenu (ids, labels, selected, caption);
            clipChip.setLit (pinned);
        }

        std::function<void()> onBegin;
        std::function<void()> onChange;
        std::function<void()> onEnd;
        std::function<void (const juce::String&)> onClipDrop;
        std::function<void (const juce::String&)> onPick;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        void refreshReadout();
        void wireSlider (juce::Slider& slider);
        void pickPoint (int index);
        void loadPoint();
        void storePoint();
        void armKnob (CompKnob& knob);
        juce::Rectangle<float> plotBounds() const;
        juce::Point<float> dotPosition (int index) const;
        int dotAt (juce::Point<float> pos) const;
        void moveDot (int index, juce::Point<float> pos);

        juce::TextButton pointButton[eqPointCount];
        // EQ's own On/Off: Off turns every number off and remembers which were on; On brings them back.
        juce::TextButton masterButton { "Off" };
        bool resumePoint[eqPointCount] {};
        void togglePoints();
        juce::ComboBox typeBox;
        juce::ComboBox slopeBox;
        CompKnob freqKnob;
        CompKnob gainKnob;
        CompKnob qKnob;
        EqPoint point[eqPointCount];
        int shownPointIndex = 0;
        int dragPoint = -1;
        bool controlsEnabled = false;
        juce::Label lowCaption;
        juce::Label lowReadout;
        juce::Label highCaption;
        juce::Label highReadout;
        juce::Slider lowSlider;
        juce::Slider highSlider;
        juce::ComboBox curveBox;
        juce::TextButton powerButton { "On" };
        ClipChip clipChip;
        bool quiet = false;
        std::vector<float> analyzer;
        bool analyzerLive = false;
    };

    EqPanel eqPanel;
    juce::TextButton eqButton { "EQ" };
    bool eqOpen = false;
    bool updatingEq = false;

    // One effect on the selected clip: reverb, delay, or chorus.
    class FxPanel : public juce::Component
    {
    public:
        FxPanel();
        void setReading (const FxSettings& settings, int shownKind, bool enabled);
        int shownKind() const { return shown; }
        FxSettings settings() const;
        bool isOn() const { return reverb.on || delay.on || chorus.on || harmony.on; }
        // Devices off: turns this off as its own Off button would; its settings stay.
        void switchOff()
        {
            if (! isOn() || quiet)
                return;

            if (onBegin)
                onBegin();

            reverb.on = delay.on = chorus.on = harmony.on = false;
            refreshButtons();
            refreshKnobs();

            if (onChange)
                onChange();

            if (onEnd)
                onEnd();
        }
        bool showsHarmony() const { return harmonyShown; }
        // The Harmonizer, or the reverb's knobs in two rows on a narrow panel, need more height.
        bool wantsTall() const { return harmonyShown || (shown == 1 && getWidth() > 0 && getWidth() < reverbOneRowWidth); }
        // The Harmonizer page is taller, so the section is laid out again.
        std::function<void()> onLayout;
        void setTempo (double bpm);
        void setClipName (const juce::String& name) { clipChip.setClipName (name); }
        void setTargetMenu (const juce::StringArray& ids, const juce::StringArray& labels,
                            const juce::String& selected, const juce::String& caption, bool pinned)
        {
            clipChip.setMenu (ids, labels, selected, caption);
            clipChip.setLit (pinned);
        }

        std::function<void()> onBegin;
        std::function<void()> onChange;
        std::function<void()> onEnd;
        std::function<void (const juce::String&)> onClipDrop;
        std::function<void (const juce::String&)> onPick;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void chooseKind (int kind);
        void chooseType (int type);
        void refreshKnobs();
        void refreshButtons();
        void arm (CompKnob& knob);
        void loadShownKnobs();
        void storeShownKnobs();
        FxLayer& shownLayer();
        const FxLayer& shownLayer() const;
        bool shownOn() const;
        void setShownOn (bool on);

        juce::TextButton reverbButton { "Reverb" };
        juce::TextButton delayButton { "Delay" };
        juce::TextButton chorusButton { "Chorus" };
        juce::TextButton roomButton { "Room" };
        juce::TextButton hallButton { "Hall" };
        juce::TextButton plateButton { "Plate" };
        juce::TextButton springButton { "Spring" };
        juce::TextButton powerButton { "Off" };
        juce::TextButton harmonyButton { "Harmonizer" };
        HarmonyEditor harmonyEditor;
        HarmonySettings harmony;
        bool harmonyShown = false;
        ClipChip clipChip;
        CompKnob mixKnob;
        CompKnob aKnob;
        CompKnob bKnob;
        // The reverb's other knobs, and the delay's switch between a note and milliseconds.
        CompKnob preKnob;
        CompKnob decayKnob;
        CompKnob lowCutKnob;
        CompKnob widthKnob;
        CompKnob modKnob;
        juce::TextButton syncButton { "Note" };
        static constexpr int reverbOneRowWidth = 8 * 62 + 16;
        std::vector<CompKnob*> reverbExtras() { return { &preKnob, &decayKnob, &lowCutKnob, &widthKnob, &modKnob }; }
        FxLayer reverb;
        FxLayer delay;
        FxLayer chorus;
        int shown = 1;
        double tempo = 120.0;
        bool quiet = false;
    };

    FxPanel fxPanel;
    juce::TextButton fxButton { "FX" };
    bool fxOpen = false;
    bool updatingFx = false;

    // Stutter, reverse, or crush on the selected clip. Gate is in Dynamics.
    class GlitchPanel : public juce::Component
    {
    public:
        GlitchPanel();
        void setReading (int kind, float a, float b, bool enabled, bool on);
        void setCrush (int style, int filter, float tone, float mix);
        // An instrument or the Looper, not a clip: Reverse then plays each slice backwards,
        // so its Size counts.
        void setLive (bool next) { if (live != next) { live = next; refreshKnobs(); } }
        int kind() const { return chosenKind; }
        int crushStyle() const { return styleBox.getSelectedId() - 1; }
        int crushFilter() const { return filterBox.getSelectedId() - 1; }
        float crushTone() const { return toneKnob.getValue(); }
        float crushMix() const { return mixKnob.getValue(); }
        juce::int64 stutterSteps() const { return stutterGrid.getSteps(); }
        void setStutterSteps (juce::int64 steps) { stutterGrid.setSteps (steps); }
        float paramA() const { return aKnob.getValue(); }
        float paramB() const { return bKnob.getValue(); }
        // On is the On/Off button; the kind stays chosen while it is off.
        bool isOn() const { return powered && chosenKind != 0; }
        // Devices off: turns this off as its own Off button would; its settings stay.
        void switchOff() { if (powered && powerButton.isEnabled()) powerButton.triggerClick(); }
        int route() const { return chosenRoute; }
        void setRoute (int route);
        void setClipName (const juce::String& name) { clipChip.setClipName (name); }
        void setTargetMenu (const juce::StringArray& ids, const juce::StringArray& labels,
                            const juce::String& selected, const juce::String& caption, bool pinned)
        {
            clipChip.setMenu (ids, labels, selected, caption);
            clipChip.setLit (pinned);
        }

        std::function<void()> onBegin;
        std::function<void()> onChange;
        std::function<void()> onEnd;
        std::function<void (const juce::String&)> onClipDrop;
        std::function<void (const juce::String&)> onPick;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void chooseKind (int kind);
        void refreshKnobs();
        void refreshButtons();
        void arm (CompKnob& knob);

        juce::TextButton powerButton { "Off" };
        juce::TextButton stutterButton { "Stutter" };
        juce::TextButton reverseButton { "Reverse" };
        juce::TextButton crushButton { "Crush" };
        bool powered = false;
        CompKnob aKnob;
        CompKnob bKnob;
        CompKnob toneKnob;
        CompKnob mixKnob;
        juce::ComboBox styleBox;
        juce::ComboBox filterBox;
        StutterGrid stutterGrid;
        juce::TextButton gridClearButton { "Clear" };
        juce::TextButton gridRandomButton { "Random" };
        juce::Random dice;
        ClipChip clipChip;
        juce::ComboBox routeBox;
        int chosenKind = 0;
        int chosenRoute = 0;
        bool quiet = false;
        bool live = false;
    };

    GlitchPanel glitchPanel;
    juce::TextButton glitchButton { "Glitch" };
    bool glitchOpen = false;
    SamplePiano sampler;
    juce::TextButton samplerButton { "Sampler" };
    bool samplerOpen = false;
    bool updatingGlitch = false;
    bool previewReversed = false;

    // The synth or the sampler is the carrier. The mic, the sequencer, or the piano roll speaks through it.
    class VocoderPanel : public juce::Component
    {
    public:
        VocoderPanel();
        void setReading (int which, int source, float mixValue, float sharpValue);
        int route() const { return chosenRoute; }
        int source() const { return chosenSource; }
        void rememberRoute (int which) { if (which == 1 || which == 3 || which == 4) lastRoute = which; }
        // Devices off: turns this off as its own Off button would; its settings stay.
        void switchOff() { if (chosenRoute >= 0) powerButton.triggerClick(); }
        float mix() const { return (float) mixBar.getValue(); }
        float sharp() const { return (float) sharpBar.getValue(); }
        float sustain() const { return (float) sustainBar.getValue(); }
        float fill() const { return (float) fillBar.getValue(); }
        // -1 to 1; the bar shows 0 to 1 with the centre at 0.5.
        float formant() const { return (float) formantBar.getValue() * 2.0f - 1.0f; }
        void setTone (float sustainValue, float fillValue, float formantValue);

        std::function<void()> onChange;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        // Same rounded fill as the synth Cut and Mix bars, kept short.
        class Bar : public juce::Component,
                    public juce::SettableTooltipClient,
                    public MidiMappable
        {
        public:
            KnobHand knobHand { *this };
            float midiValue() const override { return (float) value; }
            void midiBegin() override {}
            void midiMove (float normalised) override { setValue ((double) normalised, true); }
            void midiEnd() override {}
            std::function<void()> onChange;
            std::function<juce::String (double)> format;
            void setNameText (const juce::String& text);
            void setReset (double shown);
            double getValue() const { return value; }
            void setValue (double shown, bool notify);
            void paint (juce::Graphics&) override;
            void mouseDown (const juce::MouseEvent&) override;
            void mouseDrag (const juce::MouseEvent&) override;
            void mouseUp (const juce::MouseEvent&) override;

        private:
            double proportionAt (float x) const;
            juce::String nameText;
            double value = 0.0;
            double reset = 0.0;
            bool doubled = false;
            juce::uint32 lastClick = 0;
        };

        void chooseRoute (int picked);
        void chooseSource (int picked);
        void refreshButtons();
        juce::TextButton powerButton { "Off" };
        // The input On brings back: the last one chosen.
        int lastRoute = 1;

        juce::Label carrierCaption { {}, "Carrier" };
        juce::Label inputCaption { {}, "Input" };
        juce::TextButton samplerButton { "Sampler" };
        juce::TextButton micButton { "Mic" };
        juce::TextButton seqButton { "Seq" };
        juce::TextButton rollButton { "Piano Roll" };
        Bar mixBar;
        Bar sharpBar;
        Bar sustainBar;
        Bar fillBar;
        Bar formantBar;
        int chosenRoute = -1;
        int chosenSource = 0;
        bool quiet = false;
    };

    VocoderPanel vocoderPanel;
    juce::TextButton vocoderButton { "Vocoder" };
    bool vocoderOpen = false;
    bool updatingVocoder = false;
    int vocoderRoute = 1;
    int vocoderSource = 0;
    bool vocoderOn = false;
    float vocoderMix = 0.8f;
    float vocoderSharp = 0.35f;
    float vocoderSustain = 0.8f;
    float vocoderFill = 0.25f;
    float vocoderFormant = 0.0f;

    // Compressor for the selected clip. It sits on the second tool row.
    class CompPanel : public juce::Component,
                      private juce::Timer
    {
    public:
        CompPanel();
        void setReading (float thresholdDb, float ratio, float attackMs, float releaseMs, float makeupDb,
                         bool enabled, bool on);
        float thresholdDb() const;
        float ratio() const;
        float attackMs() const;
        float releaseMs() const;
        float makeupDb() const;
        bool isOn() const { return powerButton.getToggleState(); }
        // Devices off: turns this off as its own Off button would; its settings stay.
        void switchOff() { if (powerButton.getToggleState() && powerButton.isEnabled()) powerButton.triggerClick(); }
        void setPower (bool on);
        void setReduction (float db);

        std::function<void()> onBegin;
        std::function<void()> onChange;
        std::function<void()> onEnd;
        std::function<float()> readReduction;

        void paint (juce::Graphics&) override;
        void resized() override;
        void visibilityChanged() override;

    private:
        void timerCallback() override;
        void arm (CompKnob& knob);

        juce::TextButton powerButton { "Off" };
        CompKnob threshKnob;
        CompKnob ratioKnob;
        CompKnob attackKnob;
        CompKnob releaseKnob;
        CompKnob gainKnob;
        juce::Rectangle<int> meterBounds;
        float reductionShown = 0.0f;
        bool quiet = false;
    };

    // Chain, LUFS, and Scope (Master.cpp): the finished mix's last stage, under the Mixer.
    // Chain is blocks in order on the whole output: EQ, Dynamics (one band or three), Color,
    // Width, and Limiter. Drag a block to put it before or after another; click it to set it.
    class ChainPanel : public juce::Component,
                       private juce::Timer
    {
    public:
        ChainPanel();
        void setChain (MasterChain* next) { chain = next; }
        // Shown as given, without telling anyone.
        void setSettings (const MasterSettings& next);
        const MasterSettings& settings() const { return current; }
        bool isOn() const { return current.on; }
        void switchOff();
        // LUFS's Match: the last Limiter pushed by this much more, one put at the end if there is none.
        void pushLimiter (float moreDb);
        void setImager (const ImagerSettings& next);
        void setTarget (float lufs);
        std::function<void (const MasterSettings&)> onChange;

        void paint (juce::Graphics&) override;
        void resized() override;
        void visibilityChanged() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        void timerCallback() override;
        void changed();
        void reflect();
        void select (int index);
        void showBlockMenu (int index);
        // Presets: the built-in chains, then the ones saved with the floppy disk.
        void refreshPresets();
        void savePreset();
        void showPresetMenu();
        juce::Rectangle<int> blockBox (int index) const;
        int blockAt (juce::Point<int> point) const;
        int dropIndexAt (int x) const;

        MasterChain* chain = nullptr;
        MasterSettings current;
        int selected = -1;
        int dragFrom = -1;
        int dropAt = -1;
        bool dragged = false;
        bool quiet = false;
        juce::Rectangle<int> stripArea, editArea, reductionArea;
        float reduction = 0.0f;
        juce::TextButton powerButton { "Off" }, addButton { "+ Add" };
        juce::TextButton bandsButton { "3 bands" }, monoBassButton { "Mono bass" }, fxSyncButton { "Note" };
        juce::ComboBox startBox, colourBox, cabinetBox, fxKindBox, fxTypeBox, crushStyleBox, crushFilterBox, dynKindBox;
        ::IconButton saveButton;
        bool saveRightClick = false;
        // The selected block's controls: up to seven knobs, set up for its kind.
        CompKnob knobs[7];
        int knobValue[7] {};
    };

    // LUFS: how loud the finished mix is, as streaming services measure it, against a target.
    class LufsPanel : public juce::Component,
                      private juce::Timer
    {
    public:
        LufsPanel();
        void setChain (MasterChain* next) { chain = next; }
        void setTarget (float lufs);
        std::function<void (float lufs)> onTarget;
        // Match: how many dB the mix is under the target, to push the Chain's Limiter by.
        std::function<void (float moreDb)> onMatch;

        void paint (juce::Graphics&) override;
        void resized() override;
        void visibilityChanged() override;

    private:
        void timerCallback() override;

        MasterChain* chain = nullptr;
        float target = -14.0f;
        // Off, it stops reading and shows nothing; the Chain still runs.
        bool on = true;
        void setOn (bool next);
        juce::TextButton powerButton { "On" }, matchButton { "Match" }, resetButton { "Reset" };
        juce::ComboBox targetBox;
        juce::Rectangle<int> readoutArea, historyArea;
        float momentary = -120.0f, shortTerm = -120.0f, integrated = -120.0f, peakDb = -120.0f;
        std::vector<float> history;
    };

    // Scope: the finished mix's left against right. A tall line is mono, a wide cloud is stereo;
    // the bar under it shows when the sides fight each other.
    class ScopePanel : public juce::Component,
                       private juce::Timer
    {
    public:
        ScopePanel();
        void setChain (MasterChain* next) { chain = next; }
        // The Imager's settings, shown as given.
        void setImager (const ImagerSettings& next);
        std::function<void (const ImagerSettings&)> onImager;
        void paint (juce::Graphics&) override;
        void resized() override;
        void visibilityChanged() override;

    private:
        void timerCallback() override;
        void changed();
        void reflect();

        MasterChain* chain = nullptr;
        ImagerSettings imager;
        bool quiet = false;
        // 0 Polar Level, 1 Polar Sample, 2 Lissajous.
        int view = 0;
        juce::TextButton viewButtons[3], powerButton { "Off" }, stereoizeButton { "Stereoize" }, modeButtons[2];
        CompKnob widthKnob, amountKnob, delayKnob;
        juce::Rectangle<int> scopeArea, meterArea;
        std::vector<float> scopeL, scopeR;
        std::array<float, 72> polar {};
        float correlation = 0.0f;
    };

    ChainPanel chainPanel;
    LufsPanel lufsPanel;
    ScopePanel scopePanel;

    // Master: Chain, LUFS, and Scope as tabs in one device under the Mixer.
    class MasterPanel : public juce::Component
    {
    public:
        MasterPanel (ChainPanel& chain, LufsPanel& lufs, ScopePanel& scope);
        void showTab (int tab);
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        juce::Component* pages[3];
        juce::TextButton tabs[3];
        int shown = 0;
    };

    MasterPanel masterPanel { chainPanel, lufsPanel, scopePanel };
    juce::TextButton masterButton { "Master" };
    bool masterOpen = false;
    void applyMasterSettings (const MasterSettings& next);

    CompPanel compPanel;
    friend class MixerPanel;
    friend class ArrangeView;
    std::unique_ptr<MixerPanel> mixerPanel;
    juce::TextButton mixerButton { "Mixer" };
    bool mixerOpen = false;
    bool mixerTracks = false;
    float vocoderLevel = 1.0f;
    float trackGain[arrangeTracks] {};
    bool trackMute[arrangeTracks] {};
    bool trackSolo[arrangeTracks] {};
    bool trackMono[arrangeTracks] {};
    bool trackArm[arrangeTracks] {};
    TrackInsert trackInsert[arrangeTracks];
    int arrangeEditTrack = 0;
    int arrangeEditTool = -1;
    int arrangeEqPoint = 3;
    int arrangeFxLayer = 0;
    std::vector<ArrangeRegion> arrangeRegions;
    bool arrangeLoop = true;
    double arrangeLoopFrom = 0.0;
    double arrangeLoopTo = 0.0;
    bool arrangeRecording = false;
    int arrangeTakeSamples = 0;
    double arrangeRecordBeat = 0.0;
    double arrangeLastHead = 0.0;
    juce::AudioBuffer<float> arrangeTake;
    std::unique_ptr<ArrangeView> arrangeView;
    juce::TextButton arrangeButton { "Arrange" };
    bool arrangeOpen = false;
    double masterVolume = 1.0;
    double drumVolume = 1.0;
    double sequenceVolume = 1.0;
    double samplerVolume = 1.0;
    void setDesktopMix (bool on);

    class LimitPanel;

    class DynamicsPanel : public juce::Component,
                          private juce::Timer
    {
    public:
        DynamicsPanel();
        void adopt (CompPanel& compIn, LimitPanel& limitIn);
        // The noise gate: threshold, attack, and release, each stored 0 to 1 (see Glitch.h).
        void setGate (float threshold, float attack, float release, bool enabled, bool on);
        float gateThreshold() const;
        float gateAttack() const;
        float gateRelease() const;
        bool gateOn() const;
        int route() const { return chosenRoute; }
        void setRoute (int route);
        void setClipName (const juce::String& name) { clipChip.setClipName (name); }
        void setTargetMenu (const juce::StringArray& ids, const juce::StringArray& labels,
                            const juce::String& selected, const juce::String& caption, bool pinned)
        {
            clipChip.setMenu (ids, labels, selected, caption);
            clipChip.setLit (pinned);
        }
        void reflect();
        // Devices off: turns this off as its own Off button would; its settings stay.
        void switchOff() { if (powerButton.getToggleState()) togglePower(); }

        std::function<void()> onRoute;
        std::function<void (const juce::String&)> onClipDrop;
        std::function<void (const juce::String&)> onPick;
        std::function<void()> onGateBegin;
        std::function<void()> onGateChange;
        std::function<void()> onGateEnd;
        std::function<float()> readGateInput;
        std::function<float()> readGateClosed;

        void paint (juce::Graphics&) override;
        void resized() override;
        void visibilityChanged() override;

    private:
        void show (int page);
        void armGate (CompKnob& knob);
        void setGatePower (bool on);
        void timerCallback() override;

        juce::TextButton powerButton { "Off" };
        // Which of Comp, Limit, and Gate were on when Off was clicked, so On brings them back.
        bool resumeComp = false, resumeLimit = false, resumeGate = false;
        void togglePower();
        juce::TextButton compPage { "Comp" };
        juce::TextButton limitPage { "Limit" };
        juce::TextButton gatePage { "Gate" };
        juce::ComboBox routeBox;
        ClipChip clipChip;
        int chosenRoute = 0;
        juce::TextButton gatePower { "Off" };
        CompKnob gateThresholdKnob;
        CompKnob gateAttackKnob;
        CompKnob gateReleaseKnob;
        juce::Rectangle<int> inputBounds;
        juce::Rectangle<int> closedBounds;
        float inputShown = 0.0f;
        float closedShown = 0.0f;
        CompPanel* compEditor = nullptr;
        LimitPanel* limitEditor = nullptr;
        int shown = 0;
        bool quiet = false;
    };

    DynamicsPanel dynamicsPanel;
    juce::TextButton dynamicsButton { "Dynamics" };
    bool dynamicsOpen = false;
    bool updatingComp = false;

    class LimitPanel : public juce::Component,
                       private juce::Timer
    {
    public:
        LimitPanel();
        void setReading (float thresholdDb, float releaseMs, float ceilingDb, float gainDb, bool enabled, bool on);
        float thresholdDb() const;
        float releaseMs() const;
        float ceilingDb() const;
        float gainDb() const;
        bool isOn() const { return powerButton.getToggleState(); }
        // Devices off: turns this off as its own Off button would; its settings stay.
        void switchOff() { if (powerButton.getToggleState() && powerButton.isEnabled()) powerButton.triggerClick(); }
        void setPower (bool on);
        void setReduction (float db);

        std::function<void()> onBegin;
        std::function<void()> onChange;
        std::function<void()> onEnd;
        std::function<float()> readReduction;

        void paint (juce::Graphics&) override;
        void resized() override;
        void visibilityChanged() override;

    private:
        void timerCallback() override;
        void arm (CompKnob& knob);

        juce::TextButton powerButton { "Off" };
        juce::Label reductionLabel;
        CompKnob gainKnob;
        CompKnob threshKnob;
        CompKnob releaseKnob;
        CompKnob ceilingKnob;
        juce::Rectangle<int> meterBounds;
        float reductionShown = 0.0f;
        bool quiet = false;
    };

    LimitPanel limitPanel;
    bool updatingLimit = false;

    class DrivePanel : public juce::Component
    {
    public:
        DrivePanel();
        void setReading (float drive, float filter, float mix, int mode, int wave, bool enabled, bool on);
        float drive() const;
        float filter() const;
        float mix() const;
        int mode() const { return chosenMode; }
        int wave() const { return chosenWave; }
        int route() const { return chosenRoute; }
        void setRoute (int route);
        void setClipName (const juce::String& name) { clipChip.setClipName (name); }
        void setTargetMenu (const juce::StringArray& ids, const juce::StringArray& labels,
                            const juce::String& selected, const juce::String& caption, bool pinned)
        {
            clipChip.setMenu (ids, labels, selected, caption);
            clipChip.setLit (pinned);
        }
        bool isOn() const { return powerButton.getToggleState(); }
        // Color's other parts: Amp, Tape, and Exciter, each with its own On, after Drive.
        void setColor (const ColorSettings& next);
        const ColorSettings& colorSettings() const { return color; }
        // Devices off: turns Drive and every Color part off; their settings stay.
        void switchOff();

        std::function<void()> onBegin;
        std::function<void()> onChange;
        std::function<void()> onEnd;
        std::function<void (const juce::String&)> onClipDrop;
        std::function<void (const juce::String&)> onPick;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void arm (CompKnob& knob);

        void pickMode (int mode);
        void pickWave (int wave);
        // 0 Drive, then 1 + a ColorSettings part: Amp, Tape, Exciter.
        void showPart (int part);
        void reflectColor();
        void colorChanged();

        class WaveMenu : public juce::Button
        {
        public:
            WaveMenu();
            void setWave (int wave, bool notify);
            int getWave() const { return index; }

            std::function<void()> onPick;

            void paintButton (juce::Graphics&, bool highlighted, bool down) override;
            void clicked() override;

        private:
            int index = 0;
        };

        juce::TextButton powerButton { "Off" };
        juce::Label filterLabel;
        juce::Label waveLabel;
        juce::ComboBox filterBox;
        juce::ComboBox routeBox;
        ClipChip clipChip;
        WaveMenu waveMenu;
        int chosenRoute = 0;
        CompKnob driveKnob;
        CompKnob filterKnob;
        CompKnob mixKnob;
        int chosenMode = 0;
        int chosenWave = 0;
        bool quiet = false;
        bool enabledNow = true;
        static constexpr int partButtonCount = 5;
        juce::TextButton partButtons[partButtonCount];
        int shownPart = 0;
        ColorSettings color;
        juce::TextButton partPower { "Off" };
        juce::ComboBox cabinetBox, crushStyleBox, crushFilterBox;
        CompKnob colorKnobs[6];
        int colorKnobCount = 0;
    };

    DrivePanel drivePanel;
    // Color: Drive, Amp, Tape, and Exciter. The section keeps Drive's name, for saved layouts.
    juce::TextButton driveButton { "Color" };
    bool driveOpen = false;
    int driveRoute = 0;
    int glitchRoute = 0;
    int dynamicsRoute = 0;
    int mixInsert[7][3] {};
    int mixerChannel = 0;
    bool channelStripOn[7][3] {};
    float channelStripMix[7][3] {};
    bool updatingDrive = false;

    class ArpPanel : public juce::Component
    {
    public:
        ArpPanel();
        void setReading (const ArpSettings& settings);
        // Devices off: turns this off as its own Off button would; its settings stay.
        void switchOff() { if (synthButton.getToggleState() && synthButton.isEnabled()) synthButton.triggerClick(); }
        ArpSettings settings() const;
        void setClipName (const juce::String& name) { clipChip.setClipName (name); }
        void setTargetMenu (const juce::StringArray& ids, const juce::StringArray& labels,
                            const juce::String& selected, const juce::String& caption, bool pinned)
        {
            clipChip.setMenu (ids, labels, selected, caption);
            clipChip.setLit (pinned);
        }

        // Extra height the section needs for the pattern creator.
        int creatorHeight() const { return showingCreator ? 182 : 0; }
        // The four drawn variations, A to D, for saving, and which one is showing.
        juce::String slotsText() const;
        void setSlotsText (const juce::String& text);

        std::function<void()> onChange;
        std::function<void()> onCommit;
        std::function<void (const juce::String&)> onClipDrop;
        std::function<void (const juce::String&)> onPick;
        std::function<void()> onLayout;
        std::function<void()> onPatternEdited;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        class PatternGrid : public juce::Component,
                            public juce::SettableTooltipClient
        {
        public:
            std::function<void()> onEdited;
            std::function<void()> onClear;

            void paint (juce::Graphics&) override;
            void mouseDown (const juce::MouseEvent&) override;
            void mouseDrag (const juce::MouseEvent&) override;
            void mouseUp (const juce::MouseEvent&) override;

        private:
            juce::Rectangle<int> cells() const;
            // The strip under the cells: each step's octave shift.
            juce::Rectangle<int> octaveLane() const;
            bool cellAt (juce::Point<int> at, int& column, int& semitone) const;
            void place (int column, int semitone);

            bool painting = false;
            bool erasing = false;
            bool changed = false;
        };

        void arm (CompKnob& knob);
        void emit (bool commit);
        void syncCreator();
        void refreshSteps();
        void patternEdited();

        juce::TextButton synthButton { "Synth" };
        juce::TextButton samplerButton { "Sampler" };
        ClipChip clipChip;
        CompKnob patternKnob;
        CompKnob rateKnob;
        CompKnob octaveKnob;
        CompKnob gateKnob;
        PatternGrid patternGrid;
        juce::TextButton fewerButton { juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x80")) };
        juce::TextButton moreButton { juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6")) };
        juce::Label stepsLabel;
        juce::TextButton clearButton { "Clear" };
        juce::TextButton shiftLeftButton { juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x80\xe2\x97\x80")) };
        juce::TextButton shiftRightButton { juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6\xe2\x96\xb6")) };
        juce::TextButton randomButton { "Random" };
        juce::TextButton slotButtons[4] { juce::TextButton ("A"), juce::TextButton ("B"), juce::TextButton ("C"), juce::TextButton ("D") };
        juce::String slotPatterns[4];
        int slot = 0;
        juce::Random dice;
        void chooseSlot (int next);
        void refreshSlots();
        bool showingCreator = true;
        bool quiet = false;
    };

    ArpPanel arpPanel;
    NoteGrabberPanel noteGrabber;
    juce::TextButton arpButton { "MIDI" };
    bool arpOpen = false;

    // MIDI: Arp, Chord, Scale, and Map share the MIDI button.
    MidiToolsPanel midiTools;
    MidiFxSettings midiFx;
    LiveNoteMap synthNoteMap;
    LiveNoteMap samplerNoteMap;
    std::unique_ptr<MidiMapOverlay> midiMap;
    std::atomic<int> midiKeysTarget { 0 };
    int midiSectionHeight() const;
    void applyMidiFx (const MidiFxSettings& next, bool store);
    void setMapMode (bool on);
    void liveNotePlayed (int note);

    // Auto-Tune, the second page of the Tuner.
    AutoTunePanel autoTunePanel;
    AutoTuneSettings autoTune;
    void applyAutoTune (const AutoTuneSettings& next, bool store);
    bool micWanted() const;
    void showAutoTune (bool on);

    // Looper: layers recorded over the beat player.
    std::unique_ptr<LooperStrip> looperStrip;
    int looperBars = 4;
    bool looperArming = false;
    void looperRecord();
    void looperPlay();
    void looperUndo();
    void looperClear();
    void looperPrint();
    void retireLooperBuffer (std::shared_ptr<juce::AudioBuffer<float>> buffer);
    std::vector<std::pair<juce::uint32, std::shared_ptr<juce::AudioBuffer<float>>>> looperRetired;

    // Filter: the XY filter at the end of the second tool row.
    XyFilterPanel filterPanel;
    juce::TextButton filterButton { "Filter" };
    bool filterOpen = false;
    XyFilterSettings filterSettings;
    void applyFilter (bool store);
    void filterRecord();
    void filterPlayClip (const juce::String& id);
    ArpSettings arpSettings;
    BusRack busRack[effectBusCount];
    EffectRoute effectRoute[routeCount];
    std::vector<ClipArpState> clipArps;
    bool legacySampleArp = false;
    ArpSettings legacyArp;

    class VolumeDial : public juce::Component,
                       public juce::SettableTooltipClient,
                       public MidiMappable
    {
    public:
        float midiValue() const override { return (float) value; }
        void midiBegin() override {}
        void midiMove (float normalised) override { setValue ((double) normalised, juce::sendNotificationSync); }
        void midiEnd() override { if (onCommit) onCommit(); }
        explicit VolumeDial (const juce::String& nameIn = {});
        // Where a double-click puts it: 80%, a little under full.
        static constexpr double doubleClickLevel = 0.8;

        // A horizontal bar with the speaker on the left. The beat knob stays a circle.
        void setBar (bool next, bool withSpeaker = true);
        // Bar drawn in one colour with a round knob, its own speaker and a percent readout.
        void setAccent (juce::Colour colour);
        void setValue (double next, juce::NotificationType notice);
        double getValue() const { return value; }
        void setDimmed (bool next);

        std::function<void()> onChange;
        std::function<void()> onCommit;
        std::function<void()> onMute;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        void refreshSpeaker();
        juce::Rectangle<float> barArea() const;
        double valueFromX (float x) const;

        juce::String nameText;
        double value = 1.0;
        double origin = 1.0;
        bool dimmed = false;
        bool dragged = false;
        bool doubled = false;
        bool bar = false;
        juce::uint32 lastClick = 0;
        bool speaker = false;
        bool speakerDimmed = false;
        juce::String speakerFile;
        IconButton speakerButton { "Volume" };
        int clickTicket = 0;
        bool accented = false;
        bool speakerPress = false;
        juce::Colour accent;
        juce::String speakerArtKey;
        std::unique_ptr<juce::Drawable> speakerArt;
        juce::Rectangle<float> speakerArea() const;
        bool overSpeaker (juce::Point<float> position) const;
        juce::MouseCursor getMouseCursor() override;
        void mouseMove (const juce::MouseEvent&) override { updateMouseCursor(); }
        void paintAccent (juce::Graphics&);
    };

    // One dropped sound that keeps playing while an input take is recorded.
    // It is mixed into the output only, so a microphone take does not contain it.
    class BeatPanel : public juce::Component,
                      public juce::FileDragAndDropTarget,
                      public juce::DragAndDropTarget,
                      private juce::Timer
    {
    public:
        BeatPanel();
        void setLoaded (const juce::String& name, bool hasAudio);
        void setPlaying (bool on);
        void setLoop (bool on);
        bool loopIsOn() const { return loopButton.getToggleState(); }
        void setClock (double seconds, double length);
        // The looper's record controls sit under the beat box.
        void setStrip (juce::Component* next);

        std::function<void()> onPlay;
        std::function<void (bool)> onLoop;
        // On/Off: off, the Looper is silent; the beat and its layers stay.
        juce::TextButton powerButton { "On" };
        bool isOn() const { return powerButton.getToggleState(); }
        void setPower (bool on)
        {
            powerButton.setToggleState (on, juce::dontSendNotification);
            powerButton.setButtonText (on ? "On" : "Off");
        }
        std::function<void (bool)> onPower;
        std::function<void (const juce::File&)> onFile;
        std::function<void (const juce::String& clipId)> onClip;
        std::function<void()> onTick;

        void paint (juce::Graphics&) override;
        void resized() override;
        bool isInterestedInFileDrag (const juce::StringArray& files) override;
        void fileDragEnter (const juce::StringArray& files, int x, int y) override;
        void fileDragExit (const juce::StringArray& files) override;
        void filesDropped (const juce::StringArray& files, int x, int y) override;
        bool isInterestedInDragSource (const SourceDetails& details) override;
        void itemDragEnter (const SourceDetails& details) override;
        void itemDragExit (const SourceDetails& details) override;
        void itemDropped (const SourceDetails& details) override;

    private:
        void timerCallback() override;
        void showDrag (bool on);

        juce::TextButton playButton { "Play" };
        juce::TextButton loopButton { "Loop" };
        juce::Label nameLabel;
        juce::Label timeLabel;
        juce::Rectangle<int> dropBox;
        juce::Component* strip = nullptr;
        bool quiet = false;
        bool playing = false;
        bool hasBeat = false;
        bool dragOver = false;
    };

    BeatPanel beatPanel;
    juce::TextButton beatButton { "Looper" };
    bool beatOpen = false;
    std::shared_ptr<juce::AudioBuffer<float>> beatOriginal;
    double beatOriginalRate = 0.0;
    int beatSourceBpm = 120;
    void rememberBeatTempo (int bpm);
    juce::String beatName;
    bool beatLoop = true;
    float beatLevel = 0.8f;
    // The Looper's level as heard: nothing while its On/Off is off.
    float heardBeatLevel() const { return beatPanel.isOn() ? beatLevel : 0.0f; }
    double beatRenderedRate = 0.0;
    DrumRack drumRack;
    juce::TextButton drumButton { "Drums" };
    juce::TextButton editButton { "Edit" };
    juce::TextButton seqButton { "Seq" };
    bool drumOpen = false;
    bool editOpen = false;
    bool seqOpen = false;
    bool keysOpen = false;
    bool rollOpen = false;
    bool pencilKeyHeld = false;
    int gridClipOwner = 0;
    juce::TextButton rollButton { "Piano" };
    bool drumClipDrag = false;
    int clipDropIndex = -1;
    juce::String clipDragId;
    bool clipDragMovesSelection = false;
    int clipInsertIndex (juce::Point<int> localInMain) const;
    void moveClips (const std::vector<juce::String>& ids, int insertBefore);
    KeyboardSynth keyboard;
    juce::TextButton keysButton { "Synth" };
    std::unique_ptr<juce::MidiInput> midiInput;
    std::unique_ptr<MidiCatch> midiCatch;
    juce::String midiDeviceId;
    std::atomic<int> midiTapNote { -1 };
    std::atomic<int> midiDrumBase { 36 };
    std::atomic<int> midiLearn { 0 };
    // The pad waiting for its MIDI note while midiLearn is 3.
    std::atomic<int> midiLearnPad { -1 };
    std::atomic<bool> midiDrumsOn { true };
    std::atomic<bool> midiKeysOn { true };
    double metronomeBpm = 120.0;
    // The piano roll's Rec turned the metronome on, so stopping Rec turns it off again.
    bool metronomeFromRollRecord = false;
    float metronomeLevel = 0.46f;
    bool tapEnabled = false;
    // 4-count: a bar of clicks before the sequencer, the roll, or the Looper records.
    // Metronome when recording: the click sounds only while something records.
    TickBox countInToggle { "4-count" };
    TickBox recordClickToggle { "Metronome when recording" };
    bool countInEnabled = false;
    int countInOwner = -1;   // 1 the roll, 2 the sequencer, 3 the Looper
    int countInShown = -1;
    bool looperCountedIn = false;
    std::function<void()> countInStart;
    void beginCountIn (int owner, std::function<void()> start);
    void watchCountIn();
    std::vector<double> tapTimes;
    VolumeDial outDial { "Out" };
    VolumeDial inDial { "In" };
    VolumeDial pageVolumeDial;
    // The selected clip's Edit volume, beside the transport buttons.
    VolumeDial clipVolumeDial;

    // The selected clip's pan as a flat knob that fills from the top toward the side it leans.
    // While dragged it shows L, C, or R and the amount under it. Drag up for right, down for
    // left; double-click recentres.
    // The same pan as Edit's knob.
    class PanBar : public juce::Component,
                   public juce::SettableTooltipClient
    {
    public:
        KnobHand knobHand { *this };
        std::function<void()> onBegin;
        std::function<void (float)> onChange;
        std::function<void()> onCommit;

        PanBar()
        {
            setMouseClickGrabsKeyboardFocus (false);
            setRepaintsOnMouseActivity (true);
        }

        float getValue() const { return value; }
        // Room under the knob for the value shown while it is dragged.
        static constexpr float labelH = 12.0f;
        // Width instead of pan: 100 % (as it is) to 200 %, for a clip set to Mono.
        bool widthMode = false;
        float low() const { return widthMode ? 1.0f : -1.0f; }
        float high() const { return widthMode ? 2.0f : 1.0f; }
        float home() const { return widthMode ? 1.0f : 0.0f; }

        void setValue (float next)
        {
            next = juce::jlimit (low(), high(), next);

            if (std::abs (next - value) < 0.0005f)
                return;

            value = next;
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            auto area = getLocalBounds().toFloat();
            const auto label = area.removeFromBottom (labelH);
            FlatKnobLook look;
            look.hot = isMouseOverOrDragging();
            look.enabled = isEnabled();
            look.bipolar = ! widthMode;
            paintFlatKnob (g, area.reduced (1.0f), (value - low()) / (high() - low()), look);

            if (! dragging)
                return;

            const int amount = juce::roundToInt (std::abs (value) * 100.0f);
            const auto text = widthMode ? juce::String (amount) + "%"
                                        : amount == 0 ? juce::String ("C") : (value < 0.0f ? "L" : "R") + juce::String (amount);
            g.setColour (juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (text, label, juce::Justification::centred, false);
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (! isEnabled() || event.getNumberOfClicks() > 1)
                return;

            dragging = true;
            origin = value;
            repaint();

            if (onBegin)
                onBegin();
        }

        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (! dragging)
                return;

            // 150 pixels from one end to the other; pan has a little catch at the centre.
            float next = juce::jlimit (low(), high(), origin - (float) event.getDistanceFromDragStartY() * (high() - low()) / 150.0f);

            if (! widthMode && std::abs (next) < 0.03f)
                next = 0.0f;

            setValue (next);

            if (onChange)
                onChange (value);
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (! dragging)
                return;

            dragging = false;
            repaint();

            if (onCommit)
                onCommit();
        }

        void mouseDoubleClick (const juce::MouseEvent&) override
        {
            if (! isEnabled())
                return;

            if (onBegin)
                onBegin();

            setValue (home());

            if (onChange)
                onChange (home());

            if (onCommit)
                onCommit();
        }

    private:
        float value = 0.0f;
        float origin = 0.0f;
        bool dragging = false;
    };

    PanBar clipPanBar;
    // Beside Pan while the clip is set to Mono: Width, opening the mono clip back out to stereo.
    PanBar clipWidthBar;
    bool clipWidthWanted = false;
    // The pan knob and the wave's Mono tick set from the clip shown.
    void refreshClipShape();
    void showClipWidth (bool wanted, float width);
    bool clipVolumeEditing = false;
    bool clipVolumeOnPad = false;
    juce::String clipVolumeId;
    float clipVolumeHeld = 1.0f;
    void refreshClipVolume();
    // Every device off at once (the right-click menu by the devices). Their settings stay.
    void allEffectsOff();
    // The Sampler's slices onto the Drum rack's pads, from pad 1, as one undo step.
    void slicesToDrums (std::shared_ptr<juce::AudioBuffer<float>> sample, double rate, const juce::String& name,
                        const std::vector<int>& cuts, int end);
    // F12: the whole window, web page and all, as a PNG in Pictures/Web Sampler and on the clipboard.
    void takeScreenshot();
    // Edit's On/Off for the shown clip.
    void setClipEditOn (bool on);
    // The output level (Master): the bar under the wave and Master in the Mixer.
    void setMasterVolume (double gain, bool store);
    double masterHeld = 1.0;
    void setClipVolume (float volume);
    void toggleClipVolumeMute();
    void finishClipVolume();
    int clipVolumeRow() const;
    double outputVolume = 1.0;
    // While Match is on, Out is the browser level times this. Above 1 is the headroom pushed past the browser.
    double matchTrim = 1.0;
    double inputLevel = 0.0;
    double inputHeld = 0.0;
    bool inputMuted = false;
    double desktopLevel = 1.0;
    double desktopHeld = 1.0;
    bool desktopMuted = false;
    double previewHeld = 1.0;
    bool previewMuted = false;
    struct ToolColumn : juce::Component
    {
        void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }
    };
    ToolColumn listBody;
    juce::Viewport listViewport;
    // The work area's own bars are drawn like the web page's: a wide grey thumb with arrows at
    // the ends. Declared first, so it outlives the bars that use it.
    std::unique_ptr<juce::LookAndFeel> chunkyScrollLook;
    // Under the clips, the slim kind devices use; the chunky ones are the work area's own.
    juce::ScrollBar clipXBar { false };
    juce::ScrollBar clipYBar { true };
    // Left and right across the whole work area, once the window is narrower than it.
    juce::ScrollBar workXBar { false };
    static constexpr int workMinWidth = 560;
    void syncWorkXBar();
    bool clipBarSync = false;
    juce::TableListBox table { "Clips", this };
    // The columns after Name can be dragged into any order, and the header's
    // right-click menu shows or hides them. # and Name stay first. Kept between runs.
    struct ColumnWatch : juce::TableHeaderComponent::Listener
    {
        std::function<void (bool moved)> onChange;
        void tableColumnsChanged (juce::TableHeaderComponent*) override { if (onChange) onChange (true); }
        void tableColumnsResized (juce::TableHeaderComponent*) override { if (onChange) onChange (false); }
        void tableSortOrderChanged (juce::TableHeaderComponent*) override {}
    };
    ColumnWatch columnWatch;
    // The clip list header: its right-click menu adds Reset columns under the column ticks.
    class ClipHeader : public juce::TableHeaderComponent
    {
    public:
        static constexpr int resetItem = 1000;
        std::function<void()> onReset;

        void addMenuItems (juce::PopupMenu& menu, int columnIdClicked) override
        {
            juce::TableHeaderComponent::addMenuItems (menu, columnIdClicked);
            menu.addSeparator();
            menu.addItem (resetItem, "Reset columns");
        }

        void reactToMenuItem (int menuReturnId, int columnIdClicked) override
        {
            if (menuReturnId == resetItem)
            {
                if (onReset)
                    onReset();

                return;
            }

            juce::TableHeaderComponent::reactToMenuItem (menuReturnId, columnIdClicked);
        }
    };
    void resetClipColumns();
    juce::String storedColumns;
    bool pinClipColumns();
    void clipColumnsChanged (bool moved);
    void revealClipRow (int row);
    void scrollBarMoved (juce::ScrollBar* bar, double newRangeStart) override;
    void keepClipScrollHorizontal();
    void syncClipYBar();
    PaneSplitter paneSplitter;
    SideGrip focusLeft;
    SideGrip focusRight;
    PageCropper pageCropper;

    // Measures the buffer the clip player hands to the device. Capture and the
    // microphone can push a peak too, when a clip is not already playing.
    class OutputLevel : public juce::AudioSource
    {
    public:
        void setSource (juce::AudioSource* next);
        void pushPeak (float value);
        void pushInPeak (float value);
        float consumePeak();
        bool consumeClip();

        void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
        void releaseResources() override;
        void getNextAudioBlock (const juce::AudioSourceChannelInfo& buffer) override;
        void setMetronome (bool on, double bpm);
        // The count-in: one bar of clicks; takeCountInDone is true once, on the take's downbeat.
        void startCountIn() { countInArm.store (1); }
        void cancelCountIn() { countInArm.store (0); countInActive.store (false); }
        bool takeCountInDone() { return countInDone.exchange (false); }
        bool countingIn() const { return countInActive.load(); }
        int countInBeatsLeft() const { return countInLeft.load(); }
        // Metronome when recording: the click sounds only while something records.
        void setRecordingActive (bool on) { recordingActive.store (on); }
        void setMetronomeWhenRecording (bool on) { metronomeWhenRecording.store (on); }
        void setMetronomeBpm (double bpm);
        void setMetronomeLevel (float level);
        void setMeter (int beats, int unit);
        void setClipFades (int fadeIn, int fadeOut, int region);
        // The playing clip's Edit envelope, in samples of what plays (Sustain a level).
        void setClipEnvelope (int attack, int decay, float sustain, int release);
        void setClipEditGain (float gain);
        void setClipPan (float pan);
        void setClipWidth (float width);
        void setTransport (juce::AudioTransportSource* next);
        // Moves a playing clip to seconds on the audio thread, fading from the old place
        // into the new one, so a skip does not pop.
        void requestSeek (double seconds) { seekTo.store (seconds); }
        // Every change of the clip's source holds this and drops a skip still waiting:
        // the skip was for the old source.
        juce::SpinLock seekLock;
        void dropSeek() { seekTo.store (-1.0); }
        // Where the clip had reached at the end of the last audio block, and the exact
        // time of that block, read together. The playhead runs from these instead of
        // from when the screen happened to notice the position move.
        bool clipStamp (double& seconds, double& atMs) const
        {
            for (int attempt = 0; attempt < 4; ++attempt)
            {
                const int before = stampSeq.load (std::memory_order_acquire);

                if ((before & 1) != 0)
                    continue;

                seconds = stampSeconds.load (std::memory_order_relaxed);
                atMs = stampMs.load (std::memory_order_relaxed);

                if (stampSeq.load (std::memory_order_acquire) == before)
                    return atMs > 0.0;
            }

            return false;
        }
        void setRolloff (float lowHz, float highHz, int curve, bool resetState);
        void setEqBands (const EqSettings& settings, bool resetState);
        void setDrive (const DriveSettings& settings, bool resetState);
        // The playing clip's Color parts, handed over as a whole.
        juce::SpinLock colorLock;
        ColorSettings colorPending, colorNow;
        void setInsertMap (const int busIn[5], const int slotIn[5]);
        void setStrip (int channel, int kind, bool on, float mix);
        void setBusRack (int channel, const BusRack& rack, bool reset);
        float busGainReductionDb (int channel) const;
        float busLimitReductionDb (int channel) const;
        float busGateInput (int channel) const;
        float busGateClosed (int channel) const;
        void setLimit (const LimitSettings& settings, bool resetState);
        float limitReductionDb() const { return limitGr.load(); }
        void setFx (const FxSettings& settings, bool resetState);
        void setGlitch (const GlitchSettings& settings, bool resetState);
        void setArp (const ArpSettings& settings, bool resetState);
        void setArpSource (std::shared_ptr<juce::AudioBuffer<float>> audio, double fileRate,
                           int cropStart, int cropEnd, float baseRatio);
        // route is the input: 1 mic, 3 piano roll, 4 sequencer. source is the carrier: 0 synth, 1 sampler.
        void setVocoder (int route, int source, float mix, float sharp, bool on, bool resetState);
        void setVocoderTone (float sustain, float fill, float formant);
        void captureInput (const float* const* data, int channels, int numSamples);
        bool micCarrier() const;
        bool takeVocoderPrint (const float** pointers, int& numSamples) const;
        void setComp (const CompSettings& settings, bool resetState);
        float gainReductionDb() const { return grDb.load(); }
        float deEssReductionDb() const { return deEssDb.load(); }
        float busDeEssReductionDb (int channel) const { return channel >= 0 && channel < 7 ? busDeEssDb[channel].load() : 0.0f; }
        void setDeEssListen (bool on) { deEssListen.store (on); }
        // The Chain device's processing, for its panels: settings in, meters out.
        MasterChain& masterChain() { return master; }
        float gateInputPeak() const { return glitch.inputPeak(); }
        float gateClosed() const { return glitch.closedAmount(); }
        void setBeat (std::shared_ptr<juce::AudioBuffer<float>> audio, bool playing, bool loop, float gain, bool resetPosition);
        void setBeatPlaying (bool on);
        void setBeatLoop (bool loop);
        void setBeatGain (float gain);
    void setMasterGain (float gain);
        void setVocoderLevel (float level);
        void setArrange (const ArrangeSlot* slots, int count);
        void setArrangeGains (const float* values);
        void setArrangePlaying (bool on);
        void setArrangeLoop (bool on);
        void setArrangeLoopRange (double from, double to);
        void setArrangeAudible (const bool* values);
        void setArrangeMono (const bool* values);
        void setArrangeInserts (const TrackInsert* values);
        void locateArrange (double atBeat);
        void stopArrange();
        bool isArrangePlaying() const { return arrangeEngine.isPlaying(); }
        double arrangePlayhead() const { return arrangeEngine.playhead(); }
        float arrangePeak (int track) const { return arrangeEngine.peak (track); }
        float vocoderPeak() const { return vocoderBlock.load(); }
    float blockPeak() const { return lastBlock.load(); }
    float outPeak() const { return outBlock.load(); }
    float inPeak() const { return inBlock.load(); }
        void setBeatSourceBpm (int bpm);
        LooperEngine& looper() { return looperEngine; }
        const LooperEngine& looper() const { return looperEngine; }
        const LiveTaps& liveTaps() const { return taps; }
        void setTunerMic (bool on) { tunerMic.store (on); }
        void setXyFilter (const XyFilterSettings& settings);
        void setAutoTune (const AutoTuneSettings& settings, const MidiFxSettings& scale);
        AutoTuneEngine& autoTuner() { return autoTuneEngine; }
        bool autoTuneOn() const { return autoTuneActive.load(); }
        bool takeAutoTunePrint (const float** pointers, int& numSamples) const;
        void setLooperMic (bool on) { looperMic.store (on); }
        bool isBeatPlaying() const { return beatAudible.load(); }
        float beatPeak() const { return beatBlock.load(); }
        int getBeatPosition() const { return beatCursor.load(); }
        int getBeatLength() const { return beatSamples.load(); }
        double getPlaybackRate() const { return playbackRate.load(); }
        void setDrums (DrumRack* rack) { drumMix.store (rack); }
        void setDrumBpm (double bpm) { drumBpm.store (juce::jlimit (20.0, 300.0, bpm)); }
        void setKeys (KeyboardSynth* synth) { keyMix.store (synth); }
        void setSampler (SamplePiano* piano) { samplerMix.store (piano); }
        void setResampleSink (InputTap* tap) { resampleSink.store (tap); }

        // Mixer meters, each measured after the channel's own effects.
        ChannelMeter clipMeter, drumMeter, seqMeter, synthMeter, rollMeter, samplerMeter, beatMeter, vocoderMeter, masterMeter;

    private:
        void mixMetronome (juce::AudioBuffer<float>& buffer, int start, int num);
        void mixBeat (juce::AudioBuffer<float>& buffer, int start, int num);
        void applyStrip (juce::AudioBuffer<float>& bus, int channel, int num);
        void rebuildRolloff();

        juce::AudioSource* source = nullptr;
        std::atomic<float> peak { 0.0f };
        std::atomic<float> lastBlock { 0.0f };
        std::atomic<float> outBlock { 0.0f };
        std::atomic<float> inBlock { 0.0f };
        std::atomic<float> masterGain { 1.0f };
        std::atomic<InputTap*> resampleSink { nullptr };
        juce::AudioBuffer<float> resampleScratch;
        std::atomic<int> clipped { 0 };
        std::atomic<bool> metronomeOn { false };
        std::atomic<double> metronomeBpm { 120.0 };
        std::atomic<float> metronomeLevel { 0.46f };
        std::atomic<int> metronomeArm { 0 };
        std::atomic<int> countInArm { 0 };
        std::atomic<bool> countInActive { false };
        std::atomic<bool> countInDone { false };
        std::atomic<int> countInLeft { 0 };
        std::atomic<bool> recordingActive { false };
        std::atomic<bool> metronomeWhenRecording { false };
        bool clickWasOn = false;
        bool countInStarting = false;
        long long countInTarget = 0;   // the click on the take's downbeat
        std::atomic<int> metronomeBeats { 4 };
        std::atomic<int> metronomeUnit { 4 };
        std::atomic<int> clipEnvAttack { 0 };
        std::atomic<int> clipEnvDecay { 0 };
        std::atomic<float> clipEnvSustain { 1.0f };
        std::atomic<int> clipEnvRelease { 0 };
        std::atomic<int> clipFadeIn { 0 };
        std::atomic<int> clipFadeOut { 0 };
        std::atomic<int> clipFadeRegion { 0 };
        std::atomic<float> clipEditGain { 1.0f };
        std::atomic<float> clipPan { 0.0f };
        std::atomic<float> clipWidth { 1.0f };
        StereoWidener clipWidener;
        juce::AudioTransportSource* clipTransport = nullptr;
        std::atomic<double> seekTo { -1.0 };
        juce::AudioBuffer<float> seekScratch;
        std::atomic<int> stampSeq { 0 };
        std::atomic<double> stampSeconds { 0.0 };
        std::atomic<double> stampMs { 0.0 };
        double metronomeRate = 48000.0;
        std::atomic<double> playbackRate { 48000.0 };
        double samplesUntilClick = 0.0;
        int clickLeft = 0;
        int clickAt = 0;
        float clickPhase = 0.0f;
        float clickHz = 880.0f;
        long long beat = 0;
        juce::SpinLock rolloffLock;
        Rolloff rolloff;
        RolloffState rolloffState[8];
        float rolloffLowHz = 0.0f;
        FxEngine fx;
        std::atomic<bool> fxReverbOn { false };
        std::atomic<int> fxType { 0 };
        std::atomic<float> fxReverbMix { 0.28f };
        std::atomic<float> fxReverbA { 0.55f };
        std::atomic<float> fxReverbB { 0.35f };
        std::atomic<bool> fxDelayOn { false };
        std::atomic<float> fxDelayMix { 0.28f };
        std::atomic<float> fxDelayA { 0.55f };
        std::atomic<float> fxDelayB { 0.35f };
        std::atomic<bool> fxChorusOn { false };
        std::atomic<float> fxChorusMix { 0.28f };
        std::atomic<float> fxChorusA { 0.55f };
        std::atomic<float> fxChorusB { 0.35f };
        std::atomic<int> fxReset { 0 };
        std::atomic<int> fxDelayType { 0 };
        std::atomic<int> fxChorusType { 0 };
        juce::SpinLock fxHarmonyLock;
        HarmonySettings fxHarmony;
        // The reverb and delay settings beyond the five kept in atomics, under the same lock.
        FxLayer fxReverbMore;
        FxLayer fxDelayMore;
        FxLayer fxChorusMore;
        GlitchEngine glitch;
        std::atomic<int> glitchKind { 0 };
        std::atomic<float> glitchA { 0.2f };
        std::atomic<float> glitchB { 0.7f };
        std::atomic<float> glitchC { 0.3f };
        std::atomic<int> glitchStyle { 0 };
        std::atomic<int> glitchFilter { 0 };
        std::atomic<float> glitchTone { 0.7f };
        std::atomic<float> glitchMix { 1.0f };
        std::atomic<juce::int64> glitchSteps { 0 };
        std::atomic<bool> glitchOn { false };
        std::atomic<int> glitchReset { 0 };
        std::atomic<int> driveRoute { 0 };
        std::atomic<int> glitchRoute { 0 };
        std::atomic<int> dynamicsRoute { 0 };
        std::atomic<int> effectBus[5] {};
        std::atomic<int> effectSlot[5] {};
        std::atomic<int> stripOn[7][3] {};
        std::atomic<float> stripMix[7][3] {};
        std::atomic<int> stripReset[7][3] {};
        EqEngine stripEqEngine[7];
        juce::Reverb stripReverb[7];
        CompEngine stripCompEngine[7];
        juce::AudioBuffer<float> stripWet;
        juce::SpinLock busLock;
        BusRack busLive[7];
        std::atomic<int> busActive[7] {};
        std::atomic<int> busReset[7] {};
        std::atomic<float> busGr[7] {};
        std::atomic<float> busLimitGr[7] {};
        std::atomic<float> busGateIn[7] {};
        std::atomic<float> busGateAmt[7] {};
        FxEngine busFx[7];
        ArpEngine busArp[7];
        bool busArpWasOn[7] {};
        DriveEngine busDrive[7];
        GlitchEngine busGlitch[7];
        LimitEngine busLimit[7];
        juce::AudioBuffer<float> routeBus;
        juce::AudioBuffer<float> routeBusC;
        juce::AudioBuffer<float> routeBusB;
        ArpVoice arpVoice;
        std::atomic<bool> arpOn { false };
        std::atomic<bool> arpSample { true };
        std::atomic<int> arpPattern { 0 };
        std::atomic<int> arpRate { 2 };
        std::atomic<int> arpOctaves { 2 };
        std::atomic<float> arpGate { 0.7f };
        std::atomic<int> arpReset { 0 };
        juce::SpinLock arpLock;
        std::shared_ptr<juce::AudioBuffer<float>> arpAudio;
        double arpFileRate = 48000.0;
        int arpCropStart = 0;
        int arpCropEnd = 0;
        float arpBaseRatio = 1.0f;
        VocoderEngine vocoder;
        juce::AudioBuffer<float> vocoderCapture;
        int vocoderCaptured = 0;
        juce::AudioBuffer<float> vocoderInput;
        juce::AudioBuffer<float> vocoderCarrierBus;
        juce::AudioBuffer<float> vocoderDrone;
        juce::AudioBuffer<float> vocoderWet;
        // The metronome's click, rendered apart and added last, after the meters, the spectrum,
        // and every tap have read the sound, so nothing inside the app hears it.
        juce::AudioBuffer<float> clickScratch;
        float vocoderDroneGain = 1.0f;
        int vocoderPrintCount = 0;
        std::atomic<int> vocoderRoute { 1 };
        std::atomic<int> vocoderSource { 0 };
        std::atomic<float> vocoderMix { 0.8f };
        std::atomic<float> vocoderSharp { 0.35f };
        std::atomic<float> vocoderSustain { 0.8f };
        std::atomic<float> vocoderFill { 0.25f };
        std::atomic<float> vocoderFormant { 0.0f };
        std::atomic<bool> vocoderOn { false };
        std::atomic<int> vocoderReset { 0 };
        CompEngine comp;
        std::atomic<bool> compOn { false };
        std::atomic<float> compThreshold { -18.0f };
        std::atomic<float> compRatio { 4.0f };
        std::atomic<float> compAttack { 12.0f };
        std::atomic<float> compRelease { 140.0f };
        std::atomic<float> compMakeup { 0.0f };
        std::atomic<bool> deEssOn { false };
        std::atomic<float> deEssFreq { 6000.0f };
        std::atomic<float> deEssThreshold { -30.0f };
        std::atomic<float> deEssRange { 6.0f };
        std::atomic<bool> deEssListen { false };
        std::atomic<float> deEssDb { 0.0f };
        std::atomic<float> busDeEssDb[7] {};
        std::atomic<int> compReset { 0 };
        std::atomic<float> grDb { 0.0f };
        juce::SpinLock eqLock;
        EqEngine eqBands;
        EqSettings eqSettings;
        std::atomic<int> eqReset { 0 };
        DriveEngine drive;
        std::atomic<bool> driveOn { false };
        std::atomic<float> driveAmount { 0.35f };
        std::atomic<float> driveFilter { 0.75f };
        std::atomic<float> driveMix { 0.8f };
        std::atomic<int> driveMode { 0 };
        std::atomic<int> driveWave { 0 };
        std::atomic<int> driveReset { 0 };
        LimitEngine limit;
        // The Master device, on the whole output after the master fader.
        MasterChain master;
        std::atomic<bool> limitOn { false };
        std::atomic<float> limitThreshold { -3.0f };
        std::atomic<float> limitRelease { 80.0f };
        std::atomic<float> limitCeiling { -0.3f };
        std::atomic<float> limitGain { 0.0f };
        std::atomic<int> limitReset { 0 };
        std::atomic<float> limitGr { 0.0f };
        float rolloffHighHz = 0.0f;
        int rolloffCurve = 1;
        juce::SpinLock beatLock;
        std::shared_ptr<juce::AudioBuffer<float>> beatAudio;
        int beatGeneration = 0;
        int beatReadPosition = 0;
        double beatReadCursor = 0.0;
        std::atomic<int> beatSourceBpm { 120 };
        bool beatVoiceOn = false;
        bool beatVoiceLoop = true;
        float beatVoiceGain = 0.8f;
        std::atomic<bool> beatAudible { false };
        std::atomic<float> beatBlock { 0.0f };
        std::atomic<float> vocoderBlock { 0.0f };
        std::atomic<float> vocoderBus { 1.0f };
        ArrangeEngine arrangeEngine;
        LooperEngine looperEngine;
        juce::AudioBuffer<float> looperInput;
        juce::AudioBuffer<float> looperOut;
        std::atomic<bool> looperMic { false };
        // Live copies of each part of the mix, for the spectrum, the EQ, and the tuner.
        LiveTaps taps;
        // The tuner listens to the microphone, so the input is captured.
        std::atomic<bool> tunerMic { false };
        XyFilterEngine xyFilter;
        int xyLastTarget = -1;
        juce::SpinLock xyLock;
        XyFilterSettings xySettings;
        AutoTuneEngine autoTuneEngine;
        juce::SpinLock autoTuneLock;
        AutoTuneSettings autoTuneSettings;
        MidiFxSettings autoTuneScale;
        std::atomic<bool> autoTuneActive { false };
        juce::AudioBuffer<float> autoTuneOut;
        int autoTunePrintCount = 0;
        std::atomic<int> beatCursor { 0 };
        std::atomic<int> beatSamples { 0 };
        std::atomic<DrumRack*> drumMix { nullptr };
        std::atomic<double> drumBpm { 120.0 };
        std::atomic<KeyboardSynth*> keyMix { nullptr };
        std::atomic<SamplePiano*> samplerMix { nullptr };
    };

    class LevelMeter : public juce::Component,
                       private juce::Timer
    {
    public:
        LevelMeter();
        void setTap (OutputLevel* next);

        std::function<void()> onHide;
        std::function<void()> onSide;

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

    private:
        void timerCallback() override;

        OutputLevel* tap = nullptr;
        float shown = 0.0f;
        int clipHold = 0;
        float clipPeakDb = -96.0f;
        float numberDb = -96.0f;
        int numberHold = 0;
        juce::String readout { "-inf dBFS" };
    };

    class WorkBar : public juce::Component,
                    public juce::SettableTooltipClient,
                    private juce::Timer
    {
    public:
        void setWork (double nextFraction, juce::Colour nextColour);
        void paint (juce::Graphics&) override;
        void visibilityChanged() override;
        void mouseEnter (const juce::MouseEvent&) override { if (onHover) onHover (true); }
        void mouseExit (const juce::MouseEvent&) override { if (onHover) onHover (false); }
        // Hovering shows what the bar is waiting on.
        std::function<void (bool over)> onHover;

    private:
        void timerCallback() override;

        double fraction = -1.0;
        juce::Colour colour { 0xffe7e9ea };
        float phase = 0.0f;
    };

    OutputLevel outputLevel;
    LevelMeter levelMeter;
    bool meterHidden = false;
    bool meterVertical = false;
    bool browserHidden = false;
    // Parts of the work column the person hid: the wave, the device buttons (their open
    // devices stay), the clip list, and the input, output, and save-format rows.
    bool waveHidden = false;
    bool devicesHidden = false;
    bool clipsHidden = false;
    bool ioHidden = false;
    bool exportHidden = false;
    bool transportHidden = false;
    // The icons at the right of the menu row.
    bool ticksHidden = false;
    enum HidePart { hideWave = 80, hideDevices, hideClips, hideIo, hideBrowser, hideTransport, hidePlayhead, hideExport, hideTicks };
    bool playheadHidden = false;
    // The effect buses of the Synth and the Sampler (see effectBusName).
    static constexpr int synthBus = 2;
    static constexpr int samplerBus = 4;
    void addHideItems (juce::PopupMenu& menu);
    bool handleHideCommand (int id);
    void showHideMenu();
    // The wave's right-click menu: export or bounce the clip shown, then the window menu.
    void showWaveMenu();
    // A copy of a clip with its Edit changes and devices written into the audio, added under it.
    void bounceClip (const juce::String& id);
    void setPartHidden (int part, bool hidden);
    bool tooltipsOn = false;
    bool infoRowLive = false;
    void setTooltips (bool on);
    bool infoRowWanted() const;
    void noteInfoRow();
    void setLevelMeterHidden (bool hidden);
    void setLevelMeterVertical (bool vertical);
    void setBrowserHidden (bool hidden);
    WorkBar workBar;
    // What the loading bar is waiting on, shown when it is hovered.
    juce::String workText;
    bool workShown = false;
    std::shared_ptr<std::atomic<bool>> updateLife;
    juce::Label updateLabel;
    juce::TextButton updateButton { "Update" };
    bool updateShown = false;
    bool updateBusy = false;
    bool updateChecking = false;
    juce::String updateVersion;
    juce::String updateUrl;
    bool workHidePending = false;
    int workGeneration = 0;
    juce::uint32 workShownAt = 0;
    int saveInFlight = 0;
    int saveBatchDone = 0;
    int saveBatchTotal = 0;
    int fetchInFlight = 0;
    double fetchFraction = -1.0;
    int fetchShownPercent = -1;
    class StatusMark : public juce::Component
    {
    public:
        void setDrawable (std::unique_ptr<juce::Drawable> next)
        {
            mark = std::move (next);
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            if (mark != nullptr)
                mark->drawWithin (g, getLocalBounds().toFloat(),
                                  juce::RectanglePlacement::centred, 1.0f);
        }

    private:
        std::unique_ptr<juce::Drawable> mark;
    };

    juce::Label status;
    StatusMark statusMark;
    juce::Rectangle<int> statusLine;
    juce::String statusMessage;
    bool statusHint = false;
    std::vector<std::unique_ptr<juce::MouseListener>> hintListeners;
    std::vector<juce::Component::SafePointer<juce::Component>> hintTargets;

    // Hover copy from setTooltip goes to the info line. No floating tip.
    class TipBar : private juce::Timer
    {
    public:
        explicit TipBar (MainComponent& ownerIn) : owner (ownerIn) { startTimer (80); }
        ~TipBar() override { stopTimer(); }

    private:
        void timerCallback() override;
        MainComponent& owner;
        juce::String posted;
    };

    TipBar tipBar { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
