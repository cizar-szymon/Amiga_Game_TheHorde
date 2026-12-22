/* Guards (kind 3, sets 0x824A4): after 5 (0x25A30), collide 4 (0x25984). Archers (kind 4,
   sets 0x824A8): after 4 (0x260FC), their shots collide 7 (0x25FC0, in collide.c). */
#include "sound.h"
#include "guard.h"
#include "game.h"
#include "object.h"
#include "anim.h"
#include "step.h"
#include "vel.h"
#include "rnd.h"
#include "collide.h"
#include <string.h>

static int depth(const Obj *o) { return (int16_t)(o->y - o->z); }

/* 0x2577C: direction (0..15) to the nearest hordling within 500 (y doubled), 0x10 when
   there is none; *close = 1 when it is nearer than 50. A possessed guard (+0x17 bit 7)
   goes for Chauncey unless he is hurt or dizzy. */
static unsigned find_target(const Obj *o, int *close)
{
    const Obj *ch = &g_obj[g_chauncey];
    uint32_t best = 0xFFFFFFFFu, d;
    int k, t = OBJ_NONE;
    *close = 0;
    if (!(o->raw[0x17] & 0x80) || ch->think == 0x10 || ch->think == 0x11) {
        int dy = 0;
        k = (int)(o - g_obj);
        for (;;) {
            k = g_obj[k].up;
            if (k == OBJ_NONE) {
                k = g_obj_head;
                break;
            }
            if (depth(&g_obj[k]) - o->y >= 0x1F5)
                break;
        }
        while (k != OBJ_NONE) {
            const Obj *q = &g_obj[k];
            dy = (int16_t)(q->y - o->y);
            if (q->kind >= 0x10 && q->kind < 0x18 && !(q->flags & 0xC0) &&
                q->x >= g.area_x && q->y >= g.area_y && q->x < g.area_x + g.area_w &&
                q->y < g.area_y + g.area_h && q->think != 9) {
                int dx = (int16_t)(q->x - o->x);
                d = (uint32_t)(dy * dy + dx * dx);
                if (d < 0x3D091 && d < best) {
                    best = d;
                    t = k;
                }
            }
            k = q->down;
            if ((int16_t)(dy - q->z) <= -0x1F5)
                break;
        }
    } else {
        int dy = (int16_t)(o->y - ch->y), dx = (int16_t)(o->x - ch->x);
        best = (uint32_t)(dy * dy + dx * dx);
        t = g_chauncey;
    }
    if (best == 0xFFFFFFFFu)
        return 0x10;
    if (best < 0x9C5)
        *close = 1;
    return ((vel_angle((int16_t)(g_obj[t].x - o->x), (int16_t)(g_obj[t].y - o->y)) + 2) >> 2) & 0xF;
}

/* 0x25910: the blow, a small object at the guard (shape of direction dir) for 5 steps */
static void strike(const Obj *o, unsigned dir)
{
    int k = obj_alloc();
    Obj *s;
    if (k < 0)
        return;
    s = &g_obj[k];
    s->raw_len = 0x34;
    s->nparts = 0;
    s->flags = 0x3998;
    s->life = 5;
    s->x = o->x;
    s->y = o->y;
    s->shape = part_add(o->shape, (int)(int16_t)(dir - 0x10));
    s->height = o->height;
    s->coll = 5;
    s->kind = o->kind;
    obj_link(k, OBJ_NONE);
    snd_queue(snd(g_snd_game, 0x0C), 0, 0, 2);         /* 0x25979 */
}

/* 0x24CE4: the possession sparkle in part 2 (frames 0xB4..0xC4 of hordling set 3) */
static void sparkle(Obj *o)
{
    uint32_t p = o->part[2];
    unsigned n;
    if (!(o->raw[0x17] & 0x80)) {
        if (p) {
            o->part[2] = 0;
            o->flags |= OF_FRAME;
        }
        return;
    }
    if (!p) {
        p = part_with_frame(g_hmod[3].base, 0xB4);
        o->flags |= OF_TIMER;
    }
    if (!(o->flags & OF_TIMER))
        return;
    n = (PART_FRAME(p) + 1) & 0xFFFF;
    if (n == 0xC5)
        n -= 0x10;
    o->part[2] = part_with_frame(p, n);
    o->flags |= OF_FRAME;
}

/* after 5 (0x25A30): frames 0..15 standing in 16 directions, 0x10.. striking, 0x20..
   turning, 0x30.. arriving (8 frames) */
void guard_after(Obj *o)
{
    unsigned fr = PART_FRAME(o->part[1]), cx = fr, si, d;
    int close;
    if (fr >= 0x30) {
        if ((o->flags & OF_PERIOD) || (g.flags & 0x40)) {
            obj_set_parts(o, 2, part_with_frame(o->part[1], rnd() & 0xF), 0);
            obj_set_period(o, 1);
            obj_set_timer(o, 6);
            o->coll = 4;
            obj_calc_height(o);
            o->flags |= OF_MOVED;
            o->flags &= (uint16_t)~OF_SLIDE;
        } else if (o->flags & OF_TIMER) {
            fr = (fr + 1) & 0xFFFF;
            if (fr % 8 == 0)
                fr -= 8;
            obj_set_parts(o, 2, part_with_frame(o->part[1], fr), 0);
        }
        return;
    }
    if (g.flags & 0x40) {
        si = fr & 0xF;
        obj_set_period(o, 1);
    } else {
        unsigned dir = find_target(o, &close);
        si = dir;
        if (dir == 0x10 || !(o->flags & OF_PERIOD))
            si = cx & 0xF;
        else if (fr == dir && close && (o->flags & OF_TIMER)) {
            strike(o, dir);
            obj_set_period(o, (o->raw[0x17] & 0x80) ? 0x1E : 6);
            si += 0x10;
        }
        if (o->flags & OF_PERIOD)
            obj_set_period(o, 1);
    }
    if (si != cx && (o->flags & OF_TIMER)) {
        d = (cx - si) & 0xF;
        if (d) {
            if (d < 8)
                cx--;
            else if (d > 8)
                cx++;
            else
                cx += (rnd() & 1) * 2 - 1;
            si = (cx & 0xF) + 0x20;
        }
        obj_set_parts(o, 2, part_with_frame(o->part[1], si & 0xFFFF), 0);
    }
    if ((o->raw[0x17] & 0x80) || o->part[2])
        sparkle(o);
}

/* 0x25D48: the archer's aim. The nearest hordling within 800 (searched 640 up and down
   the list; not dying, inside the area, not swimming unless type 5), or Chauncey for a
   possessed archer while he is not hurt or dizzy. *t = flight time (distance about
   max + min / 4 + min / 256, over 32); when the target moved in this step its velocity
   for t steps is added to the aim point. Returns the direction 0..15, 0x10 = none. */
static unsigned archer_target(const Obj *o, int *ax, int *ay, int *t)
{
    const Obj *ch = &g_obj[g_chauncey], *q = 0;
    uint32_t best = 0xFFFFFFFFu, d;
    int k, dx = 0, dy = 0, a, b, n;
    if (!(o->raw[0x17] & 0x80) || ch->think == 0x10 || ch->think == 0x11) {
        int ry = 0;
        k = (int)(o - g_obj);
        for (;;) {
            k = g_obj[k].up;
            if (k == OBJ_NONE) {
                k = g_obj_head;
                break;
            }
            if ((int16_t)(depth(&g_obj[k]) - o->y) >= 0x281)
                break;
        }
        while (k != OBJ_NONE) {
            const Obj *h = &g_obj[k];
            ry = (int16_t)(h->y - o->y);
            if (h->kind >= 0x10 && h->kind < 0x18 && !(h->flags & 0x20C0) &&
                h->x >= g.area_x && h->y >= g.area_y && h->x < g.area_x + g.area_w &&
                h->y < g.area_y + g.area_h && (h->think != 9 || h->kind == 0x15)) {
                int rx = (int16_t)(h->x - o->x);
                d = (uint32_t)(ry * ry + rx * rx);
                if (d < 0x64001 && d < best) {
                    best = d;
                    q = h;
                    dx = rx;
                    dy = ry;
                }
            }
            k = h->down;
            if ((int16_t)(ry - h->z) <= -0x281)
                break;
        }
        if (!q)
            return 0x10;
    } else {
        q = ch;
        dx = (int16_t)(ch->x - o->x);
        dy = (int16_t)(ch->y - o->y);
    }
    *ax = q->x;
    *ay = q->y;
    a = dx < 0 ? -dx : dx;
    b = dy < 0 ? -dy : dy;
    if (a < b) {
        int s = a;
        a = b;
        b = s;
    }
    n = (int16_t)(a + (b >> 2) + (b >> 8)) / 32;
    *t = n;
    if (n && (q->x != q->px || q->y != q->py)) {
        uint8_t v[20];
        int mx, my, mz;
        memcpy(v, q->vel, sizeof v);
        vel_step(v, &mx, &my, &mz, n);
        *ax = (int16_t)(*ax + mx);
        *ay = (int16_t)(*ay + my);
    }
    return ((vel_angle((int16_t)(*ax - o->x), (int16_t)(*ay - o->y)) + 2) >> 2) & 0xF;
}

/* 0x26014: the shot (frame 0x30 + direction of the archer's set) flies from the archer
   at height 0x30 to the aim point in t steps and ends 4 steps later; collide 7 */
static void archer_shoot(const Obj *o, int ax, int ay, int t)
{
    int k = obj_alloc(), vx, vy;
    Obj *s;
    if (k < 0)
        return;
    s = &g_obj[k];
    s->nparts = 2;
    s->flags = 0x1880 | 8;              /* obj_alloc(2, 0x1880): a full object */
    s->part[1] = part_with_frame(o->part[1], PART_FRAME(o->part[1]) + 0x30);
    s->life = (int16_t)(t + 4);
    s->x = o->x;
    s->y = o->y;
    s->z = 0x30;
    s->shape = part_prev(o->shape);
    s->height = 1;
    s->kind = o->kind;
    s->coll = 7;
    vx = (int16_t)((ax - o->x) * 0x80 / t);
    vy = (int16_t)((ay - o->y) * 0x80 / t);
    vel_set(s->vel, vx, vy, 0);
    obj_link(k, OBJ_NONE);
    snd_queue(snd(g_snd_game, 0x0B), 0, 0, 2);         /* 0x260E6 */
}

/* after 4 (0x260FC): as the guard's after 5, but it shoots at a target less than 10
   steps of flight away (frame + 0x10, period 0x3C) instead of striking near ones */
void archer_after(Obj *o)
{
    unsigned fr = PART_FRAME(o->part[1]), cx = fr, si, d;
    int ax, ay, t;
    if (fr >= 0x40) {
        if ((o->flags & OF_PERIOD) || (g.flags & 0x40)) {
            obj_set_parts(o, 2, part_with_frame(o->part[1], rnd() & 0xF), 0);
            obj_set_period(o, 1);
            obj_set_timer(o, 10);
            obj_calc_height(o);
            o->flags |= OF_MOVED;
            o->flags &= (uint16_t)~OF_SLIDE;
        } else if (o->flags & OF_TIMER) {
            fr = (fr + 1) & 0xFFFF;
            if (fr % 8 == 0)
                fr -= 8;
            obj_set_parts(o, 2, part_with_frame(o->part[1], fr), 0);
        }
        return;
    }
    if (g.flags & 0x40) {
        si = fr & 0xF;
        obj_set_period(o, 1);
    } else {
        unsigned dir = archer_target(o, &ax, &ay, &t);
        si = dir;
        if (dir == 0x10 || !(o->flags & OF_PERIOD))
            si = cx & 0xF;
        else if (fr == dir && t < 10) {
            archer_shoot(o, ax, ay, t + 1);
            obj_set_period(o, 0x3C);
            si = fr + 0x10;
            o->flags |= OF_TIMER;
        }
        if (o->flags & OF_PERIOD)
            obj_set_period(o, 1);
    }
    if (si != cx && (o->flags & OF_TIMER)) {
        d = (cx - si) & 0xF;
        if (d) {
            if (d < 8)
                cx--;
            else if (d > 8)
                cx++;
            else
                cx += (rnd() & 1) * 2 - 1;
            si = (cx & 0xF) + 0x20;
        }
        obj_set_parts(o, 2, part_with_frame(o->part[1], si & 0xFFFF), 0);
    }
    if ((o->raw[0x17] & 0x80) || o->part[2])
        sparkle(o);
}

/* collide 4 (0x25984): a hordling (not type 1) in front of the guard (within one sixteenth
   of a turn of its direction) is held off, else as a static object */
void guard_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob)
{
    if (other->kind >= 0x10 && other->kind < 0x18 && other->kind != 0x11) {
        unsigned a = vel_angle((int16_t)(ob->x - sb->x), (int16_t)(ob->y * 2 - sb->y * 2));
        uint8_t fr = (uint8_t)PART_FRAME(self->part[1]);
        if ((uint8_t)(fr - (uint8_t)((a + 2) >> 2) + 1) % 16 < 3) {
            if (!(other->flags & OF_LIFEDOWN))
                self->flags |= OF_ACCEPT;
            return;
        }
    }
    static_collide(t, self, sb, other, ob);
}
