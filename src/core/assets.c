#include "assets.h"
#include "../data/exe.h"

#include <string.h>

Assets ga;

/* per land: tileset 6, palette blob (original 0x1B05F switch) */
static const uint32_t land_tiles[5] = { 0x3804101, 0x3C05901, 0x4207401, 0x4A09001, 0x520AD01 };
static const uint32_t land_pal[5]   = { 0x3800903, 0x3C00C03, 0x4201003, 0x4A01503, 0x5201A03 };

int assets_open(const char *pkg_path)
{
    memset(&ga, 0, sizeof(ga));
    if (pkg_open(&ga.pkg, pkg_path))
        return -1;
    ga.edge_tiles = exe_data(0x60BB0, 256 * 4);
    return ga.edge_tiles ? 0 : -2;
}

void assets_set_palette(const uint8_t *blob)
{
    int first = blob[0], last = blob[1], i;
    for (i = first; i <= last && i < 256; i++) {
        const uint8_t *c = blob + 2 + 3 * (i - first);
        ga.palette[i][0] = (uint8_t)((c[0] << 2) | (c[0] >> 4));
        ga.palette[i][1] = (uint8_t)((c[1] << 2) | (c[1] >> 4));
        ga.palette[i][2] = (uint8_t)((c[2] << 2) | (c[2] >> 4));
    }
}

int assets_load_land(int land)
{
    int i;
    uint16_t num = 0x3A;
    const uint8_t *pal;
    if (land < 0 || land > 4)
        return -1;
    /* common tilesets: resource 27 (1-based) sets 58.., index 6 is land specific */
    for (i = 0; i < 8; i++) {
        if (i == 6) {
            num--;
        } else {
            ga.tileset[i] = pkg_asset(&ga.pkg, ASSET_ID(0x1B, num, ASSET_SPRITES), 0);
            if (!ga.tileset[i])
                return -2;
        }
        num++;
    }
    ga.tileset[8] = ga.tileset[9] = ga.tileset[7];
    ga.tileset[6] = pkg_asset(&ga.pkg, land_tiles[land], 0);
    pal = pkg_asset(&ga.pkg, land_pal[land], 0);
    if (!ga.tileset[6] || !pal)
        return -3;
    assets_set_palette(pkg_blob(pal, 0, 0));
    return 0;
}
