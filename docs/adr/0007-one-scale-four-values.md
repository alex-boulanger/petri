# ADR 0007: One 0–Z scale, and four values per pulse

- **Status:** The 0–Z scale (points 1, 2 and 11) is in use. Points 3–9, four values per pulse, were built, tried and replaced by [ADR 0008](0008-pulse-colors.md) the same day. Point 10, the editing strip, is still to come.
- **Scope:** pulse data, every operator parameter, the on-grid display and editing, and the patch format.

## Context

A pulse carries one number, so notes have pitch but no loudness or tone of their own. A first proposal gave each new value its own range. The owner rejected it: values should be interchangeable, as on a modular synth or in [Orca](https://github.com/hundredrabbits/Orca), where every value is one base-36 character and nothing feels like MIDI.

## Decision

1. **One scale.** Every pulse value and operator parameter is one character, 0–9 then A–Z (0–35).
2. **Arithmetic wraps.** Past Z comes 0, and below 0 comes Z. ADD Z subtracts 1. There are no negative values.
3. **Four values per pulse:** PITCH (steps up the scale), FORCE (silent to loudest), COLOR (dark to bright) and EXTRA (each NOTE chooses: pan, length, echo, reverb or hits).
4. **Empty (`·`)** means "not set": the NOTE uses its part's own setting.
5. **ACTS ON.** Operators that read or change a value get a setting choosing which of the four. The others pass through untouched.
6. **PATCH,** a new operator, copies or swaps one value into another.
7. **MEET** combines the chosen value; the pulse from behind supplies the rest.
8. **Side inputs read PITCH.** Put PATCH in front to use another value.
9. **Display.** A cell shows PITCH, and holding Y shows all four characters as a 2×2 block.
10. **Editing** moves to a strip beside the cell, and editing a NOTE plays it.
11. **MIDI terms** appear only with `--midi`. The mixer shows bars and 0–Z.

## Consequences

- Old patches are converted as closely as possible, with the original file kept, but may play differently. The owner accepts this.
- COUNT and RANDOM limits drop from 128 to 35, and knobs move in steps of about 3%.
- The golden replay hash did not change: its patch stays within 0–Z, and values that aren't set add nothing to the hash.
- Four values per pulse proved too much to learn and to set up, and COLOR was hard to hear: on Tone, 0 to Z only moved the spectral centre from 226 to 285 Hz.

## Settled details

- **Arithmetic counts an empty value as 0.** ADD 5 on an empty FORCE gives 5. MEET leaves empty values out, and CONTROL ignores them.
- **PITCH climbs the scale from the NOTE's octave.** Notes above C7 fold down by octaves, so they stay in key.
- **Counts and lengths run from 1 to Z** (35). An incoming 0 counts as 1.
- **CHANCE** passes N out of Z, so Z always passes.
- **FORCE S (28)** is as loud as a note with no FORCE. Over MIDI, an empty FORCE is velocity 100.
- **Settings stay 0–100** in the engine and in patch files. 0, I and Z are exactly 0, 50 and 100.
- **HITS** plays 1 to 8 evenly spaced hits within one tick, on the internal sounds only.

## Build order

This ADR's values, ACTS ON and PATCH; then the editing strip; then RATCHET and KEY, each with its own ADR.
