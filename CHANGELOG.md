# Changelog

Notable changes to Spore. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow [Semantic Versioning](https://semver.org/). The current version is in [`VERSION`](VERSION).

## Unreleased

## 0.1.0 - 2026-11-29

First playable build on the TrimUI Brick: you can place operators on a grid, watch pulses carry numbers through them, and hear the result over MIDI.

### Added

- **Engine:** a deterministic 16×12 grid simulation with ten operators: SOURCE, TURN, FORK, ADD, MULT, MOD, COUNT, EVERY, RANDOM and OUTPUT. Pulses carry saturating integers, operators can be modulated through a control port, and the same patch replays identically on the Mac and the Brick.
- **MIDI out:**
  - Notes play on a timing thread separate from drawing, one tick per 16th note.
  - A late tick plays nothing rather than a burst, and notes are released cleanly on stop, reconnect and panic.
  - Transports: the Mac bridge over the bottom USB-C (CoreMIDI source "Spore Brick"), USB MIDI devices on the rear port (ALSA), and CoreMIDI on the desktop.
- **Gamepad screen** (ADR 0001):
  - The grid fills the 1024×768 screen.
  - A popup beside the cursor places operators (A), B opens move or erase, X rotates, and holding Y with the D-pad jumps to the next beat point.
  - L1/R1 change values, L2 undoes, and R2 aims and injects pulses.
  - Tempo, gate, root, scale, theme, reference machines, reset, panic and the controls help are in the MENU.
- **Look:**
  - Three palettes: PAPER (light, default), SUN (daylight) and NIGHT (dark). Each has 9 colour slots used as background/foreground pairs, with one accent reserved for notes and attention.
  - Pulses are grey cells showing their value, with a 4 px dithered trail.
  - An OUTPUT shows the note it just played in the accent.
- **Autosave:** the patch is saved about a second after you stop editing, and on exit. It's restored on the next launch, with the first launch starting from the minimal `pulse` machine. An unreadable save file is kept as `world.json.bad` instead of being overwritten.
- **Reference machines:** `starter`, `pulse`, `melody`, `selfmod` and `feedback`, also used as test fixtures.
- **Tools on the Mac:**
  - `make gui` opens the Brick screen on the Mac.
  - `make ship` installs the Pak over ADB.
  - `make mirror` shows Spore's screen live in a Mac window.
  - `make screenshot` saves a PNG of the Brick's screen.
  - `make run-mac-bridge` starts the MIDI bridge.
  - The terminal harness (`spore jam`) and deterministic note traces (`spore trace`) remain for debugging.
- **Versioning:** the `VERSION` file, with the git commit added to untagged builds. `spore --version`, MENU → CONTROLS and `debug.log` all show it.
- **Docs:** the PRD (v0.5) and ADR 0001 for the gamepad UI.

### Removed

- The GEN-BRICK proof of concept: its sequencer, worker, UI and tests. Only its MIDI transport code and the Mac bridge carry over.
