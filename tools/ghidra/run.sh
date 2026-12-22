#!/bin/sh
# Builds the Ghidra project of The Horde (CD HORDE.EXE) and exports decompiled C.
# Everything is written to extracted/ghidra (git-ignored).
#   sh tools/ghidra/run.sh            import + analyse + export
#   sh tools/ghidra/run.sh names      apply tools/ghidra/names.txt and re-export
set -e
cd "$(dirname "$0")/../.."
ROOT=$(pwd -W 2>/dev/null || pwd)
GHIDRA=${GHIDRA:-/c/amiga-dev/ghidra_12.2_PUBLIC}
export JAVA_HOME=${GHIDRA_JDK:-C:/amiga-dev/jdk-25.0.5.1+2}
OUT=extracted/ghidra

if [ ! -f extracted/re/horde_flat.bin ]; then
    mkdir -p extracted/re
    python tools/le_load.py extracted/cd/HORDE.EXE extracted/re/horde_flat.bin extracted/re/fixups.txt
fi

if [ "$1" = "names" ] || [ "$1" = "export" ]; then
    "$GHIDRA/support/analyzeHeadless.bat" "$ROOT/$OUT" Horde -process horde_flat.bin -noanalysis \
        -scriptPath "$ROOT/tools/ghidra" -postScript HordeNames.java "$ROOT" \
        -postScript HordeExport.java "$ROOT"
    exit 0
fi

rm -rf "$OUT/Horde.gpr" "$OUT/Horde.rep"
"$GHIDRA/support/analyzeHeadless.bat" "$ROOT/$OUT" Horde \
    -import "$ROOT/extracted/re/horde_flat.bin" \
    -loader BinaryLoader -loader-baseAddr 0x10000 \
    -processor x86:LE:32:default -cspec gcc \
    -scriptPath "$ROOT/tools/ghidra" \
    -preScript HordeSetup.java "$ROOT" \
    -postScript HordeNames.java "$ROOT" \
    -postScript HordeExport.java "$ROOT"
