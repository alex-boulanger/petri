# SPORE — Product Requirements Document

**Version:** 0.2 · First playable POC  
**Target:** TrimUI Brick / NextUI · MIDI-first  
**Status:** Implementation proposal; hardware and musical gates require owner validation.  
**Name:** SPORE is an internal working title only. Choose and check a distinct public name before release (MYCELIUM is a candidate, not a cleared name).

## 1. Product and validation goal

SPORE is a gamepad-native spatial dataflow instrument. Build musical machines by placing operators on a grid; moving pulses carry integer values, interact with operators and produce MIDI. Machines can reconfigure other machines while playing.

Closest prior art: [Arcologies](https://northern-information.github.io/arcologies-docs/) (stationary cells, moving signals, ports). [ORCA](https://github.com/hundredrabbits/Orca) and [Teletype](https://monome.org/docs/teletype/) inspire arithmetic and composable control. SPORE's proposed distinction is integer-valued moving pulses, spatial arithmetic and live parameter modulation on an inexpensive gamepad handheld. The POC is a dataflow instrument, not an artificial-life simulation.

**Core loop:** place → connect through space → listen → perturb → refine. No typing, tracks, piano roll or synth editor.

**Success:** a musician can make a five-minute jam they would want to record, without a keyboard or constant parameter/menu navigation. Validate musical usefulness by listening, not merely by passing engine tests.

## 2. Scope and hardware gate

- One fixed grid (provisional 16 × 12); editable during playback; internal 40–200 BPM clock, one tick per sixteenth note.
- Ten operators, feedback, parameter modulation, manual injection, one starter world, one save slot, move and one-step undo.
- USB MIDI OUT, channels 1–16, major/minor, global tonic, configurable output octave; optional MIDI Clock OUT. No instrument roles hardcoded.
- Desktop: real MIDI output (ALSA on Linux, CoreMIDI on macOS if that is the owner's development host; use a small existing library such as RtMidi where appropriate), plus a mock sink for tests. No requirement to support every desktop OS.

**Brick connection:** use the top/rear USB-C HOST port and a class-compliant USB MIDI device. The bottom charging/OTG port and USB gadget/device mode are out of scope. Budget conservatively for at most 500 mA of USB data-mode power; verify actual host power and the connected device's rated demand. Use a self-powered synth or a compliant powered hub for higher draw. Never assume a bus-powered synth will work.

M0 probe Pak must log NextUI/kernel version, USB enumeration (if `lsusb` exists), `/proc/asound/cards`, `/dev/snd/midiC*`, `lsmod | grep snd_usb` (if available), ALSA RawMIDI open/write results and errors. Built-in drivers may not appear in `lsmod`. Include an explicit user-triggered, low-velocity Note On/Off test, panic and display/input diagnostic. Write a readable report to a documented SD-card path. The owner runs it on the actual Brick and confirms the audible result; the agent cannot substitute a simulated pass.

**Failure policy:** if host MIDI fails, check cable, power, enumeration, permissions and existing userspace/kernel support. Do not change kernel or OS. Continue desktop musical experiments, but block the Brick MIDI milestone. If failure persists, stop and request a product decision; a network MIDI bridge is the preferred next experiment, not an automatic dependency. No internal synth or network stack in this POC.

**Out of scope:** USB gadget, MIDI IN/clock IN, musical CC modulation (safety CCs excepted), internal audio, moving/reproducing operators, procedural levels, campaign, multiworld browser, Ableton/modular templates and direct CV.

## 3. World semantics

A pulse has a cell, cardinal heading and signed 16-bit integer value. Empty cells pass pulses unchanged. Each tick moves pulses one cell; leaving the grid destroys them. No edge wrapping. Use wider arithmetic intermediates and saturate to −32768…32767. Define `mod(x,n) = x - n*floor(x/n)` for positive n, including negative x.

An operator has authored settings and separate runtime state. Mounting orientation is N/E/S/W (0/1/2/3); default E. For modulatable operators, the control port is the side to the left of mounting (N for E). Arrival side means the side of the cell the pulse enters, not its travel heading. An arrival on the control side is consumed and updates the primary runtime parameter; all other arrivals are data. Manual mounting rotation changes the control port. Modulation never changes mounting. Empty cells, COUNT, FORK and OUTPUT have no control port.

| Glyph | Operator | Data behavior | Primary parameter (default) |
|---|---|---|---|
| S | SOURCE | Discard incoming data; emit value 0 in mounting direction when `tick % period == 0` | Period 1–64 (4) |
| > | TURN | Redirect to absolute runtime heading | Heading 0–3 (E) |
| Y | FORK | Duplicate forward and to the right of incoming heading, or left if branch mode is L | Branch R/L (R), manual only |
| + | ADD | Add parameter to input | −127…127 (1) |
| * | MULT | Multiply input by parameter | −16…16 (2) |
| % | MOD | Nonnegative modulo of input | Divisor 1–128 (7) |
| # | COUNT | Replace input with counter, then increment; 32767 wraps to 0 | None; counter starts 0 |
| / | EVERY | Pass unchanged on Nth, 2Nth, etc. hit | N 1–64 (4) |
| R | RANDOM | Replace input with uniform integer in [0,N−1] | N 1–128 (4) |
| O | OUTPUT | Request MIDI note and pass input unchanged | Channel 1–16 (1), manual only |

SOURCE, TURN, ADD, MULT, MOD, EVERY and RANDOM are modulatable. Control input v maps to `min + mod(v-min,max-min+1)` (in-range values remain unchanged; zero wraps to the maximum for positive-only ranges). Manual edits clamp. COUNT wraps independently; arithmetic saturates; use MOD for periodic arithmetic. EVERY has a hit counter initially 0; increment before testing divisibility; retain count when N changes (use unsigned 64-bit count). SOURCE uses global phase, including the tick on which a new period takes effect. Tick 0 emits immediately when playing starts.

**Intentional POC constraint:** cardinal-only closed feedback paths have even lengths. Odd source periods remain available. Defer a one-tick DELAY operator unless listening tests establish it as necessary; do not silently add it.

### Deterministic tick contract

1. Apply queued player edits in input order, including injections. Injected pulses join the initial pulse set at the cursor with value 0 and chosen heading; they move on this tick without processing the origin cell.
2. Move existing pulses to adjacent cells. Discard off-grid arrivals. Resolve duplicate arrivals to the same cell/incoming side before processing (first wins, existing pulse before injection); rejected arrivals have no state or RNG effects.
3. In row-major cell order (top-to-bottom, left-to-right), process control arrivals in N/E/S/W arrival-side order; last wins. Complete all control updates before processing any data.
4. Process data in the same cell/side order, updating counters and RNG and collecting note requests. FORK emits forward before branch. Then emit due SOURCE pulses in row-major order. All outgoing pulses stay at the current cell until next tick.
5. Resolve outgoing collisions: first generated pulse per cell/heading wins. Keep at most 256 outgoing pulses by row-major cell order then N/E/S/W heading. Dropped outgoing pulses do not roll back operator state, RNG or note requests. Show overflow/dropped-event status. Deduplicate/cap MIDI requests as below.
6. Publish immutable render snapshot and increment tick. No drawing or MIDI device access inside the simulation.

Use a specified PRNG (xorshift32, shifts 13/17/5 on uint32, nonzero seed, rejection sampling for unbiased bounded integers). Same authored world, seed and tick-indexed actions must produce identical events on host and Brick. Bound work and queues; feedback is intentional, never an excuse for unbounded processing.

## 4. MIDI and transport

OUTPUT maps integer degrees into a three-octave window relative to its base octave: with L scale degrees, `d = mod(value + L, 3*L) - L`; note = tonic MIDI pitch at base octave + `12*floor(d/L)` + scale[mod(d,L)]. C4 = MIDI 60; C major degree −1 = B3. Output octave 2–6, default 4. Root C–B; default C minor. Do not clamp accumulating degrees to MIDI 127; mapping remains musical and cyclic.

Fixed velocity 100, gate 50% of the current tick initially. Keep both centralized so listening tests can justify changing them; no velocity/gate modulation UI in POC. Deduplicate identical channel/pitch requests within each tick (first wins), then cap at **8 Note Ons per tick**, in request order. Different pitches may overlap; if already active, send its Note Off before retrigger. Never drop required Note Offs to meet the cap. Bound queues, prioritize cleanup over new notes, stop on transport write failure. At high event density, DIN serialization can still introduce audible timing spread; do not promise sample accuracy.

Optional Clock OUT sends F8 at 24 PPQN (six clocks per simulation tick), FA on fresh start, FB on resume and FC on pause/stop. Use the same monotonic scheduler; no clock while stopped. Keep clock out disabled by default. No clock input or DAW synchronization claims.

- **Play/Pause (START):** pause silences active notes and freezes simulation state, tick, counters and PRNG. Resume continues at the next unprocessed tick, no catch-up. Pending injection discarded on pause.
- **Panic (L2+R2):** immediate stop, cancel pending events/edits, clear pulses and send tracked Note Offs plus CC120/123 on all 16 channels of the selected output. Preserve layout, runtime parameters, counters, PRNG and tick. Explicit START required to resume. Panic wins over other button actions, in any menu.
- **Reset (world menu, confirm):** stop and clean MIDI, clear transient state, restore authored parameters, reset tick/counters/PRNG to saved seed. Layout unchanged; next Play starts at tick 0.
- **Exit/disconnect/suspend:** stop, clear pulses and cancel notes/clock; attempt cleanup if connected. On connect/reconnect or application startup, send CC120/123 on all channels before enabling playback. Never auto-resume after a fault or suspend. Use dedicated MIDI destination; panic affects all its channels.

Handle available OS lifecycle hooks and SIGTERM/SIGINT using safe shutdown signaling. No guarantee of Note Off on unplug, SIGKILL or sudden power loss; receiving synth may ignore cleanup CCs. Document manual synth/interface panic or reset as fallback. Verify recovery on reconnect/next launch rather than promising impossible cleanup.

## 5. Gamepad and presentation

| Input | Action |
|---|---|
| D-pad | Cursor/menu navigation; repeat on hold |
| A | Place palette operator on empty cell; on occupied cell inspect/select its type |
| B | Erase; cancel in menus |
| X | Rotate mounting clockwise on SOURCE and modulatable operators; TURN also rotates authored and runtime outgoing headings +90° independently of mounting. On FORK toggle branch R/L; on COUNT/OUTPUT no action (show N/A). |
| Y | Open compact operator palette; D-pad select, A confirm, B cancel |
| L1/R1 | Edit selected primary parameter, including TURN absolute heading (wrap 0–3); initial repeat after 350 ms, accelerate from 1 to 5 steps per repeat for numeric ranges after 1 s. No action for parameterless operators. |
| L2 + D-pad | Inject value-0 pulse in chosen direction while playing; no cursor motion and no implicit facing; one injection per direction press |
| R2 | Inspect secondary settings (OUTPUT octave); on other cells show live values |
| Hold A + D-pad | Grab occupied cell, choose empty destination, release A to commit; B cancels. No overwrite. |
| L2 + B | Undo last authored grid edit (one level); no simulation rewind |
| L2 + R2 | PANIC, global priority |
| START / SELECT | Play/pause / world settings (tempo, root, scale, device, clock out, save/load/reset) |
| MENU (hold 1 s) | Clean exit to NextUI; short press does not exit |

Chord recognition suppresses constituent actions; use release/hold handling to distinguish tap A from grab. Edits are atomic at tick boundaries; while paused they apply immediately. Move retains authored settings, resets moved operator runtime state; undo restores previous authored cells and resets their runtime state, does not replay or restore pulses. Manual parameter edit starts from the displayed runtime value and writes both authored and runtime values. Group a held repeat into one undo transaction. Confirm load/reset; loading stops playback. Tempo applies at next tick boundary, scale/root at next note; already-sent notes retain their scheduled Note Off.

**Art:** pixel art, ASCII-inspired bitmap glyphs, limited phosphor palette with amber accents, hard edges, functional dithering as fading activity trails. Make mounting/control side and TURN's runtime arrow distinct by shape, not color. Show selected operator's authored/live values, last input, MIDI/transport/overflow status; never hide critical glyphs behind trails.

Logical 512 × 384, integer nearest-neighbor scale. Provisional 16 × 12 with 26 px cells, leaving 72 logical vertical pixels for HUD/inspector. M0 compares static 16 × 12 and 20 × 14 mockups on the actual display. Owner approves legibility of font, glyph, port, heading and pulse at normal holding distance before committing dimensions; prefer 16 × 12, no scrolling in POC. Store dimensions in save format.

## 6. Persistence and implementation

One versioned local JSON world: `format_version`, dimensions, authored cells (type, mounting, parameters, output octave), BPM, root, scale and seed. Do not save MIDI device, transient pulses, counters, PRNG position or modulated runtime values. Save atomically (temporary file + rename); validate all fields and version before replacing current world. Failed load retains current world. Device/clock preference separate from world.

C++17, SDL2 bitmap renderer, ALSA RawMIDI on Brick. Reuse BRICKGEN bootstrap if present; verify `tg5040` toolchain and Pak packaging. No kernel changes. Independent deterministic simulation, monotonic absolute-deadline scheduler, backend interface for desktop/Brick/mock MIDI. Rendering never drives time. If scheduler misses a full tick, pause with an error rather than bursting queued notes. Keep code small; avoid general-purpose game engine or visual programming framework.

## 7. Milestones and acceptance

| Gate | Deliverable and exit criteria |
|---|---|
| M0 — Hardware + readability | Reproducible desktop/ARM64 build, probe Pak, button/lifecycle diagnostics, static UI mockups. Owner confirms actual host MIDI Note On/Off and legibility; otherwise report blocked. |
| M1 — Audible mechanics | Headless engine, ten operators, real desktop MIDI sink and thin keyboard/gamepad test harness. Audition reference machines and tune rules by ear; no polished UI required. Owner plays a five-minute jam and explicitly approves or requests changes before M2. |
| M2 — First playable | Complete controller editor, inspector, live modulation, move/undo/injection, save/load, panic, MIDI scheduler and starter world. Use on Brick with real synth. |
| M3 — Reliability | Hardware performance and fault tests, optional Clock OUT integration, clean Pak deployment and docs. Owner signs off. |

M0 and M1 may proceed in parallel while awaiting physical results; no claim of Brick readiness or full UI build before both gates pass. Ship probe, logs, test instructions and a concise decision record. A coding agent must report `PASS`, `FAIL`, or `NOT RUN` for each gate; never invent physical results. Any change to the execution contract requires an explicit PRD amendment and updated tests.

### Reference machines (also executable fixtures)

- **Pulse:** SOURCE → OUTPUT. Period and path distance predict note timing.
- **Melody:** SOURCE → COUNT → MOD 7 → OUTPUT; verify ascending scale, repeat and negative degree mapping.
- **Self-modulation:** forked source branch → EVERY 4 → RANDOM 4 → TURN control port; main branch enters a non-control side. Verify fourth-hit behavior, delayed control arrival and routing changes while playing. Use fixed seed and non-conflicting geometry; all four routes may be used, including silent routes.
- **Feedback:** rectangular closed path with TURN corners, ADD +1, MOD 7 and pass-through OUTPUT. Inject one pulse, no SOURCE in loop; verify uninterrupted, repeating pitch sequence and known even loop period for at least 120 laps.
- **Jam:** owner starts from starter world and modifies a melodic and a rhythmic branch, injects a pulse, moves/undoes an operator and uses panic without leaving the grid. Record five minutes on desktop in M1 and on Brick in M2; note musical variety, control predictability and time spent navigating. Owner must want to keep some musical material; if not, revise rules before adding features.

### Tests

- Unit/golden traces: global source phase and modulated period, EVERY hit semantics, orientation/ports, negative modulo/degrees, arithmetic bounds, PRNG, simultaneous control/data, ingress vs outgoing collisions, overload priority, feedback and duplicate MIDI notes. Verify no dropped Note Off and deterministic replay across host/target.
- UI/save: gamepad-only build of reference worlds, move/undo, repeat acceleration, panic priority, safe exit, versioned round-trip and invalid save handling.
- Hardware: 30-minute playback with live edits, normal pause/reset/exit, cable unplug mid-note then reconnect, sleep/resume, supported low-battery shutdown and NextUI termination (including forced kill). Test destructive lifecycle cases with disposable save and moderate sound level; record unsupported hooks as limitations. Verify no automatic restart, cleanup where possible, and recovery on reconnection/next launch. Confirm MIDI Clock OUT with receiving device if enabled; otherwise mark not run and leave disabled.

## 8. Reference links and implementation boundaries

- [Arcologies docs](https://northern-information.github.io/arcologies-docs/) / [source](https://github.com/northern-information/arcologies)
- [TrimUI port specifications](https://pocketgames.com.au/pages/trimui-brick-specs) and [screen review](https://www.timeextension.com/reviews/trimui-brick-a-perfectly-pocket-friendly-emulation-option)
- [OZMA](https://orumet.itch.io/ozma) and [TrimUI Brick Resources](https://github.com/sydilaxe/Trimui-Brick-Resources): useful MIDI/platform precedents, not proof on the owner's NextUI install.
- [NextUI](https://github.com/LoveRetro/NextUI) and [C++ template](https://github.com/stefankn/trimui-brick-cpp-template): inspect compatibility and licenses before reuse.

Do not add a synth, network protocol, autonomous cell motion or new operators to compensate for an unvalidated musical design. The goal is a small, playable instrument, not a complete platform.
