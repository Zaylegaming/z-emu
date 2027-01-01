#!/bin/bash -x

# Checks the signature of the macOS app and that it starts. Keeps pictures and logs.
# Usage: macos-check.sh <path of Z-Emu.app> <output folder>

app="$1"
binary="$app/Contents/MacOS/z-emu"
mkdir -p "$2"
out="$(cd "$2" && pwd)"
here="$(cd "$(dirname "$0")" && pwd)"
status=0

data="$HOME/Library/Application Support/Z Emu"
mkdir -p "$data/config"

# Writes the settings. The argument is the sound output: 0 is the normal one, 1 is none.
configure() {
    # The app is killed below, so it must write its log at once.
    cat > "$data/config/qt-config.ini" <<END
[Debugging]
instant_debug_log\\default=false
instant_debug_log=true

[Audio]
output_type\\default=false
output_type=$1
END
}

# Stops a command that takes more than the given number of seconds.
limit() {
    perl -e 'alarm shift; exec @ARGV or exit 127' "$@"
}

seconds=20
# Runs the app for a while. The first argument names the files in the output folder, the second is
# the processor. The app shows a warning when it is not started with "open".
try() {
    local name="$1" arch="$2" pid
    shift 2
    limit 30 open -n --arch "$arch" --stdout "$out/$name.txt" --stderr "$out/$name-errors.txt" \
        "$app" --args "$@"
    sleep "$seconds"
    limit 20 screencapture -x "$out/$name.png" < /dev/null || echo "No picture of $name"
    pid=$(pgrep -n -x z-emu)
    if [ -n "$pid" ]; then
        echo "$name: still running after $seconds seconds"
        limit 30 sample "$pid" 2 -file "$out/$name-stacks.txt" > /dev/null || true
        # SDL turns the normal signal into an event, so the app would go on.
        kill -9 "$pid"
        sleep 1
    else
        echo "$name: STOPPED"
        status=1
    fi
    cp -R "$data/log" "$out/log-$name"
}

lipo -info "$binary" || status=1
limit 120 codesign --verify --deep --strict --verbose=2 "$app" || status=1
otool -L "$binary"

game="$here/test-programs/lenny.3dsx"
# The sound of an online Mac may not answer, and the app waits for it.
configure 1
try menu arm64
try game arm64 "$game"
try gba arm64 "$here/test-programs/gbatest.gba"
try nds arm64 "$here/test-programs/dstest.nds"
# There may be no right to take pictures of the screen, so the app records a video too.
try video arm64 --dump-video "$out/video.webm" "$game"
if arch -x86_64 /usr/bin/true; then
    # An Apple silicon Mac first translates the whole app.
    seconds=90
    try intel x86_64 "$game"
    seconds=20
else
    echo "The Intel part cannot run here"
fi
configure 0
try sound arm64 "$game"

sleep 5 # Crash reports take a moment.
cp ~/Library/Logs/DiagnosticReports/z-emu* "$out/"
exit $status
