/* Chauncey (module 0x13A94): think 1 / 0x14 (0x12BA4), movement (0x124F0),
   sword swing (after handler 1 = 0x13504, think 0x0F = 0x12A5C). */
#ifndef HORDE_CHAUNCEY_H
#define HORDE_CHAUNCEY_H

#include "object.h"

void chauncey_think(Obj *o);        /* think 1 and 0x14 */
void chauncey_swing(Obj *o);        /* think 0x0F */
void chauncey_dizzy(Obj *o);         /* think 0x11 (0x12388) */
void chauncey_after(Obj *o);
/* 0x11AE0: item 6's glow round Chauncey; with NULL it is made (after 0x1A), else its
   after handler */
void heal_glow(Obj *o);
/* item 8's light (0x236B0 with life 600) and its sparks (life 6); after 0x14 (0x23818) */
void lure_new(const Obj *src, int life);
void lure_after(Obj *o);
/* item 12's flyer (0x2F218) and after 0x16 of it and its bombs (0x2F054) */
void flyer_new(void);
/* think 0x0D: item 0x0B's shot (0x233AC) */
void shot_think(Obj *o);
/* 0x130C8 with an object: a heart of lost life flying off from it */
void heart_spawn(const Obj *from);
/* think 6: the speed bonus's dust puff (0x13424) */
void puff_think(Obj *o);
void flyer_after(Obj *o);
void chauncey_bump_after(Obj *o);   /* after handler 0x0C (0x13634) */        /* after handler 1 */
void chauncey_teleport(Obj *o);     /* think 0x13: arriving after a teleport */
void chauncey_hurt_think(Obj *o);   /* think 0x10: thrown back after a hit */
void heart_after(Obj *o);           /* after handler 0x0D: heart rising from Chauncey */

/* 0x11A9C: Chauncey's facing 0..7 */
unsigned chauncey_facing(void);

void chauncey_death(Obj *o);         /* death 3 */

#endif
