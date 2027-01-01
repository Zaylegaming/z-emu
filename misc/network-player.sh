#!/bin/bash -e

# Builds network_player, a player without a screen that the checks of the apps play with.
# Usage: network-player.sh <build folder>

cd "$(dirname "$0")/.."
launcher=()
if command -v ccache > /dev/null; then
    launcher=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi
# It needs neither pictures nor sound.
cmake -B "$1" -GNinja "${launcher[@]}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DENABLE_CUBEB=OFF \
    -DENABLE_GDBSTUB=OFF \
    -DENABLE_HANDHELD=OFF \
    -DENABLE_LIBUSB=OFF \
    -DENABLE_LTO=OFF \
    -DENABLE_OPENAL=OFF \
    -DENABLE_OPENGL=OFF \
    -DENABLE_PGO=OFF \
    -DENABLE_QT=OFF \
    -DENABLE_ROOM=OFF \
    -DENABLE_SCRIPTING=OFF \
    -DENABLE_SDL2=OFF \
    -DENABLE_VULKAN=OFF \
    -DENABLE_WEB_SERVICE=OFF \
    -DCITRA_USE_PRECOMPILED_HEADERS=OFF \
    -DCITRA_WARNINGS_AS_ERRORS=OFF
cmake --build "$1" --target network_player
