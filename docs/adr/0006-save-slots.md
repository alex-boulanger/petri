# ADR 0006: Save slots

- **Status:** Accepted and implemented (2026-12-14). Owner validation on the Brick is pending.
- **Scope:** the PATCHES dialog and its files. The patch format stays at v9.

## Context

There was one autosaved patch, and MENU → LOAD replaced it with a demo. Anything worth keeping could be lost in two presses. [ADR 0007](0007-one-scale-four-values.md) will also change the patch format.

## Decision

- **Eight slots**, stored next to the autosave: `world.json` → `world.slot1.json` … `world.slot8.json`. They use the same format, validation and atomic write. Autosave still holds the current patch; editing never changes a slot.
- **MENU → PATCHES** replaces LOAD, with two tabs switched by L1/R1: SLOTS and DEMOS (the former load list).
- **A picture instead of a name.** Typing on a gamepad is slow, so each tile shows the patch's blocks, cropped and enlarged: sources in the signal colour, sounds in the accent. The slot holding exactly the current patch is marked in the accent colour.
- **A** loads, **X** saves, **Y** erases. The second press is asked for only when something would be lost:
  - loading, when the current patch is not empty and matches no slot or demo;
  - saving over a slot that holds something else;
  - erasing.
- **MENU → NEW PATCH** starts an empty patch with default settings, under the same rule as loading (added after the first version).
- **Unreadable slots** show DAMAGED. They can't be loaded, and the file stays until it is overwritten or erased.

## Consequences

- Slot files are read when the dialog opens and written outside the engine lock, so the timing thread never waits for the card.
- `make ship` pushes only the program files, so it leaves the slots alone.
- Loading still stops playback. Switching patches in time with the music is not covered.
