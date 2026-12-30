#!/bin/bash -ex

# Builds the iOS app for a device or for the simulator, and packs it.
# Usage: ios.sh iphoneos|iphonesimulator

SDK="${1:-iphoneos}"
BUILD_DIR="build/$SDK"

cmake -B "$BUILD_DIR" -GNinja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_SYSROOT="$SDK" \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_C_COMPILER_LAUNCHER=ccache \
    -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
    -DENABLE_QT=OFF \
    -DENABLE_SDL2=OFF \
    -DENABLE_ROOM=OFF \
    -DENABLE_WEB_SERVICE=OFF \
    -DENABLE_SCRIPTING=OFF \
    -DENABLE_GDBSTUB=OFF \
    -DCITRA_USE_PRECOMPILED_HEADERS=OFF \
    -DCITRA_WARNINGS_AS_ERRORS=OFF
# Do not stop at the first error, to see them all at once.
cmake --build "$BUILD_DIR" --target citra_ios -- -k 0
ccache -s -v

APP=$(find "$BUILD_DIR/bin" -name "z-emu.app" -type d | head -1)
plutil -lint "$APP/Info.plist"
strip -x "$APP/z-emu"

PACK_DIR="$BUILD_DIR/pack"
rm -rf "$PACK_DIR"
mkdir -p "$PACK_DIR/Payload" artifacts
cp -R "$APP" "$PACK_DIR/Payload/Z Emu.app"
if [ "$SDK" = "iphoneos" ]; then
    # The tools that install the app sign it again with the account of the user.
    codesign --force --sign - --entitlements dist/apple/ios/entitlements.plist \
        "$PACK_DIR/Payload/Z Emu.app"
    ARCHIVE="$PWD/artifacts/Z-Emu-ios.ipa"
else
    codesign --force --sign - "$PACK_DIR/Payload/Z Emu.app"
    ARCHIVE="$PWD/artifacts/Z-Emu-ios-simulator.zip"
fi
rm -f "$ARCHIVE"
(cd "$PACK_DIR" && zip -qr "$ARCHIVE" Payload)
