#include "palcycle.h"
#include "assets.h"

static const uint8_t *list;     /* blob list object */
static int first_blob, nblobs, step;
static uint32_t next_tick;

/* palette blob ids as in assets.c; the cycle list is the following blob object */
static const uint32_t land_pal[5] = { 0x3800903, 0x3C00C03, 0x4201003, 0x4A01503, 0x5201A03 };

void palcycle_start(int land, unsigned season, uint32_t now)
{
    list = 0;
    nblobs = 0;
    if (land < 0 || land > 4)
        return;
    if (land == 4 && (season & 3) == 1) {
        /* land 4, season 1: the extra palettes after the land palette */
        list = pkg_asset(&ga.pkg, land_pal[land], 0);
        first_blob = 1;
    } else {
        list = pkg_asset(&ga.pkg, land_pal[land] + 0x100, 0);
        first_blob = 0;
    }
    if (list)
        nblobs = pkg_blob_count(list) - first_blob;
    step = 0;
    next_tick = now + PALCYCLE_TICKS;
}

static void apply(const uint8_t *b)
{
    int first = b[0], last = b[1], i;
    for (i = first; i <= last && i < 256; i++) {
        const uint8_t *c = b + 2 + 3 * (i - first);
        ga.palette[i][0] = (uint8_t)((c[0] << 2) | (c[0] >> 4));
        ga.palette[i][1] = (uint8_t)((c[1] << 2) | (c[1] >> 4));
        ga.palette[i][2] = (uint8_t)((c[2] << 2) | (c[2] >> 4));
    }
}

int palcycle_update(uint32_t now)
{
    int changed = 0;
    if (nblobs <= 0)
        return 0;
    while ((int32_t)(now - next_tick) >= 0) {
        const uint8_t *b = pkg_blob(list, first_blob + step, 0);
        if (b && b[1] >= b[0])
            apply(b);
        step = (step + 1) % nblobs;
        next_tick += PALCYCLE_TICKS;
        changed = 1;
    }
    return changed;
}
