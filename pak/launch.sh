#!/bin/sh
set -eu
DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$DIR"
export LD_LIBRARY_PATH="$DIR/lib:${SYSTEM_PATH:-/mnt/SDCARD/.system/tg5040}/lib:/usr/trimui/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
if [ "$#" -gt 0 ]; then
    exec "$DIR/gen-brick" "$@"
fi
exec "$DIR/gen-brick" >> "$DIR/debug.log" 2>&1
