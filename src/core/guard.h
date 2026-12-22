/* Guards (kind 3): after 5 (0x25A30), collide 4 (0x25984). */
#ifndef HORDE_GUARD_H
#define HORDE_GUARD_H

#include "object.h"
#include "collide.h"

void guard_after(Obj *o);
void archer_after(Obj *o);
void guard_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob);

#endif
