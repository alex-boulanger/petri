# ADR 0009: Engines, macros and four pulse colors

- **Status:** PLUCK's engines, the macros and the four colors are implemented (2026-12-14). The owner still has to judge the sound, and `stress` has to run on the Brick. [ADR 0011](0011-tracks-and-engines.md) replaces the four parts with tracks.
- **Scope:** pulse colors, the SOUND page, PLUCK, PAINT, CONTROL targets, themes and the patch format.
- **Amends** [ADR 0008](0008-pulse-colors.md). **Amended by** [ADR 0010](0010-settings-listen-to-colors.md): six colors, which each block assigns itself.

## Context

The owner disliked PLUCK: its FM ratios (2.76 and 3.01) ring like metal, not like a string. The goal is macro voices in the spirit of Mutable Instruments' Plaits and Rings, where a few parameters change the sound drastically and pulses can move them.

## Decision

1. **Each part has engines** in place of presets, all with the same knobs: **HARMO** (what it is made of), **TIMBRE** (dark to bright), **MORPH** (its shape) and **DECAY**.
2. **Four pulse colors:** PITCH, TIMBRE, MORPH and HARMO. A NOTE has four sides, so each can have its own.
3. **LOUDNESS is removed.** TIMBRE already changes how loud a note seems, and it sets the velocity over MIDI. Rests come from GATE, CHANCE and the like.
4. **CONTROL** can move HARMO, TIMBRE and MORPH for a whole part, from its next note.
5. **PAINT takes side inputs.** The value picks the color, modulo four. Its TRIG stays as set.
6. **PLUCK** gets:
   - **STRING:** a tuned delay loop. HARMO goes from one string to a detuned pair, an octave, a fifth, then stiffer towards metal. MORPH is where it is plucked.
   - **MODAL:** twelve ringing partials. HARMO picks one of six materials: string, tube, wood, bell, glass, metal. MORPH is where it is struck.
7. **HARMO snaps** to musical settings. Sounds that leave the scale sit in its upper half.
8. **Two themes:** SUN and NIGHT, which leaves room for distinct pulse colors.

The models are our own, small versions of well-known techniques. No Mutable Instruments code is used.

## Considered and rejected

- **Five colors, with LOUDNESS or with red for HARMO:** five streams don't fit a NOTE's four sides, and red is close to the accent color.
- **One generic color, mapped on each NOTE:** the same color would mean different things in different places.
- **Any engine on any part:** a drone on PLUCK's voices would make the load hard to predict.
- **Gliding between MODAL's materials:** everything in between is out of tune.

## Consequences

- Patch format v12. Older patches get the new macros at their defaults, LOUDNESS pulses become TIMBRE, and PLUCK sounds different.
- TONE, DRONE and PERCUSSION keep their old sounds, with simple HARMO and MORPH controls for now.
- Pulses of two colors that reach one TURN on the same tick still collide, and one is lost.
- The audio costs about 23% more than before the pulse colors on the Mac (`stress`: 80 to 99 µs per 512-frame block).
