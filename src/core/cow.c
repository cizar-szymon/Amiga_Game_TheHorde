/* Cows (kind 2): after 19 (0x1750C). */
#include "cow.h"
#include "rnd.h"
#include "game.h"
#include "object.h"
#include "anim.h"
#include "world.h"

void cow_after(Obj *o)
{
    unsigned n;
    int c, r;
    if (!o->part[1]) {
        /* still lying where it was put: part 3 holds the frame */
        n = PART_FRAME(o->part[3]);
        if ((o->flags & OF_PERIOD) || (g.flags & 0x40)) {
            int d = ((int)n - 2) / 8;           /* x86 idiv: towards zero */
            unsigned m = (unsigned)d & 0xFFFF, f = (m % 20 + m * 20) & 0xFFFF;
            o->flags &= (uint16_t)~0x1000;
            o->part[1] = part_with_frame(g_anim_cow + 3, f);
            o->part[2] = part_with_frame(g_anim_cow + 4, f);
            o->part[3] = part_with_frame(o->part[3], m);
            o->flags |= OF_FRAME;
            obj_calc_height(o);
            o->flags |= OF_MOVED;
            obj_set_period(o, 1);
        } else if (o->flags & OF_TIMER) {
            n = (n + 1) & 0xFFFF;
            if ((int)(n - 2) % 8 == 0)
                n -= 8;
            o->part[3] = part_with_frame(o->part[3], n & 0xFFFF);
            o->flags |= OF_FRAME;
        }
        return;
    }
    if (o->flags & OF_PERIOD) {
        world_to_cell(o->x, o->y >> 1, &c, &r);
        if (cell_kind(c, r) != 0 && !(g.land == 2 && cell_kind(c, r) == 6))
            o->after = 0;
        obj_set_period(o, 0);
    }
    if (!(o->flags & OF_TIMER))
        return;
    n = (PART_FRAME(o->part[1]) + 1) & 0xFFFF;
    if (g.flags & 0x80000u) {
        n++;
        if (o->rate == 20) {
            obj_set_timer(o, 10);
            n &= 0xFFFE;
        }
    } else if (o->rate == 10)
        obj_set_timer(o, 20);
    if (n % 20 == 0)
        n -= 20;
    o->part[0] = part_next(o->part[0]);
    o->part[1] = part_with_frame(o->part[1], n);
    o->part[2] = part_with_frame(o->part[2], n);
    o->flags |= OF_FRAME;
}

int cow_new(int lying)
{
    int k = obj_alloc();
    unsigned r, f;
    Obj *o;
    if (k < 0)
        return OBJ_NONE;
    o = &g_obj[k];
    o->nparts = 4;
    o->raw_len = 0x34;
    o->flags = 0x308;                   /* small object (0x10E50) */
    o->part[0] = part_with_frame(g_anim_cow + 2, 0);
    obj_set_timer(o, 0x14);
    r = rnd() & 1;
    o->shape = part_with_frame(g_anim_cow + 1, r + 0x28);
    if (lying) {
        o->part[3] = part_with_frame(g_anim_cow, r * 8 + 2);
        o->flags |= 0x1000;
    } else {
        o->part[3] = part_with_frame(g_anim_cow, r);
        f = (r % 20 + r * 20) & 0xFFFF;
        o->part[1] = part_with_frame(g_anim_cow + 3, f);
        o->part[2] = part_with_frame(g_anim_cow + 4, f);
        obj_set_period(o, 1);
    }
    o->after = 0x13;
    return k;
}
