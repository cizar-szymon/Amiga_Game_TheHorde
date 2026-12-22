# FORMATS – data formats of The Horde (PC CD, 1994)

All values little-endian. Tools: `tools/pkg_dump.py` (list / export), `tools/le_load.py` +
`tools/hre.py` (EXE analysis). Status: PKG container, sprites, palettes, texts, CD-track refs
decoded and verified visually (21.12.2026); fonts, level data, sounds, RATVID still open.

## `.PKG` – resource archive

Loader in the EXE: open `%s.pkg` (fallback `%s.ndx`) at `0x31114`, header parser at `0x30CB0`.

### Header (0x16 bytes)

| Off | Type | CD `HORDE.PKG` | Meaning |
|---|---|---|---|
| 0x00 | u16 | `FFFF` | non-zero = archive carries an extra block (see 0x12) |
| 0x02 | u32 | `0x26C` | end of entry table + group table |
| 0x06 | u32 | `0x718` | end of the group block (see below) |
| 0x0A | u32 | `0x718` | ? (same) |
| 0x0E | u16 | 74 | number of entries |
| 0x10 | u8  | 3 | number of group ids (u16 each, after the entries) |
| 0x12 | u32 | `0x725` | offset of the first resource. When 0x00 ≠ 0 the game also reads the block between `[0x02]` and `[0x12]` (file `0x26C..0x725`, 1209 bytes) into memory – purpose open |

Then `count` entries of 8 bytes: `u32 id, u32 offset` – the offset's top byte is `0xFF`
(only the low 24 bits are the file offset). Then `n` × u16 group ids (`0x103, 0x0B, 0x4E`).

**Entry id:** bits 0–7 = number of object groups, bits 8–20 = number of objects, bits 21+ =
PKG file number. Offset: low 24 bits.

**Group block** (from the end of the extra ids to `[0x06]`, CD: `0x26C..0x718`), for every
resource in order: `ngroups × u32` group descriptors (`kind | first << 8 | count << 21`: kind
1 = sprite sets / fonts, 2 = `CDA` refs, 3 = blob lists; `first` = global number of the first
object of this kind in the group), then `nobjects × u16` object sizes in 4-byte units. Objects
are stored one after another in the resource, so the sizes give every object's offset
(checked for all 74 resources; res 73 ends with zero fill after its 36 objects).
An asset number is global per kind: asset (kind, n) is in the group whose `first ≤ n <
first + count`, at object index = preceding groups' counts + (n − first).
Loader in the port: `src/data/pkg.c`.

### Resource = sequence of objects

Objects follow each other, each 4-byte aligned relative to the start of the resource.
Every object starts with `FF FF FF FF` (probably space for a runtime pointer), except the 4-byte
CD-audio references.

| Object | Recognised by | Content |
|---|---|---|
| sprite set | `u16 flags, u16 0x3000 \| (frames-1)` at +4 | frame table + pixels |
| blob list | `u16 n, u32 0, n × u32 size`, data | palettes, texts, sounds, tables |
| font | `u16 0`, two bytes (cell size?), `01` … | glyph widths + frame table (format open) |
| CD track | `"CDA" u8 track` (4 bytes, no FF prefix) | music track of a land |

### Sprite set

```
+0  FF FF FF FF
+4  u16 flags        0x0000 or 0x8006 (0x8006 sets include shadows/effects – meaning open)
+6  u16 0x3000 | (number of frames - 1)
+8  frame table, 16 bytes per frame:
      u16 index, u16 frame flags, s16 x, s16 y (hot spot), u16 w, u16 h,
      u32 data offset – relative to the start of THIS table entry
```

Frame flags: `0x4000` = RLE rows, `0x0000` = raw w×h bytes, `0x2000` = mirrored horizontally
(`0x6000`/`0xE000` frames point at the data of another frame – no own pixels).
The ground blitter ignores the mirror flag: in the edge tile sets frames 25–47 share the data
of frames 1–23 and are drawn unmirrored (DOS reference, demo start, 100 % equal quadrants).

RLE row: `u16 row length in bytes (incl. these 2)`, then opcodes until `00`:

| Byte | Meaning |
|---|---|
| `00` | end of row |
| `01nnnnnn` | n+1 literal pixels follow |
| `10nnnnnn` | skip **n+1** pixels (transparent) – checked pixel by pixel against the DOS version: with n the ground diamonds leave 1-pixel holes |
| `11nnnnnn v` | n+1 pixels of value v (shadow ellipses use v = 0 – probably "darken") |

Full-screen pictures are a 1-frame set, 320×200, each row `48 01 7f …` (5 × 64 literals).

### Palette

Blob of 770 bytes: `u8 first, u8 last` (`00 FF`) + 256 × RGB, 6 bits per component (VGA DAC).

### Content of CD `HORDE.PKG` (74 resources)

| Res | Content |
|---|---|
| 0 | mouse cursors (5 frames) |
| 1, 3, 35, 39, 47–51 | full-screen pictures + their palettes (2 palettes each, probably normal + fade/flash) |
| 2 | 8 sound samples: menus and screens (bank 0x600103) |
| 4 | one 21 KB blob, high entropy – compressed data (open) |
| 5 | main palette (title / map screens) |
| 6–14 | full-screen pictures (map of the Shrouded Realms, …) |
| 15, 52, 53 | fonts + UI sprites (+ texts in 52) |
| 16 | Chauncey (hero) – 207 frames |
| 18 | 27 sound samples: the fight (bank 0x2600503) |
| 20 | 20 hint texts ("Protect your houses and crops." …) |
| 21, 31, 34, 38, 42–45 | hordling types and other creatures (animations, explosion, death) |
| 22–26, 28, 30, 33, 37, 41 | buildings, units, objects |
| **27, 29, 32, 36, 40** | **the five lands**: isometric terrain tiles 30×16 (64), trees/buildings, effects, `CDA` tracks (2+3, 4+5, 6+7, 8+9, 10+11), land palette, 8 × 26-byte tables, 1530-byte table |
| 54 | in-game UI |
| 55–72 | 18 portraits/advisor pictures 149×123 (+ small blob) |
| 73 | credits (15 full-screen pictures, then zero fill) |

### Asset ids used by the code

The game refers to data with 32-bit ids (`0x31440` → handle): bits 21–31 = resource number
(1-based entry index), bits 8–20 = object number, bits 0–7 = kind. The entry id itself uses
bits 21+ as the **PKG file number** (0 = `HORDE.PKG`; the hard-disk edition spreads resources
over `PART2–6.PKG` this way). Resource loader: `0x3DF00` → `0x3DAAC`; per-group handlers are
called through the group table (`call [ebx+2]`).

### Font

```
+0  FF FF FF FF
+4  u16 0
+6  u8 cell height (10, 12, 11), u8 baseline? (8, 10, 11), u8 ? (3, 4, 6), u8 1
+10 98 bytes per-glyph data (meaning open; values 0x00–0x0F)
+0x6C 96 frames (characters 32–127), same 16-byte entries and RLE rows as sprite sets
```

Three fonts: res 15 object 0 (small), res 52 object 3, res 53 object 1.

### Land tables

In every land resource (27, 29, 32, 36, 40), after the palette:
- 8 blobs × 26 bytes = **palette cycling**: `u8 first, u8 last` (`0x18, 0x1F` = colours 24–31) +
  8 RGB triples (6-bit), each blob rotated by one colour – 8 animation steps (water);
- the land's sound bank (8-bit signed PCM, see "Sound samples": 0x3800B03, 0x3C00E03,
  0x4201203, 0x4A01703, 0x5201C03 for lands 0-4).

## LZHUF streams (resource 4, saved games)

The EXE has a stream module (`0x36AC8` open for read/write, `0x36A04` StartHuff) that is
**LZHUF** (Okumura/Yoshizaki: LZSS + adaptive Huffman) with **F = 16** instead of the usual 60:
N = 4096, THRESHOLD = 2, N_CHAR = 270, T = 539, ring filled with spaces, r = N − F.
Stream = `u32 output size` + bit stream (MSB first). Decoder: `tools/lzhuf.py`.

Resource 4 (one blob, 21 361 bytes) unpacks to exactly 230 990 bytes: the **attract-mode
demo**, two recorded games in the game's snapshot format (`tools/demo_dump.py`):

```
u32 0xFFFFFFFF                  start of a segment
0x2B82 bytes                    g_state (0x68F38): flags, land, season, money, map …
0x84 bytes                      second state block (0x6BABC)
u32                             random seed (Park–Miller)
repeat: u8 n (0 = end), n bytes raw object (52 small / 72 full), then
        u32 × object[+0x16] animation ids of its sprite parts
u32 × steps                     input word per step until the next 0xFFFFFFFF or end
```

Input word: bits 16–17 = source (0 key: bits 8–15 scan code, bits 0–7 ASCII; 1 joystick/keypad;
2 mouse), bit 19 = button 1, bit 20 = button 2, for the joystick byte 0 = dx and byte 1 = dy
(signed −1/0/+1). Segment 0: land 0 (Shimto), year 2 spring/summer, 136 objects, 23 046 inputs;
segment 1: land 1, 112 objects, 25 211 inputs. The objects with kind 255 are Chauncey
(life 72, at x 1280, y 1280 = cell 40, 20 – the centre of the map).

The loader (`0x22870`) is the same code path as loading a saved game, so these files are also
the reference for the port's own save format and a ready-made **replay test**: the port has to
reproduce both demos step by step.

## Sound samples

A sound bank is a blob list; every blob is one sample of **8-bit signed PCM** followed by a
3-byte trailer: `0xFF`, then the sample's own rate as u16 LE (e.g. 8363, 5500, 4000 Hz).
The sample is the blob without those 3 bytes. Banks: 0x600103 (resource 2, 8 samples:
menus, coins, cows, the meteor), 0x2600503 (resource 18, 27: the fight), 0x2800603 (9: the
placement phase), one per land (above), and one per hordling module (0x2C00803,
0x5601D03, 0x5801E03, 0x5A01F03, 0x4000F03, 0x4601303, 0x4E01803, 0x5C02003 for modules
0-7). A sample number is taken modulo the bank's count (`0x33BC8`). The Sound Blaster driver
(`SBLASTER`, init `0x3994C`) sets the mixer to 11 040 Hz (`[drv+8] = 0x2B20`, time constant
256 − ⌈10⁶/rate⌉ = 165 → real ≈ 10 990 Hz). Drivers: `SILENT`, `SM2`, `SBLASTER`, `MICRO`,
`GRAVIS` (table at `0x2FE64`, env var `BOBSOUND`). For Paula: period ≈ 322 (PAL).

## `.VDO` / `.VDX` – "RATVID" video

Decoder: `tools/ratvid.py` (PNG frames + WAV). Game code: header `0x3CCB4`, frame `0x3D0BC`,
RLE `0x451F2`, mask apply `0x45B80` / `0x45BC8` (unrolled code generated at `0x4561D`).

`.VDO` = one stream. `.VDX` = `u16 number of segments` + that many streams back to back (INTRO:
69 shots); each segment has its own header and palette, the picture carries over.

### Stream header (0x18 bytes + palette)

| Off | Type | Example | Meaning |
|---|---|---|---|
| 0x00 | 6 | `RATVID` | magic |
| 0x06 | u16 | 1 | version |
| 0x08 | u8 | 15 | frames per second |
| 0x09 | u8 | 1 | audio: 0 none, 1 = 8-bit mono, 2 = other layout (buffer ×2) |
| 0x0A | u16 | 11000 | sample rate |
| 0x0C | u16 | 733 | audio bytes per frame (≤ 4000) |
| 0x0E | u16 | 0 | ? |
| 0x10 | u16 | 348 | number of frames |
| 0x12 | u16 | 160 | width |
| 0x14 | u16 | 100 | height |
| 0x16 | u16 | 256 | palette colours, then colours × RGB, **8 bits per component** |

### Frame

```
u16 t
t == 0      : no picture change
t == 2      : "vertical" mode – each row starts as a copy of the row above; read u16 t again
t == 1      : key frame: u16 n, n bytes RLE -> whole w*h picture
otherwise   : change mask, t & 0x7FFF bytes (RLE if bit 15), 1 bit per pixel, MSB = leftmost
              u16 n: 0 = no pixels, 0xFFFF = u16 m + m bytes RLE, else n raw bytes
              -> new pixel values, in order of the set mask bits
then, if audio: 733 bytes of unsigned 8-bit PCM (the game XORs 0x80 for the Sound Blaster)
```

RLE (also used for masks): `u16 output size, u16 unused`, then `c`: bit 7 set → run of
`(c & 0x7F) + 1` copies of the next byte (`0x7F` → u16 count follows, +1); else `c` literal bytes.

The game can show the video doubled (320×200) and optionally brightens the palette by 25 %.

## CD audio

Tracks 2–13, Red Book. Tracks 2–11 belong to the five lands, two per land as `CDA` objects
of the land resource: the first (`0x3800002`, `0x3C00202`, `0x4200402`, `0x4A00602`,
`0x5200802`: tracks 2, 4, 6, 8, 10) is the fight, the second (`0x3800102`, `0x3C00302`, …:
tracks 3, 5, 7, 9, 11) the placement phase. The ending after land 4 (`0x2FA60`) asks for
`CDA 0x9400A02`; no code path asks for tracks 12 and 13 by number (they may belong to it).

For the Amiga build `tools/make_music.py` turns the user's rips (WAV) into `trackNN.raw`:
16-bit signed big-endian mono, 22 050 Hz, no header (about 74 MB for all twelve).

## `horde.ini`

Text configuration written by the game; keys seen: `MUSIC`, `SOUND`, `DETAIL`. Format to be
checked after a DOSBox run.
