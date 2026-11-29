#!/bin/sh
# Spore Pak launcher. With arguments (e.g. over adb shell): run spore directly,
# e.g. `./launch.sh jam starter` or `./launch.sh --midi-test`.
# From the NextUI menu (no arguments): open the gamepad screen; output goes to debug.log.
set -eu
DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$DIR"
export LD_LIBRARY_PATH="$DIR/lib:${SYSTEM_PATH:-/mnt/SDCARD/.system/tg5040}/lib:/usr/trimui/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
if [ "$#" -gt 0 ]; then
    exec "$DIR/spore" "$@"
fi
echo "--- $(date)" >> "$DIR/debug.log"
exec "$DIR/spore" gui >> "$DIR/debug.log" 2>&1
