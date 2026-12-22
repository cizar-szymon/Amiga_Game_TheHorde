/* Colour cycling of a land (water), original task 0x33734 started in land_run (0x10711):
   every 12 ticks of the 128 Hz clock the next block of a blob list is copied into the
   palette. A block = u8 first, u8 last, (last - first + 1) x RGB (6-bit). */
#ifndef HORDE_PALCYCLE_H
#define HORDE_PALCYCLE_H

#include <stdint.h>

#define PALCYCLE_TICKS 12

void palcycle_start(int land, unsigned season, uint32_t now_ticks);
/* Applies due steps to ga.palette; returns 1 when the palette changed. */
int  palcycle_update(uint32_t now_ticks);

#endif
