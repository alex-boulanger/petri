# Petri — Product Requirements Document

**Version:** 0.5 · First playable POC  
**Target:** TrimUI Brick / NextUI · MIDI-first  
**Status:** Implementation proposal; hardware and musical gates require owner validation. See §9 for the amendment log.  
**Name:** Petri is an internal working title only. Choose and check a distinct public name before release (MYCELIUM is a candidate, not a cleared name).

## 1. Product and validation goal

Petri is a gamepad-native spatial dataflow instrument. Build musical machines by placing operators on a grid; moving pulses carry integer values, interact with operators and produce MIDI. Machines can reconfigure other machines while playing.

Closest prior art: [Arcologies](https://northern-information.github.io/arcologies-docs/) (stationary cells, moving signals, ports). [ORCA](https://github.com/hundredrabbits/Orca) and [Teletype](https://monome.org/docs/teletype/) inspire arithmetic and composable control. Petri's proposed distinction is integer-valued moving pulses, spatial arithmetic and live parameter modulation on an inexpensive gamepad handheld. The POC is a dataflow instrument, not an artificial-life simulation.

**Core loop:** place → connect through space → listen → perturb → refine. No typing, tracks, piano roll or synth editor.

**Success:** a musician can make a five-minute jam they would want to record, without a keyboard or constant parameter/menu navigation. Validate musical usefulness by listening, not merely by passing engine tests.

## 2. Scope and hardware gate

- One fixed grid (provisional 16 × 12); editable during playback; internal 40–200 BPM clock, one tick per sixteenth note.
- Ten operators, feedback, parameter modulation, manual injection, one starter world, one save slot, move and one-step undo.
- MIDI OUT, channels 1–16, major/minor/major pentatonic/minor pentatonic, global tonic, global gate length, configurable output octave; optional MIDI Clock OUT. No instrument roles hardcoded.
- Desktop: real MIDI output through CoreMIDI on macOS (reuse the CoreMIDI code in `scripts/mac-midi-bridge.c`; ALSA on Linux only if needed), plus a mock sink for tests. No requirement to support every desktop OS; no new MIDI library dependency.

**Brick transports:** two supported backends behind one interface.

- **USB host (standalone target):** top/rear USB-C HOST port, class-compliant USB MIDI device, ALSA RawMIDI. Budget conservatively for at most 500 mA of USB data-mode power; verify actual host power and the connected device's rated demand. Use a self-powered synth or a compliant powered hub for higher draw. Never assume a bus-powered synth will work. Not yet verified with a real MIDI device.
- **Mac bridge (verified):** bottom USB-C to a Mac; ADB `forward tcp:19876`; the Brick writes raw MIDI bytes to localhost TCP and `mac-midi-bridge` exposes a CoreMIDI source. Verified on hardware in the GEN-BRICK POC (Note On/Off and CC cleanup received). Requires the Mac helper running; this transport is for development and laptop-attached play, not standalone use.

USB gadget/device MIDI on the bottom port is out of scope (the kernel has `CONFIG_USB_CONFIGFS_F_MIDI` disabled).

M0 probe Pak extends the existing `--midi-list`/`--midi-test` commands and must log NextUI/kernel version, USB enumeration (if `lsusb` exists), `/proc/asound/cards`, `/dev/snd/midiC*`, `lsmod | grep snd_usb` (if available), ALSA RawMIDI open/write results and errors. Built-in drivers may not appear in `lsmod`. Include an explicit user-triggered, low-velocity Note On/Off test, panic and display/input diagnostic. Write a readable report to a documented SD-card path. The owner runs it on the actual Brick and confirms the audible result; the agent cannot substitute a simulated pass.

**Failure policy:** if USB host MIDI fails, check cable, power, enumeration, permissions and existing userspace/kernel support. Do not change kernel or OS. Continue on desktop and the Mac bridge; block only the standalone USB-host acceptance item. If failure persists, stop and request a product decision. No internal synth, and no network stack beyond the existing localhost TCP bridge client.

**Out of scope:** USB gadget, MIDI IN/clock IN, musical CC modulation (safety CCs excepted), internal audio, moving/reproducing operators, procedural levels, campaign, multiworld browser, Ableton/modular templates and direct CV.

## 3. World semantics

A pulse has a cell, cardinal heading and signed 16-bit integer value. Empty cells pass pulses unchanged. Each tick moves pulses one cell; leaving the grid destroys them. No edge wrapping. Use wider arithmetic intermediates and saturate to −32768…32767. Define `mod(x,n) = x - n*floor(x/n)` for positive n, including negative x.

An operator has authored settings and separate runtime state. Mounting orientation is N/E/S/W (0/1/2/3); default E. Data enters from behind the mounting and normally leaves in its direction. The front-facing side discards incoming pulses. Both perpendicular sides consume pulses as live parameter values on SOURCE, ADD, MULT, MOD, COUNT, EVERY, RANDOM, CHANCE and DELAY; GATE has one value input, the side opposite its branch. FORK has no value inputs and discards side arrivals. Two operators break the rear-inlet rule. TURN's arrow is its mounting and its only output; the other three sides are all data inputs, and when several arrive in one tick the last in N/E/S/W order wins. OUTPUT has no mounting: data enters from every side, and its PULSE option either passes each pulse on in its own heading (PASS, default) or absorbs it (KEEP); X does not rotate it. Empty cells pass pulses from every direction. FORK sends a second output to its selected branch; GATE sends a pulse forward when its value is at least the threshold, otherwise to its branch. Value arrivals are resolved before data, in N/E/S/W order so the last simultaneous value wins. Modulation never changes mounting or the authored parameter. SOURCE discards data arrivals; EVERY destroys non-passing hits. The icon flashes accent when a value pulse is consumed. See the [glossary](../GLOSSARY.md) for terms.

| Glyph | Operator | Data behavior | Primary parameter (default) |
|---|---|---|---|
| S | SOURCE | Discard incoming data; emit value 0 in mounting direction when `tick % period == 0` | Period 1–64 (4) |
| > | TURN | Send data from any side but the arrow out through the arrow | None; the arrow is the mounting |
| Y | FORK | Duplicate forward and to the right of mounting, or left if branch mode is L | Branch R/L (R), manual only |
| + | ADD | Add parameter to input | −127…127 (1) |
| * | MULT | Multiply input by parameter | −16…16 (2) |
| % | MOD | Nonnegative modulo of input | Divisor 1–128 (7) |
| # | COUNT | Replace input with counter, then increment; wrap at the live limit | Limit 1–128 (128); counter starts 0 |
| / | EVERY | Pass unchanged on Nth, 2Nth, etc. hit | N 1–64 (4) |
| R | RANDOM | Replace input with uniform integer in [0,N−1] | N 1–128 (4) |
| O | OUTPUT | Request MIDI note; pass input on in its own heading, or keep it | Channel 1–16 (1), manual only; PULSE PASS/KEEP (PASS) |
| = | GATE | Forward if value ≥ threshold, else to the right of mounting, or left if ELSE is L | Threshold 0–128 (4); ELSE R/L (R), manual only |
| ? | CHANCE | Pass unchanged with probability N% (one PRNG draw per hit) | N 0–100 (50) |
| ~ | DELAY | Hold N ticks, then emit forward; first in, first out, at most one release per tick | Ticks 1–16 (2) |

SOURCE, ADD, MULT, MOD, COUNT, EVERY, RANDOM, GATE, CHANCE and DELAY are modulatable. Control input v maps to `min + mod(v-min,max-min+1)` (in-range values remain unchanged; zero wraps to the maximum for positive-only ranges, so a raw SOURCE pulse sets e.g. period 64; the inspector shows the resulting value). Manual edits clamp. COUNT keeps its counter within the live limit; arithmetic saturates; use MOD for periodic arithmetic. EVERY has a hit counter initially 0; increment before testing divisibility; retain count when N changes (use unsigned 64-bit count). SOURCE uses global phase, including the tick on which a new period takes effect. Tick 0 emits immediately when playing starts. DELAY releases before accepting, so it holds at most 16 pulses; a pulse is due `param` ticks after arrival, or one tick after the previous held pulse if that is later. Held pulses are pulses: panic clears them. Saves are `format_version` 2, which adds each cell's `option`; version 1 files load with TURN's old heading as its mounting.

**Odd loops:** cardinal-only closed paths have even lengths. DELAY, added after the M1 listening decision, makes 5-, 7- or 9-step feedback loops possible.

### Deterministic tick contract

1. Apply queued player edits in input order, including injections. Injected pulses join the initial pulse set at the cursor with value 0 and chosen heading; they move on this tick without processing the origin cell.
2. Move existing pulses to adjacent cells. Discard off-grid arrivals. Step 5 leaves existing pulses unique per cell/heading, so only injections can collide on arrival: an injection that reaches the same cell/incoming side as an existing pulse or an earlier injection is discarded. Rejected arrivals have no state or RNG effects.
3. In row-major cell order (top-to-bottom, left-to-right), process both perpendicular value-input arrivals in N/E/S/W arrival-side order; last wins. Complete all live value updates before processing data.
4. Process only rear data arrivals, updating counters and RNG and collecting note requests. Discard other operator arrivals. FORK emits forward before branch. Then emit due SOURCE pulses in row-major order. All outgoing pulses stay at the current cell until next tick.
5. Keep at most 256 outgoing pulses by row-major cell order then N/E/S/W heading. Dropped outgoing pulses do not roll back operator state, RNG or note requests. Show overflow/dropped-event status. Deduplicate/cap MIDI requests as below.
6. Publish immutable render snapshot and increment tick. No drawing or MIDI device access inside the simulation.

Use a specified PRNG (xorshift32, shifts 13/17/5 on uint32, nonzero seed, rejection sampling for unbiased bounded integers, capped at 32 attempts and then falling back to plain modulo so work stays bounded). One world PRNG is consumed in processing order, so an edit elsewhere in the layout can change a RANDOM's sequence; this is accepted. Same authored world, seed and tick-indexed actions must produce identical events on host and Brick. Bound work and queues; feedback is intentional, never an excuse for unbounded processing.

## 4. MIDI and transport

OUTPUT maps integer degrees into a three-octave window relative to its base octave: with L scale degrees, `d = mod(value + L, 3*L) - L`; note = tonic MIDI pitch at base octave + `12*floor(d/L)` + scale[mod(d,L)]. C4 = MIDI 60; C major degree −1 = B3. Output octave 2–6, default 4. Root C–B; default C minor. Scales: major and natural minor (L = 7), major and minor pentatonic (L = 5). Do not clamp accumulating degrees to MIDI 127; mapping remains musical and cyclic.

Fixed velocity 100. Gate is a global world setting, 10–200% of a tick in 10% steps, default 50%; it applies to notes requested after the change. Keep velocity and gate centralized; no per-operator velocity/gate and no gate modulation in POC. Deduplicate identical channel/pitch requests within each tick (first wins), then cap at **8 Note Ons per tick**, in request order. Different pitches may overlap; if already active, send its Note Off before retrigger. Never drop required Note Offs to meet the cap. Bound queues, prioritize cleanup over new notes, stop on transport write failure. At high event density, DIN serialization can still introduce audible timing spread; do not promise sample accuracy.

**Layering:** a transport backend (USB host ALSA, Mac bridge, desktop CoreMIDI, mock) only opens, writes bytes and reports connection/write failure. A MIDI scheduler above it owns timestamps, active-note tracking, Note Off scheduling, bounded queues with cleanup priority, clock output and all-16-channel CC120/123 cleanup.

Optional Clock OUT sends F8 at 24 PPQN (six clocks per simulation tick), FA on fresh start, FB on resume and FC on pause/stop. Use the same monotonic scheduler; no clock while stopped. Keep clock out disabled by default. No clock input or DAW synchronization claims.

- **Play/Pause (right button / START):** pause silences active notes and freezes simulation state, tick, counters and PRNG. Resume continues at the next unprocessed tick, no catch-up. Pending injection discarded on pause.
- **Stop (center button / SELECT):** apply queued authored edits, discard injections, silence notes, clear pulses, restore authored parameters, and reset tick/counters/PRNG to the saved seed. The layout stays; the next Play starts at tick 0. Stop works in every dialog and mode.
- **Panic (L2+R2):** immediate stop, cancel pending events/edits, clear pulses and send tracked Note Offs plus CC120/123 on all 16 channels of the selected output. Preserve layout, runtime parameters, counters, PRNG and tick. Explicit START required to resume. Panic wins over other button actions, in any menu.
- **Exit/disconnect/suspend:** stop, clear pulses and cancel notes/clock; attempt cleanup if connected. On connect/reconnect or application startup, send CC120/123 on all channels before enabling playback. Never auto-resume after a fault or suspend. Use dedicated MIDI destination; panic affects all its channels.

Handle available OS lifecycle hooks and SIGTERM/SIGINT using safe shutdown signaling. No guarantee of Note Off on unplug, SIGKILL or sudden power loss; receiving synth may ignore cleanup CCs. Document manual synth/interface panic or reset as fallback. Verify recovery on reconnect/next launch rather than promising impossible cleanup.

## 5. Gamepad and presentation

The layout, type sizes and themes were established by [ADR 0001](adr/0001-gamepad-ui.md). Current controls are:

| Input | Action |
|---|---|
| D-pad | Cursor/menu navigation; repeat on hold |
| Hold Y | Replace operator icons with centered live values and show every operator's route; TURN keeps its arrow |
| Hold Y + D-pad | Keep values visible and jump the cursor to the next beat line (every 4 cells) |
| A | Empty cell: operator popup (last used preselected; A places). Occupied cell: edit dialog with MOVE preselected, then value, octave (OUTPUT), PULSE (OUTPUT) or ELSE (GATE), change type |
| B | Occupied cell: ERASE confirmation menu. Back in every popup, dialog and mode |
| X | Rotate clockwise (OUTPUT has no direction; FORK branch is edited with L1/R1) |
| L1/R1 | Primary value −/+; repeat after 350 ms, ×5 steps after 1 s (TURN has none) |
| L2 | Undo (one level) |
| R2 | Aim mode: each D-pad press injects a value-0 pulse that way while playing; B/R2 leave |
| Right button / START | Play/pause; pause silences notes but keeps the current tick and pulses |
| Center button / SELECT | Stop; silence notes and reset playback to tick 0 |
| Left button / MENU | Main menu: tempo, gate, root, scale, theme, info strip, load, panic, controls, exit |

No two-button chords for edits. Erase takes B, A. Move takes A, A on an occupied cell. Move and Aim are explicit modes with an accent frame; B always leaves. Edits are atomic at tick boundaries; while paused they apply immediately. Move retains authored settings and resets the moved operator's runtime state; undo restores previous authored cells and resets their runtime state, without replaying or restoring pulses. Manual parameter edits start from the displayed runtime value and write both authored and runtime values. A held repeat is one undo step. Load and exit need A twice; loading stops playback. Tempo applies at the next tick boundary, scale/root/gate at the next note; already-sent notes keep their scheduled Note Off.

**Presentation:** native 1024 × 768; the 16 × 12 grid fills the screen with 64 px cells (this settles the 16 × 12 vs 20 × 14 question). Everything else is a dismissible dialog, toast or info strip. Integer-scaled 5×7 bitmap text: 28 px minimum for sentences; pulse and Y-revealed values use the same size rule. Two curated palettes, one light (SUN, default) and one dark (NIGHT), used as background/foreground pairs: neutral operators, a signal hue for pulses, trails and routes, and a contrasting accent reserved for sound and attention. A pulse fills its cell in the signal hue with its centered value and steps once per tick. One previous empty cell keeps a 4 px Bayer dither that fades away from the pulse and narrows toward its center, rotated with the pulse's travel direction. Operators are never inverted; an OUTPUT playing a note turns accent with the note name unless Y is held. No grid lines: a dot per cell, a cross every 4 cells. Instead of a mounting mark, the cursor's operator shows its route: 4 px dots across empty cells to the first operator or the grid edge, ending in a plug in the gap before the target (solid for data, split for a value input); routes that feed nothing are dimmer. Route marks never enter an operator's icon. Holding Y shows every operator's route. TURN's arrow indicates its live output heading. Y reveals all live values, including while Y+D-pad jumps. Large Play, Pause, Stop and title-case value popins appear at the bottom; entering an operator cell shows its value. No control-port markers.

## 6. Persistence and implementation

One versioned local JSON world: `format_version`, dimensions, authored cells (type, mounting, parameters, output octave), BPM, gate, root, scale and seed. Do not save MIDI device, transient pulses, counters, PRNG position or modulated runtime values. Save atomically (temporary file + rename); validate all fields and version before replacing current world. Failed load retains current world. Device/clock preference separate from world.

**Current state (v0.5):** autosave only, no named slots. The world is written to `world.json` in the Pak folder about 1 s after the last edit and on exit, from the UI thread, and restored on the next launch. A file that fails validation is renamed to `world.json.bad` and the app starts from the `pulse` machine. The palette choice lives in `petri.cfg`, separate from the world.

C++17, SDL2 bitmap renderer, ALSA RawMIDI and Mac bridge on Brick. No kernel changes. Independent deterministic simulation, monotonic absolute-deadline scheduler, backend interface for desktop/Brick/mock MIDI. Rendering never drives time.

**Reuse:** GEN-BRICK is deprecated. Reuse only its MIDI transport code (`src/midi.*`: ALSA RawMIDI enumeration/open/write, bridge client, `--midi-list`/`--midi-test`) and `scripts/mac-midi-bridge.c`, refactored behind the backend interface. Its sequencer, worker, UI, tests and Pak layout are not carried over; reuse the `tg5040` toolchain pin and Makefile targets only after checking them.

**Missed deadlines:** if the scheduler misses a tick deadline, still simulate the tick (determinism) but drop its Note Ons, keep all Note Offs, resync to the next absolute deadline, count the miss and show it in the HUD. Never burst queued notes. Pause with an error only on sustained lag (provisionally more than 4 misses in 2 s). Save, load and log I/O never run on the scheduler thread; saving during playback is allowed. Keep code small; avoid general-purpose game engine or visual programming framework.

## 7. Milestones and acceptance

| Gate | Deliverable and exit criteria |
|---|---|
| M0 — Hardware + readability | Reproducible desktop/ARM64 build, probe Pak (extending existing MIDI commands), button/lifecycle diagnostics, static UI mockups. Owner confirms MIDI Note On/Off on each transport tried and legibility; report each transport separately. |
| M1 — Audible mechanics | Headless engine, ten operators, real desktop MIDI sink and thin keyboard/gamepad test harness. Audition reference machines and tune rules by ear; no polished UI required. The directional port model is recorded above. Owner plays a five-minute jam and explicitly approves or requests changes before M2. |
| M2 — First playable | Complete controller editor, inspector, live modulation, move/undo/injection, save/load, panic, MIDI scheduler and starter world. Use on Brick with a real synth through either transport. |
| M3 — Reliability | Hardware performance and fault tests on each transport used, standalone USB-host MIDI with a class-compliant device, optional Clock OUT integration, clean Pak deployment and docs. Owner signs off. |

**Gate status at v0.3:** M0 Mac-bridge MIDI PASS (GEN-BRICK POC); M0 USB-host MIDI NOT RUN (only a dongle tested: no endpoint); M0 legibility NOT RUN; M1–M3 NOT RUN.

M0 and M1 may proceed in parallel while awaiting physical results; no claim of Brick readiness or full UI build before both gates pass. Ship probe, logs, test instructions and a concise decision record. A coding agent must report `PASS`, `FAIL`, or `NOT RUN` for each gate; never invent physical results. Any change to the execution contract requires an explicit PRD amendment and updated tests.

### Reference machines (also executable fixtures)

- **Pulse:** SOURCE → OUTPUT. Period and path distance predict note timing.
- **Melody:** SOURCE → COUNT → MOD 7 → OUTPUT; verify ascending scale, repeat and negative degree mapping.
- **Self-modulation:** SOURCE → COUNT 8 → GATE 4 data input; a slow SOURCE → RANDOM 8 feeds GATE's value input, so the threshold moves. High counts play on the forward OUTPUT, low counts branch through ADD 2 to a second OUTPUT. Verify delayed value arrival and both routes playing.
- **Echo:** SOURCE → RANDOM 7 → FORK; the branch runs DELAY 3 → CHANCE 70 → ADD 4 → OUTPUT (KEEP). Verify the dry route plays every hit and the echo about 70% of them.
- **Feedback:** rectangular closed path with TURN corners, ADD +1, MOD 7 and pass-through OUTPUT. Inject one pulse, no SOURCE in loop; verify uninterrupted, repeating pitch sequence and known even loop period for at least 120 laps.
- **Jam:** owner starts from starter world and modifies a melodic and a rhythmic branch, injects a pulse, moves/undoes an operator and uses panic without leaving the grid. Record five minutes on desktop in M1 and on Brick in M2; note musical variety, control predictability and time spent navigating. Owner must want to keep some musical material; if not, revise rules before adding features.

### Tests

- Unit/golden traces: global source phase and modulated period, EVERY hit semantics, orientation/ports, negative modulo/degrees, arithmetic bounds, PRNG, simultaneous control/data, injection arrival and outgoing collisions, overload priority, feedback, duplicate MIDI notes, pentatonic degree mapping, gate over 100% with same-pitch retrigger, bounded rejection sampling and missed-deadline policy. Verify no dropped Note Off and deterministic replay across host/target.
- UI/save: gamepad-only build of reference worlds, move/undo, repeat acceleration, panic priority, safe exit, versioned round-trip and invalid save handling.
- Hardware: 30-minute playback with live edits, normal pause/reset/exit, cable unplug mid-note then reconnect, sleep/resume, supported low-battery shutdown and NextUI termination (including forced kill). Test destructive lifecycle cases with disposable save and moderate sound level; record unsupported hooks as limitations. Verify no automatic restart, cleanup where possible, and recovery on reconnection/next launch. Confirm MIDI Clock OUT with receiving device if enabled; otherwise mark not run and leave disabled.

## 8. Reference links and implementation boundaries

- [Arcologies docs](https://northern-information.github.io/arcologies-docs/) / [source](https://github.com/northern-information/arcologies)
- [TrimUI port specifications](https://pocketgames.com.au/pages/trimui-brick-specs) and [screen review](https://www.timeextension.com/reviews/trimui-brick-a-perfectly-pocket-friendly-emulation-option)
- [OZMA](https://orumet.itch.io/ozma) and [TrimUI Brick Resources](https://github.com/sydilaxe/Trimui-Brick-Resources): useful MIDI/platform precedents, not proof on the owner's NextUI install.
- [NextUI](https://github.com/LoveRetro/NextUI) and [C++ template](https://github.com/stefankn/trimui-brick-cpp-template): inspect compatibility and licenses before reuse.

Do not add a synth, a network protocol beyond the existing bridge, autonomous cell motion or new operators to compensate for an unvalidated musical design. The goal is a small, playable instrument, not a complete platform.

## 9. Amendment log

**v0.3 (2026-11-29)**
- Mac ADB bridge added as a supported, verified Brick transport; USB host stays the standalone target. Failure policy no longer blocks Brick work on USB host alone.
- GEN-BRICK deprecated; only its MIDI transport layer and Mac helper are reused. Transport/scheduler layering specified. Desktop MIDI via existing CoreMIDI code, no new library.
- Global gate setting (10–200%, saved in world) and pentatonic scales added.
- Directional data and two side value inputs stated; consumed value arrivals flash the icon; 0→max value wrap documented.
- Ingress collision rule simplified to injections only; rejection sampling bounded; global-PRNG layout sensitivity accepted.
- Missed-deadline policy changed from pause to drop-and-count, with pause only on sustained lag; I/O kept off the scheduler thread.
- DELAY and control-port model made explicit M1 decisions. A on occupied cell defined. R2 acts on release. 20 × 14 mockup uses 22 px cells.
- Gate status recorded.

**v0.4 (2026-11-29)**
- §5 replaced by [ADR 0001](adr/0001-gamepad-ui.md) (rev 2: B action popup, X rotate, Y beat jump, value chips, 9-slot palettes): full-screen 1024 × 768 grid with 64 px cells, dialogs instead of permanent panels, no chords (Move and Aim modes), larger type, light theme by default. The M0 grid-size comparison is no longer needed; legibility is checked by the ADR's validation instead.

**v0.5 (2026-11-29)**
- §6: autosave and restore-on-boot implemented (format_version 1); named save/load slots deferred. Default first-launch world is the minimal `pulse` machine instead of `starter`.

**v0.6 (2026-12-11)**
- [ADR 0002](adr/0002-pulse-interaction-operators.md) adds MEET (same-tick combination of up to three data pulses) and SWITCH (a rail switch flipped by its value input). The §8 sentence against new operators no longer applies to them; further operators need their own ADR.
- §7's reference machines are superseded: the MENU load list is `first`, `meet` and `switch`, and the former machines are test fixtures in `tests/fixtures.hpp`.
- Patch format v6.

**v0.7 (2026-12-11)**
- [ADR 0003](adr/0003-nudge-emit-aim.md): SOURCE emit value, SET/NUDGE value inputs, aim with a value. §3's "emit value 0" and the injection value 0 in the tick contract become the authored or chosen value. Patch format v7.

**v0.8 (2026-12-11)**
- [ADR 0004](adr/0004-drunk-and-grouped-popup.md): DRUNK (random walk) and the operator popup grouped by use. The machine list adds `drunk`. Patch format v8.

**v0.9 (2026-12-11)**
- [ADR 0005](adr/0005-effects-and-mixer-pages.md): plate reverb with freeze, delay modes and synced time, a transparent output limiter, seven shared CONTROL targets, MIX / SOUND / FX / SETTINGS menu entries and solo. `stress` returns to the load list. Patch format v9.

**v0.10 (2026-12-14)**
- [ADR 0006](adr/0006-save-slots.md): eight save slots. MENU → PATCHES replaces LOAD. This settles §6's deferred slots.
- [ADR 0007](adr/0007-one-scale-four-values.md): one 0–Z scale for every value. This replaces §3's 16-bit signed values, saturation and parameter ranges.
- [ADR 0008](adr/0008-pulse-colors.md): one value per pulse with a color and a trig flag, PAINT, and notches.
- [ADR 0009](adr/0009-engines-and-macros.md): four pulse colors, engines with HARMO, TIMBRE and MORPH, PAINT from the side, and two themes. The machine list is now `first`, `rhythm`, `morph`, `harmo`, `paint`, `warp`, `meet`, `switch` and `stress`. Patch format v12.
- [ADR 0010](adr/0010-settings-listen-to-colors.md): six colors, and settings that listen to them. This replaces ADR 0009's fixed meanings and CONTROL's single target, and the accent color in §5. CYCLE, SPLASH, SORT and BEAT, with a demo each. Patch format v14.
- [ADR 0011](adr/0011-tracks-and-engines.md): four equal tracks that can use any engine. CHORD is an engine, NOISE replaces the drone, and the drums are gone for now. Patch format v15.
- MENU → NEW PATCH starts an empty patch.
