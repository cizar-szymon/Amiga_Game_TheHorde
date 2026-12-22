#!/bin/sh
# Builds the PC (SDL2) version with MSYS2 UCRT64: build/host/horde.exe
set -e
cd "$(dirname "$0")"
export PATH=/c/msys64/ucrt64/bin:$PATH
cmake -S . -B build/host -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
cmake --build build/host
