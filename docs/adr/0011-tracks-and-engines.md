# ADR 0011: Four tracks, any engine

- **Status:** the tracks and five engines (FM, STRING, MODAL, CHORD, NOISE) are implemented (2026-12-14). WAVE, FOLD and SWARM come next. The owner still has to judge the sounds, and `stress` has to run on the Brick.
- **Scope:** the parts, the engines, the NOTE and CHORD operators, demos and the patch format.
- **Amends** [ADR 0009](0009-engines-and-macros.md), which rejected any engine on any part, and does step 3 of [ADR 0010](0010-settings-listen-to-colors.md).

## Context

CHORD and NOTE were two operators for the same job, and only NOTE had all the macros. The four parts each had a fixed role. The owner disliked DRONE, wanted the drums gone for now, and wanted more engines.

## Decision

1. **Four equal tracks** replace TONE, PLUCK, DRONE and PERCUSSION. Each has four voices and can use any engine. A new patch starts with FM, STRING, NOISE and CHORD on tracks 1 to 4.
2. **CHORD is an engine**, so one NOTE plays a whole chord. HARMO picks the shape: octave, fifth, suspended, triad, sixth, seventh, ninth or stack. MORPH opens it out by octaves, and TIMBRE goes from soft to bright. Shapes count in scale steps, so a chord **never leaves the scale**. Short DECAY makes stabs, long DECAY slow pads.
3. **NOISE is an engine**, in place of DRONE: noise through two moving filters tuned to the note. TIMBRE goes from single drops to dense hiss. MORPH goes from a wide, wandering wind to a whistle that plays the tune. HARMO places the second filter above the first. Short DECAY makes ticks. A slow CHORD or NOISE always finishes its swell, even on a short note, and repeating its pitch extends it.
4. **Sound settings stay on the track,** and a NOTE can override them. Choosing another engine also loads settings that suit it, unless the player has changed them.
5. **No drums for now.** Short NOISE covers hats and ticks.
6. Patches store engines **by name**, so new ones can be added anywhere in the list.

## Considered and rejected

- **One object per voice for the engine in use,** to save memory. Changing engine would need memory while audio plays.
- **Gliding between chord shapes.** The notes in between are out of the scale.
- **The engine on each NOTE.** A bass made of five NOTEs would need five edits.

## Consequences

- Patch format v15. An old CHORD becomes a NOTE with the CHORD engine. It keeps its track if no NOTE is on it, else it moves to a free one; if all four are in use it plays only its root. Old drums become short NOISE and old drones NOISE. FM has one sound in place of two.
- Over MIDI a NOTE sends one key, so chords no longer go out by MIDI.
- Sixteen voices instead of twelve. The worst case, `stress` with two strings on every voice, costs about 38% more audio time on the Mac (103 to 142 µs per 512-frame block).
