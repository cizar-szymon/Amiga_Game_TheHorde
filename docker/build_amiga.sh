#!/bin/sh
# Builds the Amiga version in Docker (image amixcom-build: bebbo m68k-amigaos-gcc 6.5.0b,
# libnix): build/amiga/Horde (the game; HordeGame in the release) and build/amiga/HordeLaunch
# (the launcher; Horde in the release). Run from anywhere: sh docker/build_amiga.sh
set -e
cd "$(dirname "$0")/.."
mkdir -p build/amiga
MSYS_NO_PATHCONV=1 docker run --rm -v "$(pwd -W 2>/dev/null || pwd):/src" -w /src amixcom-build:latest sh -c '
set -e
export PATH=/opt/amiga/bin:$PATH
SRC="src/core/*.c src/data/*.c src/fmv/*.c src/platform/amiga/main_amiga.c"
m68k-amigaos-gcc -std=gnu99 -noixemul -m68060 -O2 -fomit-frame-pointer -fno-peephole2 \
    -Wall -Wno-unused-parameter -Wno-pointer-sign -o build/amiga/Horde $SRC
m68k-amigaos-nm build/amiga/Horde | grep -q ___stkinit || { echo "no __stkinit"; exit 1; }
# the launcher: no -lamiga (amiga.lib shadows libnix sprintf)
m68k-amigaos-gcc -std=gnu99 -noixemul -m68020 -mtune=68060 -O2 -fomit-frame-pointer -fno-peephole2 \
    -Wall -Wno-unused-parameter -Wno-pointer-sign -o build/amiga/HordeLaunch src/platform/amiga/launcher.c
ls -l build/amiga/Horde build/amiga/HordeLaunch
'
