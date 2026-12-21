#!/bin/sh
# Builds pico/build/bluebridge-picow.uf2 (the bridge) and
# bluebridge-picow-serial.uf2 (controller test). The first run downloads the Pico
# SDK (unless PICO_SDK_PATH is set) and builds its host tools.
#
# CXXFLAGS: Pico SDK 2.1.1's pioasm misses #include <cstdint>, which
# GCC 15 (Ubuntu's host compiler) requires. It only affects host tools.
set -e
cd "$(dirname "$0")"
export CXXFLAGS="${CXXFLAGS:+$CXXFLAGS }-include cstdint"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ls -l build/*.uf2
