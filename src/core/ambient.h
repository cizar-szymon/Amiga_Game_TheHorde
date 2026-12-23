/* Life around Chauncey (original land_ambient 0x1A3A8): water ripples, birds flying up
   from bushes (land 0), frogs (land 1). Uses the random generator like the original. */
#ifndef HORDE_AMBIENT_H
#define HORDE_AMBIENT_H

#include "object.h"

void land_ambient(void);            /* once per outer pass of land_run */
void ripple_think(Obj *o);          /* think 5 (0x18E6C) */
void critter_think(Obj *o);         /* think 3: 0x178D4 land 0, 0x17E24 land 1 */
void critter_death(Obj *o);         /* death 4 (0x178B4) */
/* the bird's last random value (kept by the port, saved with a bug report) */
extern uint32_t g_bird_last;

#endif
