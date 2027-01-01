#!/bin/bash -ex

# Runs the app in a simulator with small programs, and keeps pictures and logs.
# With the address of the service of online-server/ in Z_EMU_ONLINE_SERVICE, it also plays with
# somebody else. NETWORK_PLAYER is then the program that misc/network-player.sh builds.
# Usage: run.sh <path of z-emu.app> <output folder>

app="$1"
mkdir -p "$2"
out="$(cd "$2" && pwd)"
here="$(cd "$(dirname "$0")" && pwd)"
id=org.z-emu.zemu

# The graphics of an online Mac stop with an error in the driver (AppleParavirtGPU) when a program
# in the simulator uses argument buffers. MoltenVK can do without them. This only changes the check.
export SIMCTL_CHILD_MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0

# Stops a command that takes more than the given number of seconds.
limit() {
    perl -e 'alarm shift; exec @ARGV or exit 127' "$@"
}

# There may be no sound output on a server.
system_profiler SPAudioDataType > "$out/audio-devices.txt" || true

device=$(xcrun simctl list devices available -j | python3 -c '
import json, sys
devices = [d for l in json.load(sys.stdin)["devices"].values() for d in l]
names = [d for d in devices if d["name"].startswith("iPhone")]
names.sort(key=lambda d: ("Pro" in d["name"], "Max" in d["name"], d["name"]))
print(names[0]["udid"])')
xcrun simctl boot "$device"
limit 400 xcrun simctl bootstatus "$device" -b
xcrun simctl install "$device" "$app"

launch() {
    limit 90 xcrun simctl launch --terminate-running-process "$device" $id -AppleLanguages "(fr)" "$@"
}
picture() {
    limit 120 xcrun simctl io "$device" screenshot "$out/$1.png"
}

# The empty library first. It also makes the folders.
# A new simulator is slow for a while, and a picture can take more than a minute.
launch || launch
sleep 6
picture empty || picture empty || true
data=$(xcrun simctl get_app_container "$device" $id data)
collect() {
    cp -R "$data/Documents/Données/log" "$out/log" || true
    limit 120 xcrun simctl spawn "$device" log show --last 20m --style compact \
        --predicate 'process == "z-emu"' > "$out/system.log" || true
    sleep 10 # Crash reports take a moment.
    cp ~/Library/Logs/DiagnosticReports/{z-emu,SimMetalHost,MTL}* "$out/" || true
}
stop() {
    local players
    players=$(jobs -p)
    [ -z "$players" ] || kill $players || true
    collect
}
trap stop EXIT
cp "$here"/../test-programs/*.{3dsx,gba,nds} "$data/Documents/Jeux/"

if [ -n "$Z_EMU_ONLINE_SERVICE" ]; then
    # Somebody invites the phone. Later the phone invites them: the test writes the code in a file.
    "$NETWORK_PLAYER" host Camille 900 > "$out/network-player-host.txt" &
    invitation="$(mktemp -d)/code.txt"
    (
        for _ in $(seq 900); do
            if [ -s "$invitation" ]; then
                exec "$NETWORK_PLAYER" join Camille 60 "$(cat "$invitation")"
            fi
            sleep 1
        done
    ) > "$out/network-player-join.txt" &
    sleep 5
    export TEST_RUNNER_ONLINE_SERVICE="$Z_EMU_ONLINE_SERVICE"
    TEST_RUNNER_ROOM_CODE="$(sed -n 's/^code: //p' "$out/network-player-host.txt")"
    export TEST_RUNNER_ROOM_CODE
    export TEST_RUNNER_INVITATION_FILE="$invitation"
fi

status=0
project="$(mktemp -d)"
cp -R "$here/ui/." "$project"
(cd "$project" && xcodegen generate)
limit 900 xcodebuild test -project "$project/Check.xcodeproj" -scheme Check \
    -destination "id=$device" -resultBundlePath "$project/result.xcresult" \
    > "$out/xcodebuild.txt" 2>&1 < /dev/null || status=$?
grep -E "Test Case|error:|TEST" "$out/xcodebuild.txt" || true
mkdir -p "$out/ui"
xcrun xcresulttool export attachments --path "$project/result.xcresult" \
    --output-path "$out/ui" || true

# The same program with other settings, to compare. This also keeps the messages of MoltenVK.
compare() {
    local name="$1" arguments="$2" game="${3:-lenny.3dsx}"
    env SIMCTL_CHILD_MVK_CONFIG_LOG_LEVEL=3 perl -e 'alarm shift; exec @ARGV or exit 127' 90 \
        xcrun simctl launch --terminate-running-process --stdout="$out/$name-out.txt" \
        --stderr="$out/$name.txt" "$device" $id -sound NO -flushLog YES -showSpeed YES \
        $arguments -game "$game" || true
    sleep 22
    picture "$name" || true
    cp "$data/Documents/Données/log/z_emu_log.txt" "$out/$name-log.txt" || true
}
compare plain ""
compare no-hw-shaders "-hwShaders NO"
compare no-async "-asyncShaders NO"
compare no-hw-shaders-again "-hwShaders NO"
# The other consoles.
compare gba "" gbatest.gba
compare nds "" dstest.nds

# Sound last: the system stops apps that play sound when there is no output.
launch -game lenny.3dsx || true
sleep 20
picture sound || true
xcrun simctl spawn "$device" launchctl list | grep $id || echo "The app stopped with sound on"
exit $status
