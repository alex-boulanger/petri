# GEN-BRICK

TrimUI Brick / NextUI MIDI sequencer POC. One monophonic MUTATION pattern, 1–16 steps, live parameters, transport, and a single screen. The selected POC output is a Mac CoreMIDI bridge over ADB; this changes the [PRD](docs/PRD.md)'s rear-port USB MIDI output target. ALSA RawMIDI remains available for a class-compliant synth/interface on the rear host port.

## Build

Requires C++17, Make, pkg-config, SDL2 development files; Docker for the Brick build; Android platform-tools for ADB deployment/logs. On macOS: `brew install sdl2 pkg-config android-platform-tools`. On Debian/Ubuntu: `sudo apt install build-essential pkg-config libsdl2-dev adb`. Target builds use the [NextUI tg5040 toolchain](https://github.com/LoveRetro/tg5040-toolchain), pinned by image digest in the Makefile (GCC 8.3.0).

```sh
make host       # build/host/gen-brick; mock MIDI
make run        # desktop sequencer; mock MIDI to stdout
make test       # deterministic engine tests + mock MIDI smoke tests
make brick      # build/brick/gen-brick (AArch64 Linux)
make pak        # build/GEN-BRICK.pak/
make mac-bridge # macOS CoreMIDI helper
```

Controls: D-pad/arrow keys select one of nine parameters; L1/R1 or `[`/`]` edit (held repeat). START/Enter plays or stops; X generates; Y toggles mutation lock; B panics; MENU/Esc exits. A is unused. On desktop, MIDI bytes are logged to stdout. The screen is 512×384 logical pixels, scaled to the display. For a headless layout capture: `SDL_VIDEODRIVER=dummy GEN_BRICK_SCREENSHOT=build/preview.bmp ./build/host/gen-brick`.

## Install on the existing SD card

Run `make pak`. Copy `build/GEN-BRICK.pak/` to `<SD root>/Tools/tg5040/GEN-BRICK.pak/`, so `launch.sh` is directly in that directory. This is the [documented NextUI Tools folder](https://nextui.loveretro.games/paks/troubleshooting/). Or run `make deploy SD_ROOT=/path/to/card` for a mounted card. With ADB connected, exit the app and run `make deploy-adb ADB_SERIAL=<Brick serial>`. Boot NextUI, then open Tools → GEN-BRICK. No firmware changes.

## Mac MIDI bridge

Connect the Brick's bottom USB-C to the Mac. In a Mac terminal, keep this running:

```sh
adb devices -l
make run-mac-bridge ADB_SERIAL=<Brick serial>
```

The helper creates a `GEN-BRICK` CoreMIDI source for MIDI Monitor and Ableton **only while it runs**, and forwards Mac TCP port 19876 to the Brick over ADB. Start it before Live. In Live 12, set **Settings → Link, Tempo & MIDI → MIDI Ports → Input: GEN-BRICK → Track On**. On a MIDI track with an instrument, set **MIDI From: GEN-BRICK** and **Monitor: In** (or arm the track with Monitor: Auto). Launch the Pak from NextUI; it should show `MAC MIDI`. Press START to play the pattern; MENU stops notes and exits. Stop the Mac helper with Ctrl-C after exiting the Pak. This path requires the bottom USB cable and a running ADB connection. It does not test rear-port USB MIDI hardware.

If MIDI stops after unplugging/replugging the bottom USB cable, ADB may have lost the forward while the helper kept running. Port `19876` is fixed:

```sh
adb devices -l                         # find the Brick serial
adb forward --list                     # expect: <serial> tcp:19876 tcp:19876
adb -s <Brick serial> forward tcp:19876 tcp:19876  # restore if missing
lsof -nP -iTCP:19876                   # Mac: adb listens; helper connects
```

If the helper is no longer running, start `make run-mac-bridge ADB_SERIAL=<Brick serial>` in a terminal instead. On the Brick, `MAC MIDI` indicates the bridge is connected; press START. Keep only one helper running.

## Validate USB MIDI on the Brick

Connect a class-compliant USB MIDI synth or interface to the **rear USB host** port. A USB-C dongle alone provides no MIDI endpoint. The bottom USB-C can stay connected to your Mac for ADB; NextUI currently exposes ADB there, not USB MIDI. In a shell on the Brick, from the Pak directory:

```sh
./launch.sh --midi-list    # sorted, openable hardware RawMIDI outputs
./launch.sh --midi-test    # C4, velocity 100, 250 ms; Note Off + CC cleanup
```

`--midi-test` opens the first available output in sorted identifier order, logs its identifier, and sends one note. The launcher sets NextUI's SDL library path for shell use. If no output appears, capture:

```sh
cat /proc/asound/cards
cat /proc/asound/devices
ls /sys/bus/usb/devices
ls -l /dev/snd
amidi -l  # if installed
```

The Pak writes `debug.log` beside `launch.sh`. With the Brick connected to your Mac through its bottom USB port:

```sh
adb devices -l
adb -s <Brick serial> shell tail -f /mnt/SDCARD/Tools/tg5040/GEN-BRICK.pak/debug.log
adb -s <Brick serial> shell /mnt/SDCARD/Tools/tg5040/GEN-BRICK.pak/launch.sh --midi-list
```

Use the Brick serial from `adb devices -l` if other devices or emulators are attached. For display/input problems, record the SDL video line plus button events. For loader errors, run `ldd ./gen-brick` on the Brick and record the missing library. The binary needs `libSDL2-2.0.so.0`, `libasound.so.2`, and the toolchain C++ runtime. Record NextUI version, synth model, output of both MIDI commands, and whether the note sounded and stopped. A physically unplugged synth cannot receive cleanup messages.

## Status

The first Mac bridge spike was verified on a Brick: MIDI Monitor received note 60 velocity 100, Note Off about 245 ms later, then CC 123/120. The sequencer passes deterministic host tests and cross-builds. On the Brick, the user confirmed repeating Note On/Off events and working controls through the Mac bridge; the bridge sent cleanup once on exit. Ableton instrument playback, rear-port USB MIDI hardware, and a 30-minute stability run remain unverified. With only a dongle on the rear port, `/proc/asound/cards` shows `audiocodec` and `/sys/bus/usb/devices` shows only root hubs. The bottom port's active gadget function is `ffs.adb`; this kernel has `CONFIG_USB_CONFIGFS_F_MIDI` disabled.
