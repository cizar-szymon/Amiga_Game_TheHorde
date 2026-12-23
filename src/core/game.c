#include "game.h"
#include "le.h"
#include "rnd.h"

#include <string.h>

Game g;
int g_view_w = 320, g_view_h = 200;

/* offsets inside the 0x2B82 state block (linear address - 0x68F38) */
#define OFS_FLAGS      0x0000
#define OFS_PREVFLAGS  0x0004
#define OFS_LAND       0x0008
#define OFS_SEASON     0x000A
#define OFS_MONEY      0x000C
#define OFS_MAPSEED    0x0012
#define OFS_MAP        0x0016
#define OFS_OCC        0x1CF6
#define OFS_AREA       0x2B70
/* offsets inside the 0x84 extra block (linear - 0x6BABC) */
#define XOFS_CAM       0x0054

long game_load_snapshot_state(const uint8_t *p, long size)
{
    const uint8_t *s, *x;
    int r, c;
    if (size < 4 + STATE_SIZE + EXTRA_SIZE + 4 || rd_le32(p) != 0xFFFFFFFFu)
        return -1;
    s = p + 4;
    x = s + STATE_SIZE;
    memcpy(g.raw, s, STATE_SIZE);
    memcpy(g.raw_extra, x, EXTRA_SIZE);
    g.flags = rd_le32(s + OFS_FLAGS);
    g.prev_flags = rd_le32(s + OFS_PREVFLAGS);
    g.land = rd_le16(s + OFS_LAND);
    g.season = rd_le16(s + OFS_SEASON);
    g.money = rd_le32(s + OFS_MONEY);
    g.map_seed = rd_le32(s + OFS_MAPSEED);
    for (r = 0; r < MAPA_H; r++)
        for (c = 0; c < MAPA_W; c++) {
            g.map[r][c] = rd_le16(s + OFS_MAP + 2 * (r * MAPA_W + c));
            g.occ[r][c] = s[OFS_OCC + r * MAPA_W + c];
        }
    g.area_x = rd_les16(s + OFS_AREA);
    g.area_y = rd_les16(s + OFS_AREA + 2);
    g.area_w = rd_les16(s + OFS_AREA + 4);
    g.area_h = rd_les16(s + OFS_AREA + 6);
    g.cam_x = rd_les16(x + XOFS_CAM);
    g.cam_y = rd_les16(x + XOFS_CAM + 2);
    g.rnd_seed = rd_le32(x + EXTRA_SIZE);
    return 4 + STATE_SIZE + EXTRA_SIZE + 4;
}

/* The state block as the original keeps it: the raw bytes with the fields the port keeps
   as native values written back. */
void game_store_state(uint8_t *s)
{
    int r, c;
    memcpy(s, g.raw, STATE_SIZE);
    wr_le32(s + OFS_FLAGS, g.flags);
    wr_le32(s + OFS_PREVFLAGS, g.prev_flags);
    wr_le16(s + OFS_LAND, g.land);
    wr_le16(s + OFS_SEASON, g.season);
    wr_le32(s + OFS_MONEY, g.money);
    wr_le32(s + OFS_MAPSEED, g.map_seed);
    for (r = 0; r < MAPA_H; r++)
        for (c = 0; c < MAPA_W; c++) {
            wr_le16(s + OFS_MAP + 2 * (r * MAPA_W + c), g.map[r][c]);
            s[OFS_OCC + r * MAPA_W + c] = g.occ[r][c];
        }
    wr_le16(s + OFS_AREA, (uint16_t)g.area_x);
    wr_le16(s + OFS_AREA + 2, (uint16_t)g.area_y);
    wr_le16(s + OFS_AREA + 4, (uint16_t)g.area_w);
    wr_le16(s + OFS_AREA + 6, (uint16_t)g.area_h);
}

/* Takes a state block (a saved game, 0x2A3FC): the option bits 0xE0018 of g_state stay
   as they are. The extra block, the objects and the random seed are not part of it. */
void game_take_state(const uint8_t *s)
{
    int r, c;
    uint32_t keep = g.flags & 0xE0018u;
    memcpy(g.raw, s, STATE_SIZE);
    g.flags = (rd_le32(s + OFS_FLAGS) & 0xFFF1FFE7u) | keep;
    g.prev_flags = rd_le32(s + OFS_PREVFLAGS);
    g.land = rd_le16(s + OFS_LAND);
    g.season = rd_le16(s + OFS_SEASON);
    g.money = rd_le32(s + OFS_MONEY);
    g.map_seed = rd_le32(s + OFS_MAPSEED);
    for (r = 0; r < MAPA_H; r++)
        for (c = 0; c < MAPA_W; c++) {
            g.map[r][c] = rd_le16(s + OFS_MAP + 2 * (r * MAPA_W + c));
            g.occ[r][c] = s[OFS_OCC + r * MAPA_W + c];
        }
    g.area_x = rd_les16(s + OFS_AREA);
    g.area_y = rd_les16(s + OFS_AREA + 2);
    g.area_w = rd_les16(s + OFS_AREA + 4);
    g.area_h = rd_les16(s + OFS_AREA + 6);
}

/* The 8 neighbours of cell (c, r), in the order of the edge bits (original 0x1AB78):
   up, up-right, right, down-right, down, down-left, left, up-left. Odd columns sit half
   a row lower. */
void map_neighbours(int c, int r, int nc[8], int nr[8])
{
    int odd = c & 1;
    nc[0] = c;     nr[0] = r - 1;
    nc[1] = c + 1; nr[1] = odd ? r : r - 1;
    nc[2] = c + 2; nr[2] = r;
    nc[3] = c + 1; nr[3] = odd ? r + 1 : r;
    nc[4] = c;     nr[4] = r + 1;
    nc[5] = c - 1; nr[5] = odd ? r + 1 : r;
    nc[6] = c - 2; nr[6] = r;
    nc[7] = c - 1; nr[7] = odd ? r : r - 1;
}

/* Edge byte: bit i set when neighbour i (inside the bordered array) has another terrain
   kind. Same result as the original full pass 0x27DCC -> 0x1BED4 after loading. */
void game_compute_edges(void)
{
    int r, c, i, nc[8], nr[8];
    for (r = -2; r < MAP_H + 2; r++)
        for (c = -2; c < MAP_W + 2; c++) {
            int kind = g.map[r + 2][c + 2] & 0x0F, e = 0;
            map_neighbours(c, r, nc, nr);
            for (i = 0; i < 8; i++) {
                if (nc[i] < -2 || nr[i] < -2 || nc[i] >= MAP_W + 2 || nr[i] >= MAP_H + 2)
                    continue;
                if ((g.map[nr[i] + 2][nc[i] + 2] & 0x0F) != kind)
                    e |= 1 << i;
            }
            g.map[r + 2][c + 2] = (uint16_t)(e << 8 | kind);
        }
}

void game_make_variants(void)
{
    int r, c;
    rnd_seed(g.map_seed);
    for (r = 0; r < MAPA_H; r++)
        for (c = 0; c < MAPA_W; c++)
            g.variant[r][c] = (uint8_t)rnd();
}
