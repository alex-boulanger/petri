#!/bin/sh
# Show Spore's screen live on the Mac. With the Brick attached over ADB, forward
# its mirror port; with no device, connect to a local `make gui` instead.
# ADB_SERIAL is optional when exactly one physical device is attached.
set -eu
PORT=19877
. "$(dirname "$0")/adb-serial.sh"
pick_brick optional
if [ -n "${ADB_SERIAL:-}" ]; then
    adb -s "$ADB_SERIAL" forward tcp:$PORT tcp:$PORT >/dev/null
    # Drop the port forward again when the viewer exits.
    trap 'adb -s "$ADB_SERIAL" forward --remove tcp:'"$PORT"' 2>/dev/null || true' EXIT
    trap 'exit 130' INT TERM
    echo "Mirroring the Brick ($ADB_SERIAL). Open Spore on the Brick; the window updates when it starts."
else
    echo "No Brick over ADB: mirroring a local 'make gui' on this Mac."
fi
./build/host/spore-mirror "$PORT"
