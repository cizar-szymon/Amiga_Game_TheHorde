/* Making a new land (0x28900 with 1): terrain and what stands on it from the map seed. */
#ifndef HORDE_LANDGEN_H
#define HORDE_LANDGEN_H

/* Fills g.map / g.occ for g.land from g.map_seed (also the variants and the random seed).
   0 = done, -1 = land not ported yet. */
int land_generate(void);

int land_middle(int c, int r);   /* 0x27E90 with kind 10 */
/* 0x27E90 with another kind: cells round (c0, r0) become `kind` (craters: 4) */
void round_area_kind(int c0, int r0, int rad, unsigned kind);

#endif
