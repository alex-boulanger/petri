#!/bin/sh
# Mac side of the MIDI bridge: forward the Brick's port 19876 and expose its
# notes as the CoreMIDI source "Spore Brick". ADB_SERIAL is optional when
# exactly one physical device is attached.
set -eu
. "$(dirname "$0")/adb-serial.sh"
pick_brick
adb -s "$ADB_SERIAL" forward tcp:19876 tcp:19876
trap 'adb -s "$ADB_SERIAL" forward --remove tcp:19876' EXIT
trap 'exit 130' INT TERM
./build/host/mac-midi-bridge
