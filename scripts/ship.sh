#!/bin/sh
# Push an already-built build/Petri.pak to the Brick over ADB (bottom USB-C).
# Does not rebuild: run `make pak` first. ADB_SERIAL is optional when exactly
# one device is attached.
set -eu
PAK=build/Petri.pak
DEST=/mnt/SDCARD/Tools/tg5040/Petri.pak

for f in petri petri-test launch.sh; do
    [ -f "$PAK/$f" ] || { echo "Missing $PAK/$f: run 'make pak' first" >&2; exit 1; }
done

. "$(dirname "$0")/adb-serial.sh"
pick_brick
adb_() { adb -s "$ADB_SERIAL" "$@"; }

if adb_ shell pidof petri | grep -q '[0-9]'; then
    echo "Petri is running on the Brick: exit it first" >&2
    exit 1
fi

# Earlier names: SPORE.pak before 0.1.0, Spore.pak before 0.2.0. The saved
# patch, slots and settings live in the Pak, so they move with it. The SD card
# is exFAT, which ignores case: rename in two steps.
for old in SPORE.pak Spore.pak; do
    if adb_ shell "ls /mnt/SDCARD/Tools/tg5040 | grep -qx $old && echo old" | grep -q old; then
        if adb_ shell "ls /mnt/SDCARD/Tools/tg5040 | grep -qx Petri.pak && echo both" | grep -q both; then
            echo "Both $old and Petri.pak are on the Brick: move your patches by hand, then delete $old" >&2
            exit 1
        fi
        adb_ shell "mv /mnt/SDCARD/Tools/tg5040/$old $DEST.renaming && mv $DEST.renaming $DEST"
        adb_ shell "cd $DEST && rm -f spore spore-test && if [ -f spore.cfg ]; then mv spore.cfg petri.cfg; fi"
        echo "Renamed $old to Petri.pak on the Brick (saved patches kept)"
    fi
done

adb_ shell mkdir -p "$DEST"
adb_ push "$PAK/petri" "$PAK/petri-test" "$PAK/launch.sh" "$DEST/"
adb_ shell chmod 755 "$DEST/petri" "$DEST/petri-test" "$DEST/launch.sh"
echo "Shipped $(adb_ shell "$DEST/launch.sh" --version | tr -d '\r') to $ADB_SERIAL:$DEST"
echo "Open:  NextUI → Tools → Petri (log: adb -s $ADB_SERIAL shell tail -f $DEST/debug.log)"
echo "Tests: adb -s $ADB_SERIAL shell $DEST/petri-test"
