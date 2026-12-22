/* Hordlings (module 0x14238 .. 0x157C0): walking AI, swimming. */
#ifndef HORDE_HORDLING_H
#define HORDE_HORDLING_H

#include "object.h"

int  hordling_tables_load(void);     /* speed table from the EXE */
void hordling_think(Obj *o);         /* think 2, 8, 22, 24 (0x15534) */
void hordling_swim(Obj *o);          /* think 9 (0x14590) */
void hordling_death(Obj *o);         /* death 1 (0x1557C) */
void hordling_take(Obj *o, Obj *h);  /* 0x13C10: h takes o */
void crop_enter(int c, int r, Obj *who); /* 0x27274 */
void crop_after(Obj *o);             /* after 8 (0x26ED4) */
void hordling_eat(Obj *o);           /* think 0x0E (0x15F3C) */

/* 0x120C8: splash (frame 0: Chauncey set 6, last frame, life 9) linked after g_obj_cur */
/* 0x129A4: the hordling registered on cell (c, r) dies (Chauncey steps on it) */
void cell_hordling_dies(int c, int r, int from);
/* type 4 (land 1): set-up 0x27900, think 0x0B, after 9, climbing a tree 0x2775C */
/* type 3, the shaman (module 0x255FC) */
/* 0x16AFC: one building fewer left to lose; none left = game over */
void village_loss(void);
void hordling3_init(Obj *o);
void hordling_rise(Obj *o);         /* 0x15C7C, think 0x0C: a dead hordling rises */
void hordling3_think(Obj *o);       /* think 7 */
void hordling3_wait(Obj *o);        /* think 0x15 */
void h3_flame_after(Obj *o);        /* after 3 */
void h3_appear(Obj *o);             /* after 0x0F */
void h3_teleport(Obj *o);           /* after 0x10 */
void h3_aim(Obj *o);                /* after 0x11 */
void h3_spell(Obj *o);              /* after 0x12 */
void hordling4_init(Obj *o);
/* 0x29DE4: a throwing hordling looks for a target and throws */
void hordling_throw(Obj *o, int range, int speed, unsigned base, unsigned per, unsigned mframe);
void hordling4_think(Obj *o);
void hordling4_after(Obj *o);
/* hordling type 7 (kind 0x17): set-up 0x29B04, think 0x17, after 0x0B, the gun's shots
   (after 0x19, collide 9) */
void hordling7_init(Obj *o);
void hordling7_think(Obj *o);
void hordling7_after(Obj *o);
void hordling7_shot_after(Obj *o);
void hordling7_shot_collide(Obj *self, const Obj *other);
void hordling4_tree(Obj *o, unsigned t);
int splash(const Obj *src, uint32_t part, int frame, int life);
/* 0x19168: object of the given kind standing at the centre of cell (c, r), searched in
   the list around object `from` (OBJ_NONE: from the head) */
int object_at_cell(int c, int r, int from, unsigned kind);

#endif
