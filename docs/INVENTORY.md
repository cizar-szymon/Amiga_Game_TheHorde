# INVENTORY – what is in `private/`

State of 21.12.2026. `private/` is read-only; everything derived from it lives in `extracted/`
(git-ignored). Extraction: `python tools/cd_extract.py private/gra/Horde.cue extracted`.

## Top level: `private/gra/` (GamesNostalgia DOSBox package, 2019)

| File | Size | What |
|---|---|---|
| `Horde.bin` / `Horde.cue` | 578 114 544 | **Original CD image**: track 1 data (MODE1/2352, 114 137 sectors), tracks 2–13 CD-Audio |
| `horde/` | 13.6 MB | A **hard-disk variant** of the game (see below), the one the DOSBox launcher starts |
| `DOSBOX/` | | DOSBox 0.74-3 + `dosbox.conf` (S3 SVGA, 64 MB, cycles=max, SB16, MPU-401) and `dosbox_single.conf` (mounts `horde` as C:, runs `horde`) — **CD is not mounted** |
| `TheHorde.bat`, `.lnk` | | launcher |
| `README.txt`, `*.url` | | GamesNostalgia wrapper notes, links |
| `screenshots/` | | empty |

## CD data track → `extracted/cd/` (223 MB)

| File(s) | Size | What |
|---|---|---|
| `HORDE.EXE` | 498 985 | Game, Watcom C 386 + **DOS/4GW Professional** bound, LE format, not packed |
| `HORDEALT.EXE` | 346 901 | Same LE program (identical objects/entry point), unbound stub – needs `DOS4GW.EXE` |
| `DOS4GW.EXE` | 231 195 | DOS/4GW extender |
| `HORDE.PKG` | 6 431 969 | **All game data** in one archive (74 top-level resources) |
| `*.VDO` (19 files) | 1.9–5.1 MB each | Advisor FMV clips (taxes, crops, hordlings, villagers, mercenaries, flood, meteor …) |
| `*.VDX` (12 files) | 3.4–40 MB each | Story FMV: `INTRO`, `SEGUE00–04`, `SEGUE10–13`, `PIRATE0/1`, `VICTORY` |
| `INSTALL.BAT`, `DISKFREE.EXE` | | installer: copies only `horde.exe` to disk; data and video are read from CD |

FMV names in the EXE (`%c:%s.vdo`, `%c:%s.vdx`, also `%c:%s.mpg` for a REELmagic MPEG variant).

## CD audio → `extracted/audio/` (296 MB WAV, 44.1 kHz stereo)

12 music tracks (2–13), 78–194 s each, ~31 min total. **The music is CD-Audio**; the EXE uses
MSCDEX (`int 2Fh`). For the Amiga the tracks must be ripped on the user side (e.g. to a
compact format we choose in phase 1).

## `private/gra/horde/` – hard-disk variant (files dated 20.12.2008)

| File | Size | What |
|---|---|---|
| `horde.exe` | 503 421 | **Different build** from the CD one (code 243 035 vs 237 939 B); has **no FMV names** – video-less edition |
| `HORDE.PKG` | 2 919 988 | archive in the same format, 31 resources |
| `PART2.PKG`…`PART6.PKG` | 1.5–3.2 MB | no directory header – raw resource data (probably resources the CD version keeps inside `HORDE.PKG`) |
| `hordecrk.com`, `snoop.exe` | 857 / 2875 | small DOS utilities (crack/loader, not part of the game) |
| `diskfree.exe` | 5094 | installer helper |

Conclusion: **the CD version is the reference** (full game with FMV and CD music). The hard-disk
variant is useful as a second sample of the formats and possibly as a lighter data set.

## Executable facts (CD `HORDE.EXE`)

- MZ stub → DOS/4GW Professional (Rational Systems, 1993), LE header at `0x270CC`.
- Objects: 1 = code 237 939 B @ `0x10000`, 2 = code 321 B (16-bit) @ `0x50000`,
  3 = data 282 848 B @ `0x60000`; entry `0x24074`.
- Compiler: WATCOM C 386 (1989/1992 runtime). Watcom register calling convention.
- Video: VGA mode 13h (`mov ax,13h` + `int 10h`, no VESA) → **320×200, 256 colours**.
- Sound drivers by name: `SILENT`, `SM2`, `SBLASTER`, `MICRO`, `ULTRASND`, `BOBSOUND`;
  `FMPDriver` = REELmagic.
- Config: `horde.ini` (keys incl. `MUSIC`, `SOUND`, `DETAIL`).
- Strings visible: region names (Shimto, Alburga, Buuzal, Kar-Nyar; Plains, Tree Realms,
  Fetid Swamps, Desert, Frozen Wastes), seasons, cheat words (`turdodor`, `lootlord`,
  `trolldrool`, `loudtoot`, `dolldoor`, `rollout`, `oddrod`). Most game text lives in `HORDE.PKG`.
