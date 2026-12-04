#include "MainShared.h"

// MainComponent: MIDI devices, learn, and incoming notes.

void MainComponent::showMidi()
{
    if (midiWindow != nullptr)
    {
        midiWindow->toFront (true);
        refreshMidiPanel();
        return;
    }

    auto* panel = new MidiPanel (*this);
    midiWindow = std::make_unique<MidiWindow> (*this, panel, theme.get());
    midiWindow->setVisible (true);

    if (midiPanel != nullptr)
        midiPanel->grabKeyboardFocus();
}

void MainComponent::closeMidi()
{
    midiLearn.store (0);

    if (midiWindow == nullptr)
        return;

    midiWindow->setLookAndFeel (nullptr);
    midiWindow.reset();
}

void MainComponent::refreshMidiPanel()
{
    if (midiPanel != nullptr)
        midiPanel->refresh();
}

void MainComponent::armMidiLearn (int which)
{
    midiLearn.store (which == 1 || which == 2 ? which : 0);
    setStatus (midiLearn.load() == 1 ? "Press a MIDI key for tap tempo."
                                      : midiLearn.load() == 2 ? "Press the MIDI key for pad 1."
                                                              : "MIDI learn off.");
    refreshMidiPanel();
}

void MainComponent::storeMidi()
{
    storeStringProperty ("midiDevice", midiDeviceId);
    storeIntProperty ("midiTap", midiTapNote.load());
    storeIntProperty ("midiDrum", midiDrumBase.load());
    storeFlag ("midiDrums", midiDrumsOn.load());
    storeFlag ("midiKeys", midiKeysOn.load());
    storeStringProperty ("midiPadNotes", drumRack.padNotesText());
}

void MainComponent::openMidiDevice (const juce::String& identifier, bool announce)
{
    if (midiInput != nullptr)
    {
        midiInput->stop();
        midiInput.reset();
    }

    midiDeviceId = identifier;

    if (identifier.isNotEmpty())
    {
        if (midiCatch == nullptr)
            midiCatch = std::make_unique<MidiCatch> (*this);

        midiInput = juce::MidiInput::openDevice (identifier, midiCatch.get());

        if (midiInput != nullptr)
            midiInput->start();
        else if (announce)
            setStatus ("That MIDI device is not available.");
    }

    storeMidi();
    refreshMidiPanel();
}

void MainComponent::handleMidi (const juce::MidiMessage& message)
{
    // Map comes first: a linked knob, fader, or key moves its control instead of playing.
    if (auto* map = midiMap.get())
        if (map->incoming (message))
            return;

    const int note = message.getNoteNumber();
    const float velocity = message.getFloatVelocity();
    const bool samplerKeys = midiKeysTarget.load() == 1;

    if (message.isNoteOn())
    {
        const int learn = midiLearn.load();

        if (learn == 3)
        {
            const int pad = midiLearnPad.load();
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), note, pad]
            {
                if (safe == nullptr)
                    return;

                safe->midiLearn.store (0);
                safe->midiLearnPad.store (-1);
                safe->drumRack.setPadNote (pad, note);
                safe->setStatus ("Pad " + juce::String (pad + 1) + " plays from " + safe->keyboard.midiNoteName (note) + ".");
            });
            return;
        }

        if (learn == 1 || learn == 2)
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), note, learn]
            {
                if (safe == nullptr)
                    return;

                if (learn == 1)
                    safe->midiTapNote.store (note);
                else
                    safe->midiDrumBase.store (note);

                safe->midiLearn.store (0);
                safe->storeMidi();
                safe->refreshMidiPanel();
                safe->setStatus (learn == 1 ? "Tap tempo is " + safe->keyboard.midiNoteName (note) + "."
                                            : "Drum rack starts at " + safe->keyboard.midiNoteName (note) + ".");
            });
            return;
        }

        if (note == midiTapNote.load())
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (safe != nullptr)
                    safe->tapTempo();
            });
            return;
        }

        // A pad given its own note always plays from it; the drum keys play the rest.
        const int pad = drumRack.padForNote (note, midiDrumBase.load(), midiDrumsOn.load());

        if (pad >= 0)
        {
            drumRack.trigger (pad, velocity);
            return;
        }

        if (midiKeysOn.load())
        {
            if (samplerKeys)
                sampler.noteOn (note, velocity);
            else
                keyboard.noteOn (note, velocity);
        }
    }
    else if (message.isNoteOff())
    {
        const int pad = drumRack.padForNote (note, midiDrumBase.load(), midiDrumsOn.load());

        if (pad >= 0)
        {
            drumRack.release (pad);
            return;
        }

        // Both, so a key held while the target changed still lets go.
        keyboard.noteOff (note);
        sampler.noteOff (note);
    }
    else if (message.isPitchWheel())
    {
        // A keyboard's wheels move the synth's wheels; the wheels follow on screen.
        keyboard.setBend ((float) (message.getPitchWheelValue() - 8192) / 8192.0f);
        sampler.setBend ((float) (message.getPitchWheelValue() - 8192) / 8192.0f);
    }
    else if (message.isControllerOfType (1))
    {
        keyboard.setModWheel ((float) message.getControllerValue() / 127.0f);
        sampler.setModWheel ((float) message.getControllerValue() / 127.0f);
    }
    else if (message.isSustainPedalOn() || message.isSustainPedalOff())
    {
        sampler.setSustainPedal (message.isSustainPedalOn());
    }
}

void MainComponent::showHotkeys()
{
    if (hotkeysWindow != nullptr)
    {
        hotkeysWindow->toFront (true);

        if (hotkeysPanel != nullptr)
            hotkeysPanel->refresh();

        return;
    }

    auto* panel = new HotkeysPanel (*this);
    hotkeysWindow = std::make_unique<HotkeysWindow> (*this, panel, theme.get());
    hotkeysWindow->setVisible (true);

    if (hotkeysPanel != nullptr)
        hotkeysPanel->grabKeyboardFocus();
}
