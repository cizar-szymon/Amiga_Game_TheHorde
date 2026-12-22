/* Walls (kinds 5 and 6). docs/ENGINE.md, "Walls". */
#include "wall.h"
#include "game.h"
#include "anim.h"
#include "world.h"
#include "hordling.h"

static unsigned occ_raw(int c, int r)
{
    if (c < -2 || c >= MAPA_W - 2 || r < -2 || r >= MAPA_H - 2)
        return 0;
    return cell_occ(c, r);
}

/* first of the three sets of a wall kind */
static unsigned wall_base(unsigned kind)
{
    return kind == 6 ? g_anim_wall : g_anim_wall + 3;
}

unsigned wall_neighbours(unsigned kind, int c, int r, int recurse)
{
    int nc[8], nr[8], i, k;
    unsigned mask = 0, occ = 0;
    map_neighbours(c, r, nc, nr);
    for (i = 7; i >= 0; i -= 2) {
        occ = occ_raw(nc[i], nr[i]);
        mask = (mask << 1) & 0xFF;
        if (occ != kind)
            mask |= 1;
        else if (recurse)
            wall_neighbours(kind, nc[i], nr[i], 0);
    }
    if (recurse)
        return mask;
    /* The original looks the object up with the kind left in a register by the last
       neighbour test: the occupancy of the up-right neighbour. */
    k = occ_raw(c, r) ? object_at_cell(c, r, OBJ_NONE, occ) : OBJ_NONE;
    if (k != OBJ_NONE && g_obj[k].kind == kind) {
        Obj *o = &g_obj[k];
        o->shape = part_with_frame(wall_base(kind) + 1, mask);
        o->flags = (uint16_t)((o->flags & ~0x0002u) | OF_MOVED);
        o->after = 6;
    }
    return mask;
}

void wall_after(Obj *o)
{
    unsigned n = PART_FRAME(o->shape), base = wall_base(o->kind);
    obj_set_parts(o, 3, part_with_frame(base + 2, n), part_with_frame(base, n));
    o->after = 0;
}
