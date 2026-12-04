# The synths (set aside)

Two synth engines, set aside in 1.0.312 so the Sampler can be the app's sound source.
They are for a future project.

- **101** — an analog mono-synth engine (`Source/Sh101.h`, `Source/Sh101Panel.h`), with
  46 patches. See `archive/101-synth/README.md` for its history.
- **Mega** — a four-operator FM synth on an emulated YM2612 (`Source/Mega.h`,
  `Source/MegaPanel.h`, ymfm in `Source/third_party/ymfm`), with Simple and Advanced
  (modular grid) panels.

## Where they are

The last release with both working is tagged `archive-synths` (release 1.0.311). In
1.0.312 their code is still in `Source/` and still built, but nothing reaches it:

- the Synth button and device never show (`sectionIsOpen (sectionSynth)` is false);
- the piano roll always plays the Sampler (`rollSampler` is always true);
- MIDI keys always play the Sampler (`midiKeysTarget` is 1);
- the Synth is left out of every effect target list, the mixer, and the tuner and
  spectrum sources, and settings that pointed at it now point at the Sampler.

## Bringing them back

Undo the points above (see the 1.0.312 commit), or start from the tag:

    git show archive-synths:Source/KeyboardSynth.cpp

To take them out of the build entirely, remove `Mega.h`, `MegaPanel.h`, `Sh101.h`,
`Sh101Panel.h` and ymfm, and the `KeysPanel` and engine code in `KeyboardSynth`, which
also hosts the piano roll and must stay.
