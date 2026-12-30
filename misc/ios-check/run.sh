#!/bin/bash -ex

# Runs the app in a simulator with small programs, and keeps pictures and logs.
# Usage: run.sh <path of z-emu.app> <output folder>

app="$1"
out="$2"
here="$(cd "$(dirname "$0")" && pwd)"
id=org.z-emu.zemu
mkdir -p "$out"

device=$(xcrun simctl list devices available -j | python3 -c '
import json, sys
devices = [d for l in json.load(sys.stdin)["devices"].values() for d in l]
names = [d for d in devices if d["name"].startswith("iPhone")]
names.sort(key=lambda d: ("Pro" in d["name"], "Max" in d["name"], d["name"]))
print(names[0]["udid"])')
xcrun simctl boot "$device"
xcrun simctl bootstatus "$device" -b
xcrun simctl install "$device" "$app"

launch() {
    xcrun simctl terminate "$device" $id 2>/dev/null || true
    xcrun simctl launch --terminate-running-process "$device" $id -AppleLanguages "(fr)" "$@"
}
is_running() {
    xcrun simctl spawn "$device" launchctl list | grep -q $id
}
picture() {
    xcrun simctl io "$device" screenshot "$out/$1.png"
}
collect() {
    cp -R "$data/Documents/Données/log" "$out/log" || true
    cp ~/Library/Logs/DiagnosticReports/z-emu* "$out/" 2>/dev/null || true
    xcrun simctl spawn "$device" log show --last 10m --style compact \
        --predicate 'process == "z-emu"' > "$out/system.log" || true
}

# The empty library first.
launch
sleep 8
picture 1-empty
data=$(xcrun simctl get_app_container "$device" $id data)
trap collect EXIT
cp "$here"/*.3dsx "$data/Documents/Jeux/"

launch
sleep 5
picture 2-library

number=3
for program in lenny keyboard; do
    launch -showSpeed YES -game $program.3dsx
    sleep 15
    picture $number-$program
    is_running
    number=$((number + 1))
done
