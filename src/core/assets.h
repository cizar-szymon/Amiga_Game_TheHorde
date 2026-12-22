/* Graphics of the current land, loaded like the original land loader (0x1B020, 0x1AF80). */
#ifndef HORDE_ASSETS_H
#define HORDE_ASSETS_H

#include <stdint.h>
#include "../data/pkg.h"

typedef struct {
    Pkg pkg;
    const uint8_t *tileset[16];  /* by terrain kind; 6 land specific, 8 and 9 = 7 */
    uint8_t palette[256][3];     /* 8-bit RGB */
    const uint8_t *edge_tiles;   /* 256 x 4 quadrant tile numbers (EXE 0x60BB0) */
} Assets;

extern Assets ga;

int assets_open(const char *pkg_path);      /* 0 = ok */
int assets_load_land(int land);             /* 0 = ok */
/* Palette blob (u8 first, u8 last, RGB 6-bit) into ga.palette. */
void assets_set_palette(const uint8_t *blob);

#endif
