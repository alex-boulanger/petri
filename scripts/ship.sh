#!/bin/sh
# Push an already-built build/Spore.pak to the Brick over ADB (bottom USB-C).
# Does not rebuild: run `make pak` first. ADB_SERIAL is optional when exactly
# one device is attached.
set -eu
PAK=build/Spore.pak
DEST=/mnt/SDCARD/Tools/tg5040/Spore.pak

for f in spore spore-test launch.sh; do
    [ -f "$PAK/$f" ] || { echo "Missing $PAK/$f: run 'make pak' first" >&2; exit 1; }
done

. "$(dirname "$0")/adb-serial.sh"
pick_brick
adb_() { adb -s "$ADB_SERIAL" "$@"; }

if adb_ shell pidof spore | grep -q '[0-9]'; then
    echo "Spore is running on the Brick: exit it first" >&2
    exit 1
fi

# The Pak was called SPORE.pak before 0.1.0. The SD card is exFAT, which ignores
# case, so rename it in two steps; world.json and spore.cfg move with it.
if adb_ shell "ls /mnt/SDCARD/Tools/tg5040 | grep -qx SPORE.pak && echo old" | grep -q old; then
    adb_ shell "mv /mnt/SDCARD/Tools/tg5040/SPORE.pak $DEST.renaming && mv $DEST.renaming $DEST"
    echo "Renamed SPORE.pak to Spore.pak on the Brick (saved patch kept)"
fi

adb_ shell mkdir -p "$DEST"
adb_ push "$PAK/spore" "$PAK/spore-test" "$PAK/launch.sh" "$DEST/"
adb_ shell chmod 755 "$DEST/spore" "$DEST/spore-test" "$DEST/launch.sh"
echo "Shipped $(adb_ shell "$DEST/launch.sh" --version | tr -d '\r') to $ADB_SERIAL:$DEST"
echo "Open:  NextUI → Tools → Spore (log: adb -s $ADB_SERIAL shell tail -f $DEST/debug.log)"
echo "Tests: adb -s $ADB_SERIAL shell $DEST/spore-test"
