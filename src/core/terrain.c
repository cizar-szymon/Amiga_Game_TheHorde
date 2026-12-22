#include "terrain.h"
#include "game.h"
#include "assets.h"
#include "le.h"

/* quadrant offsets subtracted from the cell centre: top, right, bottom, left */
static const int quad_dx[4] = { 16, 0, 16, 32 };
static const int quad_dy[4] = { 16, 8, 0, 8 };

void terrain_draw(Surface *s, int cam_x, int cam_y)
{
    int c0 = (cam_x >> 5) - 1, c1 = ((cam_x + s->w) >> 5) + 2;
    int r0 = (cam_y >> 5) - 1, r1 = ((cam_y + s->h) >> 5) + 2;
    int r, c, q;
    if (c0 < -2) c0 = -2;
    if (c1 > MAP_W + 1) c1 = MAP_W + 1;
    if (r0 < -2) r0 = -2;
    if (r1 > MAP_H + 1) r1 = MAP_H + 1;

    for (r = r0; r <= r1; r++) {
        for (c = c0; c <= c1; c++) {
            uint16_t cell = g.map[r + 2][c + 2];
            int kind = cell & 0x0F;
            const uint8_t *edges = ga.edge_tiles + 4 * (cell >> 8);
            unsigned var = g.variant[r + 2][c + 2];
            int cx = c * 32 - cam_x;
            int cy = r * 32 + (c & 1) * 16 - cam_y;
            const uint8_t *set = ga.tileset[kind];
            for (q = 0; q < 4; q++, var >>= 1) {
                Frame f;
                int tile = kind == 0 ? (int)(var & 0x1F) : (int)(var & 1) * 24 + edges[q];
                if (!set || sprite_frame(set, tile, &f))
                    continue;
                /* the ground blitter ignores the mirror flag: frames 25-47 of the edge
                   sets share the data of frames 1-23 and appear unmirrored (checked
                   pixel by pixel against the DOS version) */
                f.flags &= (uint16_t)~FRAME_MIRROR;
                sprite_draw(s, &f, cx - quad_dx[q] + f.x, cy - quad_dy[q] + f.y);
            }
        }
    }
}

/* 0x1C09C: overview of the whole land at 1/8 scale, every cell one frame of its tileset:
   plain ground (kind 0) frame 0x20 + variant, other kinds frame 0x30 + the bits 1, 3, 5, 7
   of the edge byte. Cells are 4 x 8 pixels, odd columns 4 pixels lower. */
void terrain_draw_overview(Surface *s, int cam_x, int cam_y)
{
    /* playable area at 1/8 scale (its y is in doubled units, like the overview's) */
    int ax = rd_les16(g.raw + 0x2B70), ay = rd_les16(g.raw + 0x2B72);
    int ax0 = ax / 8, ay0 = ay / 8;
    int ax1 = (ax + rd_les16(g.raw + 0x2B74) - 1) / 8 + 1;
    int ay1 = (ay + rd_les16(g.raw + 0x2B76) - 1) / 8 + 1;
    int r, c;
    for (r = -2; r <= MAP_H + 1; r++) {
        for (c = -2; c <= MAP_W + 1; c++) {
            uint16_t cell = g.map[r + 2][c + 2];
            int kind = cell & 0x0F, hb = cell >> 8, tile;
            int x = c * 4 - 4, y = r * 8 + (c & 1) * 4 - 4;
            const uint8_t *set = ga.tileset[kind];
            Frame f;
            /* cells whose 7 x 8 box misses the area are left out (other draw handler) */
            if (x + 7 <= ax0 || x >= ax1 || y + 8 <= ay0 || y >= ay1)
                continue;
            if (kind == 0)
                tile = 0x20 + (g.variant[r + 2][c + 2] & 0x0F);
            else
                tile = 0x30 | ((hb >> 1) & 1) | ((hb >> 2) & 2) | ((hb >> 3) & 4) | ((hb >> 4) & 8);
            if (!set || sprite_frame(set, tile, &f))
                continue;
            f.flags &= (uint16_t)~FRAME_MIRROR;
            sprite_draw(s, &f, x - cam_x + f.x, y - cam_y + f.y);
        }
    }
}
