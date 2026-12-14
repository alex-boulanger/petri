# ADR 0007: One 0–Z scale, and four values per pulse

- **Status:** Accepted (2026-12-14), not implemented. Open points are listed at the end.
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
- COUNT and RANDOM limits drop from 128 to 36, and knobs move in steps of about 3%.
- The golden replay hash changes on purpose and must be recorded again.

## Open points

- How arithmetic treats an empty value (proposal: as 0).
- How PITCH 0–Z folds into the playable octaves.
- Whether limits such as COUNT's need to reach 36 itself, since the top character is 35.

## Build order

This ADR's values, ACTS ON and PATCH; then the editing strip; then RATCHET and KEY, each with its own ADR.
