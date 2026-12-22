/* Map cells under world positions (original 0x1B2B4 / 0x1B3E8). */
#ifndef HORDE_WORLD_H
#define HORDE_WORLD_H

#include <stdint.h>

int  world_tables_load(void);
/* Cell under (x, y2) with y2 = y / 2. Returns -1 when the point is in no cell of the
   land, the terrain kind (2 or 6) when it is on the shore part of a water / kind-6 cell
   that borders another kind, else 0. (c, r) are set in every case. */
int  world_to_cell(int x, int y2, int *c, int *r);

#include "game.h"
static inline unsigned cell_kind(int c, int r) { return g.map[r + 2][c + 2] & 0x0F; }
static inline unsigned cell_occ(int c, int r) { return g.occ[r + 2][c + 2] & 0x3F; }

#endif
