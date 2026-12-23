#include "terrain.h"
#include "game.h"
#include "assets.h"
#include "le.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* quadrant offsets subtracted from the cell centre: top, right, bottom, left */
static const int quad_dx[4] = { 16, 0, 16, 32 };
static const int quad_dy[4] = { 16, 8, 0, 8 };

/* cells c0..c1, r0..r1 (clamped to the map with its border) in the original's order */
static void draw_cells(Surface *s, int cam_x, int cam_y, int c0, int c1, int r0, int r1)
{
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

void terrain_draw_direct(Surface *s, int cam_x, int cam_y)
{
    draw_cells(s, cam_x, cam_y, (cam_x >> 5) - 1, ((cam_x + s->w) >> 5) + 2,
               (cam_y >> 5) - 1, ((cam_y + s->h) >> 5) + 2);
}

/* Port only: the ground of the whole land drawn once into a big buffer in blocks of
   64 x 64 pixels, each drawn when the view first needs it; a changed map cell (kind,
   edges, variant) or other tile sets mark the blocks around it for drawing again. A block
   is drawn with all cells that can reach it, in the original order and clipped to the
   block, so it holds the same pixels as the direct drawing (g_ground_check compares). */
#define GC_X0   (-128)                  /* world pixel of the buffer's top-left */
#define GC_Y0   (-128)
#define GC_W    ((MAP_W + 8) * 32)
#define GC_H    ((MAP_H + 8) * 32)
#define GC_B    64
#define GC_BW   (GC_W / GC_B)
#define GC_BH   (GC_H / GC_B)
static uint8_t *gc_pix;
static uint8_t gc_ok[GC_BH][GC_BW];
static uint16_t gc_map[MAPA_H][MAPA_W];
static uint8_t gc_var[MAPA_H][MAPA_W];
static const uint8_t *gc_sets[16], *gc_edges;
int g_ground_check;
long g_ground_diff;

static void gc_mark(int x0, int y0, int x1, int y1)    /* world pixels, x1 / y1 exclusive */
{
    int bx0 = (x0 - GC_X0) / GC_B, bx1 = (x1 - 1 - GC_X0) / GC_B;
    int by0 = (y0 - GC_Y0) / GC_B, by1 = (y1 - 1 - GC_Y0) / GC_B, bx, by;
    if (bx0 < 0) bx0 = 0;
    if (by0 < 0) by0 = 0;
    if (bx1 >= GC_BW) bx1 = GC_BW - 1;
    if (by1 >= GC_BH) by1 = GC_BH - 1;
    for (by = by0; by <= by1; by++)
        for (bx = bx0; bx <= bx1; bx++)
            gc_ok[by][bx] = 0;
}

/* what changed since the last frame */
static void gc_update(void)
{
    int r, c, all = memcmp(gc_sets, ga.tileset, sizeof gc_sets) != 0 || gc_edges != ga.edge_tiles;
    if (all) {
        memcpy(gc_sets, ga.tileset, sizeof gc_sets);
        gc_edges = ga.edge_tiles;
        memset(gc_ok, 0, sizeof gc_ok);
    }
    if (memcmp(gc_map, g.map, sizeof gc_map) || memcmp(gc_var, g.variant, sizeof gc_var)) {
        for (r = 0; r < MAPA_H; r++)
            for (c = 0; c < MAPA_W; c++)
                if (((gc_map[r][c] ^ g.map[r][c]) & 0xFF0F) || gc_var[r][c] != g.variant[r][c]) {
                    int x = (c - 2) * 32, y = (r - 2) * 32 + ((c - 2) & 1) * 16;
                    if (!all)
                        gc_mark(x - 64, y - 64, x + 64, y + 64);
                }
        memcpy(gc_map, g.map, sizeof gc_map);
        memcpy(gc_var, g.variant, sizeof gc_var);
    }
}

static void gc_draw_block(int bx, int by)
{
    Surface s;
    int x = GC_X0 + bx * GC_B, y = GC_Y0 + by * GC_B, r;
    surf_init(&s, gc_pix, GC_W, GC_H, GC_W);
    s.cx0 = bx * GC_B;
    s.cy0 = by * GC_B;
    s.cx1 = s.cx0 + GC_B;
    s.cy1 = s.cy0 + GC_B;
    for (r = 0; r < GC_B; r++)
        memset(gc_pix + (s.cy0 + r) * GC_W + s.cx0, 0, GC_B);
    /* the buffer's pixel (0, 0) is world (GC_X0, GC_Y0): a camera at GC_X0, GC_Y0 */
    draw_cells(&s, GC_X0, GC_Y0, (x >> 5) - 2, ((x + GC_B) >> 5) + 2,
               (y >> 5) - 2, ((y + GC_B) >> 5) + 2);
    gc_ok[by][bx] = 1;
}

/* one row of the view out of the cache. The libnix memcpy is exec's CopyMem, which goes
   byte by byte when the two addresses differ in being odd (the camera on an odd x); the
   68060 reads a long from any address, so the row goes as longs to the aligned screen. */
static void row_copy(uint8_t *d, const uint8_t *s, int n)
{
#if defined(__m68k__) || defined(__mc68000__)
    if (!((uintptr_t)d & 3) && n > 0 && !(n & 15)) {
        int k = n >> 4;
        __asm__ volatile(
            "1: move.l (%0)+,(%1)+\n\t"
            "   move.l (%0)+,(%1)+\n\t"
            "   move.l (%0)+,(%1)+\n\t"
            "   move.l (%0)+,(%1)+\n\t"
            "   subq.l #1,%2\n\t"
            "   bne.s 1b"
            : "+a"(s), "+a"(d), "+d"(k) : : "memory", "cc");
        return;
    }
#endif
    memcpy(d, s, (size_t)n);
}

void terrain_draw(Surface *s, int cam_x, int cam_y)
{
    int x = cam_x - GC_X0, y = cam_y - GC_Y0, bx, by, r;
    if (!gc_pix && !(gc_pix = (uint8_t *)malloc((size_t)GC_W * GC_H)))
        g_ground_check = -1;
    if (g_ground_check < 0 || x < 0 || y < 0 || x + s->w > GC_W || y + s->h > GC_H ||
        s->cx0 || s->cy0 || s->cx1 != s->w || s->cy1 != s->h) {
        for (r = s->cy0; r < s->cy1; r++)       /* the cache covers it all, this not */
            memset(s->pix + r * s->pitch + s->cx0, 0, (size_t)(s->cx1 - s->cx0));
        terrain_draw_direct(s, cam_x, cam_y);
        return;
    }
    gc_update();
    for (by = y / GC_B; by <= (y + s->h - 1) / GC_B; by++)
        for (bx = x / GC_B; bx <= (x + s->w - 1) / GC_B; bx++)
            if (!gc_ok[by][bx])
                gc_draw_block(bx, by);
    for (r = 0; r < s->h; r++)
        row_copy(s->pix + r * s->pitch, gc_pix + (y + r) * GC_W + x, s->w);
    if (g_ground_check > 0) {
        static uint8_t ref[320 * 200];
        Surface t;
        long n = 0, i;
        if (s->w * s->h > (int)sizeof ref)
            return;
        memset(ref, 0, sizeof ref);
        surf_init(&t, ref, s->w, s->h, s->w);
        terrain_draw_direct(&t, cam_x, cam_y);
        for (r = 0; r < s->h; r++)
            for (i = 0; i < s->w; i++)
                n += ref[r * s->w + i] != s->pix[r * s->pitch + i];
        g_ground_diff += n;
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
