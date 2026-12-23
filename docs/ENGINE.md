# ENGINE – how The Horde works (notes from the EXE and the reference)

Addresses are linear addresses in the flat image made by `tools/le_load.py` from the CD
`HORDE.EXE` (code object at `0x10000`, data object at `0x60000`). Own words only; no
pseudocode copied from the disassembly.

## Program structure

| Area | Address | Notes |
|---|---|---|
| Entry | `0x34074` | Watcom start-up |
| Config | `0x109F4` | reads/writes `horde.ini` (`MUSIC`, `SOUND`, `DETAIL`) |
| Sound driver choice | `0x30160` | table `0x2FE64`: `SILENT`, `SM2`, `SBLASTER`, `MICRO`, `GRAVIS`; command line `/S:` and env `BOBSOUND` |
| PKG open | `0x3106C` → `0x31114` → header `0x30CB0` | `%c:%s` on the CD drive, falls back to the current dir |
| Asset by id | `0x31440`, `0x3DF00` → `0x3DAAC` | id = resource << 21 \| object << 8 \| kind |
| Handles | `0x3BB88` alloc, `0x3BE14` lock, `0x3BF48` unlock, `0x3BC1C` free | relocatable memory blocks |
| Stream (LZHUF) | `0x36AC8` open, `0x36CF8` close, `0x37E8C` write block | saved games and resource 4 |
| Video player | `0x308F8` (name → `%c:%s.vdo` / `.vdx` / REELmagic `%s.mpg`), `0x3CBF4` open, `0x3CFA8` next frame | |
| Timer | `0x3C700…0x3CB20` | PIT synchronised to the VGA vertical retrace (`0x3DA` bit 3) |

## Global game state

- Main state block at **`0x68F38`**, **0x2B82 = 11 138 bytes**; the save routine `0x2A340`
  writes exactly this block through the LZHUF stream. Flag bytes at `0x68F38` / `0x68F39`
  (bit `0x20` of `0x68F38` = demo playback, see below).
- Region names (`Shimto`, `Alburga`, `Buuzal`, `Kar-Nyar`, `Vesh`) with land kinds (`Plains`,
  `Tree Realms of`, `Fetid Swamps of`, `Desert`, `Frozen Wastes of`), seasons
  (Spring/Summer/Fall/Winter) – strings at `0x60004…`.
- Status texts: `You now have %u life`, `%u Hordlings approach.`, `GAME OVER`,
  `Village completely destroyed.`, `%s, Year %u`, `%s, Castle, $%lu`, money in crowns.

## Game flow (`main` = `0x109F4`)

1. `0x10010` hardware / memory checks; `horde.ini` = the first 4 bytes of `g_state` (option bits,
   mask `0xE0018` kept on load).
2. Play the `intro` video.
3. Loop: clear `g_state` (0x2B82 bytes), new game set-up (`0x28E64(160,100)`, `0x2B0E0`), then for
   land `0x68F40 = 0..4` call `0x103BC` (one land). Flag `0x400` = quit to DOS (writes `horde.ini`).
4. When a land is lost the failure video is chosen: `faildead` (Chauncey dead or no villagers),
   `failtax` (money `0x68F44` = 0), else `failvill`; then the loop starts again.

## Input and demo

- Each step the active **input mode handler** (function pointer `0x7EDCC`, e.g. `0x216E4` land,
  `0x21020` build, `0x2A740`, `0x2C6C0` menus) gets one 32-bit input word `0x7ED00` (layout in
  FORMATS.md). Key repeat: first after 64 ticks, then 12 ticks faster each time down to 12.
- `0x22B54` reads the word: from the keyboard/joystick/mouse, or – in demo playback (`0x7FD84`)
  – from the LZHUF stream of resource 4; `0xFFFFFFFF` loads the next snapshot (`0x22870`).
  Any real input stops the demo. Recording writes the same stream.
- **Controls of the original (live play, `0x22B54` with its argument set):** three input
  devices made at start-up (`0x10010`, `0x29104`), asked in this order until one gives a
  word: the keyboard as a joystick (`0x31E40` → handler `0x322D4`), the PC game port
  joystick (`0x31F00` → `0x32364`, only when one is found; analog, a direction past ±0x2A
  from the centre, buttons A and B) and the mouse (`0x31F78` → `0x28F64`). The keyboard
  device holds six key codes of the game's own key table (copied from `0x32038`, indexed by
  scan code; printable keys have their ASCII code, special keys 0x80 and up):
  left 0x80 (scan 0x4B, Left arrow), right 0x81 (0x4D, Right), up 0x82 (0x48, Up), down
  0x83 (0x50, Down), button 1 = 0x0A (0x1C, **Enter**), button 2 = 0x20 (0x39, **Space**).
  The word is (right − left, down − up) with bit 19 for button 1 and bit 20 for button 2,
  source 1 like the joystick. The mouse: left button = button 1, right = button 2. Fixed
  keys besides: F1 pause (0x8D), F2 saved games (0x8E), F3 options (0x8F), Esc (0x1B) the
  escape bit 0x800000. The keys are fixed in the program; there is no setup screen for them.
  The port keeps the arrows and uses Z / X for the buttons (the key standard of all ports),
  changeable in the launcher.
- The demo restarts the full game state from the snapshot (state block, objects, random seed),
  so the game is fully deterministic from (snapshot, input words). The port must keep it so:
  replaying resource 4 is the main correctness test.
- The snapshot is loaded **inside the input read of an inner step**, so the first pass on a
  new snapshot does not start like the others. Demo 0: the title sets g_state 0x20, and
  `land_run` entered with 0x20 (`0x103C7`) jumps straight into the inner loop: no saving of
  the previous flags, 1 inner step, no `land_ambient`. Later demos: the outer pass start
  (with `land_ambient` and its `rnd()` calls) already ran on the old state, and the snapshot
  then sets a new seed. Either way no `rnd()` is drawn on the new seed before the objects
  move. The port marks the first pass after a load (`step_reset`) and skips that start. Two
  extra `rnd()` calls there change every later random choice (demo 1: hordling 21 picked a
  period of 29 instead of 22 at step 18, turned 7 steps late and walked into a pond).

## Timing

- **Clock:** the RTC periodic interrupt (IRQ 8, int 0x70) programmed with rate select 9 =
  **128 Hz**. The 16-bit handler (code object `0x50100`) increments the dword at offset 0 of the
  shared real-mode block `[0x9F1F8]`; `0x33D64` reads it, `0x32FD4(t)` waits until tick `t`.
  The same block holds the keyboard state: int 9 handler at `0x50000`, key-down table at
  `+0x2026` (128 bytes, by scan code), ASCII ring buffer `+0x20A6` with indices `+0x2024/0x2025`,
  translation table `+0x2126`. Ctrl+Alt+Del is honoured (warm reboot).
- The PIT code at `0x3C700…` (synchronised with the VGA retrace) serves the video player and
  palette effects; the game logic does not depend on it.
- **Logic step:** the land loop (`0x103BC`) waits 6 or 7 ticks per step with an error
  accumulator (start 20, −8 per step, +20 when ≤ 0) – pattern 6,6,7,6,7 = 32 ticks per 5 steps
  = **exactly 20 steps per second**.
- **Frame skipping:** `0x605DC` accumulates lateness (halved every step, plus the overrun);
  when it reaches 7 the next frame is computed but not drawn (`0x605E4 = 1`). If the step was
  early, the game sleeps until the target tick.
- Amiga: 20 Hz logic from `timer.device` (ReadEClock), rendering at most 20 different
  frames/s plus palette cycling.

## Random numbers

`0x33E24` is the Park–Miller "minimal standard" generator: seed (`0x610A0`) = seed × 16807 mod
(2³¹ − 1), computed with Schrage's method (q = 127 773, r = 2 836), 0 replaced by 1. All game
randomness goes through it (`rnd() % n`), so the port reproduces it bit for bit.

## Map

- Land map **80 × 40 cells** (column 0–79, row 0–39) inside `g_state`:
  - `0x68F52`: u16 per cell, rows of 84 cells (168 bytes), row index offset by 2.
    Low byte bits 0–3 = terrain kind (0 open ground, 2 and 6 = special kinds, e.g. water),
    high byte = edge bits of the diamond (8 directions, mask `0xAA` = the diagonal halves).
  - `0x6AC30`: u8 per cell, same layout, bits 0–5 = something standing on the cell.
  - The arrays have a border of 2 cells on every side (84 × 44); cell (c, r) is element
    [r + 2][c + 2] (base `0x68F4E` for the u16 map, `0x6AC2E` for occupancy).
  - Low byte bits 4–7 of a map cell = "redraw this quadrant" flags, set by the dirty-rectangle
    pass and cleared when the ground is drawn.
- **Edge byte** (high byte): bit i = neighbour i has another terrain kind. Neighbour order
  (`0x1AB78`): up (c, r−1), up-right (c+1, odd c ? r : r−1), right (c+2, r), down-right
  (c+1, odd c ? r+1 : r), down (c, r+1), down-left (c−1, odd c ? r+1 : r), left (c−2, r),
  up-left (c−1, odd c ? r : r−1). Only neighbours inside the 84 × 44 array count.
  Setting a cell's kind (`0x1BED4`) recomputes its own byte and the opposite bit of all 8
  neighbours. After every land load (also from a snapshot or saved game) the whole map is
  recomputed (`0x27DCC`), so the stored edge bytes do not matter.
- **Variant map** `0x7EE24` (u8, 84 × 44, not saved): at land load (`0x27D04`) the random
  generator is seeded with the dword at `0x68F4A` and every byte gets the low byte of the next
  number, row by row.
- World coordinates: 32 units per column; rows are staggered – cell (c, r) has its centre at
  x = 32·c, y = 64·r + 32·(c & 1) (y is stored doubled, `world_to_cell` takes y/2).
  `0x1B3E8` converts a point to its cell with a diamond hit test (`0x1B2B4`).
- Camera: `0x6BB10` / `0x6BB12` (top-left in world units, 320×200 view).

### Ground drawing (`0x1B890`, per dirty rectangle)

- Screen position of cell (c, r) in the action view: x = 32·c, y = 32·r + 16·(c & 1), minus the
  camera. A cell is a 64 × 32 diamond made of four 30 × 16 quadrant tiles; quadrant q is drawn
  at the cell position minus (16, 16), (0, 8), (16, 0), (32, 8) for q = 0..3 (table `0x60B80`;
  the table has more entries, used by other code).
- Tile set = terrain kind (pointer table `0x7EDFC`): kinds 0–5 and 7 come from the common
  sets of resource 27 (numbers 58–63 and 64), kind 6 is the land's own set (land 0: number 65);
  8 and 9 use the set of 7 in the port (loader `0x1AF80`).
- Tile number per quadrant: kind 0 → `v & 31`; other kinds → `(v & 1) · 24 + T[edge][q]` with
  T = 256 × 4 bytes at `0x60BB0`; v = variant byte, shifted right by one after each quadrant.
- Port: `src/core/terrain.c`; demo segment 0 compared with the DOS version: all ground pixels
  equal (`tools/cmp_frame.py`), the rest are objects not drawn yet.

## Objects

Every moving or animated thing is an object in a pool (`0x71A00` full objects, `0x71A04`
small ones; `0x10E50` alloc, `0x10F44` free). Live objects are in one doubly linked list
(`0x719F8` / `0x719FC`) kept **sorted by screen depth** (y − z, overlap tests in `0x11208`);
the list is the draw order and is also used for "who is near" searches.

| Offset | Size | Meaning |
|---|---|---|
| +0x00 / +0x04 | ptr | previous / next in the depth list |
| +0x08 | u16 | flags: 0x01 updated this step, 0x02 after handler done, 0x04 after pass done, 0x08 new / dying, 0x10 moved, 0x40 not in collisions, 0x400 placed by a collision handler, 0x80 count +0x0A down each step; 0x0100 small object; high byte 0x01/0x02 no velocity, 0x40 timer fired, 0x80 period fired |
| +0x0A | s16 | life / hit points; 0 → death handler, −1 → removed at the end of the step |
| +0x0C | u8 | **think** handler index (table `0x60708`, 25 slots) |
| +0x0D | u8 | **after-move** handler (table `0x6076C`, 28 slots) |
| +0x0E | u8 | **death** handler (table `0x607DC`, 5 slots) |
| +0x0F | u8 | **collision** handler (table `0x607F0`, 12 slots) |
| +0x10 / +0x11 | u8 | rate timer: +0x10 −= +0x11 each step, ≤ 0 → +20 and "act now" flag; rate 20 = every step, 10 = every second step |
| +0x12 / +0x13 | u8 | period counter / period |
| +0x14 | u8 | object kind (used by other objects to recognise it) |
| +0x16 | u8 | number of sprite parts |
| +0x18 | ptr | collision shape |
| +0x1C / +0x1E | s16 | screen slots (−1 = none) |
| +0x20…0x29 | | previous position (copy of +0x2A…0x33) |
| +0x2A / +0x2C / +0x2E | s16 | x, y (doubled), z (height, ≥ 0) |
| +0x30 | ptr | current animation frame |
| +0x34 | 20 B | velocity: per axis a whole step (s8) plus a 7-bit fraction accumulator, so speeds like 1.25 units/step are exact (`0x117E4`) |

Step of the land (`0x1A3A0`): `objs_think_all` (`0x1A220`) runs `obj_think` (`0x19BDC`) for
every object whose flag 0x01 is clear: save the position to +0x20, rate timer (+0x10 −= +0x11,
≤ 0 → +20 and flag 0x4000), period (+0x12 counts down from +0x13, flag 0x8000), death handler
at life 0, think handler, velocity step unless flags 0x0300, z ≥ 0; then flag 0x01 set. Moved
objects with a shape go through the collision pass `0x19E20`; freed ones (life −1) are
unlinked. `objs_after_all` (`0x1A354`) first places the camera, then runs `obj_after`
(`0x19D48`): after handler, flag 0x01 cleared again for objects that are still active (handler,
dying/moved flags or a velocity) – the others sleep until something wakes them – life −1 per
step with flag 0x80, re-sorting of moved objects.

The handler tables are filled by module initialisers, which also load the module's sprite
sets (sprite-set ids in the code are global numbers: Chauncey = 16–24 = resource 16 objects 0–8):

| Init | Sprites (res.set) | Think | After | Death | Collide | Module |
|---|---|---|---|---|---|---|
| `0x13A94` | 16 (16–24) | 1, 5, 6, 15–20 | 1, 12, 13, 26 | 2, 3 | 1 | Chauncey |
| `0x16548` | 21 (38) | 2, 8, 9, 12, 14, 22, 24 | | 1 | 2 | hordlings |
| `0x183B4` | | 3 (3 variants) | | 4 | 10 (2 variants) | land-dependent creature |
| `0x17098` | | 4 | | | | |
| `0x255FC` | 44 | 7, 21 | 3, 15–18 | | | |
| `0x26824` | 19, 28 | 10 | | | | |
| `0x27910` | 31 | 11 | 9 | | | |
| `0x2422C` | 17 (25, 26, 30–32) | 13 | 20, 24 | | 5, 6, 8 | projectiles / effects |
| `0x29B14` | 45 | 23 | 11, 25 | | 9 | |
| `0x262D8` | 25 | | 4 | | 7 | |
| `0x25C0C` | 24 | | 5 | | 4 | |
| `0x17328` | 22 | | 6 | | | |
| `0x270EC` | 27, 32, 29, 36 (land sets) | | 8 | | | |
| `0x17738` | 23 | | 19 | | 3 | |
| `0x1F044` | 17 (27–29) | | 14 | | 11 | |
| `0x19938` | 17 (33–35) | | 21 | | | |
| `0x2F218` / `0x227C0` / `0x2F8CC` | 36 | | 22 / 23 / 27 | | | |

Tool: `tools/obj_tables.py` prints the tables from the code.

## Chauncey (module `0x13A94`, think `0x12BA4`)

Handlers: think 1 and 0x14 = `0x12BA4`, 0x0F = `0x12A5C` (sword swing), 0x10 `0x13220`,
0x11 `0x12388` (dizzy), 0x12 `0x12BA0`, 0x13 `0x122C4`, 5 `0x18E6C`, 6 `0x13424`; after 1 =
`0x13504`, 12 `0x13634`, 13 `0x11ED4`, 26 `0x11AE0`; death 2 `0x18E18`, 3 `0x11FC4`; collision
1 `0x136D0`. His object has the "no velocity" flag, so the think handler moves him itself.

**Velocities** (`0x117CC…0x119D4`, 20 bytes at object +0x34): angle (0–63, 0x40 = still), then
per axis value in 1/128 units, whole part, sign, 7-bit fraction and fraction accumulator; one
step adds whole + sign·carry of the accumulator. Directions 0–7 start up and turn clockwise
(the angle comes from an arctangent table `0x606B0`; the direction velocity from a −cos table
`0x60630`, only its sign is used, so diagonal moves have the full speed on both axes).

**One step of think 1** (`0x12BA4`, `0x124F0`):
1. Count down the item timer `0x6BAC2` (at 0: swing counter and item cleared) and the timers
   `0x6BAC4/6/8`.
2. Facing = frame of part 1: 0–7 standing, else (frame − 8) / 10, else from the velocity.
3. Input dx = byte 0, dy = byte 1 of the input word (signed); none in build mode.
4. Cell under him (`world_to_cell(x, y/2)`, `0x1B3E8`: tries (x/32, y/2/32) and its right /
   lower neighbours with the 4-edge test `0x1B2B4`, table `0x60B90`; returns −1 outside, or the
   kind 2/6 when he is on the shore strip of such a cell). Speed by its kind: 1 → 0x380,
   4 → 0x140, 6 → 0x180 (0x280 on its shore), water 2 → swimming at 0x140 (after handler 0,
   timer 10, flag 0x5000, `0x120C8`) unless on the shore, a hordling cell, item 0x0D or frozen
   Vesh water; houses (7–9 with occupancy 9–11) → `0x27274`; else 0x280. Item 0x0D → 0x200,
   speed bonus `0x6BAC4` and cheat flag `0x10000000` double it. Nothing blocks on the terrain;
   objects block through the collision pass.
5. Direction from (dx, dy). No input, or a direction other than the facing (when walking):
   velocity cleared and the result is 8 + direction (he turns one step per 1/20 s). The same
   direction as the current velocity keeps the velocity (and its accumulators) unless the
   speed changed; another one sets it new.
6. Move by one velocity step, keep inside the land area (`0x6BAA8`: x, y, w, h); on a hordling
   cell `0x191FC` + `0x14548`, on kind 3 `0x130C8` (hurt) – both by the cell before the move.
7. Frame of part 1: walking 8 + 10·dir, phase +1 each step (10 phases; footstep sound at
   phases 1 and 6); turning: facing ±1 towards the wanted direction (shorter way, 4 = turn
   left) as walking phase 0; stopped: the standing frame of the facing; swimming 0xB3–0xC0, one
   frame per timer tick. Part 0 advances by one frame whenever part 1 changes.

**Sword** (after handler 1, `0x13504`): button 1 newly pressed (latch bit 0x80 of `0x6BAA0`),
not in build mode, hordlings active (g_state 0x80, set by their think handlers each step) and
no item: swing counter `0x6BAC0` += 10, velocity cleared, period 8, think 0x0F, frame
0x58 + facing. Think 0x0F turns the frame 0x58…0x5F one step per step (a spin); when the period
fires, with counter ≥ 20 and `rnd() % 100 ≤ counter` he gets dizzy (think 0x11, period 40, frame
0x80), else back to think 1 and the standing frame. The counter drops by 1 every step.
Dizzy (`0x12388`): the stars turn on the timer (frames 0x80…0x87), the counter keeps
dropping; when the period fires: no timer, no period, no velocity, standing frame 4, think 1
(0 when life is 0).

**Camera** (`0x207AC`, `0x20594`, from `objs_after_all` before the after handlers): view
top-left = (x − 160, y/2 − 100), kept inside the land area. The status panel is redrawn at the
start of the step (`0x1F95C` from `input_step`), so its radar shows the positions before the
move.

Port: `src/core/vel.c`, `world.c`, `chauncey.c`, `step.c`. Demo segment 0, steps 0–63 (until
the first button-2 press switches to placement mode): the DOS frames at steps 24, 40 and 54 are
equal to the port in all 64 000 pixels.

- Water in Vesh (land 4) is frozen except in season 1 (he slides: `0x6BAF0`, not ported yet).
- Life is +0x0A of his object (62 in demo segment 0).

## Map occupancy and season accounting (tentative)

`0x1CF54` counts the occupancy codes (`g_map_occ & 0x3F`) of all 80×40 cells:

| Code | Counted as (guess) |
|---|---|
| 2 | crop fields; fields on non-plain terrain counted separately |
| 3, 4 | counter 5 (low/high half) |
| 5, 6 | counter 6 |
| 7, 8 | counter 4 |
| 9–11 | counter 2 – houses (same codes let Chauncey enter, see above) |
| 12–14 | counter 1 |
| 0x1A | counter 7 |

End of season (`0x1D970`): income = 25 × good fields + 4 × houses (8 × with the "more tax"
decision, `0x6BAB0` = 2); the summary screen shows the changes of each counter against the
previous season (`0x6BACC`) and the money `0x68F44`; `0x68F48` is an expense.

## Sprite set registration and object drawing

- **Registration table** `0x824D0` (u16 count) + `0x824D4` (pointers to frame 0 of each set).
  `0x2A134` appends the sets given as a 0-terminated argument list and returns the index of the
  first one (counted from 1); `0x2A17C(n)` drops sets from the top down to n (stack).
  Objects store frames as **`frame << 16 | index`** in saved games and demos (`0x2A240`
  converts both ways); at run time they hold frame pointers. Frame of a set = n modulo the
  frame count (`0x31C7C`).
- **Order** (snapshot load, first time in a program run): `0x102A8` registers once per run –
  Chauncey (`0x13A94`, res 17 sets 16–24), projectiles (`0x2422C`: res 18 sets 25, 26, 30, 31,
  32; then `0x1F044`: 27–29), `0x17328` (res 23 sets 41–46), `0x17738` (res 24 sets 47, 50, 51,
  48, 49), `0x25C0C` (res 25 sets 52–54), `0x262D8` (res 26 sets 55–57), `0x19938` (res 18 sets
  33–35): 37 sets. Then the land (`0x1B020`): 5 + 8 sets (land 0: res 28 sets 66–70, 71–78),
  `0x270EC` 6 sets (81–86), `0x26824(0)` 2 sets (79, 80), land 3 one more (`0x2F8CC`).
  Then `0x16548` (hordlings): 3 sets per bit of byte `0x6BB16` (extra block + 0x5A) through
  `0x2A068` – bit 0 res 22 sets 38–40, bit 1 res 43 sets 197–199, bit 2 res 44 sets 200–202,
  bit 4 only on lands 2 and 3; bit 3 and the calls for lands 1 and 4 still open.
  Checked: every index used by the objects of both demo segments falls into a set of the
  matching kind, and the drawn frame matches the DOS version.
- **Screen slots** `0x6BC38` (20 bytes each: type, x, y, frame pointer or frame list, count).
  An object has a sprite slot (+0x1E) and a ground-layer slot (+0x1C). `0x1F45C` fills them:
  - sprite slot: parts 1 … n−1 of the part list (+0x30; part 0 is not drawn) at screen
    (x, (y − z) / 2), each frame placed by its own hot spot;
  - ground layer (only when g_state bit 2 is set, object flag `0x1000` is clear and the shape
    +0x18 is set): the shape's set, frame = frame number of part 1, at (x, y / 2) – e.g. the
    soil patch under crops.
  Object flag `0x2000`: only the ground layer.
- Draw order: the object list is sorted by y − z; drawing goes from the far end (small
  y − z) to the near end. Saved games and demos store the list near → far.
- **Re-sort of one object (`0x11208`, object, mask).** There is no full sort: an object is
  moved to its place when it moved (`obj_after` with mask 0x10, objects that moved this
  step themselves are passed over), before a late think (`0x1A2E4`, mask 0) and when it is
  made (mask 0). The scan starts above the object at the first one 0x81 deeper (not
  masked), the object is unlinked, then the list is walked towards the far end:
  - an object nearer (larger y) moves the place behind it; the first one not nearer is
    the place; the walk ends 0x80 behind the object, or at a new object of the other
    think pass;
  - where both have a shape, their z ranges and frame rectangles overlap: if the pixels
    meet (shape test with limit 1; with mask 0x10 only when one of them has flag 0x40,
    and then with the small spark shape `0x7ECF8`) the higher top (z + height) goes in
    front, a lower one behind, the place is kept for equal tops; if they do not meet, the
    direction from the other object decides (angle ±8 of north: behind; else, outside
    the southern 0x20–0x30, behind when the shape test meets the other one moved up by its
    height); otherwise the place is frozen there (in front of it). With mask 0x10 the
    first such object ends the walk;
  - it returns the last object whose pixels it met (used by the push apart `0x11654`).
  Quirk kept: when the object is frozen before any place was found, it goes to where the
  walk ended.
- The ground-layer slot has the mode word `0xC60302`: every pixel of the frame is drawn in
  colour 3 (dark grey), so the frame of the shape's set (the collision silhouette) becomes
  the shadow. Fences show it: their shape frames are not all value 0.
- Port: `src/core/anim.c`, `src/core/object.c`. Demo segment 0 against DOSBox: 95.4 % of
  the pixels equal; the rest is Chauncey's pose (the DOS frame is a few steps later), water
  colour cycling and the status panel.

## Colour cycling (water)

`land_run` (`0x10711`) starts a task (`0x3381C` → `0x33734`, a cooperative thread on the RTC
clock): every **12 ticks of the 128 Hz clock** (≈ 10.7 Hz) the next block of a blob list is
copied into the palette and the DAC is updated (`0x3844C`). Block = `u8 first, u8 last`, then
(last − first + 1) RGB triples, 6 bits each; the list is the blob object after the land
palette (land 0: res 28 blob object 10, 8 blocks for colours 24–31). Land 4 in season 1 uses
the extra palettes of the land palette object instead (blobs 1…n−1). The phase depends on
real time, not on the game step. Port: `src/core/palcycle.c`; the DOS frame at the demo
start equals phase 3 in all water pixels.

## Status panel (action view)

A 40 × 41 picture (`0x7FD58`, built from set `0x2000D01` = res 16) in a screen slot in the
bottom right corner (319 − w, 199 − h). Pieces (`0x1F900`, `0x1F95C`, `0x2EC74`):
- frame 0 (frame) and frame 3 (heart) at the panel origin, each by its hot spot;
- Chauncey's health (object +0x0A) as `%u` in the small font (`0x2000C01`), right-aligned
  to x = 36, baseline y = 9, colour 74, over a cleared box (11, 2, 25 × 7);
- radar: window (3, 12, 34 × 26) cleared to colour 0; the number in byte `0x6BB18` (extra
  block + 0x5C) at (1, 7) in colour 114; a 2 × 2 dot per object near Chauncey (|dx| < 0x1E1,
  |d(y − z)| < 0x259, not freed, flag 0x40 clear): kind 2 colour 153, kinds 16–23 colour
  208, at (x·34/960 − rx − 1, y·26/600 − ry − 1) with rx = cx·34/960 − 17, ry =
  cy·26/600 − 13 (y = stored y); Chauncey last at (16, 12) in colour 176;
- weapon icon by the low nibble of `0x6BAA0`: 0 → frame 5, 0x0B → 6, 0x0D → 7.
- The low byte of the colour words passed to the drawing calls (`0xA34A`, `0x6072`, …) is
  the palette index. Small font text: glyph pixels take the text colour, advance = glyph
  width + 1; right-aligned text starts at x + 1 − total advance.
- In placement mode (g_state bit 0x40) the panel shows the money (`0x2D9A4`) and the season
  picture instead – not done yet.
Port: `src/core/hud.c`, all 1640 panel pixels equal to the DOS frame.

## Item menu and overview map (button 2)

**Land loop passes.** `land_run` (`0x103BC`) runs an outer pass that saves g_state as
"previous flags" (`0x68F3C`) and calls the ambient effects once, then an inner loop of
1 step, or **4 steps while the item menu is open in the action view** (g_state 0x1000
without 0x40). Every inner step reads one input word (`0x186C4`) and draws a frame; the
panel (`0x1F95C`) is updated on the first one. Objects move only on the first inner step;
the other three only move the camera (`0x207AC`), so with the menu open the world runs at
a quarter of the speed. When bit 0x1000 changed during the input (menu opened or closed)
the rest of the step is skipped (no objects, no drawing) unless bit 2 (full redraw, set by
a view change) is set, which restarts the inner loop. A change of bits 0x40/0x80/0x400
leaves the loop (mode changes, end of the land).

**Input word repeat** (`0x186C4`, for non-mouse input): when the word equals the previous
one and the repeat tick (`0x7EDD4`) has passed, the previous word is cleared – the held key
counts as pressed again – first after 64 ticks of the 128 Hz clock, then 12 ticks sooner
each time, down to 12. "Newly pressed" everywhere means: bit set now, clear in the
previous word (`0x6BB0C`).

**Opening** (`0x216E4`, land input): a newly pressed button 2 opens the menu in placement
mode, or in the action view when Chauncey's after handler is the normal one (1) and he is
not carrying item 13; never in scenario 13 (`0x6BAB0`). The previous word is set to
`0xFFFFFFFF` (nothing counts as newly pressed in the first menu step); the cursor
(`0x6BB1B`) starts at the selected item (`0x6BB1A`), or at 0 in the options menu (0x2000);
input mode `0x2DFFC`, g_state |= 0x1000; the pointer position is saved and the pointer
centred.

**Menu input** (`0x2DFFC`): a newly pressed button 1 or 2 confirms or closes (`0x2DE0C`).
Otherwise a vertical direction that differs from the previous word's switches the view:
up in the action view opens the overview (`0x20CBC`), down in the overview closes it
(`0x20D98`). Otherwise a horizontal direction (not equal to the previous one) moves the
cursor: action view items 0–15 with wrap-around, skipping items not owned (bit n + 8 of
`0x6BAA0`), items 1, 2, 9, 10, 15, and 5 in scenario 7; placement items 0–12 with their own
rules (land, owned-item bits); options 0–5. A moved cursor plays a sound and redraws the
panel.

**Confirm / close** (`0x2DE0C`): with button 1 the item under the cursor is used through
`0x11C00` (refused when it returns a negative price: pointer centred, menu stays open) and
becomes the selected item; in placement mode item 12 just closes. Then g_state 0x1000 is
cleared and the input mode returns to the land (`0x216E4`); when the menu was opened over
the overview it goes back to the action view, except after choosing item 5 or 14 with
button 1, which switches to the build input mode `0x21020` (below). The cursor is reset
to the selected item.

**Item prices and effects** (`0x11C00`): prices of the action items are a table of 15
words inside the code at `0x11A54` (placement items: 13 words at `0x11A72`, some ×1.5 in
land 4, some refused by counters). Asking for the price returns it negative when the money
is short (scenario 11 makes item 5 free). Using an item first pays through `0x2EC4C`
(refuses when the money is short; g_state 0x80000000 = everything free) – except items 5
and 14 with enough money, paid later when placed; a full-health Chauncey refuses item 6.
Effects: 0 sword back (item time and swing counter cleared), 4 speed bonus 600 steps,
5 / 14 open the overview, 6 +25 health (up to `0x6BAB4`), 11 / 13 carried items for 600 /
200 steps, others call their own routines. Every use sets the button latch bit 0x80.

**Overview** (`0x20CBC` on, `0x20D98` off, both end in `0x20B84`): bit 1 of g_state
(on: clears 4 = shadows and 0x200; off: sets 4). The camera becomes Chauncey's position
/ 8 − (160, 100), x forced to 0 (the whole land is 320 pixels wide), y clamped to 0..120.
`0x20B84` frees all ground-layer slots, sets the full-redraw bit 2 and switches the ground
drawer to `0x1C09C`: every cell is one frame of its kind's tileset – kind 0 frame 0x20 + low
nibble of the variant byte, other kinds frame 0x30 + bits 1, 3, 5, 7 of the edge byte –
at (4·c − 4, 8·r + 4·(c & 1) − 4), drawn with its hot spot ignored like the big tiles.
Cells whose 7 × 8 box misses the playable area (`0x6BAA8`, divided by 8) are not drawn.
Objects show part 0 of their list (not drawn in the action view) at (x / 8, (y − z) / 8);
in the overview only objects inside the playable area, and hidden ones (flag 0x2000) only
when they are hordlings. In the overview the camera does not follow Chauncey.

**Menu panel** (`0x2DA88`, `0x2D9A4`): panel frame 1 (yellow border), the coin (frame 4)
when the money is below 10000, the money `%u` right-aligned to x 36 at baseline 9 in
colour 74 over a cleared box (3, 2, 33 × 7), the picture of the item under the cursor
(set `0x2000E01`, frame n, or n + 16 dimmed when it cannot be bought) and, for a non-zero
price, the price right-aligned at (36, 19) in colour 74 or 199.
Port: `src/core/menu.c`, `step.c`, `hud.c`, `terrain.c` (`terrain_draw_overview`),
`object.c` (`objects_draw_overview`). Demo 0: menu frame (c16) 99.9 %, overview (c17)
99.9 %, back in the action view (c18 = step 110, c19 = step 131) 100 % – the differences are
objects whose logic is not ported yet (cow, hordlings).

## Build mode (items 5 and 14 on the overview)

**Pointer** (`0x6BB04`, extra block + 0x48: x, y on the screen, kept inside 0..319 ×
0..199 by `0x28E64`). Every view change (`0x20B84`) puts it on Chauncey: in the overview at
(x / 8 − camera x, y / 8 − camera y), in the action view at (x − camera x, y / 2 −
camera y).

**Joystick pointer** (`0x212E4`, outside the placement view; with the mouse the driver
moves it): no direction resets speed `0x6BB3C` to 0 and the delay `0x6BB3E` to 8. A held
direction takes 8 from the delay; when it drops below 1 the speed grows by 1 (at most 8)
and the delay becomes its old value + 0x20, so the speed grows after 1, 5, 9 … steps. The
pointer moves by direction × speed and is kept over the playable area: (pointer + camera)
× 8 must lie inside `0x6BAA8` (y doubled), else it is put on the area's edge.

**Edge scrolling** (`0x20E38`): a pointer closer than 4 (x) / 8 (y) pixels to the screen
edge in the overview (32 in the action view) scrolls the view: left / right first, then
up / down, `0x206A4` moves the view centre ((camera + (160, 100)) × 8) by 64 land units
in that direction (−cos table `0x60630`) and takes the camera of the new centre
(`0x20594`: x / 8 − 160 forced to 0, y / 8 − 100 clamped to 0..0x74). While it scrolls
g_state 0x200 is set and the pointer frame (set `0x824BC`) is 1 up, 2 right, 3 down,
4 left; otherwise 0.

**Input** (`0x21020`): without money for the item (item 14: below 50 or no money at all;
item 5: below 50 outside scenario 11) and no meteor pending (`0x6BABC`) the mode ends at
once. Otherwise a newly pressed button 2 ends it (not while a meteor is pending); else the
pointer moves, and without a new button 1 the edge scroll runs. Button 1 takes the land
position (pointer + camera) × 8; outside the area or with radar number `0x6BB18` = 0
nothing happens.
- Item 14 (meteor): only when Chauncey is on think 1 and 50 can be paid; `0x23B98`
  makes a falling object (kind 0x1D) aimed at the position and sets `0x6BABC` = 60 (90 in
  the placement view); the mode stays (not ported yet).
- Item 5 (teleport): when Chauncey is on think 1, the position is in another 8-unit cell
  than his and 50 can be paid (free in scenario 11): `0x12310` puts him there, moves him
  out of anything he overlaps (`0x11654`, below), ends the mode, sets frame 0xAB of
  part 1, think 0x13, no after handler, and plays a sound. Think 0x13 (`0x122C4`) shows
  frames 0xAB … 0xB2, then frame 4 and think 1.
- Any other button 1 (teleport refused) ends the mode.
- **Push apart (`0x11654`, object, dx, dy, repeat).** The re-sort of one object in the list
  (`0x11208`) with mask 0xC0 also reports an object it overlaps: scanning from above it
  (past a depth gap of 0x80) down to 0x80 below it, the last object without flags 0x40 /
  0x80 whose z range, frame rectangle and pixels (the shape test `0x347DC` with limit 1)
  meet its own. If there is one, the object is moved as if it had come from (dx, dy) away
  (y halved) to where it is now, and stops where the shape test finds the first contact:
  the teleport uses (0, 100), so Chauncey ends up just south of a tree or a building. With
  `repeat` this goes on until nothing overlaps (the original has no limit; the port stops
  after 64 tries). The object is marked as moved.
Ending the mode (`0x21000`): overview off, land input mode, menu cursor = selected item.

**Pointer picture** (`0x1F218`, the pointer's screen slot): only when the menu is closed,
g_state 0x800 was clear, bits 0x40 / 0x80 did not change and the scenario is not 13. In
the overview or placement view without scrolling (g_state 0x240 clear) the slot shows
Chauncey's map picture (part 0) at the pointer – the place he would teleport to; while
scrolling the pointer set `0x824BC` with the direction frame, drawn only for the mouse
(joystick slot type 0x0C is not shown; the action view never shows it with the joystick,
and there the pointer is put back on Chauncey). The panel shows the menu panel with the
selected item and its price (`0x2DA88`).
Port: `src/core/menu.c` (`build_input`, `pointer_part`), `chauncey.c` (`chauncey_teleport`).
Demo 1 (item 5 chosen at step 44, teleport at step 75): overview with the pointer 99.2 %,
after the teleport (step 78) 97.5 % equal to DOSBox; the rest are the cow, hordlings and
water colours.

## Life around Chauncey (`land_ambient` 0x1A3A8)

Runs once per outer pass of the step loop (not in scenario 13). It draws random numbers
every step, so it must be ported exactly for the rest of the game to stay in step.

- Unless the previous step had g_state 0x800: in the action view (g_state bit 0 clear) it
  walks the cells around Chauncey's cell, 4 columns left and right and 3 rows up and down.
  An empty cell of water (land 4 only in a season with `season & 3 == 1`) or of kind 6
  (lands 3 and 4) draws one random number; when it divides by the chance (water 3200,
  kind 6: 200 on land 4, else 25600) a small object starts there: two parts, think 5,
  rate 20, life 9 (water) or 8 (kind 6). A water ripple uses Chauncey's set 6 (set number 7: 0x7ED08 holds 1), frame 14 or
  23 (bit 16 of the same random number). It is linked just above Chauncey in the list and
  then moved to its place by depth. Think 5 advances the frame on every timer tick; the
  life counts down to 0 and the object is freed.
- Then on land 2 one draw `% 100`, on land 1 one draw `% 40`: a zero starts a critter
  (0x18428) near Chauncey.
- Then it walks the objects within 200 of Chauncey (depth window 200 around his row):
  a cow within 50 in both directions draws `% 100` for a moo; an object of kind 0x18 (bush)
  on land 0 on an empty grass cell draws `% 200` and, when that is zero, one more number:
  an even one lets a bird fly up from the bush. A kind-0x18 object on any other cell is
  killed.

Critters (0x18428): at most 6 at a time (high word of 0x6BAE8, kind-0x1A objects counted
in the low word); full object with two parts, life 2, think 3, death 4, sets "land base +
4" (moving frames) and "land base + 5" (shadow), base = the number of the first of the six land
sets (0x824B0). Land 0: a bird at the bush. Land 1: a frog at a random point of an ellipse
(175 × 350) around Chauncey, only on an empty grass cell, collide handler 10. Land 2:
another kind (0x17B14, not ported). Death 4 lowers the counter.

- Bird (land 0, think 0x178D4): lives only within 200 / 540 of Chauncey. Sitting (flag 0x200)
  it draws `% 60` each step to fly off. Flying, it changes its height by `% 24 − 12`
  (0 to 140, bounced), lands with odd luck on a non-water cell when it reaches the
  ground, else hops by `% 6` in the direction of the last draw and sets its speed in one of
  8 directions.
- Frog (land 1, think 0x17E24): sits and turns (frames 32–63, 8 per direction); every
  20 steps it looks for anything within 40 (not another critter, not a building); when
  something is there, or the cell is not empty grass, it jumps away (speed 0x200, upward
  speed 0xA0, frames 0–31) and lands at height 159 at most.

## Hordlings (think 2 / 9, death 1)

Hordling type = kind − 0x10. Each type has a module record (0x16 bytes from 0x7ED0C, filled
by 0x2A068 at registration): first set number and three frame numbers – `walk` (8
directions of walking frames; also where the hit death starts), `b` (end of that death, start
of the second death kind) and `swim` (drowning frames `swim`…+8 or +9…+17, swimming
frames +0x12…+0x1F). Walking frames per direction: 10 for types 2, 4, 6, else 20. Speeds per
type: table 0x606F4 in the EXE.

- **Think 2** (0x15534): marks g_state 0x80 (hordlings about). Type 1 only acts on its
  timer tick (otherwise it just "turns"). Then the walking routine 0x14CB8.
- **Walking** (0x14CB8): every call advances the walking frame. While flag 0x200 is set the
  hordling turns one direction per call towards its velocity direction and does nothing else.
  When its period fires inside the play area it picks a direction (0x14238, also resets the
  period to 20–29 steps): the nearest of Chauncey, a cow, a crop or building (kinds 1–4,
  9–15, not dying, within 1000) – type 2 prefers cows and buildings 9–11, types 0–2 prefer
  Chauncey; with nothing in reach (3 of 4 times) or when standing, it heads for the middle
  of the land (0x500, 0x500), one in eight times turned by one. The cell under it decides:
  water (or kind 6 for types 5 / 6 on lands 2 / 3) turns it into a swimmer (think 9, period
  30); a crop cell (kind 3) is trampled and the hordling dies unless it is type 1 or 7; a
  building cell is entered (0x27274). Then up to 20 tries of a direction: the move two
  steps ahead must stay inside the area (else a random diagonal not tried yet, or, from
  outside, straight back in), and must not step onto a cell of kind 10 or occupancy 6
  (types 2 / 6 also avoid kind 3 / water) – then 0x14A74 turns it round the cell.
  Type 1 giggles one time in 600.
- **Think 9** (0x14590) swimming: when its period fires on an open water cell inside the
  area the hordling drowns (life 0, the cell's occupancy becomes the hordling kind).
  Otherwise it keeps walking without picking directions; back on land it becomes think 2
  again; in the water it cycles the swimming frames and a splash (Chauncey's set 6) is
  started on the first one.
- **Death 1** (0x1557C): runs while the object has flag 0x80; the first call (collide
  byte still set) picks the animation – drowning, `b` (collide 6) or the hit death `walk` –
  lowers the hordling counter (byte 0x6BB18), clears handlers and velocity, timer 20 (10).
  Each later call advances one frame on the timer and keeps life at 1; at the end the
  hordling stays as a body (height 1, no handlers).

## Collisions (`0x19E20`, handlers table `0x607F0`)

**When.** In the think pass every object that moved (flag 0x10), is not hidden (0x40), lives,
has a collision shape (+0x18, a frame) and has not been placed by a handler yet (0x400) is
tested right after its think, with mask 1. The after pass (`0x1A354`) runs the after
handlers; an object that has not been updated in this step (new objects at the tail) is
handled by `0x1A2E4`: from it to the tail every such object is thought (and re-sorted), then
from the tail back up each is tested (mask 3) and gets its after handler. After the loop the
same is done from the tail while the tail has not been through its after handler.

**Neighbours.** From the object's place in the list the scan goes up while the depth before
the step (y − z) of the objects is within 0x78 of its own, then down until an object is more
than 0x78 behind it. A neighbour that has none of the mask flags is updated first. Pairs are
skipped when |Δx before the step| > 0x78, their heights (z … z + height) do not overlap,
the neighbour is hidden, has life 0 or no shape, or both have flag 0x800 and the same kind.
Chauncey's kind is 0x0F (saved games store 0xFF; the loader `0x22A04` changes it), the same
as the hit shape of his sword, so the sword never touches him.

**Swept test** (`0x347DC`). Both shapes move in a straight line from their position before
the step (or the present one when flag 2 is set) to the present one. After a quick test
whether the boxes can meet at all, the first and last 256th of the step where they may
overlap are computed; `0x343F8` then walks both moves with a Bresenham pattern in 256ths and
tests the boxes (`0x342CC`) and, when both frames are RLE (flag 0x4000), the drawn runs of
the rows that overlap (`0x41D74`: literal and fill runs are solid, skips are not; frame flag
0x8000 mirrors). The result is the sub-step of the first contact (1 = touching from the
start, up to 257) and the last free positions of both objects.

**Reaction.** When the contact was not at the start, each object that moved first checks its
other neighbours up to its own contact sub-step (a nearer contact wins). Then flag 0x400 is
cleared on both and the collision handler of each is called with (sub-step, itself, its
contact position, the other, the other's contact position). A handler that sets 0x400
accepts the contact position: the object is moved there and, if that changed its position,
tested again against the rest. Handlers:

| Index | Address | Objects | Reaction |
|---|---|---|---|
| 0 | `0x19BC8` | default | stop at the contact unless the other counts its life down (0x80) |
| 1 | `0x136D0` | Chauncey | coin (kind 0x1C): money += its value. Hordling (not 0x2000) or a weapon (collide 5–7): damage – collide 6: 10, 5 / 7: 5, else table `0x11A8C` by hordling type (8, 40, 8, 8, 6, 20, 30, 40) – a spark, type 4 (kind 0x14) steals up to 10 money, and `0x121C0`: damage collected in 0x6BACA, thrown back from the other (speed damage/10, 1…4, × 1024; with 2+ also upwards), think 0x10. Else stop; bumping into a still object while walking: after handler 0x0C |
| 2 | `0x157C0` | hordlings | weapons (collide 5–8): damage collide 8: all life, 5: 10, 7: 5, 6: 2 (20 against kind 0x19, all life from after handler 0x16, none for type 7); halved for type 1 unless the other is kind 3. Fatal: flags 0xC0, its collide index becomes the weapon's (death animation); a sword kill drops a coin with a chance by type (5, 30, 20, 75, 5, 20, 10, 20 %) worth one of 25…1000. Other objects: stop (not against kinds 1–4 or think 10) and, against kinds ≥ 0x0F while walking, a new random direction |
| 3 | `0x18EF0` | crops, buildings, trees | hordlings (kinds 0x10–0x17) do damage by type (table `0x188B8`; types 1 and 7 (unless collide 7) 0x12C0 against all but kind 3), a spark one time in 10. A building (kinds 0x0C–0x0E) that will fall leaves a ruin first (`0x26D18`). Objects of kinds 1–4 (on a killing hit, kind 2 on any hit) and ruins are taken by the hordling (`0x13C10`; kinds 2–4 go through `0x18BD8` first). Otherwise the damage is taken from the life; at 0: kinds 5 / 6 keep their frames, kind 7 as it is, others show the last frame of their set (the wreck); then `0x18BD8`. Kind 0x1A disappears when anything but a hordling touches it |
| 5, 8 | `0x22F50` | sword hit shape, thrown things | the sword's shape is removed when Chauncey has stopped swinging; spark on a hit |
| 10 | `0x18234` (land 1) | frogs | killed by kind 8, else stop |

**Destroyed objects** (`0x18BD8`): the cell's occupancy is cleared (kinds 5 / 6 also update
the neighbouring wall pieces, `0x17364`, and in the placement view selling gives money back),
life 0 and counting down, so the death handler runs: **death 2** (`0x18E18`) keeps the
remains – life 1, no handlers, flag 0x40 (out of the collisions), height computed again
unless it is a building. **Ruin** (`0x26D18` for buildings): small object at the same place
and of the same kind, life 120, frame 0 or 8 (random) of the first set of `0x26824`
(`0x824AC`), shape = last frame of the second, think 10 (8 frames cycling on the timer;
in the placement view it does more), collide 3.

**Taking** (`0x13C10`, the hordling takes object o): o gets life 0 counting down, flags 0x40,
no handlers. The hordling: velocity cleared; unless o is of kind 0 / 1 it is put on o's place
and remembers it in its velocity words (+0x36 x, +0x3C y, flag 0x200: think 0x0E puts it back
there each step until it stays); byte +0x17 = o's kind << 4; flag 0x1000; think 0x0E; period
by kind (3: 40, 4: 20, buildings 15, else 10); timer 20; part 1 = the fight cloud (set
0x7ED08 + 5). **Think 0x0E** (`0x15F3C`): the cloud runs frame by frame; at the period the
hordling eats (last 8 frames of its first set, `0x7ED12` + 22 × type, on the timer, period
40 + rnd % 20); at the next period it walks on: think 7 / 0x0B / 0x17 / 2 by type 3 / 4 / 7 /
others, speed of its type in direction 4, and a building it ate counts as lost (`0x16AFC`:
`0x6BB19`, the number of buildings counted by `0x188C8` when the hordlings come; at 0 the game
is over, "Village completely destroyed").

**Crops** (`0x27274`, cell occupancy 9…11, from the walking code of Chauncey and of the
hordlings): a hordling eats the crop (`0x18BD8`, kind 0, no handlers; on lands 1–4 one time in
about 18 it drops a kind-0x1A object, `0x19228`). Chauncey tramples it: the crop is hidden (flag
0x2000) and gets after 8; four small pieces (frames 1…4 after the crop's frame, at ±16 around
it, life 1 counting down, after 8). **After 8** (`0x26ED4`): while Chauncey is on the cell the
pieces stay (life + 1); when he leaves, the crop is shown again (frame 15 of its set
`0x824B0` + kind − 9) and the pieces go.

**Sword.** Starting a swing (after handler 1, `0x23024`) creates a small object without
parts: shape = the frame before Chauncey's shadow (a 69×55 disc), at half his height, height
8, life 8 counted down, think 0x0F (follows Chauncey's position before the step), collide 5,
kind 0x0F. **Spark** (`0x22DF8`): small object, think 5, where the weapon's path meets the
target's shape. **Hit Chauncey** (think 0x10, `0x13220`): frames 0x60 + 4 × direction away
from the hit, a bounce on the second frame, then `0x130C8` takes the collected damage from
his life and sends a heart (after handler 0x0D) up for every 5 lost; life 0 → think 0x11.

## Video

Advisor clips (`.VDO`) are chosen by name: `no_tax`, `morecrop`, `noarcher`, `mercfees`,
`lesshord`, `morevill`, `no_tport`, `lessvill`, `morehord`, `flood`, `maxtport`, `money`,
`meteor`, `lesscrop`, `more_tax`, failures `faildead`, `failtax`, `failvill`; story `.VDX`:
`intro`, `segue0%u`, `segue1%u`, `pirate0/1`, `victory` (`pirate0` is also an advisor
clip of the table at `0x60820`).

- **When:** `intro` once when the program starts, before the title (game_main `0x10A58`);
  `segue0N` at the start of a new land (`0x2B940`, then the map; not for a loaded game,
  g_state `0x20`); `segue1N` at the end of a land, after the map back to the castle and
  0x100 ticks (`0x2B984`), `victory` instead on land 4 (then the credits); the advisor clip
  after a summer (`0x1A888`, music stopped by `0x10220(1)` first); after a lost land
  (g_state `0x400` without `0x20`) `faildead` when Chauncey's think is 3 or his life 0,
  `failtax` with no money, else `failvill`, then the title. A cheat bit (g_state
  `0x08000000`) plays them all (`0x1AAC8`).
- **play_video (`0x101A0`):** the level of the VIDEO option (`(g_state & 0x60000) >> 17`,
  mod 3) goes to the player, NAME.VDO else NAME.VDX is opened, then frames until the end or
  a new input word (one held at the start must go up first); then the game's palette again
  and g_state `0x8000`.
- **Levels:** 0 the 160x100 picture centred; 1 doubled to 320x200 with only every second
  pixel of every second row written (generated code `0x45A42`), the colours brightened by
  a quarter in `0x3CCB4` (bytes 4, 5, 6, 8, 9, 10, ... of the palette: it steps 4 bytes over
  RGB triplets, a bug kept by the port); 2 each pixel 2 x 2 (`0x456EA`).
- **Frames (`0x3CFA8`):** a .VDX reads the header of each segment at its first frame (new
  colours, the picture carries over); the video ends after the last frame of the last
  segment. All files of the CD: 160x100, 15 frames/s, 8-bit sound at 11 000 Hz, 733 bytes a
  frame.
- Port: `src/fmv/ratvid.c` (decoder, a frame at a time from the file, checked against
  `tools/ratvid.py`: 0 different pixels), `src/core/video.c` (play, levels, sound through a
  second reader of the same file). The platforms run it in real time instead of the game
  steps; a key event ends it too; the sound goes on the music channel (22 050 Hz).

## Pause and cheats (`0x21DF8`, `0x21BAC`, words at `0x60278…`)

- **Pause:** the keyboard handler (`0x32138` registers it: key table entry 0x8D = F1, and
  0x1B = Esc) calls `0x21DF8` from input_read while F1 is held, unless g_state `0x100` is
  set or the input mode is the shop (`0x2C6C0`) or the saved games / title (`0x2A740`).
  It sets g_state `0x100`, fades the CD music out (`0x32EC4`), shows the message box
  "Game Paused" (`0x21980` with the lines at `0x217B8`) with `0x21BAC` as its wait, then
  waits until F1 is up, brings the music back (`0x32F34`) and clears `0x100`. The game
  stands meanwhile. In the wait loop the press of F1 that opened the pause does not count;
  after it was let go, F1 again ends the pause.
- **Words:** in the same loop, state 0 waits for both buttons and up together while F1
  is still held; state 1 for every input and F1 let go. Then each new input word is a
  letter: button 1 `o` (0x6F), button 2 `t` (0x74), left `l`, right `r`, up `u`, down
  `d`, the codes added up; a sum outside `d`..`u` (two at once) goes back to state 0, odd
  states wait for the word to change. After each letter the word so far is compared with
  the eight words of the table at `0x21798`; a match (with g_state `0x80000000` set while
  it runs) starts the word again. 20 letters also start it again.
- **Effects (jump table `0x21B8C`):** `trot` g_state `0x10000000` (Chauncey twice as fast),
  `turdodor` `0x20000000` (no harm to Chauncey, `0x130C8`), `lootlord` money up to 30 000,
  `trolldrool` every shop item offered (`0x6BAA4` = 0xFFFF), `loudtoot` the play area the
  whole land (`0x2047C(0xA00, 0xA00)`), `dolldoor` `0x40000000` (land_run `0x105A4`: the land
  ends as won, `0x1098E`), `rollout` `0x08000000 | 0x400` (the game ends; game_main plays
  every video, `0x1AAC8`: intro, segue0N / segue1N, the three failure videos, the 17
  advisor videos, victory), `oddrod` `0x04000000` (the village is never lost, `0x16AFC`).
- Port: `src/core/pause.c`; the box in `msgbox.c`. PC: F1 or P (Pause stops the program
  for debugging); `-cheat STEP WORD` enters a word like a player. Amiga: F1, P or Play of
  the CD32 pad.

## Open

- Demo 0 step 588: the port rolls a second dizziness (rnd % 100 <= 20) that the original does
  not, so one rnd call differs somewhere before it; not found (PORTING 2.5d4).
- Fonts: the per-glyph 98-byte table is not described.
- Map occupancy and season accounting below is still marked tentative.

## Guards (kind 3, after 5 / collide 4)

A guard stands on its cell and turns one sixteenth of a turn per timer tick towards the
nearest visible hordling within 500 (squared distance on raw coordinates). When it faces the
target, the target is nearer than 50 and the period fires, it strikes: a short-lived object
(collide 5, life 5) with the shape of the strike direction; the period becomes 6 (30 when the
guard is possessed). A possessed guard (+0x17 bit 7) goes for Chauncey instead and shows a
sparkle from frames 0xB4..0xC4 of hordling module 3. Frames 0x30.. are the arrival animation
(8 frames), after which the guard starts in a random direction. Collide 4: a hordling in front
of the guard (within one sixteenth of its facing) is stopped, otherwise it is handled like a
static object.

## Dropped objects (after 0x0E, 0x1E7B8)

Kind 1 (item 3) grows through 17 frames, then stays. Kind 0x1C is the coin left by a hordling.
Kind 0x19 is the bomb (item 7): it starts at the last frame of the set, runs frames 0..0xE and
then loops 0xB..0xE (lit fuse) until a hordling comes within 50 (y halved), Chauncey kicks it or
a blast hits it. Then life +2 with the life counting down; at life 1 a blast object appears
(kind 0x19, collide 6, Chauncey's shape set frame count-3, half his height) and frames 0xF..0x16
play; at 0x17 the bomb is gone. A kick (collide 11) replaces the placed bomb with a moving copy
(speed 0x500 in Chauncey's facing, period 10); the moving bomb quarters its velocity on every
period, sinks in water, and when it stops it is replaced by a placed bomb again.

Collide 6 (0x2321C) is the blast: critters die, other objects lose 0x140 of life (Chauncey's own
weapons 0x28) and are struck down (0x2311C) when it is not enough; a blast hitting a bomb lights
it. Hordlings take their blast damage in their own handler (0x14).

## Cows (kind 2, after 19)

A cow put on the land with no part 1 lies down: part 3 counts its frames (8 per loop, from 2)
until the period fires, then it stands up with frames from the cow sets 3 and 4 and period 1.
A standing cow animates parts 0..2 on every timer tick through 20 frames; with g_state bit
0x80000 it runs twice as fast (timer 10, two frames per tick, even frames only). When its
period fires on a cell whose kind is not 0 (on land 2 also not 6) it stops (after 0).

## Walls (kinds 5 and 6, after 6)

Fences and walls are one object per cell, kind 6 or 5. The sprite sets come from one
registration of 6 sets (`0x17328`, first set in `0x7EDC4`): kind 6 uses sets +0..+2,
kind 5 sets +3..+5. Set +1 is the collision shape; its frame is a 4-bit neighbour mask.

- **Neighbour mask (`0x17364`, kind, c, r, recurse).** The diagonal neighbours of the cell
  (map order up-left, down-left, down-right, up-right) give bits 3..0; a bit is 1 when the
  neighbour's occupancy is not this kind. With `recurse` every neighbour that is this kind
  is updated by the same routine without `recurse`, and (c, r) itself is not touched.
  Without it the wall object in the cell gets shape = set +1 with the mask as frame, flag 2
  cleared, OF_MOVED set and after handler 6. Quirk kept from the original: the object in
  the cell is looked up with the kind that a register still holds from the last neighbour
  test, i.e. the occupancy of the up-right neighbour; only when that cell holds the same
  kind is the object found, otherwise the piece keeps its old shape.
- **Destroyed piece (`0x18BD8`).** The cell's occupancy is cleared first, then the
  neighbours are updated (recurse).
- **After 6 (`0x172C0`).** Frame n of the shape; part 0 = set +2 frame n, part 1 = set +0
  frame n; after handler 0.
- Placing a wall piece (`0x17440`) uses the same mask for the new piece; not ported yet.

Demo 1: a fence piece of the cow pen at (1216, 1472) is broken at step 300; the piece at
(1248, 1440) changes from frame 10 to 14, the one at (1184, 1440) keeps its frame (quirk).
The pen with its gap looks the same as in DOSBox at step 380.

## An eater dies (`0x26D18`)

A hordling that takes something (`0x13C10`, think 0x0E) keeps its kind in bits 4-7 of
+0x17. When it dies while still eating, death 1 calls `0x26D18` with the hordling, placed
for the call on the spot it was sliding to (vel +2 / +8 while flag 0x200 is set):

- kinds 0x0C..0x0E (buildings): the ruin (think 10), the same as a destroyed building;
- kind 2: a new cow (`0x1777C` with 1: lying, a random side `rnd() & 1`, shape set +1
  frame 0x28+side, part 3 = set +0 frame side*8+2, flag 0x1000, after 0x13);
  kind 3 a guard (`0x25C44`) and kind 4 (`0x26310`) – not ported yet;
- the new object then gets period `rnd() % 20 + 40`, OF_MOVED, collide 3 if it has none,
  death 2, the kind, the position, the starting life of its kind (`0x18DC4`: 2 and 0x0E
  0x500, 5 0x1E0, 6 0x12C0, 7 1, 8 0xA0, 0x0C 0x280, 0x0D 0x140), its cell's occupancy, and
  is linked after the current object.

Demo 1: hordling 16 eats the cow of the broken pen and is killed at step 334; the cow lies
in the pen again as in DOSBox, drawn over the remains of the hordling (the re-sort below
puts the higher top in front).

## End of a season (land loop exit, `0x188C8`, `0x1CF54`, `0x1D970`)

The inner loop of `land_run` ends after the pass in which g_state bit 0x40, 0x80 or 0x400
changed. When the hordlings are gone (bit 0x80 was set in the previous flags and is now
clear) the land loop clears bits 0x1, 0x200, 0x1000 and then:

1. **Object pass `0x188C8`** (every object but Chauncey, head to tail; the extra byte
   `0x6BB19` is cleared first):
   - hordlings, kind 1, kind 0x19, objects with flag 0x80 or life −1: removed;
   - kind 0x1C: its life is added to the money, removed (and a sound is played);
   - think 10 (ruins): `0x19228` on its cell, removed (not ported);
   - crops (kinds 9–0x0B) and kind 0x1B: gone from their cell (`0x18BD8`), removed; the
     crops are counted ("harvested");
   - kind 7 (young tree): chance `20` (land 3: `5`) minus 2 per neighbour cell holding
     kind 7 or 8; `rnd() % 100` below it grows it (`0x17128`, not ported);
   - guards and kind 4 with bit 0x80 of +0x17: the bit and their part 2 are cleared;
   - any other object with flag 0x40 (not crops, not kind 0, kind < 0x18) is removed.
   Quirk: for a hordling standing on the centre of a cell marked as a hordling the cell
   search `0x191FC` gets the low byte of the object's address as the kind to look for, so
   the mark is almost never cleared. The port never finds it.
   After a placement phase (previous flags without 0x80) the same pass counts buildings and
   kind 0x18 instead (`0x18264`, not ported).
2. **Counts `0x1CF54`** over the occupancy map: cows (2), buildings (0x0C–0x0E, the
   "villagers"), crops (9–0x0B, plus the harvested ones), trees (8; young trees 7 in the
   high half), guards (3; kind 4 high), walls (5; 6 high), kind 0x1A; and the cows standing
   on other ground than grass (land 2: also not on ground 6).
3. **Report `0x1D970`**: income = cows on grass × 25 + crops × 4 (× 8 after advisor event 2
   in `0x6BAB0`, which is then cleared), added to the money. The box is resource 47
   (298 × 168), placed at (160 − w/2, 100 − h/2 − 16) with an extra offset of (0, −8) for
   the picture; the texts are relative to the first position. Small font, colour 74
   (yellow) or 114 (red for negative numbers):
   - title `"%s%s - %s, Year %u"` centred at (0xA0, 0x21): land name and land kind (tables
     `0x605F8`, `0x6060C`; the kind first unless it starts with a space), season name
     (`0x60620`), year = season / 4 + 1;
   - rows right-aligned: cows (0x68, 0x31) with "+income" at 0xC1; crops (0x68, 0x3B) with
     "+income"; season change "+%lu" (0xC1, 0x47) and the money (0x10E, 0x50); villagers
     (0x78, 0x5F); trees (0x78, 0x67); hirelings = guards + kind 4 (0x78, 0x6F) with the
     fees −(guards × 30 + kind 4 × 60) at (0x10E, 0x6F); the taxes of the next season (word
     `0x68F48`) negated at (0x10E, 0x81);
   - a row whose count differs from the last report (8 dwords at `0x6BACC`, the same
     counts the game keeps up to date while building) shows the change as `"(%+ld)"` left
     at 0x70 / 0x80 and stores the new count. Quirk kept: the last row stores minus the
     taxes into the walls count when the hirelings row was not 0.
   - The box goes over the last frame of the land loop; then `0x21FD0` waits for an input
     word that is not 0 after a 0 (in a demo the words of the stream).
   - After the click: `0x1D7C0` (cows), `0x1D090(1)`, `0x1D6D4(1)`, then the next season
     (`0x2E9A8`, …) – not ported yet.
   Demo 0 (Shimto Plains, Summer, Year 3) and demo 1 (Tree Realms of Alburga, Summer,
   Year 1): every number and the box equal to DOSBox (demo 0 frame 99.9 % equal). Demo 0
   then holds 11 423 zero words before its next input, so the attract mode leaves on the
   box.

The pointer tables of the EXE (names above) hold linear addresses only after the LE
fixups; the port's EXE loader applies the 32-bit offset fixups (source type 7).

## Making a land (`0x28900` with 1)

A new land is generated from the map seed `0x68F4A` (drawn by `rnd()` when `land_run`
starts a land): `0x27D04` seeds the random numbers with it and draws the 84 × 44 tile
variants, then the map and the occupancy are cleared (lands 2–4: every map word 0x0606)
and the land's features are made, all from the same random stream:

- `0x27B50(kind, count, min, max)`: `count` patches of terrain `kind` of `rnd() % (max −
  min + 1) + min` cells each. The first cell is a random cell (column `rnd() % 80`, row
  `rnd() % 40`) of open ground (0 or 6), up to 100 tries; every next cell is a neighbour of
  the last one: starting after neighbour 0, the 8 neighbours are walked round until an
  open one inside the array is found, `rnd() & 7` + 1 times (after an odd neighbour,
  `rnd() & 0x7F ≤ 0x54` drops the low bit of the count). A patch ends when no neighbour is
  open.
- `0x2795C(kind, count, min, max)`: the same for the occupancy (cells of open ground with
  nothing on them). Quirk: the first cell is drawn once and tested 100 times.
- `0x2804C` (land 1, forests): 350 times: of 100 random grass cells without a tree the one
  with the fewest trees around its neighbours (a neighbour that is a tree counts 8; the
  count stops at the best so far) gets a tree, and so do the free grass neighbours chosen
  by the bits of `rnd()`; each tree counts against the 350.
- `0x27E90(40, 20, 4, 0)`: the village clearing: cells within 4 of (40, 20) – distance
  `isqrt(dy² + (dx/2)²)` – that are not grass become grass with chance 10, 50, 75, 100,
  100 % for 4 − distance = 0…4 (table `0x27950`); lands 2–4 make the rest ground 6.
- Land 0: `0x27B50(4, 8, 10, 30)` rock, `0x27B50(2, 8, 20, 60)` water, `0x2795C(8, 50, 1,
  1)` single trees. Land 1: rock and water the same, then `0x2804C`. Lands 2–4 use
  `0x28398`, `0x28288`, `0x28734` (not ported yet).
- Terrain is set through `0x1BED4`, which also keeps the edge bits of the cell and its
  neighbours (outside the placement phase it costs nothing).

Check (`horde -demo N -gen`): the land made from the snapshot's map seed against the
snapshot's map. Demo 1 (land 1, after one season): terrain 3163 / 3200 and occupancy
3176 / 3200 cells equal; demo 0 (land 0, year 3): 3045 / 3200 and 3116 / 3200; the
differences are the village the player built and trees cut down.

## Seasons and phases (`land_run`, `0x10409`)

A land is played as a chain of seasons; each season has two phases, told apart by
g_state 0x40:

- **Placement** (0x40 set): Chauncey is hidden (think 0x12) and the player builds with
  the money from the last harvest. A timer in the extra block (`0x6BABC`, 0x960 at the
  start) goes down by one on every pass of the land loop that is not paused (g_state
  0x2002 clear). At 0, or when the player picks the last menu item (12), 0x40 is cleared.
- **Fight** (0x40 clear): Chauncey appears, the hordlings of the season come
  (`0x16A48`), the season runs until the land loop sees the end of the season (report,
  `0x1D970`).

On entry to a phase the loop sets g_state 0x800 for its first pass. In the fight branch
it calls the season start of the land (`0x1D090`, growth, events) and the arrival of the
hordlings; in the placement branch the start of a season with houses and fields
(`0x16C48`, `0x16208`) and, in the first year, the season's advice in a message box
(`0x22064`, texts in resource `0x2A00703`, one blob per land and season).

At the end of every pass the message box is shown if line 0 is set; the rest of the
pass (clearing 0x800, leaving the loop) waits until the box is closed. A change of
g_state 0x40 / 0x80 / 0x400 leaves the inner loop: 0x1201 is cleared, the object
pass `0x188C8` runs; then

- event 13 (meteor) → `0x2E9A8`;
- placement just ended → back to the top (fight);
- 0x400 → `land_run` returns (game over or quit);
- else the report of the season and the next season: season & 3 picks the story at the
  start of the land (`0x199F8`), the summer advisor event (`0x1A888`) or the end of the
  year (`0x2D0E0` / `0x2D720`, Chauncey's maximum life + 10); the land ends when
  season >> 2 reaches land + 2. The next season starts with the placement timer at
  0x960 and 0x40 set.

## Message box (`0x10711`, drawing `0x22200`)

Four lines of text in the middle of the screen. If line 0 starts with 0xFF it is made
from the land: line 0 = the land's name and kind (tables `0x605F8` / `0x6060C`), line 1 =
"<season>, Year <n>" (format at `0x60620`). The box has a light top-left edge (colour
13), a dark bottom-right edge (6), fill 10 and text 15 in font `0x2000C01`, lines 11
pixels apart. It closes on a new non-zero input after a zero one, or by itself after
0x280 clock ticks; the input word is then set to 0x180000 so that the press is not used
again.

## Hordlings come (`0x16A48`) and a new hordling (`0x1678C`)

At the start of a fight the hordling sets are registered again with the type flags of
the extra block (`0x6BB16`), the spawn list (`0x6BB1C`, ended by 0xA0) is walked and
each entry becomes a hordling; a message "<n> Hordlings approach." is set and g_state
gets 0x80. A new hordling takes its life from the table at `0x13DB2` and speed from
`0x606F4` by type, its parts from the type's sets, and its place from the side given in
the list entry: it is moved along that edge of the land until the re-sort finds nothing
in the way. Types 3, 4 and 7 have their own set-up code (`0x25678`, `0x27900`,
`0x29B04`) that is not ported yet.

## Placement view (button 1: `0x2E314`, menu `0x2DFFC`)

The pointer moves cell by cell (`0x212E4`); near the screen edge the view scrolls by
moving the hidden Chauncey. Button 2 opens the placement menu: 13 items, cursor left /
right with wrap-around, items skipped when not available (3 guards and 4 knights need
item bits 0x20000 / 0x40000, knights not in event 3; 6 the stone wall bit 0x800000;
8 only on land 4 with bit 0x8000; 9–11 only on land 3 with the bits of `0x6BA9E`).
Prices are 13 words at `0x11A72` (guards and knights ×1.5 in event 4); an item is
greyed (negative price) when its count is at the limit (30 cows, 20 guards, 20 knights,
100 walls of each kind, 400 trees) or the money is short. Item 12 ends the placement.

Button 1 on a cell inside the land:

- an object on the cell is sold: it is removed (`0x18BD8`), its count goes down and
  part of the price comes back (cow 100, guard 30, knight 60, wood wall 5, stone wall
  20, sapling 1, tree 5). Crops are only removed with the shovel, which then digs.
  Houses cannot be sold.
- shovel (item 0): grass or kind 6 → water, water → grass, kinds 3/5/7/8/9 → grass;
  kind 4 (rock) costs 10 and goes away only one time in four.
- item 1: grass → kind 3.
- items 2–7: cow, guard, knight, wood wall, stone wall, sapling through `0x19228`
  (placing rules: walls only on grass, guards not on water or kind 3, …).

Terrain is changed by `0x1BED4` after the check `0x1BD54`: in the placement view a road
or kind-6 cell, a cell already of that kind, or a cell with an object cannot change;
water and roads, and filling water in, need a diagonal neighbour of the right kind.
Kinds 0–3 cost the price from `0x1AF74` (10; roads nothing). The cell gets the new kind
and the edge bits of the cell and of its eight neighbours are set again. Outside the
placement view (hordlings) the same routine works without price or rules.

The pointer picture in the placement view is set `0x200001`, the mouse pointer (frames
1–4 while scrolling). While the placement timer runs the land loop draws a random number
every pass: one in 200 brings villagers (`0x26BA8`: a field worker on a field cell or a
walker on a road cell 6–7 cells from the view centre, think 10 `0x265D0`, counts in the
two nibbles of `0x6BB19`), and with a chance per land and season (pointer table
`0x60B6C`) an object of kind 0x1B appears on free grass in the middle of the land
(`0x22460`). Neither is ported yet beyond the random draws.

## Game over (`0x16AFC`)

When a hordling or the fight destroys a building, the building counter `0x6BB19` goes
down; at 0 (unless g_state bit 26 is set) money becomes 0xFFFFFFFF and the message box
gets the land header, "GAME OVER" and "Village completely destroyed." (strings at
`0x60124` / `0x60130`). After the box g_state 0x400 makes `land_run` return.

## End of a year and of a land (`land_run` after the report)

After the report of a season the event byte is cleared for events 7 and 11 and the
placement timer is set; then by season & 3:

- 0: on land 1 in the very first season, a story (`0x199F8`);
- 1: the summer advisor event (`0x1A888`): half the time nothing; otherwise a random
  start in the table of 17 events at `0x60820` (video name, event number) and a search in
  a random direction for one that may happen (each once per game, some only on some lands
  or with some items). The event number goes into the event byte, the video is played;
  event 12 gives (land + 1) × 200 crowns, event 15 takes a tenth of the money, event 10
  floods the land (`0x1CC54`).
- 3: the end of the year. On land 1, 25 felled trees bring a story once. The tax
  collector (`0x2D0E0`) takes the land's tax (20 on land 0, 100 later) unless the event is
  1; without enough money the game is lost (money 0, g_state 0x400, video FAILTAX). When
  season / 4 reaches land + 2 the land ends (`0x1B1E0`, end video `0x2B984`, after land 4
  "victory"); `game_main` goes on with the next land, made from a new map seed by
  `land_run`, money and Chauncey's maximum life carrying over (only the tax is set for
  lands 1–4). Otherwise the year-end screen with saving (`0x2D720`) and Chauncey's
  maximum life + 10.

`game_main` after `land_run` returns with g_state 0x400 picks the failure video:
FAILDEAD when Chauncey died (death handler 3 or life 0), FAILTAX when the money is 0,
else FAILVILL.

## Chauncey's death (death 3, `0x11FC4`)

After the last life is lost Chauncey turns dizzy (think 0x11, period 0x28). When that
ends with think 0 the death handler plays one of two 18-frame animations (from frame 0x88
or 0x9A, picked by a random bit) and at its end sets g_state 0x400.

## Hordling type 4 (module at `0x27464`, think 0x0B, after 9)

- Flag 0x800 on start. It chooses a target near Chauncey (`0x27464`), walks there and, when
  Chauncey is within range 0x4B, throws (`0x29DE4`): the throw point is Chauncey's position
  led by his velocity (`0x29B68`, integer square root `0x37194` for the flight time), the
  missile (`0x29CE4`) is a small object with flags 0x1888, life = flight steps + 4, height 0x30,
  collide 7, velocity (target − start) · 128 / steps.
- Collide 7 (`0x25FC0`): a missile ends on anything of kind below 0x1B except walls, guards
  and swimming objects (think 9; a type-5 hordling is hit even then): it loses its collisions
  and its life.
- A tree on its way (`0x2775C`, from the static-object collision) makes it go round.

## Hordling type 3, the shaman (module `0x255FC`)

- Start (`0x25678`): raw 0x17 = 0x11, flag 0x800, think 7, period 2..6 seconds; a random target
  point in the middle of the land (500 × 500 from 0x406), inside the play area and at least
  128 units from Chauncey, kept in raw_extra 0x30/0x32 (`0x6BAEC`, one point for all shamans).
- Raw 0x17 bits: 1 teleport to the point, 2 breathe fire, 4 raise the dead, 8 mark a guard,
  0x10 set after a period has passed, 0x20 the fire is aimed at Chauncey.
- Looking round (`0x244EC`, once a period, objects within 500 depth units, squared distance
  below 0x3D091): guards (3), knights (4) and Chauncey (0x0F) are fire targets on lands above 0;
  on lands 3–4 dead hordlings (flag 0x40) are raised; any other object is avoided. Chauncey is
  attacked only every other time and only after a full period; on land 2 and later a guard may
  be marked instead of burnt. With nothing to do it walks on in a random direction, or
  teleports to a new random point when objects are far.
- Walking: think 7 with the common walk routine; think 0x15 waits one period first.
- Teleport (after 0x10): turns to face down, fades out (frames 0xA0–0xA6), then up to 30
  random spots within 40 units of the target point are tried (inside the area, not on
  terrain 3, not on water unless land 4 outside winter, pushed apart from other objects);
  after 30 failures a new target point. After 0x0F fades in and turns to the point.
- Fire (after 0x11, `0x254D0`): a chain of flames, each a small object of the shaman's kind
  (flags 0x1888, height 0x30, collide 6 like other blasts, after 3) flying at 0x600 a step;
  the second frame of each flame makes the next one until a flame would turn more than a
  quarter from its predecessor. The flames burn what they touch (see below).
- Spell (after 0x12): waves between frames 0x50 and 0xA0; marks the nearest unmarked guard or
  knight within 256 (raw 0x17 bit 7) or raises a dead hordling within 64.
- Raising (`0x15C7C`, then think 0x0C): the dead hordling's dying animation (walking, b,
  swimming or the second swimming one, told by its last frame) runs backwards to its first
  frame; then it lives again with the life from table `0x13DA2`, as a swimmer if it had
  drowned, and 0x6BB18 grows by one.

## Fire damage (`0x2311C` by kind)

- Cow, guard, knight: blown apart (`0x1EF88`): two pieces (four for a cow) fly off as dropped
  objects of kind 1 in different random directions at 0x80/0x100/0x180, the object is gone.
- Big tree (kind 8): burns (think 4, life 16, timer 20); sapling and weeds are gone.
- House (kinds 0x0C–0x0E): burns (think 4, life 21, timer 15); a ruin (think 10) is blown
  apart and counts as one building lost (`0x16AFC`).
- Burning (think 4, `0x16F24`): the flame frames run on the timer; a burning tree sets each
  neighbouring big tree alight with a chance of 1 in 30 per step; at the end a house leaves
  its ruin (`0x26D18`); on land 4 the ground is burnt (`0x1BC78`, not ported).

## Villagers in the placement view (`0x26BA8`, think 10)

- One chance in 200 per step (not on the overview): a villager comes out of a free cell next
  to a house (`0x26988`, `0x26A24`), with a land-specific animation group; low nibble of
  0x6BB19 counts walkers, high nibble farmers. Think 10 (`0x265D0`) walks him along the paths
  (`0x263F4`) and back home; ruins use the same think.

## Weeds (kind 0x1A, after 0x15)

- Dropped by hordlings on lands above 0. Made by `0x19968` (life 1, timer 10, period 40).
- After 0x15 (`0x196EC`): on each period a weed may spread to a neighbouring free cell and turns
  its ground into terrain 5 (weedy ground, cannot be built on).

## Hordling nests (kind 0x1B, after 0x17)

- Appear in the placement view (`0x22460`) when bit 0 of 0x6BB16 is set and fewer than 30
  hordlings are held: chance 1 / ((101 − p) · 200) per step, p from the land's season table at
  `0x60B6C`; at most one per land index (bits of 0x6BB17, top three bits count nests). The
  cell is a free grass cell from three rings round the middle (column 40, row 20).
- New nest (`0x22364`): a sprite group of Chauncey's module (+7), timer 5, period 100..199,
  holds (30 − held) / (land − nests + 2) hordlings, or 4..8 when that is 8 or more; the total
  held is 0x6BB18.
- Placement view: grows on its timer up to frame 0x11, waves on its period; a click
  (`0x227C0`) closes it back to frame 0 and it is gone (counts given back).
- Fight: one type-0 hordling a step comes out where only items stand; four stone walls round
  it seal it. The end of a season removes nests.

## Flood (summer event 10, `0x1CC54`)

- Every water cell spreads to its neighbours that are not water, mud (6) or terrain 1 and
  have no house: a random bit makes the neighbour water (anything on it goes) or mud (crops
  and walls go). Done without costs (flag 0x80000000).

## Meteor phase (event 13)

Event 13 (a summer advisor event) replaces the next placement phase's start: land_run
(`0x1041F`) turns the overview on (`0x20CBC`) and calls the meteor with no object (random
target, see "The meteor"), skipping the rest of the phase set-up. Since `0x2E9A8` already
ran after the report, g_state 0x40 is set, so this is a placement-view meteor (busy 0x5A
steps, crater radius 3, blast radius 0xC0). When the busy steps run out the phase ends; on
leaving land_run with event 13 the event is cleared, `0x2E9A8` runs again (busy 0x960,
g_state 0x40) and the land goes on with the normal placement phase.

## Lands 2-4 (`0x28900` cases 2-4)

- All three start with the whole map as terrain 6 (the land's own ground: swamp, sand, snow)
  and taxes of 100 a year. Flags of the land at `0x6BAA4/5`: land 2 0x10/0x10, land 3 –/0x21,
  land 4 –/0x40.
- Land 2: `0x28398` puts two short stretches of rock (terrain 4) through the paying terrain
  setter: one near column 60 or 20 (by the parity and side of a random cell), one at row 30
  or 10; then 8 water patches of 10–30 cells.
- Land 3: 8 rock patches of 5–15 cells, `0x28288` water: one or two of the four cells round
  (40..44, 20..24), then five single cells anywhere (rows are drawn up to 71, beyond the
  44-row map, so the original reads and may write the occupancy array and the game state
  behind it; the port keeps that through a flat-memory helper), 25 single trees, and
  `0x28734` the four pieces 0x1E–0x21 near the four edges, each on another edge.
- Land 4: 8 rock patches of 5–15, 16 water patches of 30–50, 50 single trees.
- The middle (radius 4 round column 40, row 20) is kept: `0x27E90` with kind 10 is the
  "within the middle" test; after a season land 2 grows terrain 6 again only outside it.
- Land 2's critter (`0x18428` case 2, think 3 = `0x17B14`, collide 10 = `0x17DD8`): a hopper
  appearing on a ring round Chauncey, moving diagonally at 0x160 (`0x17AC8`), frames in groups
  of 8 per direction, turning one way now and then. Where it comes down in water it is gone,
  in mud with a chance of 5 in 100 too; in the placement view the mud makes it treasure worth
  60 (kind 0x1C). A hordling that is not eating takes it; an unmoving object stops it.
- Lands 3 and 4: the ambient effect on terrain 6 (`0x1A3A8`) uses the critter group frame 5
  (land 3, with a sound) or the frame before 20 (land 4).

## Land 3: the stand and the three pieces (module `0x2F218`–`0x2F8F0`, set `0x8267C`)

- The land generator puts the stand (0x1E) and three pieces (0x1F..0x21) near the four
  edges (`0x28734`). Objects (`0x2F590`): the stand shows frame 0 (a sprout), or frames 2
  and 3 in two parts once awake; the pieces show the last frames of the set backwards.
- State in raw 0x2B66 (`0x6BA9E`): bits 0-1 pieces given, 2 something to show, 3 the
  stand is awake, 4 a wrong thing was put by it, 5-7 piece 0x1F..0x21 held.
- Placement view, after a successful action (`0x2E633`), while fewer than three pieces
  are given: water dug next to the sleeping stand wakes it (`0x2F3F8`: after 0x1B,
  period 40, sparkles `0x2F2A0`; its cell becomes grass for free; the placement phase
  gets 140 more steps when fewer are left). With the stand awake, any item but the
  shovel and item 1 put next to it is given (`0x2F3C0`): a piece counts and its object
  goes, anything else sets bit 4 (wrong).
- Clicking a piece (in the area) picks it up: bit 5..7, the object goes, the item menu
  opens on it (items 9..11). Choosing it and clicking a cell puts the piece there again
  (kind = item + 0x16); the held bit and the selection are cleared.
- After 0x1B (`0x2F454`, placement view only; elsewhere part 2 goes): the sparkles
  (flag 0x80) cycle frames 4..9; the awake stand grows each period (frame 0 -> 1 -> 2
  with sparkles), then gets part 2 (frame 3), and the next period asks for the picture
  (bit 2) and stops.
- With bit 2 the placement part of `0x1A3A8` shows the picture (`0x2F67C`: the stand,
  the wrong thing, or the piece count; not drawn in the port), then clears bits 2 and 4;
  with all three pieces given the land gets flag `0x6BAA5` bit 6 (land 4 has it from the
  start) and item 14 (`0x6BAA2` bit 6).
- Not ported: item 12 in the action view (`0x2F218`, an object of kind 0xF with after
  0x16 and life 400).

## Going round an obstacle (`0x13DC4`, think 8 / 0x16 / 0x18)

- When the walking AI meets a cell it must not enter (`0x14A74`: a stone wall, terrain 10;
  for type 2 terrain 3, for type 6 water) it picks a side and sets think 8 (0x16 for type 2,
  0x18 for type 6). While such a think is set, every new direction comes from `0x13DC4`
  with the terrain it goes round (10, 3 or 2).
- Standing on such a cell ends the detour. Otherwise, while the obstacle is still a
  quarter turn to the left or right (the odd neighbours d±2), the hordling keeps its
  direction; a running period is first let run out.
- When the side is free it looks three eighths round both ways. An obstacle there means
  a corner: it turns a quarter turn that way, and if that neighbour is the same terrain
  with its edge towards it open, or a wall piece (kind 6) whose frame is a non-zero
  multiple of 3, it keeps following (period 1). Two corners: a random side, or the one
  that keeps it following. No corner: the detour ends.
- At the end think goes back to 2 (type 4: 0x0B, type 7: 0x17) with a period of 20..29,
  or 5 when it left because the side was free.

## Hordling type 7 (land 4, kind 0x17: set-up `0x29B04`, think 0x17, after 0x0B)

- Set up with flag 0x800, think 2, after 0x0B. A touch costs Chauncey 40 life (the
  table at `0x11A8C`: 8, 40, 8, 8, 6, 20, 30, 40 by type).
- Think 0x17 (`0x2983C`): when its period fires it returns to after 0x0B, clears one of
  the gun bits of raw 0x17 (1, then 0x40, then 2) and picks a direction (`0x29548`):
  away from Chauncey (half a turn, one off either way) when he holds item 0xD within 500;
  towards him when his life is under 50 and he is within 300; otherwise towards the
  nearest cow, guard, knight or wizard within 500 (a wizard only within 50), but not when
  a house is in that range; with nothing, one time in four or when it stands, towards a
  random point round the middle of the land. New period 20..29.
- While walking it turns grass under it (with nothing on the cell) into snow, terrain 6.
  Pits (terrain 3) under any hordling but type 2 become grass; all but types 1 and 7 die
  in them.
- After 0x0B (`0x29898`): one step in 32, on snow and with no other plan, it looks for a
  house (`0x293BC`: kinds 0xC..0xE, not a ruin) level with it, 0x60..0x27F to the left or
  right within 1/8 of a turn of the horizontal (a house nearer than 0x60 rules that side
  out). It stops and sets the gun up (frames 0xB2.. right, 0xC2.. left, looping in 16)
  for 40 steps, then fires: a muzzle object 0x19 to the side and 5 lower, and the
  hordling stands facing that way. After a shot it packs the gun up (frames 0xD2 / 0xD3)
  and walks on. Otherwise it throws like type 4 (range 0x96, speed 0x18, throw frames
  from 0xD4, missiles from 0xDC).
- The muzzle and the shell (`0x292A8`, after 0x19, collide 9) keep their life up each
  step against the life countdown. The muzzle lets the shell out after 20 steps; the
  shell flies along the aim (speed from the cosine table / 16) with frames 0xEC..0xF0,
  and bursts (0xF1..0xF4, no more collisions) when it touches anything but trees and
  crops (kinds 7..0xB) or after 100 steps. A house it touches takes 0x12C0 damage (the
  house collide handler), so it is wrecked.

## Sliding on ice (land 4, `0x124F0`)

- On frozen water (terrain 2 in land 4 out of spring), when Chauncey stops or turns, his
  velocity is kept as the slide velocity (`0x6BAF0`), unless he holds item 0xD.
- While sliding, each step the slide loses 1/16 and is added to his own movement. It
  stops off the ice, with item 0xD, or when it no longer moves him.

## Items 6, 8 and 12 (used in the action view, `0x11C00`)

- **Item 6** (healing) also makes a glow (`0x11AE0`, after 0x1A): an object that sits on
  Chauncey and plays the frames of his set +8 once (life = their count). It goes as soon as
  Chauncey does anything else than stand or walk (think != 1).
- **Item 8** (the light) only acts when its timer (`0x6BAC6`) is 0; using it always sets the
  timer to 600 steps. `0x236B0` with life 600 makes a light (kind 0xF, projectile set +2,
  frame 0) up to 16 from Chauncey at two thirds of his height. Its after (0x14, `0x23818`):
  - it writes its position to the point the hordlings run to (`0x6BAB6`), so while the timer
    runs every hordling goes for it instead of for its target;
  - within 24 of Chauncey it aims at a spot 16 from him on the side away from itself plus his
    own movement (cut to 0x500 by a square root); further away it flies straight at him at
    0x500; one step in ten its height target becomes his head height again;
  - each period (2..5 steps, random) it shows one of the frames 1..5, plays one of 17 sounds,
    throws a spark (`0x236B0` with life 6: frame 6 or 12, cycling 6 frames, flying off at
    -0x80/0/+0x80 each way) and lifts its life to the timer's value, so it lives as long as
    the timer.
- **Item 12** (the flyer) only acts when its timer (`0x6BAC8`) is 0; using it sets the timer
  to 400. `0x2F218` makes an unseen object (kind 0xF, flags with 0x2000, after 0x16,
  period 1). Its after (`0x2F054`, flyer branch):
  - life follows the timer;
  - at the end of each period it looks for a target (`0x2ED10`): the nearest hordling
    (kinds 0x10..0x17, not dying, not swimming) closer than 150 to Chauncey, and where it
    will be in 16 steps;
  - no target: look again next step; a target: plan a pass (`0x2EE28`) along the target's
    way (a random diagonal when it stands still) from 100/200 before it to 150/300 after it,
    always going down the screen, start one pass further back, fly 1/16 of the pass a step,
    17 bombs to drop; next look in 24 steps;
  - while it has bombs it drops one a step (`0x2EF68`): kind 0xF, after 0x16, collide 6,
    from height 300 falling 300 in 16 steps with the flyer's speed; frames of projectile
    set +3, counted down by the bomb number.
- A bomb (same after, no 0x2000) that hits something or reaches the ground bursts (frames
  16..23, no more collisions, life 2): on land 4 snow under it turns to grass, a crop field
  (terrain 7..9) loses its crop. A bomb whose life runs out in the air only stops colliding.

## Weapons 0x0B and 0x0D (held items, `0x13504` / `0x12BA4`)

- **0x0B** (shots): each press of the button fires one shot (`0x234FC`) and keeps the swing
  counter at 2. A shot leaves from Chauncey's place at height 0x30 in his facing, off by up
  to 1/64 of a turn (2/64 on the two side facings), speed 0xA00+n and life 8-n (n = 0..2),
  frame facing*8+n of the projectile set, collide 6 (the blast collision). Its think (0x0D,
  `0x233AC`) takes 0x500 of the speed off in its first step and then adds 2 a step along its
  way while it flickers through the 7 frames after its facing's first one; shape and height
  follow the frame. It also sets a colour effect on its screen slot (`0x6BC3C`, not drawn
  in the port).
- **0x0D** (the whirl): Chauncey goes into think 0x14 at once: part 1 plays the swing
  frames (0x58+facing on), part 2 the turning blade (Chauncey set +4, 8 frames, a sound each
  round), his own speed is cleared and the input steers him without the usual checks. Each
  step the after puts an unseen hit shape on him (`0x230A0`: life 8, collide 8, his outline
  moved by the blade frame - 12, half his height). When the item time runs out the blade
  goes, the swing ends (think 1) and he is dizzy (think 0x11, period 0x50) unless he stands
  in water (terrain 2), on land 4 only in the second season.

## Speed bonus trail (`0x13450`, think 6 `0x13424`)

While the speed bonus (item 4, `0x6BAC4`) runs, every step in which Chauncey moved leaves a
dust puff: Chauncey frame 0xC1 or 0xC2, life 7, placed up to 10 round his previous place and
0..9 high; from its second step its frame moves on by 2 each step.

## Melting snow (`0x1BC78`)

When a burning building or tree of land 4 burns out (think 4, life 1) and when a bomb bursts
in the placement view (frame 0x10), snow melts: the cell itself turns from snow (terrain 6)
to grass, and each snowy neighbour does with a chance of one half (one random number per
snowy neighbour, in the neighbour order). The changes are free of cost (g_state bit 31 set
for the time of the call).

## The meteor (`0x23B98`, kind 0x1D, after 0x18 `0x24088`)

Item 14 in the action view (50 money, Chauncey standing, hordlings on the land) calls the
meteor on the clicked place: the click position is put into Chauncey's x / y for the call.
Event 13 calls it with no object: then the target is a random cell centre inside the play
area (drawn again until it is inside).

- A new meteor (kind 0x1D, projectile set +4 on part 0, flags 0x18C0, after 0x18) starts
  0xA00 from the land's middle (0x500, 0x500) on the target's side, 1000 high, with the
  speed that covers half the way in 30 steps. raw 0x17 = 0x3C; the busy counter
  `0x6BABC` = 0x3C (0x5A in the placement view) holds the game while it is up.
- At frame 1 of part 0 a falling meteor (raw 0x17 != 0x1E) leaves a copy of itself with its
  speed and goes on at half speed; the copy is linked at the tail and so moves again in the
  same step, and each copy counts raw 0x17 down once in its first step. So the head of the
  chain covers the whole way in 30 steps while the older pieces slow down and burn out
  (they keep their life only during frames 0..4): the trail.
- The copy that reaches raw 0x17 = 0x1E hits: speed and height 0, a crater (`0x27E90` with
  kind 4, radius 2, 3 in the placement view), and every object within 0x80 (0xC0) of it in
  the list window of +-0xC0 rows, except Chauncey, other meteor pieces and objects with
  life -1, is gone at once (life, think, after, death, collide all 0): a live hordling
  takes one off the hordling count, a house not yet burning counts as a building lost
  (`0x16AFC`), an object standing on a map cell is taken off its cell. Then frame 6 and
  timer 10; frames 7..13 are the burst, frame 14 on the timer ends the wait (busy = 0).

## Small things put back (land 1 trees, eaten guards)

- Land 1: when a tree is felled after the first season and the top life is above 1, one
  time in two the top life (`0x6BAB4`) goes down by 1 and a heart flies off from the tree
  (`0x130C8` with the tree).
- When a hordling that ate a guard (kind 3) or kind 4 dies, the guard comes back lying
  (`0x25C44(1)` / `0x26310(1)`: frames 0x30 / 0x40 or 8 further, flag 0x1000, timer 0x14,
  no collision of its own, so the common part gives it collision 3), like a cow does.

## The tax collector (`0x2D0E0`)

At the end of every year (after the winter report) the tax collector's screen comes up,
also in a year with event 1 (no taxes). Resources of res 53: the "Tax Time!" picture
(`0x6A0D701`), digits with a thousands mark (`0x6A0D801`), the collector in three moods
(`0x6A0D901`: 0 asking, 1 raising the taxes, 2 cross / no taxes / end of the land), a font
(`0x6A0DA01`), two palettes (`0x6A02603`: all colours with the text colours, then colours
0-127 of the pictures faded in) and 85 text lines (`0x6A02703`).

1. Picture, collector, the money at (0x8D, 0xBE) right-aligned (`0x2BBD4`); the pictures'
   colours fade in; wait 0x80 ticks or a click (`0x21F80`).
2. Three lines at x 0x14, y 0x5B + 16 n in colour 0x96: event 1 lines 1-3 ("NO taxes are
   due") with mood 2 and nothing more; else the last three lines ("Your tax contribution
   for this year is...") and "<taxes> crowns" at (0x44, 0x8B) in colour 0xA9; wait 0x100.
3. Counting: one crown a round, first every 25 ticks, the wait getting one tick shorter
   every second crown. A click (after the button was up) pays the rest at once. Money that
   runs out turns the money word to 0xFFFFFFFF.
4. Not paid: money 0, g_state 0x400, lines 79-81 ("Your failure to pay taxes is an
   OUTRAGE!"), mood 2. Last year of the land (season / 4 = land + 2, the season is
   still the winter that just ended, `0x16C48` steps it at the next phase): "Return to the
   castle!" at (0x28, 0x8B) instead of the sum, mood 2. So land n lasts n + 3 years and the
   year's lines run from "Bog Wart" (land 0, year 1) to the land's summons in its last year. Else the taxes go up by 50 for the next year, shown with
   mood 1. The year's three lines are 3 * (year + 3 + 4 + ... + (land + 2) + 1) + 1 on.
5. Wait for a click (`0x21FD0`); g_state 0x8000.

## The shop (`0x2D720`, input mode `0x2C6C0`)

After a paid year that is not the last of the land. Resource 55: icons (`0x6E0DD01`: 0-15
the items' icons, 16 the highlight, 17/18 the grid arrows, 19/20 BUY, 21/22 Done, 23/24 Save
- normal and lit -, 25-28 Last / Next), the background (`0x6E0DE01`), small digits with a
thousands mark (`0x6E0DF01`) and the palette (`0x6E02903`). Entry k has a picture set
`(k + 0x38) << 21 | (k + 0xE0) << 8 | 1` (frame 0 the picture in the crystal ball, frame 1
the text panel, both at their hot spots) and a palette `... | (k + 0x2A) << 8 | 3` for
colours 0x80-0xFF. Prices: u16 table `0x2B9E0`.

- **Entries:** 0 "Save game", items 1-16, 0x11 "Done". The land's offer mask is `0x6BAA4`
  (bit k-1); 0 and 0x11 are always there. Entries not owned (bit k+7 of `0x6BAA0`) form the
  shop list from the first slot up; owned ones the grid list from the last slot down
  (`0x2BA24`). Total `0x82675` = 2 + bits of the mask, the size of the list in focus
  `0x82674`, the grid's scroll `0x82676` = max(0, (owned + 2) / 3 - 3).
- **Grid:** owned index i in row i / 3, column i % 3 at x 0xE7 (0), 0xC4 (1), 0x10A (2),
  y = 0x9F - 0x1D (row - scroll): row 0 at the bottom, three rows shown. Arrows 17 / 18 when
  the top / the bottom entry is hidden. The highlight sits on the current grid entry.
- **Screen:** background, the current entry's picture and text panel, its price at (0x11D,
  0x11) when not 0, the button label (Save, Done, else BUY), the grid, the money at (0x118,
  0xC6) (`0x2BBD4`, the last digit at x).
- **Keys / joystick** (a new press only; the same dx / dy as the word before does not
  repeat): in the shop list dx steps through it with wrap round; in the grid dx moves
  between the columns (middle → left / right, left → middle, right → middle), dy moves a row
  (dy +1 = one row down), onto the middle column when the row is shorter; the grid scrolls
  to keep the entry shown. Button 2 (`0x2C1DC(0xFF)`): shop → the top grid entry (owned
  count - 1), grid → shop entry 1. Button 1: Save → the saved games screen (`0x2ADDC(1)`,
  see "Saved games"), after it the shop again with Done selected; Done → land input (`0x216E4`), g_state 0x8000, then
  land_run adds 10 to the maximum life; a shop item → buy through `0x2EC4C` (not enough
  money: nothing), the owned bit set, the entry moves to the grid with the next owned index
  and the shop list closes up (the selection stays on the slot, now the next item).
- **Mouse** (`0x2C49C`, `0x2C6C0`): what the pointer is on: rectangles `0x2BA04` {x, y, w,
  h}: BUY sign (56, 6, 88, 31) and the ball (31, 86, 118, 102) = -5, Next (146, 14, 39, 15)
  = -4, Last (15, 14, 39, 15) = -3; the places of the grid arrows 17 / 18 (shown or not) =
  -2 / -1; a shown grid icon = its index; else -6. The label under the pointer is lit:
  frame 29 - 2 n + 1 with n = 1 Next, 2 Last, 3 Save, 4 Done, 5 BUY. Button 1: on the
  label with a shop entry selected it acts like the joystick's button 1; on BUY / Next / Last
  with a grid entry selected it goes back to the shop list (`0x2C1DC(0xFF)`), else Next /
  Last step through the list; -2 scrolls up when the top entry is hidden, -1 down when the
  grid is scrolled; a grid icon is selected (from the shop list through `0x2C1DC(index)`).
  Button 2 does nothing with the mouse. The first joystick direction after the mouse is
  not taken.
- Sounds: set `0x600103` frame 0 for a move, 1 for a choice.

## Saved games (`0x2A340` save, `0x2A3FC` load, screen `0x2ADDC`, input `0x2A740`)

- **File:** the 0x2B82-byte state block (`0x68F38`) as an LZHUF stream (u32 unpacked size,
  then the bits), nothing else: no extra block (`0x6BABC`), no objects, no random seed.
  Before packing `0x1BE54` clears every second byte from `0x68F4F` up to `0x6ACD6` (the
  map's edge bytes and the odd bytes of the first 0xA8 occupancy bytes); `0x1BE68` then
  rebuilds the live map through the terrain setter with g_state 0x80000002.
- **Name** (`0x2A4A0`, mode 0): `sg` + slot digit + money in 5 digits + `.` + year digit
  (season / 4; `X` when season is 0xFFFF, "Castle") + land digit, e.g. `sg000128.00`. The
  screen lists `sg*.*`; a slot's line is "<land name>, Year <digit + 1>, $<money>" or
  "<land name>, Castle, $<money>" (names `0x605F8`). Saving first deletes the slot's
  files, a failed write deletes the new one.
- **Screen** (resource 55, set `0x6C0DB01`: 0 the scroll, 1 "Load Game", 2 "Save Game",
  3-12 the slot numbers, 13-22 lit; font `0x6C0DC01`; palettes `0x6C02803` blob 0 black,
  blob 1 the screen): the text right of a number frame at (left + w + 4, top + h - 2), colours
  0x54 / lit 0x5D / 0x14 while the slot is replaced. Slot 1 is lit at the start. dy (new
  press) moves within 1-10; button 2 or Esc ("To cancel, Press Esc", bit 0x800000) closes;
  button 1 saves (then 0x80 ticks) or loads a slot that has a file.
- **Loading** keeps the option bits 0xE0018 of g_state; then (end of `0x2ADDC`) with a
  season ≠ 0xFFFF: `0x102A8`, `0x28900(0)` = land graphics and `0x27D04` (object pool
  emptied, variants from the map seed, which also reseeds the random generator), the edges
  rebuilt, `0x2E9A8` (placement busy 0x960, g_state 0x40); `land_run` starts its pass again
  and `0x16C48` steps the season to the next spring.
- A game saved in the shop is saved before `land_run` adds 10 to Chauncey's maximum life,
  so the loaded game has 10 less than the one that went on (as in the original).
- With the mouse the slot under the pointer is lit (its number frame widened by 154 pixels,
  one line lower); outside every slot none is lit and button 1 does nothing; the joystick
  does not move a selection then.
- Opened by the shop's Save and by the load key (`0x186C4`, entry 0x8E of the key table =
  F2; `-load N` / `LOAD=N` start from slot N).

## The mouse (`0x28F64`, `0x28EC4`, `0x28E64`, `0x1F218`)

- **Driver:** int 33h function 3 (`0x37380`): x / 2, y, buttons (bit 0 left = button 1,
  bit 1 right = button 2). Every pointer move of the game (`0x28E64`, kept inside
  0..319 x 0..199) moves the driver too, so the mouse always moves the pointer from where
  the game left it.
- **Input word** (`0x28F64`, read after the keyboard and the joystick gave nothing): the
  buttons; a driver position other than the pointer moves the pointer and counts as
  input (source 2). Then, except on the saved games screen:
  - item menu open (g_state 0x1000): the pointer 32 or more pixels from (160, 100) gives
    that direction (each axis on its own) and goes back to (160, 100);
  - action view (g_state 0x41 clear), not in the shop: the direction from Chauncey to the
    pointer's land position ((pointer + camera), y doubled), each axis from 7 units on;
    so Chauncey walks to the pointer by himself, the buttons swing and open the menu.
  The screens that wait for a click (message box `0x21938`, tax collector `0x21F80`,
  season report `0x21FD0`) read input_poll: the buttons only.
- **Item menu:** opening keeps the pointer (`0x82678`) and centres it; confirming or
  closing (`0x2DE0C`) puts it back (centred again when the price is refused); switching
  the view (up / down) puts it back, switches, keeps it again and centres it.
- **Camera** (`0x207AC(1)`, after the objects and on the menu's camera-only passes):
  when the screen origin moves, the pointer moves the other way (it stays over the same
  land spot), except for the mouse in the overview and the placement view. The view
  change `0x20B84` calls `0x207AC(0)`: the origin only.
- **Pointer slot** (`0x1F218`, from land_draw): in the action view the arrow (set
  `0x200001` frame 0) at the pointer, shown for the mouse only; then the pointer goes onto
  Chauncey - with the joystick always, with the mouse when it is closer than 5 pixels on
  both axes (so he stops under it). In the overview / placement view while scrolling the
  scroll arrow (frame 1-4) is moved to the edge it points at (up: y 0, right: x 320 - w,
  down: y 200 - h, left: x 0), shown for the mouse.
- **Edge scroll with the mouse** (`0x20E38`): the edge is the arrow's height (12 pixels)
  on all sides, and the view scrolls only while the mouse gives no word (it rests, no
  button).
- **Shop / saved games screens:** the arrow drawn at the pointer (`0x28C7C`) while the
  input comes from the mouse.
- Port: `src/core/mouse.c`; platforms feed the motion and the buttons once per step (PC:
  SDL relative mouse, window pixels / scale; Amiga: IDCMP_DELTAMOVE, the Intuition pointer
  hidden). Not compared with DOSBox yet.

## The title screen (`0x109F4` game_main, `0x2B0E0`, input mode `0x2A740`)

- **game_main:** reads `horde.ini` (4 bytes: g_state, only the bits `0xE0018` kept), plays
  the video `intro`, then for ever: clears the state block but keeps g_state, puts the
  pointer at (160, 100), land 0, the title. After the title g_state `0x400` still set means
  Quit: `0x10348` writes `horde.ini` and the program ends. Else the lands run one after the
  other; when `land_run` returns with `0x400` (g_state masked with `0x3C0E0438`): without
  `0x20` a failure video (`faildead` when Chauncey is dead, `failtax` with no money,
  `failvill` else) and the title again; with `0x20` (quit, demo) the title at once.
- **Title (`0x2B0E0`):** set `0x800201` (frames 0-2 the entries lit, 3-5 plain, 6 the
  background at (1, 1)), palette `0x800203` (blob 0 black, blob 1 the colours, faded in and
  out over 0x40 ticks). Draws the background, the plain entries 1 and 2 and entry 0 lit;
  the pointer goes to the middle of entry 0. g_state `0x400` is set and `0x2A740` runs until
  it leaves its input mode.
- **Entries:** 0 New Game (clears `0x400`), 1 Load Game (clears `0x400`, sets `0x20`: the
  first input step of `land_run` then runs the saved games screen `0x2ADDC(0)`; a cancel
  sets `0x420` and goes back to the title), 2 Quit (keeps `0x400`).
- **Input:** button 1 (new press) takes the lit entry; up / down move it with wrap-around
  and no key repeat (only when the last word was not the mouse's). With the mouse the entry
  whose frame rectangle holds the pointer is lit, outside them none (button 1 then does
  nothing); back on the keyboard with none lit, entry 0 is lit again. Button 2 does nothing.
- **Demo:** 0x500 ticks (10 s) without any input word: g_state `0x20` and the demo
  (`0x22870`); a real input word stops it and the title comes back.
- Port: `src/core/title.c`; the flow (title, load, game, demo) is in the platform mains.
  The intro video and the failure videos: see "Video". The palette fades in over 0x40
  ticks before the input is read and out over 0x40 ticks after an entry is taken
  (`0x33CB4`); the input does nothing while it fades in. Sounds: a move of the lit entry
  and a choice (UI sounds 0 and 1).

## The options menu (g_state `0x2000`, `0x2DA88` / `0x2DFFC` / `0x2DE0C`)

- **Opened** by F3 (`0x186C4`, key table entry 0x8F) at the start of an input step, unless
  g_state has `0x800` or `0x2000`, the meteor phase runs (event 13) or the shop is up: the
  input repeat word is set to −1, g_state `0x2000` and the menu is opened (`0x2DFFC`) with
  the cursor on 0. Like the item menu it freezes the objects (only the camera moves).
- **Panel:** frame 2 of the panel set (`0x7FD44`) instead of the money panel, the option's
  name centred at (20, 9) in the menu colour, its picture from set `0x7FD50` (`0x2000F01`):
  n with the option on, n + 6 off; video 2 / 8 / 14 for its three levels.
- **Options** (left / right, 0-5 with wrap-around): 0 MUSIC (g_state `8` = off, stops or
  restarts the music), 1 SOUND (`0x10` = off), 2 VIDEO (level in `0x60000`, round 0-1-2
  through `0x306AC`), 3 DETAIL (`0x80000` = low: the panel `0x1F95C` and the land
  `land_draw` redrawn less often, the cow frames `0x1750C` in steps of two), 4 QUIT
  (g_state `0x420`: `land_run` leaves at its next check, back to the title), 5 EXIT (the
  button latch `0x80` of `0x6BAA0`, `0x2000` cleared, the menu closes like the item menu).
  Button 1 on 0-4 changes the setting, plays a sound, redraws the panel and centres the
  pointer; the menu stays. Button 2 does nothing in this menu.
- The bits `0xE0018` survive a new game (game_main) and a loaded game (`0x2A3FC` keeps
  them) and go to `horde.ini`.
- Port: `menu.c` (`step_open_options`, `option_use`), `hud.c` (`options_panel_draw`),
  `title.c` (`horde.ini` in the save directory). SOUND, MUSIC and VIDEO act (see "Sound",
  "Music", "Video"). Of DETAIL the port has the cow frames (`0x1750C`). The rest of low
  detail is how the DOS engine saves time: while the view stands still (the camera the same
  as in the last frame, g_state none of `0x3043` / `0x7843`) the panel layer (`0x1F95C`,
  counter `0x60FB4`) is drawn again only every 8th frame, else its old picture stays. The
  port draws the panel every frame (it costs little), so low detail shows no other change.

## Sound (`0x1C4E8`, `0x1C57C`, `0x1C5E8`, `0x1C700`; driver `0x33028`)

Four channels. Banks and the sample format: FORMATS.md, "Sound samples". The game bank
(`0x68F20`) is the fight bank in the action phase and the placement bank in the placement
phase (`land_run` loads it at the start of each phase).

- **Start** (`0x1C4E8`: sound, channel, loop start, loop length, rate, priority): nothing
  with g_state `0x10` (SOUND off); rate 0 = the sample's own. The driver (`0x33028`) takes
  the channel only when it is quiet or the new priority is not lower than the playing one.
- **Queue** (`0x1C57C`: sound, other, rate, priority): at most 8 sounds wait for the end of
  the inner step. `other` names a queued sound the new one replaces (the same sound: it is
  not queued twice); otherwise the sound is added at the end. **Flush** (`0x1C700`, after
  every inner step of `land_run`) plays them from the last one queued back.
- **Pick** (`0x1C5E8`, from the flush and the menus): the channel that holds this sound or
  `other` is used again; with a repeat of the same sound that started less than 0x100 ticks
  ago and still plays, nothing happens. Otherwise the first quiet channel, else the one used
  longest ago (order `0x60FB0`, moved to the end on every use).
- **Screens** (title, saved games, shop) start menu sounds 0 (a move) and 1 (a choice) on
  channel 0 with priority 2; the item menu picks them with priority 1.
- **Where** (priority in brackets): fight horn at the start of the action phase (12, on
  channels 0-2, 0x100 and 0x55 ticks apart, the game waiting); Chauncey: sword 0 (2), shot
  7 (2), whirl round 13 (3), hit 2 or the thief's 0 of module 4 (3, not over the dizzy
  sound 9), dizzy / losing the last life 9 (2), death 14 (3), walking on thorns 2 (3), heal
  15 (2), heart 17 (2), lure 18 at one of 17 rates (`0x22DD4`, 2), flyer 25 / 26 (2), coin
  menu sound 6 (2); hordlings: dying 1 / 8 (2), drowning 20, splash 24, hit 10 (3, in place
  of a queued sword), taking a crop 21 / 22 / 23 or a building (land 0) (2), done eating 19
  (3), eating a crop 16, throwing 12 (module 4: its sound 1), giggle of module 1 one time in
  600; shaman (module 3) sounds 0 / 1 / 2; buildings crack 5 / fall 6 (3); objects broken
  8 (3); bomb kick 17, fuse / blast menu sound 4 (3); meteor falling menu 3, impact menu 4
  at 5000 Hz in place of it; cows moo (menu 2), land critters (land 1); selling in the
  placement view menu 6 and the heart land 2; the nest 0 / 8 / 2; guard blow 12.
- Port: `src/core/sound.c` keeps the game layer and the driver rules, and either drives
  four hardware channels of the platform (Amiga: AHI, one AHI sound per bank) or mixes
  (PC: SDL, 22 050 Hz). Placement clicks (`0x2E5CA`): done, 7 of the game bank for
  items 9-11, nothing for 8, else sound `item` (the menu bank for item 2, the cow); refused
  (`0x2E839`) menu sound 5; digging on land 2 the land's sound 2. Archer shot 11.

## Music (`0x1C49C` set, `0x1C4C8` stop, `0x1C448` on / off)

- The current track (`0x7FC94`) with its repeat flag; it plays unless g_state `8` (MUSIC
  off). MUSIC toggled in the options menu stops it or starts the current track again.
- `land_run`, in the first pass of a phase (where g_state `0x800` is cleared, not in the
  meteor phase): after waiting for all sounds to end when the fight begins (the horn), the
  land's track of the phase (`0x7EDF4` fight, `0x7EDF6` placement, from the land's `CDA`
  objects), repeated.
- When the inner loop ends (`0x10220`: the phase is over, game over, quit) the music is
  faded out and stopped; the next phase starts its track from the beginning.
- The title, the map, the tax collector and the shop have no CD music. The ending
  (`0x2FA60`, not ported) plays `CDA 0x9400A02` once.
- Port: `src/core/music.c`. PC: the tracks as WAV rips or `.raw` (`-music DIR`). Amiga:
  `trackNN.raw` streamed from `MUSIC=dir` through a fifth AHI channel (two buffers of one
  second, swapped by the AHI sound hook, filled by the main loop). The fight's track waits
  in live play while a sound that is not a loop still plays (`snd_busy`); the demos and the
  tests do not wait (PC `-waithorn` waits there too). At the end of a phase every sound
  stops (`0x33584`). The fade out of `0x10220` (volume 0x80 to 0 over 4 ticks, 31 ms) is
  not ported: the track stops at once.

## Between the lands (`0x2B488` map, `0x199F8` / `0x2F67C` pictures, `0x2FA60` end)

- game_main runs land_run for lands 0-4. A new land (not a loaded game) starts with its
  video `segue0N` (`0x2B940`), then the **map of the lands** from the
  castle to the land, then the land is made. After the last winter of a land (season
  `land + 2` years, the tax collector paid) season becomes `0xFFFF`, the land is freed
  and `0x2B984` shows the map from the land back to the castle and the video `segue1N`
  (land 4: `victory`); land 4 then ends the game with the credits (`0x2FA60`) and
  game_main goes back to the title (g_state `0x8000`).
- Map (`0x2B488(from, to)`): 3 x 3 pictures of 320x200 (sprite sets `(7+u) << 21 |
  (3+u) << 8 | 1`, u = 0..8, a 960x600 map), palette `0xC00403`; which pictures are shown
  depends on the land (masks `0x2B388`: `FEDB FFBF FEDB FE1B FE3F`, bit u). Places
  (`0x60FD4`): lands 0-4 (312,404) (704,300) (392,488) (160,268) (640,100), the castle
  (400,220). The view (centre of the place) moves along a Bresenham line, two pixels a
  frame, one frame per 6/7 ticks (the step rate); a new key or button jumps to the end.
  The colours fade in at the start and out at the end.
- Story pictures (`0x199F8`, land 1: set `0x600D201` with frame 1 after the first spring
  or 2 at the felled trees over frame 0, palette list `0x6002103`; elsewhere `0x4808F01` /
  `0x4801403`, used on land 2 for the treasure): blob 0 of the palette list (dark), the
  picture faded to blob 1 over 0x40 ticks, a new key or button (`0x21FD0`), faded back.
  The frog of land 3 (`0x2F67C`) the same way: the wrong food `0x620D301`, first meeting
  `0x500AC01`, food n given `(n+0xD3) << 8 | (n+0x31) << 21 | 1`, palettes `...03`.
- Credits (`0x2FA60`): 17 pictures `(0xF2+i) << 8 | 0x9400001` (the CD has 15, then zero
  fill), each faded in over 0x40 ticks from black (`0x9404D03`) with its palette
  `(0x3C+i) << 8 | 0x9400003` and shown for 0x180 ticks. On the CD all those palettes are
  zero-filled, so the original shows black pictures; **the port uses the map palette with
  colour 2 black** instead. The music object `0x9400A02` is an empty song (not CD audio),
  so the credits run silent; CD tracks 12 and 13 are not asked for by any code.
- A saved game made at the castle (season `0xFFFF`) goes on with the next land at once.
- Port: `src/core/segue.c` (screens over the land, run in game_step like the tax
  collector), `campaign.c` (`land_next`), the videos `src/core/video.c` (see "Video").

## Land 2: digging (`0x2E85B`), event 14 (`0x1CE34`)

- The shovel on mud (terrain 6, which the placement rules never turn into water) digs: the
  land's sound 2; on the cell drawn by the land generator (`0x6BAB6`, with the two rock
  stretches) the treasure is found once (`0x6BAA5` bit 0, item bit `0x6BAA2` bit 0: the
  magic flute): the phase's music stops, the story picture, g_state `0x800` (the phase's
  track again). A buried coin there (kind 0x1C: a hopper that came down in the placement
  view) gives one of 25 / 50 / 100 / 150 / 200 / 300 (`0x2D998`, `rnd() % 6`) and shows it
  (kind 0, life 0x14, frame `(i + 1) * 10 - 1` of the drop set + 2).
- Event 14 at the end of a season: every terrain 2 cell with more than 3 neighbours of
  another kind is marked, then each marked cell becomes 6 or 0 (`rnd() & 1`: 0 -> 6).
- Placement item 8 (`0x19629`): for 20, a drop of kind 0x19 (`0x1E7B8`) made with
  Chauncey's position moved to the cell for the call; the cell stays unmarked.

## Archers (kind 4, module `0x262D8`, after 4 `0x260FC`, collide 7 `0x25FC0`)

- Placed for 60 (life 0x78, timer 10). Like the guard (after 5) they turn towards their
  target one sixteenth at a time; the target (`0x25D48`) is the nearest hordling within
  640 (the list searched 640 up and down; not dying or `0x2000`, inside the area, not
  swimming unless type 5) or, when possessed, Chauncey while he is not hurt / dizzy.
  Flight time t = (max + min/4 + min/256) / 32 of |dx|, |dy|; a target that moved this
  step is led by its velocity for t steps.
- Facing it and t < 10 (on the period): a shot (`0x26014`): frame `0x30 + direction`,
  height 0x30, life t + 5, velocity to the aim point in t + 1 steps, collide 7 (it ends on
  anything below kind 0x1B but walls, guards and swimming hordlings), game sound 11;
  period 0x3C, frame + 0x10.
