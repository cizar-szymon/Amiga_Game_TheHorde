/* Walls (kinds 5 and 6): shapes that follow the neighbouring wall pieces. */
#ifndef HORDE_WALL_H
#define HORDE_WALL_H

#include "object.h"

/* 0x17364: neighbour mask of the wall of `kind` in cell (c, r) (bits 3..0 = the
   diagonal neighbours up-left, down-left, down-right, up-right; 1 = no such wall there).
   With `recurse` the diagonal neighbours of that kind are updated instead of (c, r). */
unsigned wall_neighbours(unsigned kind, int c, int r, int recurse);

/* after 6 (0x172C0): pictures of a wall piece from the frame of its shape */
void wall_after(Obj *o);

#endif
