# ADR 0003: NUDGE modulation, SOURCE emit value, aim with a value

- **Status:** Accepted and implemented (2026-12-11). Owner validation by ear and on the Brick is pending.
- **Date:** 2026-12-11
- **Builds on:** [ADR 0002](0002-pulse-interaction-operators.md), roadmap items B (SET / NUDGE), C (SOURCE emit value) and E (aim with a value)
- **Scope:** two authored cell settings, one field on injected pulses, and the Aim mode controls. No new operators. Existing patches produce the same trace.

## Context

ADR 0002 traced the flat feel to a short list of causes. Three of them can be fixed without adding operators, and each fix makes the existing operators more useful:

1. **Modulation can only overwrite.** A value input replaces the live value, so nothing drifts or accumulates without extra arithmetic cells.
2. **SOURCE always emits 0.** Almost every patch starts with an ADD to get a usable value, and a raw SOURCE wired to a value input selects the top of the range (the 0 → max wrap).
3. **Injected pulses are always 0 and fire once per press.** Aim mode starts a pulse but can't play anything.

## Decision

### 1. NUDGE: a value input that adds

Every operator with a value input except SWITCH gets an authored **SIDE** setting, `SET` (default, today's behaviour) or `NUDGE`.

- `SET`: live value = `control_map(op, v)`, unchanged.
- `NUDGE`: live value = `min + mod(live + v − min, max − min + 1)`. The sum wraps into the parameter's range like SET does, but without SET's "0 means the bottom of the range" rule for SOURCE. A nudge of 0 changes nothing.
- COUNT keeps its counter below the new live limit, as it does for SET.
- Stop and reset restore the authored value; pause and panic keep the live one. This is the same rule as every live value.
- SWITCH is excluded: its value input already toggles (ADR 0002 §2).
- The tick contract is unchanged: NUDGE applies in step 3 with the other value inputs, so several arrivals on one tick add up in N/E/S/W order.

**Why wrap, not clamp:** a NUDGE loop then cycles through the range forever (a slowly rising DELAY or a rotating threshold) instead of sticking at a limit. Clamping would make a NUDGE input go quiet after a few hits.

### 2. SOURCE emit value

SOURCE gets an authored **EMITS** value, −127…127, default 0. Every pulse it emits carries that value. Its side inputs still set the period, and the parameter row is relabelled **PERIOD** in the edit dialog so the two don't get confused.

The same range as ADD keeps one mental model: "a number you can add" and "a number a SOURCE starts with" are the same size.

This also makes NUDGE useful straight away: a SOURCE emitting 1 into a NUDGE input raises a value by one every period, with no ADD in between.

### 3. Aim with a value

- In Aim mode, **L1/R1** set the value of injected pulses, −127…127, with the usual repeat and ×5 acceleration. A toast shows `AIM n  L1 R1 VALUE  B DONE`, and so does the hint line.
- **Holding a D-pad direction** injects once per tick at the current tempo, after the usual first-repeat delay. Aim mode becomes a way to play directly: point at a NOTE and hold.
- The value lives in the GUI only: it isn't saved, and it is kept between Aim sessions until the app exits.
- In the engine, `Edit` gets a `pulse` field carried by Inject. The tick contract already treats injections as tick-indexed edits, so traces stay deterministic.

### 4. Save format

`format_version` 7. SOURCE cells store `emit`, and cells with a nudgeable value input store `nudge`. Both are required from version 7 on. Version 6 and older files load with `emit` 0 and `SET`.

## Alternatives considered

- **NUDGE as a global world setting.** Rejected: mixing SET and NUDGE in one patch is the interesting part.
- **A separate NUDGE port** (one side sets, the other adds). Rejected: it changes the port model and costs one side of every operator. One per-cell setting keeps the grid readable.
- **NUDGE clamps to the range.** Rejected; see §1.
- **SOURCE emit modulatable through a value input.** Deferred: both sides already set the period, and changing that breaks every existing patch. NUDGE on a downstream ADD covers it.
- **Aim value set with the D-pad, firing with A.** Rejected: aiming is directional, and the D-pad would then do two jobs in one mode.
- **Hold-to-repeat at the D-pad's 90 ms rate.** Rejected: injections faster than a tick collide and are dropped. One per tick matches what the grid can carry.

## Consequences

- `src/sim.*`: `Cell::emit`, `Cell::nudge`, `Edit::Emit`, `Edit::Nudge`, `Edit::pulse`, `nudge_map`, `nudgeable`.
- `src/world_io.*`: format 7.
- `src/gui.cpp`: EMITS and SIDE rows in the edit dialog, PERIOD label, `NUDGE` and `EMITS n` in the info strip, Aim value and per-tick repeat.
- `src/tui.cpp`: `m` toggles SET/NUDGE, `p`/`P` lower/raise SOURCE's emitted value.
- No visible icon change for NUDGE yet: the info strip and edit dialog show it. Revisit if it proves hard to tell SET and NUDGE apart on the grid.

## Validation

Engine (`make test`): NUDGE wrap arithmetic; a SOURCE emitting 1 into a NUDGE ADD rises by one per hit and resets on Stop; SET holds; a 0 nudge does nothing; COUNT's counter stays under its limit; which operators accept NUDGE; SOURCE emit and its clamp; an injected value reaches a NOTE; format 7 round trip, format 6 defaults, and rejection of missing or out-of-range fields. The golden replay hash is unchanged.

Owner:
1. Build a patch where a NUDGE input makes a line rise, or a threshold drift, over a minute without further edits.
2. Hold the D-pad in Aim mode with a value pointed at a NOTE, and play something on purpose.
