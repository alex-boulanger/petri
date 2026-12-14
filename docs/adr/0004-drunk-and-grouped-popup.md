# ADR 0004: DRUNK, and an operator popup grouped by use

- **Status:** Accepted and implemented (2026-12-11). Owner validation by ear and on the Brick is pending.
- **Date:** 2026-12-11
- **Supersedes:** [ADR 0002](0002-pulse-interaction-operators.md) §4 (the 6×3 popup) and its deferred "category pages" question
- **Scope:** one new operator, its save fields, a demo machine, and the operator popup's layout. The tick contract is unchanged; existing patches produce the same trace.

## Context

1. RANDOM is the only random source, and uniform noise rarely sounds like a melody. ADR 0002's roadmap put DRUNK (a random walk) first among the generators.
2. The popup was a 6×3 grid sorted loosely by role, with one free slot. DRUNK filled it, and every later operator (RATCHET, ACCENT, KEY…) would have needed pages. The owner asked for the menu to be split by use instead.

## Decision

### 1. DRUNK

**Role:** a random walk. Each data pulse moves a remembered position by a random step, and the pulse leaves carrying its own value plus the position.

| | |
|---|---|
| Data input | Behind the mounting. |
| Value inputs | Both perpendicular sides set the live **STEP** (SET or NUDGE, ADR 0003). |
| Output | Forward: incoming value + position, saturated. |
| Parameter | **STEP** N, 1–8 (default 2): each hit moves the position by a uniform random integer in −N…N. |
| Setting | **SPAN** 1–32 (default 8): the position stays within 0…SPAN−1. |

- **Edges reflect:** a step past either end bounces back (`drunk_fold`), so the walk never sticks at a wall.
- **Start:** the middle of the span, `(SPAN−1)/2`, so it can move either way. Stop and reset return it there; pause and panic keep it.
- **Riding on the input:** with a SOURCE emitting 0 the output is the bare walk. Feed it COUNT, or a SOURCE emitting a value, and the walk wanders around that line.
- **Randomness:** one draw from the world PRNG per data pulse, in processing order, like RANDOM. Same seed, same walk.
- **Storage:** the position lives in `Runtime::counter`, which only COUNT used before. SPAN is a new `Cell::span`; reducing it pulls the position inside the new span.

**Why STEP is the parameter, not SPAN:** step size is what changes the character (calm to wild), so it gets L1/R1 and the value inputs. With NUDGE and a SOURCE emitting 1 into a side, the step cycles 1→8→1 on its own; the `drunk` machine does exactly that.

### 2. Operator popup grouped by use

The popup becomes one labelled row per use. The label of the highlighted row is drawn in the signal colour, and under the grid the popup shows the operator's name plus a one-line description of what it does.

| Row | Operators | Use |
|---|---|---|
| **MAKE** | SOURCE, COUNT, RANDOM, DRUNK | Start or generate values |
| **ROUTE** | TURN, FORK, SWITCH, MEET, GATE | Decide where pulses go |
| **SHAPE** | ADD, MULT, MOD | Change values |
| **TIME** | DELAY, EVERY, CHANCE | Decide when pulses pass |
| **SOUND** | NOTE, CHORD, CONTROL | Play or change the sound |

- **Navigation:** Left/Right wrap within a row; Up/Down move between rows and keep the column when the next row is long enough, otherwise land on its last operator. A on an empty cell still opens on the last operator used.
- **Size:** 5 rows × 72 px plus two text lines, and 5 tiles plus a label column, about 520 × 488 px. It still opens beside the cursor.
- **Growth:** each row can take up to 5 operators before the popup widens. TIME and SHAPE have room for RATCHET and KEY, so no paging is needed for the roadmap.
- **Hints** are written for the popup only (`op_hint` in `src/gui.cpp`), at most 20 characters so they fit at the body size.

## Alternatives considered

- **Pages switched with L1/R1.** Rejected: hidden operators are harder to find, and the grouped layout already fits every planned operator on one screen.
- **Keep the flat grid with a hint line only.** Rejected: it doesn't scale past 18 operators and doesn't teach what each row is for.
- **DRUNK wraps at the span's ends.** Rejected: a wrap jumps from the top of the span to the bottom, which is a leap, not a walk.
- **DRUNK ignores the incoming value.** Rejected: riding on the input lets it decorate an existing line (COUNT, a chord root) instead of only replacing it.

## Consequences

- `src/sim.*`: `Op::Drunk`, `Cell::span`, `Edit::Span`, `drunk_start`, `drunk_fold`.
- `src/world_io.*`: format 8, with a required `span` on DRUNK cells.
- `src/gui.cpp`: DRUNK icon (a step plot), STEP label, SPAN row, info strip text, and the grouped popup (`kGroups`, `palette_group`, `op_hint`).
- `src/tui.cpp`: `w` places DRUNK; `,` and `.` lower and raise SPAN.
- `src/machines.cpp`: `drunk`, a pluck whose step NUDGE keeps raising and wrapping, over a slow one-step drone.

## Validation

Engine (`make test`): reflection arithmetic; each step moves at most N; the position stays in the span and visits all of it; the output is input + position; determinism; reset to the middle; SPAN clamps and pulls the position in; STEP clamps; format 8 round trip; DRUNK rejected before format 8 and SPAN above 32 rejected. The golden replay hash is unchanged.

Owner:
1. Load `drunk` and listen for the line moving from calm to wild and back.
2. Place a few operators from the new popup without reading docs: the row labels and the hint line should be enough.
