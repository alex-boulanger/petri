# Developing Petri

Building, testing, shipping and the technical details. To learn to play Petri, read the [guide](GUIDE.md).

| Document | What it's for |
|---|---|
| [Glossary](../GLOSSARY.md) | exact grid rules and the meaning of each term |
| [ADRs](adr/) | why each design decision was made |
| [PRD](PETRI-PRD.md) | the original product plan and its amendments |
| [Changelog](../CHANGELOG.md) | what changed |

## Build

Requires C++17 and Make. Docker is needed for the Brick build, and Android platform-tools for ADB. The host build uses SDL2 and uses CoreMIDI in MIDI mode on macOS.

```sh
make host        # build/host/petri
make gui         # build and open the Brick screen on the Mac
make test        # grid, synth, persistence, MIDI and timing tests
make brick       # build/brick/petri + petri-test (AArch64, NextUI tg5040 toolchain)
make pak         # build/Petri.pak/
make ship        # push build/Petri.pak to the Brick over ADB (no rebuild)
make deploy-adb  # pak + ship
make mac-bridge  # macOS CoreMIDI helper for the Brick
make mirror      # live copy of Petri's screen in a Mac window
make screenshot  # PNG of the Brick's screen right now
```

## Ship to the Brick

Connect the Brick's bottom USB-C to the Mac, then:

```sh
make pak     # once, or after code changes
make ship    # copies petri, petri-test, launch.sh to /mnt/SDCARD/Tools/tg5040/Petri.pak
```

`make ship` picks the Brick automatically when it's the only physical ADB device; emulators are ignored. With several devices attached, run `make ship ADB_SERIAL=<serial>` (find the serial with `adb devices -l`). Exit Petri on the Brick first; `make ship` refuses to overwrite it while it's running.

## Try the Brick screen on the Mac

One command builds and opens the same 1024×768 gamepad screen that runs on the Brick, so you can check the render before shipping:

```sh
make gui                    # standalone audio and your last patch (first run opens first)
make gui MOCK=1             # play the grid silently without opening audio
make gui MACHINE=meet       # start from a machine (`./build/host/petri machines` lists them)
make gui THEME=night        # palette: paper (default), sun, night, volt
```

| Key             | Brick button                                               |
| --------------- | ---------------------------------------------------------- |
| arrows          | D-pad                                                      |
| `a` `b` `x` `y` | A B X Y (hold `y` for values; add arrows to jump) |
| `q` `w`         | L1 / R1                                                    |
| `1` `2`         | L2 / R2                                                    |
| Enter           | right button: play/pause                                   |
| Tab             | center button: stop and reset playback                     |
| Esc             | MENU (exit is in the menu; or close the window)            |

Then `make pak` and `make ship` put it on the Brick.

## Mirror the Brick's screen on the Mac

Watch Petri live in a Mac window while you play on the Brick (bottom USB-C connected):

```sh
make mirror
```

Then open **Tools → Petri** on the Brick. The window waits until Petri starts, reconnects if you restart it, and shows the frame rate in its title. Esc or closing the window stops it.

- **Only Petri is mirrored,** not NextUI menus. It's an exact copy of Petri's screen, popups and menu included.
- **It runs alongside the MIDI bridge,** on its own ADB port (19877; MIDI uses 19876). Run `make run-mac-bridge` in another terminal.
- **It costs nothing when unused.** Petri only reads back frames while a viewer is connected, at most 25 per second. That happens on the drawing thread, never the MIDI timing thread.
- **With no Brick attached,** `make mirror` shows a local `make gui` instead, which is handy for testing.
- **Several ADB devices:** `make mirror ADB_SERIAL=<serial>`.

## Screenshot the Brick

Save whatever the Brick shows right now, Petri or a NextUI menu, as a PNG on the Mac:

```sh
make screenshot                   # build/screenshots/brick-<date>-<time>.png
make screenshot OUT=jam.png       # choose the file name
```

It takes about a second and needs nothing running on the Brick: it reads the screen memory over ADB. For a live view, use `make mirror`.

## Brick install, MIDI and buttons

For MIDI on Brick, run `launch.sh gui --midi` from the Pak directory. The Mac bridge takes precedence while connected.

- **Mac bridge (verified in GEN-BRICK):** bottom USB-C to the Mac. Run `make run-mac-bridge` and keep it running; it creates the CoreMIDI source `Petri Brick`. With several ADB devices, add `ADB_SERIAL=<serial>`. After a replug, restart it to restore the port forward.
- **USB host:** a class-compliant MIDI device on the rear USB-C host port (ALSA RawMIDI). Not yet verified with a real device.

Install with `make ship` (see [Ship to the Brick](#ship-to-the-brick)), or for a mounted SD card with `make deploy SD_ROOT=/path/to/card`. Then open **Tools → Petri** in NextUI. The grid fills the screen, and everything else is a dialog you can close. Your patch is autosaved (see [Patch files and old formats](#patch-files-and-old-formats)). Output goes to `debug.log`, including every raw button press.

| Button         | Action                                                                                                 |
| -------------- | ------------------------------------------------------------------------------------------------------ |
| D-pad          | move cursor (repeats on hold)                                                                          |
| hold Y         | reveal values and routes in the close-up. In the overview, move one cell at a time                     |
| hold Y + D-pad | jump to the next beat line in the close-up                                                              |
| A              | place a block on an empty cell or edit an occupied cell, including **Erase**. Zoom in from the overview |
| B              | open the overview from the grid or go back from a menu or the overview                                 |
| X              | rotate. FORK branch changes with L1/R1                                      |
| L1 / R1        | value −/+ (hold to repeat; faster after 1 s)                                                           |
| L2             | undo                                                                                                   |
| R2             | aim mode while playing: each D-pad press injects a pulse that way, holding repeats every tick; L1/R1 set the pulse value; B or R2 to leave |
| right (START)  | play/pause. Pause releases voices and keeps the tick, pulses, and FX tails                                         |
| center (SELECT)| stop, clear voices, FX tails, pulses, and counters. Resume starts at tick 0                           |
| left (MENU)    | mix, sound, FX, tempo, gate, key, patches, panic, settings (theme, info strip, controls), exit |
| Volume + / −   | adjust the NextUI device volume and briefly show the level in Petri |

A pulse fills its cell in its color with a centered value, sized like Y-revealed operator values. It steps once per tick. One 4 px dithered cell fades behind it, oriented along its travel direction. NOTE and CONTROL invert when they act. There are no grid lines: a dot marks each cell and a cross every 4th. The cursor is black or white; there is no accent color beside the six pulse colors. Operator icons fill their cells; holding Y temporarily replaces them with centered live values. Moving the cursor onto an operator shows its value in a bottom popin. With the cursor on an operator, a dotted route shows where its output goes, up to the first operator or the grid edge. A solid plug before the target means the pulse arrives as data, a split plug means it sets a value input; a dim route without a plug feeds nothing. Large Play, Pause, Stop and title-case value popins appear at the bottom. A button with an unknown number shows `BUTTON n NOT MAPPED`; the mapping is in `joy_button` in `src/gui.cpp`.

On the Mac, `make gui` opens the same screen (see [Try the Brick screen on the Mac](#try-the-brick-screen-on-the-mac)).

Over ADB, the terminal harness and the tests also run on the Brick:

```sh
adb -s <serial> shell -t /mnt/SDCARD/Tools/tg5040/Petri.pak/launch.sh jam starter
adb -s <serial> shell /mnt/SDCARD/Tools/tg5040/Petri.pak/petri-test   # expect replay hash 60b2c8b863ea7dbd
```

If the receiving synth has stuck notes after an unplug or a forced kill, use its own panic/reset. Petri sends CC120/123 on all channels at startup and on reconnect.

## Patch files and old formats

The current patch is autosaved about a second after you stop editing, and again on exit, and it comes back on the next launch. Petri starts from `first` when there is no saved patch.

- **Save slots:** MENU → PATCHES has eight, each shown as a small map of its blocks. **A** loads, **X** saves the current patch there, **Y** erases, and **L1/R1** switch to the demos. It asks for a second press only when something would be lost. Each slot is a file next to the autosave, such as `world.slot1.json`.
- **Brick:** `/mnt/SDCARD/Tools/tg5040/Petri.pak/world.json`. `make ship` doesn't touch it.
- **Mac:** `~/.petri-world.json`. Set `PETRI_WORLD=/path/file.json` to use another file.
- The patch stores the grid, NOTE settings, track settings, and baseline FX values. Playback and live modulation restart from tick 0.
- v1–v3 patches open with their original pan, filters open and the master at unity. Old FX blocks become CONTROL with the same targets. OUTPUT blocks become NOTE and keep their MIDI channels. v4 patches keep their mixer. The next patch edit saves in the current format (v15). In it a NOTE's `timbre`, `morph`, `harmo`, `decay` and `filter` are left out when it uses its track's, and `listen` maps settings to colors. Before v15, CHORD was an operator and each part had fixed sounds; [ADR 0011](adr/0011-tracks-and-engines.md) says how they load. Before v13, a CONTROL had one target that any color moved; it loads listening to green. Before v9 the shared FX were delay feedback and reverb return; they map to FEEDBACK and REVERB LEVEL, and the new settings take their defaults.
- The gamepad screen opens older 16×12 patches in the upper-left of the larger map. The next patch edit saves the full 64×48 map. The additional cells start empty, and pulses can travel through them.
- **Start over:** load a demo from MENU → PATCHES; it replaces the patch and gets autosaved. Or delete the file.
- **Unreadable file** (corrupt or from a newer version): it's renamed to `world.json.bad`, kept, and Petri opens a factory patch.

## Optional MIDI and desktop CLI

```sh
./build/host/petri gui --midi     # gamepad screen with CoreMIDI output
./build/host/petri                 # terminal harness on "first", MIDI to the CoreMIDI source "Petri"
./build/host/petri jam switch      # any machine; `petri machines` lists them
./build/host/petri jam --mock      # no MIDI output
./build/host/petri trace meet 64   # deterministic note trace, no real time
```

In Live 12: **Settings → Link, Tempo & MIDI → Input: Petri → Track On**. Then on a MIDI track, set **MIDI From: Petri** and **Monitor: In**. The source exists only while `petri` runs, so start it before you pick the input. The `switch` machine (MENU → PATCHES → DEMOS, or `petri jam switch`) uses channels 1 and 3 for its two scale routes, and channels 2 and 10 for the stream the high notes flip. Route the channels to separate tracks.

| Key                   | Action                                                                 |
| --------------------- | ---------------------------------------------------------------------- |
| arrows                | move cursor                                                            |
| `s > y + * % # / r o = ? ~ f & j w @ C P T M` | place SOURCE, TURN, FORK, ADD, MULT, MOD, COUNT, EVERY, RANDOM, NOTE, GATE, CHANCE, DELAY, CONTROL, MEET, SWITCH, DRUNK, PAINT, CYCLE, SPLASH, SORT, BEAT |
| `x`                   | rotate directional blocks |
| `;` `:`               | pick the next or previous setting of the block |
| `[` `]` / `{` `}`     | change the picked setting ±1 / ±10                                     |
| `'`                   | change the color the picked setting listens to |
| `d`                   | erase                                                                  |
| `g`                   | grab and move (arrows, Enter to drop, Esc to cancel)                   |
| `u`                   | undo last edit (one level)                                             |
| `i` + arrow           | inject a value-0 pulse at the cursor                                   |
| space                 | play/pause                                                             |
| `!`                   | panic                                                                  |
| `Z` `Z`               | reset to authored state                                                |
| `b B` `v V` `n N` `c` | tempo, gate, root, scale                                               |
| `q`                   | quit (sends all notes off)                                             |

On the grid, each cell shows its glyph and direction. Arrows show mounting, which is also the output. Data enters from behind the mounting; TURN takes it from any side but its arrow, and NOTE from every side. A pulse from either perpendicular side sets a value on operators that accept one. The icon flashes magenta when it consumes such a pulse. Amber arrows are pulses, and `░` marks fading trails.

## Check audio performance

The SDL callback requests stereo at 48 kHz with 512 frames. Set `PETRI_AUDIO_PROFILE=1` to log the actual buffer, callback p99, deadline overruns, and long callback gaps. Callback gaps are a scheduling measurement. Check for playback underruns and listen for dropouts separately.

```sh
adb shell -t 'cd /mnt/SDCARD/Tools/tg5040/Petri.pak && PETRI_AUDIO_PROFILE=1 ./launch.sh gui stress'
```

Press START. Run `stress` for 30 minutes on the Brick with all sixteen voices, both effects at their costliest (TAPE delay, longest reverb decay), and long routes active. Switch between the close-up and overview with the mirror connected, and check the speaker and headphones. The target is zero dropouts or reported underruns and p99 below half the actual buffer duration. Set `PETRI_AUDIO_BUFFER=1024` for a second run if the 512-frame buffer misses that target.

The [POC PRD](PETRI-PRD.md) records the original MIDI design.

## Version

The version lives only in the `VERSION` file at the repo root. The Makefile builds it into both binaries:
- A build of the exact `vX.Y.Z` tag with a clean tree reports `X.Y.Z`.
- Anything else adds the commit, e.g. `0.1.0+5c19d1f-dirty`, so you can tell which build is on the Brick.

To see it, run `petri --version`, open MENU → SETTINGS → CONTROLS, or look at the first line of each run in `debug.log`. `make ship` prints the version it shipped.

To release:
1. Move the `Unreleased` notes in [CHANGELOG.md](../CHANGELOG.md) under the new version and bump `VERSION`.
2. Commit, then `git tag v$(cat VERSION)`.
3. `make release` runs the tests and builds `build/Petri-X.Y.Z.zip`. It refuses an untagged or modified checkout; `ANY=1` builds one anyway, for a trial.
4. `git push origin v$(cat VERSION)`, then `make publish`: it builds the zip again and creates the GitHub release with it, using this version's CHANGELOG notes (`make notes` shows them). Versions before 1.0 are marked as pre-releases. It needs the [GitHub CLI](https://cli.github.com/), signed in.

## Behaviour notes

Open **Tools → Petri** and press **START** to hear `first`, a single SOURCE → NOTE, on a fresh install. **MENU → PATCHES → DEMOS** has `meet` and `switch`, which show the two operators that let pulses act on each other, and `rhythm`, `morph`, `harmo`, `chord`, `noise`, `paint`, `warp`, `cycle`, `splash`, `sort` and `beat`, which show colors and trigs. **MENU → NEW PATCH** starts from an empty grid with default settings.

- **Values** are one character, 0–9 then A–Z (0–35), and arithmetic wraps ([ADR 0007](adr/0007-one-scale-four-values.md)). Settings stay 0–100 inside the engine and in patch files. `digit_percent` converts them: 0 → 0, I → 50, Z → 100.
- **A pulse** carries one value, one of six colors and a trig flag ([ADR 0008](adr/0008-pulse-colors.md)). What a color does is up to each block ([ADR 0010](adr/0010-settings-listen-to-colors.md)): `settings()` in `src/sim.cpp` lists every block's settings, and the menu, saves and pulses all use that list. To add a setting, add it there, in `get()` and `put()`, and to the saved fields. Operators change the value and keep the rest; **PAINT**, **CYCLE** and **SPLASH** change the color, and **BEAT** and PAINT's TRIG change the trig.
  - **NOTE** holds what pulses set, until Stop. A filled pulse plays it and an outline only sets it. Everything arriving on the same tick shapes the same note.
  - **TIMBRE, MORPH, HARMO, DECAY and FILTER** replace the track's knobs for that note. CONTROL can move the same knobs for the whole track, from the next note on.
  - With `--midi`, TIMBRE sets the velocity (I is 100). The other sound settings are for the internal sounds only.
  - On every other operator, a pulse in a color that no setting listens to works by side: the back is data and the notched sides set the main number. PAINT's is its color, modulo six.
- **Engines:** STRING and MODAL are in `src/resonator.cpp`, CHORD and NOISE in `src/textures.cpp`, and FM in `src/audio.cpp`. To add one, add it to `Engine`, `engine_name()` and `default_macros()` in `src/sim.cpp`, and to the voice start and `voice_sample()` in `src/audio.cpp`. The code calls a track a part.
- **B** opens the live overview. The D-pad moves four cells at a time there. Hold **Y** for single-cell movement. **A** opens the 16×12 close-up at the cursor. **B** returns to the previous position. In the close-up, the camera follows the cursor.
- **NOTE** plays on one of the four tracks. Set the track, octave and note length in its menu. Length can follow the world gate or run for up to 32 ticks. NOTE can pass or keep the pulse.
- **MENU → MIX, SOUND, FX** open three pages; **L1/R1** move between them ([ADR 0005](adr/0005-effects-and-mixer-pages.md)). **L2/R2** choose the track (the setting on FX), Up/Down the row, Left/Right change the value, and B goes back.
  - **MIX** shows level, pan, filter, delay send and reverb send for each track as bars. A track's name flashes when it plays. **A** mutes the selected track and **X** solos it (solo isn't saved).
  - The mixer filter also shapes notes that are already ringing, unless the NOTE has its own FILTER.
  - **SOUND** sets each track's engine, HARMO, TIMBRE, MORPH and DECAY for the next note.
  - **FX** holds the shared effects and OUTPUT.
    - **DELAY:** MODE (PING-PONG, STEREO, or TAPE with wobble and pitch-bending time changes), TIME (1/16 to 1/2, synced), FEEDBACK (above U it runs away, safely), TONE and LEVEL.
    - **REVERB** is a long plate: DECAY 0.5–20 s, where Z is **FREEZE**, plus TONE and LEVEL.
- **CONTROL** moves the knobs of a track, the DELAY or the REVERB (MOVES), each from its own color. A pulse can change the delay TIME on the beat, or set reverb DECAY to Z to freeze it. The whole 0–Z scale covers the setting, and the pulse passes straight through. Pan uses 0 for left, I for center, and Z for right. Try `SOURCE → COUNT → MULT → CONTROL` to sweep pan. The mixer marks live values. A manual edit starts from the live value and saves your adjustment. Pause keeps the live settings and tails. Stop and Panic clear the tails and restore the saved mix.

- **MEET** combines the pulses that reach it on the same tick, from its back and both sides, into one pulse going forward. **MODE** picks SUM, MAX, MIN or DIFF (largest minus smallest). With **NEED 2** it fires only when two or more arrive together, so clocks of periods 3 and 4 hit once every 12 ticks. Load `meet` to hear both.
- **SWITCH** sends pulses forward or to its branch. Any pulse on its value input (the side opposite the branch) flips it, and it stays there until the next flip. Stop restores the position you set. Load `switch`: a slow SOURCE moves a scale between two routes, and the high notes flip a second SWITCH.

- **A on an empty cell** opens the operators in rows by use: **MAKE** values, **ROUTE** pulses, **MATH**, **COLOR**, **TIME** and **SOUND**. The line under the grid says what the highlighted operator does.
- **DRUNK** is a random walk: each pulse moves its position by up to **STEP** places, bouncing inside **SPAN**, and the pulse leaves with its own value plus the position. Load `harmo` to hear one under a melody.
- **SOURCE** emits its VALUE (0 at first) in its COLOR. TRIG says whether the pulses play or only set.
- **SIDE: NUDGE** makes a value input add to the live value instead of replacing it, wrapping around the range, so values drift and accumulate. Try a SOURCE emitting 1 into the side of an ADD set to NUDGE. See [ADR 0003](adr/0003-nudge-emit-aim.md).

Pulses travel one cell per tick across the whole map. The outer edge absorbs outgoing pulses. See [ADR 0002](adr/0002-pulse-interaction-operators.md) for the operators planned next.
