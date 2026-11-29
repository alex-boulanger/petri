#!/bin/sh
set -eu
: "${ADB_SERIAL:?Set ADB_SERIAL from adb devices -l}"
adb -s "$ADB_SERIAL" forward tcp:19876 tcp:19876
trap 'adb -s "$ADB_SERIAL" forward --remove tcp:19876' EXIT
trap 'exit 130' INT TERM
./build/host/mac-midi-bridge
