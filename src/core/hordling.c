#include "sound.h"
#include "hordling.h"
#include "msgbox.h"
#include "game.h"
#include "object.h"
#include "anim.h"
#include "step.h"
#include "vel.h"
#include "world.h"
#include "rnd.h"
#include "le.h"
#include "../data/exe.h"
#include "collide.h"
#include "items.h"
#include "chauncey.h"
#include "village.h"

#define SET_CHAUNCEY_BASE 1     /* 0x7ED08 */

#include <stdio.h>
#include <string.h>

#define EX_GOTO      0x0A       /* 0x6BAC6: hordlings run to the point 0x6BAB6 (doubled speed) */
#define OFS_GOTO     0x2B7E     /* 0x6BAB6 / 0x6BAB8 in the state block */

static const uint8_t *speed_tab;    /* 0x606F4: walking speed per hordling type */

/* tables inside the code of the collide handler 0x157C0: damage of weapons 5..7, drop
   chance (per cent) per type, number of coin values per type, coin values */
static const uint8_t *dmg_tab, *drop_tab, *coin_n_tab, *coin_tab;

int hordling_tables_load(void)
{
    speed_tab = exe_data(0x606F4, 8 * 2);
    dmg_tab = exe_data(0x13D78, 6);
    drop_tab = exe_data(0x13D7E, 8);
    coin_n_tab = exe_data(0x13D86, 8);
    coin_tab = exe_data(0x13D8E, 20);
    return speed_tab && dmg_tab && drop_tab && coin_n_tab && coin_tab ? 0 : -1;
}

static int speed_of(unsigned type) { return (int16_t)rd_le16(speed_tab + 2 * (type & 7)); }
static unsigned cur_dir(const Obj *o) { return (unsigned)(rd_le16(o->vel) + 4) >> 3; }
static int depth(const Obj *o) { return (int16_t)(o->y - o->z); }
static int go_mode(void) { return rd_le16(g.raw_extra + EX_GOTO) != 0; }
static int raw_cell(int c, int r) { return c >= -2 && c < MAPA_W - 2 && r >= -2 && r < MAPA_H - 2; }
static unsigned kind_at(int c, int r) { return raw_cell(c, r) ? cell_kind(c, r) : 0; }
static unsigned occ_at(int c, int r) { return raw_cell(c, r) ? cell_occ(c, r) : 0; }
static int water_open(void) { return g.land != 4 || (g.season & 3) == 1; }

static int outside_area(int x, int y)
{
    return !(x >= g.area_x && x < g.area_x + g.area_w && y >= g.area_y && y < g.area_y + g.area_h);
}

/* 0x19168: object of the given kind standing at the centre of cell (c, r), searched in
   the list around object `from` */
int object_at_cell(int c, int r, int from, unsigned kind)
{
    int y = (int16_t)(((r * 2) + (c & 1)) * 32), x = (int16_t)(c * 32), k, p;
    k = OBJ_NONE;
    if (from != OBJ_NONE) {
        p = from;
        for (;;) {
            k = g_obj[p].up;
            if (k == OBJ_NONE || depth(&g_obj[k]) - y >= 0x101)
                break;
            p = k;
        }
    }
    if (k == OBJ_NONE && (k = g_obj_head) == OBJ_NONE)
        return OBJ_NONE;
    while (k == from || g_obj[k].y != y || g_obj[k].x != x || g_obj[k].kind != kind) {
        int d = depth(&g_obj[k]);
        k = g_obj[k].down;
        if (k == OBJ_NONE || (int16_t)(y - d) > 0x100)
            return OBJ_NONE;
    }
    return k;
}

/* 0x191FC */
static int cell_occupant(int c, int r, int from, unsigned kind)
{
    if (occ_at(c, r) == 0)
        return OBJ_NONE;
    return object_at_cell(c, r, from, kind);
}

/* 0x14548: the object starts to die (frame - 6, death handler 1) */
static void start_dying(int k)
{
    Obj *o;
    if (k == OBJ_NONE)
        return;
    o = &g_obj[k];
    if (o->flags & OF_LIFEDOWN)
        return;
    o->flags |= OF_LIFEDOWN;
    o->death = 1;
    obj_set_parts(o, 2, part_with_frame(o->part[1], PART_FRAME(o->part[1]) - 6), 0);
}

/* Chauncey stepping on a cell with a hordling registered on it (0x129A4): 0x191FC finds
   it (kind from the occupancy, search from Chauncey), 0x14548 makes it die */
void cell_hordling_dies(int c, int r, int from)
{
    unsigned k = occ_at(c, r) & 0x3F;
    if (k)
        start_dying(object_at_cell(c, r, from, k));
}

/* blocked for 0x13DC4: terrain `kind` or a stone wall */
static int fol_blocked(int c, int r, unsigned kind)
{
    return (g.map[r + 2][c + 2] & 0x0F) == kind || (g.occ[r + 2][c + 2] & 0x3F) == 6;
}

/* the corner test of 0x13DC4 for neighbour d (cell c, r): on the followed terrain the
   edge towards d is open; on other ground a wall piece whose shape frame is a non-zero
   multiple of 3 */
static int fol_corner(int c, int r, unsigned d, unsigned kind, const Obj *o)
{
    int k;
    unsigned f;
    if ((g.map[r + 2][c + 2] & 0x0F) == kind)
        return !((g.map[r + 2][c + 2] >> 8) & (1u << d));
    k = cell_occupant(c, r, (int)(o - g_obj), g.occ[r + 2][c + 2] & 0x3F);
    if (k == OBJ_NONE || g_obj[k].kind != 6)
        return 0;
    f = PART_FRAME(g_obj[k].shape);
    return f != 0 && f % 3 == 0;
}

/* 0x13DC4: a hordling going round an obstacle (think 8, 0x16 for type 2 along terrain 3,
   0x18 for type 6 along water): it keeps its direction while the obstacle is beside it
   (two steps left or right); when the side is free it turns round the corner (three
   steps) or gives the detour up (think 2, type 4 0x0B, type 7 0x17). Returns the
   direction. */
static unsigned follow(Obj *o, unsigned kind)
{
    int c, r, nc[8], nr[8];
    unsigned d = (rd_le16(o->vel) + 4) >> 3, a, b, e, f, g2, h, si, r4 = 2, r10 = 2;
    world_to_cell(o->x, o->y >> 1, &c, &r);
    if (fol_blocked(c, r, kind)) {
        o->think = 2;
        si = 0;
        goto end;
    }
    map_neighbours(c, r, nc, nr);
    a = (d - 2) & 7;
    b = (d + 2) & 7;
    for (si = 1; si < 8; si += 2)
        if (fol_blocked(nc[si], nr[si], kind) && (si == b || si == a))
            break;
    if (si < 8)
        goto end;
    if (o->period) {
        obj_set_period(o, 0);
        si = 0;
        goto end;
    }
    e = (d + 3) & 7;
    f = (d - 3) & 7;
    g2 = e;
    if (fol_blocked(nc[e], nr[e], kind)) {
        g2 = (d + 2) & 7;
        si = g2;
        if (fol_corner(nc[g2], nr[g2], g2, kind, o))
            r4 = o->think;
    }
    if (!fol_blocked(nc[f], nr[f], kind))
        h = g2;
    else {
        h = (d - 2) & 7;
        if (si >= 8) {
            si = h;
            g2 = h;
        }
        if (fol_corner(nc[h], nr[h], h, kind, o))
            r10 = o->think;
    }
    if (si >= 8)
        r10 = 2;
    else {
        d = h;
        if (h == g2) {
            if (r4 != 2)
                r10 = r4;
        } else if (r10 == r4)
            d = (rnd() & 1) ? h : g2;
        else if (r10 == 2)
            d = h;
        else {
            d = g2;
            r10 = 2;
        }
    }
    if (r10 != 2)
        obj_set_period(o, 1);
    else
        o->think = 2;
end:
    d &= 7;
    if (o->think == 2) {
        unsigned type = (uint8_t)(o->kind - 0x10);
        if (type == 4)
            o->think = 0x0B;
        else if (type == 7)
            o->think = 0x17;
        if (si < 8)
            obj_set_period(o, rnd() % 10 + 0x14);
        else
            obj_set_period(o, 5);
    }
    return d;
}

/* 0x14238: direction (0..7) towards the nearest thing worth going for, 8 = keep going */
static unsigned choose_dir(Obj *o)
{
    unsigned htype = (uint8_t)(o->kind - 0x10), dir = 8;
    uint32_t best = 0xFFFFFFFFu, best_cow = 0xFFFFFFFFu, best_ch = 0xFFFFFFFFu, d;
    int k, p, dy = 0;
    if (o->think == 8)
        return follow(o, 10);
    if (o->think == 0x16)
        return follow(o, 3);
    if (o->think == 0x18)
        return follow(o, 2);
    obj_set_period(o, rnd() % 10 + 0x14);
    if (go_mode())
        return ((vel_angle((int16_t)(rd_le16(g.raw + OFS_GOTO) - o->x),
                           (int16_t)(rd_le16(g.raw + OFS_GOTO + 2) - o->y)) + 4) >> 3) & 7;
    p = (int)(o - g_obj);
    for (;;) {
        k = g_obj[p].up;
        if (k == OBJ_NONE) {
            k = g_obj_head;
            break;
        }
        if (depth(&g_obj[k]) - o->y >= 0x3E9)
            break;
        p = k;
    }
    while (k != OBJ_NONE) {
        const Obj *t = &g_obj[k];
        unsigned kd = t->kind;
        int dx;
        dy = (int16_t)(t->y - o->y);
        if (((kd != 0 && kd < 5) || (kd > 8 && kd < 0x10)) && !(t->flags & OF_LIFEDOWN) &&
            (!(t->flags & 0x40) || (kd > 8 && kd < 0xC)) &&
            (!(kd == 3 || kd == 4) || !(t->raw[0x17] & 0x80))) {
            dx = (int16_t)(t->x - o->x);
            d = (uint32_t)(dx * dx + dy * dy);
            if (d < 0xF4241 && d < best && d < best_cow && d < best_ch && (kd != 0xF || d < 0x9C5)) {
                if (htype == 2 && (kd == 2 || (kd > 8 && kd < 0xC))) {
                    dir = ((vel_angle(dx, dy) + 4) >> 3) & 7;
                    best_ch = best = 0xFFFFFFFFu;
                    best_cow = d;
                } else if (best_cow == 0xFFFFFFFFu && htype < 3 && kd == 1) {
                    dir = ((vel_angle(dx, dy) + 4) >> 3) & 7;
                    best = 0xFFFFFFFFu;
                    best_ch = d;
                }
                if (best_cow == 0xFFFFFFFFu && best_ch == 0xFFFFFFFFu) {
                    dir = ((vel_angle(dx, dy) + 4) >> 3) & 7;
                    best = d;
                }
            }
        }
        k = t->down;
        if (k == OBJ_NONE || (int16_t)(dy - t->z) <= -0x3E9)
            break;
    }
    if ((dir == 8 && (rnd() & 3) != 0) || cur_dir(o) == 8) {
        uint32_t rv;
        dir = (vel_angle((int16_t)(0x500 - o->x), (int16_t)(0x500 - o->y)) + 4) >> 3;
        rv = rnd();
        if ((rv & 7) == 0)
            dir += ((rv >> 3) & 1) * 2 - 1;
        dir &= 7;
    }
    return dir;
}

/* 0x14A74: a way round cell (c2, r2) of terrain `kind` that lies ahead */
static unsigned avoid_dir(Obj *o, int c, int r, int c2, int r2, unsigned kind)
{
    int nc[8], nr[8], i, a, b;
    unsigned res;
    if (c >= 0 && c < MAP_W && r >= 0 && r < MAP_H &&
        (cell_kind(c, r) == kind || cell_occ(c, r) == 6)) {
        res = cur_dir(o) & 7;
        goto done;
    }
    map_neighbours(c, r, nc, nr);
    for (i = 0; i < 8 && !(nc[i] == c2 && nr[i] == r2); i++)
        ;
    if (i & 1) {
        a = (i + 2) & 7;
        b = (i - 2) & 7;
    } else {
        a = (i + 3) & 7;
        b = (i - 3) & 7;
    }
    res = (unsigned)b;
    if (kind_at(nc[b], nr[b]) == kind || occ_at(nc[b], nr[b]) == 6) {
        if (kind_at(nc[a], nr[a]) == kind || occ_at(nc[a], nr[a]) == 6) {
            res = ((rd_le16(o->vel) + 0x24) >> 3) & 7;
            goto done;
        }
    } else {
        if (kind_at(nc[a], nr[a]) == kind || occ_at(nc[a], nr[a]) == 6)
            goto done;
        if (rnd() & 1)
            goto done;
    }
    res = (unsigned)a;
done:
    o->think = o->kind == 0x12 ? 0x16 : o->kind == 0x16 ? 0x18 : 8;
    return res;
}

/* 0x14CB8: walking AI. `dir` = wanted direction (8 = keep), `pick` = choose a new one when
   due. Returns the terrain kind under the hordling (0 on a shore), 10 = refuses to step. */
static unsigned walk(Obj *o, unsigned type, unsigned dir, int pick)
{
    unsigned step = (type == 2 || type == 4 || type == 6) ? 10 : 20;
    unsigned frame = PART_FRAME(o->part[1]) + 1, terrain = 0, tried = 0, tries = 0, fdir, diff;
    int outside, res, c, r;
    if (o->flags & 0x200) {
        fdir = ((frame - 1) / step) & 0xFFFF;
        diff = (cur_dir(o) - fdir) & 7;
        if (diff) {
            frame -= step * fdir;
            fdir = diff < 4 ? fdir + 1 : fdir - 1;
            frame += (fdir & 7) * step;
            terrain = 0;
            goto anim;
        }
        o->flags &= (uint16_t)~0x200;
    }
    outside = outside_area(o->x, o->y);
    if (pick) {
        if (o->think == 8 || o->think == 0x16 || o->think == 0x18 ||
            (!outside && (o->flags & OF_PERIOD)))
            dir = choose_dir(o);
        else
            dir = 8;
    }
    res = world_to_cell(o->x, o->y >> 1, &c, &r);
    terrain = res < 0 ? 6 : res == 0 ? kind_at(c, r) : 0;
    switch (terrain) {
    case 6:
        if (!((g.land == 2 && type == 5) || (g.land == 3 && type == 6)))
            break;
        /* fall through */
    case 2:
        if (res >= 0 && occ_at(c, r) >= 0x10 && occ_at(c, r) < 0x18) {
            terrain = 0;
            start_dying(cell_occupant(c, r, (int)(o - g_obj), (unsigned)res & 0xFF));
            break;
        }
        if (!water_open())
            break;
        if (o->think == 9 && (type != 1 || o->period == 0 || outside))
            break;
        o->flags |= 0x1000;
        o->think = 9;
        if (type == 1 && !outside)
            obj_set_period(o, 0);
        else if (type != 5 && terrain == 2)
            obj_set_period(o, 0x1E);
        break;
    case 3:
        if (type == 2)
            break;
        terrain = 0;
        terrain_set(c, r, 0);
        if (type != 1 && type != 7) {
            o->life = 0;
            o->flags |= 0xC0;
        }
        break;
    case 7: case 8: case 9:
        if (occ_at(c, r) >= 9 && occ_at(c, r) < 0xC) {
            crop_enter(c, r, o);
            if (g.land > 0 && (rnd() & 0x7F) <= 6) {
                cell_put(c, r, 0x1A);           /* the hordling leaves weeds */
                break;
            }
        }
        /* fall through */
    case 0:
        if (type == 7 && res == 0 && (g.occ[r + 2][c + 2] & 0xFF3F) == 0)
            terrain_set(c, r, 6);       /* the gun hordling leaves snow behind */
        break;
    default:
        break;
    }
    for (;;) {
        uint8_t look[20];
        int dx, dy, dz, nx, ny, c2, r2, res2, again = 0;
        unsigned k2;
        if (dir == 8)
            dir = cur_dir(o);
        else if (dir != cur_dir(o)) {
            int sp = speed_of(type);
            if (o->think != 9)
                o->flags |= 0x200;
            else if (type == 6 && terrain == 6)
                sp = sp * 2 / 3;
            else if (type == 5)
                sp = (int16_t)(sp << 2);
            if (go_mode())
                sp = (int16_t)(sp << 1);
            vel_dir(o->vel, sp, dir);
        }
        memcpy(look, o->vel, sizeof look);
        tried |= 1u << (dir & 0x1F);
        vel_step(look, &dx, &dy, &dz, 2);
        nx = (int16_t)(o->x + dx);
        ny = (int16_t)(o->y + dy);
        res2 = world_to_cell(nx, ny >> 1, &c2, &r2);
        k2 = res2 < 0 ? 6 : kind_at(c2, r2);
        if (o->think == 8 || o->think == 0x16 || o->think == 0x18)
            goto check_cell;
        if (type == 6 && o->think != 9 && res2 >= 0 && k2 == 2 && !(c == c2 && r == r2))
            goto check_cell;
        if (outside_area(nx, ny)) {
            if (!outside) {
                unsigned n = 0;
                again = 1;
                do {
                    dir = ((((rnd() & 0xF0) - 8) & 0x3F) + 4) >> 3;
                } while ((tried & (1u << dir)) && ++n < 10000);
            } else if (o->flags & OF_PERIOD) {
                again = 1;
                if (o->y < g.area_y)
                    dir = 4;
                else if (o->x < g.area_x)
                    dir = 2;
                else if (o->x >= g.area_x + g.area_w)
                    dir = 6;
                else
                    dir = 0;
                obj_set_period(o, rnd() % 10 + 0x14);
            }
            goto next;
        }
        if (type == 3 && (k2 == 3 || (k2 == 2 && water_open()) || occ_at(c2, r2) == 6))
            return 10;
        if (outside || type == 1 || type == 7 ||
            o->x < g.area_x + 0x40 || o->x >= g.area_x + g.area_w - 0x40 ||
            o->y < g.area_y + 0x40 || o->y >= g.area_y + g.area_h - 0x40)
            goto next;
check_cell:
        if (res2 < 0 || (c == c2 && r == r2))
            goto next;
        {
            unsigned avoid = 0;
            unsigned mk = kind_at(c2, r2), oc = occ_at(c2, r2);
            if (mk == 10 || oc == 6)
                avoid = 10;
            else if (type == 2 && mk == 3)
                avoid = 3;
            else if (type == 6 && mk == 2)
                avoid = 2;
            if (avoid) {
                again = 1;
                dir = avoid_dir(o, c, r, c2, r2, avoid);
            }
        }
next:
        if (!again || ++tries >= 20 || tried == 0xFF)
            break;
    }
    if (o->think == 9)
        return terrain;
anim:
    if (type == 1 && rnd() % 600 == 0)
        snd_queue(snd(snd_mod_bank(1), 0), 0, 0, 2);   /* 0x154DF: a giggle */
    if (frame % step == 0)
        frame -= step;
    obj_set_parts(o, 3, part_next(o->part[0]), part_with_frame(o->part[1], frame));
    return terrain;
}

/* 0x120C8: splash where a hordling goes into the water (think 5 object) */
int splash(const Obj *src, uint32_t part, int frame, int life)
{
    int k = obj_alloc();
    Obj *o;
    if (k < 0)
        return OBJ_NONE;
    o = &g_obj[k];
    o->raw_len = 0x34;
    o->nparts = 2;
    o->flags = 0x13D8;
    if (!part) {
        part = part_with_frame(SET_CHAUNCEY_BASE + 6, 0);
        if (frame == 0) {
            frame = anim_count(PART_SET(part)) - 1;
            life = 9;
            snd_queue(snd(g_snd_game, 0x18), 0, 0, 2);
        } else {
            if (g.land == 2)
                frame = 8;
            else {
                frame = 0;
                part = part_with_frame(g_anim_land6 + 4, 0);
            }
            life = 6;
        }
    }
    o->life = (int16_t)life;
    o->think = 5;
    o->x = src->x;
    o->y = src->y;
    obj_set_timer(o, 0x14);
    o->part[1] = part_with_frame(part, (unsigned)frame);
    obj_link_after(k, g_obj_cur);
    return k;
}

/* think 2, 8, 22, 24 (0x15534) */
void hordling_think(Obj *o)
{
    unsigned type = (uint8_t)(o->kind - 0x10);
    g.flags |= 0x80;
    if (!(o->flags & OF_TIMER) && type == 1) {
        o->flags |= 0x200;
        if (o->flags & OF_PERIOD)
            obj_set_period(o, 1);
        return;
    }
    walk(o, type, 0, 1);
}

/* think 9 (0x14590): swimming */
void hordling_swim(Obj *o)
{
    /* t: the original reads its stack slot also when walk was not called (left from an
       earlier call); 0 here so that every build behaves the same */
    unsigned type = (uint8_t)(o->kind - 0x10), t = 0, step, n, fr, base;
    int c, r, slow = 0;
    const HordeMod *m = &g_hmod[type & 7];
    g.flags |= 0x80;
    if (type == 1) {
        if (!(o->flags & OF_TIMER))
            o->flags |= 0x200;
        else
            o->flags &= (uint16_t)~0x200;
    }
    if (type != 5 && type != 1 && (o->flags & OF_PERIOD) &&
        world_to_cell(o->x, o->y >> 1, &c, &r) >= 0 && kind_at(c, r) == 2 &&
        (occ_at(c, r) < 0x10 || occ_at(c, r) > 0x17) && !outside_area(o->x, o->y)) {
        /* drowns: becomes the occupant of the water cell */
        o->life = 0;
        o->flags |= 0x2D0;
        g.occ[r + 2][c + 2] = o->kind;
        o->x = (int16_t)(c << 5);
        o->y = (int16_t)(((r * 2) + (c & 1)) * 32);
        snd_queue(snd(g_snd_game, 0x14), 0, 0, 2);     /* 0x1471C */
        return;
    }
    if (((o->flags & 0x200) == 0 || type == 5) &&
        (t = walk(o, type, 8, type == 5 || type == 6)) != 2 && (t != 6 || (type != 5 && type != 6))) {
        /* back on land */
        o->think = type == 3 ? 7 : type == 4 ? 0xB : type == 7 ? 0x17 : 2;
        step = (type == 2 || type == 4 || type == 6) ? 10 : 20;
        slow = type == 5 || (type == 6 && (unsigned)m->swim + 0x20 <= PART_FRAME(o->part[1]));
        if (!slow)
            obj_set_period(o, 1);
        o->flags &= (uint16_t)~0x1000;
        obj_set_parts(o, 3, part_next(o->part[0]),
                      part_with_frame(o->part[1], step * (cur_dir(o) & 0xFFFF)));
    } else {
        fr = PART_FRAME(o->part[1]);
        if (type == 5 || t == 6) {
            if (type == 5) {
                n = 0x10;
                base = g_hmod[5].swim;
            } else {
                base = m->swim + 0x20;
                n = 9;
            }
            fr = (fr - base) & 0xFFFF;
            if ((int16_t)fr < 0 || (int)(int16_t)fr / (int)n != (int)cur_dir(o))
                fr = cur_dir(o) * n;
            else if ((++fr & 0xFFFF) % n == 0)
                fr -= n;
            fr += base;
        } else {
            int first = (int)fr < m->swim + 0x12;
            if (first || (int)++fr == m->swim + 0x20)
                fr = m->swim + 0x12;
            if (first)
                splash(o, 0, 0, 0);
        }
        obj_set_parts(o, 3, (o->flags & 0x200) == 0 || type == 5 ? part_next(o->part[0]) : o->part[0],
                      part_with_frame(o->part[1], fr));
    }
    if (slow) {
        uint32_t part = o->part[1];
        int sp = speed_of(type);
        if (m->swim <= PART_FRAME(part))
            sp = type == 5 ? (int16_t)(sp << 2) : sp * 2 / 3;
        if (go_mode())
            sp = (int16_t)(sp << 1);
        vel_dir(o->vel, sp, cur_dir(o));
        if (type == 6)
            splash(o, part, anim_count(g_hmod[6].base) - 0x11, 8);
    }
}

/* death 1 (0x1557C): the dying animation, one frame per timer tick; ends as a body that
   stays (life 1, no handlers) */
void hordling_death(Obj *o)
{
    unsigned type = (uint8_t)(o->kind - 0x10), fr;
    const HordeMod *m = &g_hmod[type & 7];
    uint32_t part;
    int first;
    if (!(o->flags & OF_LIFEDOWN))
        return;
    g.flags |= 0x80;
    if (o->think == 0x0E) {
        int16_t sx = o->x, sy = o->y;
        o->think = 0;
        if (o->flags & 0x200) {         /* still sliding to the spot: use the spot */
            o->x = (int16_t)rd_le16(o->vel + 2);
            o->y = (int16_t)rd_le16(o->vel + 8);
        }
        eaten_restore(o);
        o->x = sx;
        o->y = sy;
        part = part_with_frame(m->base, 0);
        fr = 0;
    } else {
        part = o->part[1];
        fr = PART_FRAME(part);
    }
    first = o->coll != 0;
    if (first) {
        g.raw_extra[0x5C]--;            /* 0x6BB18: hordlings alive */
        if (o->think == 9 && o->coll == 2) {
            fr = m->swim;               /* drowning */
            if (rnd() & 1)
                fr += 9;
            obj_set_timer(o, 0x14);
        } else if (o->coll == 6) {
            fr = m->b;
            snd_queue(snd(g_snd_game, 8), 0, 0, 2);
            obj_set_timer(o, 10);
        } else {
            fr = m->walk;
            snd_queue(snd(g_snd_game, 1), 0, 0, 2);
            obj_set_timer(o, 0x14);
        }
        o->flags |= 0x5040;
        o->think = o->after = o->coll = 0;
        memset(o->vel, 0, sizeof o->vel);
        wr_le16(o->vel, VEL_STOP);
        obj_set_period(o, 0);
        obj_set_parts(o, 1, o->part[0], 0);
        o->part[0] = 0;
    } else
        fr++;
    fr &= 0xFFFF;
    o->life = 1;
    o->flags &= (uint16_t)~0x0A;
    if (!first && (fr == m->b || (type != 7 && fr == (unsigned)m->b + 0x16) ||
                   (type != 1 && (fr == (unsigned)m->swim + 9 || fr == (unsigned)m->swim + 0x12)))) {
        o->height = 1;
        o->flags &= (uint16_t)~OF_LIFEDOWN;
        o->death = 0;
        return;
    }
    if (o->flags & OF_TIMER)
        obj_set_parts(o, 2, part_with_frame(part, fr), 0);
}

/* collide handler 2 (0x157C0) */
void hordling_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob)
{
    unsigned type = (unsigned)(self->kind - 0x10) & 0xFFFF;
    int c, r;
    (void)sb; (void)ob;
    if (other->coll >= 5 && other->coll <= 8) {
        unsigned dmg = 0;
        if ((self->flags & 0x2000) && other->coll != 8 && other->kind != 0x19) {
            self->flags &= (uint16_t)~0x3000;
            obj_set_period(self, 1);
            return;
        }
        self->flags &= (uint16_t)~0x2000;
        if (t <= 1 && !(other->flags & OF_DYING))
            return;
        if (self->think == 9) {
            int ok = 0;
            if (type == 5 && other->think != 0x0D)
                ok = world_to_cell(self->x, self->y >> 1, &c, &r) >= 0;
            if (!ok) {
                if (type != 6 || other->coll != 8 ||
                    world_to_cell(self->x, self->y >> 1, &c, &r) < 0 || cell_kind(c, r) != 6)
                    return;
            }
        }
        if (other->coll == 8)
            dmg = (uint16_t)(self->life * 2);
        else if (other->coll != 6)
            dmg = rd_le16(dmg_tab + 2 * (other->coll - 5));
        else if (type == 7)
            dmg = 0;
        else if (other->kind == 0x19)
            dmg = 0x14;
        else if (other->after == 0x16)
            dmg = (uint16_t)(self->life * 2);
        else
            dmg = 2;
        if (type == 1 && other->kind != 3)
            dmg >>= 1;
        if (dmg < (uint16_t)self->life) {
            self->life = (int16_t)(self->life - dmg);
            if (other->coll != 6)       /* 0x15973: in place of a queued swing */
                snd_queue(snd(g_snd_game, 0x0A), snd(g_snd_game, 0), 0, 3);
            return;
        }
        self->life = 0;
        self->flags |= 0xC0;
        self->coll = other->coll;
        if (other->coll == 5 && other->kind == 0x0F) {
            uint32_t rv = rnd();
            if ((int)((rv & 0xFFFF) % 100) < drop_tab[type]) {
                Obj *coin = item_drop(self, 0x1C);
                unsigned n = coin_n_tab[type], i = n ? (rv >> 16) % n : 0;
                if (coin) {
                    coin->life = (int16_t)rd_le16(coin_tab + 2 * i);
                    coin->part[1] = part_with_frame(coin->part[1], i * 10);
                }
            }
        }
        return;
    }
    if (other->think == 3 || other->after == 7 || other->kind == 7 || other->kind == 0x1A ||
        other->kind == 0x1C)
        return;
    if (type == 4 && ((self->flags & 0x2000) || other->kind == 8 || self->think == 0))
        return;
    if (type == 3 && self->think != 7)
        return;
    if (type == 7 && self->think == 0)
        return;
    if (t > 1 && self->think != 0x0E && self->think != 0 &&
        !(other->kind >= 1 && other->kind <= 4) && other->think != 0x0A)
        self->flags |= OF_ACCEPT;
    if ((self->flags & OF_ACCEPT) && other->kind >= 0x0F && rd_le16(self->vel) < 0x40) {
        unsigned cur = ((rd_le16(self->vel) + 4) >> 3) & 7, nd;
        int sp;
        do
            nd = rnd() & 7;
        while (nd == cur);
        sp = speed_of(type);
        if (self->think == 9) {
            if (type == 5)
                sp = (int16_t)(sp << 2);
            else if (type == 6)
                sp = (uint16_t)sp * 2 / 3;
        }
        if (go_mode())
            sp = (int16_t)(sp * 2);
        vel_dir(self->vel, (int16_t)sp, nd);
        if (self->think != 9) {
            unsigned m = (type == 2 || type == 4 || type == 6) ? 10 : 20;
            unsigned f = PART_FRAME(self->part[1]) % m + nd * m;
            obj_set_parts(self, 2, part_with_frame(self->part[1], f & 0xFFFF), 0);
        }
    }
    if (self->think == 9 || self->think == 0x0E)
        return;
    self->think = type == 3 ? 7 : type == 4 ? 0x0B : type == 7 ? 0x17 : 2;
}

/* 0x16AFC: one building fewer left to lose (0x6BB19); none left = game over */
void village_loss(void)
{
    uint8_t *n = g.raw_extra + 0x5D;
    if ((*n == 0 || --*n == 0) && !(g.flags & 0x04000000u)) {
        g.money = 0xFFFFFFFFu;
        g_msg[0][0] = (char)0xFF;
        g_msg[0][1] = 0;
        snprintf(g_msg[2], sizeof g_msg[2], "GAME OVER");
        snprintf(g_msg[3], sizeof g_msg[3], "Village completely destroyed.");
    }
}

/* 0x13C10: hordling h takes object o (crops, ruins...) and starts eating (think 0x0E) */
void hordling_take(Obj *o, Obj *h)
{
    unsigned per;
    switch (o->kind) {
    case 2: snd_queue(snd(g_snd_game, 0x15), 0, 0, 2); per = 10; break;
    case 3: snd_queue(snd(g_snd_game, 0x16), 0, 0, 2); per = 0x28; break;
    case 4: snd_queue(snd(g_snd_game, 0x17), 0, 0, 2); per = 0x14; break;
    case 0x0C: case 0x0D: case 0x0E:
        snd_queue(snd(snd_land_bank(), 0), 0, 0, 2); per = 0x0F; break;
    default: per = 10; break;
    }
    o->think = 0;
    o->after = 0;
    o->life = 0;
    o->flags |= 0xC0;
    o->death = 0;
    vel_clear(h->vel);
    if (o->kind <= 1)
        h->raw[0x17] = 0;
    else {
        h->x = o->x;
        h->y = o->y;
        h->flags &= (uint16_t)~0x400;
        wr_le16(h->vel + 2, (uint16_t)o->x);
        wr_le16(h->vel + 8, (uint16_t)o->y);
        h->raw[0x17] = 0;
        h->flags |= 0x200;
    }
    h->raw[0x17] |= (uint8_t)(o->kind << 4);
    h->flags |= OF_SLIDE;
    h->think = 0x0E;
    h->after = 0;
    obj_set_period(h, per);
    obj_set_timer(h, 0x14);
    obj_set_parts(h, 2, part_with_frame(SET_CHAUNCEY_BASE + 5, 0), 0);
}

/* think 0x0E (0x15F3C): the taking cloud, then eating at the spot, then on */
void hordling_eat(Obj *o)
{
    unsigned type = (uint8_t)(o->kind - 0x10);
    uint32_t cur = o->part[1], base = g_hmod[type & 7].base;
    unsigned n;
    g.flags |= 0x80;
    if (o->flags & 0x200) {
        if (o->x == (int16_t)rd_le16(o->vel + 2) && o->y == (int16_t)rd_le16(o->vel + 8)) {
            o->flags &= (uint16_t)~0x200;
            vel_clear(o->vel);
        } else {
            o->x = (int16_t)rd_le16(o->vel + 2);
            o->y = (int16_t)rd_le16(o->vel + 8);
            o->flags |= OF_MOVED;
        }
    }
    if (o->flags & OF_PERIOD) {
        o->flags &= (uint16_t)~OF_SLIDE;
        if (part_with_frame(cur, 0) != base) {          /* cloud over: eat */
            if (type == 1)
                snd_queue(snd(snd_mod_bank(1), 1), 0, 0x1004, 3);
            else if (type == 7) {
                o->raw[0x17] |= 1;
                snd_queue(snd(snd_mod_bank(7), 0), 0, 0, 3);
            }
            n = (unsigned)anim_count(base) - 8;
            obj_set_period(o, rnd() % 20 + 40);
            obj_set_parts(o, 2, part_with_frame(base, n), 0);
            return;
        }
        snd_queue(snd(g_snd_game, 0x13), 0, 0, 3);      /* 0x1607E */
        if ((o->raw[0x17] >> 4) >= 0x0C && (o->raw[0x17] >> 4) < 0x0F)
            village_loss();
        o->raw[0x17] = 0;
        o->flags &= (uint16_t)~0x200;
        vel_clear(o->vel);
        o->think = type == 3 ? 7 : type == 4 ? 0x0B : type == 7 ? 0x17 : 2;
        if (type == 2 || type == 4 || type == 6)
            n = 10;
        else
            n = 20;
        if (type == 1 || type == 2)
            obj_set_timer(o, 10);
        vel_dir(o->vel, speed_of(type), 4);
        obj_set_parts(o, 2, part_with_frame(cur, n * 4), 0);
        return;
    }
    if (part_with_frame(cur, 0) != base) {
        obj_set_parts(o, 2, part_next(cur), 0);
        return;
    }
    if (!(o->flags & OF_TIMER))
        return;
    n = (PART_FRAME(cur) + 1) & 0xFFFF;
    if (n == (unsigned)anim_count(base)) {
        n = (unsigned)anim_count(base) - 8;
        if (type == 7) {
            o->raw[0x17] ^= 1;
            if (o->raw[0x17] & 1)
                snd_queue(snd(snd_mod_bank(7), 0), 0, 0, 3);
        }
    }
    obj_set_parts(o, 2, part_with_frame(cur, n), 0);
}

/* 0x27274 with an object: a hordling eats the crop of cell (c, r) (gone, its cell
   empty); Chauncey tramples it: hidden (0x2000) and four pieces (frames 1..4 after its
   own) around it while he stands on the cell (after 8) */
void crop_enter(int c, int r, Obj *who)
{
    static const int16_t off[8] = { 0, -16, 16, 0, 0, 16, -16, 0 };   /* 0x26EC4 */
    int k = object_at_cell(c, r, (int)(who - g_obj), occ_at(c, r)), i;
    Obj *crop;
    uint32_t part;
    int16_t x, y;
    if (k == OBJ_NONE)
        return;
    crop = &g_obj[k];
    if (who->kind >= 0x10 && who->kind < 0x18) {
        object_destroyed(crop);
        snd_queue(snd(g_snd_game, 0x10), 0, 0, 2);      /* 0x2737E */
        crop->kind = 0;
        crop->after = 0;
        crop->death = 0;
        return;
    }
    if (crop->flags & 0x2000)
        return;
    crop->flags |= 0x2000;
    crop->flags &= (uint16_t)~OF_AFTER;
    crop->after = 8;
    x = crop->x;
    y = crop->y;
    part = crop->part[1];
    for (i = 0; i < 4; i++) {
        int n = obj_alloc();
        Obj *o;
        if (n < 0)
            continue;
        o = &g_obj[n];
        o->raw_len = 0x34;
        o->nparts = 2;
        o->flags = 0x13D8;
        o->height = (uint8_t)(g_obj[g_chauncey].height >> 2);
        o->part[1] = part_add(part, i + 1);
        o->x = (int16_t)(x + off[2 * i]);
        o->y = (int16_t)(y + off[2 * i + 1]);
        o->life = 1;
        o->after = 8;
        obj_link_after(n, g_obj_cur);
    }
}

/* after 8 (0x26ED4) outside the placement view: the trampled crop comes back (full
   grown, frame 15) and its pieces go once Chauncey has left the cell */
void crop_after(Obj *o)
{
    int c, r, c2, r2, same;
    const Obj *ch = &g_obj[g_chauncey];
    if (g.flags & 0x40) {
        /* the placement view: a crop grows one stage (5 frames) each period, up to
           stage 4; a crop no longer trampled goes back to life 1 */
        if (o->kind >= 9 && o->kind < 0x0C) {
            uint32_t p = o->part[1];
            int changed = 0;
            if (o->flags & OF_PERIOD) {
                o->life++;
                p = part_add(p, 5);
                changed = 1;
                if (PART_FRAME(p) / 5 + 1 == 4)
                    obj_set_period(o, 0);
            } else if ((uint16_t)o->life > 1) {
                o->life = 1;
                if (o->flags & 0x2000) {
                    changed = 1;
                    o->flags &= (uint16_t)~0x2000;
                }
                if (o->period == 0)
                    o->after = 0;
            }
            if (changed)
                obj_set_parts(o, 2, p, 0);
        } else {
            int k;
            if (world_to_cell(o->x, o->y >> 1, &c, &r) < 0)
                return;
            k = cell_occupant(c, r, (int)(o - g_obj), cell_occ(c, r));
            if (k != OBJ_NONE && g_obj[k].kind >= 9 && g_obj[k].kind < 0x0C &&
                !(g_obj[k].flags & OF_PERIOD) && g_obj[k].life == 1)
                o->life++;
        }
        return;
    }
    if (world_to_cell(o->x, o->y >> 1, &c, &r) < 0)
        return;
    if (cell_occ(c, r) < 9 || cell_occ(c, r) >= 0x0C)
        return;
    world_to_cell(ch->x, ch->y >> 1, &c2, &r2);
    same = c == c2 && r == r2;
    if (o->kind >= 9 && o->kind < 0x0C) {
        if (same)
            return;
        if (o->flags & 0x2000) {
            o->flags &= (uint16_t)~0x2000;
            obj_set_parts(o, 2, o->part[1], 0);
        }
        obj_set_parts(o, 2, part_with_frame(g_anim_land6 + (o->kind - 9), 15), 0);
        o->after = 0;
    } else if (same)
        o->life++;
}

/* ---- type 4 (land 1, module 0x27910): lives in the trees and throws ---- */

static unsigned dir_to(int dx, int dy) { return ((vel_angle((int16_t)dx, (int16_t)dy) + 4) >> 3) & 7; }

/* 0x27464: the direction a type-4 hordling wants. Towards Chauncey when it has decided to
   go for him (raw 0x17 bit 0), else towards the point of 0x6BAB6 while 0x6BAC6 is set;
   else from the objects within 500 depth units: Chauncey near (< 0x9001 squared) – go
   round him unless he looks the other way; the nearest tree (only while after 9) or the
   nearest other object worth taking; with nothing, now and then a random point of the
   middle of the land. */
static unsigned h4_target(Obj *o)
{
    const Obj *ch = &g_obj[g_chauncey];
    unsigned dch = 8, dtree = 8, dobj = 8;
    uint32_t bch = 0xFFFFFFFFu, btree = 0xFFFFFFFFu, bobj = 0xFFFFFFFFu;
    int k;
    if (o->raw[0x17] & 1)
        return dir_to(ch->x - o->x, ch->y - o->y);
    if (rd_le16(g.raw + 0x2B8E))
        return dir_to((int16_t)rd_le16(g.raw + 0x2B7E) - o->x, (int16_t)rd_le16(g.raw + 0x2B80) - o->y);
    k = (int)(o - g_obj);
    do {
        k = g_obj[k].up;
        if (k == OBJ_NONE) {
            k = g_obj_head;
            break;
        }
    } while ((int16_t)(depth(&g_obj[k]) - o->y) < 0x1F5);
    while (k != OBJ_NONE) {
        const Obj *p = &g_obj[k];
        unsigned kind = p->kind;
        int dy = (int16_t)(p->y - o->y), dx;
        if ((kind == 8 || (((kind != 0 && kind < 5) || (kind > 8 && kind < 0x10)) &&
                           !(p->flags & 0x80))) &&
            (!(p->flags & 0x40) || (kind > 8 && kind < 0x0C)) &&
            ((kind != 3 && kind != 4) || !(p->raw[0x17] & 0x80))) {
            uint32_t d;
            dx = (int16_t)(p->x - o->x);
            d = (uint32_t)(dy * dy + dx * dx);
            if (d < 0x3D091 && (kind != 0x0F || d < 0x9001)) {
                if (kind == 0x0F) {
                    dch = dir_to(dx, dy);
                    bch = d;
                } else if (kind == 8) {
                    if (d < btree && o->after == 9) {
                        dtree = dir_to(dx, dy);
                        btree = d;
                    }
                } else if (d < bobj) {
                    dobj = dir_to(dx, dy);
                    bobj = d;
                }
            }
        }
        k = p->down;
        if ((int16_t)(dy - p->z) < -0x1F4)
            break;
    }
    if (bch == 0xFFFFFFFFu) {
        if ((dobj == 8 && (rnd() & 3) == 0) || cur_dir(o) == 8) {
            int ry = (int)(rnd() % 500) + 0x406 - o->y;
            int rx = (int)(rnd() % 500) + 0x406 - o->x;
            dobj = dir_to(rx, ry);
        }
        return dobj;
    }
    if (((dch - chauncey_facing()) & 7) < 2)
        return dch;
    if (btree < bch)
        return dtree;
    return (dch + 5 - rnd() % 3) & 7;
}

/* floor of the square root (0x37194, bit by bit) */
static unsigned isqrt32(uint32_t n)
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

/* 0x29B68: the nearest target within `range` � Chauncey, or a guard or knight not dying
   and not hidden (raw 0x17 bit 7). Returns its direction (8 = none); *pos gets where it
   will be after the n = distance / speed steps of the flight, *n gets n. */
static unsigned throw_target(Obj *o, int range, int speed, int16_t pos[2], int *n)
{
    uint32_t best = 0xFFFFFFFFu;
    unsigned dir = 8;
    int k = (int)(o - g_obj), t = OBJ_NONE;
    do {
        k = g_obj[k].up;
        if (k == OBJ_NONE) {
            k = g_obj_head;
            break;
        }
    } while ((int)depth(&g_obj[k]) - o->y <= range);
    while (k != OBJ_NONE) {
        const Obj *p = &g_obj[k];
        int dy = (int16_t)(p->y - o->y);
        if (p->kind == 0x0F ||
            ((p->kind == 3 || p->kind == 4) && !(p->flags & 0x80) && !(p->raw[0x17] & 0x80))) {
            int dx = (int16_t)(p->x - o->x);
            uint32_t d = (uint32_t)(dx * dx + dy * dy);
            if (d <= (uint32_t)(range * range) && d < best) {
                dir = dir_to(dx, dy);
                t = k;
                best = d;
            }
        }
        k = p->down;
        if ((int16_t)(dy - p->z) < -range)
            break;
    }
    if (t == OBJ_NONE)
        return 8;
    {
        const Obj *p = &g_obj[t];
        pos[0] = p->x;
        pos[1] = p->y;
        *n = (int)(int16_t)((isqrt32(best) & 0xFFFF) / (unsigned)speed);
        if (*n && (p->x != p->px || p->y != p->py)) {
            uint8_t v[20];
            int dx, dy, dz;
            memcpy(v, p->vel, 20);
            vel_step(v, &dx, &dy, &dz, *n);
            pos[0] = (int16_t)(pos[0] + dx);
            pos[1] = (int16_t)(pos[1] + dy);
        }
    }
    return dir;
}

/* 0x29CE4: the thrown thing (kind of the thrower, collide 7), flying at height 0x30 for
   n steps towards pos; its frame is the thrower's set at mframe + dir */
static void throw_missile(Obj *o, const int16_t pos[2], unsigned dir, int n, unsigned mframe)
{
    int k = obj_alloc();
    Obj *m;
    if (k < 0)
        return;
    m = &g_obj[k];
    m->nparts = 2;
    m->flags = 0x1888;
    m->life = (int16_t)(n + 4);
    m->x = o->x;
    m->y = o->y;
    m->z = 0x30;
    m->height = 1;
    m->kind = o->kind;
    m->coll = 7;
    m->part[1] = part_with_frame(o->part[1], (dir + mframe) & 0xFFFF);
    m->shape = m->part[1];
    vel_set(m->vel, (int16_t)((pos[0] - o->x) * 128 / n), (int16_t)((pos[1] - o->y) * 128 / n), 0);
    obj_link(k, OBJ_NONE);
    if (o->kind != 0x14)
        m->after = 0x19;
    snd_queue(o->kind == 0x14 ? snd(snd_mod_bank(4), 1) : snd(g_snd_game, 0x0C), 0, 0, 2);
}

/* 0x29DE4: the throw of a hordling (type 4: range 0x4B, speed 0x18, throw frames from
   0x50, 1 per direction, missile frames from 0x58). While walking (think set) it stops
   when a target is in range; with think 0 it turns towards the target a direction at a
   time, then plays the throw frame and lets go; with no target, or when its period fires
   after the throw, it walks again. */
void hordling_throw(Obj *o, int range, int speed, unsigned base, unsigned per, unsigned mframe)
{
    unsigned step = o->kind == 0x14 ? 10 : 20;
    unsigned frame = PART_FRAME(o->part[1]), cur, dir, nf;
    int16_t pos[2] = { 0, 0 };
    int n = 0;
    if (o->think != 0) {
        dir = throw_target(o, range, speed, pos, &n);
        if (dir == 8)
            return;
        cur = frame / step;
        memset(o->vel, 0, 20);
        wr_le16(o->vel, 0x40);
        o->flags &= (uint16_t)~0x0200;
        o->think = 0;
        obj_set_period(o, 0);
    } else {
        if (o->period != 0 && frame >= base && !(o->flags & OF_PERIOD))
            return;
        cur = (frame < base ? frame / step : (frame - base) / per) & 0xFFFF;
        if (o->period != 0)
            dir = 8;
        else
            dir = throw_target(o, range, speed, pos, &n);
        if (dir == 8) {
            dir = cur;
            obj_set_period(o, 1);
        }
    }
    if (dir != cur) {
        unsigned d = (cur - dir) & 7;
        if (d) {
            if (d < 4)
                cur--;
            else if (d > 4)
                cur++;
            else
                cur += (rnd() & 1) * 2 - 1;
            dir = cur & 7;
        }
        obj_set_parts(o, 2, part_with_frame(o->part[1], (dir * step) & 0xFFFF), 0);
        return;
    }
    if (o->period == 0) {
        nf = (frame < base ? base + per * dir : frame + 1) & 0xFFFF;
        obj_set_parts(o, 2, part_with_frame(o->part[1], nf), 0);
        if ((int)(nf - base) % (int)per == (int)per - 1) {
            throw_missile(o, pos, dir, n + 1, mframe);
            obj_set_period(o, 2);
        }
        return;
    }
    switch (o->kind - 0x10) {
    case 4: o->think = 0x0B; break;
    case 7: o->think = 0x17; break;
    default: o->think = 2; break;
    }
    obj_set_period(o, 1);
    obj_set_parts(o, 2, part_with_frame(o->part[1], (dir * step) & 0xFFFF), 0);
}

/* 0x27900: set-up of a type-4 hordling */
void hordling4_init(Obj *o)
{
    o->flags |= 0x0800;
    o->think = 0x0B;
    o->after = 9;
}

/* think 0x0B (0x277AC). Flag 0x2000: sitting in a tree. When its period fires it leaves
   the tree if Chauncey is far, or – near – with a random chance goes for him (raw 0x17
   bit 0), otherwise stays while its cell is still a tree; then a new period of 20..29
   and a new direction. Walks with the common AI. */
void hordling4_think(Obj *o)
{
    unsigned dir = 8;
    int c, r;
    g.flags |= 0x80;
    if (!(o->flags & OF_PERIOD)) {
        if (o->flags & 0x2000)
            return;
    } else {
        o->raw[0x17] &= 0xFE;
        if (!(o->flags & 0x2000))
            o->after = 9;
        else {
            const Obj *ch = &g_obj[g_chauncey];
            int dx = (int16_t)(ch->x - o->x), dy = (int16_t)(ch->y - o->y);
            uint32_t d = (uint32_t)(dy * dy + dx * dx);
            if (d < 0x9001) {
                if (d < 0x2400 && (rnd() & 1)) {
                    o->flags &= (uint16_t)~0x3000;
                    o->after = 9;
                    o->raw[0x17] |= 1;
                } else {
                    world_to_cell(o->x, o->y >> 1, &c, &r);
                    if ((g.occ[r + 2][c + 2] & 0x3F) == 8)
                        return;
                    o->flags &= (uint16_t)~0x3000;
                    o->after = 9;
                }
            } else {
                o->flags &= (uint16_t)~0x3000;
                o->after = 9;
            }
        }
        obj_set_period(o, rnd() % 10 + 0x14);
        dir = h4_target(o);
    }
    walk(o, 4, dir, 0);
}

/* after 9 (0x278C0): now and then (always while its think is 0) the throw */
void hordling4_after(Obj *o)
{
    g.flags |= 0x80;
    if (o->raw[0x17] & 1)
        return;
    if (o->think != 0 && (rnd() & 0x1F) != 0)
        return;
    hordling_throw(o, 0x4B, 0x18, 0x50, 1, 0x58);
}

/* ---- hordling type 7 (kind 0x17, land 4): the hordling with a gun ---- */

/* 0x29B04: set-up of a type-7 hordling */
void hordling7_init(Obj *o)
{
    o->flags |= 0x0800;
    o->think = 2;
    o->after = 0x0B;
}

/* 0x292A8: the gun lets out an object (frame 0xEC, after 0x19, collide 9). From the
   hordling it is the muzzle (flag 0x100), 0x19 to the side the gun points to and 5
   lower, keeping the aim (raw 0x17, an angle); from the muzzle it is the shell, flying
   along the aim for 100 steps. */
static int h7_shot(const Obj *o)
{
    unsigned fl = o->coll == 9 ? 0x1880 : 0x1980;
    int k = obj_alloc();
    Obj *s;
    if (k < 0)
        return OBJ_NONE;
    s = &g_obj[k];
    s->nparts = 2;
    if (fl & 0x100) {
        s->raw_len = 0x34;
        s->flags = (uint16_t)(0x200 | fl | 8);
    } else
        s->flags = (uint16_t)(fl | 8);
    s->life = 2;
    s->part[1] = part_with_frame(o->part[1], 0xEC);
    s->shape = s->part[1];
    s->x = o->x;
    s->y = o->y;
    if (o->flags & 0x100) {
        vel_set(s->vel, (int16_t)(vel_cos((o->raw[0x17] + 0x10) & 0x3F) >> 4),
                (int16_t)(vel_cos(o->raw[0x17] & 0x3F) >> 4), 0);
        obj_set_period(s, 100);
    } else {
        s->x = (int16_t)(s->x + (o->raw[0x17] > 0x20 ? -0x19 : 0x19));
        s->y = (int16_t)(s->y + 5);
        s->raw[0x17] = o->raw[0x17];
    }
    s->after = 0x19;
    s->coll = 9;
    s->kind = o->kind;
    obj_link(k, OBJ_NONE);
    return k;
}

/* after 0x19 (0x291AC). A thrown thing (collide 7) swaps between its two frames (8
   apart). Collide 9 keeps itself alive (life back up each step): the muzzle lets the
   shell out when its period fires; the shell loops frames 0xEC..0xF0 and bursts
   (0xF1..0xF4, no more collisions) when it hits something (flag 0x400) or its period
   fires, then it is let die. */
void hordling7_shot_after(Obj *o)
{
    unsigned f = PART_FRAME(o->part[1]), cx = f;
    if (o->coll != 9)
        cx = f < 0xE4 ? f + 8 : f - 8;
    else {
        o->life++;
        if (o->flags & 0x100) {
            if (o->flags & 0x400) {
                cx = 0xF1;
                o->flags |= 0x40;
            } else if (o->flags & OF_PERIOD) {
                h7_shot(o);
                o->after = 0;
                o->life--;
            }
            if (cx >= 0xF1 && ((cx + 1) & 0xFFFF) == 0xF5) {
                o->after = 0;
                o->life--;
            }
            return;
        }
        if (o->flags & 0x400) {
            cx = 0xF1;
            o->flags |= 0x40;
        } else {
            cx = (f + 1) & 0xFFFF;
            if (f >= 0xF1) {
                if (cx == 0xF5) {
                    o->after = 0;
                    o->life--;
                }
            } else if (o->flags & OF_PERIOD) {
                cx = 0xF1;
                o->flags |= 0x40;
            } else if ((int)(cx - 0xEC) % 5 == 0)
                cx -= 5;
        }
    }
    obj_set_parts(o, 2, part_with_frame(o->part[1], cx & 0xFFFF), 0);
}

/* collide 9 (0x29188): the shell bursts on anything but trees and crops (kinds 7..0xB) */
void hordling7_shot_collide(Obj *self, const Obj *other)
{
    if (other->kind < 7 || other->kind > 0x0B)
        self->flags |= 0x0400;
}

/* 0x293BC: a house (kinds 0xC..0xE, not a ruin) level with the hordling, 0x60..0x27F to
   the left or right and within 1/8 of a turn of the horizontal. Returns 2 (right) or 6
   (left) for the nearer of the two, 0 for none; the angle goes to raw 0x17. A house
   nearer than 0x60 on a side rules that side out. */
static unsigned h7_target(Obj *o)
{
    int k = (int)(o - g_obj);
    uint32_t best_l = 0xFFFFFFFFu, best_r = 0xFFFFFFFFu;
    unsigned sides = 3, dir_l = 0, dir_r = 0;
    do {
        k = g_obj[k].up;
        if (k == OBJ_NONE) {
            k = g_obj_head;
            break;
        }
    } while ((int)g_obj[k].y - g_obj[k].z - o->y < 0x141);
    while (k != OBJ_NONE) {
        const Obj *p = &g_obj[k];
        int dy = (int16_t)(p->y - o->y);
        if (p->kind > 0x0B && p->kind < 0x0F && p->think != 10 && !(p->flags & 0x40)) {
            int dx = (int16_t)(p->x - o->x);
            if (dx < 0) {
                if (sides & 1) {
                    if (dx < -0x5F) {
                        if ((uint32_t)-dx < 0x280 && (uint32_t)-dx < best_l) {
                            unsigned a = vel_angle(dx, dy);
                            if (((a - 0x30) & 0x3F) < 8) {
                                dir_l = 6;
                                best_l = (uint32_t)-dx;
                                o->raw[0x17] = (uint8_t)a;
                            }
                        }
                    } else {
                        sides &= ~1u;
                        best_l = 0xFFFFFFFFu;
                        dir_l = 0;
                    }
                }
            } else if (sides & 2) {
                if (dx < 0x60) {
                    sides &= ~2u;
                    best_r = 0xFFFFFFFFu;
                    dir_r = 0;
                } else if (dx < 0x280 && (uint32_t)dx < best_r) {
                    unsigned a = vel_angle(dx, dy);
                    if (((a - 0x10) & 0x3F) < 8) {
                        dir_r = 2;
                        best_r = (uint32_t)dx;
                        o->raw[0x17] = (uint8_t)a;
                    }
                }
            }
            if (sides == 0)
                return 0;
        }
        k = p->down;
        if (k == OBJ_NONE || (int16_t)(dy - p->z) < -0x140)
            break;
    }
    return best_l < best_r ? dir_l : dir_r;
}

/* 0x29548: where a type-7 hordling walks. Away from Chauncey (half a turn, one off
   either way) when he holds item 0xD within 500; towards him when his life is under 50
   and he is within 300; else towards the nearest cow, guard, knight or wizard (kinds
   2..4, 0xF; a wizard only within 50) within 500 – unless a house is in that range, then
   on as before; with nothing, one time in four or when standing, towards a random point
   round the middle of the land. Raw 0x17 bits: 8 fleeing, 4 chasing, 0x20 a wizard
   within 75. New period 20..29. */
static unsigned h7_dir(Obj *o)
{
    const Obj *ch = &g_obj[g_chauncey];
    int dx = (int16_t)(ch->x - o->x), dy = (int16_t)(ch->y - o->y);
    unsigned dir = 8;
    o->raw[0x17] &= 0xC3;
    if ((g.raw[0x2B68] & 0x0F) == 0x0D && dy * dy + dx * dx < 250000) {
        unsigned a = vel_angle(dx, dy);
        dir = ((((a & 0xFFFF) + 0x24) >> 3) + 1 - (rnd() & 1) * 2) & 7;
        o->raw[0x17] |= 8;
    } else if ((uint16_t)ch->life < 0x32 && dy * dy + dx * dx < 90000) {
        dir = ((vel_angle(dx, dy) + 4) >> 3) & 7;
        o->raw[0x17] |= 4;
    }
    if (dir == 8) {
        int k = (int)(o - g_obj);
        uint32_t house = 0xFFFFFFFFu, best = 0xFFFFFFFFu;
        do {
            k = g_obj[k].up;
            if (k == OBJ_NONE) {
                k = g_obj_head;
                break;
            }
        } while ((int)g_obj[k].y - g_obj[k].z - o->y < 0x1F5);
        while (k != OBJ_NONE) {
            const Obj *p = &g_obj[k];
            int py = (int16_t)(p->y - o->y);
            unsigned kd = p->kind;
            if (((kd != 0 && kd < 5) || (kd > 8 && kd < 0x10)) && !(p->flags & 0xC0) &&
                (kd < 9 || kd > 0x0B) && kd != 1 &&
                !((kd == 3 || kd == 4) && (p->raw[0x17] & 0x80))) {
                int px = (int16_t)(p->x - o->x);
                uint32_t d = (uint32_t)(py * py + px * px);
                if (d < 0x3D091) {
                    if (kd == 0x0F && d < 0x15F9)
                        o->raw[0x17] |= 0x20;
                    if (house == 0xFFFFFFFFu && kd > 0x0B && kd < 0x0F && p->think != 10 &&
                        !(p->flags & 0x40)) {
                        dir = 8;
                        best = 0xFFFFFFFFu;
                        house = d;
                    }
                    if (house == 0xFFFFFFFFu && d < best && (kd != 0x0F || d < 0x9C4)) {
                        dir = ((vel_angle(px, py) + 4) >> 3) & 7;
                        best = d;
                    }
                }
            }
            k = p->down;
            if (k == OBJ_NONE || (int16_t)(py - p->z) <= -0x1F5)
                break;
        }
        if (dir == 8 && ((rnd() & 3) == 0 || ((rd_le16(o->vel) + 4) >> 3) == 8)) {
            int ty = (int16_t)(rnd() % 500 + 0x406 - o->y);
            int tx = (int16_t)(rnd() % 500 + 0x406 - o->x);
            dir = ((vel_angle(tx, ty) + 4) >> 3) & 7;
        }
    }
    obj_set_period(o, rnd() % 10 + 0x14);
    return dir;
}

/* think 0x17 (0x2983C): when its period fires it goes back to after 0x0B, clears one of
   the gun bits of raw 0x17 (1, then 0x40, then 2) and picks a direction; walks with the
   common AI */
void hordling7_think(Obj *o)
{
    unsigned dir = 8;
    g.flags |= 0x80;
    if (o->flags & OF_PERIOD) {
        o->after = 0x0B;
        if (o->raw[0x17] & 1)
            o->raw[0x17] &= 0xFE;
        else if (o->raw[0x17] & 0x40)
            o->raw[0x17] &= 0xBF;
        else if (o->raw[0x17] & 2)
            o->raw[0x17] &= 0xFD;
        dir = h7_dir(o);
    }
    walk(o, 7, dir, 0);
}

/* after 0x0B (0x29898). Frames 0xB2..0xC1 (aiming right) and 0xC2..0xD1 (left) loop
   while the gun is set up; when the period fires the muzzle goes off (raw 0x17 bit 1)
   and the hordling stands facing that way. Frames 0xD2 / 0xD3 put the gun down and it
   walks again (think 0x17). After a shot (bit 1) it packs the gun up. While walking, one
   step in 32, on snow (terrain 6) with no other plan it looks for a house to shoot at:
   it stops and sets the gun up for 40 steps. Otherwise it throws like type 4 (range
   0x96, speed 0x18, throw frames from 0xD4, missiles from 0xDC). */
void hordling7_after(Obj *o)
{
    unsigned f = PART_FRAME(o->part[1]), nf;
    g.flags |= 0x80;
    if (f >= 0xB2 && f < 0xD2) {
        if (o->flags & OF_PERIOD) {
            int k;
            obj_set_period(o, 0x14);
            nf = ((((f - 0xB2) / 16) * 32 + 0x14) >> 3) * 0x14 + 0x0E;
            k = h7_shot(o);
            if (k != OBJ_NONE) {
                obj_set_period(&g_obj[k], 0x14);
                o->raw[0x17] |= 1;
            }
        } else {
            nf = f + 1;
            if ((nf - 0xB2) % 16 == 0)
                nf -= 16;
        }
        obj_set_parts(o, 2, part_with_frame(o->part[1], nf & 0xFFFF), 0);
        return;
    }
    if (f >= 0xD2 && f < 0xD4) {
        if (o->flags & OF_PERIOD) {
            obj_set_period(o, 1);
            o->think = 0x17;
            obj_set_parts(o, 2, part_with_frame(o->part[1], (((f * 32 - 0x1A2C) >> 3) * 0x14) & 0xFFFF), 0);
        }
        return;
    }
    if (o->raw[0x17] & 1) {
        if (o->flags & OF_PERIOD) {
            obj_set_period(o, 10);
            o->raw[0x17] |= 0x42;
            obj_set_parts(o, 2, part_with_frame(o->part[1], ((f / 20) >> 2) + 0xD2), 0);
        }
        return;
    }
    if (o->think != 0) {
        int c, r;
        if (rnd() & 0x1F)
            return;
        world_to_cell(o->x, o->y >> 1, &c, &r);
        if (!(o->raw[0x17] & 0x3E) && c >= -2 && c < MAP_W + 2 && r >= -2 && r < MAP_H + 2 &&
            (g.map[r + 2][c + 2] & 0x0F) == 6) {
            unsigned t = h7_target(o);
            if (t) {
                memset(o->vel, 0, 20);
                wr_le16(o->vel, 0x40);
                obj_set_period(o, 0x28);
                o->think = 0;
                obj_set_parts(o, 2, part_with_frame(o->part[1], t == 2 ? 0xB2 : 0xC2), 0);
                return;
            }
        }
        if (o->raw[0x17] & 0x1C)
            return;
    }
    hordling_throw(o, 0x96, 0x18, 0xD4, 1, 0xDC);
}

/* 0x2775C: a type-4 hordling touching a tree (collision type > 1) climbs into it */
void hordling4_tree(Obj *o, unsigned t)
{
    if (t <= 1 || o->after != 9)
        return;
    o->flags |= 0x3000;
    memset(o->vel, 0, 20);
    wr_le16(o->vel, 0x40);
    o->after = 0;
    obj_set_period(o, rnd() % 10 + 0x14);
}

/* ---- type 3 (module 0x255FC): the shaman. It walks round the land, teleports to its
   target point (raw_extra 0x30/0x32 = 0x6BAEC, shared by all type-3 hordlings), breathes
   fire at it, marks guards near it (raw 0x17 bit 7) and raises dead hordlings. Its raw
   0x17 bits: 1 teleport to the point, 2 fire, 4 raise the dead, 8 mark a guard, 0x10 set
   after a period, 0x20 the fire goes for Chauncey. ---- */

#define H3_TX 0x30

static int in_area(int x, int y)
{
    return x >= g.area_x && y >= g.area_y && x < g.area_x + g.area_w && y < g.area_y + g.area_h;
}

static int16_t h3_tx(void) { return (int16_t)rd_le16(g.raw_extra + H3_TX); }
static int16_t h3_ty(void) { return (int16_t)rd_le16(g.raw_extra + H3_TX + 2); }
static void h3_set_target(int x, int y)
{
    wr_le16(g.raw_extra + H3_TX, (uint16_t)x);
    wr_le16(g.raw_extra + H3_TX + 2, (uint16_t)y);
}

static uint32_t dist2_chauncey(int x, int y)
{
    int dx = x - g_obj[g_chauncey].x, dy = y - g_obj[g_chauncey].y;
    return (uint32_t)(dx * dx + dy * dy);
}

/* a random point of the middle of the land inside the area, not near Chauncey */
static void h3_random_target(void)
{
    int x, y;
    do {
        uint32_t v = rnd();
        x = (int16_t)((v & 0xFFFF) % 500 + 0x406);
        y = (int16_t)((v >> 16) % 500 + 0x406);
    } while (!in_area(x, y) || dist2_chauncey(x, y) < 0x4000);
    h3_set_target(x, y);
}

/* 0x25678: set-up */
void hordling3_init(Obj *o)
{
    o->raw[0x17] = 0x11;
    o->flags |= 0x0800;
    o->think = 7;
    o->after = 0;
    obj_set_period(o, (rnd() % 5 + 2) * 0x14);
    h3_random_target();
}

/* 0x244EC: looks round (500 depth units) and decides. Returns a direction (8 = keep). */
static unsigned h3_target(Obj *o)
{
    uint32_t b_h = 0xFFFFFFFFu, b_any = 0xFFFFFFFFu, b_chg = 0xFFFFFFFFu, b_obj = 0xFFFFFFFFu;
    int t_h = OBJ_NONE, t_any = OBJ_NONE, t_chg = OBJ_NONE, k = (int)(o - g_obj), tgt;
    unsigned dir = 8;
    uint8_t *st = &o->raw[0x17];
    do {
        k = g_obj[k].up;
        if (k == OBJ_NONE) {
            k = g_obj_head;
            break;
        }
    } while ((int16_t)(depth(&g_obj[k]) - o->y) < 0x1F5);
    while (k != OBJ_NONE) {
        const Obj *p = &g_obj[k];
        unsigned kind = p->kind;
        int dy = (int16_t)(p->y - o->y), is_h = kind >= 0x10 && kind < 0x18, ok;
        ok = g.land >= 3 && is_h && (p->flags & 0x40) && !(p->flags & 0x80) && p->life != -1;
        if (!ok)
            ok = ((kind != 0 && kind < 5) || (kind > 8 && kind < 0x10)) &&
                 !(p->flags & 0xC0) && (kind < 9 || kind > 0x0B);
        if (ok) {
            int dx = (int16_t)(p->x - o->x);
            uint32_t d = (uint32_t)(dx * dx + dy * dy);
            if (d < 0x3D091) {
                if (!is_h) {
                    if (kind == 4 || kind == 3 || kind == 0x0F) {
                        if (kind == 0x0F || !(p->raw[0x17] & 0x80)) {
                            if (d < b_chg && g.land != 0 && ((*st & 0x10) || kind != 0x0F)) {
                                t_chg = k;
                                b_chg = d;
                            }
                            if (d < b_any && g.land != 0) {
                                t_any = k;
                                b_any = d;
                            }
                        }
                    } else if (d < b_obj) {
                        dir = dir_to(dx, dy);
                        b_obj = d;
                    }
                } else if (d < b_h && in_area(p->x, p->y) && dist2_chauncey(p->x, p->y) > 0x4000) {
                    t_h = k;
                    b_h = d;
                }
            }
        }
        k = p->down;
        if ((int16_t)(dy - p->z) <= -0x1F5)
            break;
    }
    if (b_any == 0xFFFFFFFFu || b_any > 0x3FFF) {
        if (b_h == 0xFFFFFFFFu || dist2_chauncey(g_obj[t_h].x, g_obj[t_h].y) < 0x4001) {
            if (b_chg == 0xFFFFFFFFu || b_chg >= 0x10001)
                goto end;
            tgt = t_chg;
            if (g_obj[t_chg].kind == 0x0F) {
                if (!(*st & 0x10) || !(rnd() & 1))
                    goto end;
                *st |= 0x22;
            } else if (!(*st & 0x10) || (rnd() & 3) != 0) {
                if (g.land < 2)
                    goto end;
                *st |= 8;
            } else {
                *st &= (uint8_t)~0x20;
                *st |= 2;
            }
        } else {
            *st |= 4;
            if (b_h < 0x1001)
                goto end;
            *st |= 1;
            tgt = t_h;
        }
        h3_set_target(g_obj[tgt].x, g_obj[tgt].y);
        goto end;
    }
    if (g_obj[t_any].kind == 0x0F) {
        if ((*st & 0x10) && (rnd() & 1)) {
            *st |= 0x22;
            h3_set_target(g_obj[t_any].x, g_obj[t_any].y);
        }
    } else {
        if (!(*st & 0x10) || (rnd() & 3) != 0) {
            if (g.land < 2)
                goto none;
            *st |= 8;
        } else {
            *st &= (uint8_t)~0x20;
            *st |= 2;
        }
        h3_set_target(g_obj[t_any].x, g_obj[t_any].y);
    }
none:
    if (!(*st & 0x0A)) {
        *st |= 1;
        h3_random_target();
    }
end:
    if (!(*st & 0x0F)) {
        if (b_obj == 0xFFFFFFFFu || b_obj < 0x9C41) {
            if ((!(o->flags & OF_PERIOD) || (rnd() & 3) != 0) && cur_dir(o) != 8)
                dir = 8;
            else if (b_obj == 0xFFFFFFFFu)
                dir = rnd() & 7;
        } else {
            *st |= 1;
            h3_random_target();
        }
    }
    return dir;
}

static void h3_stop(Obj *o)
{
    memset(o->vel, 0, 20);
    wr_le16(o->vel, 0x40);
    o->think = 0;
}

/* think 7 (0x24AB0) */
void hordling3_think(Obj *o)
{
    unsigned dir = 8;
    g.flags |= 0x80;
    if (o->flags & OF_PERIOD) {
        if (!(o->raw[0x17] & 1))
            dir = h3_target(o);
        if (o->raw[0x17] & 1) {
            o->raw[0x17] &= 0xFE;
            goto teleport;
        }
        if (o->raw[0x17] & 0x0E) {
            h3_stop(o);
            o->after = 0x11;
            return;
        }
        obj_set_period(o, rnd() % 10 + 0x14);
    }
    if (!(o->raw[0x17] & 1) && dir == 8 && cur_dir(o) == 8)
        dir = rnd() & 7;
    if (walk(o, 3, dir, 0) != 10)
        return;
    o->raw[0x17] |= 0x10;
teleport:
    h3_stop(o);
    o->after = 0x10;
    snd_queue(snd(snd_mod_bank(3), 0), 0, 0, 2);       /* 0x24BC3 */
}

/* think 0x15 (0x24A94): after a period it walks again */
void hordling3_wait(Obj *o)
{
    g.flags |= 0x80;
    if (o->flags & OF_PERIOD) {
        o->raw[0x17] |= 0x10;
        o->think = 7;
    }
    hordling3_think(o);
}

static void h3_parts(Obj *o, unsigned frame)
{
    obj_set_parts(o, 3, part_next(o->part[0]), part_with_frame(o->part[1], frame & 0xFFFF));
}

/* one direction (frames of 20) nearer to `want`; c = (cur - want) & 7, not 0 */
static unsigned h3_turn(unsigned f, unsigned c)
{
    unsigned n = (f / 0x14) & 0xFF;
    if (c < 4)
        n--;
    else if (c == 4)
        n += (rnd() & 1) * 2 - 1;
    else
        n++;
    return (n & 7) * 0x14;
}

/* 0x254D0: a flame (kind of the shaman, collide 6, after 3) flies from o at 0x600 a step
   towards the target point, or Chauncey (raw 0x17 bit 5); a flame making one more stops
   the chain when the direction turns more than a quarter */
static void h3_flame(Obj *o)
{
    int k = obj_alloc();
    Obj *m;
    unsigned a;
    if (k < 0)
        return;
    m = &g_obj[k];
    m->nparts = 2;
    m->flags = 0x1888;
    m->life = 1;
    m->x = o->x;
    m->y = o->y;
    m->z = 0x30;
    m->part[1] = part_with_frame(o->part[1], 0xA7);
    m->shape = m->part[1];
    if (!(o->raw[0x17] & 0x20)) {
        a = vel_angle((int16_t)(h3_tx() - m->x), (int16_t)(h3_ty() - m->y));
        m->raw[0x17] &= (uint8_t)~0x20;
    } else {
        a = vel_angle((int16_t)(g_obj[g_chauncey].x - m->x), (int16_t)(g_obj[g_chauncey].y - m->y));
        m->raw[0x17] |= 0x20;
    }
    if (o->coll == 6 && ((a - rd_le16(o->vel) + 8) & 0x3F) > 0x10)
        o->flags |= 0x40;
    else
        vel_set(m->vel, (int16_t)((vel_cos((a + 0x10) & 0x3F) * 0x600) >> 14),
                (int16_t)((vel_cos(a & 0x3F) * 0x600) >> 14), 0);
    m->after = 3;
    m->coll = 6;
    m->kind = o->kind;
    obj_link(k, OBJ_NONE);
}

/* after 3 (0x2540C): the flame's frames; the second makes the next flame */
void h3_flame_after(Obj *o)
{
    unsigned f = PART_FRAME(o->part[1]);
    if (!(o->flags & 0x0400) && o->life != 0 && (f != 0xA7 || rd_le16(o->vel) != 0x40)) {
        if (f < 0xAB || (f > 0xAB && f < 0xB4)) {
            if (f != 0xA7 || !(o->flags & 0x08))
                f++;
            if (f == 0xA8) {
                h3_flame(o);
                o->coll = 0;
            }
            o->life++;
        }
    } else {
        o->flags |= 0x40;
        if (o->coll != 6)
            return;
        f = 0xAC;
        o->life = 2;
        memset(o->vel, 0, 20);
        wr_le16(o->vel, 0x40);
    }
    obj_set_parts(o, 2, part_with_frame(o->part[1], f & 0xFFFF), 0);
}

/* after 0x10 (0x2511C): turns to face down, vanishes (frames 0xA0..0xA6) and appears again
   near the target point (radius 40, 30 tries, then a new random point) */
void h3_teleport(Obj *o)
{
    unsigned f = PART_FRAME(o->part[1]), nf, c;
    g.flags |= 0x80;
    if (f == 0x50) {
        nf = 0xA0;
        o->flags |= 0x1000;
    } else if (f < 0xA0) {
        c = ((f / 0x14) - 4) & 7;
        if (c == 0)
            nf = 0x50;
        else {
            unsigned n = f / 0x14;
            if (c < 4)
                n--;
            else
                n += (rnd() & 1) * 2 - 1;
            nf = (n & 7) * 0x14;
        }
    } else {
        nf = f + 1;
        if (nf == 0xA7) {
            int tries;
            nf = 0xA6;
            o->after = 0x0F;
            for (;;) {
                for (tries = 0x1E; tries; tries--) {
                    uint32_t v = rnd();
                    int c2, r2;
                    unsigned t;
                    o->x = (int16_t)(h3_tx() + (int16_t)((vel_cos(((v & 0x3F) + 0x10) & 0x3F) * 0x28) >> 14));
                    o->y = (int16_t)(h3_ty() + (int16_t)((vel_cos(v & 0x3F) * 0x28) >> 14));
                    obj_push_apart((int)(o - g_obj), 0, 100, 1);
                    if (!in_area(o->x, o->y) || world_to_cell(o->x, o->y >> 1, &c2, &r2) < 0)
                        continue;
                    t = kind_at(c2, r2);
                    if (t != 3 && (t != 2 || (g.land == 4 && (g.season & 3) != 1)))
                        break;
                }
                if (tries)
                    break;
                h3_random_target();
            }
            o->flags |= OF_MOVED;
        }
    }
    h3_parts(o, nf);
}

/* after 0x0F (0x24FF8): appears (frames 0xA6 down to 0xA0), then turns to the point */
void h3_appear(Obj *o)
{
    unsigned f = PART_FRAME(o->part[1]), nf, c;
    g.flags |= 0x80;
    if (f >= 0xA1)
        nf = f - 1;
    else if (f == 0xA0) {
        nf = 0x50;
        o->flags &= (uint16_t)~0x1000;
    } else {
        c = (f / 0x14 - dir_to(h3_tx() - o->x, h3_ty() - o->y)) & 7;
        if (c == 0) {
            if (!(o->raw[0x17] & 0x0C)) {
                o->think = 0x15;
                o->after = 0;
                obj_set_period(o, 1);
            } else {
                o->think = 0;
                o->after = 0x12;
                obj_set_period(o, rnd() % 5 + 10);
            }
            return;
        }
        nf = h3_turn(f, c);
    }
    h3_parts(o, nf);
}

/* after 0x11 (0x24EC8): turns to the point, then breathes fire or goes on to 0x12 */
void h3_aim(Obj *o)
{
    unsigned f = PART_FRAME(o->part[1]), c;
    g.flags |= 0x80;
    c = (f / 0x14 - dir_to(h3_tx() - o->x, h3_ty() - o->y)) & 7;
    if (c == 0) {
        if (!(o->raw[0x17] & 0x0C)) {
            o->think = 0x15;
            o->after = 0;
            o->raw[0x17] &= 0xED;
            h3_flame(o);
            obj_set_period(o, rnd() % 10 + 0x14);
        } else {
            o->think = 0;
            o->after = 0x12;
            obj_set_period(o, (o->raw[0x17] & 8) ? 1 : rnd() % 5 + 10);
        }
        return;
    }
    h3_parts(o, h3_turn(f, c));
}

void hordling_rise(Obj *o);

static unsigned exe16(uint32_t a)
{
    const uint8_t *p = exe_data(a, 2);
    return p ? rd_le16(p) : 0;
}

/* 0x24C5C: a guard or knight within 256 not yet marked nor dying */
static int h3_guard_near(const Obj *o)
{
    int k = (int)(o - g_obj);
    do {
        k = g_obj[k].up;
        if (k == OBJ_NONE) {
            k = g_obj_head;
            break;
        }
    } while ((int16_t)(depth(&g_obj[k]) - o->y) < 0x101);
    while (k != OBJ_NONE) {
        const Obj *p = &g_obj[k];
        int dy = (int16_t)(p->y - o->y), dx = (int16_t)(p->x - o->x);
        if ((p->kind == 4 || p->kind == 3) && !(p->raw[0x17] & 0x80) && !(p->flags & 0x80) &&
            (uint32_t)(dy * dy + dx * dx) < 0x10001)
            return k;
        k = p->down;
        if (k == OBJ_NONE || (int16_t)(dy - p->z) < -0x100)
            return OBJ_NONE;
    }
    return OBJ_NONE;
}

/* 0x24BD0: a dead hordling (flag 0x40, not dying) within 64 */
static int h3_dead_near(const Obj *o)
{
    int k = (int)(o - g_obj);
    do {
        k = g_obj[k].up;
        if (k == OBJ_NONE) {
            k = g_obj_head;
            break;
        }
    } while ((int16_t)(depth(&g_obj[k]) - o->y) < 0x41);
    while (k != OBJ_NONE) {
        const Obj *p = &g_obj[k];
        int dy = (int16_t)(p->y - o->y), dx = (int16_t)(p->x - o->x);
        if (p->kind >= 0x10 && p->kind < 0x18 && (p->flags & 0x40) && !(p->flags & 0x80) &&
            p->life != -1 && (uint32_t)(dy * dy + dx * dx) <= 0x1000)
            return k;
        k = p->down;
        if (k == OBJ_NONE || (int16_t)(dy - p->z) < -0x40)
            return OBJ_NONE;
    }
    return OBJ_NONE;
}

/* after 0x12 (0x24D58): the spell, waving between frames 0x50 and 0xA0 */
void h3_spell(Obj *o)
{
    unsigned f = PART_FRAME(o->part[1]), nf;
    g.flags |= 0x80;
    if (f < 0xA0) {
        if (f == 0x50)
            nf = 0xA0;
        else {
            unsigned n = f / 0x14;
            if (n < 4)
                n++;
            else if (n == 4)
                n += (rnd() & 1) * 2 - 1;
            else
                n--;
            nf = (n & 7) * 0x14;
        }
    } else
        nf = 0x50;
    if (o->flags & OF_PERIOD) {
        if (!(o->raw[0x17] & 0x0C)) {
            nf = 0x50;
            o->think = 0x15;
            o->after = 0;
            obj_set_period(o, 1);
        } else if (nf == 0x50 || nf == 0xA0) {
            if (!(o->raw[0x17] & 4)) {
                int t = h3_guard_near(o);
                if (t != OBJ_NONE) {
                    g_obj[t].raw[0x17] |= 0x80;
                    snd_queue(snd(snd_mod_bank(3), 2), 0, g_obj[t].kind == 4 ? 7000 : 5000, 3);
                }
                obj_set_period(o, 1);
            } else {
                int t = h3_dead_near(o);
                if (t == OBJ_NONE)
                    obj_set_period(o, 1);
                else {
                    hordling_rise(&g_obj[t]);
                    obj_set_period(o, rnd() % 10 + 0x0F);
                    snd_queue(snd(snd_mod_bank(3), 1), 0, 0, 3);
                }
            }
            o->raw[0x17] &= 0xF3;
        } else
            obj_set_period(o, 1);
    }
    obj_set_parts(o, 2, part_with_frame(o->part[1], nf & 0xFFFF), 0);
}

/* 0x15C7C: a dead hordling rises (the shaman's spell, then think 0x0C each step). The first
   call notes which dying animation it lay in (raw 0x17: 0 walking, 1 b, 2 swimming, 3 the
   second swimming one), the next ones play it backwards to its first frame; then the
   hordling lives again with the life of its kind, swimming when it had drowned. */
void hordling_rise(Obj *o)
{
    unsigned type = (uint8_t)(o->kind - 0x10) & 7, f = PART_FRAME(o->part[1]), start = 0;
    const HordeMod *m = &g_hmod[type];
    if (o->think == 0) {
        if (type == 7 || f == (unsigned)(m->b - 1))
            o->raw[0x17] = 0;
        else if (type == 1 || f == (unsigned)(m->swim - 1))
            o->raw[0x17] = 1;
        else if (f == (unsigned)(m->swim + 8))
            o->raw[0x17] = 2;
        else if (f == (unsigned)(m->swim + 0x11))
            o->raw[0x17] = 3;
        o->flags |= OF_LIFEDOWN;
        o->life = 2;
        o->think = 0x0C;
        if (o->flags & 4)
            o->flags &= (uint16_t)~OF_DONE;
        else
            o->flags &= (uint16_t)~OF_AFTER;
        return;
    }
    o->life = 2;
    switch (o->raw[0x17]) {
    case 0: start = m->walk; break;
    case 1: start = m->b; break;
    case 2: start = m->swim; break;
    case 3: start = m->swim + 9; break;
    default: start = m->walk; break;     /* the original leaves it unset */
    }
    f = (f - 1) & 0xFFFF;
    if (f >= start) {
        obj_set_parts(o, 2, part_with_frame(o->part[1], f), 0);
        return;
    }
    o->life = (int16_t)exe16(0x13DA2 + 2 * type);
    o->flags |= OF_MOVED;
    o->flags &= 0xEF3F;
    g.raw_extra[0x5C]++;
    obj_set_timer(o, 0x14);
    o->raw[0x17] = 0;
    o->death = 1;
    o->coll = 2;
    o->shape = part_prev(part_with_frame(m->base + 1, 0));
    obj_set_parts(o, 3, part_with_frame(m->base + 2, 0), part_with_frame(m->base, 0));
    obj_calc_height(o);
    if (start >= m->swim) {
        int c, r;
        world_to_cell(o->x, o->y >> 1, &c, &r);
        g.occ[r + 2][c + 2] = 0;
        o->think = 9;
        obj_set_period(o, 0x1E);
        o->flags |= 0x1200;
        hordling_swim(o);
        o->flags &= (uint16_t)~0x0200;
        vel_dir(o->vel, (int16_t)exe16(0x606F4 + 2 * type), rnd() & 7);
        return;
    }
    if (type == 4)
        hordling4_init(o);
    else if (type == 7)
        hordling7_init(o);
    else {
        if (type == 2 || type == 1)
            obj_set_timer(o, 10);
        o->think = 2;
    }
    memset(o->vel, 0, 20);
    wr_le16(o->vel, 0x40);
    obj_set_period(o, 1);
}
