# ADR 0002: Pulses that meet and steer — MEET, SWITCH, and an operator roadmap

- **Status:** Accepted and implemented for MEET and SWITCH (2026-12-11); owner listening validation pending. Everything under [Roadmap](#roadmap-proposed-not-decided) is proposed, not decided.
- **Date:** 2026-12-11
- **Supersedes:** the PRD §8 sentence "do not add … new operators to compensate for an unvalidated musical design", for the operators accepted here; the ADR 0001 §4 operator popup size (5×3); the reference machine list in PRD §7
- **Scope:** two new operators in the deterministic engine, their UI, save format and tests. The tick contract (PRD §3) is extended, not changed: existing patches produce the same trace.

## Context

The engine is clean, deterministic and well tested, and the owner likes playing it. It still feels flat, and that comes from the musical model, not the code:

1. **Pulses never meet.** Two pulses crossing an empty cell pass through each other (`src/sim.cpp`, `case Op::Empty`). TURN keeps only the last arrival in N/E/S/W order and drops the rest. Timing coincidences are the most interesting event in a spatial system, and here they produce nothing.
2. **Routes are fixed while playing.** Mounting and branch side are authored only. No pulse can redirect another pulse, so "machines reconfigure machines" (PRD §1) currently means only numeric parameters change, and patterns settle into one fixed cycle quickly.
3. **Modulation can only overwrite.** A value input sets the live value through `control_map`, wrapping into range. Nothing accumulates or toggles.
4. **A pulse is one int16 that means pitch or a branch choice.** Velocity is fixed at 100; length, octave, part and voicing are per cell, never data.
5. **There are few value generators.** SOURCE always emits 0, so chains start with COUNT (a ramp) or RANDOM (uniform noise).
6. **CONTROL reaches only the mix.** Root, scale, tempo, gate, brightness and decay are menu-only.
7. **Performance gestures are thin.** Injected pulses are value 0 and single-shot; L1/R1 do nothing on an empty cell.

Causes 1 and 2 are structural: no amount of parameter tuning fixes them. So the first two operators address them directly.

## Decision

Add two operators: **MEET** (pulses combine when they arrive together) and **SWITCH** (pulses steer other pulses). Both reuse the existing port model and glossary terms, need no new `Pulse` fields and no new PRNG draws, and leave existing traces unchanged.

### 1. MEET

**Role:** combines the data pulses that arrive on the same tick into one pulse.

| | |
|---|---|
| Data inputs | Every side except the front (the mounting), like TURN. A pulse arriving from the front is discarded. |
| Value inputs | None. Both perpendicular sides are data inputs, so MEET is not modulatable. |
| Output | One pulse, forward (the mounting direction). |
| Parameter | **Mode**, L1/R1, manual only: `SUM` (default), `MAX`, `MIN`, `DIFF`. Stored in `param`, 0–3. |
| Option | **NEED** `1` (default) or `2`. Toggled from the edit dialog, stored in `option`. |
| Rotate | X rotates it like any mounted operator. |

**Combine rule** for the values `v₁…vₖ` (k = 1–3) that reach its data inputs on one tick:

- `SUM` = saturate(v₁ + … + vₖ)
- `MAX` = max(vᵢ), `MIN` = min(vᵢ)
- `DIFF` = max(vᵢ) − min(vᵢ). For two pulses this is |a − b|; for one it is 0.

**NEED:** with NEED 1, any arrival emits (a lone pulse comes out under the rule, so `SUM`, `MAX` and `MIN` pass it unchanged). With NEED 2, MEET emits only when two or more data pulses arrive on the same tick, and lone pulses are consumed. NEED 2 is a coincidence detector: two SOURCEs with periods 3 and 4 into a NEED 2 MEET produce one hit every 12 ticks, where their phases line up.

**Tick contract:** step 4 processes MEET's sides in N/E/S/W order like any cell, accumulates the values, and emits once after its last side. This is the same deferred pattern TURN already uses, so outgoing headings stay unique per cell and the 256-pulse sort is unaffected. MEET has no memory between ticks: arrivals one tick apart do not meet. A DELAY in front of one inlet lines up pulses that would otherwise miss.

**Why same-tick only:** it keeps MEET stateless and the rule visible on the grid. Distance and DELAY become the tools for alignment, which is the instrument's core idea (distance is time). A hold window is listed under [Alternatives](#alternatives-considered).

### 2. SWITCH

**Role:** a rail switch. Data goes forward or to the branch, and a pulse on its value input flips it. The position persists until the next flip.

| | |
|---|---|
| Data input | The side opposite the mounting, as for every mounted operator. |
| Value input | One side: opposite the branch, exactly like GATE. |
| Output | Forward when the position is `FWD`, to the branch when it is `BRANCH`. |
| Branch | Right or left of the mounting. Set with the **ELSE R/L** option (stored in `option`), as for GATE. |
| Parameter | **Position**, `FWD` (0, default) or `BRANCH` (1). L1/R1 changes the authored and live value together, as for every parameter. |
| Rotate | X rotates the mounting; the branch turns with it. |

**Modulation:** a pulse on the value input **toggles** the live position, whatever its value. It does not go through `control_map`. The live position is runtime state like any live value: Stop and reset restore the authored position; pause and panic keep it.

**Tick contract:** the toggle happens in step 3, with the other value inputs, so a toggle and a data pulse arriving on the same tick route the data the new way. SWITCH has a single value input, so at most one toggle lands per tick.

**Why toggle, not "set by value":** SOURCE emits 0. With a parity or threshold rule, a raw SOURCE wired to the side would do nothing audible; with toggle, `SOURCE 8 → SWITCH` alternates two routes every 8 ticks with no extra cells. Routing by value already exists as GATE. Setting by value can come back as a mode once the SET/NUDGE modulation model ([Roadmap](#roadmap-proposed-not-decided) §B) is decided.

**GATE vs SWITCH:** GATE chooses per pulse, from the data value. SWITCH chooses from history: what the value input has done so far. That memory is what lets one machine restructure another.

### 3. Display

- **MEET glyph:** three short strokes converging on a filled dot at the output side. It turns with its mounting. The mode shows as a one-character label in the Cell type tier (`+`, `>` for MAX, `<` for MIN, `-` for DIFF, all already in the 5×7 font); NEED 2 adds a small bar under the dot, as NOTE KEEP does.
- **SWITCH glyph:** a Y-shaped track. The active route is drawn solid, the other one dotted, so the current position reads without holding Y. It turns with its mounting and mirrors for an L branch, like GATE and FORK. It must not reuse GATE's lever.
- A toggle flashes the icon like any consumed value arrival (ADR 0001 §6).
- Hold Y shows `FWD`/`BR` for SWITCH and the last output value for MEET.
- Edit dialog rows: MEET has Mode and NEED; SWITCH has Position and ELSE R/L.

### 4. Operator popup

> Superseded by [ADR 0004](0004-drunk-and-grouped-popup.md) §2: the popup is now grouped by use.

With 17 operators the 5×3 popup no longer fits. It becomes **6×3** (18 slots, one free), and keeps one row per role:

| Row | Operators |
|---|---|
| Routing | SOURCE, TURN, FORK, SWITCH, MEET, GATE |
| Values and time | ADD, MULT, MOD, COUNT, RANDOM, DELAY |
| Thinning and sound | EVERY, CHANCE, NOTE, CHORD, CONTROL, — |

The popup is 6 × 64 px = 384 px wide, well within the screen, and stays beside the cursor. Beyond 18 operators the popup needs category pages. That decision is deferred until the roadmap adds a fourth operator.

### 5. Reference machines are replaced

The existing reference machines (`starter`, `pulse`, `melody`, `selfmod`, `echo`, `feedback`, `ambient`, `stress`, `crossing`, `chords`) are test material for the owner only, and are all **removed**. No compatibility with them is kept.

- The behaviours they fix in tests (source phase, ascending scale, self-modulation, echo, feedback loop, stress) move into `tests/test.cpp` as worlds built inline. The tests keep their assertions; only their setup moves.
- The MENU's load list ships with new machines that show what the new operators do:
  - **`meet`**: two SOURCEs of periods 3 and 4 through COUNT and RANDOM into a `SUM` MEET (melody from coincidence), plus a NEED 2 `MAX` MEET driving percussion through COUNT 3 every 12 ticks.
  - **`switch`**: one melodic line through a SWITCH, flipped by a slow SOURCE, alternating between a high NOTE route and a low ADD route. A second SWITCH, flipped by the high route's NOTE (PASS), moves a random stream between drone and percussion: one route restructuring another.
  - **`first`**: the default first-launch world, a minimal SOURCE → NOTE, replacing `pulse`.
- PRD §7's reference machine list is superseded by this section.

### 6. Save format

- `format_version` goes from 5 to 6, so an older build rejects a patch that contains MEET or SWITCH instead of misreading it. A version 5 file that names either operator is rejected too.
- Version 6 reads older files unchanged: both operators are additions, with no new cell fields (they use `param` and `option`).
- No migration work beyond that: saves are owner-only test data.

## Alternatives considered

- **Pulses collide in empty cells.** Rejected: empty cells passing everything through is the most basic rule, and changing it would alter every existing patch. Collision is opt-in, through MEET.
- **MEET with a hold window** (it waits up to N ticks for a partner). Deferred: it needs per-cell memory and makes the rule hard to see. Same-tick plus DELAY covers it, and the window can be added later as a parameter.
- **MEET as a TURN mode.** Rejected: TURN would carry two unrelated behaviours, and its glyph is the arrow you read routes by.
- **MEET with its sides as value inputs** (back is data, sides set the combine operand). Rejected: that is ADD with a value input, which already exists. Three data inlets are the new thing.
- **SWITCH sets its position from the value's parity or a threshold.** Rejected for now; see §2.
- **A FORK option instead of a new SWITCH.** Rejected: FORK's branch is a manual parameter that never changes while playing, and duplicating is a different job from steering.
- **SPIN first** (a pulse rotates the operator in front of it). Deferred: it is the stronger form of "pulses steer pulses", but it adds runtime mountings to every cell and makes routes hard to read on screen. SWITCH proves the idea with local, visible state first.

## Consequences

- `src/sim.hpp` / `src/sim.cpp`:
  - `Op::Meet` and `Op::Switch`, appended to the enum so existing ordinal values and saves stay valid. `kOpCount` becomes 18.
  - `kInfo` entries: MEET `{has_param: true, modulatable: false, 0, 3, 0}`; SWITCH `{has_param: true, modulatable: true, 0, 1, 0}`.
  - `data_port`: MEET accepts every side but the front.
  - `value_port` and `branch_heading`: SWITCH behaves like GATE.
  - Step 3: SWITCH toggles `rt.param` instead of calling `control_map`.
  - Step 4: MEET accumulates its arrivals and emits once after its last side; SWITCH emits forward or to the branch from `rt.param`.
  - `Edit::Option` accepts MEET (NEED) and SWITCH (ELSE).
- `src/world_io.cpp`: `format_version` 6, reading 1–6.
- `src/gui.cpp`: two glyphs, a 6×3 palette, edit dialog rows, Y-hold labels, info strip text.
- `src/machines.cpp`: replaced by `first`, `meet` and `switch` (§5).
- `tests/test.cpp`: fixtures moved inline. The golden trace hash for the moved fixtures must stay identical, which is the regression proof that the change is additive.
- `GLOSSARY.md`: both operators, MEET's three data inputs, SWITCH's position as a live value, and **toggle** as the second kind of modulation.
- PRD: amendment log entry v0.6 pointing here; §7's machine list and the §8 sentence on new operators are superseded.
- README: the operator overview and the machine names.

## Validation

Engine (`make test`):

1. MEET: each mode with one, two and three arrivals; saturation on `SUM`; `DIFF` of a single pulse is 0; NEED 2 consumes lone pulses and emits on coincidence; front arrivals are discarded; one outgoing pulse per tick.
2. SWITCH: a toggle and a data pulse on the same tick route the data the new way; Stop and reset restore the authored position, pause and panic keep the live one; ELSE L moves both the branch and the value input; a pulse on the branch side is discarded.
3. Determinism: identical traces on host and Brick for `meet` and `switch`; unchanged trace hashes for the moved fixtures.
4. Save: version 6 round-trips both operators; a version 5 file containing them is rejected; a version 7 file is rejected.

Musical (owner, by ear, as PRD §1 requires):

5. Starting from an empty grid, the owner builds a patch where a coincidence (MEET NEED 2) or a flip (SWITCH) changes the music audibly, without reading docs.
6. The owner plays a five-minute jam with both operators and wants to keep some of it. If not, revise these rules before starting the roadmap.

## Roadmap (proposed, not decided)

Each item needs its own ADR, or a revision of this one, before it is built. They are grouped by the cause in [Context](#context) they address.

### A. Pulses that interact (cause 1)

- **LATCH** (sample and hold): a side pulse stores its value silently; each data pulse leaves carrying the stored value. One stream gives rhythm and another gives pitch. Possible today with ADD 0 and a value input, but the ±127 wrap makes that obscure.

### B. Routing driven by data (causes 2 and 3)

- **ROUTE:** output heading = mounting + (value mod 4). Feeding it RANDOM or COUNT scatters notes across several NOTE cells.
- **SPIN:** a data pulse rotates the cell in front of it by value × 90°. Runtime-only; Stop restores authored mountings. Rotations apply at the end of the tick so the result doesn't depend on processing order.
- **WARP** (portal, channel 1–8): a pulse entering WARP k exits at the next WARP k in row-major order. Distant regions of the 64×48 map talk without long wires.
- **BOUNCE:** sends a pulse back the way it came, for ping-pong loops of any length. Companion world setting **EDGE**: ABSORB (today), WRAP (a torus, with 64- and 48-tick cycles) or BOUNCE.
- **SET / NUDGE modulation mode per cell** (done, [ADR 0003](0003-nudge-emit-aim.md)): NUDGE adds the value to the live value instead of replacing it, so drift and accumulation need no extra cells. One option bit and one branch in step 3.

### C. Memory and generators (cause 5)

- **DRUNK** (done, [ADR 0004](0004-drunk-and-grouped-popup.md)): output = previous output ± random(0..N), within a range. Melodic contour instead of uniform noise.
- **STEP:** an 8-value table edited in the dialog; each data pulse outputs the next entry, a value input sets the position.
- **SHIFT:** outputs the value received N hits ago. A LOCK % option replaces recycled values with random ones, so a loop through SHIFT becomes a slowly mutating melody.
- **EUCLID:** passes k of every n hits in a Euclidean pattern; a value input sets k.
- **SOURCE emit value** (done, ADR 0003): SOURCE emits an authored value instead of always 0, removing the ADD most patches start with.

### D. Time and expression (causes 4 and 6)

- **RATCHET:** emits N copies on N consecutive ticks, stepping the value +0, +1 or +2 per copy: rolls, trills, strummed arpeggios.
- **ACCENT and pulse energy:** a new `Pulse` byte (0–100). ACCENT sets it; NOTE uses it as MIDI velocity and internal gain. A world option "energy decays per cell" makes distance mean quieter. Changes `Pulse` and `trace_hash`.
- **KEY:** a data pulse transposes the world by scale degrees; Stop restores. A slow loop into KEY becomes a chord progression every part follows.
- **More CONTROL targets:** part brightness and decay, and a WORLD group (root, scale, gate, swing, tempo nudge).

### E. Performance (cause 7)

- **Aim with a value** (done, ADR 0003): in Aim mode, L1/R1 set the injected value; holding the D-pad repeats every tick.
- **Gesture loop:** record injections for 1–4 bars and replay them. Injections are already tick-indexed edits, so this fits the deterministic queue.
- **MUTATE / EVOLVE:** nudge the parameters of the cell or 4×4 block under the cursor by ±1–2 using a separate seeded generator, undoable in one step. EVOLVE, a world setting, mutates one operator every N bars.
- **Empty-cell L1/R1 as a global transpose macro.**

Suggested order after MEET and SWITCH: DRUNK, RATCHET, ACCENT with energy, and aim with a value. Each tackles a different cause, and none breaks the port model.
