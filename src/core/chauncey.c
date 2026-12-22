#include "sound.h"
#include "chauncey.h"
#include "hordling.h"
#include "step.h"
#include "game.h"
#include "vel.h"
#include "world.h"
#include "rnd.h"
#include "le.h"
#include "collide.h"
#include "menu.h"
#include "anim.h"
#include "village.h"
#include "../data/exe.h"

#include <string.h>

/* g_state block (offset = linear - 0x68F38) and extra block (linear - 0x6BABC) */
#define ST_WEAPON   0x2B68      /* 0x6BAA0: low nibble item in hand, 0x80 button latch */
#define ST_AREA     0x2B70      /* 0x6BAA8: x, y, w, h */
#define EX_SWINGS   0x04        /* 0x6BAC0: swing counter (dizziness) */
#define EX_ITEMTIME 0x06        /* 0x6BAC2: item time left */
#define EX_SPEEDUP  0x08        /* 0x6BAC4: speed bonus time left */
#define EX_TIME3    0x0A        /* 0x6BAC6 */
#define EX_TIME4    0x0C        /* 0x6BAC8 */
#define EX_HURT     0x0E        /* 0x6BACA: steps on hurting ground */
#define EX_SLIDE    0x34        /* 0x6BAF0: sliding velocity on ice (20 bytes) */

static unsigned ex16(int o) { return rd_le16(g.raw_extra + o); }
static void set_ex16(int o, unsigned v) { wr_le16(g.raw_extra + o, (uint16_t)v); }
static unsigned weapon(void) { return g.raw[ST_WEAPON] & 0x0F; }
static void slide_clear(void) { vel_clear(g.raw_extra + EX_SLIDE); }
static int sliding(void) { return rd_le16(g.raw_extra + EX_SLIDE) != VEL_STOP; }

/* 0x1155C for parts 0 and 1: mask bit i = set part i */
static void set_parts(Obj *o, unsigned mask, uint32_t p0, uint32_t p1)
{
    obj_set_parts(o, mask, p0, p1);
}

/* frame number of part 1 -> facing 0..7 (0x11A9C) */
static unsigned facing_of(const Obj *o)
{
    unsigned f = PART_FRAME(o->part[1]);
    if (f >= 8) {
        f = (f - 8) / 10;
        if (f >= 8)
            f = (rd_le16(o->vel) + 4) >> 3;
    }
    return f & 0xFFFF;
}

/* ---- item 0x0B: the shots Chauncey fires (0x234FC, think 0x0D 0x233AC) ---- */

/* 0x234FC: a shot from Chauncey's place at height 0x30 in his facing (+-1/64 of a turn,
   +-2 on the two side facings), frame facing*8 + n of the projectile set, speed 0xA00+n
   (n = 0..2, life 8-n), think 0x0D, collide 6; + the screen slot's colour effect (0x6BC3C,
   not drawn) and sound 7 */
static void shot_new(void)
{
    const Obj *ch = &g_obj[g_chauncey];
    int k = obj_alloc();
    Obj *o;
    unsigned f, a, n;
    if (k < 0)
        return;
    o = &g_obj[k];
    o->nparts = 2;
    o->flags = 0x1880 | 8;
    f = facing_of(ch);
    if (f == 2 || f == 6)
        a = f * 8 + rnd() % 5 - 2;
    else
        a = f * 8 + rnd() % 3 - 1;
    n = rnd() % 3;
    o->life = (int16_t)(8 - n);
    o->x = ch->x;
    o->y = ch->y;
    o->z = 0x30;
    o->part[1] = part_with_frame(g_anim_proj, f * 8 + n);
    o->shape = o->part[1];
    o->think = 0x0D;
    o->coll = 6;
    o->kind = 0x0F;
    obj_set_timer(o, 0x14);
    vel_set(o->vel, (int16_t)((int)(n + 0xA00) * vel_cos(((a & 0x3F) + 0x10) & 0x3F) >> 14),
            (int16_t)(vel_cos(a & 0x3F) * (int)(n + 0xA00) >> 14), 0);
    obj_link(k, OBJ_NONE);
    snd_queue(snd(g_snd_game, 7), 0, 0, 2);
}

/* think 0x0D (0x233AC): a new shot loses 0x500 of its speed at once; after that it
   speeds up by 2 a step along its way and flickers through the 7 frames after its
   facing's first one (its shape and height follow the frame) */
void shot_think(Obj *o)
{
    unsigned a = rd_le16(o->vel) & 0x3F, b = (rd_le16(o->vel) + 0x10) & 0x3F;
    if (!(o->flags & 8)) {
        Frame fr;
        unsigned f = PART_FRAME(o->part[1]);
        vel_add(o->vel, (int16_t)((int16_t)((vel_cos(b) << 8) >> 14) / 2),
                (int16_t)((int16_t)((vel_cos(a) << 8) >> 14) / 2), 0);
        f = (rnd() % 7 + (f & 0xFFF8) + 1) & 0xFFFF;
        set_parts(o, 2, part_with_frame(o->part[1], f), 0);
        o->shape = o->part[1];
        if (anim_frame(o->part[1], &fr))
            o->height = (uint8_t)fr.h;
    } else
        vel_add(o->vel, (int16_t)(vel_cos(b) * -0x500 >> 14), (int16_t)(vel_cos(a) * -0x500 >> 14), 0);
}

/* 0x230A0, each step with item 0x0D: an unseen hit shape on Chauncey (life 8, collide 8)
   of his outline moved by the whirl's frame - 12, half his height */
static void whirl_hit(void)
{
    const Obj *ch = &g_obj[g_chauncey];
    int k = obj_alloc();
    Obj *o;
    if (k < 0)
        return;
    o = &g_obj[k];
    o->raw_len = 0x34;
    o->nparts = 0;
    o->flags = 0x3B98;
    o->life = 8;
    o->x = ch->x;
    o->y = ch->y;
    o->shape = part_add(ch->shape, (int16_t)(PART_FRAME(ch->part[2]) - 12));
    o->z = ch->z;
    o->height = (uint8_t)(ch->height >> 1);
    o->coll = 8;
    o->kind = 0x0F;
    obj_link(k, OBJ_NONE);
}

/* 0x13450, each step Chauncey moves with the speed bonus: a dust puff (Chauncey frames
   0xC1 / 0xC2, life 7, think 6) up to 10 round his last place, 0..9 high */
static void speed_trail(void)
{
    const Obj *ch = &g_obj[g_chauncey];
    int k = obj_alloc();
    Obj *o;
    if (k < 0)
        return;
    o = &g_obj[k];
    o->nparts = 2;
    o->flags = 0x11D0 | 8;
    o->life = 7;
    o->x = ch->px;
    o->y = ch->py;
    o->x = (int16_t)(o->x + (int)(rnd() % 20) - 10);
    o->y = (int16_t)(o->y + (int)(rnd() % 20) - 10);
    o->z = (int16_t)(o->z + rnd() % 10);
    o->part[1] = part_with_frame(ch->part[1], (rnd() & 1) + 0xC1);
    o->think = 6;
    o->kind = 0x0F;
    obj_link(k, OBJ_NONE);
}

/* think 6 (0x13424): the puff steps 2 frames on after its first step */
void puff_think(Obj *o)
{
    if (!(o->flags & 8))
        set_parts(o, 2, part_add(o->part[1], 2), 0);
}

unsigned chauncey_facing(void)
{
    return facing_of(&g_obj[g_chauncey]);
}

static void life_apply(void);
static void chauncey_die(Obj *o);

/* 0x12448: keep inside the playable area */
static void clamp_area(int *x, int *y)
{
    int ax = rd_les16(g.raw + ST_AREA), ay = rd_les16(g.raw + ST_AREA + 2);
    int aw = rd_les16(g.raw + ST_AREA + 4), ah = rd_les16(g.raw + ST_AREA + 6);
    if (*x < ax) *x = ax;
    else if (*x >= ax + aw) *x = ax + aw - 1;
    if (*y < ay) *y = ay;
    else if (*y >= ay + ah) *y = ay + ah - 1;
}

/* 0x124F0. Returns the direction moved (0..7), or 8 + wanted direction when he only
   turned or stands (16 = no input). *terrain = kind of his cell (0 on a shore). */
static unsigned move(Obj *o, int dx, int dy, unsigned facing, unsigned *terrain)
{
    int c, r, at = world_to_cell(o->x, o->y >> 1, &c, &r);
    unsigned kind = cell_kind(c, r), occ, dir;
    int speed = 0x280, mx, my, mz, nx, ny;
    if (o->think == 1 || o->think == 0x14)
        o->after = 1;
    switch (kind) {
    case 1:
        speed = 0x380;
        break;
    case 2:
        if (at != 0) {
            kind = 0;
            break;
        }
        occ = cell_occ(c, r);
        if (occ >= 0x10 && occ < 0x18)
            break;
        if (weapon() == 0x0D || (g.land == 4 && (g.season & 3) != 1))
            break;
        o->after = 0;                   /* swimming */
        speed >>= 1;
        set_ex16(EX_SWINGS, 0);
        if (!(o->flags & 0x1000)) {
            obj_set_timer(o, 10);
            o->flags |= 0x5000;
            splash(o, 0, 0, 0);         /* 0x120C8 */
        }
        break;
    case 4:
        speed = 0x140;
        break;
    case 6:
        if (at != 0)
            kind = 0;
        else
            speed = 0x180;
        break;
    case 7: case 8: case 9:
        occ = cell_occ(c, r);
        if (occ >= 9 && occ < 0x0C)
            crop_enter(c, r, o);
        break;
    default:
        break;
    }
    *terrain = kind;
    if (weapon() == 0x0D)
        speed = 0x200;
    if (ex16(EX_SPEEDUP))
        speed *= 2;
    if (g.flags & 0x10000000u)
        speed *= 2;
    if (o->after == 1 && o->rate) {
        o->flags &= (uint16_t)~0x1000;
        obj_set_timer(o, 0);
    }
    dir = (vel_angle(dx, dy) + 4) >> 3;
    if (dir == 8 || (ex16(EX_SWINGS) && weapon() == 0x0B) ||
        (dir != facing && o->after == 1 && weapon() != 0x0D)) {
        if (g.land == 4 && kind == 2 && !sliding() && weapon() != 0x0D && (g.season & 3) != 1)
            memcpy(g.raw_extra + EX_SLIDE, o->vel, 20);
        vel_clear(o->vel);
        dir += 8;
    } else if (dir == (unsigned)((rd_le16(o->vel) + 4) >> 3)) {
        uint8_t t[20];
        int cx, cy, cz, tx, ty, tz;
        vel_get(o->vel, &cx, &cy, &cz);
        vel_dir(t, speed, dir);
        vel_get(t, &tx, &ty, &tz);
        if (tx != cx || ty != cy)
            memcpy(o->vel, t, 20);
    } else {
        vel_dir(o->vel, speed, dir);
    }
    if (!sliding())
        vel_step(o->vel, &mx, &my, &mz, 1);
    else {
        /* on ice: the slide velocity (0x6BAF0) loses 1/16 a step and is added to his own;
           it stops off the ice, with item 0xD or when it no longer moves him */
        uint8_t both[20];
        int sx, sy, sz;
        memcpy(both, o->vel, 20);
        vel_step(o->vel, &mx, &my, &mz, 1);
        if (kind != 2 || weapon() == 0x0D)
            slide_clear();
        else {
            vel_get(g.raw_extra + EX_SLIDE, &sx, &sy, &sz);
            sx = (int16_t)(sx * 15 / 16);
            sy = (int16_t)(sy * 15 / 16);
            vel_set(g.raw_extra + EX_SLIDE, sx, sy, sz);
            vel_add(both, sx, sy, sz);
            vel_step(g.raw_extra + EX_SLIDE, &sx, &sy, &sz, 1);
            if (sx == 0 && sy == 0)
                slide_clear();
            else
                vel_step(both, &mx, &my, &mz, 1);
        }
    }
    nx = (int16_t)(mx + o->x);
    ny = (int16_t)(my + o->y);
    clamp_area(&nx, &ny);
    if (nx != o->x || ny != o->y) {
        o->flags |= OF_MOVED;
        o->x = (int16_t)nx;
        o->y = (int16_t)ny;
        occ = cell_occ(c, r);
        if (occ >= 0x10 && occ < 0x18)
            cell_hordling_dies(c, r, g_chauncey);
        else if (kind == 3 && weapon() != 0x0D) {
            set_ex16(EX_HURT, ex16(EX_HURT) + 1);
            life_apply();
            if (o->life == 0)
                chauncey_die(o);
        }
    }
    return dir;
}

void chauncey_think(Obj *o)
{
    unsigned cur, facing, ret, terrain, n;
    int dx, dy;
    if (ex16(EX_ITEMTIME)) {
        set_ex16(EX_ITEMTIME, ex16(EX_ITEMTIME) - 1);
        if (ex16(EX_ITEMTIME) == 0) {
            set_ex16(EX_SWINGS, 0);
            g.raw[ST_WEAPON] &= 0xF0;
        }
    }
    if (ex16(EX_SPEEDUP)) set_ex16(EX_SPEEDUP, ex16(EX_SPEEDUP) - 1);
    if (ex16(EX_TIME3)) set_ex16(EX_TIME3, ex16(EX_TIME3) - 1);
    if (ex16(EX_TIME4)) set_ex16(EX_TIME4, ex16(EX_TIME4) - 1);
    cur = PART_FRAME(o->part[1]);
    facing = facing_of(o);
    if (o->think == 0x14 || weapon() == 0x0D) {
        /* item 0x0D: the whirl (think 0x14). Steered straight by the input; part 2 turns
           (+ sound 13 each round) and part 1 plays the swing; when the item runs out the
           swing ends (think 1) and Chauncey gets dizzy unless he stands in water (2), on
           land 4 only in the second season */
        dx = (int8_t)(g_input & 0xFF);
        dy = (int8_t)((g_input >> 8) & 0xFF);
        if (o->think == 0x14) {
            uint32_t keep = g.flags & 0x80;
            if (weapon() == 0) {
                o->flags |= OF_PERIOD;
                dx = dy = 0;
                set_parts(o, 4, 0, 0);
            } else {
                n = (PART_FRAME(o->part[2]) + 1) & 0xFFFF;
                if (n == 8)
                    n = 0;
                if (n == 0)
                    snd_queue(snd(g_snd_game, 0x0D), 0, 0, 3);  /* 0x12CDD */
                set_parts(o, 4, part_with_frame(o->part[2], n), 0);
            }
            chauncey_swing(o);
            g.flags = (g.flags & ~0x80u) | keep;
        } else {
            o->think = 0x14;
            set_parts(o, 6, part_with_frame(o->part[1], facing + 0x58),
                      part_with_frame(SET_CHAUNCEY + 4, facing));
            vel_clear(o->vel);
        }
        move(o, dx, dy, facing, &terrain);
        if (o->think == 1 && (terrain != 2 || (g.land == 4 && (g.season & 3) != 1))) {
            obj_set_period(o, 0x28);
            obj_set_timer(o, 10);
            o->think = 0x11;
            o->after = 0;
            snd_queue(snd(g_snd_game, 9), 0, 0, 2);     /* 0x12E1A */
            obj_set_period(o, 0x50);
            set_parts(o, 2, part_with_frame(o->part[1], 0x80), 0);
        }
        return;
    }
    if (o->think == 0x10) {
        o->think = 1;
        slide_clear();
        dx = dy = 0;
    } else if (g.flags & 0x1001) {
        dx = dy = 0;
    } else {
        dx = (int8_t)(g_input & 0xFF);
        dy = (int8_t)((g_input >> 8) & 0xFF);
    }
    ret = move(o, dx, dy, facing, &terrain);
    if (o->life == 0) {
        set_parts(o, 2, part_with_frame(o->part[1], 0x80), 0);
        return;
    }
    if (ret < 8) {                      /* walking */
        if (cur < 8 || cur >= 0x58)
            n = ret * 10 + 8;
        else {
            unsigned ph;
            n = cur + 1;
            ph = (n - 8) % 10;
            if (ph == 0)
                n -= 10;
            /* 0x12F6D: phases 1 and 6 on thorns (3) hurt */
            if ((ph == 1 || ph == 6) && !((g.land == 2 || g.land == 3) && terrain == 6) &&
                terrain == 3)
                snd_queue(snd(g_snd_game, 2), 0, 0, 3);
        }
    } else {
        n = facing;
        ret -= 8;
        if (ret != 8) {
            unsigned b = (ret - facing) & 7;
            if (b) {
                n = ((b < 4 ? facing + 1 : facing - 1) & 7) * 10 + 8;
            }
        }
    }
    if (o->after == 0) {                /* swimming */
        n = cur;
        if (o->flags & OF_TIMER) {
            n = cur + 1;
            if (n < 0xB3 || n >= 0xC1)
                n = 0xB3;
        }
    } else if (ex16(EX_SWINGS) && weapon() == 0x0B && n >= 8 && n < 0x58) {
        n = (n - 8) / 10;
    }
    if (n != cur || (g.flags & 1))
        set_parts(o, 3, part_next(o->part[0]), part_with_frame(o->part[1], n));
}

void chauncey_swing(Obj *o)
{
    unsigned n;
    g.flags |= 0x80;
    if (rd_le16(g.raw_extra + EX_SLIDE) < VEL_STOP) {
        unsigned t;
        move(o, 0, 0, 0, &t);
    }
    n = PART_FRAME(o->part[1]) + 1;
    if (n == 0x60)
        n -= 8;
    if (o->flags & OF_PERIOD) {
        if (o->think != 0x14 && ex16(EX_SWINGS) >= 0x14 && rnd() % 100 <= ex16(EX_SWINGS)) {
            obj_set_period(o, 0x28);
            obj_set_timer(o, 10);
            o->think = 0x11;
            o->after = 0;
            snd_queue(snd(g_snd_game, 9), 0, 0, 2);     /* 0x12B58 */
            n = 0x80;
        } else {
            n -= 0x58;
            obj_set_period(o, 0);
            o->think = 1;
        }
    }
    set_parts(o, 3, part_next(o->part[0]), part_with_frame(o->part[1], n));
}

/* think 0x11 (0x12388): dizzy, the stars turn (frames 0x80..0x87) until the period */
void chauncey_dizzy(Obj *o)
{
    unsigned n = PART_FRAME(o->part[1]);
    g.flags |= 0x80;
    if (ex16(EX_SWINGS))
        set_ex16(EX_SWINGS, ex16(EX_SWINGS) - 1);
    if (o->flags & OF_PERIOD) {
        o->flags |= OF_TIMER;
        obj_set_period(o, 0);
        obj_set_timer(o, 0);
        vel_clear(o->vel);
        n = 4;
        o->think = o->life ? 1 : 0;
    } else if (o->flags & OF_TIMER) {
        n = (n + 1) & 0xFFFF;
        if (n == 0x88)
            n = 0x80;
    }
    set_parts(o, 3, part_next(o->part[0]), part_with_frame(o->part[1], n));
}

/* floor of the square root (0x37194, bit by bit) */
static unsigned lure_isqrt(uint32_t n)
{
    uint32_t r = 0, b = 1u << 30;
    while (b > n)
        b >>= 2;
    while (b) {
        if (n >= r + b) {
            n -= r + b;
            r = (r >> 1) + b;
        } else
            r >>= 1;
        b >>= 2;
    }
    return (unsigned)r;
}

static int cos_q(unsigned i) { return vel_cos(i & 0x3F) * 16 >> 14; }   /* radius 16 */

/* 0x236B0: an object of the projectile set 2 (kind 0xF, after 0x14, flags 0x10D0) at
   `src`. With life 600 it is item 8's light: frame 0, up to 16 off it in a random
   direction, at two thirds of its height (+3, -0..6). Otherwise a spark: frame 6 or 12,
   flying off at -0x80..0x80 each way. */
void lure_new(const Obj *src, int life)
{
    int k = obj_alloc();
    Obj *o;
    unsigned f = 0;
    if (k < 0)
        return;
    o = &g_obj[k];
    o->nparts = 2;
    o->flags = 0x10D0 | 8;
    o->life = (int16_t)life;
    o->z = src->z;
    if (life == 600) {
        unsigned b = rnd() & 0xFF;
        o->x = (int16_t)(src->x + cos_q((b & 0x3F) + 0x10));
        o->y = (int16_t)(cos_q(b & 0x3F) + src->y);
        o->z = (int16_t)(o->z + (src->height * 2 / 3 + 3) - (int)(rnd() % 7));
    } else {
        uint32_t r1, r2;
        o->x = src->x;
        o->y = src->y;
        f = (rnd() & 1) * 6 + 6;
        r1 = rnd();
        r2 = rnd();
        vel_set(o->vel, (int16_t)((1 - (int)(r2 % 3)) * 0x80), (int16_t)((1 - (int)(r1 % 3)) * 0x80), 0);
    }
    o->part[1] = part_with_frame(g_anim_proj + 2, f);
    o->after = 0x14;
    o->kind = 0x0F;
    obj_link(k, OBJ_NONE);
}

/* after 0x14 (0x23818). Sparks (frames 6.. / 12..) cycle their 6 frames. The light marks
   the point the hordlings run to (0x6BAB6) and flies to a spot 16 from Chauncey on the
   side away from where it is, carried along with his own movement (at most 0x500), or
   straight at 0x500 towards him when it is further than 24; its height follows him one
   time in ten. Each period (2..5 steps) it flickers (frames 1..5, + a random sound),
   throws a spark and keeps its life up to the item's time (0x6BAC6). */
void lure_after(Obj *o)
{
    const Obj *ch = &g_obj[g_chauncey];
    unsigned f = PART_FRAME(o->part[1]);
    int tz, dx, dy;
    if (f >= 6) {
        unsigned n = (f + 1) & 0xFFFF;
        if ((int)(n - 6) % 6 == 0)
            n -= 6;
        obj_set_parts(o, 2, part_with_frame(o->part[1], n), 0);
        return;
    }
    wr_le16(g.raw + 0x2B7E, (uint16_t)o->x);
    wr_le16(g.raw + 0x2B80, (uint16_t)o->y);
    if (rnd() % 10 == 0)
        tz = (int16_t)(ch->z + ch->height * 2 / 3 + 3 - (int)(rnd() % 7));
    else
        tz = o->z;
    if ((o->flags & OF_PERIOD) || o->period == 0) {
        static const uint16_t pitch[17] = {         /* 0x22DD4 */
            5279, 5593, 5926, 6279, 6653, 7046, 7457, 7901, 8363,
            8860, 9395, 9943, 10559, 11186, 11852, 12559, 13306 };
        snd_queue(snd(g_snd_game, 0x12), 0, pitch[rnd() % 17], 2);
        obj_set_parts(o, 2, part_with_frame(o->part[1], rnd() % 5 + 1), 0);
        obj_set_period(o, (rnd() & 3) + 2);
        lure_new(o, 6);
        if ((uint16_t)o->life < ex16(EX_TIME3))
            o->life = (int16_t)ex16(EX_TIME3);
    } else if (f != 0)
        obj_set_parts(o, 2, part_with_frame(o->part[1], 0), 0);
    dx = (int16_t)(ch->x - o->x);
    dy = (int16_t)(ch->y - o->y);
    if (dx * dx + dy * dy > 0x240) {
        unsigned a = vel_angle(dx, dy);
        vel_set(o->vel, (int16_t)(vel_cos((a + 0x10) & 0x3F) * 0x500 >> 14),
                (int16_t)(vel_cos(a & 0x3F) * 0x500 >> 14), (int16_t)((tz - o->z) << 7));
    } else {
        unsigned b = (vel_angle((int16_t)-dx, (int16_t)-dy) + 4) & 0x3F;
        int tx = (int16_t)(ch->x + cos_q(b + 0x10)), ty = (int16_t)(ch->y + cos_q(b));
        int vx, vy, vz;
        int32_t s;
        vel_get(ch->vel, &vx, &vy, &vz);
        s = vx * vx + vy * vy;
        if (s > 0x190000) {
            int r = (int)(lure_isqrt((uint32_t)s) & 0xFFFF);
            vx = (int16_t)(vx * 0x500 / r);
            vy = (int16_t)(vy * 0x500 / r);
        }
        vel_set(o->vel, (int16_t)(((tx - o->x) << 7) + vx), (int16_t)(((ty - o->y) << 7) + vy),
                (int16_t)(((tz - o->z) << 7) + vz));
    }
}

/* ---- item 12: the flyer that bombs the hordlings (0x2F218, after 0x16) ---- */

/* 0x2ED10: the nearest hordling within 150 of Chauncey (kinds 0x10..0x17, not dying, not
   swimming); *at = where it is, *ahead = where it will be in 16 steps */
static int flyer_target(int16_t at[2], int16_t ahead[2])
{
    const Obj *ch = &g_obj[g_chauncey];
    int k = g_chauncey, best = OBJ_NONE;
    uint32_t bd = 0xFFFFFFFFu;
    do {
        k = g_obj[k].up;
        if (k == OBJ_NONE) {
            k = g_obj_head;
            break;
        }
    } while ((int)g_obj[k].y - g_obj[k].z - ch->y < 0x97);
    while (k != OBJ_NONE) {
        const Obj *p = &g_obj[k];
        int dy = (int16_t)(p->y - ch->y);
        if (p->kind > 0x0F && p->kind < 0x18 && !(p->flags & 0xC0) && p->think != 9) {
            int dx = (int16_t)(p->x - ch->x);
            uint32_t d = (uint32_t)(dy * dy + dx * dx);
            if (d < 0x57E5 && d < bd) {
                bd = d;
                best = k;
            }
        }
        k = p->down;
        if (k == OBJ_NONE || (int16_t)(dy - p->z) <= -0x97)
            break;
    }
    if (best == OBJ_NONE)
        return 0;
    {
        const Obj *t = &g_obj[best];
        at[0] = ahead[0] = t->x;
        at[1] = ahead[1] = t->y;
        if (t->x != t->px || t->y != t->py) {
            uint8_t v[20];
            int sx, sy, sz;
            memcpy(v, t->vel, 20);
            vel_step(v, &sx, &sy, &sz, 16);
            ahead[0] = (int16_t)(ahead[0] + sx);
            ahead[1] = (int16_t)(ahead[1] + sy);
        }
    }
    return 1;
}

/* 0x2EE28: a pass over the target along its way (a random diagonal when it stands):
   from 100 / 200 before it to 150 / 300 after it, always downwards on the screen; the
   flyer starts one pass length further back and flies at 1/16 of the pass a step, with
   17 bombs to drop (raw 0x17 = 0x90) */
static int flyer_pass(Obj *o)
{
    int16_t at[2], ahead[2], end[2];
    unsigned a;
    int sy, sx, dx, dy;
    if (!flyer_target(at, ahead))
        return 0;
    if (ahead[0] == at[0] && ahead[1] == at[1])
        a = ((rnd() & 7) | 1) << 3;
    else
        a = vel_angle((int16_t)(ahead[0] - at[0]), (int16_t)(ahead[1] - at[1]));
    sy = (int16_t)(vel_cos(a & 0x3F) * 200 >> 14);
    sx = (int16_t)(vel_cos((a + 0x10) & 0x3F) * 100 >> 14);
    o->x = (int16_t)(at[0] - sx);
    o->y = (int16_t)(at[1] - sy);
    end[0] = (int16_t)(sx * 3 / 2 + at[0]);
    end[1] = (int16_t)(sy * 3 / 2 + at[1]);
    if (end[1] < o->y) {
        int16_t t0 = o->x, t1 = o->y;
        o->x = end[0];
        o->y = end[1];
        end[0] = t0;
        end[1] = t1;
    }
    dx = (int16_t)(end[0] - o->x);
    dy = (int16_t)(end[1] - o->y);
    o->x = (int16_t)(o->x - dx);
    o->y = (int16_t)(o->y - dy);
    vel_set(o->vel, (int16_t)(dx * 0x80 / 16), (int16_t)(dy * 0x80 / 16), 0);
    o->raw[0x17] = 0x90;
    return 1;
}

/* 0x2EF68: a bomb from the flyer: frames of projectile set 3 counted down by raw 0x17
   (16 first, then 15..0), falling from 300 with the flyer's movement; collide 6 */
static void flyer_bomb(Obj *o)
{
    const Obj *ch = &g_obj[g_chauncey];
    int k = obj_alloc();
    Obj *b;
    unsigned r;
    int vx, vy, vz;
    if (k < 0)
        return;
    b = &g_obj[k];
    b->nparts = 2;
    b->flags = 0x1890 | 8;
    b->life = 1;
    b->shape = part_prev(ch->shape);
    b->part[1] = part_with_frame(g_anim_proj + 3, o->raw[0x17] & 0x1F);
    r = o->raw[0x17];
    o->raw[0x17] = (uint8_t)(r - 1);
    if ((r & 0x1F) == 0)
        o->raw[0x17] = 0;
    b->after = 0x16;
    b->coll = 6;
    b->kind = 0x0F;
    obj_set_timer(b, 0x14);
    b->x = o->x;
    b->y = o->y;
    b->z = 300;
    b->life = 0x11;
    vel_get(o->vel, &vx, &vy, &vz);
    vel_set(b->vel, vx, vy, (int16_t)(300 * -0x80 / 16));
    obj_link(k, OBJ_NONE);
}

/* 0x2F218: the flyer, an unseen object (kind 0xF, flags 0x3890, life 400, after 0x16,
   period 1; + sound 25) */
void flyer_new(void)
{
    int k = obj_alloc();
    Obj *o;
    if (k < 0)
        return;
    o = &g_obj[k];
    o->nparts = 2;
    o->flags = 0x3890 | 8;
    o->life = 400;
    o->after = 0x16;
    o->coll = 0;
    o->kind = 0x0F;
    obj_set_period(o, 1);
    obj_link(k, OBJ_NONE);
    obj_resort(k, 0);
    snd_queue(snd(g_snd_game, 0x19), 0, 0, 2);
}

/* after 0x16 (0x2F054). The flyer (flag 0x2000) lives as long as the item (0x6BAC6+2);
   each period it looks for a pass (none: try the next step; found: next in 24 steps, +
   sound 26), and while it has bombs it drops one a step. A bomb that hits something
   (flag 0x400) or comes down bursts (frames 16..23, no more collisions): on snow of land
   4 the cell becomes grass, a field (7..9) loses its crop; one that runs out of life in
   the air just stops colliding. */
void flyer_after(Obj *o)
{
    unsigned f;
    int hit;
    if (o->flags & 0x2000) {
        o->life = (int16_t)ex16(EX_TIME4);
        if (o->flags & OF_PERIOD)
            o->raw[0x17] |= 0x40;
        if (!(o->raw[0x17] & 0x80) && (o->raw[0x17] & 0x40)) {
            if (!flyer_pass(o)) {
                obj_set_period(o, 1);
                return;
            }
            obj_set_period(o, 0x18);
            snd_queue(snd(g_snd_game, 0x1A), 0, 0, 2);
        }
        if (o->raw[0x17] & 0x80)
            flyer_bomb(o);
        return;
    }
    f = PART_FRAME(o->part[1]);
    hit = (o->flags & 0x400) || (o->z <= 0 && f < 0x10);
    if (hit || o->life == 0) {
        o->flags |= 0x40;
        if (!hit)
            return;
        if (o->z < 1 && f < 0x10) {
            int c, r;
            unsigned t;
            world_to_cell(o->x, o->y >> 1, &c, &r);
            t = c >= -2 && c < MAP_W + 2 && r >= -2 && r < MAP_H + 2 ? g.map[r + 2][c + 2] & 0x0F : 0;
            if (t == 6) {
                if (g.land == 4)
                    terrain_set(c, r, 0);
            } else if (t > 6 && t < 10 && (g.occ[r + 2][c + 2] & 0x3F)) {
                int k = object_at_cell(c, r, (int)(o - g_obj), g.occ[r + 2][c + 2] & 0x3F);
                if (k != OBJ_NONE) {
                    object_destroyed(&g_obj[k]);
                    g_obj[k].kind = 0;
                    g_obj[k].after = 0;
                    g_obj[k].death = 0;
                }
            }
        }
        o->life = 2;
        vel_clear(o->vel);
        obj_set_parts(o, 2, part_with_frame(o->part[1], 0x10), 0);
        return;
    }
    if (f < 0x10 || f + 1 == 0x18)
        return;
    o->life++;
    obj_set_parts(o, 2, part_with_frame(o->part[1], f + 1), 0);
}

/* 0x11AE0. Made with NULL: frames of Chauncey's set 8, life = their count (counting
   down, flag 0x80), on him and linked below him, after 0x1A (+ sound 15). As its after
   handler it follows him, plays its frames once and goes at once when he is no longer
   walking (think 1). */
void heal_glow(Obj *o)
{
    const Obj *ch = g_chauncey >= 0 ? &g_obj[g_chauncey] : 0;
    uint32_t p;
    if (!ch)
        return;
    if (!o) {
        int k = obj_alloc();
        Obj *e;
        if (k < 0)
            return;
        e = &g_obj[k];
        e->nparts = 2;
        e->raw_len = 0x34;
        e->flags = 0x200 | 0x1D0 | 8;
        e->part[1] = part_with_frame(SET_CHAUNCEY + 8, 0);
        e->after = 0x1A;
        e->life = (int16_t)anim_count(PART_SET(e->part[1]));
        e->x = ch->x;
        e->y = ch->y;
        obj_link_after(k, g_chauncey);
        snd_queue(snd(g_snd_game, 15), 0, 0, 2);
        return;
    }
    if (o->flags & 8)
        return;
    if (ch->think != 1)
        o->life = 0;
    o->flags |= OF_MOVED;
    o->x = ch->x;
    o->y = ch->y;
    p = part_next(o->part[1]);
    if (PART_FRAME(p) != 0)
        obj_set_parts(o, 2, p, 0);
}

void chauncey_after(Obj *o)
{
    unsigned button = (g_input >> 16) & 8;
    if (g.raw[ST_WEAPON] & 0x80) {
        if (!button)
            g.raw[ST_WEAPON] &= 0x7F;
    } else if (button && !(g.prev_flags & 0x800) && !(g.flags & 0x1001) && (g.flags & 0x80)) {
        if (weapon() == 0) {
            set_ex16(EX_SWINGS, ex16(EX_SWINGS) + 10);
            vel_clear(o->vel);
            obj_set_period(o, 8);
            o->think = 0x0F;
            o->after = 0;
            sword_spawn();              /* 0x23024: hit shape + swing sound */
            set_parts(o, 2, part_with_frame(o->part[1], facing_of(o) + 0x58), 0);
            return;
        }
        if (weapon() == 0x0B) {
            shot_new();
            set_ex16(EX_SWINGS, 2);
        }
    }
    if (ex16(EX_SWINGS))
        set_ex16(EX_SWINGS, ex16(EX_SWINGS) - 1);
    if (weapon() == 0x0D)
        whirl_hit();
    if (ex16(EX_SPEEDUP) && (o->x != o->px || o->y != o->py))
        speed_trail();
}

/* 0x122C4, think 0x13: the teleport arrival frames 0xAB..0xB2 of part 1, then standing
   (frame 4) and think 1 */
void chauncey_teleport(Obj *o)
{
    unsigned f = (PART_FRAME(o->part[1]) + 1) & 0xFFFF;
    if (f == 0xB3) {
        f = 4;
        o->think = 1;
    }
    set_parts(o, 3, part_next(o->part[0]), part_with_frame(o->part[1], f));
}

/* 0x121C0: Chauncey hit from direction `angle` (0..63) with `dmg` */
static void chauncey_hurt(unsigned angle, unsigned dmg, uint32_t sid)
{
    Obj *ch = &g_obj[g_chauncey];
    unsigned d;
    if (weapon() == 0x0D)
        return;
    set_ex16(EX_HURT, ex16(EX_HURT) + dmg);
    if (ch->think == 0x10)
        return;
    ch->z = 0;
    d = dmg / 10;
    if (d == 0)
        d = 1;
    else if (d > 4)
        d = 4;
    vel_dir(ch->vel, (int16_t)(d << 10), (((angle & 0xFFFF) + 4) >> 3) & 0xFFFF);
    if (d == 1)
        obj_set_period(ch, 1);
    else {
        obj_set_period(ch, d >> 1);
        vel_add(ch->vel, 0, 0, (int16_t)(d << 10));
    }
    ch->think = 0x10;
    ch->after = 0;
    obj_set_timer(ch, 0);
    set_ex16(EX_SWINGS, 0);
    snd_queue(sid, snd(g_snd_game, 9), 0, 3);          /* not over the dizzy sound */
}

/* 0x7ECFC: where Chauncey bumped into something (after handler 0x0C uses it) */
int16_t g_bump_x, g_bump_y;

/* after handler 0x0C (0x13634): Chauncey bumped into something standing; he is put at
   the place of the bump and pushed out of it from the direction of his move, unless
   that finds more than one object (then he stays); then the normal after handler. */
void chauncey_bump_after(Obj *o)
{
    int vx, vy, vz, dx, dy, n;
    int16_t ox = o->x, oy = o->y;
    vel_step(o->vel, &vx, &vy, &vz, 1);
    dx = (int16_t)((((int16_t)vx >> 1) + o->x - g_bump_x) * 4);
    dy = (int16_t)((int16_t)((((int16_t)vy >> 1) + o->y - g_bump_y) * 4) >> 1);
    o->x = g_bump_x;
    o->y = g_bump_y;
    n = obj_push_apart((int)(o - g_obj), dx, dy, 0);
    if ((uint16_t)n > 1) {
        o->x = ox;
        o->y = oy;
    }
    o->after = 1;
    chauncey_after(o);
}

/* collide handler 1 (0x136D0) */
void chauncey_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob)
{
    static const uint8_t *dmg_tab;      /* 0x11A8C: damage per hordling type */
    if (other->kind == 0x1C) {          /* a coin */
        snd_queue(snd(SND_UI, 6), 0, 0, 2);
        money_add(other->life);
        other->life = 0;
        return;
    }
    if (other->kind == 1 || other->kind == 7 || other->kind == 0x1A ||
        (other->think == 0x0E && (other->flags & 0x200)) || other->think == 3 ||
        ((other->flags & OF_LIFEDOWN) && other->coll == 0) ||
        (other->coll >= 5 && other->coll <= 7 && (self->flags & 0x1000)))
        return;
    if (weapon() == 0x0D ||
        ((other->kind < 0x10 || other->kind > 0x17 || (other->flags & 0x2000)) &&
         (other->coll < 5 || other->coll > 7)) ||
        self->think == 0x13) {
        if (t > 1 && (self->flags & OF_MOVED) && !(other->flags & OF_MOVED) &&
            (self->think == 1 || self->think == 0x14) && self->after == 1 &&
            sb->x == self->px && sb->y == (int16_t)(self->py >> 1)) {
            g_bump_x = other->x;
            g_bump_y = other->y;
            self->after = 0x0C;
        }
    } else {
        unsigned dmg;
        int steal;
        if (other->coll == 6)
            dmg = 10;
        else if (other->coll == 7 || other->coll == 5)
            dmg = 5;
        else {
            if (!dmg_tab)
                dmg_tab = exe_data(0x11A8C, 16);
            dmg = dmg_tab ? rd_le16(dmg_tab + 2 * ((other->kind - 0x10) & 7)) : 0;
        }
        hit_spark(other, ob, self, sb);
        steal = other->kind == 0x14 && !(other->flags & OF_LIFEDOWN) && g.money != 0;
        if (steal)
            money_add(g.money < 10 ? -(int32_t)g.money : -10);
        chauncey_hurt(vel_angle((int16_t)(sb->x - ob->x), (int16_t)((sb->y - ob->y) * 2)), dmg,
                      steal ? snd(snd_mod_bank(4), 0) : snd(g_snd_game, 2));
    }
    if (t > 1)
        self->flags |= OF_ACCEPT;
}

/* 0x130C8 with an object: a heart rising from it (after handler 0x0D) */
void heart_spawn(const Obj *from)
{
    int k = obj_alloc();
    Obj *h;
    uint32_t p;
    if (k < 0)
        return;
    h = &g_obj[k];
    h->nparts = 2;
    h->flags = 0x20C8;
    p = part_with_frame(SET_CHAUNCEY + 3, 0);
    h->part[1] = p;
    h->after = 0x0D;
    h->life = (int16_t)(anim_count(PART_SET(p)) * 2);
    if (!(g.flags & 0x40)) {
        h->life = (int16_t)(h->life + (rnd() & 3));
        h->z = (int16_t)((unsigned)from->height * 2 / 3 + from->z);
    }
    h->x = from->x;
    h->y = from->y;
    obj_link_after(k, g_obj_cur);
    if (g_obj_cur == OBJ_NONE)
        obj_resort(k, 0);
    else
        h->flags |= OF_MOVED;
}

/* 0x130C8(0): takes the damage collected in 0x6BACA from Chauncey's life, a heart for
   every 5 lost */
static void life_apply(void)
{
    Obj *ch = &g_obj[g_chauncey];
    unsigned hurt = ex16(EX_HURT), before = (uint16_t)ch->life, n;
    if (g.flags & 0x20000000u)
        hurt = 0;
    if (hurt >= before)
        hurt = before;
    ch->life = (int16_t)(before - hurt);
    set_ex16(EX_HURT, 0);
    n = (before / 5 - (uint16_t)ch->life / 5) & 0xFFFF;
    while (n--)
        heart_spawn(ch);
}

/* Chauncey loses his last life (0x12A3D, 0x13338): think 0x11 */
static void chauncey_die(Obj *o)
{
    vel_clear(o->vel);
    o->coll = 0;
    o->after = 0;
    o->death = 3;
    obj_set_period(o, 0x28);
    obj_set_timer(o, 10);
    o->think = 0x11;
    snd_queue(snd(g_snd_game, 9), 0, 0, 2);
}

/* after handler 0x0D (0x11ED4): the heart's frames, then it flies off */
void heart_after(Obj *o)
{
    unsigned n2 = (unsigned)anim_count(PART_SET(o->part[1])) * 2 & 0xFFFF;
    if ((uint16_t)o->life < n2) {
        if (!(o->life & 1))
            set_parts(o, 2, part_next(o->part[1]), 0);
        else if (o->life == 3 && !(g.flags & 0x40))
            snd_queue(snd(g_snd_game, 0x11), 0, 0, 2);
    } else if ((uint16_t)o->life == n2) {
        o->flags &= (uint16_t)~0x2000;
        o->flags |= OF_MOVED;
        if (!(g.flags & 0x40)) {
            o->x = g_obj[g_chauncey].x;
            o->y = g_obj[g_chauncey].y;
        }
        vel_set(o->vel, (int16_t)(((int)(rnd() & 1) * 2 - 1) * 0x180), 0, 0x300);
    }
}

/* think 0x10 (0x13220): thrown back after a hit; the frames 0x60.. (4 per direction)
   bounce once, then the damage is taken */
void chauncey_hurt_think(Obj *o)
{
    unsigned cur, want;
    int mx, my, mz, nx, ny;
    g.flags |= 0x80;
    cur = PART_FRAME(o->part[1]);
    want = cur;
    if (cur < 0x60 || cur >= 0x80) {
        o->flags &= (uint16_t)~0x1000;
        want = (((((unsigned)rd_le16(o->vel) + 0x20) & 0x3F) + 4) >> 3) * 4 + 0x60;
    } else if (o->flags & OF_PERIOD) {
        unsigned i;
        want = (cur + 1) & 0xFFFF;
        i = (want - 0x60) % 4;
        if (i == 2) {
            int dx, dy, dz;
            vel_get(o->vel, &dx, &dy, &dz);
            vel_set(o->vel, dx, dy, (int16_t)-dz);
        } else if (i == 0) {
            set_parts(o, 3, part_next(o->part[0]), part_with_frame(o->part[1], (want - 0x61) / 4));
            o->z = 0;
            obj_set_period(o, 0);
            life_apply();
            if (o->life != 0) {
                chauncey_think(o);
                return;
            }
            chauncey_die(o);
            want = 0x80;
        }
    }
    if (want != cur)
        set_parts(o, 3, part_next(o->part[0]), part_with_frame(o->part[1], want));
    vel_step(o->vel, &mx, &my, &mz, 1);
    nx = (int16_t)(mx + o->x);
    ny = (int16_t)(my + o->y);
    o->z = (int16_t)(o->z + mz);
    clamp_area(&nx, &ny);
    o->x = (int16_t)nx;
    o->y = (int16_t)ny;
    o->flags |= OF_MOVED;
}

/* death 3 (0x11FC4): when the dizzy turn after the last life is over (think 0), one of
   two death animations of 18 frames (from 0x88 or 0x9A) runs; at its end g_state gets
   0x400 and land_run is left (the original then shows the FAILDEAD video). */
void chauncey_death(Obj *o)
{
    unsigned n;
    o->flags &= (uint16_t)~OF_DYING;
    if (o->think)
        return;
    n = (PART_FRAME(o->part[1]) + 1) & 0xFFFF;
    if (n >= 0x89 && (n - 0x88) % 0x12 == 0) {
        g.flags |= 0x400;
        return;
    }
    g.flags |= 0x80;
    if (n < 0x88) {
        uint32_t s9 = snd(g_snd_game, 9);
        n = (rnd() & 1) * 0x12 + 0x88;
        snd_queue(snd(g_snd_game, 0x0E), s9, 0, 3);     /* in place of the dizzy sound */
    }
    obj_set_parts(o, 2, part_with_frame(o->part[1], n), 0);
}
