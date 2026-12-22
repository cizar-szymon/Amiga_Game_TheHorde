/* Object collisions (0x19E20 with the swept shape test 0x347DC) and the collide
   handlers of the objects (table 0x607F0, index = object +0x0F). docs/ENGINE.md,
   "Collisions". */
#ifndef HORDE_COLLIDE_H
#define HORDE_COLLIDE_H

#include "object.h"

#define OF_ACCEPT 0x0400        /* set by a handler: take the contact position */

/* Position block a handler gets: contact position (y halved) it may change, and the
   position before the step. */
typedef struct { int16_t x, y, px, py; } CollBlk;

/* 0x19E20: tests object k against its neighbours in the list (other than `from`) within
   the first `lim` 256ths of its move; neighbours whose flags lack all of `mask` are
   updated first. Returns 0x400 when k was moved and tested again. */
extern int g_coll_trace;
int  collide_object(int k, int from, unsigned lim, unsigned mask);

void static_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob);   /* 3 */
void weapon_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob);   /* 5, 8 */
/* 0x22DF8: spark where weapon w (block wb) meets target o (block ob) */
void hit_spark(const Obj *w, const CollBlk *wb, const Obj *o, const CollBlk *ob);
void object_destroyed(Obj *o);
void burn_think(Obj *o);                   /* think 4 (0x16F24): burning */              /* 0x18BD8 */
void building_wreck(const Obj *b);          /* 0x26D18 for kinds 0x0C..0x0E */
void eaten_restore(const Obj *src);         /* 0x26D18 */
void static_death(Obj *o);                  /* death 2 */
void sword_spawn(void);         /* 0x23024 */
void sword_think(Obj *o);       /* think 0x0F of the sword's hit shape */

/* in the object modules */
void chauncey_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob);  /* 1 */
void hordling_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob);  /* 2 */
void critter_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob);   /* 10, land 1 */

void blast_collide(Obj *self, Obj *other);

/* 0x11654: moves object k out of the objects it overlaps, coming from (dx, dy) away
   (y halved); with `repeat` until it is free. Returns the number of overlaps found. */
/* 0x11208: moves object k to its place in the list (overlapping shapes: higher top in
   front), passing over objects with any of `mask`; returns an object k overlaps or
   OBJ_NONE. */
int obj_resort(int k, unsigned mask);

int obj_push_apart(int k, int dx, int dy, int repeat);

#endif
