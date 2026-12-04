# The 101 synth (archived)

> Restored to the app in 1.0.311 for another listen (the harmonizer had been on during the
> earlier tests). Its files are back in Source/; this note stays for the history.

An analog mono-synth engine modelled on a classic early-80s monosynth: one oscillator
(saw, pulse with PWM, sub, noise), a saturating 24 dB resonant filter, one ADSR, an
LFO and portamento, with Poly, unison and drift added. It was the Synth tab's engine
from 1.0.301 to 1.0.308, and was taken out of the app in 1.0.309 because its sound
was not right yet. Mega (`Source/Mega.h`) replaced it.

These files are not compiled:

- `Sh101.h` — the engine (`namespace Sh101`): settings, the 46 factory patches (the
  manual's sample sounds read from its panel charts, plus a few extras), and the voice.
- `Sh101Panel.h` — its front panel (faders, switches, the envelope graph).

## Bringing it back

The last version with it working is tagged `archive-101-synth` (commit `9822ccb`,
release 1.0.308). To see how it was wired into `KeyboardSynth`:

    git show archive-101-synth:Source/KeyboardSynth.cpp
    git show archive-101-synth:Source/KeyboardSynth.h

The wiring to restore: `Patch::sh` and `model == 1`, the `Sh101::Engine sh101` member
and its note, release, render and bounce calls, the "sh101" entry in patch files, the
101 / Mega buttons and `chooseEngine` in `KeysPanel`, and the "Synth Patches" folder
(the 101's patch library, still on disk in the app's data folder).

## Known issues when it was shelved

- The filter and envelope curves were set by ear, not measured from hardware, so
  slider positions from real patches did not sound the same.
- The filter input ran hot; with high resonance and low keyboard tracking the ringing
  could sound out of tune.
