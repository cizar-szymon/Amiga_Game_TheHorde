/* Registered sprite sets ("animation table", original 0x824D0/0x824D4).
   The game registers sprite sets in a fixed order (module inits, then the land, then the
   hordlings); objects refer to frames as (frame << 16 | set index), index counted from 1.
   Order and sources: docs/ENGINE.md, "Sprite set registration". */
#ifndef HORDE_ANIM_H
#define HORDE_ANIM_H

#include <stdint.h>
#include "../data/sprite.h"

#define ANIM_MAX 128

/* Rebuilds the table for a land; hordling_flags = byte 0x5A of the extra state block. */
int anim_register_land(int land, unsigned hordling_flags);
/* hordling_flags of the last registration (the table can be older than byte 0x5A; a bug
   report saves it) */
extern unsigned g_anim_hflags;
/* Frame of an animation id; 0 if the id is null or unknown. */
int anim_frame(uint32_t id, Frame *f);
/* Number of frames of registered set idx (0 if none). */
int anim_count(unsigned idx);
/* Frame number n of the set of id (the original 0x31C7C: n modulo the frame count). */
int anim_frame_of_set(uint32_t id, unsigned n, Frame *f);

/* Number of the first of the 6 land sets of 0x270EC (original 0x824B0). Sets count from 1;
   Chauncey's module registers first, so its base (0x7ED08) is 1. */
extern unsigned g_anim_land6;
extern unsigned g_anim_piece;   /* 0x8267C: land 3, the four pieces (0x2F8CC) */
/* first sets of the projectile module 0x2422C (0x7FD88) and of the item drops 0x1F044
   (0x7FD40: +0 for kind 1, +1 kind 0x19, +2 kind 0x1C coins) */
extern unsigned g_anim_proj, g_anim_items;
/* first of the two sets of 0x26824 (0x824AC): ruins of buildings */
extern unsigned g_anim_pair;
extern unsigned g_anim_vill;
extern unsigned g_anim_weed;     /* 0x7EDD8: weeds (kind 0x1A), 3 sets */     /* 0x824AE: villagers of the placement view, 2 sets */
/* first of the three sets of the guards (kind 3, 0x25C0C, 0x824A4) */
extern unsigned g_anim_guard;
/* first of the five sets of the cows (kind 2, 0x17738, 0x7EDC8) */
extern unsigned g_anim_cow;
extern unsigned g_anim_wall;
/* land sets of 0x1B020: houses (0x7EDBC: +0..2 the three kinds, +3 ground, +4 small
   picture) and trees (0x7EDC0: +0..2 kinds, +3 ground, +4 small picture, +5.. young) */
extern unsigned g_anim_house, g_anim_tree;     /* 0x7EDC4: kind 6 sets +0..2, kind 5 sets +3..5 */
#define SET_CHAUNCEY 1u         /* 0x7ED08 */

/* Hordling modules (records of 0x16 bytes at 0x7ED0C, one per hordling type = kind - 0x10):
   first set index and three frame numbers given to 0x2A068. `walk` = 8 directions of
   walking frames, `swim` = first frame of swimming (+0x12 .. +0x20 used by think 9). */
#define HMOD_MAX 8
typedef struct { unsigned base; uint16_t walk, b, swim; } HordeMod;
extern HordeMod g_hmod[HMOD_MAX];

#endif
