/* Dropped objects (0x1E7B8), after 0x0E (0x1EA7C), bomb collide 11 (0x1E9A4). */
#ifndef HORDE_ITEMS_H
#define HORDE_ITEMS_H

#include "object.h"
#include "collide.h"

/* 0x1E7B8: object of kind 1, 0x19 or 0x1C left where `from` stands */
Obj *item_drop(const Obj *from, unsigned kind);
void item_after(Obj *o);
/* 0x23B98: a meteor (src NULL: random target, Chauncey: his x / y), its trail, or the
   impact of `src`; 0 = it hit (or no object free) */
int meteor_fall(Obj *src);
/* after 0x18 of kind 0x1D (0x24088) */
void meteor_after(Obj *o);
void bomb_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob);

#endif
