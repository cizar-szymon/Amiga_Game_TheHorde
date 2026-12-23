#include "sound.h"
#include "ambient.h"
#include <string.h>
#include "game.h"
#include "object.h"
#include "anim.h"
#include "step.h"
#include "vel.h"
#include "world.h"
#include "rnd.h"
#include "le.h"
#include "collide.h"
#include "villager.h"
#include "hordling.h"
#include "village.h"
#include "../data/exe.h"

#define EX_BUSY     0x00        /* 0x6BABC */
#define EX_CRITTERS 0x2E        /* 0x6BAEA: critters alive (birds, frogs), at most 6 */
#define EX_KIND1A   0x2C        /* 0x6BAE8: objects of kind 0x1A */
#define SET_CHAUNCEY_BASE 1     /* 0x7ED08: the Chauncey module registers first (sets count from 1) */

static int abs16(int v) { v = (int16_t)v; return v < 0 ? -v : v; }
static int depth(const Obj *o) { return (int16_t)(o->y - o->z); }
static int ex16(int o) { return rd_le16(g.raw_extra + o); }
static void set_ex16(int o, unsigned v) { wr_le16(g.raw_extra + o, (uint16_t)v); }
static uint32_t set_part(unsigned set, unsigned frame)       /* 0x2A214 */
{
    return part_with_frame(set, frame);
}
static int cell_ok(int c, int r) { return c >= -2 && c < MAPA_W - 2 && r >= -2 && r < MAPA_H - 2; }

/* First object of a scan over the list around `from`: walk towards the head while the
   depth is within `range` of y, else start at the head (pattern used by many routines). */
static int scan_start(int from, int y, int range)
{
    int k = from;
    do {
        k = g_obj[k].up;
        if (k == OBJ_NONE)
            return g_obj_head;
    } while (depth(&g_obj[k]) - y < range);
    return k;
}

/* 0x18428: a critter near Chauncey (land 1, 2) or flying up from bush `from` (land 0).
   Returns the object or -1. */
static int critter_spawn(int from)
{
    int k, c, r;
    unsigned rv;
    Obj *o;
    uint32_t base;
    if (ex16(EX_CRITTERS) >= 6)
        return -1;
    if ((k = obj_alloc()) < 0)
        return -1;
    o = &g_obj[k];
    o->nparts = 2;
    o->flags |= 0x90;
    obj_set_timer(o, 0x14);
    o->life = 2;
    o->shape = part_prev(set_part(g_anim_land6 + 5, 0));
    o->think = 3;
    o->death = 4;
    base = set_part(g_anim_land6 + 4, 0);
    switch (g.land) {
    case 0:
        o->part[1] = part_with_frame(base, rnd() & 0xFFFF);
        o->x = g_obj[from].x;
        o->y = g_obj[from].y;
        break;
    case 1:
        rv = rnd();
        o->x = (int16_t)(g_obj[g_chauncey].x + ((vel_cos(((rv & 0x3F) + 0x10) & 0x3F) * 0xAF) >> 14));
        o->y = (int16_t)(g_obj[g_chauncey].y + ((vel_cos(rv & 0x3F) * 0x15E) >> 14));
        if (world_to_cell(o->x, o->y >> 1, &c, &r) < 0 || !cell_ok(c, r) ||
            cell_kind(c, r) >= 2 || cell_occ(c, r) != 0) {
            obj_free(k);
            return -1;
        }
        o->coll = 10;
        o->part[1] = part_with_frame(base, ((rnd() & 7) >> 1) * 8 + 0x20);
        obj_set_period(o, 1);
        break;
    case 2: {
        /* 0x17AC8: off diagonally at 0x160 */
        static const int16_t vx[4] = { 0x160, 0x160, -0x160, -0x160 };
        static const int16_t vy[4] = { -0x160, 0x160, 0x160, -0x160 };
        unsigned d;
        o->flags |= 0x1000;
        rv = rnd() & 0x3F;
        o->x = (int16_t)(g_obj[g_chauncey].x + (int16_t)((vel_cos((rv + 0x10) & 0x3F) * 0xAF) >> 14));
        o->y = (int16_t)(g_obj[g_chauncey].y + (int16_t)((vel_cos(rv) * 0x15E) >> 14));
        o->coll = 10;
        d = (rnd() & 7) >> 1;
        o->part[1] = part_with_frame(base, d * 8);
        vel_set(o->vel, vx[d], vy[d], 0);
        break;
    }
    default:
        break;                          /* the original links an empty critter */
    }
    obj_link(k, from < 0 ? OBJ_NONE : from);
    obj_resort(k, 0);
    set_ex16(EX_CRITTERS, ex16(EX_CRITTERS) + 1);
    return k;
}

/* 0x22460 in the placement view: now and then (chance per land and season, table of
   pointers at 0x60B6C) an object of kind 0x1B appears on a free grass cell in the
   middle of the land; one per land so far (bits of 0x6BB17), not after wave 30. */
static void kind1b_chance(void)
{
    const uint8_t *tp, *t;
    unsigned i, p, m;
    if (!(g.raw_extra[0x5A] & 1) || g.raw_extra[0x5C] >= 0x1E)
        return;
    for (i = 0; i <= g.land && (g.raw_extra[0x5B] & (1u << i)); i++)
        ;
    if (i > g.land || !(tp = exe_data(0x60B6C + 4 * g.land, 4)) ||
        !(t = exe_data(rd_le32(tp) + g.season, 1)) || (p = t[0]) == 0)
        return;
    m = (0x65 - p) * 200;
    if (rnd() % m == 0) {
        /* free grass cells in three rings round the middle (40, 20), at most 20 */
        int fc[20], fr[20], n = 0, ring;
        int ca = 0x28, cb = 0x28, d = 0;
        for (ring = 5; ring < 0x14 && n == 0; ring += 5) {
            int top = 0x14 - d, bot = d + 0x14, j, l;
            for (j = 0; j < 5; j++) {
                int a = ca, b = cb;
                for (l = 0; l < 5; l++) {
                    int cc[4], rr[4], q;
                    cc[0] = a; rr[0] = top;
                    cc[1] = a; rr[1] = bot;
                    cc[2] = b; rr[2] = top;
                    cc[3] = b; rr[3] = bot;
                    for (q = 0; q < 4; q++)
                        if ((g.map[rr[q] + 2][cc[q] + 2] & 0x0F) == 0 &&
                            (g.occ[rr[q] + 2][cc[q] + 2] & 0x3F) == 0) {
                            fc[n] = cc[q];
                            fr[n] = rr[q];
                            if (++n == 0x14)
                                goto found;
                        }
                    b++;
                    a--;
                }
                bot++;
                top--;
            }
            cb += 10;
            ca -= 10;
            d += 5;
        }
found:
        if (n) {
            uint32_t v = rnd();
            cell_put(fc[v % (uint32_t)n], fr[v % (uint32_t)n], 0x1B);
            g.raw_extra[0x5B] = (uint8_t)(((g.raw_extra[0x5B] >> 5) + 1) << 5 | (1u << i) |
                                          (g.raw_extra[0x5B] & 0x1F));
        }
    }
}

/* 0x1A3A8, the placement-view part: villagers now and then (0x26BA8), kind 0x1B */
static void placement_ambient(void)
{
    if (g.land == 3 && (rd_le16(g.raw + 0x2B66) & 4))
        stand_scene();
    if (rnd() % 200 == 0 && !(g.flags & 1))
        villager_new();
    if (!(g.flags & 0x1000))
        kind1b_chance();
}

/* 0x1A3A8, once per outer pass of land_run */
void land_ambient(void)
{
    const Obj *ch;
    int k, next, c0, r0, c, r, ok, dx, dy;
    unsigned kind, mod, rv;
    if (g.raw[0x2B78] == 13 || g_chauncey < 0)
        return;
    ch = &g_obj[g_chauncey];
    if (!(g.prev_flags & 0x800)) {
        if ((g.flags & 0x40) && ex16(EX_BUSY))
            placement_ambient();
        if (!(g.flags & 1)) {
            ok = !(g.land == 4 && (g.season & 3) != 1);
            world_to_cell(ch->x, ch->y >> 1, &c0, &r0);
            for (r = (int16_t)(r0 - 3); r <= (int16_t)(r0 + 3); r++)
                for (c = (int16_t)(c0 - 4); c <= (int16_t)(c0 + 4); c++) {
                    if (!cell_ok(c, r))
                        continue;
                    kind = cell_kind(c, r);
                    mod = kind == 6 ? (g.land == 4 ? 200 : 0x6400) : 0xC80;
                    if (cell_occ(c, r) != 0 || !((kind == 6 && g.land > 2) || (kind == 2 && ok)))
                        continue;
                    rv = rnd();
                    if (rv % mod != 0 || (k = obj_alloc()) < 0)
                        continue;
                    /* ripple (water) or the kind-6 effect: a small object, think 5 */
                    {
                        Obj *o = &g_obj[k];
                        o->raw_len = 0x34;
                        o->nparts = 2;
                        o->flags = 0x13C8;
                        obj_set_timer(o, 0x14);
                        o->think = 5;
                        o->x = (int16_t)(c << 5);
                        o->y = (int16_t)((((c & 1) + r * 2) << 4) * 2);
                        if (kind == 2) {
                            o->life = 9;
                            o->part[1] = set_part(SET_CHAUNCEY_BASE + 6, ((rv >> 16) & 1) * 9 + 14);
                        } else {
                            /* land 3: frame 5 of the critter group (+ a sound); land 4:
                               the frame before 20 (edx still holds the timer's 20) */
                            o->life = 8;
                            if (g.land == 4)
                                o->part[1] = part_prev(set_part(g_anim_land6 + 4, 0x14));
                            else {
                                o->part[1] = set_part(g_anim_land6 + 4, 5);
                                snd_queue(snd(snd_land_bank(), 1), 0, 0, 1);
                            }
                        }
                        obj_link(k, g_chauncey);
                        obj_resort(k, 0);
                    }
                }
        }
        if ((g.land == 2 && rnd() % 100 == 0) || (g.land == 1 && rnd() % 0x28 == 0))
            critter_spawn(-1);
    }
    /* objects within 200 of Chauncey: cows moo, bushes on land 0 let a bird fly up */
    k = scan_start(g_chauncey, ch->y, 0xC9);
    while (k != OBJ_NONE) {
        Obj *o = &g_obj[k];
        int d = depth(o);
        next = o->down;
        dx = abs16(o->x - ch->x);
        dy = abs16(o->y - ch->y);
        if (dx < 0xC9 && o->kind > 1) {
            if (o->kind < 3) {
                if (!(g.flags & 0x40) && !(g.prev_flags & 0x800) && dx < 0x33 && dy < 0x33 &&
                    rnd() % 100 == 0) {
                    uint32_t moo = snd(SND_UI, 2);
                    snd_queue(moo, moo, 0, 2);          /* 0x1A78F */
                }
            } else if (o->kind == 0x18) {
                world_to_cell(o->x, o->y >> 1, &c, &r);
                kind = cell_ok(c, r) ? cell_kind(c, r) : 0;
                if ((kind == 0 || kind == 6) && cell_ok(c, r) && cell_occ(c, r) == 0) {
                    if (!(g.flags & 1) && !(g.prev_flags & 0x800) && g.land == 0 &&
                        rnd() % 200 == 0 && (rnd() & 1) == 0)
                        critter_spawn(k);
                } else {
                    o->life = 0;
                    if (g.flags & 2) {
                        obj_unlink(k);
                        obj_free(k);
                    }
                }
            }
        }
        if (next == OBJ_NONE || d - ch->y <= -0xC9)
            break;
        k = next;
    }
}

/* 0x18E6C, think 5: ripple frames (the original also shifts its screen slot) */
void ripple_think(Obj *o)
{
    if (o->flags & OF_TIMER)
        obj_set_parts(o, 2, part_next(o->part[1]), 0);
}

/* 0x178B4, death 4: one critter less */
void critter_death(Obj *o)
{
    if (o->kind == 0x1A)
        set_ex16(EX_KIND1A, ex16(EX_KIND1A) - 1);
    else
        set_ex16(EX_CRITTERS, ex16(EX_CRITTERS) - 1);
    o->kind = 0;
}

/* 0x178D4, think 3 on land 0: a bird near Chauncey. The original reads a random value
   from an uninitialised stack word when its flag 0x200 is clear; the port uses the last
   value this routine drew instead. */
uint32_t g_bird_last;

static void bird_think(Obj *o)
{
    const Obj *ch = &g_obj[g_chauncey];
    unsigned dir;
    int c, r;
    if (abs16(o->x - ch->x) >= 200 || abs16(o->y - ch->y) >= 0x21C)
        return;
    o->life = 2;
    if (o->flags & 0x200) {
        g_bird_last = rnd();
        if (g_bird_last % 0x3C != 0)
            return;
    }
    dir = (rd_le16(o->vel) + 4) >> 3;
    if (o->flags & 0x208) {
        o->z = 0x18;
        dir = rnd() & 7;
    } else {
        if (o->z == 0)
            o->z = 3;
        o->z = (int16_t)(o->z + (int)(rnd() % 0x18) - 0xC);
        if (o->z < 0)
            o->z = 0;
        else if ((int16_t)(0x8C - o->z) < 0)
            o->z = (int16_t)(0x8C + (int16_t)(0x8C - o->z));
    }
    if (o->z == 0 && !(o->flags & 0x200) && (g_bird_last & 1) &&
        world_to_cell(o->x, o->y >> 1, &c, &r) >= 0 && cell_kind(c, r) != 2) {
        o->flags |= 0x200;
    } else {
        unsigned a = g_bird_last & 0x3F, n;
        o->flags &= (uint16_t)~0x200;
        o->flags |= 0x10;
        n = rnd() % 6;
        o->x = (int16_t)(o->x + ((vel_cos((a + 0x10) & 0x3F) * (int)n) >> 14));
        o->y = (int16_t)(o->y + (((int)n * vel_cos(a)) >> 14));
        vel_dir(o->vel, ((rnd() & 1) + 1) * 0x80, dir);
    }
    if (o->flags & OF_TIMER)
        obj_set_parts(o, 2, part_next(o->part[1]), 0);
}

/* 0x17E24, think 3 on land 1: a frog that sits, turns and jumps away from anything that
   comes close (Chauncey, hordlings, cows ...) */
static void frog_think(Obj *o)
{
    const Obj *ch = &g_obj[g_chauncey];
    uint32_t part = o->part[1], rv;
    unsigned n, m, d;
    int vx, vy, vz, k, c, r;
    if (abs16(o->x - ch->x) >= 200 || abs16(o->y - ch->y) >= 400 || o->life == 0)
        return;
    o->life = 2;
    if (rd_le16(o->vel) != VEL_STOP) {
        n = PART_FRAME(part);
        if (n % 8 == 7)
            part = part_add(part, -8);
        part = part_next(part);
        if (o->z > 0x9F) {
            vel_get(o->vel, &vx, &vy, &vz);
            vel_set(o->vel, vx, vy, 0);
            o->z = 0x9F;
        }
        if (o->raw[0x17] == 0xFF) {
            d = (((n >> 3) & 0xFFFF) + (rnd() & 1) * 2 - 1) & 3;
            vel_dir(o->vel, 0x200, d * 2 + 1);
            vel_get(o->vel, &vx, &vy, &vz);
            vel_set(o->vel, vx, vy, 0xA0);
            part = part_with_frame(part, d << 3);
        }
        o->raw[0x17] = 0;
        obj_set_parts(o, 2, part, 0);
        return;
    }
    if (!(o->flags & OF_PERIOD))
        return;
    rv = rnd();
    m = (PART_FRAME(part) - 0x20) & 0xFFFF;
    if (m % 8 == 7) {
        part = part_add(part, -8);
        obj_set_period(o, rv % 10 + 1);
        if (((rv >> 16) & 0xFFFF) % 100 == 0) {
            uint32_t s = snd(snd_land_bank(), 1);
            snd_queue(s, s, 0, 1);                      /* 0x18015 */
        }
    } else
        obj_set_period(o, 1);
    part = part_next(part);
    if (o->raw[0x17] == 0xFF)
        rv = 0;
    else if (o->raw[0x17] == 0 || --o->raw[0x17] == 0) {
        for (k = scan_start((int)(o - g_obj), o->y, 0x29); k != OBJ_NONE; k = g_obj[k].down) {
            const Obj *p = &g_obj[k];
            int ax = abs16(p->x - o->x), ay = abs16(p->y - o->y);
            if (!(p->think == 3 || ax > 0x28 || ay > 0x28 ||
                  (p->think != 10 && p->kind > 4 && (p->kind < 0x10 || p->kind == 0x18)))) {
                rv = 0;
                break;
            }
            if ((int16_t)(depth(p) - o->y) < -0x28)
                break;
        }
        if (rv != 0 && world_to_cell(o->x, o->y >> 1, &c, &r) >= 0 &&
            (cell_kind(c, r) > 1 || cell_occ(c, r) != 0))
            rv = 0;
        o->raw[0x17] = 0x14;
    }
    if ((rv & 0x3F) == 0) {
        m >>= 3;
        if ((rv >> 6) & 0xF) {
            d = ((((rv >> 10) & 1) * 2 - 1) + m) & 3;
            part = part_with_frame(part, d * 8 + 0x20);
        } else {
            vel_dir(o->vel, 0x200, m * 2 + 1);
            vel_get(o->vel, &vx, &vy, &vz);
            vel_set(o->vel, vx, vy, 0xA0);
            part = part_with_frame(part, m << 3);
            o->raw[0x17] = 0;
        }
    }
    obj_set_parts(o, 2, part, 0);
}

/* 0x17B14: land 2's critter near Chauncey (within 200 / 400) hops diagonally (frames
   in groups of 8 per direction, turning one way now and then); where it comes down in
   water it is gone, in mud with a chance of 5 in 100 too, except in the placement view
   where it stays there as treasure worth 60 (kind 0x1C) */
static void hopper_think(Obj *o)
{
    static const int16_t vx[4] = { 0x160, 0x160, -0x160, -0x160 };
    static const int16_t vy[4] = { -0x160, 0x160, 0x160, -0x160 };
    int dx = (int16_t)(o->x - g_obj[g_chauncey].x), dy = (int16_t)(o->y - g_obj[g_chauncey].y);
    uint32_t part;
    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    if (dx >= 200 || dy >= 400 || o->life == 0)
        goto end;
    o->life = 2;
    part = o->part[1];
    if (rd_le16(o->vel) == 0x40) {
        uint32_t v = rnd();
        unsigned d, hi;
        if (!(o->flags & 0x0400) && o->raw[0x17] == 0 && (v & 0xFFFF) % 0x28 != 0) {
            if (((v >> 16) & 0xFFFF) % 0x50 == 0) {
                uint32_t s = snd(snd_land_bank(), 1);
                snd_queue(s, s, 0, 1);                  /* 0x17BE1 */
            }
            return;
        }
        d = PART_FRAME(part) >> 3;
        hi = (v >> 16) & 0xFFFF;
        if (!(hi & 3)) {
            d = (d + ((hi >> 2) & 1) * 2 - 1) & 3;
            o->flags |= 0x0200;
        }
        if (d < 4)
            vel_set(o->vel, vx[d], vy[d], 0);
        if (!(o->flags & 0x0200))
            part = part_next(part);
        else
            part = part_with_frame(part, d * 8);
    } else {
        part = part_next(part);
        if (PART_FRAME(part) % 8 != 0)
            o->flags &= (uint16_t)~0x0200;
        else {
            unsigned t = 0;
            int c = 0, r = 0, gone;
            if (world_to_cell(o->x, o->y >> 1, &c, &r) < 0)
                gone = 1;
            else {
                t = cell_kind(c, r);
                gone = t == 2 || t == 3 ||
                       (t == 6 && cell_occ(c, r) == 0 && rnd() % 100 < 5);
            }
            if (gone) {
                if (t == 6 && (g.flags & 0x40)) {
                    o->flags |= 0x2040;
                    o->kind = 0x1C;
                    o->think = 0;
                    o->x = (int16_t)(c << 5);
                    o->y = (int16_t)((((r * 2) + (c & 1)) << 4) * 2);
                    o->life = 0x3C;
                } else
                    o->life = 0;
            }
            memset(o->vel, 0, 20);
            wr_le16(o->vel, 0x40);
            part = part_add(part, -8);
            if (t == 6 || t == 2) {
                int k = splash(o, 0, 0xFFFF, 0);
                if (k != OBJ_NONE)
                    g_obj[k].y++;
            }
        }
    }
    obj_set_parts(o, 2, part, 0);
end:
    o->raw[0x17] = 0;
}

/* think 3: the land's critter (0x183B4 picks the routine) */
void critter_think(Obj *o)
{
    switch (g.land) {
    case 1: frog_think(o); break;
    case 2: hopper_think(o); break;
    default: bird_think(o); break;
    }
}

/* collide handler 10 on land 1 (0x18234): a frog */
void critter_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob)
{
    (void)sb; (void)ob;
    if (other->kind == 8 || ((self->flags & OF_DYING) && t == 1)) {
        self->life = 0;
        return;
    }
    if (t > 1)
        self->flags |= OF_ACCEPT;
    self->raw[0x17] = 0xFF;
}
