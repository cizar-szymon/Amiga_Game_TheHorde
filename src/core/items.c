/* Objects left on the land by Chauncey's items and by hordlings: the dropped object
   (0x1E7B8), its after handler 0x0E (0x1EA7C) and the bomb's collide handler 11 (0x1E9A4).
   Kinds: 1 = item 3 (grows through 17 frames), 0x19 = bomb (item 7), 0x1C = coin. */
#include "sound.h"
#include "items.h"
#include "game.h"
#include "collide.h"
#include "object.h"
#include "anim.h"
#include "step.h"
#include "vel.h"
#include "rnd.h"
#include "hordling.h"
#include "world.h"
#include "chauncey.h"
#include "village.h"
#include "landgen.h"
#include "le.h"
#include <string.h>

#define SET_CHAUNCEY_BASE 1

static int depth(const Obj *o) { return (int16_t)(o->y - o->z); }

Obj *item_drop(const Obj *from, unsigned kind)
{
    int small = from->kind == 0x0F || from->kind == 1 || kind == 0x1C ||
                (from->kind == 0x19 && !(from->flags & 0x100));
    int k = obj_alloc();
    Obj *o;
    uint32_t p;
    unsigned r;
    if (k < 0)
        return 0;
    o = &g_obj[k];
    o->nparts = 2;
    o->raw_len = small ? 0x34 : 0x48;
    o->flags = (uint16_t)(small ? 0x308 : 0x008);       /* 0x10E50: small objects get 0x200 */
    o->x = from->x;
    o->y = from->y;
    o->life = 1;
    o->after = 0x0E;
    o->kind = (uint8_t)kind;
    obj_set_timer(o, 0x14);
    if (kind == 1) {
        o->coll = 3;
        if (from->kind == 1) {
            obj_set_timer(o, 0);
            o->after = 0;
            o->shape = from->shape;
            o->part[1] = from->part[1];
        } else {
            r = (rnd() & 1) * 0x11;
            p = part_with_frame(g_anim_items, 0);
            o->shape = part_with_frame(p, r + 0x10);
            o->part[1] = part_with_frame(p, r);
        }
    } else if (kind == 0x19) {
        const Obj *ch = &g_obj[g_chauncey];
        o->flags |= 0x1000;
        if (!(g.flags & 0x40)) {
            o->coll = 0x0B;
            o->shape = part_with_frame(ch->shape, (unsigned)(anim_count(PART_SET(ch->shape)) - 4));
        }
        p = part_with_frame(g_anim_items + 1, 0);
        o->part[1] = from->kind == 0x19 ? part_with_frame(p, 0x0B) : part_prev(p);
    } else if (kind == 0x1C) {
        o->flags |= 0x1000;
        p = part_prev(part_with_frame(g_anim_items + 2, 0));
        o->shape = p;
        o->part[1] = p;
    }
    if (!(g.flags & 0x40)) {
        if (from->kind == 0x0F) {
            obj_link(k, (int)(from - g_obj));
            obj_resort(k, 0);
        } else
            obj_link_after(k, g_obj_cur);
    }
    return o;
}

/* water under a dropped object: it sinks with a splash (not on land 4 out of season 1) */
static int sinks(Obj *o)
{
    int c, r;
    if (world_to_cell(o->x, o->y >> 1, &c, &r) < 0 || cell_kind(c, r) != 2 ||
        (g.land == 4 && (g.season & 3) != 1))
        return 0;
    splash(o, 0, 0, 0);
    o->flags |= 0xC0;
    o->life = 0;
    return 1;
}

/* a hordling (not hidden or dying) within 50 of the bomb, y halved */
static int hordling_near(const Obj *o)
{
    int k = (int)(o - g_obj), dy, dx;
    for (;;) {
        k = g_obj[k].up;
        if (k == OBJ_NONE) {
            k = g_obj_head;
            break;
        }
        if ((depth(&g_obj[k]) - o->y) >> 1 > 0x32)
            break;
    }
    while (k != OBJ_NONE) {
        const Obj *q = &g_obj[k];
        dy = (q->y - o->y) >> 1;
        if (q->kind >= 0x10 && q->kind < 0x18 && !(q->flags & 0x20C0) &&
            q->x >= g.area_x && q->y >= g.area_y && q->x < g.area_x + g.area_w &&
            q->y < g.area_y + g.area_h) {
            dx = (int16_t)(q->x - o->x);
            if ((int16_t)dy * (int16_t)dy + dx * dx <= 0x9C4)
                return 1;
        }
        dy = (int16_t)(dy - (q->z >> 1));
        k = q->down;
        if (dy < -0x32)
            break;
    }
    return 0;
}

static void bomb_fuse_lit(Obj *o)
{
    g.flags |= 0x80;
    o->flags |= 0xC0;
    o->life = (int16_t)(o->life + 2);
}

/* 0x1EA7C */
void item_after(Obj *o)
{
    unsigned fr;
    if (!(o->flags & OF_TIMER))
        return;
    fr = (PART_FRAME(o->part[1]) + 1) & 0xFFFF;
    if (o->kind == 1) {
        if (!(o->flags & 0x100) && sinks(o))
            return;
        if (fr % 0x11 == 0x10) {
            obj_set_timer(o, 0);
            o->after = 0;
            if (!(o->flags & 0x100)) {
                if (item_drop(o, 1))
                    o->life = 0;
                else {
                    vel_clear(o->vel);
                    o->flags |= 0x200;
                }
            }
        }
    } else if (o->kind == 0x19) {
        if (fr == 0x17)
            o->life = 0;
        else if (fr == 0x0F)
            fr -= 4;
        if (g.flags & 0x40) {
            if (fr == 0x0B) {
                snd_queue(snd(SND_UI, 4), 0, 0, 3);     /* 0x1EBE5 */
                fr = 0x0F;
            }
            else if (fr == 0x10) {
                int c, r;
                world_to_cell(o->x, o->y >> 1, &c, &r);
                snow_melt(c, r);
            }
        } else if (fr >= 0x0F)
            o->flags |= OF_MOVED;
        else if (o->flags & OF_LIFEDOWN) {
            g.flags |= 0x80;
            if (o->life == 1) {
                int k;
                o->flags &= (uint16_t)~OF_LIFEDOWN;
                o->flags |= OF_MOVED;
                k = obj_alloc();
                if (k >= 0) {
                    const Obj *ch = &g_obj[g_chauncey];
                    Obj *e = &g_obj[k];
                    e->raw_len = 0x48;
                    e->nparts = 0;
                    e->flags = 0x3198;
                    e->life = 1;
                    e->x = o->x;
                    e->y = o->y;
                    e->shape = part_with_frame(ch->shape,
                                               (unsigned)(anim_count(PART_SET(ch->shape)) - 3));
                    e->height = (uint8_t)(ch->height >> 1);
                    e->coll = 6;
                    e->kind = 0x19;
                    obj_link(k, OBJ_NONE);
                    snd_queue(snd(SND_UI, 4), 0, 0, 3);
                    /* 0x1ECD0 */
                }
                fr = 0x0F;
            }
        } else {
            if (!(o->flags & 0x100) && !sinks(o)) {
                if (!(o->flags & OF_PERIOD))
                    return;
                {
                    int dx, dy, dz;
                    vel_get(o->vel, &dx, &dy, &dz);
                    dx = (int16_t)dx >> 2;
                    dy = (int16_t)dy >> 2;
                    if (dx <= 0x80 && dx >= -0x80)
                        dx = 0;
                    if (dy <= 0x80 && dy >= -0x80)
                        dy = 0;
                    if (dx || dy) {
                        vel_set(o->vel, dx, dy, dz);
                        return;
                    }
                }
            }
            if (hordling_near(o)) {
                bomb_fuse_lit(o);
                if (!(o->flags & 0x100))
                    vel_clear(o->vel);
            }
            if (!(o->flags & 0x180)) {
                vel_clear(o->vel);
                obj_set_period(o, 0);
                if (item_drop(o, 0x19)) {
                    o->flags |= 0x20C0;
                    o->life = 0;
                }
            }
        }
    } else if (o->kind == 0x1C) {
        if (fr % 10 == 9) {
            obj_set_timer(o, 0);
            o->after = 0;
        }
    } else
        return;
    obj_set_parts(o, 2, part_with_frame(o->part[1], fr), 0);
}

/* collide 11 (0x1E9A4): Chauncey kicks the bomb (a moving copy, speed 0x500 his way);
   anything else that hits it lights the fuse */
void bomb_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob)
{
    Obj *b;
    (void)sb; (void)ob;
    if (t <= 1 && other->coll != 6)
        return;
    self->flags |= OF_ACCEPT;
    if (other->kind != 0x0F) {
        bomb_fuse_lit(self);
        if (!(self->flags & 0x100))
            vel_clear(self->vel);
        return;
    }
    if (!(self->flags & 0x100)) {
        self->flags &= (uint16_t)~OF_ACCEPT;
        b = self;
    } else {
        b = item_drop(self, 0x19);
        if (b) {
            self->life = 0;
            self->flags |= 0x20C0;
        }
    }
    if (b) {
        vel_dir(b->vel, 0x500, chauncey_facing());
        obj_set_period(b, 10);
        /* 0x1EA6F: the original passes 0xFA0 as the sound to replace (matches none) */
        snd_queue(snd(g_snd_game, 0x11), 0, 0, 2);
    }
}

/* ---- the meteor (item 14 and event 13: 0x23B98, after 0x18 0x24088) ---- */

#define MET_BUSY 0x00           /* 0x6BABC: steps the meteor still holds the game */

static void met_busy_dec(const Obj *o)
{
    if (!(g.flags & 0x40) && o->raw[0x17] == g.raw_extra[MET_BUSY])
        wr_le32(g.raw_extra + MET_BUSY, rd_le32(g.raw_extra + MET_BUSY) - 1);
}

/* the impact: a crater (terrain 4, radius 2, in the placement view 3) and everything
   within 0x80 (0xC0) of it gone: hordlings counted off, houses count as lost, objects of
   map cells taken off their cell */
static void meteor_impact(Obj *m)
{
    int c, r, k, s;
    uint32_t keep, rr;
    int16_t dy = 0;
    vel_clear(m->vel);
    m->z = 0;
    world_to_cell(m->x, m->y >> 1, &c, &r);
    g.flags |= 0x80000000u;
    round_area_kind(c, r, (g.flags & 0x40) ? 3 : 2, 4);
    rr = (g.flags & 0x40) ? 0xC0 * 0xC0 : 0x80 * 0x80;
    s = (int)(m - g_obj);
    for (;;) {
        k = g_obj[s].up;
        if (k == OBJ_NONE) {
            k = g_obj_head;
            break;
        }
        s = k;
        if ((int)g_obj[k].y - g_obj[k].z - m->y > 0xC0)
            break;
    }
    while (k != OBJ_NONE) {
        Obj *p = &g_obj[k];
        int16_t dx = (int16_t)(p->x - m->x);
        dy = (int16_t)(p->y - m->y);
        if (p != m && k != g_chauncey && p->kind != 0x1D && p->life != -1 &&
            (uint32_t)(dx * dx + dy * dy) <= rr) {
            if (p->death == 1 && p->coll != 0)
                g.raw_extra[0x5C]--;
            else {
                int pc, pr;
                if (p->kind >= 0x0C && p->kind < 0x0F && !(p->flags & 0x40) && !(g.flags & 0x40))
                    village_loss();     /* + music flag when that was the last one */
                if (world_to_cell(p->x, p->y >> 1, &pc, &pr) >= 0 && pc >= -2 && pr >= -2 &&
                    pc < MAPA_W - 2 && pr < MAPA_H - 2) {
                    unsigned occ = g.occ[pr + 2][pc + 2] & 0x3F;
                    if (occ && object_at_cell(pc, pr, p->up, occ) == k)
                        cell_put(pc, pr, 0);
                }
            }
            if (p->flags & 4)
                p->flags &= (uint16_t)~1u;
            p->life = 0;
            p->think = p->after = p->death = p->coll = 0;
        }
        dy = (int16_t)(dy - p->z);
        k = p->down;
        if (k == OBJ_NONE || -(int)dy > 0xC0)
            break;
    }
    keep = g.flags;
    g.flags = keep & ~0x80000000u;
    /* 0x23DA6: the impact in place of the falling sound */
    snd_queue(snd(SND_UI, 4), snd(SND_UI, 3), 5000, 3);
}

/* 0x23B98. `src` NULL (event 13: a random cell of the play area), Chauncey (item 14: the
   clicked place, put in his x / y for the call) or a falling meteor that is not yet down
   (raw 0x17 != 0x1E): a new meteor object (kind 0x1D, projectile set +4, after 0x18).
   A new meteor starts 0xA00 from the land's middle (0x500, 0x500) on the target's side,
   1000 high, and comes down on the target in 30 steps; the game waits 60 steps (90 in
   the placement view) for it. From a falling meteor a copy is left behind with its speed
   while the meteor itself goes on at half speed (the trail). A meteor at 0x1E hits. */
int meteor_fall(Obj *src)
{
    int k, tx = 0, ty = 0;
    Obj *o;
    int vx, vy, vz;
    if (src && src != &g_obj[g_chauncey] && src->raw[0x17] == 0x1E) {
        meteor_impact(src);
        return 0;
    }
    k = obj_alloc();
    if (k < 0)
        return 0;
    o = &g_obj[k];
    o->nparts = 2;
    o->flags = 0x18C0 | 8;
    obj_link(k, OBJ_NONE);
    o->kind = 0x1D;
    o->life = 1;
    o->part[0] = part_with_frame(g_anim_proj + 4, 0);
    o->after = 0x18;
    if (!src || src == &g_obj[g_chauncey]) {
        unsigned a;
        wr_le32(g.raw_extra + MET_BUSY, (g.flags & 0x40) ? 0x5A : 0x3C);
        o->raw[0x17] = 0x3C;
        if (!src) {
            int c, r;
            int16_t x, y;
            do {
                do {
                    do {
                        x = (int16_t)(g.area_x + (int16_t)(rnd() % (uint16_t)g.area_w));
                        y = (int16_t)((int16_t)(rnd() % (uint16_t)g.area_h) + g.area_y);
                    } while (world_to_cell(x, y >> 1, &c, &r) < 0);
                    y = (int16_t)((r * 2 + (c & 1)) * 0x20);
                } while (y < g.area_y);
                x = (int16_t)(c * 0x20);
            } while (x < g.area_x || y >= g.area_y + g.area_h || x >= g.area_w + g.area_x);
            tx = x;
            ty = y;
        } else {
            tx = src->x;
            ty = src->y;
            g.flags |= 0x80;
        }
        a = vel_angle((int16_t)(0x500 - tx), (int16_t)(0x500 - ty));
        o->x = (int16_t)((vel_cos((a + 0x10) & 0x3F) * 0xA00 >> 14) + 0x500);
        o->y = (int16_t)((vel_cos(a & 0x3F) * 0xA00 >> 14) + 0x500);
        o->z = 1000;
        vx = (int16_t)((((tx - o->x) * 0x80) >> 1) / 0x1E);
        vy = (int16_t)((((ty - o->y) * 0x80) >> 1) / 0x1E);
        vz = (int16_t)(-((o->z << 7) >> 1) / 0x1E);
        obj_resort(k, 0);
        snd_queue(snd(SND_UI, 3), 0, 0, 3);             /* 0x24065 */
    } else {
        o->raw[0x17] = src->raw[0x17];
        o->x = src->x;
        o->y = src->y;
        o->z = src->z;
        memcpy(o->vel, src->vel, 20);
        vel_get(src->vel, &vx, &vy, &vz);
        vx = (int16_t)vx / 2;
        vy = (int16_t)vy / 2;
        vz = (int16_t)vz / 2;
        o = src;
    }
    vel_set(o->vel, vx, vy, vz);
    return 1;
}

/* after 0x18 (0x24088): the meteor's frames on part 0. Frames 0..4 (falling, life kept
   up): at frame 1 the trail / impact (none left: frame 6, timer 10); 7..13 and the last
   ones without the timer: the burst, counting raw 0x17 and the busy steps down; frame 14
   on the timer ends the wait. The hordlings stay active while it is up (g_state 0x80). */
void meteor_after(Obj *o)
{
    uint32_t p;
    unsigned f;
    if (!(g.flags & 0x40))
        g.flags |= 0x80;
    if (o->flags & 8) {
        met_busy_dec(o);
        o->raw[0x17]--;
        o->life++;
        return;
    }
    p = part_next(o->part[0]);
    f = PART_FRAME(p);
    if (f < 5) {
        if (f == 1 && !meteor_fall(o)) {
            p = part_with_frame(p, 6);
            obj_set_timer(o, 10);
        }
        o->life++;
    } else if (f == 0x0E && (o->flags & OF_TIMER)) {
        if (!(g.flags & 0x40) && o->raw[0x17] == g.raw_extra[MET_BUSY])
            wr_le32(g.raw_extra + MET_BUSY, 0);
    } else if (f > 6 && (f < 0x0E || !(o->flags & OF_TIMER))) {
        met_busy_dec(o);
        o->raw[0x17]--;
        o->life++;
        if (!(o->flags & OF_TIMER))
            return;
    }
    obj_set_parts(o, 1, p, 0);
}
