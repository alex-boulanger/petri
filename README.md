# Spore

Gamepad-native spatial dataflow MIDI instrument for the TrimUI Brick / NextUI. Operators sit on a grid; moving pulses carry integers through them and play MIDI. See the [PRD](docs/SPORE-PRD.md).

| PAPER (light, default)                                    | NIGHT (dark)                                             |
| --------------------------------------------------------- | -------------------------------------------------------- |
| ![Spore on the Brick, PAPER palette](docs/light-mode.png) | ![Spore on the Brick, NIGHT palette](docs/dark-mode.png) |

Grey cells are pulses carrying their value, with a dithered trail behind them. Black or white icons are operators, and an OUTPUT shows the note it just played in the accent colour. The screen design is in [ADR 0001](docs/adr/0001-gamepad-ui.md).

**Current stage: M1 (audible mechanics).** Headless engine, all ten operators, MIDI scheduler, real desktop MIDI, a terminal keyboard harness, and the on-device gamepad screen. Your patch is autosaved; named save slots (M2) aren't built yet. The earlier GEN-BRICK POC is retired; only its MIDI transport code and the Mac bridge carry over.

## Build

Requires C++17 and Make. Docker is needed for the Brick build, and Android platform-tools for ADB. The host build has no other dependencies; it uses CoreMIDI on macOS.

```sh
make host        # build/host/spore
make gui         # build and open the Brick screen on the Mac
make test        # engine, scheduler and timing tests
make brick       # build/brick/spore + spore-test (AArch64, NextUI tg5040 toolchain)
make pak         # build/Spore.pak/
make ship        # push build/Spore.pak to the Brick over ADB (no rebuild)
make deploy-adb  # pak + ship
make mac-bridge  # macOS CoreMIDI helper for the Brick
make mirror      # live copy of Spore's screen in a Mac window
make screenshot  # PNG of the Brick's screen right now
```

## Ship to the Brick

Connect the Brick's bottom USB-C to the Mac, then:

```sh
make pak     # once, or after code changes
make ship    # copies spore, spore-test, launch.sh to /mnt/SDCARD/Tools/tg5040/Spore.pak
```

`make ship` picks the Brick automatically when it's the only physical ADB device; emulators are ignored. With several devices attached, run `make ship ADB_SERIAL=<serial>` (find the serial with `adb devices -l`). Exit Spore on the Brick first; `make ship` refuses to overwrite it while it's running.

## Try the Brick screen on the Mac

One command builds and opens the same 1024×768 gamepad screen that runs on the Brick, so you can check the render before shipping:

```sh
make gui                    # your last patch (first run: "pulse"), MIDI to the CoreMIDI source "Spore"
make gui MOCK=1             # no MIDI, render only
make gui MACHINE=selfmod    # start from a reference machine (`./build/host/spore machines` lists them)
make gui THEME=night        # palette: paper (default), sun, night
```

| Key             | Brick button                                               |
| --------------- | ---------------------------------------------------------- |
| arrows          | D-pad                                                      |
| `a` `b` `x` `y` | A B X Y (hold `y` + arrows to jump to the next beat point) |
| `q` `w`         | L1 / R1                                                    |
| `1` `2`         | L2 / R2                                                    |
| Enter           | START (play/stop)                                          |
| Tab             | SELECT (info strip)                                        |
| Esc             | MENU (exit is in the menu; or close the window)            |

Then `make pak` and `make ship` put it on the Brick.

## Mirror the Brick's screen on the Mac

Watch Spore live in a Mac window while you play on the Brick (bottom USB-C connected):

```sh
make mirror
```

Then open **Tools → Spore** on the Brick. The window waits until Spore starts, reconnects if you restart it, and shows the frame rate in its title. Esc or closing the window stops it.

- **Only Spore is mirrored,** not NextUI menus. It's an exact copy of Spore's screen, popups and menu included.
- **It runs alongside the MIDI bridge,** on its own ADB port (19877; MIDI uses 19876). Run `make run-mac-bridge` in another terminal.
- **It costs nothing when unused.** Spore only reads back frames while a viewer is connected, at most 25 per second. That happens on the drawing thread, never the MIDI timing thread.
- **With no Brick attached,** `make mirror` shows a local `make gui` instead, which is handy for testing.
- **Several ADB devices:** `make mirror ADB_SERIAL=<serial>`.

## Screenshot the Brick

Save whatever the Brick shows right now, Spore or a NextUI menu, as a PNG on the Mac:

```sh
make screenshot                   # build/screenshots/brick-<date>-<time>.png
make screenshot OUT=jam.png       # choose the file name
```

It takes about a second and needs nothing running on the Brick: it reads the screen memory over ADB. For a live view, use `make mirror`.

## Your patch is saved automatically

There are no save slots yet. The current patch is autosaved about a second after you stop editing, and again on exit, and it comes back on the next launch. The first launch starts from the minimal `pulse` machine (one SOURCE feeding one OUTPUT).

- **Brick:** `/mnt/SDCARD/Tools/tg5040/Spore.pak/world.json`. `make ship` doesn't touch it.
- **Mac:** `~/.spore-world.json`. Set `SPORE_WORLD=/path/file.json` to use another file.
- **What's saved:** the authored patch only: operators, mountings, parameters, octaves, tempo, gate, root, scale and seed. Pulses, counters and live values aren't saved, so a restored patch starts from tick 0.
- **Start over:** MENU → LOAD a reference machine; it replaces the patch and gets autosaved. Or delete the file.
- **Unreadable file** (corrupt or from a newer version): it's renamed to `world.json.bad`, kept, and Spore starts from `pulse`.

## Play on the desktop (M1)

```sh
./build/host/spore                 # terminal harness on "pulse", MIDI to the CoreMIDI source "Spore"
./build/host/spore jam selfmod     # any reference machine; `spore machines` lists them
./build/host/spore jam --mock      # no MIDI output
./build/host/spore trace melody 64 # deterministic note trace, no real time
```

In Live 12: **Settings → Link, Tempo & MIDI → Input: Spore → Track On**. Then on a MIDI track, set **MIDI From: Spore** and **Monitor: In**. The source exists only while `spore` runs, so start it before you pick the input. The `starter` machine (MENU → LOAD, or `spore jam starter`) uses channel 1 (melody), channel 2 (bass loop) and channel 10 (drums: C2/D2/Eb2 = kick/snare/clap in GM). Route the channels to separate tracks.

| Key                   | Action                                                                 |
| --------------------- | ---------------------------------------------------------------------- |
| arrows                | move cursor                                                            |
| `s > y + * % # / r o` | place SOURCE, TURN, FORK, ADD, MULT, MOD, COUNT, EVERY, RANDOM, OUTPUT |
| `x`                   | rotate mounting (TURN also rotates heading; FORK toggles branch R/L)   |
| `[` `]` / `{` `}`     | primary parameter ±1 / ±10                                             |
| `e` `E`               | OUTPUT octave                                                          |
| `d`                   | erase                                                                  |
| `g`                   | grab and move (arrows, Enter to drop, Esc to cancel)                   |
| `u`                   | undo last edit (one level)                                             |
| `i` + arrow           | inject a value-0 pulse at the cursor                                   |
| space                 | play/pause                                                             |
| `!`                   | panic                                                                  |
| `Z` `Z`               | reset to authored state                                                |
| `b B` `v V` `n N` `c` | tempo, gate, root, scale                                               |
| `q`                   | quit (sends all notes off)                                             |

On the grid, each cell shows its glyph and an arrow. The arrow is TURN's live heading, or the mounting direction for other operators; FORK shows `r`/`l` for its branch. The control port is the side to the left of the mounting arrow, and the inspector line names it. An operator flashes magenta when it consumes a control pulse. Amber arrows are pulses, and `░` marks fading trails.

The feedback machine and the starter's bass loop stay silent until you inject: start playback, then press `i` → at the suggested cursor.

## Brick

Two transports (PRD §2). Both are chosen automatically, and the bridge wins while it's connected.

- **Mac bridge (verified in GEN-BRICK):** bottom USB-C to the Mac. Run `make run-mac-bridge` and keep it running; it creates the CoreMIDI source `Spore Brick`. With several ADB devices, add `ADB_SERIAL=<serial>`. After a replug, restart it to restore the port forward.
- **USB host:** a class-compliant MIDI device on the rear USB-C host port (ALSA RawMIDI). Not yet verified with a real device.

Install with `make ship` (see [Ship to the Brick](#ship-to-the-brick)), or for a mounted SD card with `make deploy SD_ROOT=/path/to/card`. Then open **Tools → Spore** in NextUI. The screen follows [ADR 0001](docs/adr/0001-gamepad-ui.md): the grid fills the screen, and everything else is a dialog you can close. Your patch is autosaved (see [Your patch is saved automatically](#your-patch-is-saved-automatically)). Output goes to `debug.log`, including every raw button press.

| Button         | Action                                                                                                 |
| -------------- | ------------------------------------------------------------------------------------------------------ |
| D-pad          | move cursor (repeats on hold)                                                                          |
| hold Y + D-pad | jump to the next beat line (every 4 cells)                                                             |
| A              | empty cell: operator popup (A again places the last one used); occupied cell: edit value, octave, type |
| B              | occupied cell: MOVE / ERASE popup (move is B, A; erase is B, ↓, A); back out of anything               |
| X              | rotate (TURN also turns its heading; FORK toggles R/L)                                                 |
| L1 / R1        | value −/+ (hold to repeat; faster after 1 s)                                                           |
| L2             | undo                                                                                                   |
| R2             | aim mode while playing: each D-pad press injects a pulse that way; B or R2 to leave                    |
| START          | play/stop (stopping silences all notes)                                                                |
| SELECT         | show/hide the info strip                                                                               |
| MENU           | menu: tempo, gate, root, scale, theme (PAPER / SUN / NIGHT), load, reset, panic, controls, exit        |

A pulse fills its cell in a muted grey with its value and steps once per tick, leaving a dithered trail behind it. An OUTPUT turns the accent colour and shows the note it played. There are no grid lines: a dot marks each cell and a cross every 4th. On a cell, the solid bar is the mounting and the hollow box is the control port; it fills with the accent when it consumes a control pulse. A button with an unknown number shows `BUTTON n NOT MAPPED`; the mapping is in `joy_button` in `src/gui.cpp`.

On the Mac, `make gui` opens the same screen (see [Try the Brick screen on the Mac](#try-the-brick-screen-on-the-mac)).

Over ADB, the terminal harness and the tests also run on the Brick:

```sh
adb -s <serial> shell -t /mnt/SDCARD/Tools/tg5040/Spore.pak/launch.sh jam starter
adb -s <serial> shell /mnt/SDCARD/Tools/tg5040/Spore.pak/spore-test   # expect replay hash 7e0e9b2ddd4839bc
```

If the receiving synth has stuck notes after an unplug or a forced kill, use its own panic/reset. Spore sends CC120/123 on all channels at startup and on reconnect.

## Version

The version lives only in the `VERSION` file at the repo root. The Makefile builds it into both binaries:
- A build of the exact `vX.Y.Z` tag with a clean tree reports `X.Y.Z`.
- Anything else adds the commit, e.g. `0.1.0+5c19d1f-dirty`, so you can tell which build is on the Brick.

To see it, run `spore --version`, open MENU → CONTROLS, or look at the first line of each run in `debug.log`. `make ship` prints the version it shipped.

To release: move the `Unreleased` notes in [CHANGELOG.md](CHANGELOG.md) under the new version, bump `VERSION`, commit, then `git tag v$(cat VERSION)`.

## Status (PRD §7 gates)

| Gate                  | Result                                                                                  |
| --------------------- | --------------------------------------------------------------------------------------- |
| M0 Mac-bridge MIDI    | PASS (GEN-BRICK POC)                                                                    |
| M0 USB-host MIDI      | NOT RUN (only a dongle tested; no MIDI endpoint)                                        |
| M0 legibility mockups | NOT RUN                                                                                 |
| M1 engine + tests     | PASS on host and on the Brick (30182/30182 checks, same replay hash `7e0e9b2ddd4839bc`) |
| M1 owner jam          | NOT RUN: needs owner listening, plus decisions on DELAY and the control-port model      |
| M2, M3                | NOT RUN                                                                                 |
