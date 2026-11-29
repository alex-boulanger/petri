#!/bin/sh
# Save what the Brick's screen shows right now (Spore or NextUI) as a PNG on
# the Mac. Reads the visible page of /dev/fb0 over ADB. ADB_SERIAL is optional
# when exactly one physical device is attached; OUT sets the file name.
set -eu
. "$(dirname "$0")/adb-serial.sh"
pick_brick
adb_() { adb -s "$ADB_SERIAL" "$@"; }

FB=/sys/class/graphics/fb0
# Visible mode (e.g. "U:1024x768p-60"), row stride and the page being shown.
mode=$(adb_ shell "cat $FB/modes" | tr -d '\r' | head -1)
size=${mode#*:}
size=${size%%p*}
W=${size%x*}
H=${size#*x}
STRIDE=$(adb_ shell "cat $FB/stride" | tr -d '\r')
YOFF=$(adb_ shell "cut -d, -f2 $FB/pan" | tr -d '\r')
case "$W$H$STRIDE$YOFF" in *[!0-9]*|'') echo "Unexpected framebuffer info: mode=$mode stride=$STRIDE pan=$YOFF" >&2; exit 1 ;; esac

mkdir -p build/screenshots
OUT=${OUT:-build/screenshots/brick-$(date +%Y%m%d-%H%M%S).png}
RAW=build/screenshots/.last.raw
BMP=build/screenshots/.last.bmp

# Copy the visible page to the device's /tmp, then pull it (adb exec-out isn't supported).
adb_ shell "dd if=/dev/fb0 of=/tmp/spore-shot.raw bs=$STRIDE skip=$YOFF count=$H 2>/dev/null"
adb_ pull /tmp/spore-shot.raw "$RAW" >/dev/null
python3 -I scripts/fb2png.py "$RAW" "$W" "$H" "$STRIDE" "$BMP"
sips -s format png "$BMP" --out "$OUT" >/dev/null
echo "Saved $OUT (${W}x${H})"
