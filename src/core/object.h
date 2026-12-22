/* Game objects (original pool 0x71A00 / 0x71A04, depth-sorted list 0x719F8).
   Only the fields used so far are decoded; the original record is kept in raw[]. */
#ifndef HORDE_OBJECT_H
#define HORDE_OBJECT_H

#include <stdint.h>
#include "../data/sprite.h"

#define OBJ_MAX    1000
#define OBJ_PARTS  8
#define OBJ_RAW    0x48

typedef struct {
    uint8_t  raw[OBJ_RAW];
    uint8_t  raw_len;           /* 0x48 full object, 0x34 small object */
    uint16_t flags;             /* +0x08 (low byte) and +0x09 (high byte) */
    int16_t  life;              /* +0x0A, -1 = free */
    uint8_t  think, after, death, coll;   /* +0x0C..+0x0F handler indices */
    int8_t   rate_acc;          /* +0x10 */
    uint8_t  rate;              /* +0x11 */
    uint8_t  period_cnt, period;          /* +0x12, +0x13 */
    uint8_t  kind;              /* +0x14 (Chauncey 0x0F, saved as 255) */
    uint8_t  height;            /* +0x15 */
    uint8_t  nparts;            /* +0x16 */
    uint32_t shape;             /* +0x18: ground layer drawn under the object */
    int16_t  px, py, pz;        /* +0x20..: position before this step */
    int16_t  x, y, z;           /* +0x2A..: y doubled */
    uint8_t  vel[20];           /* +0x34, full objects only (layout in vel.h) */
    uint32_t part[OBJ_PARTS];   /* +0x30 list; part 0 is not drawn */
    int16_t  up, down;          /* +0x00 / +0x04 list links (OBJ_NONE at the ends) */
    uint8_t  used;
} Obj;

/* Object pool and list of the original (0x10E50 obj_alloc, 0x110E4 obj_link, 0x110B4
   obj_unlink, 0x10F44 obj_free). The list is sorted by depth y - z: the head (obj_first
   0x110AC) has the largest depth (nearest to the viewer); every pass over the objects
   goes from the head down to the tail. Pool indices never move. */
#define OBJ_NONE (-1)
extern Obj g_obj[OBJ_MAX];
extern int g_obj_head, g_obj_tail;
extern int g_chauncey;          /* index of Chauncey (saved with kind 255) or -1 */

void objects_clear(void);
/* Free pool entry, cleared like 0x10E50 for a full object (flags 0x08, rate accumulator
   20, no velocity, no screen slots); not linked. -1 when the pool is full. */
int  obj_alloc(void);
void obj_free(int k);
/* Links k on the head side of `below`, or at the tail when below = OBJ_NONE. */
void obj_link(int k, int below);
void obj_unlink(int k);
/* 0x1113C: links k just below object e (tail side), or at the tail when e < 0 */
void obj_link_after(int k, int e);
/* object being updated by the think pass (0x7EDDC), -1 outside it */
extern int g_obj_cur;
/* 0x1118C: height = twice the height of the union of the frames of parts 1.. */
void obj_calc_height(Obj *o);

/* object flag bits (+0x08 = low byte, +0x09 = high byte) */
#define OF_DONE      0x0001     /* updated this step */
#define OF_AFTER     0x0002
#define OF_DYING     0x0008
#define OF_MOVED     0x0010
#define OF_FRAME     0x0020     /* frames changed */
#define OF_LIFEDOWN  0x0080
#define OF_NOVEL     0x0300     /* high byte 0x01 / 0x02: velocity not applied */
#define OF_SLIDE     0x1000     /* high byte 0x10 */
#define OF_TIMER     0x4000     /* rate timer fired this step */
#define OF_PERIOD    0x8000     /* period fired this step */

/* Frame word of a part: frame number << 16 | sprite set index. */
#define PART_FRAME(p)   ((unsigned)((p) >> 16))
#define PART_SET(p)     ((p) & 0xFFFFu)
uint32_t part_with_frame(uint32_t part, unsigned n);  /* original 0x31C7C: n mod count */
uint32_t part_next(uint32_t part);                    /* original 0x31D58 */
uint32_t part_prev(uint32_t part);                    /* original 0x31D90 */
uint32_t part_add(uint32_t part, int d);              /* original 0x31CBC */
/* 0x1155C for parts 0 and 1: mask bit i = set part i (one value: part 1 when bit 0 is
   clear); marks the frames changed. */
void obj_set_parts(Obj *o, unsigned mask, uint32_t p0, uint32_t p1);
/* Sets the rate timer: steps of 20 per step (original 0x1114C). */
void obj_set_timer(Obj *o, unsigned rate);
/* Sets the period (original 0x11180). */
void obj_set_period(Obj *o, unsigned n);

/* Reads the object records of a snapshot (after the state blocks and the seed).
   Returns bytes used or -1. */
long objects_load(const uint8_t *p, long size);
/* Draws all objects back to front for the view at (cam_x, cam_y). */
void objects_draw(Surface *s, int cam_x, int cam_y, int shadows);
/* Objects on the overview map (g_state 1): one small picture each (part 0). */
void objects_draw_overview(Surface *s, int cam_x, int cam_y);

#endif
