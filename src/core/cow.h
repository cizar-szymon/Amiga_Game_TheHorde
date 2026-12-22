/* Cows (kind 2): after 19 (0x1750C). */
#ifndef HORDE_COW_H
#define HORDE_COW_H

#include "object.h"

void cow_after(Obj *o);

/* 0x1777C: a new cow (not linked), lying down when `lying`; OBJ_NONE when full */
int cow_new(int lying);

#endif
