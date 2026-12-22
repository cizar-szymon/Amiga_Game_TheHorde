/* Villagers of the placement view (module 0x26824, think 10 = 0x265D0).

   Between the seasons, while the player places items, villagers now and then come out
   around the middle of the view (where the hidden Chauncey stands): a walker on a path
   cell, or a farmer on a field cell. The byte 0x6BB19 (raw_extra 0x5D, the count of
   buildings during a fight) counts them here: low nibble walkers, high nibble farmers,
   at most one of each. A villager that gets too far from the middle of the view stops
   having its life renewed and disappears. Think 10 also drives the ruins outside the
   placement view (8 frames on the timer). */
#include "villager.h"
#include "game.h"
#include "object.h"
#include "anim.h"
#include "vel.h"
#include "world.h"
#include "rnd.h"
#include "le.h"
#include "collide.h"
#include "hordling.h"

#include <string.h>

#define VILL_COUNT (g.raw_extra[0x5D])     /* 0x6BB19 */

static int on_map(int c, int r) { return c >= -2 && c < MAPA_W - 2 && r >= -2 && r < MAPA_H - 2; }
static unsigned terrain(int c, int r) { return g.map[r + 2][c + 2] & 0x0F; }
static unsigned edges(int c, int r) { return g.map[r + 2][c + 2] >> 8; }

/* 0x26988: cell (c, r) has terrain `kind` and no villager stands on the object
   registered there (same position, kind 0x0C, searched both ways along the list) */
static int spot_free(int c, int r, unsigned kind)
{
    int k, p, y, x;
    if (!on_map(c, r) || terrain(c, r) != kind)
        return 0;
    k = (g.occ[r + 2][c + 2] & 0x3F) ?
        object_at_cell(c, r, OBJ_NONE, g.occ[r + 2][c + 2] & 0x3Fu) : OBJ_NONE;      /* 0x191FC */
    if (k == OBJ_NONE)
        return 1;
    x = g_obj[k].x;
    y = g_obj[k].y;
    for (p = g_obj[k].down; p != OBJ_NONE && g_obj[p].y == y; p = g_obj[p].down)
        if (g_obj[p].kind == 0x0C && g_obj[p].x == x)
            return 0;
    for (p = g_obj[k].up; p != OBJ_NONE && g_obj[p].y == y; p = g_obj[p].up)
        if (g_obj[p].kind == 0x0C && g_obj[p].x == x)
            return 0;
    return 1;
}

/* 0x26A24: a new object on a random free cell of terrain `kind` on the square ring 6
   (else 7) cells around Chauncey's cell; OBJ_NONE when there is none */
static int spot_new(unsigned kind)
{
    int16_t list[48][2];
    int n = 0, rad = 6, cc, cr, i, k;
    world_to_cell(g_obj[g_chauncey].x, g_obj[g_chauncey].y >> 1, &cc, &cr);
    for (;;) {
        for (i = 0; i < 12; i++) {
            int a = cc - 6 + i, b = cr - 6 + i;
            if (spot_free(cc - rad, b, kind)) { list[n][0] = (int16_t)(cc - rad); list[n++][1] = (int16_t)b; }
            if (spot_free(cc + rad, b, kind)) { list[n][0] = (int16_t)(cc + rad); list[n++][1] = (int16_t)b; }
            if (spot_free(a, cr - rad, kind)) { list[n][0] = (int16_t)a; list[n++][1] = (int16_t)(cr - rad); }
            if (spot_free(a, cr + rad, kind)) { list[n][0] = (int16_t)a; list[n++][1] = (int16_t)(cr + rad); }
        }
        if (n)
            break;
        if (rad != 6)
            return OBJ_NONE;
        rad = 7;
    }
    k = obj_alloc();
    if (k >= 0) {
        unsigned i2 = rnd() % (unsigned)n;
        Obj *o = &g_obj[k];
        o->nparts = 2;
        o->x = (int16_t)(list[i2][0] << 5);
        o->y = (int16_t)(((list[i2][1] * 2) + (list[i2][0] & 1)) * 32);
    }
    return k;
}

/* 0x26BA8: now and then in the placement view (1 in 200 per pass, not on the map) */
void villager_new(void)
{
    unsigned timer = 0x14, frame;
    int k;
    Obj *o;
    if (g.flags & 1)
        return;
    if (!(rnd() & 1)) {
        if (VILL_COUNT >> 4)
            return;
        k = spot_new((rnd() & 3) + 7);          /* a farmer on a field */
        if (k == OBJ_NONE)
            return;
        VILL_COUNT = (uint8_t)((VILL_COUNT & 0x0F) | ((((VILL_COUNT >> 4) + 1) << 4) & 0xF0));
        g_obj[k].flags = 0x0A88;
        if (g.land == 2)
            timer = 10;
    } else {
        if (VILL_COUNT & 0x0F)
            return;
        k = spot_new(1);                        /* a walker on a path */
        if (k == OBJ_NONE)
            return;
        VILL_COUNT = (uint8_t)((VILL_COUNT & 0xF0) | (((VILL_COUNT & 0x0F) + 1) & 0x0F));
        g_obj[k].flags = 0x0888;
    }
    o = &g_obj[k];
    obj_set_timer(o, timer);
    o->flags |= 0x40;                           /* no collisions */
    o->life = 2;
    if (o->flags & 0x200)
        frame = (rnd() & 3) * 16 + 0x50;
    else
        frame = (rnd() & 3) * 20;
    o->part[1] = part_with_frame(part_with_frame(g_anim_vill, 0), frame);
    o->shape = part_prev(part_with_frame(g_anim_vill + 1, 0));
    o->kind = 0x0C;
    o->think = 10;
    obj_link(k, OBJ_NONE);
    obj_resort(k, 0);
}

/* 0x263F4: the walker's direction. Between cell centres it keeps going unless the edge
   of its cell is closed that way (then it turns along the edge); at a centre (and on
   its first step) it picks one of the open diagonal directions within two of its own,
   keeping its own 7 times in 8. */
static unsigned walker_dir(const Obj *o)
{
    unsigned cur, e, d, u, n = 0, list[8];
    int c, r;
    if (!(o->flags & 0x08))
        cur = (unsigned)(rd_le16(o->vel) + 4) >> 3;
    else
        cur = rnd() & 7;
    world_to_cell(o->x, o->y >> 1, &c, &r);
    e = edges(c, r);
    if (!(o->flags & 0x08)) {
        int dx = o->x - c * 32, dy = o->y - ((r * 2) + (c & 1)) * 32;
        if (dx * dx > 0x40 || dy * dy > 0x10) {
            if (!(e & (1u << (cur & 0x1F))))
                return cur;
            if (dx < 1) {
                if (dy < 1) { if (cur == 7) cur = 3; }
                else if (cur == 5) cur = 1;
            } else if (dy < 1) {
                if (cur == 1) cur = 5;
            } else if (cur == 3)
                cur = 7;
            return cur & 7;
        }
    }
    u = (3 - cur) & 0xFFFF;
    for (d = 1; d <= 7; d += 2, u += 2) {
        if (!(e & (1u << d)) && (u & 7) < 5) {
            if (d == cur && (rnd() & 7) != 0)
                return d;
            list[n++] = d;
        }
    }
    if (n)
        return list[rnd() % n];
    cur += ((rnd() & 3) * 16 + 4) >> 3;
    return cur & 7;
}

/* think 10 (0x265D0) */
void think10(Obj *o)
{
    unsigned f, nf;
    if (!(o->flags & OF_TIMER))
        return;
    f = PART_FRAME(o->part[1]);
    if (!(g.flags & 0x40)) {                    /* outside the placement view: ruins */
        nf = (f + 1) & 0xFFFF;
        if (nf % 8 == 0)
            nf = (f - 7) & 0xFFFF;
    } else {
        const Obj *ch = &g_obj[g_chauncey];
        int dx, dy, far;
        if (g.flags & 1) {
            VILL_COUNT = 0;
            return;
        }
        dx = (int16_t)(o->x - ch->x);
        dy = (int16_t)(o->y - ch->y);
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (o->flags & 0x200)
            far = dx > 0x190 || dy > 0x190;
        else
            far = dx > 0x15E || dy > 0x15E;
        if (far) {
            if (!(o->flags & 0x200))
                VILL_COUNT = (uint8_t)((VILL_COUNT & 0xF0) | (((VILL_COUNT & 0x0F) - 1) & 0xFF));
            else
                VILL_COUNT = (uint8_t)((VILL_COUNT & 0x0F) | ((((VILL_COUNT >> 4) - 1) & 0xFF) << 4));
            return;
        }
        nf = (f + 1) & 0xFFFF;
        if (!(o->flags & 0x200)) {
            unsigned d = walker_dir(o);
            if (d == (unsigned)(rd_le16(o->vel) + 4) >> 3) {
                if (nf % 0x14 == 0)
                    nf = (f - 0x13) & 0xFFFF;
            } else {
                vel_dir(o->vel, 0xAA, d);
                nf = (d >> 1) * 0x14;
            }
        } else {
            int c, r;
            unsigned occ;
            world_to_cell(o->x, o->y >> 1, &c, &r);
            occ = g.occ[r + 2][c + 2] & 0x3F;
            if (occ < 9 || occ >= 0x0C) {
                VILL_COUNT = (uint8_t)((VILL_COUNT & 0x0F) | ((((VILL_COUNT >> 4) - 1) & 0xFF) << 4));
                return;
            }
            crop_enter(c, r, o);
            if ((int)(nf - 0x50) % 0x10 == 0)
                nf = (f - 0x0F) & 0xFFFF;
        }
        o->life = 2;
    }
    obj_set_parts(o, 2, part_with_frame(o->part[1], nf), 0);
}
