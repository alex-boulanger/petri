# ADR 0008: Pulse colors, filled and outline

- **Status:** Accepted and implemented (2026-12-14). [ADR 0009](0009-engines-and-macros.md) replaces its colors (point 1) and its LOUDNESS (points 3 and 8), and gives PAINT side inputs.
- **Scope:** what a pulse carries, NOTE and CHORD, SOURCE, PAINT, how pulses and sides are drawn, and the patch format.
- **Replaces** points 3–9 of [ADR 0007](0007-one-scale-four-values.md).

## Context

ADR 0007 gave each pulse four values, with ACTS ON, PATCH and EXTRA to steer them. The owner found it unusable: too many menus, too much to know, and little change in the sound. In Orca a value has no type, and where it goes decides what it does.

## Decision

1. **One value per pulse,** plus a **color** saying what it changes in the sound: PITCH, LOUDNESS or TIMBRE.
2. **Filled or outline.** A filled pulse plays a note. An outline only sets its value, which the NOTE holds for later notes. Choosing a color also chooses the fill: pitch is filled, the others are outlines. TRIG overrides it.
3. **NOTE and CHORD take any color from any side.** Everything that arrives on one tick shapes the same note. Loudness 0 is a rest.
4. **Every other operator ignores the color.** The back is data, and the sides set the parameter. Operators keep a pulse's color and fill.
5. **PAINT** gives passing pulses a new color and fill. It replaces PATCH.
6. **Routes and trails use the pulse's color.** The middle of a SOURCE or PAINT icon shows what it sends.
7. **Notches,** in the icon's own color, mark the sides that set a number. They show only on the selected operator and on connected sides. A number changed from a side flashes in its cell.
8. **Loudness and timbre must be plain to hear.** Loudness spans −30 to +8 dB around I. Timbre moves the spectral centre at least fourfold (twofold for the brush) without changing the level much. A test checks both on every sound.

## Considered and rejected

- **Meaning by side** (one side of a NOTE for loudness, the other for timbre): the NOTE would need a direction again, and you'd have to remember the sides.
- **A fourth pulse color for "set this block's number":** SOURCE → RANDOM → ADD would change RANDOM's range instead of being randomised, so almost every target would need a PAINT.
- **Colored sides on operators:** color would mean two different things.
- **More than three colors.** Pan, echo and reverb stay with CONTROL.

## Consequences

- Patch format v11. Format 10 patches keep their pitch; PATCH and operators that acted on another value are removed, and pulses run through the gaps. The original autosave is kept.
- Pulses can no longer set a note's length, pan, sends or repeated hits. RATCHET is planned for hits.
- Two pulses of different colors meeting in MEET give the color of the one from behind.
- A route that could carry several colors is drawn in the first one found from its sources.
- Timbre has no MIDI equivalent yet.
- Loudness and timbre per voice cost about 11% more audio time on the Mac (`stress`: 80 to 89 µs per 512-frame block). The Brick needs a new `stress` run.
