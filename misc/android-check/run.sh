#!/bin/bash -ex

# Starts an Android emulator without a window, and checks the app in it.
# Usage: run.sh <apk> <abi> <output folder>

API=34
IMAGE="system-images;android-$API;google_apis;x86_64"
TOOLS="$ANDROID_HOME/cmdline-tools/latest/bin"
here="$(cd "$(dirname "$0")" && pwd)"
export ANDROID_AVD_HOME="$HOME/.android/avd"
mkdir -p "$3" "$ANDROID_AVD_HOME"

yes | "$TOOLS/sdkmanager" --install emulator platform-tools "$IMAGE" > /dev/null
echo no | "$TOOLS/avdmanager" create avd --force -n check -k "$IMAGE" -d pixel_6
# The image also runs arm64 apps, by translating their code.
"$ANDROID_HOME/emulator/emulator" -avd check -no-window -no-audio -no-boot-anim -no-snapshot \
    -gpu swiftshader_indirect -memory 4096 -cores 4 -show-kernel > "$3/emulator.txt" 2>&1 &
export PATH="$ANDROID_HOME/platform-tools:$PATH"
sleep 5
kill -0 $! || { cat "$3/emulator.txt"; exit 1; }
timeout 300 adb wait-for-device
timeout 300 bash -c 'until [ "$(adb shell getprop sys.boot_completed)" = 1 ]; do sleep 3; done'
sleep 15 # The home screen is still loading.
"$here/check.py" "$1" "$2" "$3"
