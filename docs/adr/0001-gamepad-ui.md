# ADR 0001: Gamepad UI — full-screen grid, popups, single buttons, light theme

- **Status:** Revision 2 accepted (2026-11-29). Its button mapping, port markers, and rotation details were superseded on 2026-11-30 by the current [PRD](../SPORE-PRD.md) and [glossary](../../GLOSSARY.md). Owner validation on the Brick is pending.
- **Date:** 2026-11-29 (rev 1 and rev 2)
- **Supersedes:** PRD §5 input table, chord rules and presentation paragraphs
- **Scope:** on-device screen only. The tick contract (PRD §3, §4) is unchanged; §8 lists two small engine additions.

## Context

The first on-device harness (M1) failed the owner's first look on the Brick:

1. **Text is too small.** It rendered at 512×384 logical, scaled ×2 to the 1024×768 panel. The 5×7 font at ×1 was 14 physical px tall. The panel is 3.2" at ~400 ppi, so that's under 1 mm.
2. **The grid is too small.** 26 px logical cells took only ~80% of the width, and a side panel and HUD took the rest, all the time.
3. **Too many chords.** L2+D-pad, L2+B, L2+R2, R2+L1/R1, hold A + D-pad and hold MENU were hard to discover and easy to fumble.
4. **Too dark.** Near-black backgrounds with dim green were unreadable in normal light.

Owner review of revision 1 (screenshots) found:

5. **The mapping still felt wrong.**
   - B erased in one press, which is too easy to do by accident.
   - Placing an operator didn't show the choice first.
   - Rotation had one button and only turned one way.
6. **The red pulse squares are bad.**
   - They're small (18 px) and red reads as "error".
   - They hide under operator icons.
   - They show neither direction nor value.
   - They jump a whole cell 8 times a second, so they read as flicker, not motion.

## Decision

### 1. The grid is the screen

- Render at the native **1024×768**, 1:1.
- The world stays **16×12** with **64 px cells**, filling the panel edge to edge. This settles the PRD's 16×12 vs 20×14 question.
- **Minimal grid, no lines:** a tiny muted dot (4 px, `f_low`) centres each empty cell, and a small cross marks the beat points, every 4th cell in both directions. Both full lines and beat-only lines were tried and dropped.
- Nothing is permanently drawn over the grid. Every other surface can be dismissed.

### 2. Input rules

Any mapping change has to respect these rules. If a change breaks one, amend this ADR first.

1. **On the grid, each button has one verb.** No two-button chords for edits. Holding is allowed where it reads naturally: D-pad and L1/R1 repeat, and holding Y makes the D-pad jump.
2. **The frequent actions take at most 2 presses:** place the same operator again, change a value, rotate, start a move, inject, play/stop, undo.
3. **Destructive actions are never a single press.** Erase takes 3 presses (B → down → A). Load, reset and exit need A twice. Everything you do on the grid can be undone with L2.
4. **Inside any popup, dialog or mode, B goes back.** The D-pad navigates and A confirms. This is the NextUI convention, so it's already in the owner's thumbs.
5. **When a button means something different in a mode, the screen says so.** Modes draw an accent frame round the screen and show a one-line hint.
6. **Popups open next to the cursor**, so the grid position stays in view. Only the main menu is centred.

### 3. Mapping (rev 2)

On the grid, with nothing open:

| Button | Empty cell | Occupied cell |
|---|---|---|
| D-pad | Move the cursor (repeats on hold) | same |
| **A** | **Operator popup**, opening on the last operator used. A places it, so placing the same operator again is A, A. | **Edit dialog:** value, octave and PULSE (OUTPUT), ELSE (GATE), change type |
| **B** | — | **Action popup:** **MOVE** (preselected) and **ERASE**. Moving is B, A; erasing is B, ↓, A. |
| **X** | — | Rotate **clockwise** |
| **Y** (hold) + D-pad | Jump the cursor **4 cells** (one beat, see below) | same |
| L1 / R1 | — | Primary value −/+. Repeats after 350 ms and goes ×5 after 1 s; TURN has no value. A large toast shows the value. |
| L2 | Undo (one level) | same |
| R2 | **Aim mode** while playing | same |
| START | Play/stop. Stopping silences all notes. | same |
| SELECT | Show/hide the info strip | same |
| MENU | Main menu | same |

Rotation details:
- X is the only rotate button. Any direction is at most 3 presses away.
- TURN turns its arrow, which is both its mounting and its output.
- FORK and GATE turn with their branch; the branch side (R/L) is a setting.
- OUTPUT doesn't rotate, since it takes data from every side; the toast says so.

Modes:
- **Move:** the D-pad moves the ghost, A drops (only on an empty cell; dropping on the source cancels), B cancels.
- **Aim:** four accent arrows appear round the cursor. Each D-pad press injects a value-0 pulse that way. B or R2 leaves; stopping playback also ends it.

**Why jump 4, not 5.** A pulse moves one cell per tick, and a tick is a 16th note, so 4 cells is one beat. The grid gets a slightly stronger line every 4 cells, so a jump lands on a beat line and you can read distance as time. The 16×12 world is exactly 4×3 beat blocks. A jump stops at the world edge.

Removed since rev 1: B as one-press erase, Y as the picker, the Rotate/Move/Delete rows in the edit dialog, and the startup toast's reference to the picker.

### 4. Surfaces

| Surface | Opens with | Size and position | Content |
|---|---|---|---|
| **Operator popup** | A on an empty cell | 5×3 grid of 64 px icon tiles plus the selected name (×4); beside the cursor | The 13 operators: routing and time, then values, then thinning and sound |
| **Action popup** | B on an occupied cell | 2 rows of 64 px; beside the cursor | MOVE, ERASE |
| **Edit dialog** | A on an occupied cell | Beside the cursor, or centred if it doesn't fit | Type and ports; value; octave and PULSE PASS/KEEP (OUTPUT); ELSE R/L (GATE); change type, which opens the operator popup |
| **Main menu** | MENU | Centred | Tempo, gate, root, scale, theme (PAPER / SUN / NIGHT / VOLT), load, reset, panic, controls, exit |
| **Info strip** | SELECT | Two lines, 96 px, at the bottom or top | Play state, BPM, key, gate, MIDI status, drops; then the cursor cell's authored and live values |
| **Toast** | automatic | One line | Confirmation of the last action, for 1.5 s |

- **Beside the cursor** means to the right of the cursor cell, or to the left when there isn't room. It's vertically aligned with the cursor and clamped to the screen. A popup never covers the cursor cell.
- Toasts and the info strip never cover the cursor: they sit at the bottom and flip to the top when the cursor is in rows 8–11.
- Dialogs dim the grid to 60% and the simulation keeps running. Popups don't dim it.
- Every row is ≥ 64 px tall.

### 5. Type sizes

There's one bitmap font, 5×7, drawn at integer scales with nearest-neighbor. Physical sizes assume ~400 ppi.

| Tier | Scale | Cap height | Physical | Used for |
|---|---|---|---|---|
| Title | ×6 | 42 px | ~2.7 mm | Dialog titles, value toast |
| Body | ×4 | 28 px | ~1.8 mm | Rows, toasts, info strip. **Minimum for any sentence.** |
| Cell | ×3 | 21 px | ~1.3 mm | Numbers inside cells, and 3-character pulse values |

Operator glyphs are 12×12 icons drawn at ×4 (48 px, centered in the 64 px cell and popup tile), on the same 4 px grid as the font and dither, with a 2-pixel (8 px) stroke. Symbols stay upright; TURN points to its output, FORK and GATE turn with their mounting and mirror for an L branch. GATE is a switch lever, CHANCE a question mark, DELAY an hourglass; OUTPUT in KEEP mode stands the note on a floor bar.

### 6. Pulses and activity (rev 2, revised after device runs)

The aim is to show **what is flowing**, with as little on screen as possible and no strobe.

1. **A pulse fills its whole cell, with no gap,** in the theme's signal hue (`f_med`), and shows its **value** in `f_inv`: ×4 for up to 2 characters, ×3 for 3. Values from −99 to 999 show exactly; larger ones show `99+` or `-99`. The hue sets pulses apart from the neutral operators (`f_high`) without competing with the accent.
2. **No glide and no fades.** Pulses step one cell per tick, exactly as the engine moves them.
3. **Dithered trail, the only transition.** Cells a pulse held 1, 2 and 3 ticks ago get the same signal hue as an ordered (Bayer) dither at 50%, 25% and 12%. The dither uses **4 px blocks aligned to the screen**, the same size as one pixel of the ×4 font and icons. Neighbouring cells therefore join into one continuous texture, and a pulse reads as a solid shape dissolving backwards. Against strobing, the dither halves the brightness jump, and a vacated cell drops to 50% instead of to empty.
4. **Clean background under activity.** Cell dots aren't drawn under a pulse or its trail. Operator cells get no trail.
5. **Operators are never covered or inverted.** A pulse inside an operator cell isn't drawn, and neither is a trail on one. Operators keep their icon.
6. **Note flash.** When an OUTPUT sends a note, its icon and **note name** (e.g. `D4`) turn accent (`b_inv`) for 250 ms, with no fill.
7. **Control consumed.** The control-port box fills with the accent, and the icon turns accent for about one tick (at least 150 ms).

Tried and dropped on the device:
- **Gliding 44 px chips with a 3-cell dithered trail:** crowded with many pulses, and the glide didn't read well.
- **Inverting an operator on every pulse it handles:** at 8 ticks per second a busy row strobes.
- **A one-cell solid trail:** with sources firing every 2 ticks, rows read as solid bars.
- **Pulses fading in and out (40 ms / 150 ms) on top of the dither:** two transitions at once looked muddy. Inset pulses with 3 px dither dots left visible seams between cells.
- **Pulses in the operator colour (`b_high`):** pulses and operators competed for attention.

### 7. Palettes: 9 slots used as pairs (rev 2)

This follows the same principle as ORCA's theming. A palette is **9 named slots**, and every on-screen element is a **(background, foreground) pair** drawn from them. No feature gets a colour of its own, so all new UI has to use the existing pairs.

| Slot | Meaning |
|---|---|
| `background` | Screen background |
| `f_high` | Strong foreground: operator icons, text, cursor |
| `f_med` | **Signal hue**: pulses, their dithered trail and routes; secondary text in dialogs |
| `f_low` | Low foreground: cell dots, beat crosses, move ghost |
| `f_inv` | Foreground on `b_high`, `f_med` (pulse value) and `b_inv` surfaces |
| `b_high` | Strong surface: selected rows and tiles, toasts |
| `b_med` | Medium surface: unselected tile frames |
| `b_low` | Low surface: dialog and popup background |
| `b_inv` | **Accent**: note flash, control consumed, mode frame, aim arrows, faults |

Pairs (background / foreground):

| Pair | Used for |
|---|---|
| `background` / `f_high` | Operators, cursor |
| `background` / `f_low` | Cell dots, beat crosses |
| `f_med` / `f_inv` | Pulse and its value; the trail is `f_med` dithered on `background` |
| `b_low` / `f_high` | Dialog rows |
| `b_high` / `f_inv` | Selected row or tile, toast |
| `b_inv` / `f_inv` | Fault toast (`!` prefix) |
| `background` / `b_inv` | OUTPUT note flash, control consumed, mode frame, aim arrows |

The accent (`b_inv`) means **sound or attention**. It's never used for structure or decoration, so it stays rare and readable.

Contrast rules, checked for every palette:

| Pair | Minimum |
|---|---|
| `f_high` on `background` and `b_low` | 7:1 |
| `f_inv` on `b_high` | 7:1 |
| `f_med` on `background` and `b_low` | 4.5:1 |
| `f_inv` on `f_med` (pulse value) | 4.5:1 |
| `f_inv` on `b_inv` | 4.5:1 |
| `b_inv` on `background` and `b_low` | 3:1 (frames and fills) |
| `f_low` on `background` | ≥ 1.8:1 (visible structure, not text) |

Four curated palettes ship, two light and two dark, after ORCA's approach: a strong neutral base for operators and text, plus two vivid hues. `f_med` is the **signal hue** (pulses, trails and routes), and `b_inv` is a contrasting **accent** for sound and attention, so a moving pulse and a sounding note never look alike. You pick one under **THEME** in the main menu, and the choice is saved in `spore.cfg`. There are no user theme files.

| Slot | **PAPER** (light, default) | **SUN** (light, daylight) | **NIGHT** (dark) | **VOLT** (dark) |
|---|---|---|---|---|
| `background` | `#F2EDE1` | `#FFFFFF` | `#0F1115` | `#15122A` |
| `f_high` | `#141414` | `#000000` | `#F2F2EC` | `#EEEAFF` |
| `f_med` | `#C02F17` vermilion | `#007F5A` emerald | `#3FE0B5` mint | `#FF5CA8` pink |
| `f_low` | `#B3A992` | `#A9A9A9` | `#40464F` | `#48416E` |
| `f_inv` | `#F2EDE1` | `#FFFFFF` | `#0F1115` | `#15122A` |
| `b_high` | `#141414` | `#000000` | `#F2F2EC` | `#EEEAFF` |
| `b_med` | `#DCD5C6` | `#E2E2E2` | `#2A2E36` | `#2E2950` |
| `b_low` | `#FBF8F1` | `#F4F4F4` | `#1A1D23` | `#1F1B3A` |
| `b_inv` | `#1C4FD6` cobalt | `#D10F78` magenta | `#FF8B3D` orange | `#D4FF3B` lime |

Measured (PAPER, SUN, NIGHT, VOLT): `f_high`/`background` is 15.8, 21.0, 16.8 and 15.5; `f_med`/`background` is 4.9, 5.0, 11.3 and 6.4; `f_inv`/`f_med` (pulse value) is 4.9, 5.0, 11.3 and 6.4; `f_inv`/`b_inv` is 5.7, 5.2, 8.1 and 15.8; `f_low`/`background` is 2.0, 2.4, 2.0 and 2.0.

Shape still carries meaning; colour only reinforces it:
- Output is a dotted route, shown for the cursor's operator (every operator while Y is held). It ends in a plug in the gap before the target: solid for data, split for a value input. A route that feeds nothing is dimmer and has no plug. Route marks stay in empty cells and icon margins, never on an icon.
- TURN's icon is its output; it keeps it while Y is held.
- A pulse's direction shows from its trail.

### Mock (PAPER, a pulse heading east, OUTPUT playing)

```
  +     ·     ·     ·     +      + beat point (every 4th cell)   · cell dot
  ◉▐    ░     ▒    ███          ▒ ░ dithered trail, fading     ███ pulse with its value
              ·    █5█    ♪D4   ♪ OUTPUT in accent, showing its note
```

## Alternatives considered

- **Keep 512×384 ×2 and enlarge text.** Rejected: it halves the resolution and the type tiers become too coarse.
- **Larger cells with scrolling.** Rejected: the PRD forbids scrolling in the POC, and a hidden part of the world breaks a spatial instrument.
- **TTF font via SDL_ttf.** Deferred: integer-scaled bitmap text is crisp and adds no dependency.
- **Chords plus on-screen hints.** Rejected: hints cost space and chords stay hard to perform.
- **B grabs and drops directly on the grid.** Rejected: it breaks rule 4, because B would mean "move" on the grid and "back" in popups. The action popup keeps B consistently a menu key while a move is still only B, A.
- **SELECT, or the first row of the A dialog, as erase.** Rejected: SELECT is an odd place for a destructive action. A, A on an occupied cell would collide with A, A meaning "place the same operator again" on an empty cell.
- **Y as anticlockwise rotation.** Dropped: it saves at most 2 presses on a rare action, while fast navigation saves many presses on the most frequent one.
- **Y toggles a fast-cursor mode instead of being held.** Rejected: easy to forget you're in it. Holding is the standard "run" gesture on gamepads.
- **D-pad repeat that accelerates on long holds.** Kept as well (rev 1 behaviour) but not enough alone: it overshoots, and it lands nowhere in particular.
- **Jump 5 cells.** Rejected in favour of 4, which matches beats and divides the 16×12 grid.
- **Y as duplicate or move.** Not chosen; duplicate could come back later as a row in the B popup.
- **Whole cell inverts for every pulse.** Rejected as the *pulse* display: at 8 ticks/s a busy area strobes, and it shows neither direction nor value. Kept as the *operator working* signal (§6.4).
- **Pulse shown as an arrow without its value.** Rejected: values are the point of a dataflow instrument.

## Consequences

- `src/gui.cpp` changes:
  - new popups beside the cursor;
  - B action popup;
  - X/Y rotation;
  - full-cell grey pulses with a screen-aligned 4 px dithered trail;
  - a dot grid instead of lines;
  - the 9-slot palettes.
- One small engine addition, both outside the deterministic trace hash, so `7e0e9b2ddd4839bc` stays:
  1. `Runtime` records the last tick an operator handled a pulse, and the last note an OUTPUT sent, for §6.4–6.5.
- PRD §5 and the README button tables get updated once rev 2 is accepted.
- Every change is reviewed from desktop screenshots (`SPORE_KEYS`, `SPORE_SCREENSHOT`, `SPORE_THEME`) in all four palettes before it ships.

## Validation

Accepted when the owner, holding the Brick at normal distance in ordinary room light, confirms:

1. They can read text, cell values, pulses and port markers in PAPER and SUN without squinting.
2. They can follow a pulse's path and value by eye without the screen feeling busy, and see which OUTPUT just played.
3. They can do place, edit, rotate, jump, move, erase, undo, inject and play/stop without looking anything up and without pressing two buttons at once.
4. Every overlay can be dismissed, leaving the bare grid.

## Settled questions

1. Aim mode stays armed until B or R2; stopping playback ends it.
2. Undo is one level (L2).
3. Four curated 9-slot palettes ship (PAPER, SUN, NIGHT, VOLT). No separate accent setting and no user theme files: the owner prefers well-made fixed palettes.

## Rev 2 decisions

1. B on an empty cell does nothing for now. Later it may zoom out to the world map.
2. CHANGE TYPE keeps the value when the new type has a parameter and the value is in its range.
3. The inverted "working" flash lasts at least 120 ms.
4. A tap of Y alone does nothing.

## Future: larger worlds and world map (not decided)

The owner's mid-term goal is a larger grid. This ADR keeps 64 px cells as the legibility floor, so a bigger world means the view **scrolls**. That needs a PRD amendment, because PRD §5 forbids scrolling in the POC. The likely shape:

- **Camera follows the cursor.** It keeps a 2-cell margin and moves in whole cells, with no smooth scrolling of the grid itself.
- **Navigation.** Y-jump and the beat lines (§3) already scale to a larger world, which is part of why they're chosen now.
- **Overview.** A zoomed-out map, e.g. 32 px cells showing 32×24, as a dismissible overlay. It's read-only and A jumps the camera there.
- **Off-screen pulses.** An edge marker shows where off-screen pulses and note flashes are happening, so activity outside the view isn't lost.
- **Cost.**
  - The engine is already size-generic (`World(w, h)`), and the save format stores dimensions (PRD §6).
  - Performance stays bounded by the 256-pulse cap.
  - The main costs are rendering and navigation.

## Implementation notes

- An unmapped gamepad button shows a toast with its raw number and is logged to `debug.log`.
- `SPORE_KEYS="B,DOWN"` presses buttons at startup, `SPORE_SCREENSHOT=out.bmp` saves a frame, and `SPORE_THEME=night` (or `paper`, `sun`, `volt`) forces a palette.
