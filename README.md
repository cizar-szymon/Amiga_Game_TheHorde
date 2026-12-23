# The Horde for Amigas with a Warp card

A port of **The Horde** (Toys for Bob / Crystal Dynamics, 1994, PC CD) to the Amiga 500 /
1200 / 3000 / 4000 with a **Warp** card (Warp 560, 1240, 1260, 1260 Extreme, 7060). It was
ported and tested on such cards; the fast RTG of the Warp gives the game its full speed.
Other Amigas with a 68040 / 68060 and RTG may start it, but slower. Tested on: A1200 with
a Warp 1260 Extreme (68060 at 100 MHz), AmigaOS 3.2.2.1.

The program is a new engine written in C for the 68060 and AmigaOS. It plays the game from
the files of the original PC CD: **no game data is included** (pictures, sounds, videos and
music come from your own CD).

## What it has

- The whole game: five lands, the seasons, the hordlings, building, the tax collector,
  the shop, the advisor's events, the map of the lands, the story pictures, the credits.
- The videos of the CD (decoded from the original files) in three sizes, with sound.
- The CD music (converted once on a PC with `tools/make_music.py`), sound effects;
  through AHI or straight through Paula (the settings window).
- Saved games and the options menu; mouse, keyboard, joystick and CD32 pad.
- A settings window on the Workbench: picture size, sound, videos, keys and mouse buttons.
- Own 8-bit RTG screen (320x200 x2 by default), about 20 game steps a second (the speed
  of the original) and the videos at 15 frames a second on the A1200 + Warp 1260.

## Play it

The Amiga package is in [`releases/amiga`](releases/amiga): copy `Horde-<version>.zip` to
the Amiga and unpack it with `UnZip Horde-<version>.zip -d Work:Games`, then put the CD
files into the drawers as `doc/Install.txt` says. WARP HUB installs it too.

Requirements: a Warp card with a 68060 (68040 untested), AmigaOS 3.2, an RTG card with an
8-bit 640x400 screen, AHI (or Paula), about 330 MB with the videos and the music. Controls: a
joystick / CD32 pad, the mouse, or a keyboard **connected through USB** (to the Warp card;
the Amiga keyboard works badly). The Horde icon opens a settings window (picture size,
sound, videos, the keys and mouse buttons; see `doc/Horde_en.txt`), the rest is in the
options menu of the game (F3).

The game files are **not included**: from the PC CD of The Horde copy `HORDE.EXE`,
`HORDE.PKG` and the 31 `*.VDO` / `*.VDX` videos into `data`; rip the audio tracks 2-13 to
WAV and convert them with `python tools/make_music.py RIPDIR OUTDIR` into `music`.

## Build (PC, development)

Needs MSYS2 UCRT64 with gcc, cmake, ninja and SDL2:

```
sh build_host.sh                      # -> build/host/horde.exe
build/host/horde.exe -data DIR        # the game from its title; DIR = folder with HORDE.PKG and HORDE.EXE of the CD
build/host/horde.exe -demo 1 -shot out.bmp
build/host/horde.exe -demo 0 -steps 40 -trace -shot out.bmp   # 40 logic steps of the demo, then save
build/host/horde.exe -new 0 [-seed S]  # new game on land 0 (or 1)
build/host/horde.exe -new 0 -seed 12345 -place 5 -bot -steps 3000 -shot out.bmp   # test game
build/host/horde.exe -new 0 -input FILE -steps N -shot out.bmp   # input script: lines "step hexword"
```

Without `-demo`, `-new` and `-load` the game starts at its title screen (New Game, Load Game,
Quit; 10 s without input plays the demo, any input stops it). In a game F2 opens the saved
games screen, F3 the options menu (music, sound, video, detail, quit, exit; kept in
`horde.ini` of the save directory), Esc goes back to the title; Esc at the title quits.
Input scripts (`-input`) also take `step m X Y BUTTONS` (mouse) and `step key f2|f3|esc`.
`-demo N` plays the attract-mode demo with the ported logic. Keys: P pause, N one step while
paused, arrows scroll (paused), D next demo segment, O objects on/off, S screenshot, Esc quit.
Sound effects through SDL (`-nosound` without); tests: `-strace` prints every sound started,
`-wav FILE` (with `-shot`) writes the sound of the run to a WAV file.
CD music: the audio tracks of your CD as `track02.wav` ... `track13.wav` in `-music DIR`
(default `extracted/audio`); `-nomusic` without.
Videos: the `.VDO` / `.VDX` files of the CD, read from the data folder (`-videodir DIR`
elsewhere, `-novideo` without; Amiga `VIDEO=dir`, `NOVIDEO`): the intro at the start, one
at the start and the end of each land, the advisor clips, the lost game, the victory. Any
key or button skips a video. `-vshot NAME FRAME LEVEL -shot out.bmp` (test) saves one frame.

In a new game: arrows move Chauncey (in the placement view the pointer), Z = button 1 (sword,
place, close a message), X = button 2 (item menu; in the placement view the placement menu),
E ends the placement phase. `-place N` makes the placement phase last N steps, `-god` keeps Chauncey unhurt (test), `-bot` lets a
simple test player fight.
Code paths of the original that are not ported yet are counted and printed at the end.

Amiga build (Docker image `amixcom-build` with bebbo m68k-amigaos-gcc 6.5.0b and libnix):

```
sh docker/build_amiga.sh              # -> build/amiga/Horde (the game), HordeLaunch (the settings window)
Horde DATA=dir                        # the game from its title; dir = folder with HORDE.PKG and HORDE.EXE (default PROGDIR:data)
Horde DEMO=1 SCALE=2 STATS            # demo segment, screen 320x200 x SCALE, fps in the title
Horde STEPS=600 SHOT=RAM:f.bmp        # test: 600 steps without a screen, save the frame
Horde NEW=0 [SEED=n] [PLACE=n] [BOT] [MAP] [NOVIDEO] [VIDEO=dir]  # new game on land 0-4, options as on the PC; MAP: map first
```

Keys: as on the PC (F2 load, F3 options, Esc back to the title / quit at the title; Ctrl-C
always quits), P pause, D next demo segment (`DEMO=n`). In a game: arrows, Z = button 1,
X = button 2, E ends the placement phase; joystick / CD32 pad in port 2 (read once a step);
the mouse (left = button 1, right = button 2). `SAVEDIR=dir` holds the saved games and
`horde.ini` (default `PROGDIR:`). Sound effects through AHI (the mode of AHI unit 0 in the
AHI prefs), or `SOUND=PAULA`: mixed by the game, 8-bit about 22 kHz on two Paula channels;
`NOSOUND` leaves them out. CD music: rip tracks 2-13 of your CD to WAV, then
`python tools/make_music.py RIPDIR OUTDIR` and copy OUTDIR as `music` next to the program
(`MUSIC=dir` elsewhere, `NOMUSIC` without).

## Release

`sh tools/make_release.sh` (after `sh docker/build_amiga.sh`; number `HORDE_VERSION` in
`src/core/version.h`) makes `releases/amiga/Horde/`, `releases/amiga/Horde-<v>.zip` and,
for the author's own Amigas only, a full package with the CD files in `private/` (never
published).

## Documentation

- `docs/PORTING.md` – status, tools
- `docs/FORMATS.md` – data formats
- `docs/ENGINE.md` – how the game works
- `docs/DECISIONS.md` – decisions
- `docs/INVENTORY.md` – files of the original

## Licence

The code of the port (`src/`, `tools/`, `docker/`) is under the MIT licence ([`LICENSE`](LICENSE)).
The Horde, its pictures, sounds, videos and music belong to their owners and are not part
of this repository.
