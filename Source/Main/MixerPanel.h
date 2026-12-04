#pragma once

// Included by MainShared.h, which brings in what this needs first.

class MixerPanel : public juce::Component, private juce::Timer
{
public:
    explicit MixerPanel (MainComponent& ownerIn) : owner (ownerIn)
    {
        setOpaque (true);

        auto addFader = [this] (Fader& fader, const juce::String& name, double resetDb)
        {
            fader.resetDb = resetDb;
            addAndMakeVisible (fader);
            fader.name.setText (name, juce::dontSendNotification);
        };

        addFader (outFader, "Out", 0.0);
        addFader (inFader, "In", -60.0);
        addFader (deskFader, "Desktop", 0.0);
        addFader (browserFader, "Browser", 0.0);
        addFader (drumFader, "Drums", 0.0);
        addFader (seqFader, "Seq", 0.0);
        addFader (synthFader, "Synth", 0.0);
        addFader (rollFader, "Piano", 0.0);
        addFader (samplerFader, "Sampler", 0.0);
        addFader (beatFader, "Looper", 0.0);
        addFader (vocoderFader, "Vocoder", 0.0);
        addFader (masterFader, "Master", 0.0);

        // These four also drive the 0 to 1 dials and the page's own volume, so they stop at 0 dB.
        for (auto* fader : { &outFader, &inFader, &deskFader, &browserFader })
            fader->topDb = 0.0;

        for (int track = 0; track < arrangeTracks; ++track)
            addFader (trackFader[track], juce::String (track + 1), 0.0);

        outFader.onMute = [this]
        {
            owner.toggleOutputMute();
            syncFromOwner();
        };
        inFader.onMute = [this]
        {
            owner.toggleInputMute();
            syncFromOwner();
        };
        deskFader.onMute = [this]
        {
            owner.toggleDesktopMute();
            syncFromOwner();
        };
        browserFader.onMute = [this]
        {
            owner.togglePageMute();
            syncFromOwner();
        };
        outFader.setTooltip ("Out. How loud a clip plays. 0 is full and 60 is off. The bar is the clip. The line is the level. Drag the number by 0.1, or click it to type. Click Out to mute.");
        inFader.setTooltip ("In. How loud the microphone or line is in a recording. It starts off. The bar is the incoming line, before this fader. Drag the number by 0.1, or click it to type. Click In to mute.");
        deskFader.setTooltip ("Desktop. How loud Desktop Audio is in a recording. 0 is full and 60 is off. The bar is the desktop sound, before this fader. Click Desktop to mute.");
        browserFader.setTooltip ("Browser. How loud the page is. A saved sample stays dry. The page plays on its own, so this fader has no bar. Click Browser to mute the page. That mute does not mute the list.");
        drumFader.setTooltip ("Drums. How loud the pads are. 0 is full and 60 is off. The bar is a pad hit.");
        seqFader.setTooltip ("Sequencer. How loud a playing pattern is. Pad hits keep the Drums level. The bar is the pattern.");
        synthFader.setTooltip ("Synth. How loud the keyboard is. 0 is full and 60 is off. The piano roll has its own fader.");
        rollFader.setTooltip ("Piano. How loud the piano roll is. 0 is full and 60 is off. The bar is the piano roll. The synth keyboard has its own fader.");
        samplerFader.setTooltip ("Sampler. How loud the sample piano is. 0 is full and 60 is off. The bar is the sampler. The Level knob on Sampler still shapes the sound.");
        beatFader.setTooltip ("Looper. How loud the looper is: the dropped beat and every recorded layer. 0 is full and 60 is off. The bar is the looper.");
        vocoderFader.setTooltip ("Vocoder. How loud the vocoded sound is. 0 is full and 60 is off.");
        masterFader.setTooltip ("Master. Unity is 0. The bar is the output. The line is the level. Drag the number by 0.1, or click it to type.");

        for (int track = 0; track < arrangeTracks; ++track)
            trackFader[track].setTooltip ("Track " + juce::String (track + 1) + ". How loud this arrange track is. 0 is full and 60 is off.");

        outFader.onChange = [this] (double gain, bool store)
        {
            if (owner.matchPageVolume)
                owner.setMatchTrim (gain, store);

            owner.outputVolume = gain;

            if (gain > 0.0005)
            {
                owner.previewMuted = false;
                owner.previewHeld = gain;
            }

            owner.outDial.setValue (gain, juce::dontSendNotification);
            owner.outDial.setDimmed (owner.previewMuted || gain <= 0.0005);
            outFader.setMuted (owner.previewMuted);
            owner.applyClipGain();
            owner.refreshClipVolume();

            if (store)
                storeLevel ("previewVolume", owner.outputVolume, "previewMuted", owner.previewMuted);
        };
        inFader.onChange = [this] (double gain, bool store)
        {
            owner.inputLevel = gain;

            if (gain > 0.0005)
            {
                owner.inputMuted = false;
                owner.inputHeld = gain;
            }

            owner.inDial.setValue (gain, juce::dontSendNotification);
            owner.inDial.setDimmed (owner.inputMuted || gain <= 0.0005);
            inFader.setMuted (owner.inputMuted);
        deskFader.setMuted (owner.desktopMuted);
            owner.publishInputGain();

            if (store)
                storeLevel ("inputVolume", owner.inputLevel, "inputMuted", owner.inputMuted);
        };
        deskFader.onChange = [this] (double gain, bool store)
        {
            owner.desktopLevel = gain;

            if (gain > 0.0005)
            {
                owner.desktopMuted = false;
                owner.desktopHeld = gain;
            }

            deskFader.setMuted (owner.desktopMuted);
            owner.publishDesktopGain();

            if (store)
                storeLevel ("desktopVolume", owner.desktopLevel, "desktopMuted", owner.desktopMuted);
        };
        browserFader.onChange = [this] (double gain, bool store)
        {
            if (gain > 0.0005)
            {
                owner.pageMuted = false;
                owner.pageVolumeHeld = gain;
            }

            owner.pageVolumeDial.setValue (gain, juce::dontSendNotification);
            owner.pageVolumeDial.setDimmed (owner.pageMuted || gain <= 0.0005);
            browserFader.setMuted (owner.pageMuted);
            owner.refreshVolumeIcons();
            owner.pushPageVolume();
            owner.applyClipGain();

            if (store)
                storeLevel ("pageVolume", gain, "pageMuted", owner.pageMuted);
        };
        drumFader.onChange = [this] (double gain, bool store)
        {
            owner.drumVolume = gain;
            owner.drumRack.setBusGain ((float) gain);

            if (store)
                storeUnitProperty ("drumVolume", (float) gain, mixerMaxGain);
        };
        seqFader.onChange = [this] (double gain, bool store)
        {
            owner.sequenceVolume = gain;
            owner.drumRack.setSequenceGain ((float) gain);

            if (store)
                storeUnitProperty ("sequenceVolume", (float) gain, mixerMaxGain);
        };
        synthFader.onChange = [this] (double gain, bool store)
        {
            juce::ignoreUnused (store);
            owner.keyboard.setLevel ((float) gain);
        };
        synthFader.onBegin = [this] { owner.keyboard.beginEdit(); };
        synthFader.onEnd = [this] { owner.keyboard.endEdit(); };
        rollFader.onChange = [this] (double gain, bool store)
        {
            juce::ignoreUnused (store);
            owner.keyboard.setRollLevel ((float) gain);
        };
        rollFader.onBegin = [this] { owner.keyboard.beginEdit(); };
        rollFader.onEnd = [this] { owner.keyboard.endEdit(); };
        samplerFader.onChange = [this] (double gain, bool store)
        {
            owner.samplerVolume = juce::jlimit (0.0, (double) mixerMaxGain, gain);
            owner.sampler.setBusGain ((float) owner.samplerVolume);

            if (store)
                storeUnitProperty ("samplerVolume", (float) owner.samplerVolume, mixerMaxGain);
        };
        beatFader.onChange = [this] (double gain, bool store)
        {
            owner.beatLevel = (float) juce::jlimit (0.0, (double) mixerMaxGain, gain);
            owner.outputLevel.setBeatGain (owner.heardBeatLevel());

            if (store)
                storeUnitProperty ("beatLevel", owner.beatLevel, mixerMaxGain);
        };
        masterFader.onChange = [this] (double gain, bool store)
        {
            owner.masterVolume = gain;
            owner.outputLevel.setMasterGain ((float) gain);
            owner.refreshClipVolume();

            if (store)
                storeUnitProperty ("masterVolume", (float) gain, mixerMaxGain);
        };
        vocoderFader.onChange = [this] (double gain, bool store)
        {
            owner.vocoderLevel = (float) juce::jlimit (0.0, (double) mixerMaxGain, gain);
            owner.outputLevel.setVocoderLevel (owner.vocoderLevel);

            if (store)
                storeUnitProperty ("vocoderLevel", owner.vocoderLevel, mixerMaxGain);
        };

        for (int track = 0; track < arrangeTracks; ++track)
        {
            trackFader[track].onChange = [this, track] (double gain, bool store)
            {
                owner.trackGain[track] = (float) juce::jlimit (0.0, (double) mixerMaxGain, gain);
                owner.outputLevel.setArrangeGains (owner.trackGain);

                if (store)
                {
                    const auto key = "trackVolume" + juce::String (track);
                    storeUnitProperty (key.toRawUTF8(), owner.trackGain[track], mixerMaxGain);
                }
            };
        }

        matchBox.setButtonText ("Match browser volume");
        matchBox.setClickingTogglesState (true);
        matchBox.setMouseClickGrabsKeyboardFocus (false);
        matchBox.setTooltip ("Playback only. Drops Out to the level you hear in the browser, including the Windows volume. Raise or lower Out from there and it is remembered. The saved sample stays dry.");
        matchBox.onClick = [this]
        {
            owner.matchPageButton.setToggleState (matchBox.getToggleState(), juce::sendNotificationSync);
        };
        addAndMakeVisible (matchBox);
        tracksBox.setButtonText ("Tracks");
        tracksBox.setClickingTogglesState (true);
        tracksBox.setToggleState (owner.mixerTracks, juce::dontSendNotification);
        tracksBox.setMouseClickGrabsKeyboardFocus (false);
        tracksBox.setTooltip ("Show the eight arrange tracks under the mixer.");
        tracksBox.onClick = [this]
        {
            owner.mixerTracks = tracksBox.getToggleState();
            storeFlag ("mixerTracks", owner.mixerTracks);
            owner.resized();
        };
        addAndMakeVisible (tracksBox);

       #if JUCE_WINDOWS
        desktopBox.setButtonText ("Desktop audio");
        desktopBox.setClickingTogglesState (true);
        desktopBox.setMouseClickGrabsKeyboardFocus (false);
        desktopBox.setTooltip ("Record Desktop Audio together with the microphone or line.");
        desktopBox.onClick = [this] { owner.setDesktopMix (desktopBox.getToggleState()); };
        addAndMakeVisible (desktopBox);
       #endif

        refreshStrip();
        startTimerHz (30);
    }

    void refreshStrip()
    {
        resized();
    }

    void syncFromOwner()
    {
        const double browser = owner.pageVolumeDial.getValue();
        outFader.setGain (owner.outputVolume, false);
        inFader.setGain (owner.inputLevel, false);
        deskFader.setGain (owner.desktopLevel, false);
        browserFader.setGain (browser, false);
        drumFader.setGain (owner.drumVolume, false);
        seqFader.setGain (owner.sequenceVolume, false);
        synthFader.setGain (owner.keyboard.getLevel(), false);
        rollFader.setGain (owner.keyboard.getRollLevel(), false);
        samplerFader.setGain (owner.samplerVolume, false);
        beatFader.setGain (owner.beatLevel, false);
        masterFader.setGain (owner.masterVolume, false);
        vocoderFader.setGain (owner.vocoderLevel, false);

        for (int track = 0; track < arrangeTracks; ++track)
            trackFader[track].setGain (owner.trackGain[track], false);

        tracksBox.setToggleState (owner.mixerTracks, juce::dontSendNotification);
        outFader.setMuted (owner.previewMuted);
        inFader.setMuted (owner.inputMuted);
        deskFader.setMuted (owner.desktopMuted);
        browserFader.setMuted (owner.pageMuted);
        matchBox.setToggleState (owner.matchPageVolume, juce::dontSendNotification);
       #if JUCE_WINDOWS
        desktopBox.setToggleState (owner.recordDesktopAudio, juce::dontSendNotification);
       #endif
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);

        if (scaleColumn.isEmpty())
            return;

        // The marks line up with the fader travel: under the name, above the number.
        auto track = scaleColumn.toFloat();
        track.removeFromTop (20.0f);
        track.removeFromBottom (26.0f);
        g.setFont (juce::FontOptions (10.0f));
        g.setColour (juce::Colour (0xff9197a1));
        const int marks[] = { -6, 0, 12, 24, 36, 48, 60 };

        for (int mark : marks)
        {
            const float y = track.getY() + ((float) mark + (float) mixerTopDb) / ((float) mixerTopDb + 60.0f) * track.getHeight();
            g.drawText (mark < 0 ? "+" + juce::String (-mark) : juce::String (mark),
                        juce::Rectangle<float> (track.getX(), y - 6.0f, track.getWidth(), 12.0f),
                        juce::Justification::centredRight, false);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8, 6);
        auto checks = area.removeFromTop (24);
        matchBox.setBounds (checks.removeFromLeft (juce::jmin (210, checks.getWidth())));
       #if JUCE_WINDOWS
        if (checks.getWidth() > 8)
            checks.removeFromLeft (8);

        desktopBox.setBounds (checks.removeFromLeft (juce::jmin (140, checks.getWidth())));
       #endif
        if (checks.getWidth() > 8)
            checks.removeFromLeft (8);

        tracksBox.setVisible (false);
        tracksBox.setBounds ({});
        area.removeFromTop (6);
        scaleColumn = area.removeFromLeft (juce::jmin (22, juce::jmax (0, area.getWidth())));

        if (area.getWidth() > 4)
            area.removeFromLeft (4);

        const int gap = 4;
        Fader* faders[12];
        int columns = 0;
        faders[columns++] = &outFader;
        faders[columns++] = &inFader;
       #if JUCE_WINDOWS
        faders[columns++] = &deskFader;
       #else
        deskFader.setVisible (false);
        deskFader.setBounds ({});
       #endif
        faders[columns++] = &browserFader;
        faders[columns++] = &drumFader;
        faders[columns++] = &seqFader;
        synthFader.setVisible (false);
        synthFader.setBounds ({});
        faders[columns++] = &rollFader;
        faders[columns++] = &samplerFader;
        faders[columns++] = &beatFader;
        faders[columns++] = &vocoderFader;
        faders[columns++] = &masterFader;
        // Share the row by pixel edges. A stride of index * width jumped the
        // later faders by several pixels whenever the column width ticked up.
        const int usable = juce::jmax (0, area.getWidth() - gap * (columns - 1));

        for (int index = 0; index < columns; ++index)
        {
            const int left = area.getX() + (index * usable) / columns + index * gap;
            const int right = area.getX() + ((index + 1) * usable) / columns + index * gap;
            faders[index]->setBounds (left, area.getY(), juce::jmax (0, right - left), area.getHeight());
            faders[index]->showScale = false;
        }

        for (int channel = 0; channel < 7; ++channel)
            for (int slot = 0; slot < 3; ++slot)
            {
                insertBox[channel][slot].setVisible (false);
                insertBox[channel][slot].setBounds ({});
            }

        stripTitle.setVisible (false);
        stripEq.setVisible (false);
        stripFx.setVisible (false);
        stripDyn.setVisible (false);
        stripEqMix.setVisible (false);
        stripFxMix.setVisible (false);
        stripDynMix.setVisible (false);

        for (int index = 0; index < columns; ++index)
        {

            if (index < arrangeTracks)
            {
                trackFader[index].setVisible (false);
                trackFader[index].setBounds ({});
            }
        }
    }

private:
    class Fader : public juce::Component, public juce::SettableTooltipClient, public MidiMappable
    {
    public:
        float midiValue() const override { return (float) juce::jlimit (0.0, 1.0, (db + 60.0) / (mixerTopDb + 60.0)); }
        void midiBegin() override { if (onBegin) onBegin(); }
        void midiMove (float normalised) override { applyDb (mixerQuantizeDb (-60.0 + (mixerTopDb + 60.0) * (double) juce::jlimit (0.0f, 1.0f, normalised)), false); }
        void midiEnd() override { applyDb (db, true); if (onEnd) onEnd(); }
        std::function<void (double gain, bool store)> onChange;
        std::function<void()> onBegin;
        std::function<void()> onEnd;
        std::function<void()> onMute;
        double resetDb = 0.0;
        // The loudest this fader goes. Its scale still runs to mixerTopDb, so 0 dB lines up across the mixer.
        double topDb = mixerTopDb;
        bool showScale = false;
        juce::Label name;

        Fader()
        {
            name.setFont (juce::FontOptions (11.0f));
            name.setMinimumHorizontalScale (1.0f);
            name.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
            name.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
            name.setJustificationType (juce::Justification::centred);
            name.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (name);
            addAndMakeVisible (readout);
            readout.onCommit = [this] (double db, bool store)
            {
                applyDb (db, store);
            };
            readout.onBegin = [this] { if (onBegin) onBegin(); };
            readout.onEnd = [this] { if (onEnd) onEnd(); };
        }

        bool isDragging() const { return dragging || readout.isDragging(); }

        void setGain (double linear, bool notify)
        {
            if (dragging || readout.isDragging())
                return;

            db = mixerQuantizeDb (mixerDbFromGain (linear));
            readout.setDb (db);

            if (notify)
                applyDb (db, false);
            else
                repaint();
        }

        void paint (juce::Graphics& g) override
        {
            auto track = trackBounds();
            g.setColour (juce::Colour (0xff2c3238));
            g.fillRoundedRectangle (track.toFloat(), 2.0f);

            auto yFor = [&] (double shown)
            {
                const double t = juce::jlimit (0.0, 1.0, (mixerTopDb - shown) / (mixerTopDb + 60.0));
                return track.getY() + (int) std::lround (t * (double) track.getHeight());
            };

            // The bar is the sound on this channel. The cap stays the slider.
            // One bar is mono. Two lanes are left and right, shown while the sides differ.
            const auto drawLane = [&] (juce::Rectangle<int> lane, double levelDb)
            {
                const int meterTop = yFor (levelDb);
                const int meterBottom = track.getBottom();

                if (meterBottom - meterTop <= 0 || lane.getWidth() <= 0)
                    return;

                juce::Colour ink = juce::Colour (0xff3cce6e);

                if (levelDb >= -1.5)
                    ink = juce::Colour (0xffff4d3a);
                else if (levelDb >= -12.0)
                    ink = juce::Colour (0xffe6c14a);

                if (muted)
                    ink = juce::Colour (0xff545d63);

                g.setColour (ink);
                g.fillRect (lane.getX(), meterTop, lane.getWidth(), meterBottom - meterTop);
            };

            const auto bar = track.reduced (2, 0);

            if (meterStereo)
            {
                const int laneGap = 2;
                const int laneW = juce::jmax (1, (bar.getWidth() - laneGap) / 2);
                drawLane (bar.withWidth (laneW), meterLeftDb);
                drawLane (bar.withLeft (bar.getRight() - laneW), meterRightDb);
            }
            else
            {
                drawLane (bar, juce::jmax (meterLeftDb, meterRightDb));
            }

            // 0 dB, below the top: a bar past this line is louder than full.
            g.setColour (juce::Colour (0xff9197a1));
            g.fillRect (track.getX() - 3, yFor (0.0), track.getWidth() + 6, 1);

            const int cap = yFor (db);
            g.setColour (muted ? juce::Colour (0xff6e7681) : juce::Colour (0xffe7e9ea));
            g.fillRoundedRectangle ((float) track.getX() - 2.0f, (float) cap - 3.0f, (float) track.getWidth() + 4.0f, 6.0f, 1.5f);

            if (showScale)
            {
                g.setFont (juce::FontOptions (10.0f));
                g.setColour (juce::Colour (0xff9197a1));
                const int marks[] = { -6, 0, 12, 24, 36, 48, 60 };

                for (int mark : marks)
                {
                    const float y = yFor ((double) -mark);
                    g.drawText (mark < 0 ? "+" + juce::String (-mark) : juce::String (mark),
                                juce::Rectangle<float> (0.0f, y - 6.0f, track.getX() - 2.0f, 12.0f),
                                juce::Justification::centredRight, false);
                }
            }
        }

        void resized() override
        {
            auto area = getLocalBounds();
            name.setBounds (area.removeFromTop (16));
            readout.setBounds (area.removeFromBottom (18).reduced (0, 0));
        }

        void setMuted (bool next)
        {
            if (muted == next)
                return;

            muted = next;
            name.setColour (juce::Label::textColourId,
                            muted ? juce::Colour (0xff6e7681) : juce::Colour (0xffe7e9ea));
            repaint();
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (event.y < 16)
            {
                if (onMute)
                    onMute();

                return;
            }

            if (! trackBounds().contains (event.getPosition()))
                return;

            dragging = true;
            setMouseCursor (closedHandCursor());
            if (onBegin) onBegin();
            applyDb (dbFromY ((float) event.y), false);
        }

        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (! dragging)
                return;

            applyDb (dbFromY ((float) event.y), false);
        }

        void mouseUp (const juce::MouseEvent& event) override
        {
            if (! dragging)
                return;

            dragging = false;
            mouseMove (event);
            applyDb (db, true);
            if (onEnd) onEnd();
        }

        void mouseMove (const juce::MouseEvent& event) override
        {
            setMouseCursor (trackBounds().contains (event.getPosition()) ? openHandCursor()
                                                                        : juce::MouseCursor (juce::MouseCursor::NormalCursor));
        }

        // Volume moves only by dragging; a double-click leaves it.
        void mouseDoubleClick (const juce::MouseEvent&) override {}

        void setMeterLevel (float linear)
        {
            meterLeftDb = meterRightDb = mixerQuantizeDb (mixerDbFromGain (linear));
            meterStereo = false;
            repaint();
        }

        void feedMeter (const ChannelMeter::Reading& reading)
        {
            const auto follow = [] (float& shown, float block)
            {
                shown = shown < block ? block : shown * 0.82f;

                if (shown < 0.001f)
                    shown = 0.0f;
            };

            follow (shownLeft, reading.left);
            follow (shownRight, reading.right);

            // Hold two lanes about 1.5 s after the sides last differed, so a stereo sound does not flicker.
            if (reading.stereo)
                stereoHold = 45;
            else if (stereoHold > 0)
                --stereoHold;

            const double left = mixerQuantizeDb (mixerDbFromGain (shownLeft));
            const double right = mixerQuantizeDb (mixerDbFromGain (shownRight));
            const bool stereo = stereoHold > 0;

            if (left == meterLeftDb && right == meterRightDb && stereo == meterStereo)
                return;

            meterLeftDb = left;
            meterRightDb = right;
            meterStereo = stereo;
            repaint();
        }

    private:
        class Readout : public juce::Component
        {
        public:
            std::function<void (double, bool)> onCommit;
            std::function<void()> onBegin;
            std::function<void()> onEnd;

            Readout()
            {
                editor.setJustification (juce::Justification::centred);
                editor.setFont (juce::FontOptions (10.0f));
                editor.setIndents (0, 0);
                editor.setColour (juce::TextEditor::backgroundColourId, juce::Colours::black);
                editor.setColour (juce::TextEditor::textColourId, juce::Colour (0xffe7e9ea));
                editor.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff6e7681));
                editor.setVisible (false);
                editor.onReturnKey = [this] { finishEdit (true); };
                editor.onFocusLost = [this] { finishEdit (false); };
                addChildComponent (editor);
            }

            bool isDragging() const { return dragged; }

            void setDb (double next)
            {
                db = next;

                if (! editor.isVisible())
                    repaint();
            }

            // The fader moved. The open field has to show that level, or the
            // next commit writes the old typed number back over the fader.
            void followDb (double next)
            {
                db = next;

                if (editor.isVisible())
                    editor.setText (juce::String (db, 1), false);
                else
                    repaint();
            }

            void paint (juce::Graphics& g) override
            {
                if (editor.isVisible())
                    return;

                g.setColour (juce::Colour (0xffe7e9ea));
                g.setFont (juce::FontOptions (10.0f));
                g.drawText (juce::String (db, 1), getLocalBounds(), juce::Justification::centred, false);
            }

            void resized() override { editor.setBounds (getLocalBounds()); }

            void editorSlide (const juce::MouseEvent& event)
            {
                if (std::abs (event.getDistanceFromDragStartY()) < 2)
                    return;

                if (! dragged)
                {
                    dragged = true;
                    origin = db;
                    if (onBegin) onBegin();
                }

                const int steps = event.getDistanceFromDragStartY() / 2;
                const double next = mixerQuantizeDb (origin - (double) steps * 0.1);

                if (onCommit)
                    onCommit (next, false);
            }

            void editorSlideEnd()
            {
                if (! dragged)
                    return;

                dragged = false;

                if (onCommit)
                    onCommit (db, true);

                if (onEnd) onEnd();

                if (editor.isVisible())
                {
                    editor.setText (juce::String (db, 1), false);
                    editor.selectAll();
                }
            }

            void mouseDown (const juce::MouseEvent&) override
            {
                dragged = false;
                origin = db;
                if (onBegin) onBegin();
            }

            void mouseDrag (const juce::MouseEvent& event) override
            {
                if (std::abs (event.getDistanceFromDragStartY()) < 2)
                    return;

                dragged = true;
                const int steps = event.getDistanceFromDragStartY() / 2;
                const double next = mixerQuantizeDb (origin - (double) steps * 0.1);

                if (onCommit)
                    onCommit (next, false);
            }

            void mouseUp (const juce::MouseEvent&) override
            {
                if (dragged)
                {
                    if (onCommit)
                        onCommit (db, true);
                }
                else
                {
                    editor.setText (juce::String (db, 1), false);
                    editor.setVisible (true);
                    editor.grabKeyboardFocus();
                    editor.selectAll();
                }

                if (onEnd) onEnd();
            }

            void mouseDoubleClick (const juce::MouseEvent&) override {}

        private:
            void finishEdit (bool keepFocus)
            {
                if (! editor.isVisible())
                    return;

                auto text = editor.getText().trim();

                if (text.endsWithIgnoreCase ("db"))
                    text = text.dropLastCharacters (2).trim();

                double typed = text.getDoubleValue();

                // A bare number is a cut, as the scale reads; a leading + is a boost.
                if (typed > 0.0 && typed <= 60.0 && ! text.startsWith ("+"))
                    typed = -typed;

                if (onCommit)
                    onCommit (mixerQuantizeDb (typed), true);

                editor.setVisible (false);

                if (keepFocus)
                    juce::ignoreUnused (keepFocus);
            }

            class ValueEditor : public juce::TextEditor
            {
            public:
                explicit ValueEditor (Readout& ownerIn) : owner (ownerIn) {}

                void mouseDrag (const juce::MouseEvent& event) override
                {
                    const int across = std::abs (event.getDistanceFromDragStartX());
                    const int along = std::abs (event.getDistanceFromDragStartY());

                    // A vertical drag is still the level slider. A sideways drag
                    // selects the typed number.
                    if (along >= 2 && along >= across)
                    {
                        sliding = true;
                        owner.editorSlide (event);
                        return;
                    }

                    if (! sliding)
                        juce::TextEditor::mouseDrag (event);
                }

                void mouseUp (const juce::MouseEvent& event) override
                {
                    const bool wasSliding = sliding;
                    sliding = false;
                    juce::TextEditor::mouseUp (event);

                    if (wasSliding)
                        owner.editorSlideEnd();
                }

            private:
                Readout& owner;
                bool sliding = false;
            };

            ValueEditor editor { *this };
            double db = 0.0;
            double origin = 0.0;
            bool dragged = false;
        };

        juce::Rectangle<int> trackBounds() const
        {
            auto area = getLocalBounds();
            area.removeFromTop (16);
            area.removeFromBottom (24);
            area = area.reduced (showScale ? 18 : 4, 4);
            const int trackW = juce::jmin (20, juce::jmax (0, area.getWidth()));
            // Floor the spare pixels so a 1px column change does not also
            // slide the meter from re-centering.
            const int spare = juce::jmax (0, area.getWidth() - trackW);
            const int x = area.getX() + spare / 2;
            return { x, area.getY(), trackW, area.getHeight() };
        }

        double dbFromY (float y) const
        {
            auto track = trackBounds().toFloat();
            const float t = track.getHeight() <= 1.0f ? 0.0f
                                                       : (y - track.getY()) / track.getHeight();
            return mixerQuantizeDb (mixerTopDb - (mixerTopDb + 60.0) * (double) juce::jlimit (0.0f, 1.0f, t));
        }

        void applyDb (double next, bool store)
        {
            db = juce::jmin (topDb, mixerQuantizeDb (next));
            readout.followDb (db);
            repaint();

            if (onChange)
                onChange (mixerGainFromDb (db), store);
        }

        Readout readout;
        double db = 0.0;
        double meterLeftDb = -60.0;
        double meterRightDb = -60.0;
        bool meterStereo = false;
        float shownLeft = 0.0f;
        float shownRight = 0.0f;
        int stereoHold = 0;
        bool dragging = false;
        bool muted = false;
    };

    void timerCallback() override
    {
        if (! isShowing())
            return;

        auto follow = [] (float& shown, float block)
        {
            shown = shown < block ? block : shown * 0.82f;

            if (shown < 0.001f)
                shown = 0.0f;
        };

        auto& level = owner.outputLevel;
        outFader.feedMeter (level.clipMeter.take());
        inFader.feedMeter (owner.inputTap.lineMeter.take());
        deskFader.feedMeter (owner.inputTap.deskMeter.take());
        drumFader.feedMeter (level.drumMeter.take());
        seqFader.feedMeter (level.seqMeter.take());
        synthFader.feedMeter (level.synthMeter.take());
        rollFader.feedMeter (level.rollMeter.take());
        samplerFader.feedMeter (level.samplerMeter.take());
        beatFader.feedMeter (level.beatMeter.take());
        vocoderFader.feedMeter (level.vocoderMeter.take());
        masterFader.feedMeter (level.masterMeter.take());

        for (int track = 0; track < arrangeTracks; ++track)
        {
            follow (trackShown[track], owner.outputLevel.arrangePeak (track));
            trackFader[track].setMeterLevel (trackShown[track]);
        }

        if (outFader.isDragging() || inFader.isDragging() || deskFader.isDragging() || browserFader.isDragging()
            || drumFader.isDragging() || seqFader.isDragging() || rollFader.isDragging()
            || samplerFader.isDragging() || beatFader.isDragging() || masterFader.isDragging())
            return;

        const double browser = owner.pageVolumeDial.getValue();
        outFader.setGain (owner.outputVolume, false);
        inFader.setGain (owner.inputLevel, false);
        deskFader.setGain (owner.desktopLevel, false);
        browserFader.setGain (browser, false);
        synthFader.setGain (owner.keyboard.getLevel(), false);
        rollFader.setGain (owner.keyboard.getRollLevel(), false);
        samplerFader.setGain (owner.samplerVolume, false);
        beatFader.setGain (owner.beatLevel, false);
        outFader.setMuted (owner.previewMuted);
        inFader.setMuted (owner.inputMuted);
        deskFader.setMuted (owner.desktopMuted);
        browserFader.setMuted (owner.pageMuted);
        matchBox.setToggleState (owner.matchPageVolume, juce::dontSendNotification);
    }

    MainComponent& owner;
    Fader outFader, inFader, deskFader, browserFader, drumFader, seqFader, synthFader, rollFader, samplerFader, beatFader, vocoderFader, masterFader;
    juce::ComboBox insertBox[7][3];
    juce::Label stripTitle;
    juce::TextButton stripEq, stripFx, stripDyn;
    juce::Slider stripEqMix, stripFxMix, stripDynMix;
    Fader trackFader[arrangeTracks];
    juce::ToggleButton matchBox;
    juce::ToggleButton tracksBox;
   #if JUCE_WINDOWS
    juce::ToggleButton desktopBox;
   #endif
    juce::Rectangle<int> scaleColumn;
    float trackShown[arrangeTracks] {};
};

