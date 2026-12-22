/* Villagers of the placement view and think 10 (module 0x26824) */
#ifndef HORDE_VILLAGER_H
#define HORDE_VILLAGER_H

#include "object.h"

void villager_new(void);        /* 0x26BA8 */
void think10(Obj *o);           /* 0x265D0: villagers, and ruins outside the placement view */

#endif
