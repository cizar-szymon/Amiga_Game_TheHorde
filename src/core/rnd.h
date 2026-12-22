/* The game's random generator: Park-Miller "minimal standard" (16807 mod 2^31-1). */
#ifndef HORDE_RND_H
#define HORDE_RND_H

#include <stdint.h>

extern uint32_t g_rnd_seed;

uint32_t rnd(void);
/* Sets the seed like the original (0 -> 1, values >= 2^31 folded); returns the old seed. */
uint32_t rnd_seed(uint32_t seed);

#endif
