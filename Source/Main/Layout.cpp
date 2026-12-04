#include "MainShared.h"

// MainComponent: Sections, zones, and Modular mode, and where everything goes in resized().

const char* MainComponent::sectionKey (int section) const
{
    switch (section)
    {
        case sectionTempo: return "sectionTempo";
        case sectionTuner: return "sectionTuner";
        case sectionSpectrum: return "sectionSpectrum";
        case sectionEq: return "sectionEq";
        case sectionFx: return "sectionFx";
        case sectionGlitch: return "sectionGlitch";
        case sectionVocoder: return "sectionVocoder";
        case sectionComp: return "sectionComp";
        case sectionLimit: return "sectionLimit";
        case sectionDrive: return "sectionDrive";
        case sectionArp: return "sectionArp";
        case sectionBeat: return "sectionBeat";
        case sectionArrange: return "sectionArrange";
        case sectionMixer: return "sectionMixer";
        case sectionDrums: return "sectionDrums";
        case sectionEdit: return "sectionEdit";
        case sectionSeq: return "sectionSeq";
        case sectionSynth: return "sectionSynth";
        case sectionRoll: return "sectionRoll";
        case sectionDynamics: return "sectionDynamics";
        case sectionMaster: return "sectionMaster";
        case sectionSampler: return "sectionSampler";
        case sectionFilter: return "sectionFilter";
        case sectionBrowser: return "sectionBrowser";
        case sectionClips: return "sectionClips";
        case sectionWave: return "sectionWave";
        case sectionIo: return "sectionIo";
        case sectionExport: return "sectionExport";
        case sectionTransport: return "sectionTransport";
        // Retired sections keep their keys, so nothing else's saved size takes them.
        case retiredPreview: return "sectionPreview";
        case retiredRecord: return "sectionRecord";
        case retiredText: return "sectionText";
        case retiredPresentation: return "sectionPresentation";
        case retiredRender: return "sectionRender";
        case retiredPhoto: return "sectionPhoto";
        default: return "section";
    }
}

int MainComponent::sectionMin (int section) const
{
    switch (section)
    {
        case sectionTempo: return 36;
        case sectionBeat: return 180;
        case sectionFilter: return 200;
        case sectionMixer: return 230;
        case sectionDrums:
        case sectionSeq:
        case sectionRoll: return 120;
        case sectionSampler: return 240;
        case sectionSynth: return 320;
        case sectionEq: return 320;
        case sectionEdit: return 220;
        case sectionVocoder: return 128;
        // Color: the part tabs over Drive's row and knobs.
        case sectionDrive: return 160;
        case sectionMaster: return 170;
        case sectionClips: return 120;
        case sectionWave: return 100;
        case sectionIo: return ioRowsHeight + 8;
        case sectionExport: return exportRowsHeight + 8;
        case sectionTransport: return 54;
        default: return 72;
    }
}

int MainComponent::midiSectionHeight() const
{
    const int base = sectionH (sectionArp, 148);

    if (midiTools.shownPage() == MidiToolsPanel::arpPage)
        return MidiToolsPanel::tabHeight + base + arpPanel.creatorHeight();

    // Note Grabber needs room for its piano roll.
    if (midiTools.shownPage() == MidiToolsPanel::grabPage)
        return MidiToolsPanel::tabHeight + juce::jmax (base, 360);

    return MidiToolsPanel::tabHeight + juce::jmax (base, 150);
}

int MainComponent::sectionH (int section, int fallback) const
{
    if (section < 0 || section >= sectionCount)
        return fallback;

    const int custom = sectionHeight[section];

    if (custom < sectionMin (section))
        return fallback;

    return juce::jlimit (sectionMin (section), sectionMax (section), custom);
}

// The tallest a device gets. Devices whose controls do not grow stop where their controls
// end, so a height saved long ago does not leave a block of empty space under them.
int MainComponent::sectionMax (int section) const
{
    switch (section)
    {
        case sectionTempo: return 60;
        case sectionIo: return ioRowsHeight + 8;
        case sectionExport: return exportRowsHeight + 8;
        case sectionTransport: return 54;
        case sectionTuner: return 220;
        case sectionDynamics: return 200;
        case sectionMaster: return 420;
        case sectionDrive: return 220;
        case sectionGlitch: return 200;
        case sectionVocoder: return 220;
        case sectionFx: return 300;
        case sectionFilter: return 320;
        case sectionBeat: return 220;
        default: return 1600;
    }
}

MainComponent::SectionGrip::SectionGrip (MainComponent& ownerIn, int sectionIn)
    : owner (ownerIn),
      section (sectionIn)
{
    setOpaque (true);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    setRepaintsOnMouseActivity (true);
}

void MainComponent::SectionGrip::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    // Hidden at rest so each section's own border is the only line between
    // sections. The cursor still shows it can be dragged, and the line appears while dragging.
    if (! isMouseButtonDown())
        return;

    g.setColour (juce::Colour (0xff9197a1));
    const float y = std::floor ((float) getHeight() * 0.5f);
    g.fillRect (0.0f, y, (float) getWidth(), 1.0f);
}

void MainComponent::SectionGrip::mouseEnter (const juce::MouseEvent&)
{
    owner.showHint ("Drag up or down to make this section taller or shorter. Double-click puts the height back.");
}

void MainComponent::SectionGrip::mouseExit (const juce::MouseEvent&)
{
    owner.clearHint();
}

void MainComponent::SectionGrip::mouseDown (const juce::MouseEvent& event)
{
    anchorY = event.getScreenY();
    anchorHeight = owner.sectionLive[section] > 0 ? owner.sectionLive[section] : owner.sectionMin (section);
    moved = false;
    repaint();
}

void MainComponent::SectionGrip::mouseDrag (const juce::MouseEvent& event)
{
    const int now = event.getScreenY();
    const int delta = now - anchorY;
    anchorY = now;
    anchorHeight = juce::jlimit (owner.sectionMin (section), owner.sectionMax (section), anchorHeight + delta);

    if (owner.sectionHeight[section] == anchorHeight)
        return;

    moved = true;
    owner.sectionHeight[section] = anchorHeight;
    owner.fitZoneToSection (section);
    owner.resized();
}

void MainComponent::SectionGrip::mouseUp (const juce::MouseEvent&)
{
    if (! moved)
        return;

    storeIntProperty (owner.sectionKey (section), owner.sectionHeight[section]);
    moved = false;
    repaint();
}

void MainComponent::SectionGrip::mouseDoubleClick (const juce::MouseEvent&)
{
    owner.sectionHeight[section] = 0;
    storeIntProperty (owner.sectionKey (section), 0);
    owner.clearHint();
    owner.resized();
}

// ---- Modular mode ----

juce::Component* MainComponent::sectionPanel (int section)
{
    switch (section)
    {
        case sectionEdit:     return drumRack.editPanel();
        case sectionSampler:  return &sampler;
        case sectionTempo:    return &tempoPanel;
        case sectionTuner:    return &tunerPanel;
        case sectionSpectrum: return &spectrumPanel;
        case sectionEq:       return &eqPanel;
        case sectionFx:       return &fxPanel;
        case sectionGlitch:   return &glitchPanel;
        case sectionVocoder:  return &vocoderPanel;
        case sectionDynamics: return &dynamicsPanel;
        case sectionMaster: return &masterPanel;
        case sectionDrive:    return &drivePanel;
        case sectionArp:      return &midiTools;
        case sectionFilter:   return &filterPanel;
        case sectionBeat:     return &beatPanel;
        case sectionMixer:    return mixerPanel.get();
        case sectionDrums:    return drumRack.rackPanel();
        case sectionSeq:      return drumRack.sequencePanel();
        case sectionSynth:    return keyboard.panel();
        case sectionRoll:     return keyboard.rollPanel();
        // Only in a zone: in the middle the browser is the page, not a device in the column.
        case sectionBrowser:  return browserInZone() ? &browserSlot : nullptr;
        // In a zone even while hidden, so the zone hides them; in the middle they are laid out there.
        case sectionClips:    return inZone (sectionClips) ? (juce::Component*) &table : nullptr;
        case sectionWave:     return inZone (sectionWave) ? (juce::Component*) &waveDock : nullptr;
        case sectionIo:       return inZone (sectionIo) ? (juce::Component*) &ioDock : nullptr;
        case sectionExport:   return inZone (sectionExport) ? (juce::Component*) &exportDock : nullptr;
        case sectionTransport: return inZone (sectionTransport) ? (juce::Component*) &transportDock : nullptr;
        default:              return nullptr;
    }
}

void MainComponent::stampOpenedSections()
{
    // The first time, the saved order is read and whatever is already open counts as seen.
    if (! sectionStampsReady)
    {
        const auto saved = juce::StringArray::fromTokens (loadStringProperty ("sectionOpened"), ",", "");

        for (int section = 0; section < sectionCount; ++section)
        {
            sectionOpened[section] = section < saved.size() ? juce::jmax (0, saved[section].getIntValue()) : 0;
            sectionOpenClock = juce::jmax (sectionOpenClock, sectionOpened[section]);
            sectionSeenOpen[section] = sectionIsOpen (section);
        }

        sectionStampsReady = true;
        return;
    }

    bool changed = false;

    for (int section = 0; section < sectionCount; ++section)
    {
        const bool open = sectionIsOpen (section);

        if (open && ! sectionSeenOpen[section])
        {
            sectionOpened[section] = ++sectionOpenClock;
            changed = true;
        }

        sectionSeenOpen[section] = open;
    }

    if (! changed)
        return;

    juce::StringArray parts;

    for (int section = 0; section < sectionCount; ++section)
        parts.add (juce::String (sectionOpened[section]));

    storeStringProperty ("sectionOpened", parts.joinIntoString (","));
}

bool MainComponent::sectionIsOpen (int section)
{
    switch (section)
    {
        case sectionBrowser:  return ! browserHidden;
        case sectionClips:    return ! clipsHidden;
        case sectionWave:     return ! waveHidden;
        case sectionIo:       return ! ioHidden;
        case sectionExport:   return ! exportHidden;
        case sectionTransport: return ! transportHidden;
        case sectionEdit:     return editOpen;
        case sectionSampler:  return samplerOpen;
        case sectionTempo:    return tempoOpen;
        case sectionTuner:    return tunerOpen;
        case sectionSpectrum: return spectrumOpen;
        case sectionEq:       return eqOpen;
        case sectionFx:       return fxOpen;
        case sectionGlitch:   return glitchOpen;
        case sectionVocoder:  return vocoderOpen;
        case sectionDynamics: return dynamicsOpen;
        case sectionMaster: return masterOpen;
        case sectionDrive:    return driveOpen;
        case sectionArp:      return arpOpen;
        case sectionFilter:   return filterOpen;
        case sectionBeat:     return beatOpen;
        case sectionMixer:    return mixerOpen;
        case sectionDrums:    return drumOpen;
        case sectionSeq:      return seqOpen;
        case sectionSynth:    return false;   // the Synth device is set aside; the Sampler plays
        case sectionRoll:     return rollOpen;
        default:              return false;
    }
}

int MainComponent::sectionFallback (int section)
{
    switch (section)
    {
        case sectionEdit:     return 248;
        case sectionSampler:  return 430;
        case sectionTempo:    return 44;
        case sectionTuner:    return 120;
        case sectionSpectrum: return 170;
        case sectionEq:       return 440;
        case sectionFx:       return 164;
        case sectionDynamics: return 176;
        case sectionDrive:    return 172;
        case sectionMaster: return 300;
        case sectionArp:      return 148;
        case sectionFilter:   return 250;
        case sectionMixer:    return mixerStripHeight();
        case sectionDrums:    return 460;
        case sectionSeq:      return 300;
        case sectionSynth:    return 540;
        case sectionRoll:     return 300;
        case sectionBrowser:  return 460;
        case sectionClips:    return 360;
        case sectionWave:     return 128;
        case sectionIo:       return ioRowsHeight + 8;
        case sectionExport:   return exportRowsHeight + 8;
        case sectionTransport: return 54;
        default:              return 140;
    }
}

int MainComponent::sectionInset (int section) const
{
    switch (section)
    {
        case sectionEdit: case sectionBeat: case sectionDrums: case sectionSeq: case sectionSynth: case sectionRoll:
        case sectionBrowser: case sectionClips: case sectionWave: case sectionIo: case sectionExport: case sectionTransport:
            return 0;
        default:
            return 8;
    }
}

int MainComponent::sectionPanelHeight (int section)
{
    const int base = sectionH (section, sectionFallback (section));

    if (section == sectionArp)
        return midiSectionHeight();

    if (section == sectionWave)
        return waveSectionHeight();


    if (section == sectionIo)
        return ioRowsHeight + 8;

    if (section == sectionExport)
        return exportRowsHeight + 8;

    if (section == sectionTransport)
        return 54;

    if (section == sectionTuner && tunerPanel.showsAuto())
        return juce::jmax (base, 168);

    if (section == sectionFx && fxPanel.wantsTall())
        return juce::jmax (base, 250);

    return base;
}

juce::String MainComponent::sectionTitle (int section)
{
    if (section == sectionBrowser)
        return "Browser";

    if (section == sectionClips)
        return "Clips";

    if (section == sectionWave)
        return "Wave";

    if (section == sectionIo)
        return "Inputs/Outputs";

    if (section == sectionExport)
        return "Export";

    if (section == sectionTransport)
        return "Playback";

    auto* button = sectionButton (section);
    return button != nullptr && button->getButtonText().isNotEmpty() ? button->getButtonText() : juce::String ("Device");
}

// The device button that opens and closes a section.
juce::TextButton* MainComponent::sectionButton (int section)
{
    juce::TextButton* button = nullptr;

    switch (section)
    {
        case sectionEdit:     button = &editButton; break;
        case sectionSampler:  button = &samplerButton; break;
        case sectionTempo:    button = &tempoButton; break;
        case sectionTuner:    button = &tuneButton; break;
        case sectionSpectrum: button = &spectrumButton; break;
        case sectionEq:       button = &eqButton; break;
        case sectionFx:       button = &fxButton; break;
        case sectionGlitch:   button = &glitchButton; break;
        case sectionVocoder:  button = &vocoderButton; break;
        case sectionDynamics: button = &dynamicsButton; break;
        case sectionMaster: button = &masterButton; break;
        case sectionDrive:    button = &driveButton; break;
        case sectionArp:      button = &arpButton; break;
        case sectionFilter:   button = &filterButton; break;
        case sectionBeat:     button = &beatButton; break;
        case sectionMixer:    button = &mixerButton; break;
        case sectionDrums:    button = &drumButton; break;
        case sectionSeq:      button = &seqButton; break;
        case sectionSynth:    button = &keysButton; break;
        case sectionRoll:     button = &rollButton; break;
        default: break;
    }

    return button;
}

// Close device, from a Modular title bar's menu: as its button would close it.
void MainComponent::closeSection (int section)
{
    if (section == sectionBrowser)
    {
        setBrowserHidden (true);
        return;
    }

    if (section == sectionClips || section == sectionWave)
    {
        handleHideCommand (section == sectionClips ? hideClips : hideWave);
        return;
    }

    if (section == sectionIo)
    {
        handleHideCommand (hideIo);
        return;
    }

    if (section == sectionExport)
    {
        handleHideCommand (hideExport);
        return;
    }

    if (section == sectionTransport)
    {
        handleHideCommand (hideTransport);
        return;
    }

    if (auto* button = sectionButton (section); button != nullptr && button->getToggleState())
        button->triggerClick();
}

juce::String MainComponent::zoneName (int zone) const
{
    static const char* const names[] = { "Top left", "Top", "Top right", "Left", "Middle", "Right",
                                         "Bottom left", "Bottom", "Bottom right" };
    return juce::isPositiveAndBelow (zone, (int) zoneCount) ? names[zone] : "";
}

void MainComponent::setModularMode (bool on)
{
    modularScrollY = 0;
    if (modularMode == on)
        return;

    modularMode = on;
    storeFlag ("modularMode", on);
    setStatus (on ? "Modular mode: drag a device by its title bar to any of nine zones. Right-click a title bar for a list."
                  : "Modular mode off. Every device is back in the usual column.");
    resized();
}

void MainComponent::toggleFold (int section)
{
    sectionFolded[section] = ! sectionFolded[section];
    storeFlag (("moduleFold" + juce::String (section)).toRawUTF8(), sectionFolded[section]);
    resized();
}

bool MainComponent::sectionShown (int section)
{
    return sectionIsOpen (section);
}

int MainComponent::waveSectionHeight()
{
    return sectionH (sectionWave, sectionFallback (sectionWave));
}

void MainComponent::placeWaveParts (juce::Rectangle<int> area)
{
    waveform.setVisible (! waveHidden);
    waveform.setBounds (area);
}

// A section made taller in the zone over or under the middle takes that zone taller with it,
// so the drag shows instead of scrolling inside a zone that stays the same.
void MainComponent::fitZoneToSection (int section)
{
    if (! inZone (section))
        return;

    const int zone = sectionZone[section];
    const int which = zone == zoneTop ? 2 : (zone == zoneBottom ? 3 : -1);

    if (which < 0)
        return;

    zoneSize[which] = juce::jmax (zoneSize[which], zoneContentHeight (zone) + 4);
    storeIntProperty (("zoneSize" + juce::String (which)).toRawUTF8(), zoneSize[which]);
}

// How tall a zone's open devices stand: each title bar, and the device under it unless folded.
int MainComponent::zoneContentHeight (int zone)
{
    int total = 0;

    for (int section = 0; section < sectionCount; ++section)
        if (sectionZone[section] == zone && sectionShown (section) && sectionPanel (section) != nullptr)
            total += moduleHandleH + (sectionFolded[section] ? 0 : sectionPanelHeight (section) + 5);

    return total;
}

// Splits the window for Modular mode and returns the middle, where the usual workspace
// goes. The left zones stack in a column down the left side, the right zones down the
// right, and Top and Bottom sit over and under the middle. Zones with nothing open take
// no room, devices keep their own heights (a column scrolls when they do not fit), and
// the middle keeps at least middleMinWidth: the columns narrow before it does.
juce::Rectangle<int> MainComponent::layoutZones (juce::Rectangle<int> full)
{
    zoneArea = full;

    for (auto& rect : zoneRect)
        rect = {};

    for (auto& rect : zoneEdgeRect)
        rect = {};

    bool used[zoneCount] {};

    if (modularMode)
        for (int section = 0; section < sectionCount; ++section)
            if (inZone (section) && sectionShown (section) && sectionPanel (section) != nullptr)
                used[sectionZone[section]] = true;

    constexpr int edge = 5;
    auto area = full.withTrimmedBottom (3);
    const bool leftColumn = used[zoneTopLeft] || used[zoneLeft] || used[zoneBottomLeft];
    const bool rightColumn = used[zoneTopRight] || used[zoneRight] || used[zoneBottomRight];
    const int room = juce::jmax (0, area.getWidth() - juce::jmin (middleMinWidth, area.getWidth())
                                        - (leftColumn ? edge : 0) - (rightColumn ? edge : 0));
    int leftW = leftColumn ? juce::jmax (columnMinWidth, zoneSize[0]) : 0;
    int rightW = rightColumn ? juce::jmax (columnMinWidth, zoneSize[1]) : 0;

    if (leftW + rightW > room)
    {
        if (leftColumn && rightColumn)
        {
            const int total = leftW + rightW;
            leftW = room * leftW / juce::jmax (1, total);
            rightW = room - leftW;
        }
        else
        {
            leftW = leftColumn ? room : 0;
            rightW = rightColumn ? room : 0;
        }
    }

    if (leftColumn)
    {
        zoneRect[zoneLeft] = area.removeFromLeft (leftW);
        zoneEdgeRect[0] = area.removeFromLeft (edge);
    }

    if (rightColumn)
    {
        zoneRect[zoneRight] = area.removeFromRight (rightW);
        zoneEdgeRect[1] = area.removeFromRight (edge);
    }

    // Top and Bottom are as tall as their devices, up to the height their edge was dragged to.
    const int maxRow = juce::jmax (60, area.getHeight() * 70 / 100);

    if (used[zoneTop])
    {
        const int want = juce::jmin (zoneContentHeight (zoneTop) + 4, juce::jmax (60, zoneSize[2]), maxRow);
        zoneRect[zoneTop] = area.removeFromTop (want);
        zoneEdgeRect[2] = area.removeFromTop (edge);
    }

    if (used[zoneBottom])
    {
        const int want = juce::jmin (zoneContentHeight (zoneBottom) + 4, juce::jmax (60, zoneSize[3]), maxRow);
        zoneRect[zoneBottom] = area.removeFromBottom (want);
        zoneEdgeRect[3] = area.removeFromBottom (edge);
    }

    // Zones keep a margin from the window's edges, as the usual column does.
    for (int zone : { (int) zoneLeft, (int) zoneRight, (int) zoneTop, (int) zoneBottom })
    {
        auto& rect = zoneRect[zone];

        if (rect.isEmpty())
            continue;

        if (rect.getX() == full.getX())
            rect.removeFromLeft (juce::jmin (8, rect.getWidth()));

        if (rect.getRight() == full.getRight())
            rect.removeFromRight (juce::jmin (8, rect.getWidth()));

        if (zone != zoneBottom)
            rect.removeFromTop (juce::jmin (4, rect.getHeight()));
    }

    // Top and Bottom keep the width their sides were dragged to, centred over the middle.
    for (int which = 0; which < 2; ++which)
    {
        auto& rect = zoneRect[which == 0 ? zoneTop : zoneBottom];

        if (! rect.isEmpty() && zoneWidth[which] > 0 && zoneWidth[which] < rect.getWidth())
            rect = rect.withSizeKeepingCentre (zoneWidth[which], rect.getHeight());
    }

    zoneRect[zoneMiddle] = area;
    return area.withBottom (used[zoneBottom] ? area.getBottom() : full.getBottom());
}

// Lays the devices of the side zones into their views: on each side a column of three slots,
// each with its own scrolling view, and one view each over and under the middle.
void MainComponent::placeZones()
{
    const auto adopt = [] (juce::Component& parent, juce::Component* child)
    {
        if (child != nullptr && child->getParentComponent() != &parent)
            parent.addChildComponent (child);
    };

    for (int which = 0; which < 4; ++which)
    {
        const bool shown = modularMode && ! zoneEdgeRect[which].isEmpty();
        zoneEdge[which]->setVisible (shown);
        zoneEdge[which]->setBounds (shown ? zoneEdgeRect[which] : juce::Rectangle<int>());
    }

    // The sides of the Top and Bottom zones, just outside them: drag to narrow or widen them.
    for (int which = 0; which < 4; ++which)
    {
        const auto& rect = zoneRect[which / 2 == 0 ? zoneTop : zoneBottom];
        auto* side = zoneSide[which].get();
        const bool shown = modularMode && ! rect.isEmpty();
        side->setVisible (shown);

        if (shown)
        {
            const int x = which % 2 == 0 ? juce::jmax (0, rect.getX() - 6) : juce::jmin (getWidth() - 6, rect.getRight());
            side->setBounds (x, rect.getY(), 6, rect.getHeight());
            side->toFront (false);
        }
        else
        {
            side->setBounds ({});
        }
    }

    struct Column
    {
        int view;
        std::array<int, 3> zones;
        int count;
    };

    const Column columns[] = { { zoneLeft, { zoneTopLeft, zoneLeft, zoneBottomLeft }, 3 },
                               { zoneRight, { zoneTopRight, zoneRight, zoneBottomRight }, 3 },
                               { zoneTop, { zoneTop, zoneTop, zoneTop }, 1 },
                               { zoneBottom, { zoneBottom, zoneBottom, zoneBottom }, 1 } };
    bool placed[sectionCount] {};

    for (const auto& column : columns)
    {
        const auto rect = zoneRect[column.view];
        std::vector<int> groups[3];
        int groupH[3] {};

        if (modularMode && ! rect.isEmpty())
            for (int g = 0; g < column.count; ++g)
                for (int section = 0; section < sectionCount; ++section)
                    if (inZone (section) && sectionZone[section] == column.zones[(size_t) g]
                        && sectionShown (section) && sectionPanel (section) != nullptr)
                    {
                        groups[g].push_back (section);
                        groupH[g] += moduleHandleH + (sectionFolded[section] ? 0 : sectionPanelHeight (section) + 5);
                    }

        // Each slot of a side column (top, middle, bottom) has a view of its own, so a device
        // stays in the slot it was dropped in. When they all fit, top sits at the top, bottom at
        // the bottom and middle in the middle. When they do not, the slots in use share the
        // height (one that needs less than its share keeps only what it needs) and each scrolls.
        const int height = rect.getHeight();
        int bandH[3] {};
        int total = 0;

        for (int g = 0; g < column.count; ++g)
            total += groupH[g];

        // The one device that takes the zone's free height, and how much it gets (less than 0
        // when the picture gives up height to fit).
        int fillSection = -1;
        int fillExtra = 0;

        if (total <= height)
        {
            for (int g = 0; g < column.count; ++g)
                bandH[g] = groupH[g];

            // The devices fill the zone, with no empty space under them: the browser takes the free
            // height, else the clips, or else the last device open in the column. The wave never
            // does: it keeps the height its bottom edge was dragged to.
            int fillGroup = -1;

            for (int wanted : { (int) sectionBrowser, (int) sectionClips })
            {
                for (int g = 0; g < column.count && fillGroup < 0; ++g)
                    if (std::find (groups[g].begin(), groups[g].end(), wanted) != groups[g].end() && ! sectionFolded[wanted])
                    {
                        fillGroup = g;
                        fillSection = wanted;
                    }

                if (fillGroup >= 0)
                    break;
            }

            for (int g = column.count - 1; g >= 0 && fillGroup < 0; --g)
                for (auto it = groups[g].rbegin(); it != groups[g].rend(); ++it)
                    if (! sectionFolded[*it] && *it != sectionWave)
                    {
                        fillGroup = g;
                        fillSection = *it;
                        break;
                    }

            if (fillGroup >= 0)
            {
                fillExtra = height - total;
                bandH[fillGroup] += fillExtra;
            }
        }
        else
        {
            bool settled[3] {};
            int remaining = height;
            int open = 0;

            for (int g = 0; g < column.count; ++g)
                if (groupH[g] > 0)
                    ++open;

            for (bool changed = true; changed && open > 0;)
            {
                changed = false;
                const int share = remaining / open;

                for (int g = 0; g < column.count; ++g)
                {
                    if (groupH[g] > 0 && ! settled[g] && groupH[g] <= share)
                    {
                        bandH[g] = groupH[g];
                        settled[g] = true;
                        remaining -= groupH[g];
                        --open;
                        changed = true;
                    }
                }
            }

            for (int g = 0, left = open; g < column.count; ++g)
            {
                if (groupH[g] > 0 && ! settled[g])
                {
                    bandH[g] = left == 1 ? remaining : remaining / left;
                    remaining -= bandH[g];
                    --left;
                }
            }
        }

        int bandY[3] {};
        bandY[0] = 0;

        if (column.count == 3)
        {
            bandY[2] = height - bandH[2];
            bandY[1] = juce::jlimit (bandH[0], juce::jmax (bandH[0], bandY[2] - bandH[1]), (height - bandH[1]) / 2);
        }

        for (int g = 0; g < 3; ++g)
        {
            // Single-slot columns (over and under the middle) only use their first view.
            if (g >= column.count)
                break;

            auto& view = zoneView[column.zones[(size_t) g]]->view;
            auto& body = zoneView[column.zones[(size_t) g]]->body;

            if (groupH[g] <= 0 || bandH[g] <= 0)
            {
                view.setVisible (false);
                view.setBounds ({});
                continue;
            }

            view.setVisible (true);
            view.setBounds (rect.getX(), rect.getY() + bandY[g], rect.getWidth(), bandH[g]);
            const bool scrolls = groupH[g] > bandH[g];
            const int width = juce::jmax (0, rect.getWidth() - (scrolls ? view.getScrollBarThickness() : 0));
            int y = 0;

            for (int section : groups[g])
            {
                auto* panel = sectionPanel (section);
                auto* handle = moduleHandle[section].get();
                auto* grip = sectionGrip[section].get();
                adopt (body, handle);
                adopt (body, panel);
                adopt (body, grip);
                placed[section] = true;
                const int inset = sectionInset (section);
                handle->setVisible (true);
                // Every title bar spans the zone, so they line up whatever the device's own inset.
                handle->setBounds (0, y, width, moduleHandleH);
                handle->repaint();
                y += moduleHandleH;

                if (sectionFolded[section])
                {
                    panel->setVisible (false);
                    grip->setVisible (false);
                    continue;
                }

                const int panelH = sectionPanelHeight (section) + (section == fillSection ? fillExtra : 0);
                // A device stretched to fill drags from the height it shows.
                sectionLive[section] = section == fillSection && fillExtra > 0 ? panelH : sectionH (section, sectionFallback (section));
                panel->setVisible (true);
                panel->setBounds (inset, y, juce::jmax (0, width - inset * 2), panelH);
                y += panelH;
                grip->setVisible (true);
                grip->setBounds (0, y, width, 5);
                grip->toFront (false);
                y += 5;
            }

            body.setSize (width, juce::jmax (y, bandH[g]));
        }

        // A side column's unused slots, and the views of a column that is not shown at all.
        if (column.count == 3)
            for (int g = 0; g < 3; ++g)
                if (groupH[g] <= 0)
                    zoneView[column.zones[(size_t) g]]->view.setVisible (false);
    }

    // Devices that belong to a side zone but are closed, or whose zone is not shown: hidden.
    for (int section = 0; section < sectionCount; ++section)
    {
        if (! inZone (section) || placed[section])
            continue;

        for (auto* part : { sectionPanel (section), (juce::Component*) moduleHandle[section].get(), (juce::Component*) sectionGrip[section].get() })
            if (part != nullptr && part->getParentComponent() != &listBody)
                part->setVisible (false);
    }

}

int MainComponent::zoneAt (juce::Point<int> point) const
{
    if (! zoneArea.contains (point) || zoneArea.getWidth() < 3 || zoneArea.getHeight() < 3)
        return -1;

    const int column = juce::jlimit (0, 2, (point.x - zoneArea.getX()) * 3 / zoneArea.getWidth());
    const int row = juce::jlimit (0, 2, (point.y - zoneArea.getY()) * 3 / zoneArea.getHeight());
    return row * 3 + column;
}

void MainComponent::moveSection (int section, int zone)
{
    if (! juce::isPositiveAndBelow (section, (int) sectionCount) || ! juce::isPositiveAndBelow (zone, (int) zoneCount))
        return;

    sectionZone[section] = zone;
    storeIntProperty (("moduleZone" + juce::String (section)).toRawUTF8(), zone);
    setStatus (sectionTitle (section) + " moved to " + zoneName (zone).toLowerCase() + ".");
    resized();
}

void MainComponent::showModuleMenu (int section)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (theme.get());

    // The browser, the clips, and the wave move only by dragging their bars.
    if (section < sectionBrowser || section == sectionMaster)
    {
        menu.addSectionHeader ("Move " + sectionTitle (section) + " to");

        for (int zone = 0; zone < zoneCount; ++zone)
            menu.addItem (zone + 1, zoneName (zone), true, sectionZone[section] == zone);

        menu.addSeparator();
    }

    menu.addItem (101, section == sectionBrowser ? "Hide browser"
                     : section == sectionClips ? "Hide clip list"
                     : section == sectionWave ? "Hide wave"
                     : section == sectionIo ? "Hide inputs/outputs"
                     : section == sectionExport ? "Hide export settings"
                     : section == sectionTransport ? "Hide playback controls" : "Close device");
    menu.addItem (100, "Put every device back in the middle");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (moduleHandle[section].get()),
                        [safe = juce::Component::SafePointer<MainComponent> (this), section] (int result)
    {
        if (safe == nullptr || result <= 0)
            return;

        if (result == 101)
        {
            safe->closeSection (section);
            return;
        }

        if (result == 100)
        {
            for (int index = 0; index < sectionCount; ++index)
            {
                safe->sectionZone[index] = zoneMiddle;
                storeIntProperty (("moduleZone" + juce::String (index)).toRawUTF8(), zoneMiddle);
            }

            safe->setStatus ("Every device is back in the middle.");
            safe->resized();
            return;
        }

        safe->moveSection (section, result - 1);
    });
}

void MainComponent::dragModule (int section, juce::Point<int> point)
{
    if (! zoneDrop->isVisible())
    {
        // The web page is a native window drawn over everything, so it steps aside
        // while the zones are shown; the layout brings it back.
        if (browser != nullptr)
            browser->setVisible (false);

        zoneDrop->section = section;
        zoneDrop->setBounds (zoneArea);
        zoneDrop->setVisible (true);
        zoneDrop->toFront (false);
    }

    const int zone = zoneAt (point);

    if (zone != zoneDrop->hovered)
    {
        zoneDrop->hovered = zone;
        zoneDrop->repaint();
    }
}

void MainComponent::dropModule (int section, juce::Point<int> point)
{
    zoneDrop->setVisible (false);
    zoneDrop->hovered = -1;
    const int zone = zoneAt (point);

    if (zone >= 0 && zone != sectionZone[section])
        moveSection (section, zone);
    else
        resized();
}

MainComponent::ModuleHandle::ModuleHandle (MainComponent& ownerIn, int sectionIn)
    : owner (ownerIn),
      section (sectionIn)
{
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    setRepaintsOnMouseActivity (true);
}

void MainComponent::ModuleHandle::paint (juce::Graphics& g)
{
    // Square, and the full width, so its ends line up with the device's border below.
    auto bounds = getLocalBounds().toFloat().withTrimmedBottom (1.0f);
    g.setColour (juce::Colour (isMouseOverOrDragging() ? 0xff34373c : 0xff26282c));
    g.fillRect (bounds);

    // Six dots: the grip.
    g.setColour (juce::Colour (0xff9197a1));

    for (int column = 0; column < 2; ++column)
        for (int row = 0; row < 3; ++row)
            g.fillEllipse (8.0f + (float) column * 4.0f, bounds.getCentreY() - 5.0f + (float) row * 4.0f, 2.0f, 2.0f);

    if (foldArea().isEmpty())
    {
        g.setColour (juce::Colour (0xffe7e9ea));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (owner.sectionTitle (section), getLocalBounds().withTrimmedLeft (22).withTrimmedRight (6),
                    juce::Justification::centredLeft, true);
        return;
    }

    // The fold arrow at the right: pointing down while open, left while folded.
    const auto arrow = foldArea().toFloat().withSizeKeepingCentre (8.0f, 8.0f);
    juce::Path triangle;

    if (owner.sectionFolded[section])
        triangle.addTriangle (arrow.getRight(), arrow.getY(), arrow.getRight(), arrow.getBottom(), arrow.getX(), arrow.getCentreY());
    else
        triangle.addTriangle (arrow.getX(), arrow.getY(), arrow.getRight(), arrow.getY(), arrow.getCentreX(), arrow.getBottom());

    g.setColour (juce::Colour (overFold ? 0xffe7e9ea : 0xff9197a1));
    g.fillPath (triangle);

    g.setColour (juce::Colour (0xffe7e9ea));
    g.setFont (juce::FontOptions (12.0f));
    auto text = getLocalBounds().withTrimmedLeft (22).withTrimmedRight (foldArea().getWidth() + 6);
    g.drawText (owner.sectionTitle (section), text, juce::Justification::centredLeft, true);
}

void MainComponent::ModuleHandle::mouseMove (const juce::MouseEvent& event)
{
    const bool over = foldArea().contains (event.getPosition());

    if (over != overFold)
    {
        overFold = over;
        setMouseCursor (over ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::DraggingHandCursor);
        repaint();
    }
}

void MainComponent::ModuleHandle::mouseEnter (const juce::MouseEvent&)
{
    if (section >= sectionBrowser && section != sectionMaster)
        owner.showHint ("Drag to move the " + owner.sectionTitle (section).toLowerCase()
                        + " to another part of the window. Drop it in the middle to bring it back.");
    else
        owner.showHint ("Drag to move this device to another part of the window. The arrow folds it to just this bar. Right-click for a list of places.");
}

void MainComponent::ModuleHandle::mouseExit (const juce::MouseEvent&)
{
    overFold = false;
    owner.clearHint();
}

void MainComponent::ModuleHandle::mouseDown (const juce::MouseEvent& event)
{
    dragging = false;

    if (event.mods.isPopupMenu())
        owner.showModuleMenu (section);
}

void MainComponent::ModuleHandle::mouseDrag (const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
        return;

    if (! dragging && event.getDistanceFromDragStart() < 5)
        return;

    dragging = true;
    owner.dragModule (section, event.getEventRelativeTo (&owner).getPosition());
}

void MainComponent::ModuleHandle::mouseUp (const juce::MouseEvent& event)
{
    if (! dragging)
    {
        // A click on the arrow, or a double-click anywhere on the bar, folds or opens the device.
        if (! event.mods.isPopupMenu() && ! foldArea().isEmpty()
            && (foldArea().contains (event.getPosition()) || event.getNumberOfClicks() >= 2))
        {
            // The browser in the middle hides, as the globe on the menu row does, so the work takes
            // its room; the globe brings it back. In a zone it folds like any device.
            if (section == sectionBrowser && ! owner.inZone (section))
            {
                owner.setBrowserHidden (true);
                owner.setStatus ("Browser hidden. The globe on the menu row shows it again.");
            }
            else
            {
                owner.toggleFold (section);
            }
        }

        return;
    }

    dragging = false;
    // The drop may move this bar to another parent, so nothing of it is used after.
    owner.dropModule (section, event.getEventRelativeTo (&owner).getPosition());
}

MainComponent::ZoneEdge::ZoneEdge (MainComponent& ownerIn, int whichIn)
    : owner (ownerIn),
      which (whichIn)
{
    setMouseCursor (which < 2 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
    setRepaintsOnMouseActivity (true);
}

void MainComponent::ZoneEdge::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));

    if (! isMouseOverOrDragging())
        return;

    g.setColour (juce::Colour (0xff9197a1));

    if (which < 2)
        g.fillRect (std::floor ((float) getWidth() * 0.5f), 0.0f, 1.0f, (float) getHeight());
    else
        g.fillRect (0.0f, std::floor ((float) getHeight() * 0.5f), (float) getWidth(), 1.0f);
}

void MainComponent::ZoneEdge::mouseDown (const juce::MouseEvent& event)
{
    anchor = which < 2 ? event.getScreenX() : event.getScreenY();
    const auto& rect = owner.zoneRect[which == 0 ? zoneLeft : which == 1 ? zoneRight : which == 2 ? zoneTop : zoneBottom];
    anchorSize = which < 2 ? rect.getWidth() + 8 : rect.getHeight() + 4;
}

void MainComponent::ZoneEdge::mouseDrag (const juce::MouseEvent& event)
{
    const int now = which < 2 ? event.getScreenX() : event.getScreenY();
    const int delta = now - anchor;
    // Left and top grow as the edge moves right or down; right and bottom the other way.
    int size = anchorSize + (which == 0 || which == 2 ? delta : -delta);

    // Only as far as there is room, so the edge stays under the mouse both ways: a column up to
    // the middle's least width beside the other column, Top and Bottom up to most of the height.
    if (which < 2)
    {
        const auto& other = owner.zoneRect[which == 0 ? zoneRight : zoneLeft];
        const int otherW = other.isEmpty() ? 0 : other.getWidth() + 8 + 5;
        const int most = owner.getWidth() - middleMinWidth - otherW - 5 - 8;
        size = juce::jlimit (columnMinWidth, juce::jmax (columnMinWidth, most), size);
    }
    else
    {
        size = juce::jlimit (60, juce::jmax (60, owner.getHeight() * 70 / 100), size);
    }

    if (owner.zoneSize[which] == size)
        return;

    owner.zoneSize[which] = size;
    owner.resized();
}

void MainComponent::ZoneEdge::mouseUp (const juce::MouseEvent&)
{
    storeIntProperty (("zoneSize" + juce::String (which)).toRawUTF8(), owner.zoneSize[which]);
}

void MainComponent::ZoneEdge::mouseDoubleClick (const juce::MouseEvent&)
{
    owner.zoneSize[which] = which < 2 ? 420 : 300;
    storeIntProperty (("zoneSize" + juce::String (which)).toRawUTF8(), owner.zoneSize[which]);
    owner.resized();
}

MainComponent::ZoneDrop::ZoneDrop (MainComponent& ownerIn)
    : owner (ownerIn)
{
    setInterceptsMouseClicks (false, false);
}

void MainComponent::ZoneDrop::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0x8c000000));
    const float cellW = (float) getWidth() / 3.0f;
    const float cellH = (float) getHeight() / 3.0f;

    for (int zone = 0; zone < zoneCount; ++zone)
    {
        const juce::Rectangle<float> cell ((float) (zone % 3) * cellW, (float) (zone / 3) * cellH, cellW, cellH);
        const auto box = cell.reduced (6.0f);
        const bool lit = zone == hovered;
        g.setColour (juce::Colours::white.withAlpha (lit ? 0.2f : 0.05f));
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (juce::Colours::white.withAlpha (lit ? 0.85f : 0.3f));
        g.drawRoundedRectangle (box, 6.0f, lit ? 2.0f : 1.0f);
        g.setFont (juce::FontOptions (lit ? 16.0f : 14.0f));
        g.drawText (owner.zoneName (zone), box, juce::Justification::centred, false);
    }

    if (juce::isPositiveAndBelow (section, (int) sectionCount))
    {
        g.setColour (juce::Colour (0xffe7e9ea));
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("Move " + owner.sectionTitle (section), getLocalBounds().removeFromTop (24), juce::Justification::centred, false);
    }
}

void MainComponent::placeTransportRow (juce::Rectangle<int> row)
{
    if (row.isEmpty())
    {
        for (auto* part : { (juce::Component*) &skipBackButton, (juce::Component*) &playButton, (juce::Component*) &pauseButton,
                            (juce::Component*) &stopButton, (juce::Component*) &recordButton, (juce::Component*) &loopTransportButton,
                            (juce::Component*) &clipVolumeDial, (juce::Component*) &lengthBox, (juce::Component*) &startBox,
                            (juce::Component*) &endBox, (juce::Component*) &clipPanBar, (juce::Component*) &clipWidthBar })
            part->setBounds ({});

        return;
    }

    constexpr int transportButton = 22;
    constexpr int transportGap = 4;
    const int transportWidth = transportButton * 6 + transportGap * 5;
    constexpr int volumeGap = 22;
    constexpr int volumeW = 210;
    const int groupWidth = transportWidth + volumeGap + volumeW;
    constexpr int leftPad = 8;
    constexpr int square = 32;
    constexpr int timeGap = 6;
    // Matches the wave's own inset, so the bar ends where the wave does.
    constexpr int volumeRightPad = 8;
    // The fields show seconds with two decimals, so ten minutes is "600.00".
    // Rewind, Play, Pause, Stop, and Record sit on the centre of the clip view.
    // They move right only when that centre would cover the time fields.
    const int timeFit = juce::GlyphArrangement::getStringWidthInt (startBox.getFont(), "600.00") + 10;
    int timeBox = timeFit;
    int fieldsW = square + timeGap + timeBox + timeGap + timeBox;
    const int rowRoom = juce::jmax (0, row.getWidth() - leftPad - volumeRightPad);

    if (rowRoom < fieldsW + groupWidth + 16)
    {
        const int spare = rowRoom - groupWidth - 16 - square - timeGap * 2;
        timeBox = juce::jlimit (52, timeFit, spare / 2);
        fieldsW = square + timeGap + timeBox + timeGap + timeBox;
    }

    const int clearFields = row.getX() + leftPad + fieldsW + 8;
    const int rightLimit = row.getRight() - volumeRightPad - groupWidth;
    int buttonX = row.getX() + juce::jmax (0, (row.getWidth() - transportWidth) / 2);
    buttonX = juce::jmax (buttonX, clearFields);

    if (rightLimit > clearFields)
        buttonX = juce::jmin (buttonX, rightLimit);
    const int buttonY = row.getY() + (row.getHeight() - transportButton) / 2;
    skipBackButton.setBounds (buttonX, buttonY, transportButton, transportButton);
    playButton.setBounds (buttonX + (transportButton + transportGap), buttonY, transportButton, transportButton);
    pauseButton.setBounds (buttonX + 2 * (transportButton + transportGap), buttonY, transportButton, transportButton);
    stopButton.setBounds (buttonX + 3 * (transportButton + transportGap), buttonY, transportButton, transportButton);
    recordButton.setBounds (buttonX + 4 * (transportButton + transportGap), buttonY, transportButton, transportButton);
    loopTransportButton.setBounds (buttonX + 5 * (transportButton + transportGap), buttonY, transportButton, transportButton);
    {
        const int volumeRight = row.getRight() - volumeRightPad;
        const int afterButtons = buttonX + transportWidth + volumeGap;
        const int volumeX = juce::jmax (afterButtons, volumeRight - volumeW);
        const int volumeFits = juce::jmin (volumeW, volumeRight - volumeX);

        // The pan knob sits just right of the End field, as tall as the fields and level with
        // them, when it clears Rewind. Its value shows under it while it is dragged.
        const int panX = clearFields;
        const int panW = square + 8;
        const bool panFits = panX + panW + 8 <= buttonX;
        clipPanBar.setVisible (panFits);
        clipPanBar.setBounds (panFits ? juce::Rectangle<int> (panX, row.getCentreY() - square / 2, panW,
                                                              square + (int) PanBar::labelH)
                                      : juce::Rectangle<int>());

        // Width, right of Pan, only while the clip is set to Mono.
        const int widthX = panX + panW + 4;
        const bool widthFits = panFits && clipWidthWanted && widthX + panW + 8 <= buttonX;
        clipWidthBar.setVisible (widthFits);
        clipWidthBar.setBounds (widthFits ? juce::Rectangle<int> (widthX, row.getCentreY() - square / 2, panW,
                                                                  square + (int) PanBar::labelH)
                                          : juce::Rectangle<int>());

        clipVolumeDial.setVisible (volumeFits >= 100);
        // Taller than it draws, so a click just above or below the bar or speaker still lands.
        constexpr int volumeReach = 8;
        clipVolumeDial.setBounds (volumeFits >= 100 ? juce::Rectangle<int> (volumeX, buttonY - volumeReach, volumeFits,
                                                                            transportButton + volumeReach * 2)
                                                   : juce::Rectangle<int>());
    }

    lengthLabel.setVisible (false);
    auto fieldArea = juce::Rectangle<int> (row.getX() + leftPad, row.getY(), fieldsW, row.getHeight());
    lengthBox.setVisible (true);
    startBox.setVisible (true);
    endBox.setVisible (true);
    lengthBox.setBounds (fieldArea.removeFromLeft (square).withSizeKeepingCentre (square, square));
    fieldArea.removeFromLeft (timeGap);
    startBox.setBounds (fieldArea.removeFromLeft (timeBox).withSizeKeepingCentre (timeBox, square));
    fieldArea.removeFromLeft (timeGap);
    endBox.setBounds (fieldArea.removeFromLeft (timeBox).withSizeKeepingCentre (timeBox, square));
    outDial.setVisible (false);
    inDial.setVisible (false);
    outDial.setBounds ({});
    inDial.setBounds ({});
}

namespace
{
// Wide enough for the longest choice in full: the label pads 12 left and 4 right, and the arrow takes 30.
int choiceFit (juce::ComboBox& box, std::initializer_list<const char*> words)
{
    const auto font = box.getLookAndFeel().getComboBoxFont (box);
    int widest = 0;

    for (const auto* word : words)
        widest = juce::jmax (widest, juce::GlyphArrangement::getStringWidthInt (font, word));

    return widest + 12 + 4 + 2 + 30 + 4;
}

// As wide as the box's longest choice, so none is cut short.
int fitItems (juce::ComboBox& box)
{
    const auto font = box.getLookAndFeel().getComboBoxFont (box);
    int widest = 0;

    for (int item = 0; item < box.getNumItems(); ++item)
        widest = juce::jmax (widest, juce::GlyphArrangement::getStringWidthInt (font, box.getItemText (item)));

    return widest + 12 + 4 + 2 + 30 + 4;
}
} // namespace

void MainComponent::placeIoRows (juce::Rectangle<int> area)
{
    const bool shown = ! area.isEmpty();
    sourceBox.setVisible (shown);
    playbackBox.setVisible (shown);

    if (! shown)
        return;

    // Input and output, the same width, sized to the longer name.
    constexpr int gap = 6;
    const auto closedComboWidth = [this] (juce::ComboBox& box)
    {
        const auto font = getLookAndFeel().getComboBoxFont (box);
        return juce::GlyphArrangement::getStringWidthInt (font, box.getText()) + 52;
    };
    auto row = area.removeFromTop (32);
    const int pairWidth = juce::jlimit (90, juce::jmax (90, (row.getWidth() - gap) / 2),
                                        juce::jmax (closedComboWidth (sourceBox), closedComboWidth (playbackBox)));
    sourceBox.setBounds (row.removeFromLeft (pairWidth));
    row.removeFromLeft (gap);
    playbackBox.setBounds (row.removeFromLeft (pairWidth));
}

void MainComponent::placeExportRows (juce::Rectangle<int> area)
{
    const bool shown = ! area.isEmpty();
    const bool videoPicked = videoTake();
    const bool showDownload = directTake();

    takeModeBox.setVisible (shown);
    takeKindBox.setVisible (shown);
    downloadButton.setVisible (shown && showDownload);

    // Audio picked: the save format. Video picked: the format a downloaded video is saved in.
    videoFormatBox.setVisible (shown && videoPicked);

    for (auto* box : { &formatBox, &depthBox, &rateBox })
        box->setVisible (shown && ! videoPicked);

    for (auto* part : { (juce::Component*) &savePath, (juce::Component*) &folderButton, (juce::Component*) &openFolderButton })
        part->setVisible (shown);

    if (! shown)
        return;

    constexpr int gap = 6;
    const auto take = [&] (juce::Rectangle<int>& row, juce::Component& part, int width)
    {
        part.setBounds (row.removeFromLeft (juce::jmin (width, juce::jmax (0, row.getWidth()))));
        row.removeFromLeft (juce::jmin (gap, juce::jmax (0, row.getWidth())));
    };

    // How a page is taken: Web or Direct, Audio or Video, the video's format, and Direct's download.
    {
        auto row = area.removeFromTop (32);
        take (row, takeModeBox, juce::jmax (80, choiceFit (takeModeBox, { "Direct", "Web" })));
        take (row, takeKindBox, juce::jmax (84, choiceFit (takeKindBox, { "Audio", "Video" })));

        if (showDownload)
            take (row, downloadButton, 32);

        // Then where clips and exports are saved: the folder, choose another, and open it.
        row.removeFromLeft (juce::jmin (6, row.getWidth()));
        openFolderButton.setBounds (row.removeFromRight (juce::jmin (32, row.getWidth())));
        row.removeFromRight (juce::jmin (4, row.getWidth()));
        folderButton.setBounds (row.removeFromRight (juce::jmin (32, row.getWidth())));
        row.removeFromRight (juce::jmin (6, row.getWidth()));
        savePath.setBounds (row);
    }

    area.removeFromTop (8);

    // What is saved: the sound's format, or the downloaded video's.
    {
        auto row = area.removeFromTop (32);

        if (videoPicked)
        {
            take (row, videoFormatBox, juce::jmax (110, fitItems (videoFormatBox) + 16));
        }
        else
        {
            // A little past the measured width: the drawn text runs wider than the font measures.
            take (row, formatBox, juce::jmax (100, fitItems (formatBox) + 16));
            take (row, depthBox, juce::jmax (100, fitItems (depthBox) + 16));
            take (row, rateBox, juce::jmax (130, fitItems (rateBox) + 16));
        }
    }

}

void MainComponent::resized()
{
    if (midiMap != nullptr)
        midiMap->setBounds (getLocalBounds());

    auto full = getLocalBounds();

    // The window caption is the native title bar. File, Edit, Options, and Help
    // sit on the client row under it. The star and saved pages are on the
    // address line, at the right. The 1px rule under the menu row belongs to it.
    constexpr int control = 32;
    constexpr int headerGap = 8;
    constexpr int barPad = 4;
    logoWord.setVisible (false);
    minimiseButton.setVisible (false);
    maximiseButton.setVisible (false);
    closeButton.setVisible (false);

    auto menuRow = full.removeFromTop (control);
    full.removeFromTop (1);
    topRow = { 0, 0, getWidth(), control + 1 };

    // Modular mode: one canvas as tall as its tallest column. With more than the window shows,
    // one bar at the right edge scrolls the whole canvas, and everything is laid out moved up by it.
    modularVisibleH = full.getHeight();

    if (modularMode)
    {
        const int wanted = juce::jmax (modularVisibleH, modularNeededH);
        const bool scrolls = wanted > modularVisibleH + 2;
        modularScrollY = scrolls ? juce::jlimit (0, wanted - modularVisibleH, modularScrollY) : 0;

        if (modularBar.getParentComponent() != this)
        {
            addChildComponent (modularBar);
            modularBar.setLookAndFeel (chunkyScrollLook.get());
            modularBar.setAutoHide (false);
            modularBar.addListener (this);
            addChildComponent (menuBackdrop);
            menuBackdrop.setInterceptsMouseClicks (true, false);
        }

        modularBar.setVisible (scrolls);

        if (scrolls)
        {
            modularBar.setBounds (full.removeFromRight (workBarW).withTrimmedBottom (3));
            modularBar.setRangeLimits (0.0, (double) wanted, juce::dontSendNotification);
            modularBar.setCurrentRange ((double) modularScrollY, (double) modularVisibleH, juce::dontSendNotification);
            modularBar.setSingleStepSize (48.0);
        }

        full = { full.getX(), full.getY() - modularScrollY, full.getWidth(), wanted };
    }
    else
    {
        modularScrollY = 0;
        modularBar.setVisible (false);
    }

    canvasTop = full.getY();
    menuBackdrop.setVisible (modularMode && modularScrollY > 0);

    // The Ø icon and Web Sampler are in the window's title bar, so the menu row starts with File.
    mothButton.setVisible (false);
    appName.setVisible (false);

    int menusW = 0;
    int menuIndex = 0;

    for (const auto& name : getMenuBarNames())
        menusW += getLookAndFeel().getMenuBarItemWidth (menuBar, menuIndex++, name);

    // The bar is only as wide as the items, so a click on File, Edit, Options, or
    // Help opens the menu and the rest of the row does not.
    menuBar.setBounds (menuRow.getX(), menuRow.getY(),
                        juce::jmin (menusW, juce::jmax (0, menuRow.getWidth())), control);

    // The menu row's right side, left to right: Export, Clips, Modular, the Browser, Inputs and
    // outputs, and Devices at the edge.
    // The loading bar takes the room between the menus and them.
    juce::Rectangle<int> menuSpare;
    {
        syncModeTicks();
        auto row = menuRow.withLeft (menuBar.getRight() + 12).withTrimmedRight (8).reduced (0, 3);
        constexpr int gap = 6;

        for (auto* tick : { &devicesTick, &ioTick, &browserTick, &modularTick, &clipsTick, &exportTick })
        {
            // Hidden from the right-click Hide menu, the loading bar takes their room.
            tick->setVisible (! ticksHidden);

            if (ticksHidden)
                continue;

            auto slot = row.removeFromRight (juce::jmin (24, juce::jmax (0, row.getWidth())));
            tick->setBounds (slot.withSizeKeepingCentre (24, 22));
            row.removeFromRight (juce::jmin (gap, juce::jmax (0, row.getWidth())));
        }

        menuSpare = row.withTrimmedRight (juce::jmin (12, row.getWidth()));
    }

    // Modular mode takes the zones holding devices first; the usual layout fills the middle.
    auto area = layoutZones (full);
    placingZones = true;
    placeZones();
    placingZones = false;
    // Beside a side column the margin is narrower: the column's edge already spaces them.
    area.removeFromLeft (zoneRect[zoneLeft].isEmpty() ? 10 : 5);
    // The work area's up-down bar has its own strip at the right, so showing it never narrows
    // the devices and the tool rows. In Modular mode the canvas's one bar does that job.
    area.removeFromRight ((zoneRect[zoneRight].isEmpty() ? 10 : 5) + (modularMode ? 0 : workBarW));
    // Three pixels under the browser and the work area, so neither sits on
    // the taskbar. Both columns stop on the same line.
    area.removeFromBottom (3);

    // The loading bar stays in the blank to the right of the sample rate.
    // Hover text and status sit under the clip list.
    auto placeAnalyzeSlot = [&] (juce::Rectangle<int> row)
    {
        if (analysisNoteLabel.isVisible() && row.getWidth() >= 40 && row.getHeight() > 8)
        {
            workBar.setBounds ({});
            workLabel.setBounds ({});
            workStop.setBounds ({});
            analysisNoteLabel.setBounds (row.reduced (0, 2));
            return;
        }

        analysisNoteLabel.setBounds ({});

        if (! workShown || row.getWidth() < 48 || row.getHeight() < 8)
        {
            workBar.setBounds ({});
            workLabel.setBounds ({});
            workStop.setBounds ({});
            return;
        }

        auto slot = row;

        if (slot.getWidth() > 16)
            slot.removeFromRight (8);

        // Half the blank, on its right side. What it is doing sits to its left.
        auto words = slot;
        slot = slot.removeFromRight (juce::jmax (40, slot.getWidth() / 2));
        workBar.setBounds (slot.withSizeKeepingCentre (slot.getWidth(), 8));
        words.setRight (slot.getX() - 8);

        if (workStop.isVisible() && words.getWidth() >= 52)
        {
            workStop.setBounds (words.removeFromRight (48).withSizeKeepingCentre (48, juce::jmin (22, row.getHeight())));
            words.removeFromRight (6);
        }
        else
            workStop.setBounds ({});

        workLabel.setBounds (words.getWidth() >= 40 ? words.reduced (0, 2) : juce::Rectangle<int>());
    };

    // In a Modular zone, the browser leaves the middle to the work column alone, centred as
    // with the browser hidden, and its page and bars go over its slot in the zone. Folded, or
    // with no room in its zone, it is hidden rather than coming back to the middle.
    const bool pageInZone = browserInZone();
    const bool pageZoneShown = pageInZone && browserSlot.getParentComponent() != &listBody
                               && browserSlot.isVisible() && ! sectionFolded[sectionBrowser];
    const bool hidePage = browserHidden || (pageInZone && ! pageZoneShown);
    const bool middleOnly = hidePage || pageInZone;

    // The clip list keeps its width while the window is wide. A smaller window
    // gives room to the folder field first, so that bar stays readable. The
    // stored split is left alone, and maximizing brings the list back.
    constexpr int splitterWidth = 5;
    constexpr int minBrowser = 280;
    constexpr int minList = 340;
    constexpr int toolGap = 8;
    constexpr int toolPad = 8;
    constexpr int tempoW = 70;
    constexpr int editW = 48;
    constexpr int tuneW = 62;
    constexpr int drumW = 62;
    constexpr int seqW = 42;
    constexpr int keysW = 0;
    constexpr int rollW = 66;
    constexpr int spectrumW = 86;
    constexpr int eqW = 42;
    constexpr int fxW = 42;
    constexpr int dynamicsW = 96;
    constexpr int masterW = 70;
    constexpr int driveW = 58;
    constexpr int arpW = 50;
    constexpr int beatW = 64;
    constexpr int filterW = 56;
    constexpr int mixerW = 62;
    constexpr int glitchW = 66;
    constexpr int samplerW = 78;
    constexpr int vocoderW = 84;
    // Both tool rows, including the 8px pad and the gaps. Hide browser centers
    // on this width so the tools stay readable and the column is not stretched.
    constexpr int toolRow1 = toolPad + mixerW + toolGap + tempoW + toolGap + tuneW + toolGap + spectrumW + toolGap
                           + seqW + toolGap + rollW + toolGap + drumW + toolGap + keysW + toolGap
                           + samplerW + toolGap + beatW + toolPad;
    constexpr int toolRow2 = toolPad + masterW + toolGap + eqW + toolGap + dynamicsW + toolGap + fxW + toolGap
                           + editW + toolGap + driveW + toolGap + glitchW + toolGap + vocoderW + toolGap
                           + arpW + toolGap + filterW + toolPad;
    constexpr int toolColumnMin = toolRow1 > toolRow2 ? toolRow1 : toolRow2;
    constexpr int pathMin = 260;
    constexpr int folderChrome = 32 + 4 + 32 + 6;
    // Web / Direct and the take choices moved to the menu row, so the folder row needs less.
    constexpr int pathPageNeed = folderChrome + pathMin + 8;
    const int contentW = area.getWidth();
    const int maxList = juce::jmax (minList, contentW - splitterWidth - minBrowser);
    // Until the splitter is dragged, the browser takes 55% of the width and the work column 45%.
    const int wantedList = clipListWidth > 0 ? clipListWidth : juce::jmax (workColumnLeast, (contentW - splitterWidth) * 45 / 100);
    int listWidth = wantedList;

    if (contentW >= minBrowser + minList + splitterWidth)
    {
        // Only a drag stores the limited width. At launch the window lays out small
        // before it opens full size, and storing that kept the column too narrow for
        // the second tool row, so Looper and Filter were hidden until Reset view.
        if (splitterHeld && clipListWidth > 0)
            clipListWidth = juce::jlimit (minList, maxList, clipListWidth);

        listWidth = juce::jlimit (minList, maxList, wantedList);

        if (contentW - splitterWidth - listWidth < pathPageNeed)
            listWidth = juce::jlimit (minList, listWidth, contentW - splitterWidth - pathPageNeed);
    }
    else
    {
        listWidth = juce::jlimit (0, contentW, wantedList);
    }

    if (updateShown)
    {
        area.removeFromBottom (4);
        auto updateRow = area.removeFromBottom (28);
        updateButton.setBounds (updateRow.removeFromRight (96));
        updateRow.removeFromRight (8);
        updateLabel.setBounds (updateRow);
    }
    else
    {
        updateButton.setBounds ({});
        updateLabel.setBounds ({});
    }

    // The window title carries the product name. Back, forward, refresh, the
    // address, the star, and saved pages stay in the page column, above the
    // browser. Input and output are on the menu row.
    // The folder path is the next line. The save format sits beside it. The
    // page and the wave start under those two lines.
    constexpr int icon = 32;
    juce::Rectangle<int> listColumn;
    juce::Rectangle<int> splitColumn;
    juce::Rectangle<int> pageColumn;

    // Hide browser centers the work column. focusWidth is the width after a
    // side drag. 0 keeps the tool-row width. That drag does not write over
    // the side-by-side clipListWidth. Three pixels stay under the browser and
    // under the work column. The info line is a strip inside that column.

    if (middleOnly)
    {
        const int autoW = juce::jmax (toolColumnMin, clipListWidth > 0 ? clipListWidth : workColumnLeast);
        const int chosen = focusWidth > 0 ? focusWidth : autoW;
        const int span = area.getWidth();
        const int focusW = juce::jlimit (juce::jmin (minList, span), span, chosen);
        const int side = juce::jmax (0, (span - focusW) / 2);
        area.removeFromLeft (side);
        listColumn = area.removeFromLeft (juce::jmin (focusW, area.getWidth()));
        focusShown = listColumn.getWidth();
        focusColumn = listColumn;

        if (pageZoneShown)
        {
            pageColumn = getLocalArea (&browserSlot, browserSlot.getLocalBounds());

            if (auto* view = browserSlot.findParentComponentOfClass<juce::Viewport>())
                pageColumn = pageColumn.getIntersection (getLocalArea (view, view->getLocalBounds()));
        }
    }
    else
    {
        listColumn = area.removeFromRight (listWidth);
        listWidthShown = listWidth;
        splitColumn = area.removeFromRight (splitterWidth);
        pageColumn = area;
        focusShown = 0;
        focusColumn = {};

        // The page is the computer's own web view, which would draw over the menu row: it stays
        // where it is while the canvas scrolls, as tall as the window shows.
        if (modularMode)
        {
            pageColumn = pageColumn.translated (0, modularScrollY);
            pageColumn.setBottom (juce::jmin (pageColumn.getBottom(), canvasTop + modularScrollY + modularVisibleH - 3));
        }
    }

    // In Modular mode the browser in the middle has a title bar too: drag it to another zone.
    // In a zone its bar is laid out there, with the devices.
    auto* browserHandle = moduleHandle[sectionBrowser].get();

    if (modularMode && ! hidePage && ! pageInZone)
    {
        if (browserHandle->getParentComponent() != this)
            addChildComponent (browserHandle);

        // Level with the work column's first title bar and the side zones' (all 4 down).
        pageColumn.removeFromTop (juce::jmin (barPad, pageColumn.getHeight()));
        browserHandle->setVisible (true);
        browserHandle->setBounds (pageColumn.removeFromTop (juce::jmin (moduleHandleH, pageColumn.getHeight())));
        browserHandle->repaint();
    }
    else if (browserHandle->getParentComponent() == this)
    {
        browserHandle->setVisible (false);
        browserHandle->setBounds ({});
    }

    infoRowLive = infoRowWanted();

    // The output meter is the Master fader in Mixer.
    levelMeter.setVisible (false);
    levelMeter.setBounds ({});

    auto left = pageColumn;
    left.removeFromTop (barPad);
    // The browser's own bar sits right on the page; where clips are saved is in Export.
    auto head = left.removeFromTop (control);
    auto row = head.removeFromTop (control);
    juce::ignoreUnused (headerGap);
    // The star and saved pages open the row on the left. Refresh, Back, and
    // Forward close it on the right, next to the clip column where the work is.
    const int favW = control + 4 + control;
    auto fav = row.removeFromLeft (juce::jmin (favW, juce::jmax (0, row.getWidth())));
    starButton.setBounds (fav.removeFromLeft (juce::jmin (control, juce::jmax (0, fav.getWidth()))));
    if (fav.getWidth() > 0)
        fav.removeFromLeft (juce::jmin (4, fav.getWidth()));
    menuButton.setBounds (fav.removeFromLeft (juce::jmin (control, juce::jmax (0, fav.getWidth()))));
    if (row.getWidth() > 0)
        row.removeFromLeft (juce::jmin (8, row.getWidth()));
    const int navW = control * 3 + 4 * 2;
    auto nav = row.removeFromRight (juce::jmin (navW, juce::jmax (0, row.getWidth())));
    refreshButton.setBounds (nav.removeFromLeft (juce::jmin (control, juce::jmax (0, nav.getWidth()))));
    if (nav.getWidth() > 0)
        nav.removeFromLeft (juce::jmin (4, nav.getWidth()));
    backButton.setBounds (nav.removeFromLeft (juce::jmin (control, juce::jmax (0, nav.getWidth()))));
    if (nav.getWidth() > 0)
        nav.removeFromLeft (juce::jmin (4, nav.getWidth()));
    forwardButton.setBounds (nav.removeFromLeft (juce::jmin (control, juce::jmax (0, nav.getWidth()))));
    if (row.getWidth() > 0)
        row.removeFromRight (juce::jmin (8, row.getWidth()));
    address.setBounds (row);
    if (! address.hasKeyboardFocus (true))
        address.showFromStart();
    // Page volume is the Browser fader in Mixer.

    pageVolumeButton.setVisible (false);
    pageVolumeButton.setBounds ({});
    pageVolumeDial.setVisible (false);
    pageVolumeDial.setBounds ({});
    pageVolumePercent.setVisible (false);
    pageVolumePercent.setBounds ({});

    placePageVolume();
    menuBar.toFront (false);
    appName.toFront (false);
    address.toFront (false);
    backButton.toFront (false);
    forwardButton.toFront (false);
    refreshButton.toFront (false);
    starButton.toFront (false);
    menuButton.toFront (false);
    statusMark.toFront (false);
    status.toFront (false);
    workBar.toFront (false);
    workLabel.toFront (false);
    workStop.toFront (false);
    analysisNoteLabel.toFront (false);
    const int leftUsed = pageColumn.getHeight() - left.getHeight();

    auto right = listColumn;
    right.removeFromTop (barPad);

    // Inputs and outputs, then Export: devices at the top of the work column, each under its
    // title bar in Modular mode, or in the zone it was dragged to.
    const auto placeHeaderDevice = [&] (int section, Dock& dock, int rowsHeight, std::initializer_list<juce::Component*> parts,
                                        const std::function<void (juce::Rectangle<int>)>& placeRows)
    {
        const bool off = ! sectionIsOpen (section);
        const bool inDock = inZone (section);
        auto* handle = moduleHandle[section].get();
        auto& parent = inDock ? (juce::Component&) dock : (juce::Component&) *this;

        for (auto* part : parts)
            if (part != nullptr && part->getParentComponent() != &parent)
                parent.addChildComponent (part);

        if (inDock)
        {
            placeRows (dock.getLocalBounds().reduced (8, 4));
            return;
        }

        if (handle->getParentComponent() != this)
            addChildComponent (handle);

        handle->setVisible (modularMode && ! off);

        if (modularMode && ! off)
        {
            handle->setBounds (right.removeFromTop (moduleHandleH));
            right.removeFromTop (4);
            handle->repaint();
        }

        const bool folded = modularMode && sectionFolded[section];
        placeRows (off || folded ? juce::Rectangle<int>() : right.removeFromTop (rowsHeight));

        if (! off && ! folded)
            right.removeFromTop (6);
    };

    placeHeaderDevice (sectionIo, ioDock, ioRowsHeight, { &sourceBox, &playbackBox },
                       [this] (juce::Rectangle<int> rows) { placeIoRows (rows); });
    placeHeaderDevice (sectionExport, exportDock, exportRowsHeight,
                       { &takeModeBox, &takeKindBox, &videoFormatBox, &downloadButton, &formatBox, &depthBox, &rateBox,
                         &savePath, &folderButton, &openFolderButton },
                       [this] (juce::Rectangle<int> rows) { placeExportRows (rows); });
    placeAnalyzeSlot (menuSpare);

    matchPageButton.setVisible (false);
    matchPageButton.setBounds ({});
    const int rightUsed = listColumn.getHeight() - right.getHeight();
    // The page starts under the folder path. The wave starts under the save
    // format, on that same line.
    const int pageHeader = leftUsed + barPad;
    // In Modular mode with nothing at the column's top (Inputs/Outputs and Export moved away), its
    // first title bar sits at the same 4 px as the zones' and the browser's, not 4 more.
    const int listHeader = rightUsed + (modularMode && rightUsed <= barPad ? 0 : barPad);
    leftChrome = pageColumn.withHeight (juce::jmin (pageHeader, pageColumn.getHeight()));
    const auto browserArea = pageColumn.withTrimmedTop (juce::jmin (pageHeader, pageColumn.getHeight()));
    auto listArea = listColumn.withTrimmedTop (juce::jmin (listHeader, listColumn.getHeight()));
    // Hover text and status sit under the clip list, below the left-right bar,
    // across the work column. One line; a long hint ends in an ellipsis. While
    // Tooltips is on the strip stays reserved, so a hover does not jump the list.
    // Tooltips off gives that row back to the list.
    {
        const int lineH = juce::jmax (14, (int) std::ceil (status.getFont().getHeight()));
        const int infoH = lineH + 6;

        if (tooltipsOn && listArea.getHeight() > infoH + 48)
            statusLine = listArea.removeFromBottom (infoH);
        else
            statusLine = {};

        placeStatusLine();
    }
    const auto splitArea = splitColumn.withTrimmedTop (juce::jmin (pageHeader, splitColumn.getHeight()));
    const bool browserShrinks = browser != nullptr && browserArea.getWidth() < browser->getWidth();
    // Growing the web view clears the new strip white, and that native window is
    // painted above this one. Hold the old width and let this black surface show
    // through until the drag settles.
    const bool holdBrowserGrowth = browser != nullptr
                                && browser->getWidth() > 0
                                && browserArea.getWidth() > browser->getWidth()
                                && (splitterHeld || ! applyBrowserGrowth);

    constexpr int cropBar = 5;
    // The grip line is centred in the bar. Drop the wave and the divider to
    // that line, or the wave box stands above the browser resizer.
    // In Modular mode title bars head both columns, so nothing is dropped and they line up.
    const int cropLine = homeOpen || modularMode ? 0 : cropBar / 2 - 1;

    auto placeList = [&]
    {
        auto list = listArea;
        list.removeFromTop (cropLine);

        // The whole column scrolls as one: the wave, the playback row, the tools, and the devices
        // with the clips. A taller wave or editor pushes the rest down instead of squeezing it.
        // Its parts sit in the scrolled body, laid out from its top.
        const bool scrollAll = true;
        const auto fullList = list;
        // The up-down bar sits at the window's right edge; the column gives up room only where the bar would cover it.
        const int fullLane = juce::jmax (0, fullList.getRight() + 2 - (workBarRight() - workBarW));

        // As tall as it needs: a tall wave pushes what is under it down, past the window if need be.
        // Never narrower than workMinWidth: a narrower window scrolls left and right instead.
        if (scrollAll)
            list = { 0, 0, juce::jmax (workMinWidth, fullList.getWidth() - fullLane), 1 << 20 };

        juce::Component& headerParent = scrollAll ? (juce::Component&) listBody : (juce::Component&) *this;

        for (juce::Component* part : std::initializer_list<juce::Component*> {
                 &tempoButton, &editButton, &tuneButton, &spectrumButton, &eqButton, &fxButton,
                 &dynamicsButton, &masterButton, &driveButton, &arpButton, &beatButton, &arrangeButton, &drumButton, &seqButton,
                 &keysButton, &rollButton, &mixerButton, &filterButton, &glitchButton, &samplerButton, &vocoderButton })
            if (part != nullptr && part->getParentComponent() != &headerParent)
                headerParent.addChildComponent (part);

        const auto placePlayback = [&]
        {
            // The playback controls: rewind, play, pause, stop, record, loop, the clip volume, and
            // the length, start, and end fields. Hidden, their row goes to the devices and clips.
            {
                juce::Component& transportParent = inZone (sectionTransport) ? (juce::Component&) transportDock : headerParent;

                for (juce::Component* part : std::initializer_list<juce::Component*> {
                         &skipBackButton, &playButton, &pauseButton, &stopButton, &recordButton, &loopTransportButton,
                         &clipVolumeDial, &lengthBox, &startBox, &endBox, &clipPanBar, &clipWidthBar, &outDial, &inDial, &lengthLabel })
                    if (part->getParentComponent() != &transportParent)
                        transportParent.addChildComponent (part);
            }

            // Hidden from the menu.
            const bool transportOff = ! sectionIsOpen (sectionTransport);

            for (auto* part : { (juce::Component*) &skipBackButton, (juce::Component*) &playButton, (juce::Component*) &pauseButton,
                                (juce::Component*) &stopButton, (juce::Component*) &recordButton, (juce::Component*) &loopTransportButton })
                part->setVisible (! transportOff);

            if (transportOff)
            {
                for (auto* part : { (juce::Component*) &clipVolumeDial, (juce::Component*) &lengthBox,
                                    (juce::Component*) &startBox, (juce::Component*) &endBox,
                                    (juce::Component*) &clipPanBar, (juce::Component*) &clipWidthBar })
                    part->setVisible (false);

                // Its Modular title bar goes too, so no empty Playback is left hanging.
                moduleHandle[sectionTransport]->setVisible (false);
            }
            else
            {
            // At the top of the column under its title bar in Modular mode, or in a zone it was dragged to.
            if (inZone (sectionTransport))
            {
                placeTransportRow (transportDock.getLocalBounds().reduced (0, 4));
            }
            else
            {
                auto* transportHandle = moduleHandle[sectionTransport].get();

                if (transportHandle->getParentComponent() != &headerParent)
                    headerParent.addChildComponent (transportHandle);

                transportHandle->setVisible (modularMode);

                if (modularMode)
                {
                    transportHandle->setBounds (list.removeFromTop (moduleHandleH));
                    transportHandle->repaint();
                }

                if (modularMode && sectionFolded[sectionTransport])
                {
                    placeTransportRow ({});
                }
                else
                {
                    placeTransportRow (list.removeFromTop (46));
                    list.removeFromTop (4);
                }
            }
            }
        };

        // The wave: at the top of the column, or in a Modular zone, where the dock holds it. In the column it has a title bar in
        // Modular mode, and its bottom edge drags it taller or shorter. It keeps that height.
        {
            auto* waveHandle = moduleHandle[sectionWave].get();
            auto* waveGrip = sectionGrip[sectionWave].get();
            const auto home = [this] (juce::Component* part, juce::Component& parent)
            {
                if (part != nullptr && part->getParentComponent() != &parent)
                    parent.addChildComponent (part);
            };

            if (inZone (sectionWave))
            {
                home (&waveform, waveDock);
                placeWaveParts (waveDock.getLocalBounds());
            }
            else
            {
                home (&waveform, headerParent);
                home (waveHandle, headerParent);
                home (waveGrip, headerParent);

                if (! sectionIsOpen (sectionWave))
                {
                    placeWaveParts ({});
                    waveHandle->setVisible (false);
                    waveGrip->setVisible (false);
                }
                else if (modularMode && sectionFolded[sectionWave])
                {
                    // Folded: only its title bar.
                    waveHandle->setVisible (true);
                    waveHandle->setBounds (list.removeFromTop (moduleHandleH));
                    waveHandle->repaint();
                    placeWaveParts ({});
                    waveform.setVisible (false);

                    waveGrip->setVisible (false);
                    list.removeFromTop (4);
                }
                else
                {
                    waveHandle->setVisible (modularMode);

                    if (modularMode)
                    {
                        waveHandle->setBounds (list.removeFromTop (moduleHandleH));
                        waveHandle->repaint();
                    }

                    sectionLive[sectionWave] = sectionH (sectionWave, sectionFallback (sectionWave));
                    placeWaveParts (list.removeFromTop (waveSectionHeight()));
                    waveGrip->setVisible (true);
                    waveGrip->setBounds (list.removeFromTop (5));
                    waveGrip->toFront (false);
                }
            }
        }

        placePlayback();

        list.removeFromTop (4);

        const bool deviceRowHidden = devicesHidden;

        if (deviceRowHidden)
        {
            for (auto* button : { &tempoButton, &editButton, &tuneButton, &spectrumButton, &eqButton, &fxButton,
                                  &dynamicsButton, &masterButton, &driveButton, &arpButton, &beatButton, &arrangeButton, &drumButton,
                                  &seqButton, &keysButton, &rollButton, &mixerButton, &filterButton, &glitchButton,
                                  &samplerButton, &vocoderButton })
                button->setVisible (false);
        }
        else
        {
        // One line while every button fits. The second line appears only
        // after the work area is too narrow for that.
        const int singleNeed = toolPad + tempoW + toolGap + tuneW + toolGap + spectrumW + toolGap
                             + seqW + toolGap + rollW + toolGap + drumW + toolGap + keysW + toolGap
                             + samplerW + toolGap + beatW + toolGap + masterW + toolGap + eqW + toolGap + dynamicsW + toolGap
                             + fxW + toolGap + editW + toolGap + driveW + toolGap + glitchW + toolGap
                             + vocoderW + toolGap + arpW + toolGap + mixerW + toolGap + filterW + toolPad;
        const bool singleRow = list.getWidth() >= singleNeed;
        auto tools = list.removeFromTop (32);
        juce::Rectangle<int> tools2;

        if (! singleRow)
        {
            list.removeFromTop (toolGap - 6);
            tools2 = list.removeFromTop (32);
        }

        const int toolHeight = 26;
        const int toolY = tools.getY() + (tools.getHeight() - toolHeight) / 2;
        const int toolY2 = singleRow ? toolY : tools2.getY() + (tools2.getHeight() - toolHeight) / 2;
        auto toolX = tools.getX() + 8;
        tempoButton.setVisible (true);
        editButton.setVisible (true);
        tuneButton.setVisible (true);
        spectrumButton.setVisible (true);
        eqButton.setVisible (true);
        fxButton.setVisible (true);
        dynamicsButton.setVisible (true);
        masterButton.setVisible (true);
        driveButton.setVisible (true);
        arpButton.setVisible (true);
        beatButton.setVisible (true);
        arrangeButton.setVisible (false);
        drumButton.setVisible (true);
        seqButton.setVisible (true);
        keysButton.setVisible (false);
        rollButton.setVisible (true);
        mixerButton.setVisible (true);
        filterButton.setVisible (true);
        glitchButton.setVisible (true);
        samplerButton.setVisible (true);
        vocoderButton.setVisible (true);
        // One wide line is Mixer, Tempo, Tuner, Spectrum, then Seq through Looper,
        // then EQ through MIDI, then Filter. A narrower area keeps Mixer through
        // Looper on the top line and the effects on the second.
        // Mixer opens the top row, left of Tempo.
        mixerButton.setBounds (toolX, toolY, mixerW, toolHeight);
        toolX += mixerW + toolGap;
        tempoButton.setBounds (toolX, toolY, tempoW, toolHeight);
        toolX += tempoW + toolGap;
        tuneButton.setBounds (toolX, toolY, tuneW, toolHeight);
        toolX += tuneW + toolGap;
        {
            const int gap = toolGap;
            const int editWidth = editW;
            const int eqWidth = eqW;
            const int fxWidth = fxW;
            const int dynamicsWidth = dynamicsW;
            const int masterWidth = masterW;
            const int driveWidth = driveW;
            const int arpWidth = arpW;
            const int beatWidth = beatW;
            const int mixerWidth = mixerW;
            const int filterWidth = filterW;
            const int glitchWidth = glitchW;
            const int samplerWidth = samplerW;
            const int vocoderWidth = vocoderW;
            const int drumWidth = drumW;
            const int seqWidth = seqW;
            const int keysWidth = keysW;
            const int rollWidth = rollW;
            const int spectrumWidth = spectrumW;
            const int right = tools.getRight() - 8;
            const int room = right - toolX;
            const int room2 = tools2.getWidth() - 16;
            bool editFits = true;
            bool eqFits = true;
            bool fxFits = true;
            bool dynamicsFits = true;
            bool driveFits = true;
            bool arpFits = true;
            bool beatFits = true;
            bool mixerFits = true;
            bool filterFits = true;
            bool glitchFits = true;
            bool samplerFits = true;
            bool vocoderFits = true;
            bool drumFits = true;
            bool seqFits = true;
            bool keysFits = true;
            bool rollFits = true;
            bool spectrumFits = true;

            const auto rowWidth = [] (std::initializer_list<std::pair<bool, int>> items, int gap)
            {
                int width = 0;
                int count = 0;

                for (const auto& item : items)
                {
                    if (! item.first)
                        continue;

                    width += item.second;
                    ++count;
                }

                if (count > 1)
                    width += (count - 1) * gap;

                return width;
            };

            if (! singleRow)
            {
                while (rowWidth ({ { spectrumFits, spectrumWidth }, { seqFits, seqWidth },
                                   { rollFits, rollWidth }, { drumFits, drumWidth },
                                   { keysFits, keysWidth }, { samplerFits, samplerWidth },
                                   { beatFits, beatWidth } }, gap) > room)
                {
                    if (beatFits)
                        beatFits = false;
                    else if (samplerFits)
                        samplerFits = false;
                    else if (keysFits)
                        keysFits = false;
                    else if (drumFits)
                        drumFits = false;
                    else if (rollFits)
                        rollFits = false;
                    else if (seqFits)
                        seqFits = false;
                    else if (spectrumFits)
                        spectrumFits = false;
                    else
                        break;
                }

                // Master stays: it is under the Mixer, at the start of the row.
                while (rowWidth ({ { true, masterWidth }, { eqFits, eqWidth }, { dynamicsFits, dynamicsWidth },
                                   { fxFits, fxWidth }, { editFits, editWidth },
                                   { driveFits, driveWidth }, { glitchFits, glitchWidth },
                                   { vocoderFits, vocoderWidth }, { arpFits, arpWidth },
                                   { filterFits, filterWidth } }, gap) > room2)
                {
                    if (filterFits)
                        filterFits = false;
                    else if (arpFits)
                        arpFits = false;
                    else if (vocoderFits)
                        vocoderFits = false;
                    else if (glitchFits)
                        glitchFits = false;
                    else if (driveFits)
                        driveFits = false;
                    else if (editFits)
                        editFits = false;
                    else if (fxFits)
                        fxFits = false;
                    else if (dynamicsFits)
                        dynamicsFits = false;
                    else
                    {
                        eqFits = false;
                        break;
                    }
                }
            }

            const auto placeTool = [&] (juce::TextButton& button, bool fits, int width, int y, int& slot)
            {
                button.setBounds (slot, y, fits ? width : 0, toolHeight);
                button.setVisible (fits);

                if (fits)
                    slot += width + gap;
            };
            int slot = toolX;
            placeTool (spectrumButton, spectrumFits, spectrumWidth, toolY, slot);
            placeTool (seqButton, seqFits, seqWidth, toolY, slot);
            placeTool (rollButton, rollFits, rollWidth, toolY, slot);
            placeTool (drumButton, drumFits, drumWidth, toolY, slot);
            // The Synth button is set aside with its device.
            keysButton.setVisible (false);
            keysButton.setBounds ({});
            juce::ignoreUnused (keysFits, keysWidth);
            placeTool (samplerButton, samplerFits, samplerWidth, toolY, slot);
            placeTool (beatButton, beatFits, beatWidth, toolY, slot);
            arrangeButton.setVisible (false);
            arrangeButton.setBounds ({});

            if (! singleRow)
                slot = tools2.getX() + 8;

            const int restY = singleRow ? toolY : toolY2;
            juce::ignoreUnused (mixerFits, mixerWidth);
            placeTool (masterButton, true, masterWidth, restY, slot);
            placeTool (eqButton, eqFits, eqWidth, restY, slot);
            placeTool (dynamicsButton, dynamicsFits, dynamicsWidth, restY, slot);
            placeTool (fxButton, fxFits, fxWidth, restY, slot);
            placeTool (editButton, editFits, editWidth, restY, slot);
            placeTool (driveButton, driveFits, driveWidth, restY, slot);
            placeTool (glitchButton, glitchFits, glitchWidth, restY, slot);
            placeTool (vocoderButton, vocoderFits, vocoderWidth, restY, slot);
            placeTool (arpButton, arpFits, arpWidth, restY, slot);
            placeTool (filterButton, filterFits, filterWidth, restY, slot);
        }
        }

        const int savedScroll = listViewport.getViewPositionY();
        int savedClipX = 0;

        if (auto* clipScroll = table.getViewport())
            savedClipX = clipScroll->getViewPositionX();

        // The left-right bar under the clips is the slim kind, as inside a device.
        const int barW = juce::jmax (1, listViewport.getScrollBarThickness());
        const int columnW = juce::jmax (0, list.getWidth());
        // In Modular mode what is above the devices scrolls too: it starts the body.
        const int headerUsed = scrollAll ? list.getY() : 0;
        const auto outer = scrollAll ? fullList : list;
        const int columnH = juce::jmax (0, outer.getHeight());
        const int rowH = juce::jmax (1, table.getRowHeight());
        const int headerH = table.getHeaderHeight();
        const int naturalTable = clipsHidden ? 0 : headerH + juce::jmax (0, getNumRows()) * rowH;
        // The least the list is given in the column: its header and a few rows, or all of it if shorter.
        const int shortTable = juce::jmin (naturalTable, juce::jmax (sectionMin (sectionClips), headerH + 4 * rowH));
        // The clip list in the column; in a Modular zone it scrolls on its own there.
        const bool clipsHere = ! clipsHidden && ! inZone (sectionClips);

        const auto stackHeight = [&]
        {
            int height = 0;
            const auto add = [&] (int section, bool open, int fallback)
            {
                if (! open || inZone (section))
                    return;

                if (modularMode)
                {
                    height += moduleHandleH;

                    if (sectionFolded[section])
                        return;
                }

                int panelHeight = sectionH (section, fallback);

                if (section == sectionArp)
                    panelHeight = midiSectionHeight();
                else if (section == sectionTuner && tunerPanel.showsAuto())
                    panelHeight = juce::jmax (panelHeight, 168);
                else if (section == sectionFx && fxPanel.wantsTall())
                    panelHeight = juce::jmax (panelHeight, 250);

                height += panelHeight + 5;
            };
            add (sectionEdit, editOpen && drumRack.editPanel() != nullptr, 248);
            add (sectionSampler, samplerOpen, 430);
            add (sectionTempo, tempoOpen, 44);
            add (sectionTuner, tunerOpen, 120);
            add (sectionSpectrum, spectrumOpen, 170);
            add (sectionEq, eqOpen, 440);
            add (sectionFx, fxOpen, 164);
            add (sectionGlitch, glitchOpen, 190);
            add (sectionVocoder, vocoderOpen, 140);
            add (sectionDynamics, dynamicsOpen, 176);
            add (sectionMaster, masterOpen, 300);
            add (sectionDrive, driveOpen, 172);
            add (sectionArp, arpOpen, 148);
            add (sectionFilter, filterOpen, 250);
            add (sectionBeat, beatOpen, 140);
            add (sectionArrange, false, 340);
            add (sectionMixer, mixerOpen, mixerStripHeight());
            add (sectionDrums, drumOpen && drumRack.rackPanel() != nullptr, 460);
            add (sectionSeq, seqOpen && drumRack.sequencePanel() != nullptr, 300);
            add (sectionSynth, false, 540);
            add (sectionRoll, rollOpen && keyboard.rollPanel() != nullptr, 300);

            if (! clipsHere)
                return height;

            if (modularMode && sectionFolded[sectionClips])
                return height + moduleHandleH;

            return height + (modularMode ? moduleHandleH : 0) + shortTable + juce::jmax (0, table.getOutlineThickness()) * 2;
        };

        // The up-down bar is at the window's right edge, outside the work area (left of a
        // Modular right column, if one is open). The column gives up room only where the bar
        // would cover it. The left-right bar sits under the clips, not inside the rows.
        // Space between each bar and the clip list's border.
        constexpr int barGap = 2;
        const int lane = juce::jmax (0, outer.getRight() + barGap - (workBarRight() - workBarW));
        const int stack = headerUsed + stackHeight();
        // How tall the middle asks the canvas to be: down to the end of its stack, and the Bottom zone.
        middleNeededH = outer.getY() - canvasTop + stack
                      + (zoneRect[zoneBottom].isEmpty() ? 0 : zoneRect[zoneBottom].getHeight() + 5) + 6;

        // Description is the last column and runs to the right edge, so no empty
        // header cell sits after it and looks like another column.
        {
            auto& header = table.getHeader();
            const int descriptionAt = header.getIndexOfColumnId (10, true);

            if (descriptionAt >= 0 && descriptionAt == header.getNumColumns (true) - 1)
            {
                const int outline = juce::jmax (0, table.getOutlineThickness()) * 2;
                // Room for the list's own up-down bar, so Description never pushes a left-right one.
                const int ownBar = table.getViewport() != nullptr ? table.getViewport()->getScrollBarThickness() : 0;
                const int roomW = columnW - (stack > columnH ? lane : 0) - outline - ownBar;
                const int others = header.getTotalWidth() - header.getColumnWidth (10);
                const int wanted = juce::jmax (200, roomW - others);

                if (wanted != header.getColumnWidth (10))
                    header.setColumnWidth (10, wanted);
            }
        }

        const int columns = table.getHeader().getTotalWidth();
        bool needV = false;
        bool needH = false;
        int contentW = columnW;
        int viewH = columnH;

        for (int pass = 0; pass < 3; ++pass)
        {
            // The list's own left-right bar is inside its window.
            needH = false;
            viewH = juce::jmax (0, columnH - (needH ? barW + barGap : 0));
            needV = stack > viewH;
            contentW = columnW;

            // Scrolled as one, the column already left room for the bar.
            if (needV && ! scrollAll)
                contentW = juce::jmax (0, columnW - lane);
        }

        auto host = outer;
        juce::Rectangle<int> vStrip;
        juce::Rectangle<int> hStrip;

        if (needV)
        {
            host.removeFromRight (juce::jmin (lane, host.getWidth()));
            vStrip = { workBarRight() - workBarW, outer.getY(), workBarW, outer.getHeight() };
        }

        // Wider than the window: the chunky bar along the bottom of the whole work area.
        const bool needWorkX = columnW > host.getWidth();
        juce::Rectangle<int> workXStrip;

        if (needWorkX)
            workXStrip = host.removeFromBottom (juce::jmin (workBarW, host.getHeight()));

        if (needH)
        {
            hStrip = host.removeFromBottom (juce::jmin (barW + barGap, host.getHeight()));
            hStrip = hStrip.withTrimmedTop (juce::jmin (barGap, hStrip.getHeight()));
        }

        const int savedWorkX = listViewport.getViewPositionX();
        listViewport.setScrollBarsShown (false, false, true, needWorkX);
        listViewport.setBounds (host);
        workXBar.setVisible (needWorkX);
        workXBar.setBounds (workXStrip);
        int y = headerUsed;

        const auto placePanel = [&] (int section, juce::Component* panel, bool open, int fallback, int inset)
        {
            // A device in another zone is laid out there.
            if (inZone (section))
                return;

            auto* grip = sectionGrip[section].get();
            auto* handle = moduleHandle[section].get();

            // Back from a zone: home to the column again.
            for (auto* part : { panel, (juce::Component*) grip, (juce::Component*) handle })
                if (part != nullptr && part->getParentComponent() != &listBody)
                    listBody.addChildComponent (part);

            if (panel == nullptr || ! open || ! modularMode)
            {
                handle->setVisible (false);
                handle->setBounds ({});
            }

            if (panel == nullptr || ! open)
            {
                if (panel != nullptr)
                {
                    panel->setVisible (false);
                    panel->setBounds ({});
                }

                if (grip != nullptr)
                {
                    grip->setVisible (false);
                    grip->setBounds ({});
                }

                return;
            }

            if (modularMode)
            {
                // Every title bar spans the column, so they line up whatever the device's own inset.
                handle->setVisible (true);
                handle->setBounds (0, y, contentW, moduleHandleH);
                handle->repaint();
                y += moduleHandleH;

                // Folded: only the title bar shows.
                if (sectionFolded[section])
                {
                    panel->setVisible (false);
                    panel->setBounds ({});

                    if (grip != nullptr)
                    {
                        grip->setVisible (false);
                        grip->setBounds ({});
                    }

                    return;
                }
            }

            const int baseH = sectionH (section, fallback);
            int panelH = baseH;

            if (section == sectionArp)
                panelH = midiSectionHeight();
            else if (section == sectionTuner && tunerPanel.showsAuto())
                panelH = juce::jmax (baseH, 168);
            else if (section == sectionFx && fxPanel.wantsTall())
                panelH = juce::jmax (baseH, 250);

            sectionLive[section] = baseH;
            panel->setVisible (true);
            panel->setBounds (inset, y, juce::jmax (0, contentW - inset * 2), panelH);
            y += panelH;

            if (grip != nullptr)
            {
                grip->setVisible (true);
                grip->setBounds (0, y, contentW, 5);
                grip->toFront (false);
                y += 5;
            }
        };

        struct Placed
        {
            int section;
            juce::Component* panel;
            bool open;
            int fallback;
            int inset;
        };

        Placed placed[] = {
            { sectionEdit, drumRack.editPanel(), editOpen, 248, 0 },
            { sectionSampler, &sampler, samplerOpen, 430, 8 },
            { sectionTempo, &tempoPanel, tempoOpen, 44, 8 },
            { sectionTuner, &tunerPanel, tunerOpen, 120, 8 },
            { sectionSpectrum, &spectrumPanel, spectrumOpen, 170, 8 },
            { sectionEq, &eqPanel, eqOpen, 440, 8 },
            { sectionFx, &fxPanel, fxOpen, 164, 8 },
            { sectionGlitch, &glitchPanel, glitchOpen, 190, 8 },
            { sectionVocoder, &vocoderPanel, vocoderOpen, 160, 8 },
            { sectionDynamics, &dynamicsPanel, dynamicsOpen, 176, 8 },
            { sectionMaster, &masterPanel, masterOpen, 300, 8 },
            { sectionDrive, &drivePanel, driveOpen, 172, 8 },
            { sectionArp, &midiTools, arpOpen, 148, 8 },
            { sectionFilter, &filterPanel, filterOpen, 250, 8 },
            { sectionBeat, &beatPanel, beatOpen, 140, 0 },
            { sectionArrange, arrangeView.get(), false, 340, 0 },
            { sectionMixer, mixerPanel.get(), mixerOpen, mixerStripHeight(), 8 },
            { sectionDrums, drumRack.rackPanel(), drumOpen, 460, 0 },
            { sectionSeq, drumRack.sequencePanel(), seqOpen, 300, 0 },
            { sectionSynth, keyboard.panel(), false, 540, 0 },
            { sectionRoll, keyboard.rollPanel(), rollOpen, 300, 0 },
        };

        // The most recently opened device first; the rest keep this order.
        stampOpenedSections();
        std::stable_sort (std::begin (placed), std::end (placed), [this] (const Placed& a, const Placed& b)
        {
            return sectionOpened[a.section] > sectionOpened[b.section];
        });

        for (const auto& item : placed)
            placePanel (item.section, item.panel, item.open, item.fallback, item.inset);

        if (! inZone (sectionClips))
        {
            auto* clipsHandle = moduleHandle[sectionClips].get();
            auto* clipsGrip = sectionGrip[sectionClips].get();

            for (auto* part : { (juce::Component*) &table, (juce::Component*) clipsHandle, (juce::Component*) clipsGrip })
                if (part->getParentComponent() != &listBody)
                    listBody.addChildComponent (part);

            // The list runs to the bottom of the column, so it has no bottom edge to drag.
            clipsGrip->setVisible (false);
            clipsHandle->setVisible (modularMode && clipsHere);

            if (modularMode && clipsHere)
            {
                clipsHandle->setBounds (0, y, contentW, moduleHandleH);
                clipsHandle->repaint();
                y += moduleHandleH;
            }
        }

        const int leftover = juce::jmax (0, viewH - y);

        // The outline insets the rows. Without this extra height the row
        // content is a couple of pixels taller than the view, and reaching
        // the bottom opens empty horizontal travel.
        const int outline = juce::jmax (0, table.getOutlineThickness());
        const int fitted = shortTable + outline * 2;
        const bool clipsFolded = modularMode && sectionFolded[sectionClips];
        const int tableH = clipsHere && ! clipsFolded ? juce::jmax (fitted, leftover) : 0;

        if (! inZone (sectionClips))
        {
            table.setVisible (clipsHere && ! clipsFolded);
            table.setBounds (0, y, contentW, tableH);
        }

        int visibleW = juce::jmax (1, contentW);
        int maxClipX = 0;

        // In the column as in a zone, the list has its own scroll bars, inside its window.
        if (auto* clipScroll = table.getViewport())
            clipScroll->setScrollBarsShown (true, true);

        juce::ignoreUnused (columns, visibleW, savedClipX);

        y += tableH;
        listBody.setSize (contentW, juce::jmax (y, viewH));
        listViewport.setViewPosition (needWorkX ? savedWorkX : 0, savedScroll);
        syncWorkXBar();

        if (maxClipX > 0 && clipsHere)
        {
            clipXBar.setVisible (true);
            clipXBar.setBounds (hStrip);
            clipXBar.toFront (false);
            clipBarSync = true;
            clipXBar.setRangeLimits (0.0, (double) (visibleW + maxClipX), juce::dontSendNotification);
            clipXBar.setCurrentRange ((double) savedClipX, (double) visibleW, juce::dontSendNotification);
            clipXBar.setSingleStepSize ((double) juce::jmax (16, visibleW / 10));
            clipBarSync = false;
        }
        else
        {
            clipXBar.setVisible (false);
            clipXBar.setBounds ({});
        }

        if (needV)
        {
            clipYBar.setVisible (true);
            clipYBar.setBounds (vStrip);
            clipYBar.toFront (false);
            syncClipYBar();
        }
        else
        {
            clipYBar.setVisible (false);
            clipYBar.setBounds ({});
        }

        if (tempoOpen)
        {
            auto row = tempoPanel.getLocalBounds().reduced (8, 8);
            const int controlH = juce::jmax (1, row.getHeight());
            tempoBox.setBounds (row.removeFromLeft (52).withSizeKeepingCentre (52, controlH));
            row.removeFromLeft (8);
            tapButton.setBounds (row.removeFromLeft (48).withSizeKeepingCentre (48, controlH));
            row.removeFromLeft (10);
            metronomeKnob.setBounds (row.removeFromLeft (controlH));
            row.removeFromLeft (16);
            beatsBox.setBounds (row.removeFromLeft (40).withSizeKeepingCentre (40, controlH));
            meterSlash.setBounds (row.removeFromLeft (14));
            unitBox.setBounds (row.removeFromLeft (40).withSizeKeepingCentre (40, controlH));
            row.removeFromLeft (juce::jmin (20, row.getWidth()));
            // Each checkbox as wide as its words, so both show on the line in full.
            const int countW = juce::jmin (countInToggle.idealWidth(), row.getWidth());
            countInToggle.setBounds (row.removeFromLeft (countW).withSizeKeepingCentre (countW, controlH));
            row.removeFromLeft (juce::jmin (16, row.getWidth()));
            const int clickW = juce::jmin (recordClickToggle.idealWidth(), row.getWidth());
            recordClickToggle.setBounds (row.removeFromLeft (clickW).withSizeKeepingCentre (clickW, controlH));
        }

        paneSplitter.setBounds (splitArea.withTrimmedTop (cropLine));
    };
    auto placeBrowser = [&] (juce::Rectangle<int> bounds)
    {
        if (homePanel != nullptr)
            homePanel->setBounds (browserArea);

        const int findBar = findOpen ? 32 : 0;
        pageCropper.setVisible (! homeOpen);
        pageCropper.setBounds (browserArea.getX(), browserArea.getY(), browserArea.getWidth(), cropBar);
        findBox.setVisible (findOpen);
        findPrev.setVisible (findOpen);
        findNext.setVisible (findOpen);
        findClose.setVisible (findOpen);

        if (findOpen)
        {
            auto strip = browserArea.withTrimmedTop (cropBar).removeFromTop (findBar);
            findClose.setBounds (strip.removeFromRight (64));
            strip.removeFromRight (4);
            findNext.setBounds (strip.removeFromRight (64));
            strip.removeFromRight (4);
            findPrev.setBounds (strip.removeFromRight (88));
            strip.removeFromRight (6);
            findBox.setBounds (strip);
        }

        if (browser != nullptr)
            browser->setBounds (bounds.withTrimmedTop (cropBar + findBar));
    };
    auto paintNow = [&]
    {
        if (layingOut)
            return;

        layingOut = true;
        repaint();
        if (auto* peer = getPeer())
            peer->performAnyPendingRepaintsNow();
        layingOut = false;
    };

    if (browserShrinks)
    {
        applyBrowserGrowth = false;
        placeBrowser (browserArea);
        paintNow();
        placeList();
    }
    else if (holdBrowserGrowth)
    {
        placeList();
        placeBrowser (browserArea.withWidth (browser->getWidth()));
        paintNow();

        if (! splitterHeld)
        {
            const int generation = ++layoutGeneration;
            juce::Timer::callAfterDelay (80, [safe = juce::Component::SafePointer<MainComponent> (this), generation]
            {
                if (safe != nullptr && safe->layoutGeneration == generation)
                {
                    safe->applyBrowserGrowth = true;
                    safe->resized();
                }
            });
        }
    }
    else
    {
        applyBrowserGrowth = false;
        placeList();
        paintNow();
        placeBrowser (browserArea);
    }

    paneSplitter.setVisible (! middleOnly);
    const bool focusGrips = middleOnly && focusColumn.getHeight() > 40;
    focusLeft.setVisible (focusGrips);
    focusRight.setVisible (focusGrips);

    if (focusGrips)
    {
        constexpr int gripW = 5;
        const int top = focusColumn.getY();
        const int gripH = focusColumn.getHeight();
        int leftX = focusColumn.getX() - gripW;

        if (leftX < 0)
            leftX = 0;

        int rightX = focusColumn.getRight();

        if (rightX > getWidth() - gripW)
            rightX = juce::jmax (0, getWidth() - gripW);

        focusLeft.setBounds (leftX, top, gripW, gripH);
        focusRight.setBounds (rightX, top, gripW, gripH);
        focusLeft.toFront (false);
        focusRight.toFront (false);
    }
    else
    {
        focusLeft.setBounds ({});
        focusRight.setBounds ({});
    }

    if (clipYBar.isVisible())
        clipYBar.toFront (false);

    if (hidePage)
    {
        if (browser != nullptr)
            browser->setVisible (false);

        if (homePanel != nullptr)
            homePanel->setVisible (false);

        pageCropper.setVisible (false);
        findBox.setVisible (false);
        findPrev.setVisible (false);
        findNext.setVisible (false);
        findClose.setVisible (false);
    }
    else if (homeOpen)
    {
        if (homePanel != nullptr)
            homePanel->setVisible (true);

        if (browser != nullptr)
            browser->setVisible (false);
    }
    else if (browserReady && browser != nullptr)
    {
        browser->setVisible (true);
    }

    if (inZone (sectionWave))
        placeWaveParts (waveDock.getLocalBounds());

    if (modularMode)
    {
        // The menu row stays over the scrolled canvas.
        menuBackdrop.setBounds (topRow);

        if (menuBackdrop.isVisible())
        {
            menuBackdrop.toFront (false);
            menuBar.toFront (false);

            for (auto* part : std::initializer_list<juce::Component*> {
                     &devicesTick, &ioTick, &browserTick, &modularTick, &clipsTick, &exportTick, &workBar, &workLabel, &workStop, &analysisNoteLabel })
                part->toFront (false);
        }

        if (modularBar.isVisible())
            modularBar.toFront (false);

        // How tall the canvas must be: its tallest column. A change lays it out once more.
        const auto columnNeed = [this] (std::initializer_list<int> zones, int column)
        {
            if (zoneRect[column].isEmpty())
                return 0;

            int total = zoneRect[column].getY() - canvasTop;

            for (int zone : zones)
                total += zoneContentHeight (zone) + 8;

            return total + 6;
        };

        const int need = juce::jmax (columnNeed ({ zoneTopLeft, zoneLeft, zoneBottomLeft }, zoneLeft),
                                     columnNeed ({ zoneTopRight, zoneRight, zoneBottomRight }, zoneRight),
                                     middleNeededH);

        if (std::abs (need - modularNeededH) > 4 && modularRelayouts < 3)
        {
            modularNeededH = need;
            ++modularRelayouts;
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (safe != nullptr)
                    safe->resized();
            });
        }
        else
        {
            modularRelayouts = 0;
        }
    }
}

// The canvas's one bar and the wheel move the whole Modular layout up or down.
void MainComponent::scrollModular (int pixels)
{
    const int most = juce::jmax (0, juce::jmax (modularVisibleH, modularNeededH) - modularVisibleH);
    const int next = juce::jlimit (0, most, modularScrollY + pixels);

    if (next == modularScrollY)
        return;

    modularScrollY = next;
    resized();
}
