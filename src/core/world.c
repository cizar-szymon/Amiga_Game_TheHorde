#include "world.h"
#include "le.h"
#include "../data/exe.h"

static const uint8_t *cell_edges;   /* 0x60B90: 4 edges (x0, y0, x1, y1) of a cell */

int world_tables_load(void)
{
    cell_edges = exe_data(0x60B90, 4 * 8);
    return cell_edges ? 0 : -1;
}

/* 0x1B2B4: nonzero (2) when the point lies beyond edge 2 or 3 of cell (c, r); 0 when it
   lies beyond edge 0 or 1 or inside. grow moves the edges outwards. */
static int cell_hit(int x, int y, int c, int r, int grow)
{
    int k;
    int16_t px = (int16_t)(x - (int16_t)(c << 5));
    int16_t py = (int16_t)(y - (int16_t)((((c & 1) + 2 * r)) << 4));
    for (k = 0; k < 4; k++) {
        const uint8_t *e = cell_edges + 8 * k;
        int16_t x0 = rd_les16(e), y0 = rd_les16(e + 2), x1 = rd_les16(e + 4), y1 = rd_les16(e + 6);
        int dy, v;
        if (grow) {
            int16_t gy0 = (int16_t)(y0 + grow), gy1 = (int16_t)(y1 - grow);
            switch (k) {
            case 0: y0 = gy0; x1 = (int16_t)(x1 - grow); break;
            case 1: x0 = (int16_t)(x0 - grow); y1 = gy1; break;
            case 2: x0 = (int16_t)(x0 + grow); y1 = gy1; break;
            case 3: y0 = gy0; x1 = (int16_t)(x1 + grow); break;
            }
        }
        if (y0 > py || y1 < py)
            continue;
        dy = y1 - y0;
        v = x1 * dy - (y1 - py) * (x1 - x0);
        if (dy < 0 ? v >= dy * px : v <= dy * px)
            return k & 2;
    }
    return 0;
}

int world_to_cell(int x, int y2, int *pc, int *pr)
{
    int c = (int16_t)x / 32, r = (int16_t)y2 / 32;
    int cc = c, rr = r;
    unsigned kind, edges, side;
    int16_t dx, dy;
    if (!cell_hit(x, y2, c, r, 0)) {
        cc = c + 1;
        if (!cell_hit(x, y2, cc, r, 0)) {
            cc = c; rr = r + 1;
            if (!cell_hit(x, y2, cc, rr, 0)) {
                cc = c + 1;
                if (!cell_hit(x, y2, cc, rr, 0)) {
                    *pc = c; *pr = r;
                    return -1;
                }
            }
        }
    }
    *pc = cc; *pr = rr;
    if (cc < 0 || cc > 79 || rr < 0 || rr > 39)
        return -1;
    kind = cell_kind(cc, rr);
    if (kind != 2 && kind != 6)
        return 0;
    edges = g.map[rr + 2][cc + 2] >> 8;
    if (!(edges & 0xAA) || cell_hit(x, y2, cc, rr, 8))
        return 0;
    dx = (int16_t)(x - cc * 32);
    dy = (int16_t)(y2 - ((cc & 1) + rr * 2) * 16);
    if (dx == 0) {
        if (dy < 1) { side = 0x01; dy = (int16_t)-dy; } else side = 0x10;
    } else if (dx < 1) {
        if (dy == 0) side = 0x40;
        else if (dy < 1) { side = 0x80; dy = (int16_t)-dy; }
        else side = 0x20;
        dx = (int16_t)-dx;
    } else if (dy == 0) side = 0x04;
    else if (dy < 1) { side = 0x02; dy = (int16_t)-dy; }
    else side = 0x08;
    if (dx < 9 && 16 - dy <= 8 - dx) {
        if (side & 0x82) side |= 0x01;
        else if (side & 0x28) side |= 0x10;
    } else if (dy < 9 && 32 - dx <= 8 - dy) {
        if (side & 0x0A) side |= 0x04;
        else if (side & 0xA0) side |= 0x40;
    }
    return (edges & side) ? (int)kind : 0;
}
