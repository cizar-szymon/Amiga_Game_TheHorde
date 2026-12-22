/* A new game without a demo snapshot (both platforms), and a simple test player. */
#ifndef HORDE_NEWGAME_H
#define HORDE_NEWGAME_H

#include <stdint.h>

/* rnd seed, the land made, its first placement phase started; place >= 0 shortens the
   placement phase to that many steps (test). 0 = ok. */
int newgame_start(int land, uint32_t seed, int place);
/* test player: Chauncey walks to the nearest hordling and swings at it, boxes are closed */
uint32_t newgame_bot(void);

#endif
