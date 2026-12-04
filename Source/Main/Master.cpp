#include "MainShared.h"

// MainComponent: Chain, LUFS, and Scope, the finished mix's last stage, after the master fader.
// Chain is blocks in order (EQ, Dynamics, Color, Width, Limiter, FX); LUFS and Scope look at
// what comes out.

namespace
{
const juce::Colour chainInk (0xffe7e9ea);
const juce::Colour chainQuiet (0xff9197a1);
const juce::Colour chainEdge (0xff22282a);
const juce::Colour chainWell (0xff0d0f10);
const juce::Colour chainBlockFill (0xff16191c);
const juce::Colour chainPicked (0xff2a2f36);

juce::String decibels (float value, int places = 1)
{
    return (value > 0.0f ? "+" : "") + juce::String (value, places) + " dB";
}

juce::String hertz (float value)
{
    return value >= 1000.0f ? juce::String (value / 1000.0f, value >= 10000.0f ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (value)) + " Hz";
}

juce::String percent (float value)
{
    return juce::String (juce::roundToInt (value * 100.0f)) + " %";
}

juce::String lufsText (float value)
{
    return value <= -70.0f ? juce::String ("-") : juce::String (value, 1);
}

// One knob of a block: which value it sets, and how.
struct KnobSpec
{
    const char* name;
    int index;
    float low, high, step, reset;
    juce::String (*format) (float);
    const char* tip;
};

juce::String formatDb (float v) { return decibels (v); }
juce::String formatHz (float v) { return hertz (v); }
juce::String formatPercent (float v) { return percent (v); }
juce::String formatRatio (float v) { return juce::String (v, 1) + ":1"; }
juce::String formatMs (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }
juce::String formatQ (float v) { return juce::String (v, 2); }
juce::String formatCrushBits (float v) { return juce::String (glitchCrushBits (v)) + " bit"; }
juce::String formatCrushRate (float v)
{
    const int hold = 1 << juce::jlimit (0, 6, juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * 6.0f));
    return hold == 1 ? juce::String ("Full") : "1/" + juce::String (hold);
}
juce::String formatCrushTone (float v) { return hertz ((float) glitchToneHz (v)); }
juce::String formatNote (float v) { return delayDivisions[delayDivisionIndex (v)].label; }
juce::String formatFreeTime (float v)
{
    const double ms = delayFreeMs (v);
    return ms >= 1000.0 ? juce::String (ms / 1000.0, 2) + " s" : juce::String (juce::roundToInt (ms)) + " ms";
}
juce::String formatPreDelay (float v) { return juce::String (juce::roundToInt (reverbPreMs (v))) + " ms"; }
juce::String formatDecay (float v) { return juce::String (reverbDecaySec (v), 1) + " s"; }
juce::String formatLowCut (float v) { return hertz ((float) reverbLowCutHz (v)); }
juce::String formatChorusHz (float v) { return juce::String (0.15 + v * 4.0, 2) + " Hz"; }
juce::String formatFlangerHz (float v) { return juce::String (0.05 + v * 4.0, 2) + " Hz"; }
juce::String formatVibratoHz (float v) { return juce::String (0.15 + v * 7.0, 2) + " Hz"; }

const char* const chainFxKinds[] = { "Reverb", "Delay", "Chorus" };
const char* const chainDynKinds[] = { "Compressor", "Multiband", "De-esser", "Gate" };
const char* const chainReverbTypes[] = { "Room", "Hall", "Plate", "Spring" };
const char* const chainDelayTypes[] = { "Stereo", "Ping-Pong", "Tape", "Grain" };
const char* const chainChorusTypes[] = { "Chorus", "Flanger", "Vibrato" };

std::vector<KnobSpec> knobsFor (const ChainBlock& block)
{
    switch (block.type)
    {
        case ChainBlock::eq:
            return { { "Low", ChainBlock::eqLowDb, -12.0f, 12.0f, 0.1f, 0.0f, formatDb, "The lows, a shelf under the frequency next to it." },
                     { "Low at", ChainBlock::eqLowHz, 30.0f, 400.0f, 1.0f, 100.0f, formatHz, "Where the low shelf turns." },
                     { "Mid", ChainBlock::eqMidDb, -12.0f, 12.0f, 0.1f, 0.0f, formatDb, "A bell around the frequency next to it." },
                     { "Mid at", ChainBlock::eqMidHz, 150.0f, 8000.0f, 1.0f, 1000.0f, formatHz, "The middle of the bell." },
                     { "Width", ChainBlock::eqMidQ, 0.3f, 4.0f, 0.01f, 0.8f, formatQ, "How narrow the bell is: higher is narrower." },
                     { "High", ChainBlock::eqHighDb, -12.0f, 12.0f, 0.1f, 0.0f, formatDb, "The highs, a shelf over the frequency next to it." },
                     { "High at", ChainBlock::eqHighHz, 2000.0f, 18000.0f, 10.0f, 8000.0f, formatHz, "Where the high shelf turns." } };

        case ChainBlock::dynamics:
            if (ChainBlock::dynKindOf (block) == ChainBlock::dynDeEsser)
                return { { "Freq", ChainBlock::deEssHz, 2000.0f, 16000.0f, 10.0f, 6000.0f, formatHz, "Where the S sounds start: they are listened for above it." },
                         { "Thresh", ChainBlock::dynThreshold, -60.0f, 0.0f, 0.1f, -30.0f, formatDb, "How loud an S has to be before it is turned down." },
                         { "Range", ChainBlock::deEssRange, 0.0f, 24.0f, 0.1f, 6.0f, formatDb, "The most an S is turned down." } };

            if (ChainBlock::dynKindOf (block) == ChainBlock::dynGate)
                return { { "Thresh", ChainBlock::dynThreshold, -80.0f, 0.0f, 0.1f, -50.0f, formatDb, "Under this the gate closes: hiss and room noise between the sounds go quiet." },
                         { "Attack", ChainBlock::gateAttack, 0.1f, 100.0f, 0.1f, 2.0f, formatMs, "How fast it opens." },
                         { "Release", ChainBlock::gateRelease, 5.0f, 2000.0f, 1.0f, 120.0f, formatMs, "How fast it closes." } };

            if (ChainBlock::dynKindOf (block) == ChainBlock::dynMultiband)
                return { { "Low", ChainBlock::dynSquashLow, 0.0f, 1.0f, 0.01f, 0.0f, formatPercent, "How hard the lows (under 180 Hz) are squeezed." },
                         { "Mid", ChainBlock::dynSquashMid, 0.0f, 1.0f, 0.01f, 0.0f, formatPercent, "How hard the mids (to 2.5 kHz) are squeezed." },
                         { "High", ChainBlock::dynSquashHigh, 0.0f, 1.0f, 0.01f, 0.0f, formatPercent, "How hard the highs are squeezed." },
                         { "Low lvl", ChainBlock::dynLevelLow, -6.0f, 6.0f, 0.1f, 0.0f, formatDb, "The lows louder or quieter." },
                         { "Mid lvl", ChainBlock::dynLevelMid, -6.0f, 6.0f, 0.1f, 0.0f, formatDb, "The mids louder or quieter." },
                         { "High lvl", ChainBlock::dynLevelHigh, -6.0f, 6.0f, 0.1f, 0.0f, formatDb, "The highs louder or quieter." } };

            return { { "Thresh", ChainBlock::dynThreshold, -48.0f, 0.0f, 0.1f, -18.0f, formatDb, "Where it starts to squeeze." },
                     { "Ratio", ChainBlock::dynRatio, 1.0f, 10.0f, 0.1f, 2.0f, formatRatio, "How hard: 2:1 glues a mix, 4:1 and up holds it down." },
                     { "Attack", ChainBlock::dynAttack, 0.5f, 80.0f, 0.5f, 20.0f, formatMs, "How fast it grabs. Slower lets the hits through." },
                     { "Release", ChainBlock::dynRelease, 20.0f, 500.0f, 1.0f, 150.0f, formatMs, "How fast it lets go." },
                     { "Makeup", ChainBlock::dynMakeup, 0.0f, 12.0f, 0.1f, 0.0f, formatDb, "Back up by this much after." } };

        case ChainBlock::color:
        {
            const int part = (int) std::lround (block.value[ChainBlock::colorPart]);

            if (part == ColorSettings::amp)
                return { { "Gain", ChainBlock::colorA, 0.0f, 1.0f, 0.01f, 0.4f, formatPercent, "How hard the preamp is pushed." },
                         { "Bass", ChainBlock::colorB, 0.0f, 1.0f, 0.01f, 0.5f, formatPercent, "The lows, around 120 Hz; 50 % is flat." },
                         { "Mid", ChainBlock::colorC, 0.0f, 1.0f, 0.01f, 0.5f, formatPercent, "The middle, around 700 Hz; 50 % is flat." },
                         { "Treble", ChainBlock::colorD, 0.0f, 1.0f, 0.01f, 0.5f, formatPercent, "The top, over 3 kHz; 50 % is flat." },
                         { "Level", ChainBlock::colorE, -18.0f, 6.0f, 0.1f, 0.0f, formatDb, "How loud it comes out." },
                         { "Dry/Wet", ChainBlock::colorG, 0.0f, 1.0f, 0.01f, 1.0f, formatPercent, "How much of the amp you hear against the mix going in." } };

            if (part == ColorSettings::tape)
                return { { "Drive", ChainBlock::colorA, 0.0f, 1.0f, 0.01f, 0.3f, formatPercent, "How hard the tape is hit." },
                         { "Warmth", ChainBlock::colorB, 0.0f, 1.0f, 0.01f, 0.5f, formatPercent, "The low bump tape heads give, around 80 Hz." },
                         { "Age", ChainBlock::colorC, 0.0f, 1.0f, 0.01f, 0.2f, formatPercent, "Older tape: a darker top and a slow waver." } };

            if (part == ColorSettings::crush)
                return { { "Bits", ChainBlock::colorA, 0.0f, 1.0f, 1.0f / 15.0f, ColorSettings().crushBits, formatCrushBits, "Fewer bits: grainier and buzzier." },
                         { "Rate", ChainBlock::colorB, 0.0f, 1.0f, 1.0f / 6.0f, ColorSettings().crushRate, formatCrushRate, "Each step held longer: a lower sample rate, with its metallic edge." },
                         { "Tone", ChainBlock::colorC, 0.0f, 1.0f, 0.01f, 0.7f, formatCrushTone, "Where the filter sits, when the filter is on." },
                         { "Dry/Wet", ChainBlock::colorD, 0.0f, 1.0f, 0.01f, 1.0f, formatPercent, "How much of the crush you hear against the mix." } };

            return { { "Amount", ChainBlock::colorA, 0.0f, 1.0f, 0.01f, 0.3f, formatPercent, "How much air is added." },
                     { "From", ChainBlock::colorB, 1000.0f, 10000.0f, 10.0f, 3500.0f, formatHz, "The frequency the highs start at." } };
        }

        case ChainBlock::width:
            return { { "Width", ChainBlock::widthAmount, 0.0f, 2.0f, 0.01f, 1.0f, formatPercent, "0 is mono, 100 % as it is, 200 % twice as wide." } };

        case ChainBlock::fx:
        {
            const KnobSpec mix { "Dry/Wet", ChainBlock::fxMix, 0.0f, 1.0f, 0.01f, 0.15f, formatPercent,
                                 "How much of the effect you hear against the mix. A little goes a long way on a whole song." };
            const bool sync = block.value[ChainBlock::fxSync] > 0.5f;
            const float noteStep = 1.0f / (float) juce::jmax (1, delayDivisionCount - 1);
            const int kind = ChainBlock::fxKindOf (block);

            if (kind == 1)
                return { mix,
                         sync ? KnobSpec { "Time", ChainBlock::fxA, 0.0f, 1.0f, noteStep, 0.55f, formatNote,
                                           "The delay time as a note at the tempo. A dot is longer, T a triplet." }
                              : KnobSpec { "Time", ChainBlock::fxMs, 0.0f, 1.0f, 0.005f, FxLayer().ms, formatFreeTime,
                                           "The delay time, 1 ms to 2 s. Note follows the tempo instead." },
                         { "Repeat", ChainBlock::fxB, 0.0f, 1.0f, 0.01f, 0.35f, formatPercent, "How much of the delay repeats." } };

            if (kind == 2)
            {
                const int type = (int) std::lround (block.value[ChainBlock::fxType]);
                return { mix,
                         sync ? KnobSpec { "Rate", ChainBlock::fxA, 0.0f, 1.0f, noteStep, 0.55f, formatNote,
                                           "How long one sweep takes, as a note at the tempo." }
                              : KnobSpec { "Rate", ChainBlock::fxA, 0.0f, 1.0f, 0.01f, 0.55f,
                                           type == 1 ? formatFlangerHz : (type == 2 ? formatVibratoHz : formatChorusHz),
                                           "How fast the sweep moves. Note follows the tempo instead." },
                         { "Depth", ChainBlock::fxB, 0.0f, 1.0f, 0.01f, 0.35f, formatPercent, "How far the sweep moves." } };
            }

            return { mix,
                     { "Size", ChainBlock::fxA, 0.0f, 1.0f, 0.01f, 0.55f, formatPercent, "How big the room is." },
                     { "Decay", ChainBlock::fxDecay, 0.0f, 1.0f, 0.01f, 0.45f, formatDecay, "How long the tail rings." },
                     { "Pre-delay", ChainBlock::fxPre, 0.0f, 1.0f, 0.01f, 0.12f, formatPreDelay, "A gap before the reverb starts, so the dry hit stays clear." },
                     { "Tone", ChainBlock::fxB, 0.0f, 1.0f, 0.01f, 0.35f, formatPercent, "Darker or brighter tail." },
                     { "Low cut", ChainBlock::fxLowCut, 0.0f, 1.0f, 0.01f, 0.2f, formatLowCut, "Keeps the lows out of the tail, so the bass stays tight." },
                     { "Width", ChainBlock::fxWidth, 0.0f, 1.0f, 0.01f, 1.0f, formatPercent, "How wide the tail spreads." } };
        }

        case ChainBlock::limiter:
            return { { "Gain", ChainBlock::limitGain, 0.0f, 18.0f, 0.1f, 0.0f, formatDb, "How hard the mix is pushed in. LUFS's Match sets it." },
                     { "Ceiling", ChainBlock::limitCeiling, -3.0f, -0.1f, 0.1f, -1.0f, formatDb, "The most the peaks may reach. -1 dB suits streaming." } };

        default:
            return {};
    }
}

const struct { const char* name; float lufs; } loudnessTargets[] = {
    { "-14 LUFS  Streaming", -14.0f }, { "-16 LUFS  Podcast", -16.0f }, { "-9 LUFS  Club", -9.0f },
    { "-11 LUFS  Loud", -11.0f }, { "-23 LUFS  Broadcast", -23.0f } };

// The chains saved with the floppy disk, in the order they are listed: a name and the packed chain.
using SavedChains = std::vector<std::pair<juce::String, juce::String>>;
constexpr int savedChainId = 1000;

SavedChains loadSavedChains()
{
    SavedChains list;

    for (const auto& line : juce::StringArray::fromLines (loadStringProperty ("chainPresets")))
        if (line.containsChar ('\t'))
            list.push_back ({ line.upToFirstOccurrenceOf ("\t", false, false), line.fromFirstOccurrenceOf ("\t", false, false) });

    return list;
}

void storeSavedChains (const SavedChains& list)
{
    juce::StringArray lines;

    for (const auto& [name, packed] : list)
        lines.add (name + "\t" + packed);

    storeStringProperty ("chainPresets", lines.joinIntoString ("\n"));
}

juce::String cleanPresetName (juce::String name)
{
    return name.removeCharacters ("\t\r\n").trim().substring (0, 48);
}

void styleChainButton (juce::TextButton& button)
{
    styleMetaButton (button);
    button.setColour (juce::TextButton::textColourOffId, chainQuiet);
    button.setColour (juce::TextButton::textColourOnId, chainInk);
    button.setMouseClickGrabsKeyboardFocus (false);
}
} // namespace

//==============================================================================
MainComponent::ChainPanel::ChainPanel()
{
    setOpaque (true);

    for (auto* button : { &powerButton, &addButton, &bandsButton, &monoBassButton, &fxSyncButton })
    {
        styleChainButton (*button);
        addAndMakeVisible (*button);
    }

    for (auto* toggle : { &powerButton, &bandsButton, &monoBassButton, &fxSyncButton })
        toggle->setClickingTogglesState (true);

    for (int kind = 0; kind < 3; ++kind)
        fxKindBox.addItem (chainFxKinds[kind], kind + 1);

    fxKindBox.setTooltip ("Reverb, Delay, or Chorus, as the FX device has them, on the whole mix.");
    fxKindBox.onChange = [this]
    {
        if (quiet || selected < 0)
            return;

        ChainBlock::setFxKind (current.blocks[(size_t) selected], fxKindBox.getSelectedId() - 1);
        reflect();
        changed();
    };
    addChildComponent (fxKindBox);

    fxTypeBox.setTooltip ("Reverb: Room, Hall, Plate, or Spring. Delay: Stereo, Ping-Pong, Tape, or Grain. Chorus: Chorus, Flanger, or Vibrato.");
    fxTypeBox.onChange = [this]
    {
        if (quiet || selected < 0)
            return;

        current.blocks[(size_t) selected].value[ChainBlock::fxType] = (float) (fxTypeBox.getSelectedId() - 1);
        reflect();
        changed();
    };
    addChildComponent (fxTypeBox);

    fxSyncButton.setTooltip ("Time (or Rate) as a note at the tempo. Off, it is set in milliseconds (or Hz).");
    fxSyncButton.onClick = [this]
    {
        if (quiet || selected < 0)
            return;

        current.blocks[(size_t) selected].value[ChainBlock::fxSync] = fxSyncButton.getToggleState() ? 1.0f : 0.0f;
        reflect();
        changed();
    };

    for (int cabinet = 0; cabinet < ColorSettings::cabinetCount; ++cabinet)
        cabinetBox.addItem (ColorSettings::cabinetName (cabinet), cabinet + 1);

    for (int style = 0; style < glitchCrushStyleCount; ++style)
        crushStyleBox.addItem (glitchCrushStyles[style], style + 1);

    for (int filter = 0; filter < glitchCrushFilterCount; ++filter)
        crushFilterBox.addItem (glitchCrushFilters[filter], filter + 1);

    crushStyleBox.setTooltip ("How the bits are cut: Classic, Vintage (an old sampler), Dirty, Mu-law (a phone line), Dither (hiss), or Bit Flip.");
    crushFilterBox.setTooltip ("A filter before the crush (smoother, darker) or after it (shaping the steps). Tone sets where.");
    crushStyleBox.onChange = [this]
    {
        if (quiet || selected < 0)
            return;

        current.blocks[(size_t) selected].value[ChainBlock::colorE] = (float) (crushStyleBox.getSelectedId() - 1);
        changed();
    };
    crushFilterBox.onChange = [this]
    {
        if (quiet || selected < 0)
            return;

        current.blocks[(size_t) selected].value[ChainBlock::colorF] = (float) (crushFilterBox.getSelectedId() - 1);
        changed();
    };
    addChildComponent (crushStyleBox);
    addChildComponent (crushFilterBox);

    cabinetBox.setTooltip ("The speaker cabinet after the amp. Bigger boxes thump more and sound darker.");
    cabinetBox.onChange = [this]
    {
        if (quiet || selected < 0)
            return;

        current.blocks[(size_t) selected].value[ChainBlock::colorF] = (float) (cabinetBox.getSelectedId() - 1);
        changed();
    };
    addChildComponent (cabinetBox);

    powerButton.setTooltip ("Turn the Chain on or off. Off, the mix goes out as it is; LUFS and Scope still measure it.");
    powerButton.onClick = [this] { current.on = powerButton.getToggleState(); changed(); };

    addButton.setTooltip ("Add a block at the end of the chain: EQ, any of the Dynamics, FX, or Color, or Width. "
                          "Drag blocks to change the order.");
    addButton.onClick = [this]
    {
        // One list, each category under its heading, as the devices have them. No submenus: a
        // submenu low on the screen opens upward, away from its row.
        const bool room = current.count < MasterSettings::maxBlocks;
        juce::PopupMenu menu;
        menu.addItem (1, "EQ", room);
        menu.addItem (2, "Width", room);
        menu.addSectionHeader ("Dynamics");
        menu.addItem (10, "Compressor", room);
        menu.addItem (11, "Multiband", room);
        menu.addItem (12, "De-esser", room);
        menu.addItem (13, "Gate", room);
        menu.addItem (14, "Limiter", room);
        menu.addSectionHeader ("FX");

        for (int kind = 0; kind < 3; ++kind)
            menu.addItem (20 + kind, chainFxKinds[kind], room);

        menu.addSectionHeader ("Color");

        for (int part = 0; part < ColorSettings::partCount; ++part)
            menu.addItem (30 + part, ColorSettings::name (part), room);

        ChainPanel* self = this;
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addButton),
                            [safe = juce::Component::SafePointer<ChainPanel> (self)] (int chosen)
        {
            if (safe == nullptr || chosen <= 0)
                return;

            ChainBlock block;

            if (chosen == 1)
                block = ChainBlock::make (ChainBlock::eq);
            else if (chosen == 2)
                block = ChainBlock::make (ChainBlock::width);
            else if (chosen == 14)
                block = ChainBlock::make (ChainBlock::limiter);
            else if (chosen >= 10 && chosen < 14)
            {
                block = ChainBlock::make (ChainBlock::dynamics);
                ChainBlock::setDynKind (block, chosen - 10);
            }
            else if (chosen >= 20 && chosen < 23)
            {
                block = ChainBlock::make (ChainBlock::fx);
                ChainBlock::setFxKind (block, chosen - 20);
            }
            else if (chosen >= 30 && chosen < 30 + ColorSettings::partCount)
            {
                block = ChainBlock::make (ChainBlock::color);
                ChainBlock::setColorPart (block, chosen - 30);
            }
            else
                return;

            if (! safe->current.add (block))
                return;

            safe->current.on = true;
            safe->select (safe->current.count - 1);
            safe->changed();
        });
    };

    for (int kind = 0; kind < ChainBlock::dynKindCount; ++kind)
        dynKindBox.addItem (chainDynKinds[kind], kind + 1);

    dynKindBox.setTooltip ("Compressor, Multiband (three bands squeezed on their own), De-esser, or Gate.");
    dynKindBox.onChange = [this]
    {
        if (quiet || selected < 0)
            return;

        ChainBlock::setDynKind (current.blocks[(size_t) selected], dynKindBox.getSelectedId() - 1);
        reflect();
        changed();
    };
    addChildComponent (dynKindBox);

    bandsButton.setTooltip ("Three bands, each squeezed on its own (under 180 Hz, to 2.5 kHz, and above), in place of one.");
    bandsButton.onClick = [this]
    {
        if (quiet || selected < 0)
            return;

        current.blocks[(size_t) selected].value[ChainBlock::dynBands] = bandsButton.getToggleState() ? 1.0f : 0.0f;
        reflect();
        changed();
    };
    monoBassButton.setTooltip ("Keep the lows under 120 Hz in the middle, so the bass stays solid however wide the rest is.");
    monoBassButton.onClick = [this]
    {
        if (quiet || selected < 0)
            return;

        current.blocks[(size_t) selected].value[ChainBlock::widthMonoBass] = monoBassButton.getToggleState() ? 1.0f : 0.0f;
        changed();
    };

    startBox.setTextWhenNothingSelected ("Presets");
    startBox.setTooltip ("Presets: ready-made chains, then the ones you saved with the floppy disk. Picking one replaces "
                         "the blocks you have with its blocks; change any of them after.");
    startBox.onChange = [this]
    {
        if (quiet)
            return;

        const int id = startBox.getSelectedId();
        const auto imagerNow = current.imager;
        const auto builtIn = masterChainPresets();
        const auto saved = loadSavedChains();
        bool loaded = false;

        if (id >= 1 && id <= (int) builtIn.size())
        {
            current = builtIn[(size_t) id - 1].settings;
            loaded = true;
        }
        else if (id >= savedChainId && id - savedChainId < (int) saved.size())
        {
            const auto keepTarget = current.targetLufs;
            current = MasterSettings::unpack (saved[(size_t) (id - savedChainId)].second);
            current.targetLufs = current.targetLufs != 0.0f ? current.targetLufs : keepTarget;
            loaded = true;
        }

        if (loaded)
        {
            current.imager = imagerNow;
            select (current.count > 0 ? 0 : -1);
            changed();
        }

        startBox.setSelectedId (0, juce::dontSendNotification);
    };
    addAndMakeVisible (startBox);
    refreshPresets();

    saveButton.setButtonText ("Save preset");
    saveButton.setIcons ({ "save.svg", chainQuiet, chainInk }, { "save.svg", chainInk, chainInk }, false);
    saveButton.setTooltip ("Save this chain as a preset, under a name. Right-click to rename, reorder, or delete saved presets.");
    saveButton.setMouseClickGrabsKeyboardFocus (false);
    // A right-click on it is caught in mouseDown and opens the list instead.
    saveButton.onClick = [this]
    {
        if (! std::exchange (saveRightClick, false))
            savePreset();
    };
    saveButton.addMouseListener (this, false);
    addAndMakeVisible (saveButton);

    for (int part = 0; part < ColorSettings::partCount; ++part)
        colourBox.addItem (ColorSettings::name (part), part + 1);

    colourBox.setTooltip ("Amp: a guitar amp and its cabinet. Tape: gentle saturation, warmth, and age. Exciter: air from new high harmonics. "
                          "Crush: fewer bits and a lower rate.");
    colourBox.onChange = [this]
    {
        if (quiet || selected < 0)
            return;

        ChainBlock::setColorPart (current.blocks[(size_t) selected], colourBox.getSelectedId() - 1);
        reflect();
        changed();
    };
    addChildComponent (colourBox);

    for (int k = 0; k < 7; ++k)
    {
        knobs[k].onChange = [this, k] (float value)
        {
            if (quiet || selected < 0)
                return;

            current.blocks[(size_t) selected].value[(size_t) knobValue[k]] = value;
            changed();
        };
        addChildComponent (knobs[k]);
    }

    reflect();
}

void MainComponent::ChainPanel::refreshPresets()
{
    startBox.clear (juce::dontSendNotification);
    int id = 1;

    for (const auto& preset : masterChainPresets())
        startBox.addItem (preset.name, id++);

    const auto saved = loadSavedChains();

    if (! saved.empty())
    {
        startBox.addSeparator();
        startBox.addSectionHeading ("Saved");

        for (size_t i = 0; i < saved.size(); ++i)
            startBox.addItem (saved[i].first, savedChainId + (int) i);
    }
}

void MainComponent::ChainPanel::savePreset()
{
    if (current.count == 0)
        return;

    auto* window = new juce::AlertWindow ("Save preset", "A name for this chain. The same name saves over the old one.",
                                          juce::MessageBoxIconType::NoIcon);
    window->addTextEditor ("name", "My chain");
    window->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    ChainPanel* self = this;
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<ChainPanel> (self), window] (int result)
        {
            if (safe == nullptr || result != 1)
                return;

            const auto name = cleanPresetName (window->getTextEditorContents ("name"));

            if (name.isEmpty())
                return;

            auto saved = loadSavedChains();
            bool replaced = false;

            for (auto& entry : saved)
                if (entry.first == name)
                {
                    entry.second = safe->current.pack();
                    replaced = true;
                }

            if (! replaced)
                saved.push_back ({ name, safe->current.pack() });

            storeSavedChains (saved);
            safe->refreshPresets();
        }), true);
}

// Right-click on the floppy disk: each saved preset, to rename, move, or delete.
void MainComponent::ChainPanel::showPresetMenu()
{
    const auto saved = loadSavedChains();
    juce::PopupMenu menu;

    if (saved.empty())
        menu.addItem (1, "No saved presets yet", false);

    for (int i = 0; i < (int) saved.size(); ++i)
    {
        juce::PopupMenu each;
        each.addItem (i * 10 + 101, "Rename...");
        each.addItem (i * 10 + 102, "Move up", i > 0);
        each.addItem (i * 10 + 103, "Move down", i + 1 < (int) saved.size());
        each.addSeparator();
        each.addItem (i * 10 + 104, "Delete");
        menu.addSubMenu (saved[(size_t) i].first, each);
    }

    ChainPanel* self = this;
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&saveButton),
                        [safe = juce::Component::SafePointer<ChainPanel> (self)] (int chosen)
    {
        if (safe == nullptr || chosen < 101)
            return;

        auto saved = loadSavedChains();
        const int index = (chosen - 101) / 10;
        const int action = (chosen - 101) % 10;

        if (index < 0 || index >= (int) saved.size())
            return;

        if (action == 0)
        {
            auto* window = new juce::AlertWindow ("Rename preset", {}, juce::MessageBoxIconType::NoIcon);
            window->addTextEditor ("name", saved[(size_t) index].first);
            window->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
            window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            window->enterModalState (true, juce::ModalCallbackFunction::create (
                [safe, window, index] (int result)
                {
                    const auto name = cleanPresetName (window->getTextEditorContents ("name"));
                    auto list = loadSavedChains();

                    if (safe == nullptr || result != 1 || name.isEmpty() || index >= (int) list.size())
                        return;

                    list[(size_t) index].first = name;
                    storeSavedChains (list);
                    safe->refreshPresets();
                }), true);
            return;
        }

        if (action == 1 && index > 0)
            std::swap (saved[(size_t) index], saved[(size_t) index - 1]);
        else if (action == 2 && index + 1 < (int) saved.size())
            std::swap (saved[(size_t) index], saved[(size_t) index + 1]);
        else if (action == 3)
            saved.erase (saved.begin() + index);
        else
            return;

        storeSavedChains (saved);
        safe->refreshPresets();
    });
}

void MainComponent::ChainPanel::setSettings (const MasterSettings& next)
{
    current = next;
    selected = current.count > 0 ? juce::jlimit (0, current.count - 1, selected) : -1;
    reflect();
}

void MainComponent::ChainPanel::switchOff()
{
    if (! current.on)
        return;

    current.on = false;
    reflect();
    changed();
}

void MainComponent::ChainPanel::pushLimiter (float moreDb)
{
    int index = current.limiterIndex();

    if (index < 0)
    {
        if (! current.add (ChainBlock::make (ChainBlock::limiter)))
            return;

        index = current.count - 1;
    }

    auto& gain = current.blocks[(size_t) index].value[ChainBlock::limitGain];
    gain = juce::jlimit (0.0f, 18.0f, gain + moreDb);
    current.blocks[(size_t) index].on = true;
    current.on = true;
    select (index);
    changed();
}

void MainComponent::ChainPanel::setImager (const ImagerSettings& next)
{
    current.imager = next;
    changed();
}

void MainComponent::ChainPanel::setTarget (float lufs)
{
    current.targetLufs = lufs;
    changed();
}

void MainComponent::ChainPanel::changed()
{
    powerButton.setToggleState (current.on, juce::dontSendNotification);
    powerButton.setButtonText (current.on ? "On" : "Off");
    repaint();

    if (onChange != nullptr)
        onChange (current);
}

void MainComponent::ChainPanel::select (int index)
{
    selected = index >= 0 && index < current.count ? index : -1;
    reflect();
}

// The controls show the chain and the selected block as they are.
void MainComponent::ChainPanel::reflect()
{
    const juce::ScopedValueSetter<bool> hold (quiet, true);
    powerButton.setToggleState (current.on, juce::dontSendNotification);
    powerButton.setButtonText (current.on ? "On" : "Off");

    const ChainBlock* block = selected >= 0 ? &current.blocks[(size_t) selected] : nullptr;
    const auto specs = block != nullptr ? knobsFor (*block) : std::vector<KnobSpec>();

    for (int k = 0; k < 7; ++k)
    {
        const bool used = k < (int) specs.size();
        knobs[k].setVisible (used);

        if (! used)
            continue;

        const auto& spec = specs[(size_t) k];
        knobValue[k] = spec.index;
        knobs[k].setNameText (spec.name);
        knobs[k].setTooltip (juce::String (spec.tip) + " Double-click puts it back.");
        knobs[k].setRange (spec.low, spec.high, spec.step, spec.reset);
        knobs[k].format = spec.format;
        knobs[k].setValue (block->value[(size_t) spec.index], false);
    }

    const int type = block != nullptr ? block->type : -1;
    // The kind of Dynamics is picked from its list; the old 3 bands button is not shown.
    bandsButton.setVisible (false);
    dynKindBox.setVisible (type == ChainBlock::dynamics);

    if (type == ChainBlock::dynamics)
        dynKindBox.setSelectedId (ChainBlock::dynKindOf (*block) + 1, juce::dontSendNotification);
    monoBassButton.setVisible (type == ChainBlock::width);
    monoBassButton.setToggleState (type == ChainBlock::width && block->value[ChainBlock::widthMonoBass] > 0.5f, juce::dontSendNotification);
    colourBox.setVisible (type == ChainBlock::color);
    const int part = type == ChainBlock::color ? juce::jlimit (0, (int) ColorSettings::partCount - 1, (int) std::lround (block->value[ChainBlock::colorPart])) : -1;
    cabinetBox.setVisible (part == ColorSettings::amp);
    crushStyleBox.setVisible (part == ColorSettings::crush);
    crushFilterBox.setVisible (part == ColorSettings::crush);

    if (part == ColorSettings::crush)
    {
        crushStyleBox.setSelectedId (juce::jlimit (0, glitchCrushStyleCount - 1, (int) std::lround (block->value[ChainBlock::colorE])) + 1,
                                     juce::dontSendNotification);
        crushFilterBox.setSelectedId (juce::jlimit (0, glitchCrushFilterCount - 1, (int) std::lround (block->value[ChainBlock::colorF])) + 1,
                                      juce::dontSendNotification);
    }

    const int fxKind = type == ChainBlock::fx ? ChainBlock::fxKindOf (*block) : -1;
    fxKindBox.setVisible (fxKind >= 0);
    fxTypeBox.setVisible (fxKind >= 0);
    fxSyncButton.setVisible (fxKind == 1 || fxKind == 2);

    if (fxKind >= 0)
    {
        fxKindBox.setSelectedId (fxKind + 1, juce::dontSendNotification);
        fxTypeBox.clear (juce::dontSendNotification);
        const auto* names = fxKind == 0 ? chainReverbTypes : (fxKind == 1 ? chainDelayTypes : chainChorusTypes);
        const int count = fxKind == 2 ? 3 : 4;

        for (int t = 0; t < count; ++t)
            fxTypeBox.addItem (names[t], t + 1);

        fxTypeBox.setSelectedId (juce::jlimit (0, count - 1, (int) std::lround (block->value[ChainBlock::fxType])) + 1,
                                 juce::dontSendNotification);
        fxSyncButton.setToggleState (block->value[ChainBlock::fxSync] > 0.5f, juce::dontSendNotification);
    }

    if (type == ChainBlock::color)
    {
        colourBox.setSelectedId (part + 1, juce::dontSendNotification);
        cabinetBox.setSelectedId (juce::jlimit (0, ColorSettings::cabinetCount - 1, (int) std::lround (block->value[ChainBlock::colorF])) + 1,
                                  juce::dontSendNotification);
    }

    resized();
    repaint();
}

void MainComponent::ChainPanel::visibilityChanged()
{
    if (isShowing())
        startTimerHz (20);
    else
        stopTimer();
}

void MainComponent::ChainPanel::timerCallback()
{
    const float next = chain != nullptr ? chain->meters.reductionDb.load() : 0.0f;

    if (std::abs (next - reduction) > 0.05f)
    {
        reduction = next;
        repaint (reductionArea);
    }
}

juce::Rectangle<int> MainComponent::ChainPanel::blockBox (int index) const
{
    constexpr int blockW = 104;
    constexpr int gap = 20;
    return { stripArea.getX() + index * (blockW + gap), stripArea.getY(), blockW, stripArea.getHeight() };
}

int MainComponent::ChainPanel::blockAt (juce::Point<int> point) const
{
    for (int i = 0; i < current.count; ++i)
        if (blockBox (i).contains (point))
            return i;

    return -1;
}

// Where a dragged block would go: the place whose middle is nearest.
int MainComponent::ChainPanel::dropIndexAt (int x) const
{
    for (int i = 0; i < current.count; ++i)
        if (x < blockBox (i).getCentreX())
            return i;

    return juce::jmax (0, current.count - 1);
}

void MainComponent::ChainPanel::mouseDown (const juce::MouseEvent& e)
{
    if (e.eventComponent == &saveButton)
    {
        if (e.mods.isPopupMenu())
        {
            saveRightClick = true;
            showPresetMenu();
        }

        return;
    }

    const int index = blockAt (e.getPosition());
    dragFrom = -1;
    dropAt = -1;
    dragged = false;

    if (index < 0)
        return;

    if (e.mods.isPopupMenu())
    {
        select (index);
        showBlockMenu (index);
        return;
    }

    // The dot at a block's left turns it on and off.
    const auto box = blockBox (index);

    if (e.x < box.getX() + 20)
    {
        current.blocks[(size_t) index].on = ! current.blocks[(size_t) index].on;
        changed();
        return;
    }

    dragFrom = index;
    select (index);
}

void MainComponent::ChainPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (e.eventComponent != this)
        return;

    if (dragFrom < 0)
        return;

    if (! dragged && e.getDistanceFromDragStart() < 6)
        return;

    dragged = true;
    dropAt = dropIndexAt (e.x);
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    repaint (stripArea.expanded (4));
}

void MainComponent::ChainPanel::mouseUp (const juce::MouseEvent& e)
{
    if (e.eventComponent != this)
        return;

    setMouseCursor (juce::MouseCursor::NormalCursor);

    if (dragged && dragFrom >= 0 && dropAt >= 0 && dropAt != dragFrom)
    {
        current.move (dragFrom, dropAt);
        select (dropAt);
        changed();
    }

    dragFrom = -1;
    dropAt = -1;
    dragged = false;
    repaint();
}

void MainComponent::ChainPanel::showBlockMenu (int index)
{
    juce::PopupMenu menu;
    const auto& block = current.blocks[(size_t) index];
    menu.addItem (1, block.on ? "Turn off" : "Turn on");
    menu.addItem (2, "Move earlier", index > 0);
    menu.addItem (3, "Move later", index + 1 < current.count);
    menu.addSeparator();
    menu.addItem (4, "Remove");
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [safe = juce::Component::SafePointer<ChainPanel> (this), index] (int chosen)
    {
        if (safe == nullptr || index >= safe->current.count)
            return;

        auto& s = safe->current;

        if (chosen == 1)
            s.blocks[(size_t) index].on = ! s.blocks[(size_t) index].on;
        else if (chosen == 2)
        {
            s.move (index, index - 1);
            safe->selected = index - 1;
        }
        else if (chosen == 3)
        {
            s.move (index, index + 1);
            safe->selected = index + 1;
        }
        else if (chosen == 4)
        {
            s.remove (index);
            safe->selected = s.count > 0 ? juce::jmin (index, s.count - 1) : -1;
        }
        else
            return;

        safe->reflect();
        safe->changed();
    });
}

void MainComponent::ChainPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto top = area.removeFromTop (26);
    powerButton.setBounds (top.removeFromLeft (48));
    top.removeFromLeft (8);
    addButton.setBounds (top.removeFromLeft (70));
    top.removeFromLeft (8);
    startBox.setBounds (top.removeFromLeft (juce::jmin (150, top.getWidth())));
    top.removeFromLeft (4);
    saveButton.setBounds (top.removeFromLeft (juce::jmin (30, top.getWidth())));
    area.removeFromTop (8);
    stripArea = area.removeFromTop (36);
    area.removeFromTop (10);
    editArea = area;

    auto controls = editArea;
    reductionArea = {};

    if (selected >= 0)
    {
        const int type = current.blocks[(size_t) selected].type;
        auto side = controls.removeFromLeft (110);
        controls.removeFromLeft (8);

        if (type == ChainBlock::dynamics)
            dynKindBox.setBounds (side.removeFromTop (24).withWidth (106));
        else if (type == ChainBlock::width)
            monoBassButton.setBounds (side.removeFromTop (24).withWidth (100));
        else if (type == ChainBlock::color)
        {
            colourBox.setBounds (side.removeFromTop (24).withWidth (106));
            side.removeFromTop (6);
            const auto under = side.removeFromTop (24).withWidth (106);
            cabinetBox.setBounds (under);
            crushStyleBox.setBounds (under);
            side.removeFromTop (6);
            crushFilterBox.setBounds (side.removeFromTop (24).withWidth (106));
        }
        else if (type == ChainBlock::limiter)
            reductionArea = controls.removeFromRight (12);
        else if (type == ChainBlock::fx)
        {
            fxKindBox.setBounds (side.removeFromTop (24).withWidth (106));
            side.removeFromTop (6);
            fxTypeBox.setBounds (side.removeFromTop (24).withWidth (106));
            side.removeFromTop (6);
            fxSyncButton.setBounds (side.removeFromTop (24).withWidth (60));
        }
    }

    int shown = 0;

    for (auto& knob : knobs)
        if (knob.isVisible())
            ++shown;

    const int slotW = juce::jmin (78, shown > 0 ? controls.getWidth() / shown : 0);
    int at = 0;

    for (auto& knob : knobs)
        if (knob.isVisible())
            knob.setBounds (controls.getX() + slotW * at++, controls.getY(), slotW, juce::jmin (controls.getHeight(), 96));
}

void MainComponent::ChainPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);

    if (current.count == 0)
    {
        g.setColour (chainQuiet);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("Add a block: EQ, Dynamics, Color, Width, or Limiter. They run left to right on the whole mix.",
                    stripArea, juce::Justification::centredLeft, true);
        return;
    }

    for (int i = 0; i < current.count; ++i)
    {
        const auto& block = current.blocks[(size_t) i];
        const auto box = blockBox (i).toFloat();
        const bool live = current.on && block.on;
        g.setColour (i == selected ? chainPicked : chainBlockFill);
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (i == selected ? chainInk : chainEdge);
        g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, i == selected ? 1.4f : 1.0f);

        // The dot that turns it on and off.
        const auto dot = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ box.getX() + 11.0f, box.getCentreY() });
        g.setColour (live ? Accents::get (Accents::spectrum) : chainQuiet.withAlpha (0.4f));
        g.fillEllipse (dot);

        g.setColour (block.on ? chainInk : chainQuiet.withAlpha (0.6f));
        g.setFont (juce::FontOptions (13.0f));
        // FX, Color, and Dynamics blocks say which one they are.
        juce::String blockName = ChainBlock::name (block.type);

        if (block.type == ChainBlock::fx)
            blockName = chainFxKinds[ChainBlock::fxKindOf (block)];
        else if (block.type == ChainBlock::color)
            blockName = ColorSettings::name (juce::jlimit (0, (int) ColorSettings::partCount - 1, (int) std::lround (block.value[ChainBlock::colorPart])));
        else if (block.type == ChainBlock::dynamics)
            blockName = chainDynKinds[ChainBlock::dynKindOf (block)];
        g.drawText (juce::String (i + 1) + "  " + blockName, box.withTrimmedLeft (22.0f).toNearestInt(),
                    juce::Justification::centredLeft, true);

        // An arrow to the next block: the order the sound goes through them.
        if (i + 1 < current.count)
        {
            const float x = box.getRight() + 4.0f;
            juce::Path arrow;
            arrow.addTriangle (x + 4.0f, box.getCentreY() - 4.0f, x + 4.0f, box.getCentreY() + 4.0f, x + 10.0f, box.getCentreY());
            g.setColour (chainQuiet);
            g.fillPath (arrow);
        }
    }

    // Where a dragged block will land.
    if (dragged && dropAt >= 0)
    {
        const auto target = blockBox (dropAt);
        const int x = dropAt > dragFrom ? target.getRight() + 2 : target.getX() - 3;
        g.setColour (chainInk);
        g.fillRect (x, target.getY() - 2, 2, target.getHeight() + 4);
    }

    if (selected < 0)
    {
        g.setColour (chainQuiet);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("Click a block to set it. Drag it to move it; right-click to turn it off or remove it.", editArea.withHeight (24),
                    juce::Justification::centredLeft, true);
    }

    // The limiter's reduction, down from the top.
    if (! reductionArea.isEmpty())
    {
        const auto bar = reductionArea.toFloat();
        g.setColour (chainWell);
        g.fillRect (bar);
        g.setColour (juce::Colour (0xffe8913a));
        g.fillRect (bar.withHeight (juce::jlimit (0.0f, 1.0f, reduction / 12.0f) * bar.getHeight()));
        g.setColour (chainEdge);
        g.drawRect (bar);
    }
}

//==============================================================================
MainComponent::LufsPanel::LufsPanel()
{
    setOpaque (true);

    for (auto* button : { &powerButton, &matchButton, &resetButton })
    {
        styleChainButton (*button);
        addAndMakeVisible (*button);
    }

    powerButton.setClickingTogglesState (true);
    powerButton.setTooltip ("Turn the loudness meter on or off. Off, it stops reading; the Chain still plays.");
    powerButton.onClick = [this] { setOn (powerButton.getToggleState()); };

    for (const auto& each : loudnessTargets)
        targetBox.addItem (each.name, (int) std::lround (-each.lufs));

    targetBox.setTooltip ("The loudness to aim for. The line on the graph marks it; Match pushes the Chain's Limiter to reach it.");
    targetBox.onChange = [this]
    {
        target = (float) -targetBox.getSelectedId();
        repaint();

        if (onTarget != nullptr)
            onTarget (target);
    };
    addAndMakeVisible (targetBox);

    matchButton.setTooltip ("Push the Chain's Limiter so the mix measured so far reaches the target. Play the loudest part first.");
    matchButton.onClick = [this]
    {
        if (integrated <= -70.0f || onMatch == nullptr)
            return;

        onMatch (target - integrated);

        if (chain != nullptr)
            chain->meters.requestReset();

        history.clear();
    };
    resetButton.setTooltip ("Start the loudness, the peak, and the graph over.");
    resetButton.onClick = [this]
    {
        if (chain != nullptr)
            chain->meters.requestReset();

        integrated = -120.0f;
        peakDb = -120.0f;
        history.clear();
        repaint();
    };

    setOn (! loadFlagProperty ("lufsOff"));
}

void MainComponent::LufsPanel::setOn (bool next)
{
    on = next;
    storeFlag ("lufsOff", ! on);
    powerButton.setToggleState (on, juce::dontSendNotification);
    powerButton.setButtonText (on ? "On" : "Off");
    matchButton.setEnabled (on);
    resetButton.setEnabled (on);

    if (on)
    {
        // A fresh start: what played while it was off is not counted.
        if (chain != nullptr)
            chain->meters.requestReset();

        if (isShowing())
            startTimerHz (10);
    }
    else
    {
        stopTimer();
        momentary = shortTerm = integrated = peakDb = -120.0f;
    }

    history.clear();
    repaint();
}

void MainComponent::LufsPanel::setTarget (float lufs)
{
    target = lufs;
    targetBox.setSelectedId ((int) std::lround (-lufs), juce::dontSendNotification);
    repaint();
}

void MainComponent::LufsPanel::visibilityChanged()
{
    if (isShowing() && on)
        startTimerHz (10);
    else
        stopTimer();
}

void MainComponent::LufsPanel::timerCallback()
{
    if (chain == nullptr)
        return;

    auto& meters = chain->meters;
    momentary = meters.momentary.load();
    shortTerm = meters.shortTerm.load();
    integrated = meters.integrated();

    if (const float peak = meters.takePeak(); peak > 0.0f)
        peakDb = juce::jmax (peakDb, juce::Decibels::gainToDecibels (peak, -120.0f));

    // The last minute of short-term loudness, one point every 100 ms.
    history.push_back (shortTerm);

    if (history.size() > 600)
        history.erase (history.begin(), history.begin() + (std::ptrdiff_t) (history.size() - 600));

    repaint();
}

void MainComponent::LufsPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto top = area.removeFromTop (26);
    powerButton.setBounds (top.removeFromLeft (48));
    top.removeFromLeft (8);
    targetBox.setBounds (top.removeFromLeft (juce::jmin (180, top.getWidth())));
    top.removeFromLeft (8);
    matchButton.setBounds (top.removeFromLeft (60));
    top.removeFromLeft (6);
    resetButton.setBounds (top.removeFromLeft (60));
    area.removeFromTop (8);
    readoutArea = area.removeFromLeft (juce::jmin (220, area.getWidth() / 2));
    area.removeFromLeft (10);
    historyArea = area;
}

void MainComponent::LufsPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);

    {
        auto rows = readoutArea;
        const auto row = [&] (const juce::String& name, const juce::String& value, bool big)
        {
            auto line = rows.removeFromTop (big ? 30 : 18);
            g.setColour (chainQuiet);
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (name, line.removeFromLeft (76), juce::Justification::centredLeft, false);
            g.setColour (chainInk);
            g.setFont (juce::FontOptions (big ? 24.0f : 14.0f));
            g.drawText (value, line, juce::Justification::centredLeft, false);
        };
        const float off = integrated > -70.0f ? integrated - target : 0.0f;
        row ("Integrated", lufsText (integrated), true);
        row ("To target", integrated > -70.0f ? (off > 0 ? "+" : "") + juce::String (off, 1) + " LU" : juce::String ("-"), false);
        row ("Short-term", lufsText (shortTerm), false);
        row ("Momentary", lufsText (momentary), false);
        row ("Peak", peakDb > -120.0f ? decibels (peakDb) : juce::String ("-"), false);
    }

    // The history: short-term loudness from -40 to 0 LUFS, the target as a line.
    if (! historyArea.isEmpty())
    {
        const auto box = historyArea.toFloat();
        g.setColour (chainWell);
        g.fillRect (box);
        const auto yFor = [&] (float lufs) { return box.getBottom() - juce::jlimit (0.0f, 1.0f, (lufs + 40.0f) / 40.0f) * box.getHeight(); };
        g.setColour (chainEdge);

        for (float line = -40.0f; line <= 0.0f; line += 10.0f)
            g.drawHorizontalLine (juce::roundToInt (yFor (line)), box.getX(), box.getRight());

        g.setColour (juce::Colour (0xffe8913a).withAlpha (0.8f));
        g.drawHorizontalLine (juce::roundToInt (yFor (target)), box.getX(), box.getRight());

        if (history.size() > 1)
        {
            juce::Path line;
            const float step = box.getWidth() / 599.0f;
            const float start = box.getRight() - step * (float) (history.size() - 1);

            for (size_t i = 0; i < history.size(); ++i)
            {
                const auto point = juce::Point<float> (start + step * (float) i, yFor (history[i]));

                if (i == 0)
                    line.startNewSubPath (point);
                else
                    line.lineTo (point);
            }

            g.setColour (Accents::get (Accents::spectrum));
            g.strokePath (line, juce::PathStrokeType (1.4f));
        }

        g.setColour (chainEdge);
        g.drawRect (box);

        if (! on)
        {
            g.setColour (chainQuiet);
            g.setFont (juce::FontOptions (13.0f));
            g.drawText ("Off", box.toNearestInt(), juce::Justification::centred, false);
        }
    }
}

//==============================================================================
MainComponent::ScopePanel::ScopePanel()
{
    setOpaque (true);
    const char* views[] = { "Level", "Sample", "Lissajous" };
    const char* viewTips[] = { "Polar Level: how loud the mix is in each direction, left to right. A tall middle is centred sound.",
                               "Polar Sample: each moment as a dot. Dots spread wide are wide stereo.",
                               "Lissajous: left against right. A tall line is mono; a wide cloud is stereo." };

    for (int v = 0; v < 3; ++v)
    {
        viewButtons[v].setButtonText (views[v]);
        viewButtons[v].setTooltip (viewTips[v]);
        styleChainButton (viewButtons[v]);
        viewButtons[v].onClick = [this, v] { view = v; reflect(); repaint(); };
        addAndMakeVisible (viewButtons[v]);
    }

    for (auto* toggle : { &powerButton, &stereoizeButton })
    {
        styleChainButton (*toggle);
        toggle->setClickingTogglesState (true);
        addAndMakeVisible (*toggle);
    }

    powerButton.setTooltip ("Turn the Imager on or off. Off, the stereo is left as it is; the picture still shows it.");
    powerButton.onClick = [this] { if (! quiet) { imager.on = powerButton.getToggleState(); changed(); } };
    stereoizeButton.setTooltip ("Stereoize: opens a narrow or mono mix by adding to the sides only, so it still sums to mono as it was.");
    stereoizeButton.onClick = [this] { if (! quiet) { imager.stereoize = stereoizeButton.getToggleState(); imager.on = true; changed(); } };

    for (int m = 0; m < 2; ++m)
    {
        modeButtons[m].setButtonText (m == 0 ? "I" : "II");
        modeButtons[m].setTooltip (m == 0 ? "Mode I: one delay. Warmer and softer."
                                          : "Mode II: two delays against each other. Brighter and wider.");
        styleChainButton (modeButtons[m]);
        modeButtons[m].onClick = [this, m] { if (! quiet) { imager.mode = m; changed(); } };
        addAndMakeVisible (modeButtons[m]);
    }

    const auto knob = [this] (CompKnob& which, const juce::String& name, const juce::String& tip, float low, float high, float step,
                              float reset, std::function<juce::String (float)> text, std::function<void (float)> set)
    {
        which.setNameText (name);
        which.setTooltip (tip + " Double-click puts it back.");
        which.setRange (low, high, step, reset);
        which.format = std::move (text);
        which.onChange = [this, set] (float value)
        {
            if (quiet)
                return;

            set (value);
            imager.on = true;
            changed();
        };
        addAndMakeVisible (which);
    };
    knob (widthKnob, "Width", "0 % is mono, 100 % as it is, 200 % twice as wide.", 0.0f, 2.0f, 0.01f, 1.0f,
          [] (float v) { return percent (v); }, [this] (float v) { imager.width = v; });
    knob (amountKnob, "Amount", "How much Stereoize adds to the sides.", 0.0f, 1.0f, 0.01f, 0.5f,
          [] (float v) { return percent (v); }, [this] (float v) { imager.amount = v; });
    knob (delayKnob, "Delay", "Stereoize's delay. Short is tight; long is roomier.", 1.0f, 20.0f, 0.1f, 8.0f,
          [] (float v) { return juce::String (v, 1) + " ms"; }, [this] (float v) { imager.delayMs = v; });
    reflect();
}

void MainComponent::ScopePanel::setImager (const ImagerSettings& next)
{
    imager = next;
    reflect();
}

void MainComponent::ScopePanel::changed()
{
    reflect();

    if (onImager != nullptr)
        onImager (imager);
}

void MainComponent::ScopePanel::reflect()
{
    const juce::ScopedValueSetter<bool> hold (quiet, true);

    for (int v = 0; v < 3; ++v)
        viewButtons[v].setToggleState (v == view, juce::dontSendNotification);

    powerButton.setToggleState (imager.on, juce::dontSendNotification);
    powerButton.setButtonText (imager.on ? "On" : "Off");
    stereoizeButton.setToggleState (imager.stereoize, juce::dontSendNotification);

    for (int m = 0; m < 2; ++m)
        modeButtons[m].setToggleState (imager.mode == m, juce::dontSendNotification);

    widthKnob.setValue (imager.width, false);
    amountKnob.setValue (imager.amount, false);
    delayKnob.setValue (imager.delayMs, false);
}

void MainComponent::ScopePanel::visibilityChanged()
{
    if (isShowing())
        startTimerHz (30);
    else
        stopTimer();
}

void MainComponent::ScopePanel::timerCallback()
{
    if (chain == nullptr)
        return;

    chain->meters.scope (scopeL, scopeR, 1024);
    correlation = chain->meters.correlation.load();

    // Polar Level: the loudest moment in each direction, falling back slowly.
    std::array<float, 72> fresh {};

    for (size_t i = 0; i < scopeL.size(); ++i)
    {
        float m = (scopeL[i] + scopeR[i]) * 0.7071f;
        float s = (scopeL[i] - scopeR[i]) * 0.7071f;

        if (m < 0.0f)
        {
            m = -m;
            s = -s;
        }

        const float level = std::sqrt (m * m + s * s);

        if (level < 1.0e-5f)
            continue;

        const float angle = std::atan2 (m, -s);
        const int bin = juce::jlimit (0, (int) fresh.size() - 1, (int) (angle / juce::MathConstants<float>::pi * (float) fresh.size()));
        fresh[(size_t) bin] = juce::jmax (fresh[(size_t) bin], level);
    }

    for (size_t b = 0; b < polar.size(); ++b)
        polar[b] = juce::jmax (fresh[b], polar[b] * 0.88f);

    repaint();
}

void MainComponent::ScopePanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto top = area.removeFromTop (26);
    powerButton.setBounds (top.removeFromLeft (48));
    top.removeFromLeft (10);

    for (auto& button : viewButtons)
    {
        button.setBounds (top.removeFromLeft (76));
        top.removeFromLeft (4);
    }

    area.removeFromTop (8);
    auto controls = area.removeFromRight (juce::jmin (230, area.getWidth() / 2));
    meterArea = area.removeFromRight (40);
    area.removeFromRight (8);
    scopeArea = area;

    auto knobs = controls.removeFromTop (juce::jmin (96, controls.getHeight() - 30));
    const int third = knobs.getWidth() / 3;
    widthKnob.setBounds (knobs.removeFromLeft (third));
    amountKnob.setBounds (knobs.removeFromLeft (third));
    delayKnob.setBounds (knobs);
    controls.removeFromTop (6);
    auto row = controls.removeFromTop (24);
    stereoizeButton.setBounds (row.removeFromLeft (90));
    row.removeFromLeft (6);
    modeButtons[0].setBounds (row.removeFromLeft (34));
    row.removeFromLeft (4);
    modeButtons[1].setBounds (row.removeFromLeft (34));
}

void MainComponent::ScopePanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
    const auto lit = Accents::get (Accents::spectrum);
    g.setFont (juce::FontOptions (11.0f));

    if (view == 2)
    {
        // Lissajous: left against right, turned so the middle is up.
        const int side = juce::jmin (scopeArea.getWidth(), scopeArea.getHeight());
        const auto box = scopeArea.withSizeKeepingCentre (side, side).toFloat();
        g.setColour (chainWell);
        g.fillRect (box);
        g.setColour (chainEdge);
        g.drawRect (box);
        g.drawLine (box.getCentreX(), box.getY(), box.getCentreX(), box.getBottom(), 1.0f);
        g.drawLine (box.getX(), box.getCentreY(), box.getRight(), box.getCentreY(), 1.0f);
        const float half = box.getWidth() * 0.5f;
        g.setColour (lit.withAlpha (0.55f));

        for (size_t i = 0; i < scopeL.size(); ++i)
        {
            const float s = (scopeL[i] - scopeR[i]) * 0.7071f;
            const float m = (scopeL[i] + scopeR[i]) * 0.7071f;
            g.fillRect (box.getCentreX() - juce::jlimit (-1.0f, 1.0f, s) * half, box.getCentreY() - juce::jlimit (-1.0f, 1.0f, m) * half, 1.3f, 1.3f);
        }
    }
    else
    {
        // A half circle: left at the left, right at the right, the middle straight up.
        const float radius = juce::jmin ((float) scopeArea.getWidth() * 0.5f, (float) scopeArea.getHeight() - 16.0f);
        const juce::Point<float> centre ((float) scopeArea.getCentreX(), (float) scopeArea.getBottom() - 12.0f);
        const auto toPoint = [&] (float angle, float r) { return centre + juce::Point<float> (std::cos (angle) * r, -std::sin (angle) * r); };
        // Louder is further out, from -48 dB at the middle to 0 dB at the edge.
        const auto reach = [&] (float level) { return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (level, -100.0f) + 48.0f) / 48.0f) * radius; };

        g.setColour (chainEdge);
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        g.strokePath (arc, juce::PathStrokeType (1.0f));
        g.drawLine ({ centre.translated (-radius, 0.0f), centre.translated (radius, 0.0f) }, 1.0f);

        for (const float angle : { 0.25f, 0.5f, 0.75f })
            g.drawLine ({ centre, toPoint (angle * juce::MathConstants<float>::pi, radius) }, 1.0f);

        g.setColour (chainQuiet);
        g.drawText ("L", juce::Rectangle<float> (centre.x - radius - 16.0f, centre.y - 8.0f, 14.0f, 16.0f).toNearestInt(), juce::Justification::centred, false);
        g.drawText ("R", juce::Rectangle<float> (centre.x + radius + 2.0f, centre.y - 8.0f, 14.0f, 16.0f).toNearestInt(), juce::Justification::centred, false);

        if (view == 0)
        {
            juce::Path shape;
            shape.startNewSubPath (centre);

            for (size_t b = 0; b < polar.size(); ++b)
            {
                const float angle = ((float) b + 0.5f) / (float) polar.size() * juce::MathConstants<float>::pi;
                shape.lineTo (toPoint (angle, reach (polar[b])));
            }

            shape.closeSubPath();
            g.setColour (lit.withAlpha (0.7f));
            g.fillPath (shape);
            g.setColour (lit);
            g.strokePath (shape, juce::PathStrokeType (1.0f));
        }
        else
        {
            g.setColour (lit.withAlpha (0.6f));

            for (size_t i = 0; i < scopeL.size(); ++i)
            {
                float m = (scopeL[i] + scopeR[i]) * 0.7071f;
                float s = (scopeL[i] - scopeR[i]) * 0.7071f;

                if (m < 0.0f)
                {
                    m = -m;
                    s = -s;
                }

                const float level = std::sqrt (m * m + s * s);

                if (level > 1.0e-4f)
                    g.fillRect (juce::Rectangle<float> (1.4f, 1.4f).withCentre (toPoint (std::atan2 (m, -s), reach (level))));
            }
        }
    }

    // Correlation, +1 at the top (the same in both sides, safe in mono) to -1 at the bottom (fighting).
    if (! meterArea.isEmpty())
    {
        auto bar = meterArea.withSizeKeepingCentre (8, meterArea.getHeight() - 24).toFloat();
        g.setColour (chainWell);
        g.fillRect (bar);
        g.setColour (chainEdge);
        g.drawRect (bar);
        const float y = bar.getCentreY() - correlation * bar.getHeight() * 0.5f;
        g.setColour (correlation < 0.0f ? juce::Colour (0xffe0525a) : lit);
        g.fillRect (juce::Rectangle<float> (bar.getX(), juce::jmin (y, bar.getCentreY()), bar.getWidth(), std::abs (y - bar.getCentreY())));
        g.setColour (chainInk);
        g.fillRect (juce::Rectangle<float> (bar.getX() - 3.0f, y - 1.0f, bar.getWidth() + 6.0f, 2.0f));
        g.setColour (chainQuiet);
        g.drawText ("+1", juce::Rectangle<float> (bar.getRight() + 2.0f, bar.getY() - 6.0f, 20.0f, 12.0f).toNearestInt(), juce::Justification::centredLeft, false);
        g.drawText ("0", juce::Rectangle<float> (bar.getRight() + 2.0f, bar.getCentreY() - 6.0f, 20.0f, 12.0f).toNearestInt(), juce::Justification::centredLeft, false);
        g.drawText ("-1", juce::Rectangle<float> (bar.getRight() + 2.0f, bar.getBottom() - 6.0f, 20.0f, 12.0f).toNearestInt(), juce::Justification::centredLeft, false);
    }
}

//==============================================================================
MainComponent::MasterPanel::MasterPanel (ChainPanel& chain, LufsPanel& lufs, ScopePanel& scope)
    : pages { &chain, &lufs, &scope }
{
    setOpaque (true);
    const char* names[] = { "Chain", "LUFS", "Imager" };
    const char* tips[] = { "Chain: EQ, Dynamics, Color, Width, and a Limiter on the whole mix, in the order you drag them.",
                           "LUFS: how loud the mix is, as streaming services measure it, against a target.",
                           "Imager: see the stereo of the mix, and change its width; Stereoize opens a narrow mix." };

    for (int tab = 0; tab < 3; ++tab)
    {
        tabs[tab].setButtonText (names[tab]);
        styleChainButton (tabs[tab]);
        tabs[tab].setTooltip (tips[tab]);
        tabs[tab].onClick = [this, tab] { showTab (tab); };
        addAndMakeVisible (tabs[tab]);
        addChildComponent (pages[tab]);
    }

    showTab (0);
}

void MainComponent::MasterPanel::showTab (int tab)
{
    shown = juce::jlimit (0, 2, tab);

    for (int each = 0; each < 3; ++each)
    {
        tabs[each].setToggleState (each == shown, juce::dontSendNotification);
        pages[each]->setVisible (each == shown);
    }
}

void MainComponent::MasterPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
}

void MainComponent::MasterPanel::resized()
{
    auto area = getLocalBounds();
    auto row = area.removeFromTop (32).reduced (8, 3);

    for (auto& tab : tabs)
    {
        tab.setBounds (row.removeFromLeft (70));
        row.removeFromLeft (4);
    }

    for (auto* page : pages)
        page->setBounds (area);
}

//==============================================================================
void MainComponent::applyMasterSettings (const MasterSettings& next)
{
    outputLevel.masterChain().set (next);
    storeStringProperty ("masterChain", next.pack());
}
