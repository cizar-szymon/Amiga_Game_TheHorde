/* The village between seasons: objects made from map cells, houses, fields, paths,
   crops, the play area and the start of a season (0x16C48). */
#ifndef HORDE_VILLAGE_H
#define HORDE_VILLAGE_H

#include "object.h"

/* 0x1BED4 without the placement checks: terrain kind of a cell and the edge bits */
void map_set_kind(int c, int r, unsigned kind);
/* 0x19228: puts `kind` on cell (c, r) with its object; 0 = clears the cell */
int cell_put(int c, int r, unsigned kind);
/* after 0x15 (0x196EC): weeds spread in the placement view */
void weed_after(Obj *o);
/* 0x2047C: grows the play area by (dw, dh) and makes the trees inside it */
void area_grow(int dw, int dh);
/* 0x18264: decorations up to 40 (have = how many there are) */
void decorations_add(unsigned have);
/* 0x1D6D4: fields of every house (mode 0 sow, 1 after a season, 2 want, 4 none: only the reserve marks cleared) */
void houses_fields(unsigned mode);
/* 0x1BED4: cell (c, r) gets terrain `kind` (price and rules in the placement view) */
int terrain_set(int c, int r, unsigned kind);
/* 0x1BC78: snow melts on the cell and (each one half) round it */
void snow_melt(int c, int r);
/* 0x25C44 / 0x26310: a guard (kind 3) or kind 4, standing (lying 0) or lying (1) */
int guard_make(unsigned kind, int lying);
/* land 3: after 0x1B of the stand and its sparkles (0x2F454); the stand picture
   (0x2F67C, effects only) */
void piece_after(Obj *o);
void stand_scene(void);
/* 0x2E314: button 1 in the placement view at world x and half y */
int placement_click(int x, int y);
/* 0x17128 at the end of a season: a young tree grows */
void tree_grow(Obj *o, int c, int r);
/* 0x16C48: the start of a season */
void season_begin(void);

void nest_click(Obj *o);            /* 0x227C0 */
void nest_after(Obj *o);            /* after 0x17 (0x220BC): a hordling nest */

#endif
