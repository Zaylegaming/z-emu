#!/bin/bash -ex

# Runs the app in a simulator with small programs, and keeps pictures and logs.
# Usage: run.sh <path of z-emu.app> <output folder>

app="$1"
mkdir -p "$2"
out="$(cd "$2" && pwd)"
here="$(cd "$(dirname "$0")" && pwd)"
id=org.z-emu.zemu

# There may be no sound output on a server.
system_profiler SPAudioDataType > "$out/audio-devices.txt" || true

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
    xcrun simctl launch --terminate-running-process "$device" $id -AppleLanguages "(fr)" "$@"
}
picture() {
    xcrun simctl io "$device" screenshot "$out/$1.png"
}

# The empty library first. It also makes the folders.
launch
sleep 6
picture empty
data=$(xcrun simctl get_app_container "$device" $id data)
collect() {
    cp -R "$data/Documents/Données/log" "$out/log" || true
    sleep 10 # Crash reports take a moment.
    cp ~/Library/Logs/DiagnosticReports/z-emu* "$out/" || true
}
trap collect EXIT
cp "$here"/*.3dsx "$data/Documents/Jeux/"

status=0
project="$(mktemp -d)"
cp -R "$here/ui/." "$project"
(cd "$project" && xcodegen generate)
xcodebuild test -project "$project/Check.xcodeproj" -scheme Check \
    -destination "id=$device" -resultBundlePath "$project/result.xcresult" || status=$?
mkdir -p "$out/ui"
xcrun xcresulttool export attachments --path "$project/result.xcresult" \
    --output-path "$out/ui" || true

# Sound last: the system stops apps that play sound when there is no output.
launch -game lenny.3dsx
sleep 20
picture sound
xcrun simctl spawn "$device" launchctl list | grep $id || echo "The app stopped with sound on"
exit $status
