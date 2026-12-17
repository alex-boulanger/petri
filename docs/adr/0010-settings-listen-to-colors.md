# ADR 0010: Settings listen to colors

- **Status:** steps 1 and 2 are implemented (2026-12-14): six colors, the settings list, the new edit menu and the painters. Step 3, the engines, is [ADR 0011](0011-tracks-and-engines.md).
- **Scope:** pulse colors, every block's settings, the edit menu, CONTROL, the themes and the patch format.
- **Amends** [ADR 0008](0008-pulse-colors.md) and [ADR 0009](0009-engines-and-macros.md).

## Context

A color used to mean one thing: purple was TIMBRE, everywhere. Two more sound settings (DECAY and FILTER) wanted colors, and blocks other than NOTE could not use colors at all. The owner wants pulses to stay generic, so that a bigger world can be built on them.

## Decision

1. **A pulse is a value, a color and a trig.** Nothing else, and a color means nothing by itself.
2. **Every block is a list of settings, and almost any setting can listen to one color.** The menu, the saved patch and pulses all use that list, whatever its length.
3. **What a pulse does when it arrives:**
   1. If settings listen to its color, it changes all of them, from any side. It is then used up, except at NOTE and CONTROL, which pass it on.
   2. Otherwise it works as before: into the back it is processed, and into a notched side it changes the main number.
4. **A filled pulse always plays the NOTE it reaches,** whatever its color.
5. **Defaults, so that nobody has to open a menu first.** NOTE listens to green for PITCH, purple TIMBRE, blue MORPH, yellow HARMO, red DECAY and pink FILTER. CONTROL has a color on its first knobs. Other blocks start with none.
6. **Sound settings on a NOTE start on TRACK,** meaning the SOUND and MIX pages decide. A NOTE only stores what differs.
7. **Numbers read as they are; lists go round.** A 3 into OCTAVE is octave 3. A value outside a setting's range wraps.
8. **CONTROL has no target.** MOVES picks DELAY, REVERB or a track, and each of its knobs has its own color.
9. **Six colors:** green, purple, blue, yellow, red and pink. There is no accent color left beside them, so the cursor is black or white and a playing note inverts.

10. **One block, one part of the pulse.** Each block changes a pulse's value, its color or its trig, and leaves the rest:

| | Set | In turn | Random | Route |
|---|---|---|---|---|
| **Value** | ADD, MULT, MOD | COUNT | RANDOM, DRUNK | GATE |
| **Color** | PAINT | CYCLE | SPLASH | SORT |
| **Trig** | PAINT's TRIG | BEAT | CHANCE, by removing pulses | |

- **PAINT's TRIG** is KEEP at first, and can be PLAYS or SILENT.
- **CYCLE** and **SPLASH** give COLORS colors, starting at FROM, in turn or at random.
- **SORT** sends one color to its side output and everything else on.
- **BEAT** fills HITS of every STEPS pulses, spread evenly with the first one filled, and makes the others outlines. HITS starts at 1, which is every Nth pulse.

In the menu, left/right change a setting and X changes its color. The selected block shows its colors as small marks, and Y shows them on every block.

## Considered and rejected

- **Six fixed inputs, the same on every block.** Simpler, but a block could never have more than six inputs, and one color could not drive two settings.
- **A LISTENS TO setting per block,** to make it ignore the other colors. A setting's own color covers the useful cases.
- **Letting ENGINE listen.** It belongs to the track, so one pulse would change every NOTE on it.
- **Sound settings on each NOTE only.** A bass made of five NOTEs would need five edits.

## Consequences

- Patch format v13, then v14 for the painters. Older NOTEs get the default colors and play as before. **An older CONTROL reacted to any color; it now listens to green only.**
- PAINT's side input goes round six colors, not four, so older patches that drive it from the side can change.
- Green and red (SUN) and green and pink (NIGHT) are close for some colorblind players. The value on each pulse and the marks' fixed order help a little; this needs a better answer.
- FILTER moved from the part to each voice, so that a NOTE can have its own. `stress` costs about 4% more audio time on the Mac (99 to 103 µs per 512-frame block).
