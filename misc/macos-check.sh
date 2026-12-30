#!/bin/bash -x

# Checks the signature of the macOS app and that it starts. Keeps pictures and logs.
# Usage: macos-check.sh <path of Z-Emu.app> <output folder>

app="$1"
binary="$app/Contents/MacOS/z-emu"
mkdir -p "$2"
out="$(cd "$2" && pwd)"
here="$(cd "$(dirname "$0")" && pwd)"
status=0

# Stops a command that takes more than the given number of seconds.
limit() {
    perl -e 'alarm shift; exec @ARGV or exit 127' "$@"
}

# Runs the app for a while. The first argument names the files in the output folder.
try() {
    local name="$1"
    shift
    # The output goes to a file: a program that keeps a pipe open would block the caller.
    "$@" > "$out/$name.txt" 2>&1 < /dev/null &
    local pid=$!
    sleep 20
    limit 20 screencapture -x "$out/$name.png" < /dev/null || echo "No picture of $name"
    if kill -0 $pid; then
        echo "$name: still running after 20 seconds"
    else
        echo "$name: STOPPED"
        status=1
    fi
    # SDL turns the normal signal into an event, so the app would go on.
    kill -9 $pid
    wait $pid
    cp -R "$HOME/Library/Application Support/Z Emu/log" "$out/log-$name"
}

lipo -info "$binary" || status=1
limit 120 codesign --verify --deep --strict --verbose=2 "$app" || status=1
otool -L "$binary"

try menu "$binary"
try game "$binary" "$here/ios-check/lenny.3dsx"
if arch -x86_64 /usr/bin/true; then
    try intel arch -x86_64 "$binary"
else
    echo "The Intel part cannot run here"
fi

sleep 5 # Crash reports take a moment.
cp ~/Library/Logs/DiagnosticReports/z-emu* "$out/"
exit $status
