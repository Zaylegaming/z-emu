#!/bin/bash -ex

# Checks the signature of the macOS app and that it starts. Keeps a picture and the logs.
# Usage: macos-check.sh <output folder>

OUT="$1"
APP=build/universal/bundle/Z-Emu.app
mkdir -p "$OUT"
lipo -info "$APP/Contents/MacOS/z-emu"
codesign --verify --deep --strict "$APP"
"$APP/Contents/MacOS/z-emu" & PID=$!
sleep 20
screencapture -x "$OUT/screen.png" || true
cp -r "$HOME/Library/Application Support/Z Emu/log" "$OUT/" || true
kill -0 $PID
kill $PID
