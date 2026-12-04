#pragma once

#include "ToolUi.h"
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <memory>

// A tempo-length loop that records what you play, one layer at a time. Each
// layer is one pass of the loop. Every finished layer keeps playing, so the
// next pass is played over all of them. The audio thread only reads and
// writes buffers that the message thread made ready beforehand.
class LooperEngine
{
public:
    static constexpr int maxLayers = 8;

    enum class State { empty, waiting, recording, playing, stopped };

    // Source of a recording: 0 is everything you hear apart from the looper and
    // the metronome, 1 is the microphone, 2 is both.
    void setSource (int source) { recordSource.store (juce::jlimit (0, 2, source)); }
    int getSource() const { return recordSource.load(); }

    // Start recording when the first sound arrives instead of straight away.
    void setWaitForSound (bool on) { waitForSound.store (on); }
    bool getWaitForSound() const { return waitForSound.load(); }

    // Prepares a new layer for the next pass. The first layer sets the length.
    // Call on the message thread. Returns false when there is no room.
    bool armLayer (int lengthSamples)
    {
        int length = 0;

        {
            juce::SpinLock::ScopedLockType guard (lock);

            if (count >= maxLayers || armed || recordingNow)
                return false;

            length = count == 0 ? juce::jmax (256, lengthSamples) : loopLength;
        }

        if (length <= 0)
            return false;

        // Made here, outside the lock, so the audio thread never waits on it.
        auto fresh = std::make_shared<juce::AudioBuffer<float>> (2, length);
        fresh->clear();
        juce::SpinLock::ScopedLockType guard (lock);

        if (count >= maxLayers || (count > 0 && length != loopLength))
            return false;

        std::swap (spare, fresh);

        if (count == 0)
        {
            loopLength = length;
            cursor = 0;
            pendingStart = true;
        }

        armed = true;

        // Later layers wait for the top of the loop, so they line up with the first.
        if (count > 0)
            playingNow = true;

        stateNow.store ((int) State::waiting);
        stopNext = false;
        return true;
    }

    // Leaves the take that is recording, without keeping it.
    void cancelRecording()
    {
        juce::SpinLock::ScopedLockType guard (lock);
        armed = false;
        recordingNow = false;

        if (count == 0)
        {
            loopLength = 0;
            cursor = 0;
            stateNow.store ((int) State::empty);
        }
        else
            stateNow.store (playingNow ? (int) State::playing : (int) State::stopped);
    }

    void setPlaying (bool on)
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (count == 0 && ! recordingNow)
            return;

        playingNow = on;

        if (! on)
        {
            armed = false;
            recordingNow = false;
            cursor = 0;
        }

        stateNow.store (recordingNow ? (int) State::recording
                                     : count == 0 ? (int) State::empty
                                                  : on ? (int) State::playing : (int) State::stopped);
    }

    // Takes the newest layer away. Returns the buffer so the caller can let it
    // go on the message thread.
    std::shared_ptr<juce::AudioBuffer<float>> undoLayer()
    {
        juce::SpinLock::ScopedLockType guard (lock);

        if (count <= 0)
            return {};

        --count;
        auto taken = std::move (layers[(size_t) count]);
        layerMuted[(size_t) count].store (false);

        if (count == 0)
        {
            loopLength = 0;
            cursor = 0;
            playingNow = false;
            stateNow.store ((int) State::empty);
        }

        layerCount.store (count);
        return taken;
    }

    // Removes every layer. The buffers are handed back to be freed off the audio thread.
    std::array<std::shared_ptr<juce::AudioBuffer<float>>, maxLayers> clear()
    {
        juce::SpinLock::ScopedLockType guard (lock);
        std::array<std::shared_ptr<juce::AudioBuffer<float>>, maxLayers> taken;

        for (int index = 0; index < maxLayers; ++index)
        {
            taken[(size_t) index] = std::move (layers[(size_t) index]);
            layerMuted[(size_t) index].store (false);
        }

        count = 0;
        loopLength = 0;
        cursor = 0;
        armed = false;
        recordingNow = false;
        playingNow = false;
        layerCount.store (0);
        stateNow.store ((int) State::empty);
        return taken;
    }

    void setLayerMuted (int layer, bool muted)
    {
        if (juce::isPositiveAndBelow (layer, maxLayers))
            layerMuted[(size_t) layer].store (muted);
    }

    bool isLayerMuted (int layer) const
    {
        return juce::isPositiveAndBelow (layer, maxLayers) && layerMuted[(size_t) layer].load();
    }

    void setGain (float gain) { level.store (juce::jlimit (0.0f, 2.0f, gain)); }

    // Mixes every layer of the loop into one buffer, on the message thread.
    bool mixDown (juce::AudioBuffer<float>& dest) const
    {
        std::array<std::shared_ptr<juce::AudioBuffer<float>>, maxLayers> taken;
        int layerTotal = 0;
        int length = 0;

        {
            // Only the layer list is copied under the lock. Finished layers never
            // change, so they are summed after it is let go.
            juce::SpinLock::ScopedLockType guard (lock);
            layerTotal = count;
            length = loopLength;

            for (int index = 0; index < count; ++index)
                if (! layerMuted[(size_t) index].load())
                    taken[(size_t) index] = layers[(size_t) index];
        }

        if (layerTotal <= 0 || length <= 0)
            return false;

        dest.setSize (2, length);
        dest.clear();

        for (const auto& buffer : taken)
            if (buffer != nullptr)
                for (int channel = 0; channel < 2; ++channel)
                    dest.addFrom (channel, 0, *buffer, channel, 0, juce::jmin (length, buffer->getNumSamples()));

        return true;
    }

    // input is what gets recorded, mic is the microphone block (may be null).
    // The loop plays into out. All three start at sample 0 and hold num samples.
    void process (const juce::AudioBuffer<float>& input, const float* const* mic, int micSamples,
                  juce::AudioBuffer<float>& out, int num)
    {
        juce::SpinLock::ScopedLockType guard (lock);
        float loudest = 0.0f;

        if (loopLength <= 0 || num <= 0)
        {
            peak.store (0.0f);
            position.store (0.0f);
            return;
        }

        const int source = recordSource.load();
        const float gain = level.load();
        const int outChannels = juce::jmin (2, out.getNumChannels());
        const int inChannels = input.getNumChannels();

        for (int index = 0; index < num; ++index)
        {
            if (armed && ! recordingNow)
            {
                bool begin = false;

                if (count == 0)
                {
                    // The first layer starts now, or on the first sound.
                    if (! waitForSound.load())
                        begin = true;
                    else
                    {
                        float now = 0.0f;

                        if (source != 1)
                            for (int channel = 0; channel < juce::jmin (2, inChannels); ++channel)
                                now = juce::jmax (now, std::abs (input.getSample (channel, index)));

                        if (source != 0 && mic != nullptr && index < micSamples)
                            now = juce::jmax (now, std::abs (mic[0][index]));

                        begin = now > 0.01f;
                    }

                    if (begin)
                    {
                        cursor = 0;
                        playingNow = true;
                    }
                }
                else
                {
                    // Later layers line up with the top of the loop.
                    begin = cursor == 0;
                }

                if (begin)
                {
                    recordingNow = true;
                    recordFrom = cursor;
                    recorded = 0;
                    stateNow.store ((int) State::recording);
                }
            }

            if (count == 0 && ! recordingNow)
                continue;

            if (recordingNow && spare != nullptr)
            {
                for (int channel = 0; channel < 2; ++channel)
                {
                    float value = 0.0f;

                    if (source != 1 && inChannels > 0)
                        value += input.getSample (juce::jmin (channel, inChannels - 1), index);

                    if (source != 0 && mic != nullptr && index < micSamples)
                        value += mic[channel][index];

                    spare->setSample (channel, cursor, value);
                }

                ++recorded;
            }

            if (playingNow)
            {
                for (int layer = 0; layer < count; ++layer)
                {
                    const auto& buffer = layers[(size_t) layer];

                    if (buffer == nullptr || layerMuted[(size_t) layer].load() || cursor >= buffer->getNumSamples())
                        continue;

                    for (int channel = 0; channel < outChannels; ++channel)
                    {
                        const float value = buffer->getSample (channel, cursor) * gain;
                        out.addSample (channel, index, value);
                        loudest = juce::jmax (loudest, std::abs (value));
                    }
                }
            }

            if (playingNow || recordingNow)
                ++cursor;

            if (cursor >= loopLength)
            {
                cursor = 0;

                if (recordingNow && recorded >= loopLength && spare != nullptr && count < maxLayers)
                {
                    layers[(size_t) count] = std::move (spare);
                    layerMuted[(size_t) count].store (false);
                    ++count;
                    layerCount.store (count);
                    recordingNow = false;
                    armed = false;
                    finished.fetch_add (1);
                    stateNow.store ((int) State::playing);
                }
            }
        }

        peak.store (loudest);
        position.store ((float) cursor / (float) juce::jmax (1, loopLength));
    }

    State state() const { return (State) stateNow.load(); }
    int layers_() const { return layerCount.load(); }
    int lengthSamples() const
    {
        juce::SpinLock::ScopedLockType guard (lock);
        return loopLength;
    }
    float playPosition() const { return position.load(); }
    float outputPeak() const { return peak.load(); }
    // Counts finished layers. The panel watches it to refresh.
    int finishedCount() const { return finished.load(); }

    // The buffer for the next layer is kept here so the audio thread never makes one.
    bool needsSpare() const
    {
        juce::SpinLock::ScopedLockType guard (lock);
        return spare == nullptr && count > 0 && count < maxLayers;
    }

private:
    mutable juce::SpinLock lock;
    std::array<std::shared_ptr<juce::AudioBuffer<float>>, maxLayers> layers;
    std::array<std::atomic<bool>, maxLayers> layerMuted {};
    std::shared_ptr<juce::AudioBuffer<float>> spare;
    int count = 0;
    int loopLength = 0;
    int cursor = 0;
    int recordFrom = 0;
    int recorded = 0;
    bool armed = false;
    bool recordingNow = false;
    bool playingNow = false;
    bool pendingStart = false;
    bool stopNext = false;
    std::atomic<int> recordSource { 0 };
    std::atomic<bool> waitForSound { true };
    std::atomic<float> level { 1.0f };
    std::atomic<int> stateNow { (int) State::empty };
    std::atomic<int> layerCount { 0 };
    std::atomic<int> finished { 0 };
    std::atomic<float> peak { 0.0f };
    std::atomic<float> position { 0.0f };
};

// The looper's own controls. It sits under the beat box in the Looper section.
class LooperStrip : public juce::Component,
                    private juce::Timer
{
public:
    std::function<void()> onRecord;   // arm the next layer, or cancel the one waiting
    std::function<void()> onPlay;     // play or stop the layers
    std::function<void()> onUndo;
    std::function<void()> onClear;
    std::function<void()> onPrint;    // put the loop in the clip list
    std::function<void (int bars)> onBars;
    std::function<void (int source)> onSource;
    std::function<void (bool wait)> onWait;
    std::function<void (int layer)> onLayerClick;
    std::function<void()> onRecordingDone;  // a layer was kept or let go

    explicit LooperStrip (LooperEngine& engineIn) : engine (engineIn)
    {
        setOpaque (true);
        const int choices[] = { 4, 8, 16, 32 };

        for (int index = 0; index < 4; ++index)
        {
            auto& button = barButtons[index];
            button.setButtonText (juce::String (choices[index]));
            styleToolUiButton (button, false);
            button.setTooltip ("Loop length: " + juce::String (choices[index]) + " bars at the current tempo. The first layer sets it.");
            button.onClick = [this, index, choices] { if (onBars) onBars (choices[index]); };
            addAndMakeVisible (button);
        }

        recordButton.setTooltip ("Record a layer. The first one starts on your first sound (or at once with Wait off) and lasts the bars you picked. Later layers start at the top of the loop. Click again to cancel a layer that is waiting.");
        recordButton.onClick = [this] { if (onRecord) onRecord(); };
        addAndMakeVisible (recordButton);

        for (auto* button : { &playButton, &undoButton, &clearButton, &printButton, &waitButton })
        {
            styleToolUiButton (*button, button == &waitButton);
            addAndMakeVisible (*button);
        }

        playButton.setButtonText ("Play");
        playButton.setTooltip ("Play or stop the recorded layers.");
        playButton.onClick = [this] { if (onPlay) onPlay(); };
        undoButton.setButtonText ("Undo");
        undoButton.setTooltip ("Take away the newest layer.");
        undoButton.onClick = [this] { if (onUndo) onUndo(); };
        clearButton.setButtonText ("Clear");
        clearButton.setTooltip ("Remove every layer.");
        clearButton.onClick = [this] { if (onClear) onClear(); };
        printButton.setButtonText ("To clip");
        printButton.setTooltip ("Put the loop, every layer you hear, in the clip list.");
        printButton.onClick = [this] { if (onPrint) onPrint(); };
        waitButton.setButtonText ("Wait");
        waitButton.setTooltip ("On: the first layer starts when the first sound arrives. Off: it starts as soon as you press Rec.");
        waitButton.onClick = [this] { if (onWait) onWait (waitButton.getToggleState()); };

        styleToolUiCombo (sourceBox);
        sourceBox.addItem ("Record what plays", 1);
        sourceBox.addItem ("Record the mic", 2);
        sourceBox.addItem ("Record both", 3);
        sourceBox.setTooltip ("What a layer records: the instruments and clips you play, your microphone, or both. The looper and the metronome are never recorded.");
        sourceBox.onChange = [this] { if (! quiet && onSource) onSource (sourceBox.getSelectedId() - 1); };
        addAndMakeVisible (sourceBox);

        styleToolUiLabel (stateLabel, 12.5f, true);
        addAndMakeVisible (stateLabel);
        startTimerHz (20);
    }

    void setBars (int bars)
    {
        shownBars = bars;

        for (int index = 0; index < 4; ++index)
            barButtons[index].setToggleState ((4 << index) == bars, juce::dontSendNotification);
    }

    void setSource (int source)
    {
        quiet = true;
        sourceBox.setSelectedId (juce::jlimit (0, 2, source) + 1, juce::dontSendNotification);
        quiet = false;
    }

    void setWait (bool on) { waitButton.setToggleState (on, juce::dontSendNotification); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);

        // The loop position, and one cell per layer. A muted layer is dim.
        auto bar = laneArea.toFloat();

        if (bar.isEmpty())
            return;

        g.setColour (juce::Colour (0xff0c0c0c));
        g.fillRoundedRectangle (bar, 4.0f);
        const int layers = engine.layers_();
        const auto state = engine.state();
        const float cellW = bar.getWidth() / (float) LooperEngine::maxLayers;

        for (int layer = 0; layer < LooperEngine::maxLayers; ++layer)
        {
            auto cell = juce::Rectangle<float> (bar.getX() + cellW * (float) layer, bar.getY(), cellW, bar.getHeight()).reduced (2.0f, 3.0f);
            const bool filled = layer < layers;
            const bool recordingThis = layer == layers && state == LooperEngine::State::recording;
            const bool muted = engine.isLayerMuted (layer);

            if (filled)
                g.setColour (muted ? juce::Colour (0xff22282a) : juce::Colour (0xff3a4046));
            else if (recordingThis)
                g.setColour (juce::Colour (0xff8f2d2d));
            else
                g.setColour (juce::Colour (0xff16181a));

            g.fillRoundedRectangle (cell, 3.0f);
            g.setColour (filled && ! muted ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (filled ? (muted ? "Muted" : "Layer " + juce::String (layer + 1)) : (recordingThis ? "Rec" : ""),
                        cell, juce::Justification::centred, false);
        }

        if (engine.lengthSamples() > 0)
        {
            const float x = bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, engine.playPosition());
            g.setColour (juce::Colour (0xffe7e9ea));
            g.fillRect (juce::Rectangle<float> (x - 1.0f, bar.getY(), 2.0f, bar.getHeight()));
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8, 2);
        auto row = area.removeFromTop (26);

        for (auto& button : barButtons)
        {
            button.setBounds (row.removeFromLeft (34));
            row.removeFromLeft (4);
        }

        row.removeFromLeft (8);
        recordButton.setBounds (row.removeFromLeft (44));
        row.removeFromLeft (4);
        playButton.setBounds (row.removeFromLeft (52));
        row.removeFromLeft (4);
        undoButton.setBounds (row.removeFromLeft (50));
        row.removeFromLeft (4);
        clearButton.setBounds (row.removeFromLeft (50));
        row.removeFromLeft (4);
        printButton.setBounds (row.removeFromLeft (64));
        area.removeFromTop (6);
        auto second = area.removeFromTop (24);
        sourceBox.setBounds (second.removeFromLeft (156));
        second.removeFromLeft (6);
        waitButton.setBounds (second.removeFromLeft (52));
        second.removeFromLeft (10);
        stateLabel.setBounds (second);
        area.removeFromTop (6);
        laneArea = area.removeFromTop (juce::jmin (26, area.getHeight()));
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        if (! laneArea.contains (event.getPosition()) || ! event.mouseWasClicked())
            return;

        const float cellW = (float) laneArea.getWidth() / (float) LooperEngine::maxLayers;
        const int layer = (int) ((float) (event.x - laneArea.getX()) / juce::jmax (1.0f, cellW));

        if (layer >= 0 && layer < engine.layers_() && onLayerClick)
            onLayerClick (layer);
    }

private:
    void timerCallback() override
    {
        const auto state = engine.state();
        const bool recording = state == LooperEngine::State::recording;
        const bool waiting = state == LooperEngine::State::waiting;
        const bool busy = recording || waiting;

        if (wasBusy && ! busy && onRecordingDone)
            onRecordingDone();

        wasBusy = busy;
        ++ticks;
        recordButton.setArmed (recording || waiting);
        recordButton.setBlink (waiting && (ticks / 6) % 2 == 1);
        const bool playing = state == LooperEngine::State::playing || recording
                          || (waiting && engine.layers_() > 0);
        playButton.setButtonText (playing ? "Stop" : "Play");
        playButton.setEnabled (engine.layers_() > 0);
        undoButton.setEnabled (engine.layers_() > 0);
        clearButton.setEnabled (engine.layers_() > 0 || recording || waiting);
        printButton.setEnabled (engine.layers_() > 0);

        juce::String text;

        if (waiting)
            text = engine.layers_() == 0 ? (engine.getWaitForSound() ? "Waiting for the first sound..." : "Starting...")
                                         : "Layer " + juce::String (engine.layers_() + 1) + " starts at the top of the loop...";
        else if (recording)
            text = "Recording layer " + juce::String (engine.layers_() + 1) + ".";
        else if (engine.layers_() > 0)
            text = juce::String (engine.layers_()) + (engine.layers_() == 1 ? " layer" : " layers") + (playing ? ", playing." : ", stopped.");
        else
            text = "Press Rec and play. " + juce::String (shownBars) + " bars.";

        if (stateLabel.getText() != text)
            stateLabel.setText (text, juce::dontSendNotification);

        repaint (laneArea.expanded (2));
    }

    LooperEngine& engine;
    juce::TextButton barButtons[4];
    RecordDot recordButton;
    juce::TextButton playButton, undoButton, clearButton, printButton, waitButton;
    juce::ComboBox sourceBox;
    juce::Label stateLabel;
    juce::Rectangle<int> laneArea;
    int shownBars = 4;
    int ticks = 0;
    bool quiet = false;
    bool wasBusy = false;
};
