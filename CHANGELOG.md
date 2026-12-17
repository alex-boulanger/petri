# Changelog

Notable changes to Petri. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow [Semantic Versioning](https://semver.org/). The current version is in [`VERSION`](VERSION).

## Unreleased

## [0.2.0] - 2026-12-17

The first public beta. Patches you make now should keep opening in later versions, but they may sound a little different.

### Added

- A ready-made download, `Petri-0.2.0.zip`, and the MIT licence.

- Four equal tracks that can each use any engine: FM, STRING, MODAL, CHORD or NOISE. CHORD plays whole chords in the scale from one NOTE, and NOISE is wind, rain and ticks ([ADR 0011](docs/adr/0011-tracks-and-engines.md)). New demos `chord` and `noise`. Patch format v15.
- CYCLE, SPLASH and SORT give pulses colors in turn, at random, or send one color aside. BEAT fills evenly spread pulses and makes the rest outlines. Four demos show them. Patch format v14.
- Six pulse colors, and settings that listen to them: every block's menu lists all its settings, and X gives one a color, so pulses of that color change it ([ADR 0010](docs/adr/0010-settings-listen-to-colors.md)). Patch format v13. Older CONTROLs now react to green pulses only.
- NOTE has its own PITCH, TIMBRE, MORPH, HARMO, DECAY and FILTER, or uses its track's.
- Pulse colors: by default a pulse changes a note's pitch (green), timbre (purple), morph (blue), harmo (yellow), decay (red) or filter (pink). Filled pulses play; outlines only set the sound for the next notes. NOTE takes all of them from any side, and routes are drawn in the color they carry ([ADR 0008](docs/adr/0008-pulse-colors.md)).
- Two new engines, STRING and MODAL, replace the old inharmonic pluck. Every track has HARMO, TIMBRE and MORPH knobs, which CONTROL can move ([ADR 0009](docs/adr/0009-engines-and-macros.md)).
- Notches mark the sides where a pulse changes a block's number, and the new number flashes when it does.
- PAINT, an operator that changes the color of pulses. A pulse into its side picks the color.
- New demos: `rhythm`, `morph`, `harmo`, `paint` and `warp`. `meet` and `switch` are reworked, and `drunk` is gone.
- Two themes, SUN (light, default) and NIGHT (dark). PAPER and VOLT are gone.
- MENU → NEW PATCH starts an empty patch. It asks again only if the current one isn't saved.
- Eight save slots in MENU → PATCHES, shown as small maps, with the demos on a second tab. It replaces LOAD ([ADR 0006](docs/adr/0006-save-slots.md)).
- A long, modulated plate reverb with DECAY (0.5–20 s, FREEZE at 100) and TONE; a delay with PING-PONG, STEREO and TAPE modes, tempo-synced TIME, TONE, LEVEL and runaway-safe FEEDBACK. All of them are CONTROL targets ([ADR 0005](docs/adr/0005-effects-and-mixer-pages.md)). Patch format v9.
- Solo (X) on the MIX and SOUND pages.
- DRUNK, a random walk with a STEP parameter and a SPAN setting, and the `drunk` machine ([ADR 0004](docs/adr/0004-drunk-and-grouped-popup.md)). Patch format v8.
- The operator popup groups operators in labelled rows by use (MAKE, ROUTE, SHAPE, TIME, SOUND) and describes the highlighted one.
- SOURCE's EMITS value (−127 to 127), a per-operator SIDE setting where NUDGE adds incoming values instead of replacing them, and Aim mode values: L1/R1 set the injected value, and holding the D-pad injects every tick ([ADR 0003](docs/adr/0003-nudge-emit-aim.md)). Patch format v7.
- MEET and SWITCH, the first operators that let pulses act on each other ([ADR 0002](docs/adr/0002-pulse-interaction-operators.md)). MEET combines pulses arriving on the same tick (SUM, MAX, MIN or DIFF) and, with NEED 2, fires only on coincidences. SWITCH routes forward or to its branch, and any pulse on its value input flips it. The operator popup becomes 6×3, and patch format v6 stores both.
- CHORD operator for scale-based triads and open voicings, plus the `chords` factory patch. Patch format v5 stores chord voicing.
- The Brick’s volume buttons show the current device volume in a temporary overlay.
- A continuous 64×48 map with a live overview, a scrolling 16×12 close-up, and the `crossing` factory patch. Older patches keep their coordinates in the upper-left.
- Standalone audio with four shared synth parts, a stereo tempo delay and room reverb, and the `ambient` factory patch.
- Four-part mixer with pan, live low-pass filters, master level and pages for presets and shared effects.


- Three operators. GATE sends a pulse forward when its value is at least the threshold, otherwise to its R/L branch; the opposite side sets the threshold. CHANCE passes N% of pulses. DELAY holds pulses 1–16 ticks and makes odd-length loops possible. The operator popup grows to three rows, and the new `echo` reference machine uses DELAY and CHANCE.

### Changed

- Spore is now called **Petri**. `make ship` renames the folder on the Brick and keeps your patches.
- Every value is now one character, 0–9 then A–Z, in operators, pulses and the mixer. Arithmetic wraps past Z instead of going negative or saturating, PITCH climbs from the NOTE's octave, and 0 counts as 1 for counts and lengths. Older patches are converted but may play differently; the original autosave is kept beside it, e.g. as `world.json.v9`.
- The README now introduces Petri to players. A new [guide](docs/GUIDE.md) covers a first patch, the buttons, mixing and saving, and the technical sections moved to [Developing Petri](docs/DEVELOPING.md).
- MIX, SOUND and FX are separate MENU entries. MIX and SOUND show a column per part with bars, flash a part's name when it plays, and use the same buttons everywhere: L1/R1 change page, L2/R2 choose the part (or the FX setting), Up/Down the row, Left/Right the value, A mutes, X solos. THEME, INFO STRIP and CONTROLS move to MENU → SETTINGS.
- The CHORD block is gone: pick the CHORD engine for a NOTE's track. The TONE, PLUCK, DRONE and PERCUSSION parts are gone too. Old patches open with the closest engines, but drones and drums sound different, and chords no longer go out over MIDI.
- PAINT keeps pulses filled or outlined as they were; its TRIG can still force either. Saved PAINTs keep their setting.
- The block list splits SHAPE into MATH and COLOR.
- CONTROL gives each knob of a delay, reverb or track its own color, instead of moving one target.
- The cursor is black or white, and a playing note inverts: the accent color would clash with the pulse colors.
- The terminal version picks a setting with `;` and `:`, then changes it with `[ ]` and its color with `'`.
- The output stage is linear up to −3 dBFS and only rounds off peaks; before, every sample was slightly compressed. MASTER is now OUTPUT on the FX page.
- CONTROL's destination cycles DELAY, REVERB and the four parts instead of SHARED FX and the parts.
- `stress` is back in the load list, for audio profiling on the Brick.
- The MENU load list is now `first`, `meet` and `switch`. `first` replaces `pulse` as the patch for a fresh install. The former reference machines remain as engine test fixtures only.
- B opens the live map overview. The overview moves four cells per D-pad press, with Y for fine movement. Erase is in the operator edit menu.
- NOTE replaces OUTPUT and adds part routing and per-block length. Patch format v3 migrates v1/v2 worlds and preserves their MIDI routing. `gui --midi` selects the external output.
- CONTROL extends the FX operator to automate part levels, pan, filters and sends. Patch format v4 keeps older FX targets and stereo balances when loading.


- A on an occupied cell opens its edit menu. X rotates directional operators, and FORK's branch is edited as a parameter.
- Operators accept data from behind their mounting. Operators with live parameters accept value pulses from either perpendicular side. Incoming pulses at the front are discarded.
- Operators show where their output goes instead of an edge dash: with the cursor on an operator, a dotted route crosses empty cells to the first operator or the grid edge and ends in a plug before the target, solid for data and split for a value input. Routes that feed nothing (grid edge, a target's front, a side without value input, SOURCE's rear) are dimmer and have no plug. Holding Y shows every route. Route marks stay out of the icons. Added a shared [glossary](GLOSSARY.md).
- Reworked the palettes after ORCA's theming: neutral operators, a vivid signal hue for pulses, trails and routes, and a contrasting accent for notes and attention. PAPER (vermilion/cobalt) and SUN (emerald/magenta) are light; NIGHT (mint/orange) and the new VOLT (pink/lime on indigo) are dark.
- The grid shows larger icons without permanent operator values. Holding Y reveals centered live values, including during Y+D-pad jumps. COUNT now has an editable, modulatable wrap limit of 1–128; older COUNT saves migrate to the default limit.
- The Brick's center button now stops and resets playback; the right button plays or pauses. The info strip toggle moved into MENU, replacing the redundant RESET WORLD row.
- Redrew all operator icons as 12×12 pixel art on the same 4 px grid as the font and dither, with one 2-pixel stroke weight: SOURCE as an emitter ring, FORK as a forward arrow with a smaller branch arrow, EVERY as three held hits and a passing fourth, RANDOM as a die, OUTPUT as an eighth note. Symbols stay upright when rotated; TURN's arrow shows its heading and FORK turns with its mounting and mirrors for its L branch. The aim arrows use the same arrow shape.
- TURN takes data from every side except its arrow and always sends it out through the arrow. It has no value or value inputs anymore; X turns the arrow. OUTPUT takes data from every side and has no direction; its new PULSE option passes each pulse on in its own heading (PASS, the default) or keeps it (KEEP, drawn with a floor bar). Saves move to format 2; older saves load, with TURN's heading becoming its arrow. The `selfmod` machine now moves a GATE threshold instead of a TURN heading.
- The 4 px pulse dither now fades across one cell behind each pulse. The cursor uses the palette accent. Pulse numbers use the same size rule as Y-revealed operator values. Play, Pause, Stop and title-case value popins share the large font and bottom position; entering an operator cell shows its value.

### Fixed

- A zero-value pulse into SOURCE’s side port selects a period of one tick.

## 0.1.0 - 2026-11-29

First playable build on the TrimUI Brick: you can place operators on a grid, watch pulses carry numbers through them, and hear the result over MIDI.

### Added

- **Engine:** a deterministic 16×12 grid simulation with ten operators: SOURCE, TURN, FORK, ADD, MULT, MOD, COUNT, EVERY, RANDOM and OUTPUT. Pulses carry saturating integers, operators can be modulated through a control port, and the same patch replays identically on the Mac and the Brick.
- **MIDI out:**
  - Notes play on a timing thread separate from drawing, one tick per 16th note.
  - A late tick plays nothing rather than a burst, and notes are released cleanly on stop, reconnect and panic.
  - Transports: the Mac bridge over the bottom USB-C (CoreMIDI source "Petri Brick"), USB MIDI devices on the rear port (ALSA), and CoreMIDI on the desktop.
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
  - `make mirror` shows Petri's screen live in a Mac window.
  - `make screenshot` saves a PNG of the Brick's screen.
  - `make run-mac-bridge` starts the MIDI bridge.
  - The terminal harness (`petri jam`) and deterministic note traces (`petri trace`) remain for debugging.
- **Versioning:** the `VERSION` file, with the git commit added to untagged builds. `petri --version`, MENU → CONTROLS and `debug.log` all show it.
- **Docs:** the PRD (v0.5) and ADR 0001 for the gamepad UI.

### Removed

- The GEN-BRICK proof of concept: its sequencer, worker, UI and tests. Only its MIDI transport code and the Mac bridge carry over.
