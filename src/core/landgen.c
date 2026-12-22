#include "landgen.h"
#include "game.h"
#include "rnd.h"
#include "step.h"
#include "village.h"
#include "le.h"

#include <string.h>

/* terrain kinds: 0 grass, 2 water, 4 rock, 6 the base ground of lands 2-4 */
static unsigned terrain(int c, int r) { return g.map[r + 2][c + 2] & 0x0F; }
static void set_terrain(int c, int r, unsigned k) { g.map[r + 2][c + 2] = (uint16_t)((g.map[r + 2][c + 2] & 0xFF00) | (k & 0xFF)); }
static unsigned occ(int c, int r) { return g.occ[r + 2][c + 2] & 0x3F; }
static int in_array(int c, int r) { return c + 2 >= 0 && r + 2 >= 0 && c + 2 < MAPA_W && r + 2 < MAPA_H; }
static int open_ground(unsigned t) { return t == 0 || t == 6; }

/* 0x27B50: `count` patches of terrain `kind`, each of rnd(min..max) cells: a random cell
   of open ground (up to 100 tries), then each next cell a neighbour of the last one, found
   by turning round the 8 neighbours rnd() & 7 + 1 times (odd steps may drop one turn) */
static void terrain_patches(unsigned kind, int count, unsigned min, unsigned max)
{
    while (count-- > 0) {
        int size = (int)(rnd() % (max - min + 1) + min), tries, c = 0, r = 0;
        if ((size & 0xFFFF) == 0)
            continue;
        for (tries = 100; tries > 0; tries--) {
            c = (int)(rnd() % 80);
            r = (int)(rnd() % 40);
            if (open_ground(terrain(c, r))) {
                set_terrain(c, r, kind);
                break;
            }
        }
        if (tries == 0 || --size == 0)
            continue;
        for (;;) {
            int nc[8], nr[8], i = 0, n, left;
            map_neighbours(c, r, nc, nr);
            n = rnd() & 7;
            do {
                for (left = 8; left > 0; left--) {
                    i = (i + 1) % 8;
                    c = nc[i];
                    r = nr[i];
                    if (in_array(c, r) && open_ground(terrain(c, r)))
                        break;
                }
                if ((i & 1) && left != 0 && (rnd() & 0x7F) <= 0x54)
                    n &= ~1;
            } while (n-- != 0);
            if (left == 0)
                break;
            set_terrain(c, r, kind);
            if (--size == 0)
                break;
        }
    }
}

/* 0x2795C: the same for things standing on open ground (occupancy `kind`, e.g. trees).
   Quirk kept: the first cell is drawn once and then tested 100 times. */
static void occ_patches(unsigned kind, int count, unsigned min, unsigned max)
{
    while (count-- > 0) {
        int size = (int)(rnd() % (max - min + 1) + min), c, r;
        if ((size & 0xFFFF) == 0)
            continue;
        c = (int)(rnd() % 80);
        r = (int)(rnd() % 40);
        if (!open_ground(terrain(c, r)) || occ(c, r) != 0)
            continue;
        g.occ[r + 2][c + 2] = (uint8_t)kind;
        if (--size == 0)
            continue;
        for (;;) {
            int nc[8], nr[8], i = 0, n, left;
            map_neighbours(c, r, nc, nr);
            n = rnd() & 7;
            do {
                for (left = 8; left > 0; left--) {
                    i = (i + 1) % 8;
                    c = nc[i];
                    r = nr[i];
                    if (in_array(c, r) && occ(c, r) == 0 && open_ground(terrain(c, r)))
                        break;
                }
                if ((i & 1) && left != 0 && (rnd() & 0x7F) <= 0x54)
                    n &= ~1;
            } while (n-- != 0);
            if (left == 0)
                break;
            g.occ[r + 2][c + 2] = (uint8_t)kind;
            if (--size == 0)
                break;
        }
    }
}

/* 0x2804C (land 1, Tree Realms): 350 times a grass cell without a tree, chosen among 100
   random cells as the one with the fewest trees around (counting the trees around each
   neighbour, stopping at 9; a neighbour that is a tree itself gives 8), gets a tree and a
   random half of its free grass neighbours too */
static void forest(void)
{
    int left = 0x15E;
    do {
        int tries = 100, best = 9, bc = 0, br = 0;
        do {
            int c = (int)(rnd() % 80), r = (int)(rnd() % 40);
            if (occ(c, r) != 8 && terrain(c, r) == 0) {
                int nc[8], nr[8], i, n = 0;
                map_neighbours(c, r, nc, nr);
                for (i = 0; i < 8 && n < best; i++) {
                    int mc[8], mr[8], j;
                    if (occ(nc[i], nr[i]) == 8) {
                        n = 8;
                        break;
                    }
                    map_neighbours(nc[i], nr[i], mc, mr);
                    for (j = 0; j < 8; j++)
                        if (in_array(mc[j], mr[j]) && occ(mc[j], mr[j]) == 8 && ++n >= best)
                            break;
                }
                if (n < best) {
                    bc = c;
                    br = r;
                    best = n;
                    if (n == 0)
                        break;
                }
            }
        } while (--tries != 0);
        if (bc != 0 || br != 0) {
            int nc[8], nr[8], i;
            unsigned bits;
            map_neighbours(bc, br, nc, nr);
            bits = rnd() & 0xFF;
            for (i = 0; i < 8; i++, bits >>= 1)
                if ((bits & 1) && occ(nc[i], nr[i]) == 0 && terrain(nc[i], nr[i]) == 0) {
                    left--;
                    g.occ[nr[i] + 2][nc[i] + 2] = 8;
                }
            g.occ[br + 2][bc + 2] = 8;
        }
    } while (--left > 0);
}

static unsigned isqrt16(unsigned n)
{
    unsigned r = 0;
    while ((r + 1) * (r + 1) <= n)
        r++;
    return r;
}

/* 0x27E90 with kind 10: is cell (c, r) within 4 of the middle (40, 20), columns
   counting half? */
int land_middle(int c, int r)
{
    int dx, dy;
    if (c < 0 || r < 0 || c >= 80 || r >= 40 || r < 0x10 || r > 0x18 || c < 0x20 || c > 0x30)
        return 0;
    dy = r - 0x14;
    dx = (c - 0x28) >> 1;
    return 4 - (int)isqrt16((unsigned)(dy * dy + dx * dx)) >= 0;
}

/* 0x27E90 with a kind other than 10: cells within `rad` of (c0, r0) (columns count half)
   that are not grass (land 3: nor water) become `kind` with the chance 10, 50, 75, 100,
   100 % for rad - distance = 0..4; for kind 0 on lands 2-4 the others become ground 6 */
static void round_area(int c0, int r0, int rad, unsigned kind);
void round_area_kind(int c0, int r0, int rad, unsigned kind) { round_area(c0, r0, rad, kind); }

static void round_area(int c0, int r0, int rad, unsigned kind)
{
    static const unsigned chance[5] = { 10, 50, 75, 100, 100 };   /* 0x27950 */
    int r, c;
    for (r = r0 - rad; r <= r0 + rad; r++) {
        int dy = r - r0;
        for (c = c0 - 2 * rad; c <= c0 + 2 * rad; c++) {
            int dx, k;
            unsigned t;
            if (c < 0 || r < 0 || c >= 80 || r >= 40)
                continue;
            if (kind != 4 && (terrain(c, r) == 0 || (g.land == 3 && terrain(c, r) == 2)))
                continue;
            dx = (c - c0) >> 1;
            k = rad - (int)isqrt16((unsigned)(dy * dy + dx * dx));
            if (k < 0)
                continue;
            if (rnd() % 100 < chance[k])
                t = kind;
            else if (kind != 0 || g.land < 2)
                continue;
            else
                t = 6;
            set_terrain(c, r, t);
        }
    }
}

/* the map part of 0x28900(1): variants from the map seed (0x27D04, which also seeds the
   random numbers), then the land's features and the clearing for the village */
/* Byte of the original's data segment from 0x68F38 on: the game state (g.raw), the map
   (0x68F4E, little-endian words), the occupancy (0x6AC2E), raw_extra (0x6BABC).
   0x28288 reads and writes rows past the map's end; this keeps that. */
static unsigned mem_rd(uint32_t a)
{
    if (a >= 0x68F4E && a < 0x6AC2E) {
        uint32_t i = (a - 0x68F4E) >> 1;
        uint16_t w = g.map[i / MAPA_W][i % MAPA_W];
        return (a & 1) ? w >> 8 : w & 0xFF;
    }
    if (a >= 0x6AC2E && a < 0x6AC2E + MAPA_W * MAPA_H)
        return (&g.occ[0][0])[a - 0x6AC2E];
    if (a >= 0x6BABC && a < 0x6BABC + EXTRA_SIZE)
        return g.raw_extra[a - 0x6BABC];
    if (a >= 0x68F38 && a < 0x68F38 + STATE_SIZE)
        return g.raw[a - 0x68F38];
    return 0;
}

static void mem_wr(uint32_t a, unsigned v)
{
    if (a >= 0x68F4E && a < 0x6AC2E) {
        uint32_t i = (a - 0x68F4E) >> 1;
        uint16_t *w = &g.map[i / MAPA_W][i % MAPA_W];
        *w = (uint16_t)((a & 1) ? (*w & 0x00FF) | (v & 0xFF) << 8 : (*w & 0xFF00) | (v & 0xFF));
    } else if (a >= 0x6AC2E && a < 0x6AC2E + MAPA_W * MAPA_H)
        (&g.occ[0][0])[a - 0x6AC2E] = (uint8_t)v;
    else if (a >= 0x6BABC && a < 0x6BABC + EXTRA_SIZE)
        g.raw_extra[a - 0x6BABC] = (uint8_t)v;
    else if (a >= 0x68F38 && a < 0x68F38 + STATE_SIZE)
        g.raw[a - 0x68F38] = (uint8_t)v;
}

/* 0x28398, land 2: two short stretches of rock (terrain 4) made with the paying
   terrain setter: one near column 60 or 20 (by the column drawn), one at row 30 or 10
   (by the row drawn) */
static void land2_rocks(void)
{
    int nc[8], nr[8], c, r, x, y, b;
    uint32_t v;
    do {
        v = rnd();
        x = (int)((v & 0xFFFF) % 0x40 + 8);
        y = (int)((v >> 16) % 0x20 + 4);
        wr_le16(g.raw + 0x2B7E, (uint16_t)x);         /* 0x6BAB6 */
        wr_le16(g.raw + 0x2B80, (uint16_t)y);         /* 0x6BAB8 */
    } while (terrain(x, y) != 6);
    b = x & 1;
    if (x < 0x29) {
        c = b + 0x3C;
        terrain_set(c, y, 4);
        map_neighbours(c, y, nc, nr);
        terrain_set(nc[1], nr[1], 4);
        terrain_set(nc[2], nr[2], 4);
        terrain_set(nc[3], nr[3], 4);
        c = nc[2]; r = nr[2];
        map_neighbours(c, r, nc, nr);
        terrain_set(nc[0], nr[0], 4);
        terrain_set(nc[2], nr[2], 4);
        terrain_set(nc[4], nr[4], 4);
        c = nc[2]; r = nr[2];
        map_neighbours(c, r, nc, nr);
        c = nc[2]; r = nr[2];
    } else {
        c = 0x14 - b;
        terrain_set(c, y, 4);
        map_neighbours(c, y, nc, nr);
        terrain_set(nc[5], nr[5], 4);
        terrain_set(nc[6], nr[6], 4);
        terrain_set(nc[7], nr[7], 4);
        c = nc[6]; r = nr[6];
        map_neighbours(c, r, nc, nr);
        terrain_set(nc[0], nr[0], 4);
        terrain_set(nc[4], nr[4], 4);
        terrain_set(nc[6], nr[6], 4);
        c = nc[6]; r = nr[6];
        map_neighbours(c, r, nc, nr);
        c = nc[6]; r = nr[6];
    }
    terrain_set(c, r, 4);
    if (y < 0x15) {
        terrain_set(x, 0x1E, 4);
        map_neighbours(x, 0x1E, nc, nr);
        terrain_set(nc[3], nr[3], 4);
        terrain_set(nc[4], nr[4], 4);
        terrain_set(nc[5], nr[5], 4);
        c = nc[4]; r = nr[4];
        map_neighbours(c, r, nc, nr);
        terrain_set(nc[2], nr[2], 4);
        terrain_set(nc[4], nr[4], 4);
        terrain_set(nc[6], nr[6], 4);
        c = nc[4]; r = nr[4];
        map_neighbours(c, r, nc, nr);
        c = nc[4]; r = nr[4];
    } else {
        terrain_set(x, 10, 4);
        map_neighbours(x, 10, nc, nr);
        terrain_set(nc[0], nr[0], 4);
        terrain_set(nc[1], nr[1], 4);
        terrain_set(nc[7], nr[7], 4);
        c = nc[0]; r = nr[0];
        map_neighbours(c, r, nc, nr);
        terrain_set(nc[0], nr[0], 4);
        terrain_set(nc[2], nr[2], 4);
        terrain_set(nc[6], nr[6], 4);
        c = nc[0]; r = nr[0];
        map_neighbours(c, r, nc, nr);
        c = nc[0]; r = nr[0];
    }
    terrain_set(c, r, 4);
}

/* 0x28288, land 3: water (2) on one or two of the four cells round (40..44, 20..24), then
   five water cells anywhere on base ground with nothing on it (100 tries each). The
   rows drawn go past the map; see mem_rd. */
static void land3_water(void)
{
    int c0, r0, c1, r1, n, i, t;
    c0 = (int)(rnd() & 1) * 4 + 0x28;
    r0 = (int)(rnd() & 1) * 4 + 0x14;
    mem_wr(0x68F4E + (uint32_t)c0 * 2 + (uint32_t)r0 * 0xA8, 2);
    for (n = 100; n; n--) {
        c1 = (int)(rnd() & 1) * 4 + 0x28;
        r1 = (int)(rnd() & 1) * 4 + 0x14;
        if (c1 != c0 || r1 != r0) {
            mem_wr(0x68F4E + (uint32_t)c1 * 2 + (uint32_t)r1 * 0xA8, 2);
            break;
        }
    }
    for (i = 5; i; i--)
        for (t = 100; t; t--) {
            uint32_t c = rnd() % 0x46 + 5, r = rnd() % 0x46 + 2;
            uint32_t m = 0x68F52 + (r + 2) * 0xA8 + c * 2;
            if ((mem_rd(m) & 0x0F) == 6 && (mem_rd(0x6AC30 + (r + 2) * 0x54 + c) & 0x3F) == 0) {
                mem_wr(m, 2);
                break;
            }
        }
}

/* 0x28734, land 3: the four pieces 0x1E..0x21 on base ground near the four edges, each
   on another edge (left, top, right, bottom), 100 tries each */
static void land3_pieces(void)
{
    unsigned used = 0, i, s = 0, kind = 0x1E;
    int c = 0, r = 0, t;
    for (i = 0; i < 4; i++, kind++) {
        int n = 100;
        do {
            s = rnd() & 3;
            if (!(used & (1u << s)))
                break;
        } while (--n);
        if (n == 0)
            for (s = 0; s < 4 && (used & (1u << s)); s++)
                ;
        used |= 1u << s;
        for (t = 100; t; t--) {
            switch (s) {
            case 0: c = (int)(rnd() % 10 + 10); r = (int)(rnd() % 0x1E + 5); break;
            case 1: c = (int)(rnd() % 0x3C + 10); r = (int)(rnd() % 5 + 5); break;
            case 2: c = (int)(0x46 - rnd() % 10); r = (int)(rnd() % 0x1E + 5); break;
            case 3: c = (int)(rnd() % 0x3C + 10); r = (int)(0x23 - rnd() % 5); break;
            default: break;
            }
            if (terrain(c, r) == 6 && occ(c, r) == 0) {
                g.occ[r + 2][c + 2] = (uint8_t)kind;
                break;
            }
        }
        if (t == 0)
            return;
    }
}

int land_generate(void)
{
    game_make_variants();
    memset(g.map, 0, sizeof g.map);
    memset(g.occ, 0, sizeof g.occ);
    switch (g.land) {
    case 0:
        terrain_patches(4, 8, 10, 0x1E);
        terrain_patches(2, 8, 0x14, 0x3C);
        occ_patches(8, 0x32, 1, 1);
        break;
    case 1:
        terrain_patches(4, 8, 10, 0x1E);
        terrain_patches(2, 8, 0x14, 0x3C);
        forest();
        break;
    case 2:
        memset(g.map, 6, sizeof g.map);
        land2_rocks();
        terrain_patches(2, 8, 10, 0x1E);
        break;
    case 3:
        memset(g.map, 6, sizeof g.map);
        terrain_patches(4, 8, 5, 0x0F);
        land3_water();
        occ_patches(8, 0x19, 1, 1);
        land3_pieces();
        break;
    case 4:
        memset(g.map, 6, sizeof g.map);
        terrain_patches(4, 8, 5, 0x0F);
        terrain_patches(2, 0x10, 0x1E, 0x32);
        occ_patches(8, 0x32, 1, 1);
        break;
    default:
        return -1;
    }
    round_area(0x28, 0x14, 4, 0);
    game_compute_edges();
    return 0;
}
