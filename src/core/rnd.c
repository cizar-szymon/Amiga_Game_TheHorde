#include "rnd.h"

uint32_t g_rnd_seed = 1;

/* Schrage's method with q = 127773, r = 2836, exactly as the original computes it:
   no 64-bit arithmetic, so it is cheap on 68k as well. */
uint32_t rnd(void)
{
    uint32_t hi = g_rnd_seed / 127773u;
    uint32_t lo = g_rnd_seed % 127773u;
    uint32_t s = lo * 16807u - hi * 2836u;     /* wraps like the 32-bit original */
    if (s < 0x80000000u) {
        if (s == 0)
            s = 1;
    } else {
        s += 0x80000001u;
    }
    g_rnd_seed = s;
    return s;
}

uint32_t rnd_seed(uint32_t seed)
{
    uint32_t old = g_rnd_seed;
    if (seed == 0)
        seed = 1;
    else if (seed > 0x7FFFFFFFu)
        seed += 0x80000001u;
    g_rnd_seed = seed;
    return old;
}
