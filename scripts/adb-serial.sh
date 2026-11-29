# Sourced by the ADB scripts (ship, mirror, screenshot, run-mac-bridge).
# pick_brick sets ADB_SERIAL to the one attached physical device, unless it is
# already set. Android emulators are never the Brick. With "optional", having
# no device is fine and ADB_SERIAL stays empty.
pick_brick() {
    [ -n "${ADB_SERIAL:-}" ] && return 0
    if ! command -v adb >/dev/null 2>&1; then
        [ "${1:-}" = optional ] && return 0
        echo "adb not found: install Android platform-tools" >&2
        exit 1
    fi
    devices=$(adb devices | awk 'NR > 1 && $2 == "device" && $1 !~ /^emulator-/ { print $1 }')
    count=$(printf '%s\n' "$devices" | grep -c . || true)
    if [ "$count" -eq 1 ]; then
        ADB_SERIAL=$devices
        return 0
    fi
    [ "$count" -eq 0 ] && [ "${1:-}" = optional ] && return 0
    echo "Found $count ADB devices; set ADB_SERIAL (see 'adb devices -l')" >&2
    exit 1
}
