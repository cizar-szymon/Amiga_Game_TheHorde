# DECISIONS

| Date | Decision | Why |
|---|---|---|
| 21.12.2026 | Reference = **CD version** (`Horde.bin/cue`, `HORDE.EXE`, `HORDE.PKG`, FMV, CD audio) | complete game; the hard-disk variant in `private/gra/horde` is a different build without FMV |
| 21.12.2026 | **Approach B accepted by the user**: re-implementation on original data, EXE disassembly as knowledge source | 238 KB of x86 code is too much to translate 1:1, game logic is simple, the engine (320×200×8, sprites, RATVID 160×100) maps well onto a 68060 + RTG 8-bit screen |
| 21.12.2026 | EXE analysis with own Python tools (LE loader + capstone) instead of Ghidra | Ghidra is not installed and has no built-in LE loader; the flat image with applied fixups gives string/xref lookup directly. Ghidra can be added later if decompilation of the game logic needs it |
| 21.12.2026 | Reference = CD image mounted read-only in DOSBox, writable C: in `extracted/dosbox/c` | the game writes `horde.ini`; `private/` must stay untouched |
| 21.12.2026 | Screen 8-bit CLUT 320×200 (×2/×3 scaled), no pixel-format conversions | original is VGA mode 13h, 256 colours (PORTING_PLAN phase 0, rule 5) |
| 21.12.2026 | Tables of the original (tile offsets, edge → tile table, …) are **read at run time from the user's CD `HORDE.EXE`** (`src/data/exe.c`, data object only, checked by the `horde.ini` string at `0x600A4`) | no game data in the repo; the port needs the CD files anyway |
| 21.12.2026 | Pixel comparisons only against the unscaled DOSBox window (`tools/dosbox_raw.bat`) | the scaled OpenGL window showed 1-pixel shifts that are not in the game |
