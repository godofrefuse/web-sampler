#pragma once

// Included by MainShared.h, which brings in what this needs first.

class ArrangeView : public juce::Component,
                    public juce::DragAndDropTarget,
                    private juce::Timer
{
public:
    explicit ArrangeView (MainComponent& ownerIn) : owner (ownerIn)
    {
        setOpaque (true);
        styleMetaButton (play);
        styleMetaButton (stop);
        styleMetaButton (loop);
        play.setButtonText ("Play");
        stop.setButtonText ("Stop");
        loop.setButtonText ("Loop");
        loop.setClickingTogglesState (true);
        loop.setToggleState (owner.arrangeLoop, juce::dontSendNotification);
        play.setMouseClickGrabsKeyboardFocus (false);
        stop.setMouseClickGrabsKeyboardFocus (false);
        loop.setMouseClickGrabsKeyboardFocus (false);
        play.setTooltip ("Play the arrangement. Tempo sets the speed.");
        stop.setTooltip ("Stop the arrangement and return to the start.");
        loop.setTooltip ("Repeat the loop section. Drag the ruler to choose that section. Off plays through once.");
        play.onClick = [this] { owner.toggleArrange(); };
        stop.onClick = [this] { owner.stopArrange(); };
        loop.onClick = [this]
        {
            owner.arrangeLoop = loop.getToggleState();
            owner.outputLevel.setArrangeLoop (owner.arrangeLoop);
            storeFlag ("arrangeLoop", owner.arrangeLoop);
        };
        styleMetaButton (record);
        record.setButtonText ("Rec");
        record.setMouseClickGrabsKeyboardFocus (false);
        record.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff8f2d2d));
        record.setTooltip ("Record the input onto every armed track. Arm a track with R first.");
        record.onClick = [this] { owner.toggleArrangeRecord(); };
        addAndMakeVisible (play);
        addAndMakeVisible (stop);
        addAndMakeVisible (loop);
        addAndMakeVisible (record);

        for (int track = 0; track < arrangeTracks; ++track)
        {
            auto prep = [] (juce::TextButton& button, const juce::String& text)
            {
                styleMetaButton (button);
                button.setButtonText (text);
                button.setMouseClickGrabsKeyboardFocus (false);
                button.setClickingTogglesState (true);
            };
            prep (armButton[track], "R");
            prep (muteButton[track], "M");
            prep (soloButton[track], "S");
            prep (monoButton[track], "2");
            armButton[track].setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff8f2d2d));
            armButton[track].setTooltip ("Arm this track. Rec records the input onto every armed track.");
            muteButton[track].setTooltip ("Mute this track.");
            soloButton[track].setTooltip ("Solo this track. Other tracks stay quiet.");
            monoButton[track].setTooltip ("1 is mono. 2 is stereo.");
            armButton[track].onClick = [this, track] { owner.toggleTrackArm (track); };
            muteButton[track].onClick = [this, track] { owner.toggleTrackMute (track); };
            soloButton[track].onClick = [this, track] { owner.toggleTrackSolo (track); };
            monoButton[track].onClick = [this, track] { owner.toggleTrackMono (track); };
            addAndMakeVisible (armButton[track]);
            addAndMakeVisible (muteButton[track]);
            addAndMakeVisible (soloButton[track]);
            addAndMakeVisible (monoButton[track]);
            const char* letters[] = { "EQ", "FX", "Gl", "Cmp", "Lim", "Drv", "Arp" };
            const char* tips[] = {
                "EQ for this track. The clips stay dry. Click to edit. Click the open tool again to turn it off.",
                "Reverb, delay, and chorus for this track. Click to edit. Click the open tool again to turn it off.",
                "Glitch for this track. Stutter, crush, and gate. Click to edit. Click the open tool again to turn it off.",
                "Compressor for this track. It glues the clips on the track. Click to edit. Click the open tool again to turn it off.",
                "Limiter for this track. Click to edit. Click the open tool again to turn it off.",
                "Drive for this track. Click to edit. Click the open tool again to turn it off.",
                "Arpeggio for this track. The clips stay dry. Click to edit. Click the open tool again to turn it off."
            };

            for (int tool = 0; tool < arrangeToolCount; ++tool)
            {
                styleMetaButton (toolButton[track][tool]);
                toolButton[track][tool].setButtonText (letters[tool]);
                toolButton[track][tool].setTooltip (tips[tool]);
                toolButton[track][tool].setMouseClickGrabsKeyboardFocus (false);
                toolButton[track][tool].setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a4048));
                toolButton[track][tool].onClick = [this, track, tool] { owner.openTrackTool (track, tool); };
                addAndMakeVisible (toolButton[track][tool]);
            }
        }

        const auto prepMode = [this] (juce::TextButton& button)
        {
            styleMetaButton (button);
            button.setMouseClickGrabsKeyboardFocus (false);
            button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a4048));
            addAndMakeVisible (button);
        };

        for (int band = 0; band < 8; ++band)
        {
            prepMode (modeButton[band]);
            modeButton[band].onClick = [this, band] { pressMode (band); };
        }

        prepMode (typeButton);
        typeButton.onClick = [this] { pressType(); };

        for (int knobIndex = 0; knobIndex < 5; ++knobIndex)
        {
            knob[knobIndex].onChange = [this, knobIndex] (float value)
            {
                if (! editorQuiet)
                    owner.editTrackKnob (knobIndex, value);
            };
            knob[knobIndex].onCommit = [this]
            {
                if (! editorQuiet)
                    owner.commitTrackTools();
            };
            addAndMakeVisible (knob[knobIndex]);
            knob[knobIndex].setVisible (false);
        }

        typeButton.setVisible (false);

        for (int band = 0; band < 8; ++band)
            modeButton[band].setVisible (false);

        startTimerHz (15);
    }

    void refreshTools()
    {
        syncEditor();
        resized();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("Drop a clip. Track tools sit on the lane.",
                    getLocalBounds().removeFromTop (32).withTrimmedLeft (250).withTrimmedRight (8),
                    juce::Justification::centredLeft, true);

        if (editorHeight() > 0)
        {
            const char* names[] = { "EQ", "FX", "Glitch", "Comp", "Limit", "Drive", "Arp" };
            const int tool = juce::jlimit (0, arrangeToolCount - 1, owner.arrangeEditTool);
            g.setColour (juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (13.0f));
            g.drawText ("Track " + juce::String (owner.arrangeEditTrack + 1) + " " + names[tool],
                        juce::Rectangle<float> (8.0f, 34.0f, 148.0f, 20.0f),
                        juce::Justification::centredLeft, true);
        }

        auto grid = laneArea();
        auto cells = grid;
        cells.removeFromLeft ((float) arrangeGutter);
        const double span = totalBeats();
        const double bar = barBeats();
        const int bars = juce::jmax (1, (int) std::lround (span / juce::jmax (0.25, bar)));
        auto ruler = cells.removeFromTop (14.0f);
        g.setColour (juce::Colour (0xff16181a));
        g.fillRect (ruler);

        if (owner.arrangeLoopTo > owner.arrangeLoopFrom + 0.25 && span > 0.0)
        {
            const float x1 = ruler.getX() + ruler.getWidth() * (float) (owner.arrangeLoopFrom / span);
            const float x2 = ruler.getX() + ruler.getWidth() * (float) (owner.arrangeLoopTo / span);
            g.setColour (juce::Colour (0xff3a4048));
            g.fillRect (x1, ruler.getY(), juce::jmax (2.0f, x2 - x1), ruler.getHeight());
            g.setColour (juce::Colour (0xff9197a1));
            g.fillRect (x1, cells.getY(), 1.0f, cells.getHeight());
            g.fillRect (x2, cells.getY(), 1.0f, cells.getHeight());
        }

        for (int track = 0; track < arrangeTracks; ++track)
        {
            const float y = cells.getY() + cells.getHeight() * (float) track / (float) arrangeTracks;
            const float h = cells.getHeight() / (float) arrangeTracks;
            g.setColour ((track % 2) == 0 ? juce::Colour (0xff101214) : juce::Colour (0xff000000));
            g.fillRect (cells.getX(), y, cells.getWidth(), h);
            g.setColour (track == owner.arrangeEditTrack && owner.arrangeEditTool >= 0
                             ? juce::Colour (0xffffffff)
                             : juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (juce::String (track + 1),
                        juce::Rectangle<float> (grid.getX(), y, 16.0f, h),
                        juce::Justification::centred, false);
        }

        g.setColour (juce::Colour (0xff2a2e32));

        for (int track = 1; track < arrangeTracks; ++track)
        {
            const float y = cells.getY() + cells.getHeight() * (float) track / (float) arrangeTracks;
            g.fillRect (cells.getX(), y, cells.getWidth(), 1.0f);
        }

        for (int barIndex = 0; barIndex <= bars; ++barIndex)
        {
            const float x = cells.getX() + cells.getWidth() * (float) barIndex / (float) bars;
            const bool downbeat = true;
            g.setColour (downbeat ? juce::Colour (0xff6e7681) : juce::Colour (0xff3a4048));
            g.fillRect (x, cells.getY(), 1.0f, cells.getHeight());
        }

        const double tempo = juce::jlimit (20.0, 300.0, owner.metronomeBpm);

        for (int regionIndex = 0; regionIndex < (int) owner.arrangeRegions.size(); ++regionIndex)
        {
            const auto& region = owner.arrangeRegions[(size_t) regionIndex];
            const int row = owner.indexOf (region.clipId);
            double seconds = 0.5;

            if (row >= 0 && owner.clips[(size_t) row].audio != nullptr && owner.clips[(size_t) row].sampleRate > 0.0)
            {
                const auto& clip = owner.clips[(size_t) row];
                seconds = (double) juce::jmax (1, keptEnd (clip) - keptStart (clip)) / clip.sampleRate;
            }

            const double lengthBeats = juce::jmax (0.25, seconds * tempo / 60.0);
            const int track = juce::jlimit (0, arrangeTracks - 1, region.track);
            const float y = cells.getY() + cells.getHeight() * (float) track / (float) arrangeTracks + 2.0f;
            const float h = juce::jmax (4.0f, cells.getHeight() / (float) arrangeTracks - 4.0f);
            const float x = cells.getX() + cells.getWidth() * (float) (region.startBeat / span);
            const float w = juce::jmax (6.0f, cells.getWidth() * (float) (lengthBeats / span));
            const bool chosen = region.id == selectedId;
            g.setColour (chosen ? juce::Colour (0xffffffff) : juce::Colour (0xffe7e9ea));
            g.fillRoundedRectangle (x, y, w, h, 3.0f);
            g.setColour (juce::Colours::black);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (region.name, juce::Rectangle<float> (x + 4.0f, y, juce::jmax (0.0f, w - 6.0f), h),
                        juce::Justification::centredLeft, true);
        }

        if (owner.outputLevel.isArrangePlaying())
        {
            double head = owner.outputLevel.arrangePlayhead();

            if (span > 0.0)
                head = std::fmod (std::abs (head), span);

            const float x = cells.getX() + cells.getWidth() * (float) (head / span);
            g.setColour (juce::Colour (0xffa8b0b8));
            g.fillRect (x, cells.getY(), 2.0f, cells.getHeight());
        }
        else if (owner.arrangeRegions.empty())
        {
            g.setColour (juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (14.0f));
            g.drawText ("Drop a clip on a track.", cells, juce::Justification::centred, false);
        }
    }

    void resized() override
    {
        auto top = getLocalBounds().removeFromTop (32).withTrimmedTop (4).withTrimmedBottom (4).withTrimmedLeft (8);
        play.setBounds (top.removeFromLeft (58));
        top.removeFromLeft (6);
        stop.setBounds (top.removeFromLeft (52));
        top.removeFromLeft (6);
        loop.setBounds (top.removeFromLeft (52));
        top.removeFromLeft (6);
        record.setBounds (top.removeFromLeft (42));
        auto lanes = getLocalBounds().withTrimmedTop (32 + editorHeight()).reduced (8, 4);
        lanes.removeFromTop (14);
        const int laneH = juce::jmax (1, lanes.getHeight() / arrangeTracks);

        for (int track = 0; track < arrangeTracks; ++track)
        {
            auto row = lanes.withY (lanes.getY() + track * laneH).withHeight (laneH).reduced (0, 1);
            row.removeFromLeft (16);
            const int buttonW = 22;
            armButton[track].setBounds (row.removeFromLeft (buttonW));
            row.removeFromLeft (2);
            muteButton[track].setBounds (row.removeFromLeft (buttonW));
            row.removeFromLeft (2);
            soloButton[track].setBounds (row.removeFromLeft (buttonW));
            row.removeFromLeft (2);
            monoButton[track].setBounds (row.removeFromLeft (buttonW));
            row.removeFromLeft (6);

            for (int tool = 0; tool < arrangeToolCount; ++tool)
            {
                toolButton[track][tool].setBounds (row.removeFromLeft (34));
                row.removeFromLeft (2);
            }
        }

        if (editorHeight() <= 0)
        {
            typeButton.setBounds ({});

            for (int band = 0; band < 8; ++band)
                modeButton[band].setBounds ({});

            for (int knobIndex = 0; knobIndex < 5; ++knobIndex)
                knob[knobIndex].setBounds ({});

            return;
        }

        auto editor = getLocalBounds().withTrimmedTop (32).withHeight (editorHeight()).reduced (8, 2);
        auto modes = editor.removeFromTop (22);
        modes.removeFromLeft (150);
        typeButton.setBounds (typeButton.isVisible() ? modes.removeFromLeft (78) : juce::Rectangle<int>());

        if (typeButton.isVisible())
            modes.removeFromLeft (4);

        for (int band = 0; band < 8; ++band)
        {
            if (! modeButton[band].isVisible())
            {
                modeButton[band].setBounds ({});
                continue;
            }

            modeButton[band].setBounds (modes.removeFromLeft (46));
            modes.removeFromLeft (4);
        }

        editor.removeFromTop (2);
        int shown = 0;

        for (int knobIndex = 0; knobIndex < 5; ++knobIndex)
            if (knob[knobIndex].isVisible())
                ++shown;

        const int gap = 8;
        const int slotW = shown > 0 ? juce::jmax (0, (editor.getWidth() - gap * (shown - 1)) / shown) : 0;
        int x = editor.getX();

        for (int knobIndex = 0; knobIndex < 5; ++knobIndex)
        {
            if (! knob[knobIndex].isVisible())
            {
                knob[knobIndex].setBounds ({});
                continue;
            }

            knob[knobIndex].setBounds (x, editor.getY(), slotW, editor.getHeight());
            x += slotW + gap;
        }
    }

    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        return details.description.toString().startsWith ("clip:");
    }

    void itemDropped (const SourceDetails& details) override
    {
        const auto id = details.description.toString().fromFirstOccurrenceOf ("clip:", false, false);
        const int row = owner.indexOf (id);

        if (row < 0 || owner.clips[(size_t) row].audio == nullptr)
            return;

        const int track = trackAt ((float) details.localPosition.y);
        int onTrack = 0;

        for (const auto& region : owner.arrangeRegions)
            if (region.track == track)
                ++onTrack;

        if (onTrack >= arrangePerTrack)
        {
            owner.setStatus ("That track is full.");
            return;
        }

        ArrangeRegion region;
        region.id = "arr-" + juce::Uuid().toString();
        region.clipId = id;
        region.name = owner.clips[(size_t) row].name;
        region.track = track;
        region.startBeat = snapped ((float) details.localPosition.x);
        owner.arrangeRegions.push_back (region);
        selectedId = region.id;
        owner.storeArrange();
        owner.publishArrange();
        owner.setStatus ("Track " + juce::String (track + 1) + ": " + region.name + ".");
        repaint();
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        auto rulerCells = laneArea();
        rulerCells.removeFromLeft ((float) arrangeGutter);
        const auto ruler = rulerCells.removeFromTop (14.0f);

        if (ruler.contains (event.position))
        {
            sizingLoop = true;
            loopAnchor = snappedBeat (beatAt (event.position.x));
            owner.setArrangeLoopRange (loopAnchor, loopAnchor + juce::jmax (0.25, barBeats()), false);
            loop.setToggleState (true, juce::dontSendNotification);
            repaint();
            return;
        }

        const int hit = regionAt (event.position);

        if (hit < 0)
        {
            selectedId.clear();
            moving = false;
            repaint();
            return;
        }

        auto& region = owner.arrangeRegions[(size_t) hit];

        if (event.mods.isPopupMenu())
        {
            owner.arrangeRegions.erase (owner.arrangeRegions.begin() + hit);
            selectedId.clear();
            moving = false;
            owner.storeArrange();
            owner.publishArrange();
            repaint();
            return;
        }

        selectedId = region.id;
        moving = true;
        grabBeat = beatAt (event.position.x) - region.startBeat;
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (sizingLoop)
        {
            const double end = snappedBeat (beatAt (event.position.x));
            const double start = juce::jmin (loopAnchor, end);
            double finish = juce::jmax (loopAnchor, end);

            if (finish < start + 0.25)
                finish = start + juce::jmax (0.25, barBeats());

            owner.setArrangeLoopRange (start, finish, false);
            repaint();
            return;
        }

        if (! moving || selectedId.isEmpty())
            return;

        const int hit = regionIndex (selectedId);

        if (hit < 0)
            return;

        auto& region = owner.arrangeRegions[(size_t) hit];
        region.track = trackAt (event.position.y);
        region.startBeat = juce::jlimit (0.0, juce::jmax (0.0, totalBeats() - 0.25), beatAt (event.position.x) - grabBeat);
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (sizingLoop)
        {
            sizingLoop = false;
            storeFlag ("arrangeLoop", true);
            owner.storeArrange();
            return;
        }

        if (! moving)
            return;

        moving = false;
        const int hit = regionIndex (selectedId);

        if (hit >= 0)
            owner.arrangeRegions[(size_t) hit].startBeat = snappedBeat (owner.arrangeRegions[(size_t) hit].startBeat);

        owner.storeArrange();
        owner.publishArrange();
        repaint();
    }

private:
    void timerCallback() override
    {
        const bool playing = owner.outputLevel.isArrangePlaying();
        play.setToggleState (playing, juce::dontSendNotification);
        loop.setToggleState (owner.arrangeLoop, juce::dontSendNotification);
        record.setToggleState (owner.arrangeRecording, juce::dontSendNotification);

        for (int track = 0; track < arrangeTracks; ++track)
        {
            armButton[track].setToggleState (owner.trackArm[track], juce::dontSendNotification);
            muteButton[track].setToggleState (owner.trackMute[track], juce::dontSendNotification);
            soloButton[track].setToggleState (owner.trackSolo[track], juce::dontSendNotification);
            monoButton[track].setToggleState (owner.trackMono[track], juce::dontSendNotification);
            monoButton[track].setButtonText (owner.trackMono[track] ? "1" : "2");

            for (int tool = 0; tool < arrangeToolCount; ++tool)
                toolButton[track][tool].setToggleState (owner.trackInsert[track].toolOn (tool), juce::dontSendNotification);
        }

        syncEditor();

        if (playing || owner.arrangeRecording)
            repaint();
    }

    int editorHeight() const
    {
        return owner.arrangeEditTool >= 0 ? 108 : 0;
    }

    void pressMode (int band)
    {
        const int track = owner.arrangeEditTrack;

        if (track < 0 || track >= arrangeTracks)
            return;

        auto& item = owner.trackInsert[track];

        if (owner.arrangeEditTool == 0 && band >= 0 && band < eqPointCount)
        {
            if (owner.arrangeEqPoint == band && item.eq.point[band].on)
                item.eq.point[band].on = false;
            else
            {
                owner.arrangeEqPoint = band;
                item.eq.point[band].on = true;
                item.eq.on = true;
            }
        }
        else if (owner.arrangeEditTool == 1 && band >= 0 && band < 3)
        {
            FxLayer* layer = band == 1 ? &item.fx.delay : band == 2 ? &item.fx.chorus : &item.fx.reverb;

            if (owner.arrangeFxLayer == band && layer->on)
                layer->on = false;
            else
            {
                owner.arrangeFxLayer = band;
                layer->on = true;

                if (layer->mix <= 0.001f)
                    layer->mix = 0.28f;
            }
        }
        else if (owner.arrangeEditTool == 2 && band >= 0 && band < 4)
        {
            const int kind = band + 1;

            if (item.glitch.on && item.glitch.kind == kind)
                item.glitch.on = false;
            else
            {
                item.glitch.on = true;
                item.glitch.kind = kind;
            }
        }

        owner.publishArrange();
        owner.storeArrange();
        refreshTools();
    }

    void pressType()
    {
        const int track = owner.arrangeEditTrack;

        if (track < 0 || track >= arrangeTracks || owner.arrangeEditTool != 0)
            return;

        const int band = juce::jlimit (0, eqPointCount - 1, owner.arrangeEqPoint);
        auto& point = owner.trackInsert[track].eq.point[band];
        point.type = (point.type + 1) % 6;
        point.on = true;
        owner.trackInsert[track].eq.on = true;
        owner.publishArrange();
        owner.storeArrange();
        refreshTools();
    }

    void syncEditor()
    {
        const int tool = owner.arrangeEditTool;
        const bool open = tool >= 0 && owner.arrangeEditTrack >= 0 && owner.arrangeEditTrack < arrangeTracks;
        const int track = open ? owner.arrangeEditTrack : 0;
        const auto& item = owner.trackInsert[track];
        const int signature = open ? tool * 1000 + owner.arrangeEqPoint * 10 + owner.arrangeFxLayer + item.glitch.kind * 40
                                    + item.arp.pattern * 7 + item.arp.rate : -1;

        if (! open)
        {
            typeButton.setVisible (false);

            for (int band = 0; band < 8; ++band)
                modeButton[band].setVisible (false);

            for (int knobIndex = 0; knobIndex < 5; ++knobIndex)
                knob[knobIndex].setVisible (false);

            shownSignature = -1;
            return;
        }

        const auto hundredths = [] (float shown)
        {
            const int scaled = juce::roundToInt (shown * 100.0f);
            const bool negative = scaled < 0;
            const int absScaled = negative ? -scaled : scaled;
            return (negative ? "-" : "") + juce::String (absScaled / 100) + "."
                 + juce::String (absScaled % 100).paddedLeft ('0', 2);
        };
        const auto percent = [] (float shown)
        {
            return juce::String (juce::roundToInt (juce::jlimit (0.0f, 1.0f, shown) * 100.0f)) + "%";
        };

        if (signature != shownSignature)
        {
            shownSignature = signature;
            editorQuiet = true;

            for (int knobIndex = 0; knobIndex < 5; ++knobIndex)
            {
                knob[knobIndex].setVisible (false);
                knob[knobIndex].setSnap (0.0f);
                knob[knobIndex].format = nullptr;
            }

            typeButton.setVisible (false);

            for (int band = 0; band < 8; ++band)
                modeButton[band].setVisible (false);

            if (tool == 0)
            {
                typeButton.setVisible (true);

                for (int band = 0; band < eqPointCount; ++band)
                {
                    modeButton[band].setVisible (true);
                    modeButton[band].setButtonText (juce::String (band + 1));
                }

                knob[0].setVisible (true);
                knob[0].setNameText ("Hz");
                knob[0].setRange (0.0f, 1.0f, 0.01f, trackNormFromHz (1000.0f));
                knob[0].format = [] (float shown)
                {
                    const float hz = trackHzFromNorm (shown);
                    return hz >= 1000.0f ? juce::String (hz / 1000.0f, hz >= 10000.0f ? 0 : 1) + "k"
                                         : juce::String (juce::roundToInt (hz));
                };
                knob[1].setVisible (true);
                knob[1].setNameText ("Gain");
                knob[1].setRange (-eqMaxGainDb, eqMaxGainDb, 0.1f, 0.0f);
                knob[1].setSnap (0.01f);
                knob[1].format = [hundredths] (float shown) { return hundredths (shown) + " dB"; };
                knob[2].setVisible (true);
                knob[2].setNameText ("Q");
                knob[2].setRange (0.1f, 10.0f, 0.1f, 0.7f);
                knob[2].format = [] (float shown) { return juce::String (shown, 2); };
            }
            else if (tool == 1)
            {
                const char* labels[] = { "Revb", "Delay", "Chor" };

                for (int band = 0; band < 3; ++band)
                {
                    modeButton[band].setVisible (true);
                    modeButton[band].setButtonText (labels[band]);
                }

                const int layer = juce::jlimit (0, 2, owner.arrangeFxLayer);
                knob[0].setVisible (true);
                knob[0].setNameText ("Dry/Wet");
                knob[0].setRange (0.0f, 1.0f, 0.01f, 0.28f);
                knob[0].format = percent;
                knob[1].setVisible (true);
                knob[1].setNameText (layer == 1 ? "Time" : layer == 2 ? "Rate" : "Size");
                knob[1].setRange (0.0f, 1.0f, 0.01f, layer == 1 ? delayDivisionStored (6) : 0.55f);

                if (layer == 1)
                    knob[1].format = [] (float shown) { return juce::String (delayDivisions[delayDivisionIndex (shown)].label); };
                else
                    knob[1].format = percent;
                knob[2].setVisible (true);
                knob[2].setNameText (layer == 1 ? "Repeat" : layer == 2 ? "Depth" : "Tone");
                knob[2].setRange (0.0f, 1.0f, 0.01f, 0.35f);
                knob[2].format = percent;
            }
            else if (tool == 2)
            {
                const char* labels[] = { "Stut", "Rev", "Crush", "Gate" };

                for (int band = 0; band < 4; ++band)
                {
                    modeButton[band].setVisible (true);
                    modeButton[band].setButtonText (labels[band]);
                }

                if (item.glitch.kind != 2)
                {
                    knob[0].setVisible (true);
                    const bool gate = item.glitch.kind == 4;
                    knob[0].setNameText (item.glitch.kind == 3 ? "Bits" : gate ? "Threshold" : "Size");
                    knob[0].setRange (0.0f, 1.0f, 0.01f, gate ? 0.5f : 0.2f);
                    knob[0].format = gate ? std::function<juce::String (float)> ([] (float shown) { return juce::String (juce::roundToInt (gateThresholdDb (shown))) + " dB"; })
                                          : percent;
                    knob[1].setVisible (true);
                    knob[1].setNameText (item.glitch.kind == 3 ? "Rate" : gate ? "Release" : "Dry/Wet");
                    knob[1].setRange (0.0f, 1.0f, 0.01f, gate ? 0.5f : 0.7f);
                    knob[1].format = gate ? std::function<juce::String (float)> ([] (float shown) { return gateMsText (gateReleaseMs (shown)); })
                                          : percent;
                }
            }
            else if (tool == 3)
            {
                knob[0].setVisible (true);
                knob[0].setNameText ("Thresh");
                knob[0].setRange (-48.0f, 0.0f, 0.1f, -18.0f);
                knob[0].setSnap (0.01f);
                knob[0].format = [hundredths] (float shown) { return hundredths (shown) + " dB"; };
                knob[1].setVisible (true);
                knob[1].setNameText ("Ratio");
                knob[1].setRange (1.0f, 20.0f, 0.1f, 4.0f);
                knob[1].format = [] (float shown) { return juce::String (shown, 2) + ":1"; };
                knob[2].setVisible (true);
                knob[2].setNameText ("Attack");
                knob[2].setRange (0.2f, 80.0f, 0.5f, 12.0f);
                knob[2].setSnap (0.01f);
                knob[2].format = [hundredths] (float shown) { return hundredths (shown) + " ms"; };
                knob[3].setVisible (true);
                knob[3].setNameText ("Release");
                knob[3].setRange (10.0f, 500.0f, 1.0f, 140.0f);
                knob[3].setSnap (0.01f);
                knob[3].format = [hundredths] (float shown) { return hundredths (shown) + " ms"; };
                knob[4].setVisible (true);
                knob[4].setNameText ("Gain");
                knob[4].setRange (0.0f, 24.0f, 0.1f, 0.0f);
                knob[4].format = [] (float shown) { return juce::String (shown, 2) + " dB"; };
            }
            else if (tool == 4)
            {
                knob[0].setVisible (true);
                knob[0].setNameText ("Thresh");
                knob[0].setRange (-24.0f, 0.0f, 0.1f, -3.0f);
                knob[0].setSnap (0.01f);
                knob[0].format = [hundredths] (float shown) { return hundredths (shown) + " dB"; };
                knob[1].setVisible (true);
                knob[1].setNameText ("Release");
                knob[1].setRange (10.0f, 500.0f, 1.0f, 80.0f);
                knob[1].setSnap (0.01f);
                knob[1].format = [hundredths] (float shown) { return hundredths (shown) + " ms"; };
                knob[2].setVisible (true);
                knob[2].setNameText ("Ceiling");
                knob[2].setRange (-12.0f, 0.0f, 0.1f, -0.3f);
                knob[2].setSnap (0.01f);
                knob[2].format = [hundredths] (float shown) { return hundredths (shown) + " dB"; };
            }
            else if (tool == 5)
            {
                knob[0].setVisible (true);
                knob[0].setNameText ("Drive");
                knob[0].setRange (0.0f, 1.0f, 0.01f, 0.35f);
                knob[0].format = percent;
                knob[1].setVisible (true);
                knob[1].setNameText ("Filter");
                knob[1].setRange (0.0f, 1.0f, 0.01f, 0.75f);
                knob[1].format = percent;
                knob[2].setVisible (true);
                knob[2].setNameText ("Dry/Wet");
                knob[2].setRange (0.0f, 1.0f, 0.01f, 0.8f);
                knob[2].format = percent;
            }
            else if (tool == 6)
            {
                knob[0].setVisible (true);
                knob[0].setNameText ("Pattern");
                knob[0].setRange (0.0f, (float) (arpPatternCount - 1), 1.0f, 0.0f);
                knob[0].format = [] (float shown) { return juce::String (arpPatternName (juce::roundToInt (shown))); };
                knob[1].setVisible (true);
                knob[1].setNameText ("Rate");
                knob[1].setRange (0.0f, 5.0f, 1.0f, 2.0f);
                knob[1].format = [] (float shown) { return juce::String (arpRateName (juce::roundToInt (shown))); };
                knob[2].setVisible (true);
                knob[2].setNameText ("Octaves");
                knob[2].setRange (1.0f, 4.0f, 1.0f, 2.0f);
                knob[2].format = [] (float shown) { return juce::String (juce::roundToInt (shown)); };
                knob[3].setVisible (true);
                knob[3].setNameText ("Gate");
                knob[3].setRange (0.15f, 1.0f, 0.01f, 0.7f);
                knob[3].format = percent;
            }

            editorQuiet = false;
            resized();
        }

        editorQuiet = true;

        if (tool == 0)
        {
            const int band = juce::jlimit (0, eqPointCount - 1, owner.arrangeEqPoint);
            const auto& point = item.eq.point[band];
            typeButton.setButtonText (eqTypeName (point.type));

            for (int index = 0; index < eqPointCount; ++index)
                modeButton[index].setToggleState (item.eq.point[index].on, juce::dontSendNotification);

            knob[0].setValue (trackNormFromHz (point.hz), false);
            knob[1].setValue (point.gainDb, false);
            knob[2].setValue (point.q, false);
        }
        else if (tool == 1)
        {
            const FxLayer* layers[] = { &item.fx.reverb, &item.fx.delay, &item.fx.chorus };

            for (int index = 0; index < 3; ++index)
                modeButton[index].setToggleState (layers[index]->on, juce::dontSendNotification);

            const int layer = juce::jlimit (0, 2, owner.arrangeFxLayer);
            knob[0].setValue (layers[layer]->mix, false);
            knob[1].setValue (layers[layer]->a, false);
            knob[2].setValue (layers[layer]->b, false);
        }
        else if (tool == 2)
        {
            for (int index = 0; index < 4; ++index)
                modeButton[index].setToggleState (item.glitch.on && item.glitch.kind == index + 1, juce::dontSendNotification);

            knob[0].setValue (item.glitch.a, false);
            knob[1].setValue (item.glitch.b, false);
        }
        else if (tool == 3)
        {
            knob[0].setValue (item.comp.thresholdDb, false);
            knob[1].setValue (item.comp.ratio, false);
            knob[2].setValue (item.comp.attackMs, false);
            knob[3].setValue (item.comp.releaseMs, false);
            knob[4].setValue (item.comp.makeupDb, false);
        }
        else if (tool == 4)
        {
            knob[0].setValue (item.limit.thresholdDb, false);
            knob[1].setValue (item.limit.releaseMs, false);
            knob[2].setValue (item.limit.ceilingDb, false);
        }
        else if (tool == 5)
        {
            knob[0].setValue (item.drive.drive, false);
            knob[1].setValue (item.drive.filter, false);
            knob[2].setValue (item.drive.mix, false);
        }
        else if (tool == 6)
        {
            knob[0].setValue ((float) item.arp.pattern, false);
            knob[1].setValue ((float) item.arp.rate, false);
            knob[2].setValue ((float) item.arp.octaves, false);
            knob[3].setValue (item.arp.gate, false);
        }

        editorQuiet = false;
    }

    juce::Rectangle<float> laneArea() const
    {
        return getLocalBounds().toFloat().withTrimmedTop (32.0f + (float) editorHeight()).reduced (8.0f, 4.0f);
    }

    double barBeats() const
    {
        return (double) juce::jmax (1, owner.meterBeats) * 4.0 / (double) juce::jmax (1, owner.meterUnit);
    }

    double totalBeats() const
    {
        return barBeats() * (double) arrangeBars;
    }

    int trackAt (float y) const
    {
        auto grid = laneArea();
        grid.removeFromLeft ((float) arrangeGutter);
        grid.removeFromTop (14.0f);

        if (grid.getHeight() <= 1.0f)
            return 0;

        const float t = juce::jlimit (0.0f, 0.999f, (y - grid.getY()) / grid.getHeight());
        return juce::jlimit (0, arrangeTracks - 1, (int) (t * (float) arrangeTracks));
    }

    double beatAt (float x) const
    {
        auto cells = laneArea();
        cells.removeFromLeft ((float) arrangeGutter);
        cells.removeFromTop (14.0f);
        const double t = juce::jlimit (0.0, 1.0, (double) (x - cells.getX()) / (double) juce::jmax (1.0f, cells.getWidth()));
        return t * totalBeats();
    }

    double snapped (float x) const
    {
        return snappedBeat (beatAt (x));
    }

    double snappedBeat (double beat) const
    {
        const double span = juce::jmax (1.0, totalBeats() - 0.25);
        return juce::jlimit (0.0, span, std::round (beat));
    }

    int regionIndex (const juce::String& id) const
    {
        for (int regionIndex = 0; regionIndex < (int) owner.arrangeRegions.size(); ++regionIndex)
            if (owner.arrangeRegions[(size_t) regionIndex].id == id)
                return regionIndex;

        return -1;
    }

    int regionAt (juce::Point<float> position) const
    {
        auto cells = laneArea();
        cells.removeFromLeft ((float) arrangeGutter);
        cells.removeFromTop (14.0f);
        const double span = totalBeats();
        const double tempo = juce::jlimit (20.0, 300.0, owner.metronomeBpm);

        for (int regionIndex = (int) owner.arrangeRegions.size() - 1; regionIndex >= 0; --regionIndex)
        {
            const auto& region = owner.arrangeRegions[(size_t) regionIndex];
            const int row = owner.indexOf (region.clipId);
            double seconds = 0.5;

            if (row >= 0 && owner.clips[(size_t) row].sampleRate > 0.0)
            {
                const auto& clip = owner.clips[(size_t) row];
                seconds = (double) juce::jmax (1, keptEnd (clip) - keptStart (clip)) / clip.sampleRate;
            }

            const double lengthBeats = juce::jmax (0.25, seconds * tempo / 60.0);
            const int track = juce::jlimit (0, arrangeTracks - 1, region.track);
            const float y = cells.getY() + cells.getHeight() * (float) track / (float) arrangeTracks;
            const float h = cells.getHeight() / (float) arrangeTracks;
            const float x = cells.getX() + cells.getWidth() * (float) (region.startBeat / span);
            const float w = juce::jmax (6.0f, cells.getWidth() * (float) (lengthBeats / span));

            if (juce::Rectangle<float> (x, y, w, h).contains (position))
                return regionIndex;
        }

        return -1;
    }

    MainComponent& owner;
    juce::TextButton play, stop, loop, record;
    juce::TextButton armButton[arrangeTracks];
    juce::TextButton muteButton[arrangeTracks];
    juce::TextButton soloButton[arrangeTracks];
    juce::TextButton monoButton[arrangeTracks];
    juce::TextButton toolButton[arrangeTracks][arrangeToolCount];
    juce::TextButton modeButton[8];
    juce::TextButton typeButton;
    MainComponent::CompKnob knob[5];
    bool editorQuiet = false;
    int shownSignature = -2;
    juce::String selectedId;
    bool moving = false;
    bool sizingLoop = false;
    double grabBeat = 0.0;
    double loopAnchor = 0.0;
};

