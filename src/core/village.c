/* The village between seasons: objects made from map cells (0x19228), houses and their
   fields (0x1AD8C, 0x1C9E4, 0x1D6D4), paths (0x1E494), crops (0x271C4), trees inside the
   play area (0x2047C, 0x203AC), decorations (0x18264) and the start of a season (0x16C48).
   docs/ENGINE.md, "Start of a season". */
#include "items.h"
#include "music.h"
#include "segue.h"
#include "sound.h"
#include "village.h"
#include "game.h"
#include "rnd.h"
#include "object.h"
#include "anim.h"
#include "world.h"
#include "collide.h"
#include "hordling.h"
#include "cow.h"
#include "wall.h"
#include "step.h"
#include "campaign.h"
#include "menu.h"
#include "le.h"
#include "../data/exe.h"

#define GS_NOCOST 0x80000000u   /* g_state byte 3 bit 7: placing costs nothing, no checks */

static unsigned kind_at(int c, int r) { return g.map[r + 2][c + 2] & 0x0F; }
static unsigned occ_at6(int c, int r) { return g.occ[r + 2][c + 2] & 0x3F; }
static int in_array(int c, int r) { return c + 2 >= 0 && r + 2 >= 0 && c + 2 < MAPA_W && r + 2 < MAPA_H; }

static uint16_t ex16(unsigned o) { return (uint16_t)(g.raw_extra[o] | g.raw_extra[o + 1] << 8); }
static void ex16_add(unsigned o, int d)
{
    uint16_t v = (uint16_t)(ex16(o) + d);
    g.raw_extra[o] = (uint8_t)v;
    g.raw_extra[o + 1] = (uint8_t)(v >> 8);
}
#define EX_TREES   0x20     /* 0x6BADC: kind 8 placed */
#define EX_TREES7  0x22     /* 0x6BADE: kind 7 */
#define EX_GUARDS  0x24     /* 0x6BAE0: kind 3 */
#define EX_KIND4   0x26     /* 0x6BAE2: kind 4 */
#define EX_WALL5   0x28
#define EX_WALL6   0x2A

/* 0x1BED4 outside the placement checks: sets the terrain kind of a cell and the edge bits
   of the cell and of its neighbours (bit i of a cell: neighbour i is of another kind) */
void map_set_kind(int c, int r, unsigned kind)
{
    int nc[8], nr[8], i;
    unsigned e = 0;
    kind %= 10;
    g.map[r + 2][c + 2] = (uint16_t)((g.map[r + 2][c + 2] & 0xFF00) | kind);
    map_neighbours(c, r, nc, nr);
    for (i = 0; i < 8; i++) {
        unsigned bit;
        uint16_t *m;
        if (nc[i] < -2 || nr[i] < -2 || nc[i] >= MAP_W + 2 || nr[i] >= MAP_H + 2)
            continue;
        m = &g.map[nr[i] + 2][nc[i] + 2];
        bit = 0x100u << ((i + 4) & 7);
        if ((*m & 0x0F) == kind)
            *m &= (uint16_t)~bit;
        else {
            *m |= (uint16_t)bit;
            e |= 1u << i;
        }
    }
    g.map[r + 2][c + 2] = (uint16_t)(e << 8 | kind);
}

static int obj_new(int nparts, unsigned fl)
{
    int k = obj_alloc();
    Obj *o;
    if (k < 0)
        return OBJ_NONE;
    o = &g_obj[k];
    o->nparts = (uint8_t)nparts;
    if (fl & 0x100) {
        o->raw_len = 0x34;
        o->flags = (uint16_t)(0x200 | fl | 8);
    } else
        o->flags = (uint16_t)(fl | 8);
    return k;
}

/* 0x17128: a grown tree (kind 8) of the cell's variant */
static void tree_parts(Obj *o, int c, int r)
{
    unsigned v = g.variant[r + 2][c + 2], t = v % 3;
    o->part[0] = part_with_frame(g_anim_tree + 4, t);
    o->part[1] = part_with_frame(g_anim_tree + t, (v & 1) << 4);
    o->shape = part_with_frame(g_anim_tree + 3, t * 2 + (v & 1));
    if (o->kind == 7) {                 /* a young tree grows up */
        o->flags |= OF_MOVED;
        obj_calc_height(o);
    }
    o->kind = 8;
    g.occ[r + 2][c + 2] = 8;
}

/* the end of a season: a young tree grows (0x17128); land 1 counts it (0x6BA9E) */
void tree_grow(Obj *o, int c, int r)
{
    tree_parts(o, c, r);
    if (g.land == 1)
        wr_le16(g.raw + 0x2B66, (uint16_t)(rd_le16(g.raw + 0x2B66) - 1));
}

/* 0x17218 for kind 7: a young tree */
static int sapling_new(int c, int r)
{
    int k = obj_new(2, 0x1100);
    Obj *o;
    if (k == OBJ_NONE)
        return k;
    o = &g_obj[k];
    o->part[0] = part_with_frame(g_anim_tree + 7, 0);
    o->part[1] = part_with_frame(g_anim_tree + 5, g.variant[r + 2][c + 2] & 3);
    o->shape = part_with_frame(g_anim_tree + 6, 0);
    return k;
}

/* 0x25C44 (guard, kind 3) and 0x26310 (kind 4): standing in their place (lying 0), or
   lying (1: frames 0x30 / 0x40 or 8 further, flag 0x1000, timer 0x14, no collisions yet)
   when they come back after the hordling that ate them died */
static int guard_make_0(unsigned kind) { return guard_make(kind, 0); }
int guard_make(unsigned kind, int lying)
{
    unsigned base = kind == 3 ? g_anim_guard : g_anim_guard + 3;
    int k = obj_new(3, 0x900);
    Obj *o;
    if (k == OBJ_NONE)
        return k;
    o = &g_obj[k];
    o->life = kind == 3 ? 0x1E0 : 0x78;
    o->part[0] = part_with_frame(base + 2, 0);
    if (lying) {
        o->part[1] = part_with_frame(base, (rnd() & 1) * 8 + (kind == 3 ? 0x30 : 0x40));
        o->flags |= 0x1000;
        obj_set_timer(o, 0x14);
    } else {
        o->part[1] = part_with_frame(base, rnd() & 0x0F);
        obj_set_period(o, 1);
        obj_set_timer(o, kind == 3 ? 6 : 10);
        if (kind == 3)
            o->coll = 4;
    }
    o->shape = part_prev(part_with_frame(base + 1, 0));
    o->after = kind == 3 ? 5 : 4;
    return k;
}

/* 0x17440: a wall (kind 5 or 6) and its frames for the neighbouring walls */
static int wall_new(unsigned kind, int c, int r)
{
    int k = obj_new(2, 0x1900);
    unsigned v, base = g_anim_wall;
    Obj *o;
    Frame f;
    if (k == OBJ_NONE)
        return k;
    o = &g_obj[k];
    v = wall_neighbours(kind, c, r, 1);
    if (kind != 6) {
        o->flags &= (uint16_t)~0x1000u;
        base += 3;
    }
    o->part[0] = part_with_frame(base + 2, v);
    o->part[1] = part_with_frame(base, v);
    o->shape = part_with_frame(base + 1, v);
    if (anim_frame(part_prev(part_with_frame(base, 0)), &f))
        o->height = (uint8_t)(f.h * 2);
    return k;
}

/* 0x16EB0: a house of kind 0..2 */
static int house_new(unsigned t)
{
    int k = obj_new(2, 0x1100);
    Obj *o;
    if (k == OBJ_NONE)
        return k;
    o = &g_obj[k];
    o->part[1] = part_with_frame(g_anim_house + t, 0);
    o->part[0] = part_with_frame(g_anim_house + 4, t);
    o->shape = part_with_frame(g_anim_house + 3, t);
    return k;
}

/* 0x27274 with no object: the crop of field cell (c, r) */
static int crop_new(int c, int r)
{
    unsigned set = g_anim_land6 + kind_at(c, r) - 7;
    int k = obj_new(2, 0x3140);
    Obj *o;
    if (k == OBJ_NONE)
        return k;
    o = &g_obj[k];
    o->height = (uint8_t)(g_chauncey >= 0 ? g_obj[g_chauncey].height >> 2 : 0);
    if (!(g.flags & 0x40)) {
        o->flags &= (uint16_t)~0x2000;
        o->part[1] = part_with_frame(set, 15);
    } else {
        o->after = 8;
        o->part[1] = part_with_frame(set, 0);
        obj_set_period(o, (rnd() % 25 + 40) * 20 >> 2);
    }
    o->life = 1;
    return k;
}

static void life_of(Obj *o)
{
    switch (o->kind) {
    case 2: case 0x0E: o->life = 0x500; break;
    case 5: o->life = 0x1E0; break;
    case 6: o->life = 0x12C0; break;
    case 7: o->life = 1; break;
    case 8: o->life = 0xA0; break;
    case 0x0C: o->life = 0x280; break;
    case 0x0D: o->life = 0x140; break;
    default: break;
    }
}

/* 0x191FC: the object standing on a cell */
static int occupant(int c, int r)
{
    unsigned k = occ_at6(c, r);
    return k ? object_at_cell(c, r, OBJ_NONE, k) : OBJ_NONE;
}

/* 0x19968: weeds (kind 0x1A): a random frame on the timer, spreading each period of 40 */
static int weed_new(void)
{
    int k = obj_new(2, 0x1900);
    Obj *o;
    if (k == OBJ_NONE)
        return OBJ_NONE;
    o = &g_obj[k];
    o->life = 1;
    o->part[0] = part_with_frame(g_anim_weed + 2, 0);
    o->part[1] = part_with_frame(part_with_frame(g_anim_weed, 0), rnd() & 0xFFFF);
    o->shape = part_with_frame(g_anim_weed + 1, 0);
    o->after = 0x15;
    o->death = 4;
    obj_set_timer(o, 10);
    obj_set_period(o, 0x28);
    return k;
}

/* 0x22364: a hordling nest (kind 0x1B, after 0x17). It holds a few hordlings (raw 0x17):
   (30 - those already in nests) / (land - nests + 2), or 4..8 when that is 8 or more; all
   nests together hold at most 30 (0x6BB18 = raw_extra 0x5C). */
/* 0x2F590, land 3: one of the four pieces (kind 0x1E..0x21). 0x1E is the stand: frame 0,
   or - once a piece is on it (raw 0x2B66 bit 3) - frames 2 and 3 in two parts, timer 20;
   the others take the frames from the end of the set backwards. */
static int piece_new(unsigned kind)
{
    int k = obj_new(3, 0x300);
    Obj *o;
    if (k == OBJ_NONE)
        return OBJ_NONE;
    o = &g_obj[k];
    o->life = 1;
    o->kind = (uint8_t)kind;
    if (kind == 0x1E) {
        if (!(g.raw[0x2B66] & 8))
            o->part[1] = part_with_frame(g_anim_piece, 0);
        else {
            o->part[1] = part_with_frame(g_anim_piece, 2);
            o->part[2] = part_with_frame(g_anim_piece, 3);
        }
        obj_set_timer(o, 0x14);
    } else {
        unsigned n = anim_count(PART_SET(part_with_frame(g_anim_piece, kind - 0x1F)));
        o->part[1] = part_with_frame(g_anim_piece, (n - (kind - 0x1F) - 1) & 0xFFFF);
    }
    return k;
}

static int nest_new(void)
{
    int k = obj_new(2, 0x1140);
    Obj *o;
    unsigned n, held = g.raw_extra[0x5C];
    if (k == OBJ_NONE)
        return OBJ_NONE;
    o = &g_obj[k];
    o->part[1] = part_with_frame(SET_CHAUNCEY + 7, 0);
    o->life = 1;
    o->kind = 0x1B;
    o->height = 1;
    o->after = 0x17;
    obj_set_timer(o, 5);
    obj_set_period(o, rnd() % 100 + 100);
    o->part[0] = part_prev(o->part[1]);
    n = (0x1E - held) / (unsigned)(g.land - (g.raw_extra[0x5B] >> 5) + 2);
    if ((uint16_t)n < 8)
        o->raw[0x17] = (uint8_t)n;
    else
        o->raw[0x17] = (uint8_t)(rnd() % 5 + 4);
    if (held + o->raw[0x17] > 0x1E)
        o->raw[0x17] = (uint8_t)(0x1E - held);
    g.raw_extra[0x5C] = (uint8_t)(held + o->raw[0x17]);
    return k;
}

/* 0x227C0: the nest clicked in the placement view starts to close */
void nest_click(Obj *o)
{
    o->flags |= OF_LIFEDOWN;
    obj_set_period(o, 0);
    obj_set_timer(o, 0x14);
    if (PART_FRAME(o->part[1]) == 0x11)
        snd_queue(snd(g_snd_game, 0), 0, 0, 2);
    else            /* not fully grown: sound 8 in place of the growing sound 2 */
        snd_queue(snd(g_snd_game, 8), snd(g_snd_game, 2), 0, 2);
}

/* after 0x17 (0x220BC). Placement view: the nest grows on its timer to frame 0x11 and
   waves (frames 3/4) on its period; a clicked one closes back to frame 0 and is gone.
   Action view: it shows frame 0x11 and lets out one hordling of module 0 a step where
   nothing but an item stands, until it is empty; stone walls all round seal it. */
void nest_after(Obj *o)
{
    if (!(g.flags & 0x40)) {
        int c, r, nc[8], nr[8], i, k, hit;
        if (o->period) {
            obj_set_parts(o, 2, part_with_frame(o->part[1], 0x11), 0);
            obj_set_period(o, 0);
            return;
        }
        if (!o->raw[0x17])
            return;
        world_to_cell(o->x, o->y >> 1, &c, &r);
        map_neighbours(c, r, nc, nr);
        for (i = 1; i < 8 && (g.occ[nr[i] + 2][nc[i] + 2] & 0x3F) == 6; i += 2)
            ;
        if (i > 7) {
            o->after = 0;
            g.raw_extra[0x5C] = (uint8_t)(g.raw_extra[0x5C] - o->raw[0x17]);
            o->raw[0x17] = 0;
            return;
        }
        k = hordling_new(0, 4, 0);
        if (k == OBJ_NONE)
            return;
        g_obj[k].x = o->x;
        g_obj[k].y = o->y;
        hit = obj_resort(k, 0xC0);
        if (hit != OBJ_NONE && g_obj[hit].kind != 1 && g_obj[hit].kind != 0x19) {
            obj_unlink(k);
            obj_free(k);
            return;
        }
        obj_unlink(k);
        obj_link(k, OBJ_NONE);
        g.flags |= 0x80;
        if (--o->raw[0x17] == 0)
            o->after = 0;
        return;
    }
    if (o->flags & OF_LIFEDOWN)
        o->life++;
    if (o->flags & OF_TIMER) {
        unsigned n = PART_FRAME(o->part[1]);
        if (!(o->flags & OF_LIFEDOWN)) {
            if (n < 0x11) {
                obj_set_parts(o, 2, part_next(o->part[1]), 0);
                if (n == 3)
                    obj_set_timer(o, 10);
                if (n == 7)
                    snd_queue(snd(g_snd_game, 2), 0, 0, 2);     /* 0x221CE */
            } else
                obj_set_timer(o, 0);
        } else if (n < 4) {
            if (n == 0) {
                g.raw_extra[0x5B] = (uint8_t)((((g.raw_extra[0x5B] >> 5) - 1) << 5) |
                                              (g.raw_extra[0x5B] & 0x1F));
                g.raw_extra[0x5C] = (uint8_t)(g.raw_extra[0x5C] - o->raw[0x17]);
                o->death = 0;
                o->after = 0;
                object_destroyed(o);
            } else
                obj_set_parts(o, 2, part_with_frame(o->part[1], n - 1), 0);
        } else
            obj_set_parts(o, 2, part_with_frame(o->part[1], 3), 0);
    }
    if (o->flags & OF_PERIOD) {
        obj_set_parts(o, 2, part_with_frame(o->part[1], 4), 0);
        obj_set_timer(o, 10);
        obj_set_period(o, rnd() % 100 + 100);
    }
}

/* ---- land 3: the stand and the three pieces (module 0x2F218..0x2F8F0) ----
   raw 0x2B66 (0x6BA9E): bits 0-1 pieces on the stand, 2 something to show, 3 the stand is
   awake, 4 a wrong thing was put by it, 5-7 piece 0x1F..0x21 held (items 9..11). */
static unsigned quest_bits(void) { return rd_le16(g.raw + 0x2B66); }
static void quest_set(unsigned v) { wr_le16(g.raw + 0x2B66, (uint16_t)v); }

/* 0x2F2A0: 5..9 sparkles (frames 4..9 of the set, life 60, after 0x1B) round frame f of
   the stand; with f = 3 from its left edge, else from its middle */
static void piece_sparkles(const Obj *o, unsigned f)
{
    Frame fr;
    int left = 0, top = 0, w = 1, h2 = 1, n;
    if (anim_frame(part_with_frame(o->part[1], f), &fr)) {
        left = fr.x;
        top = (int16_t)(fr.y * 2);
        w = fr.w;
        h2 = (int16_t)(fr.h * 2);
    }
    if (f != 3)
        left = (int16_t)w >> 1;
    for (n = (int)(rnd() % 5 + 5); n; n--) {
        int k = obj_new(2, 0x390);
        Obj *s;
        if (k == OBJ_NONE)
            continue;
        s = &g_obj[k];
        s->life = 0x3C;
        s->kind = o->kind;
        s->after = 0x1B;
        s->x = (int16_t)(rnd() % (uint32_t)(int16_t)w + (o->x - left));
        s->y = (int16_t)(o->y + 1);
        s->z = (int16_t)(top - (int)(rnd() % (uint32_t)(int16_t)h2));
        s->part[1] = part_with_frame(g_anim_piece, rnd() % 6 + 4);
        obj_set_timer(s, 10);
        obj_link_after(k, g_obj_cur);
    }
}

/* 0x2F3F8: water dug next to the stand wakes it (after 0x1B, period 40), with sparkles;
   the placement phase gets 140 more steps when fewer are left */
static void stand_wake(int c, int r)
{
    int k = object_at_cell(c, r, OBJ_NONE, 0x1E);
    Obj *o;
    uint32_t left;
    if (k == OBJ_NONE)
        return;
    o = &g_obj[k];
    o->flags = (uint16_t)((o->flags | OF_MOVED) & ~OF_AFTER);
    quest_set(quest_bits() | 8);
    o->after = 0x1B;
    obj_set_period(o, 0x28);
    left = rd_le32(g.raw_extra + 0);
    if (left <= 0x8C)
        wr_le32(g.raw_extra + 0, left + 0x8C);
    piece_sparkles(o, 1);
}

/* 0x2F3C0: item `sel` put next to the awake stand: a piece counts, anything else is
   wrong; either way there is something to show */
static void stand_given(unsigned sel)
{
    unsigned b = quest_bits();
    if ((b & 3) == 3)
        return;
    b |= 4;
    if (sel > 8 && sel < 0x0C)
        b++;
    else
        b |= 0x10;
    quest_set(b);
}

/* after 0x1B (0x2F454), in the placement view only (else part 2 goes). Sparkles cycle
   frames 4..9 on their timer. The awake stand, each period: frame 0 -> 1 and 1 -> 2 with
   sparkles, then part 2 gets frame 3 (also without a period once it shows frame 2), and
   the next period there is something to show and the period stops. */
void piece_after(Obj *o)
{
    unsigned f;
    if (!(g.flags & 0x40)) {
        obj_set_parts(o, 4, 0, 0);
        return;
    }
    f = PART_FRAME(o->part[1]);
    if (o->flags & OF_LIFEDOWN) {
        if (!(o->flags & OF_TIMER))
            return;
        if (++f == 10)
            f = 4;
        obj_set_parts(o, 2, part_with_frame(o->part[1], f), 0);
        return;
    }
    if (!(o->flags & OF_PERIOD)) {
        if (f == 2 && o->part[2] == 0 && o->period == 0)
            obj_set_parts(o, 4, part_with_frame(g_anim_piece, 3), 0);
        return;
    }
    if (f == 0 || f == 1) {
        piece_sparkles(o, f + 2);
        obj_set_parts(o, 2, part_with_frame(g_anim_piece, f + 1), 0);
    } else if (o->part[2] == 0)
        obj_set_parts(o, 4, part_with_frame(g_anim_piece, 3), 0);
    else {
        quest_set(quest_bits() | 4);
        obj_set_period(o, 0);
    }
}

/* 0x1A3E9 -> 0x2F67C: the land-3 picture (a piece put on the stand, the wrong thing, the
   stand awake) until a key; after it the flags 2 and 0x10 go, and with all three pieces
   the land is done (0x6BAA5 bit 6) and item 14 is won (0x6BAA2 bit 6) */
void stand_scene(void)
{
    unsigned b = quest_bits(), n = b & 3;
    if (b & 0x10)                       /* the wrong thing given ("YUCK!") */
        segue_picture(0x620D301u, 0x6202203u, 0, 0);
    else if (!n)                        /* the frog Wimbli wakes up, wants food */
        segue_picture(0x500AC01u, 0x5001903u, 0, 0);
    else                                /* food n given (the third: the trident) */
        segue_picture((n + 0xD3) << 8 | (n + 0x31) << 21 | 1u, (n + 0x22) << 8 | (n + 0x31) << 21 | 3u,
                      0, 0);
    g.flags |= 0x8000;
    quest_set(b & 0xFFEB);
    if ((b & 3) == 3) {
        g.raw[0x2B6D] |= 0x40;
        g.raw[0x2B6A] |= 0x40;
    }
}

/* placement click, land 3, after the action was done (0x2E633) */
static void land3_click(int c, int r, unsigned sel)
{
    int nc[8], nr[8], i;
    if ((quest_bits() & 3) == 3)
        return;
    if (!(quest_bits() & 8) && kind_at(c, r) == 2) {
        map_neighbours(c, r, nc, nr);
        for (i = 0; i < 8; i++)
            if ((g.occ[nr[i] + 2][nc[i] + 2] & 0x3F) == 0x1E) {
                stand_wake(nc[i], nr[i]);
                if (quest_bits() & 8) {
                    g.flags |= GS_NOCOST;
                    terrain_set(nc[i], nr[i], 0);
                    g.flags &= ~GS_NOCOST;
                }
                return;
            }
        return;
    }
    if (sel <= 1)
        return;
    if (quest_bits() & 8) {
        map_neighbours(c, r, nc, nr);
        for (i = 0; i < 8; i++)
            if ((g.occ[nr[i] + 2][nc[i] + 2] & 0x3F) == 0x1E) {
                stand_given(sel);
                if (sel > 8 && sel < 0x0C) {
                    int k = object_at_cell(c, r, OBJ_NONE, sel + 0x16);
                    if (k != OBJ_NONE) {
                        object_destroyed(&g_obj[k]);
                        g_obj[k].life = 1;
                        g_obj[k].death = 0;
                    }
                }
                break;
            }
    }
    if (sel > 8 && sel < 0x0C) {
        quest_set(quest_bits() & ~(1u << (sel - 4)));
        g.raw_extra[0x5E] = 0;
        g.raw_extra[0x5F] = 0;
    }
}

/* 0x19228: puts `kind` on cell (c, r) (0 = clears it), making its object. With GS_NOCOST
   the placing rules and prices are skipped. Returns 0 when refused. */
int cell_put(int c, int r, unsigned kind)
{
    unsigned t = kind_at(c, r);
    int old, k = OBJ_NONE;
    Obj *o;
    if (t == 5)
        return 0;
    old = occupant(c, r);
    if (old != OBJ_NONE && kind != 0 && kind != 0x1A)
        return 0;
    if (!(g.flags & GS_NOCOST)) {
        /* the placing rules of the placement view */
        if (kind < 5) {
            if (kind < 2) {
                if (kind == 0 && old == OBJ_NONE)
                    return 0;
            } else if (kind == 4) {
                if (t == 2 || t == 3 || ex16(EX_KIND4) > 0x13)
                    return 0;
            } else {
                if (kind == 2 && (ex16(0x10) > 0x1D || t == 1))
                    return 0;
                if (t == 2 || t == 3 || ex16(EX_GUARDS) > 0x13)
                    return 0;
            }
        } else if (kind == 5) {
            if (t != 0 || ex16(EX_WALL5) > 99)
                return 0;
        } else if (kind == 6) {
            if (t != 0 || ex16(EX_WALL6) > 99)
                return 0;
        } else if (kind < 9) {
            if ((t != 0 && t != 6) || ex16(EX_TREES) + ex16(EX_TREES7) > 399)
                return 0;
        } else if (kind > 0x0B) {
            if (kind < 0x0F) {
                if (t == 1 || t == 2 || t == 3 || ex16(EX_GUARDS) > 0x13)
                    return 0;
            } else if (kind > 0x1E && kind < 0x22 && (t == 2 || t == 3))
                return 0;
        }
    }
    if (old != OBJ_NONE) {
        g_obj[old].think = 0;
        g_obj[old].after = 0;
        g_obj[old].death = 0;
        object_destroyed(&g_obj[old]);
    }
    g.occ[r + 2][c + 2] = (uint8_t)kind;
    switch (kind) {
    case 0:
    case 1:
        break;
    case 2:
        if (money_add(-100) && (k = cow_new(0)) != OBJ_NONE)
            ex16_add(0x10, 1);          /* 0x6BACC */
        break;
    case 3:
    case 4:
        if (money_add(kind == 3 ? -30 : -60) && (k = guard_make_0(kind)) != OBJ_NONE)
            ex16_add(kind == 3 ? EX_GUARDS : EX_KIND4, 1);
        break;
    case 5:
    case 6:
        if (money_add(kind == 5 ? -5 : -20) && (k = wall_new(kind, c, r)) != OBJ_NONE)
            ex16_add(kind == 5 ? EX_WALL5 : EX_WALL6, 1);
        break;
    case 7:
    case 8:
        if (kind == 8 || money_add(-1)) {
            if (kind == 8) {
                k = obj_new(2, 0x1100);
                if (k != OBJ_NONE) {
                    g_obj[k].kind = 0;
                    tree_parts(&g_obj[k], c, r);
                }
            } else
                k = sapling_new(c, r);
            if (k != OBJ_NONE)
                ex16_add(kind == 8 ? EX_TREES : EX_TREES7, 1);
        }
        break;
    case 9: case 10: case 11:
        k = crop_new(c, r);
        break;
    case 12: case 13: case 14:
        k = house_new(kind - 12);
        break;
    case 0x1A:
        k = weed_new();
        break;
    case 0x1B:
        k = nest_new();
        break;
    case 0x1E: case 0x1F: case 0x20: case 0x21:
        k = piece_new(kind);
        break;
    case 0x19:                          /* 0x19629: for 20, a drop made at the cell */
        if (money_add(-20) && g_chauncey >= 0) {
            Obj *ch = &g_obj[g_chauncey], *b;
            int16_t ox = ch->x, oy = ch->y;
            ch->x = (int16_t)(c * 32);
            ch->y = (int16_t)((r * 2 + (c & 1)) * 32);
            b = item_drop(ch, 0x19);
            ch->x = ox;
            ch->y = oy;
            k = b ? (int)(b - g_obj) : OBJ_NONE;
            g.occ[r + 2][c + 2] = 0;
        }
        break;
    default:
        step_unsupported("object on a cell (0x19228: guards, walls, items)");
        break;
    }
    if (k == OBJ_NONE) {
        g.occ[r + 2][c + 2] = 0;
        if (kind != 0)
            return 0;
        return 1;
    }
    o = &g_obj[k];
    if (o->coll == 0)
        o->coll = 3;
    if (kind != 0x1A && kind != 0x19)
        o->death = 2;
    o->kind = (uint8_t)kind;
    o->x = (int16_t)(c * 32);
    o->y = (int16_t)((r * 2 + (c & 1)) * 32);
    life_of(o);
    obj_link_after(k, g_obj_cur);
    if (g_obj_cur != OBJ_NONE)
        o->flags |= OF_MOVED;
    else
        obj_resort(k, 0);
    return 1;
}

/* ---- fields around houses ---- */

static int16_t fl_c[4], fl_r[4];        /* 0x7FD2C: free cells found for new fields */
static unsigned fl_n;                   /* 0x7FD3C */

/* 0x1C754: walks round cell (c, r) and on along the field cells of the house kind `t`
   (0xFF: any), marking cells it passed (occ 0x40); counts the field cells (marks them
   0x80) down from `left` and notes up to 4 free grass cells. Returns what is left. */
static unsigned field_walk(unsigned t, int c, int r, unsigned left)
{
    int nc[8], nr[8];
    unsigned own, seen = 0, used = 0, idx = 1, step = 2;
    if (occ_at6(c, r) == t + 12)
        own = (t + 7) & 0xFF;
    else
        own = kind_at(c, r);
    map_neighbours(c, r, nc, nr);
    for (;;) {
        unsigned bit;
        while (seen & (1u << idx)) {
            idx = (idx + 1) % 8;
            step = 1;
        }
        bit = 1u << idx;
        seen |= bit;
        if (nc[idx] >= 0 && nr[idx] >= 0 && nc[idx] < 80 && nr[idx] < 40 &&
            !(g.occ[nr[idx] + 2][nc[idx] + 2] & 0x40)) {
            uint8_t *oc = &g.occ[nr[idx] + 2][nc[idx] + 2];
            unsigned k = kind_at(nc[idx], nr[idx]);
            if (k == 0 && ((*oc & 0x3F) == 0 || ((*oc & 0x3F) == 8 && t == 0xFF))) {
                if (fl_n < 4) {
                    fl_c[fl_n] = (int16_t)nc[idx];
                    fl_r[fl_n] = (int16_t)nr[idx];
                    fl_n++;
                    used |= bit;
                }
            } else if (own >= 7 && k == own && (*oc & 0x3F) == 0) {
                if (!(*oc & 0x80)) {
                    *oc |= 0x80;
                    left = (left - 1) & 0xFFFF;
                    if (left == 0)
                        return 0;
                }
                used |= bit;
            }
            if (used & bit) {
                *oc |= 0x40;
                if (step == 2) {
                    idx = (idx - 2) & 0xFFFF;
                    step = 1;
                }
            }
        }
        idx = ((idx & 0xFFFF) + step) % 8;
        if (seen == 0xFF)
            break;
    }
    if (used) {
        for (idx = 1; idx != 8; idx += 2) {
            if (idx > 8)
                idx = 0;
            if ((used & (1u << idx)) &&
                (left = field_walk(t, nc[idx], nr[idx], left)) == 0)
                return 0;
        }
    }
    return left;
}

/* 0x1C9E4: the fields of a house of kind t at (c, r). mode 0: sow new fields, 1: count,
   2: reserve (occ 0x80), 3: score a place for a new house (smaller is better) */
static unsigned house_fields(unsigned t, int c, int r, unsigned mode)
{
    static const uint8_t want[3] = { 2, 4, 1 };     /* 0x1C74C */
    static const uint8_t sow[3] = { 1, 2, 1 };      /* 0x1C74F */
    unsigned who = t, n, i, score = 0;
    int cc, rr;
    if (mode == 3 || (mode == 2 && occ_at6(c, r) == 0))
        who = 0xFF;
    fl_n = 0;
    n = field_walk(who, c, r, want[t]);
    if (n != 0 && mode != 1) {
        if (mode == 0 && n > sow[t])
            n = sow[t];
        if (fl_n < n)
            n = fl_n;
        for (i = 0; i < n; i++) {
            int fc = fl_c[i], fr = fl_r[i];
            if (mode == 0) {
                g.flags |= GS_NOCOST;
                map_set_kind(fc, fr, t + 7);
                g.flags &= ~GS_NOCOST;
            }
            if (mode != 3)
                g.occ[fr + 2][fc + 2] |= 0x80;
            else {
                int d = c - fc;
                if (d < 0)
                    d = -d;
                score += (unsigned)(((d - 1) / 2) * 2);
                d = r - fr;
                if (d != 0) {
                    if (d < 0)
                        d = -d;
                    score += (unsigned)((d - 1) * 2);
                }
                if (g.occ[fr + 2][fc + 2] & 0x80)
                    score += 2;
                if (occ_at6(fc, fr) >= 7 && occ_at6(fc, fr) <= 8)
                    score++;
            }
        }
    }
    score += (unsigned)((want[t] - n) << 4);
    for (rr = 0; rr < 40; rr++)
        for (cc = 0; cc < 80; cc++)
            if (g.occ[rr + 2][cc + 2] & 0x40) {
                g.occ[rr + 2][cc + 2] &= 0xBF;
                if (kind_at(cc, rr) >= 7)
                    score += 4;
            }
    return score & 0xFFFF;
}

static int is_house(int c, int r)
{
    unsigned k = occ_at6(c, r);
    return k >= 12 && k < 15;
}

/* 0x1AC10: score + houses near (c, r) (0x40 next to it, 8 two or three cells away);
   stops as soon as it reaches `best` */
static unsigned house_crowd(int c, int r, unsigned s, unsigned best)
{
    int n1c[8], n1r[8], n2c[8], n2r[8], n3c[8], n3r[8], i, j, k;
    map_neighbours(c, r, n1c, n1r);
    for (i = 0; i < 8; i++) {
        if (is_house(n1c[i], n1r[i]) && (s = (s + 0x40) & 0xFFFF) >= best)
            return s;
        map_neighbours(n1c[i], n1r[i], n2c, n2r);
        for (j = 0; j < 8; j++) {
            if (!in_array(n2c[j], n2r[j]))
                continue;
            if (is_house(n2c[j], n2r[j]) && (s = (s + 8) & 0xFFFF) >= best)
                return s;
            map_neighbours(n2c[j], n2r[j], n3c, n3r);
            for (k = 0; k < 8; k++)
                if (in_array(n3c[k], n3r[k]) && is_house(n3c[k], n3r[k]) &&
                    (s = (s + 8) & 0xFFFF) >= best)
                    return s;
        }
    }
    return s;
}

/* 0x1AD8C: builds a house of kind t next to a path at the best scoring place */
static int house_build(unsigned t)
{
    unsigned best = 0xFFFF;
    int r, c, bc = 0, br = 0;
    for (r = 0; r < 40; r++)
        for (c = 0; c < 80; c++) {
            int nc[8], nr[8], i;
            if (kind_at(c, r) != 1)
                continue;
            map_neighbours(c, r, nc, nr);
            for (i = 0; i < 8; i++) {
                unsigned k, s, v;
                if (nc[i] <= 0 || nr[i] <= 0 || nc[i] >= 0x4F || nr[i] >= 0x27 ||
                    occ_at6(nc[i], nr[i]) != 0)
                    continue;
                k = kind_at(nc[i], nr[i]);
                if (k != 0 && k != 4 && k != 6)
                    continue;
                s = (g.occ[nr[i] + 2][nc[i] + 2] & 0x80) != 0;
                if (k == 0)
                    s = (s + house_fields(t, nc[i], nr[i], 3)) & 0xFFFF;
                else
                    s++;
                v = house_crowd(nc[i], nr[i], s, best);
                if (v < best) {
                    best = v;
                    bc = nc[i];
                    br = nr[i];
                }
            }
        }
    if (best == 0xFFFF)
        return 0;
    house_fields(t, bc, br, 2);
    cell_put(bc, br, t + 12);
    return 1;
}

/* 0x1D6D4: the fields of all houses (mode as house_fields; 4: none), then the reserve
   marks are cleared (mode 1: fields left without a house go back to grass) */
void houses_fields(unsigned mode)
{
    int r, c;
    if (mode != 4)
        for (r = 0; r < 40; r++)
            for (c = 0; c < 80; c++)
                if (is_house(c, r))
                    house_fields(occ_at6(c, r) - 12, c, r, mode);
    if (mode == 2)
        return;
    for (r = 0; r < 40; r++)
        for (c = 0; c < 80; c++) {
            uint8_t *o = &g.occ[r + 2][c + 2];
            if (*o & 0x80)
                *o &= 0x7F;
            else if (mode == 1 && kind_at(c, r) > 6 && (*o & 0x3F) == 0)
                map_set_kind(c, r, 0);
        }
}

/* ---- paths ---- */

/* 0x1DF0C: from path cell (c, r) the path goes on to its odd neighbour i where it would
   not touch other path cells sideways; returns 1 and the cell when it did */
static int path_step(int c, int r, int16_t out[2])
{
    int n0c[8], n0r[8], n1c[8], n1r[8], n2c[8], n2r[8], i;
    if (kind_at(c, r) != 1)
        return 0;
    map_neighbours(c, r, n0c, n0r);
    for (i = 1; i < 8; i += 2) {
        int ac = n0c[i], ar = n0r[i];
        unsigned t = kind_at(ac, ar), o;
#define P(a, j) (kind_at(a##c[(j) & 7], a##r[(j) & 7]) == 1)
        if (t == 1 || t == 2 || t == 3)
            continue;
        o = occ_at6(ac, ar);
        if ((o >= 12 && o < 15) || o == 2 || o == 0x1E || (o >= 0x1F && o <= 0x21))
            continue;
        if (P(n0, i + 1) && P(n0, i + 2))
            continue;
        if (P(n0, i - 1) && P(n0, i - 2))
            continue;
        map_neighbours(ac, ar, n1c, n1r);
        if (P(n1, i - 1) && P(n1, i + 5))
            continue;
        if (P(n1, i + 1) && P(n1, i + 3))
            continue;
        map_neighbours(n1c[(i + 2) & 7], n1r[(i + 2) & 7], n2c, n2r);
        if (P(n2, i + 2) && P(n2, i + 4))
            continue;
        if (P(n2, i) && P(n2, i + 2))
            continue;
        map_neighbours(n1c[(i + 6) & 7], n1r[(i + 6) & 7], n2c, n2r);
        if (P(n2, i + 4) && P(n2, i + 6))
            continue;
        if (P(n2, i) && P(n2, i + 6))
            continue;
#undef P
        if ((o >= 7 && o <= 8) || (o >= 9 && o < 12) || (o >= 5 && o <= 6)) {
            int k = occupant(ac, ar);
            cell_put(ac, ar, 0);
            if (k != OBJ_NONE) {
                obj_unlink(k);
                obj_free(k);
            }
        }
        map_set_kind(ac, ar, 1);
        out[0] = (int16_t)ac;
        out[1] = (int16_t)ar;
        return 1;
    }
    return 0;
}

/* 0x1E40C: path_step over a rectangle, by rows (by_row = 0) or by columns */
static int path_scan(int c0, int r0, int c1, int r1, int dc, int dr, int16_t out[2], int by_col)
{
    int c, r;
    if (!by_col) {
        for (c = c0; c != c1; c = (int16_t)(c + dc))
            for (r = r0; r != r1; r = (int16_t)(r + dr))
                if (path_step(c, r, out))
                    return 1;
    } else {
        for (r = r0; r != r1; r = (int16_t)(r + dr))
            for (c = c0; c != c1; c = (int16_t)(c + dc))
                if (path_step(c, r, out))
                    return 1;
    }
    return 0;
}

/* 0x1E494: the paths grow by 5 cells per house beyond the first 9 path cells, from random
   points of their bounding box, 30 failed tries in a row end it */
static void paths_grow(void)
{
    unsigned cmin = 0xFFFF, cmax = 0, rmin = 0xFFFF, rmax = 0;
    int houses = 0, paths = 0, left, fails = 0, r, c;
    g.flags |= GS_NOCOST;
    for (r = 0; r < 40; r++)
        for (c = 0; c < 80; c++) {
            if (kind_at(c, r) == 1) {
                paths++;
                if ((unsigned)c < cmin)
                    cmin = (unsigned)c;
                else if ((unsigned)c > cmax)
                    cmax = (unsigned)c;
                if ((unsigned)r < rmin)
                    rmin = (unsigned)r;
                else if ((unsigned)r > rmax)
                    rmax = (unsigned)r;
            } else if (is_house(c, r))
                houses++;
        }
    left = (int16_t)(houses * 5 - (paths - 9));
    while (left > 0) {
        uint32_t v = rnd(), bits;
        int16_t at[2];
        int cr = (int)((v & 0xFF) % (cmax - cmin + 1) + cmin);
        int rr = (int)(((v >> 8) & 0xFF) % (rmax - rmin + 1) + rmin);
        int a, e, b, f, sx, sy;
        bits = v >> 16;
        if (bits & 1) {
            sx = -1;
            if (bits & 2) { a = (int)cmax; e = cr; } else { a = cr; e = (int)cmin; }
        } else {
            sx = 1;
            if (bits & 2) { a = (int)cmin; e = cr; } else { a = cr; e = (int)cmax; }
        }
        if (bits & 4) {
            sy = -1;
            if (bits & 8) { b = (int)rmax; f = rr; } else { b = rr; f = (int)rmin; }
        } else {
            sy = 1;
            if (bits & 8) { b = (int)rmin; f = rr; } else { b = rr; f = (int)rmax; }
        }
        a = (int16_t)a; e = (int16_t)e; b = (int16_t)b; f = (int16_t)f;
        if (path_scan(a, b, e, f, sx, sy, at, bits & 0x10) ||
            path_scan(e, b, a, f, -sx, sy, at, bits & 0x20) ||
            path_scan(e, f, a, b, -sx, -sy, at, bits & 0x40) ||
            path_scan(a, f, e, b, sx, -sy, at, bits & 0x80)) {
            unsigned ac = (uint16_t)at[0], ar = (uint16_t)at[1];
            if (ac < cmin)
                cmin = ac;
            else if (ac > cmax)
                cmax = ac;
            if (ar < rmin)
                rmin = ar;
            else if (ar > rmax)
                rmax = ar;
            fails = 0;
            left--;
        } else if (++fails == 30)
            break;
    }
    g.flags &= ~GS_NOCOST;
}

/* 0x271C4: crops on the fields (terrain 7..9) that have none */
static void crops_on_fields(void)
{
    int r, c;
    for (r = 0; r < 40; r++)
        for (c = 0; c < 80; c++) {
            unsigned k = kind_at(c, r);
            if (k > 6 && occ_at6(c, r) == 0) {
                if (g.raw[0x2B78] == 14 && !(rnd() & 1))
                    continue;
                cell_put(c, r, k + 2);
            }
        }
    if (g.raw[0x2B78] == 14)
        g.raw[0x2B78] = 0;
}

/* 0x203AC: trees (occ 8) in the play area and one cell around get their objects */
static void area_trees(void)
{
    uint32_t keep = g.flags;
    int c0, r0, c1, r1, c, r;
    g.flags |= GS_NOCOST | 2;
    world_to_cell(g.area_x, g.area_y >> 1, &c0, &r0);
    world_to_cell((int16_t)(g.area_x + g.area_w - 1), (int16_t)((g.area_h + g.area_y - 1) >> 1),
                  &c1, &r1);
    for (r = (int16_t)(r0 - 1); r <= (int16_t)(r1 + 1); r++)
        for (c = (int16_t)(c0 - 1); c <= (int16_t)(c1 + 1); c++)
            if (occ_at6(c, r) == 8)
                cell_put(c, r, 8);
    g.flags = keep;
}

/* 0x2047C: the play area grows by (dw, dh) around its centre, kept inside the land */
void area_grow(int dw, int dh)
{
    if (dw || dh) {
        g.area_x = (int16_t)(g.area_x - dw / 2);
        g.area_w = (int16_t)(g.area_w + dw);
        g.area_y = (int16_t)(g.area_y - dh / 2);
        g.area_h = (int16_t)(g.area_h + dh);
    }
    if (g.area_w + g.area_x > 0xA00)
        g.area_x = (int16_t)(0xA00 - g.area_w);
    if (g.area_y + g.area_h > 0xA00)
        g.area_y = (int16_t)(0xA00 - g.area_h);
    if (g.area_x < 0) {
        g.area_w = (int16_t)(g.area_w - g.area_x);
        g.area_x = 0;
    }
    if (g.area_y < 0) {
        g.area_h = (int16_t)(g.area_h - g.area_y);
        g.area_y = 0;
    }
    if (g.area_w > 0xA00)
        g.area_w = 0xA00;
    if (g.area_h > 0xA00)
        g.area_h = 0xA00;
    wr_le16(g.raw + 0x2B70, (uint16_t)g.area_x);
    wr_le16(g.raw + 0x2B72, (uint16_t)g.area_y);
    wr_le16(g.raw + 0x2B74, (uint16_t)g.area_w);
    wr_le16(g.raw + 0x2B76, (uint16_t)g.area_h);
    area_trees();
}

/* 0x18264: decorations (kind 0x18) on free open ground up to 40 */
void decorations_add(unsigned have)
{
    unsigned n, tries = 0;
    if (have >= 0x28)
        return;
    n = 0x28 - have;
    do {
        int k = obj_new(2, 0x1140);
        Obj *o;
        if (k == OBJ_NONE)
            continue;
        o = &g_obj[k];
        obj_link(k, OBJ_NONE);
        o->life = 1;
        o->part[1] = part_with_frame(g_anim_land6 + 3, rnd() & 0xFFFF);
        o->kind = 0x18;
        o->height = 1;
        for (;;) {
            int c, r;
            o->x = (int16_t)(rnd() % 0xA00);
            o->y = (int16_t)(rnd() % 0xA00);
            if (world_to_cell(o->x, o->y >> 1, &c, &r) < 0 ||
                (kind_at(c, r) != 0 && kind_at(c, r) != 6) || occ_at6(c, r) != 0) {
                if (++tries < 100)
                    continue;
            }
            if (tries >= 100 || obj_resort(k, 0) == OBJ_NONE)
                break;
        }
    } while (tries < 100 && --n != 0);
}

/* 0x16C48: the start of a season: the castle cell and its neighbours become path, the
   guards are paid (some leave when the money does not reach), the season advances,
   1-3 houses are built with their fields, the paths grow, crops stand on the fields and
   the play area grows. */
void season_begin(void)
{
    int c, r, nc[8], nr[8], i, cost, houses;
    Obj *o;
    g.flags |= GS_NOCOST;
    world_to_cell(0x500, 0x280, &c, &r);
    map_neighbours(c, r, nc, nr);
    for (i = -1; i < 8; i++) {
        int cc = i < 0 ? c : nc[i], rr = i < 0 ? r : nr[i], k;
        if (kind_at(cc, rr) == 1)
            continue;
        k = occupant(cc, rr);
        if (k != OBJ_NONE) {
            object_destroyed(&g_obj[k]);
            obj_unlink(k);
            obj_free(k);
        }
        map_set_kind(cc, rr, 1);
    }
    cost = ex16(EX_KIND4) * 0x3C + ex16(EX_GUARDS) * 0x1E;
    if (g.raw[0x2B78] == 4)
        cost = (int)((unsigned)(cost * 3) / 2);
    for (;;) {
        int k = g_obj_head;
        while (k != OBJ_NONE) {
            int next = g_obj[k].down;
            o = &g_obj[k];
            life_of(o);
            if ((o->kind == 4 && g.raw[0x2B78] == 3) ||
                ((int)g.money < cost && o->kind > 2 && o->kind < 5 && (rnd() & 7) == 0)) {
                int each = o->kind == 3 ? 0x1E : 0x3C;
                if (g.raw[0x2B78] == 4)
                    each = (int)((unsigned)(each * 3) / 2);
                cost -= each;
                object_destroyed(o);
                obj_unlink(k);
                obj_free(k);
            }
            k = next;
        }
        if (cost <= (int)g.money)
            break;
    }
    g.flags &= ~GS_NOCOST;
    if (cost > 0)
        money_add(-cost);
    houses = g.raw[0x2B78] == 6 ? 3 : g.raw[0x2B78] == 8 ? 1 : 2;
    g.season++;
    houses_fields(2);
    do
        house_build((unsigned)(g.season % 3));
    while (--houses != 0);
    houses_fields(4);
    g.raw_extra[0x5B] = 0;              /* 0x227C0(0): the hint hook (0x607C8) */
    paths_grow();
    houses_fields(0);
    crops_on_fields();
    area_grow(0x100, 0x80);
}

/* ---- changing the terrain ---- */

/* 0x1BD54: may cell (c, r) get terrain `*kind`? Outside the placement view (or while
   g_state bit 31 is set) everything is allowed and the kind gets +10: no price. In the
   placement view a road (1) or kind-6 cell, a cell already of that kind or with an
   object stays; water (2), road (1) and filling water in (0 on 2) need a diagonal
   neighbour of the same kind (filling: one that is not water, unless the land's water
   is frozen). */
static int terrain_may(int c, int r, unsigned *kind)
{
    int nc[8], nr[8], i;
    unsigned t;
    map_neighbours(c, r, nc, nr);
    if (!(g.flags & 0x40) || (g.flags & 0x80000000u)) {
        *kind += 10;
        return 1;
    }
    t = kind_at(c, r);
    if (*kind == t || t == 1 || t == 6 || occupant(c, r) != OBJ_NONE)
        return 0;
    if (*kind == 1 || *kind == 2 || (t == 2 && *kind == 0)) {
        for (i = 1; i < 8; i += 2) {
            unsigned n = in_array(nc[i], nr[i]) ? kind_at(nc[i], nr[i]) : 0;
            if (n == *kind)
                break;
            if (*kind == 0 && n != 2 && !(g.land == 4 && (g.season & 3) != 1))
                break;
        }
        if (i > 7)
            return 0;
    }
    return 1;
}

/* 0x1BC78: fire or a blast melts snow (terrain 6 -> 0, free of cost): on the cell itself
   and on each snowy neighbour with a chance of one half */
void snow_melt(int c, int r)
{
    uint32_t keep = g.flags;
    int nc[8], nr[8], i;
    g.flags |= GS_NOCOST;
    if ((g.map[r + 2][c + 2] & 0x0F) == 6)
        terrain_set(c, r, 0);
    map_neighbours(c, r, nc, nr);
    for (i = 0; i < 8; i++)
        if (nc[i] > -2 && nr[i] > -2 && nc[i] < 0x51 && nr[i] < 0x29 &&
            (g.map[nr[i] + 2][nc[i] + 2] & 0x0F) == 6 && (rnd() & 1))
            terrain_set(nc[i], nr[i], 0);
    g.flags = keep;
}

/* 0x1BED4: cell (c, r) gets terrain `kind`; in the placement view kinds 0..3 cost the
   price at 0x1AF74 (10, nothing for a road). The edge bytes of the cell and of its
   neighbours follow. Returns 0 when refused. */
int terrain_set(int c, int r, unsigned kind)
{
    int nc[8], nr[8], i;
    unsigned e = 0;
    if (!terrain_may(c, r, &kind))
        return 0;
    if (kind < 4) {
        const uint8_t *t = exe_data(0x1AF74, 8);
        if (!t || !money_add(rd_les16(t + 2 * kind)))
            return 0;
    }
    kind %= 10;
    map_neighbours(c, r, nc, nr);
    for (i = 0; i < 8; i++) {
        uint16_t *m;
        if (nc[i] < -2 || nr[i] < -2 || nc[i] >= MAP_W + 2 || nr[i] >= MAP_H + 2)
            continue;
        m = &g.map[nr[i] + 2][nc[i] + 2];
        if ((*m & 0x0F) == kind)
            *m &= (uint16_t)~(0x100u << ((i + 4) & 7));
        else {
            *m |= (uint16_t)(0x100u << ((i + 4) & 7));
            e |= 1u << i;
        }
    }
    g.map[r + 2][c + 2] = (uint16_t)(e << 8 | kind);
    return 1;
}

/* 0x2E85B: the shovel on land 2's mud (terrain 6) that cannot become water digs: on
   the cell drawn by the land generator (0x6BAB6) the treasure is found once (the phase's
   music stops, the story picture, the phase's music again: g_state 0x800); a buried
   coin (kind 0x1C, a hopper's) on the cell gives 25..300 and shows its worth. */
static void dig(int c, int r)
{
    static const int16_t worth[6] = { 25, 50, 100, 150, 200, 300 };    /* 0x2D998 */
    int k;
    snd_pick(snd(snd_land_bank(), 2), 0, 0, 2);
    if (!(g.raw[0x2B6D] & 1) && c == (int16_t)rd_le16(g.raw + 0x2B7E) &&
        r == (int16_t)rd_le16(g.raw + 0x2B80)) {
        g.raw[0x2B6D] |= 1;
        g.raw[0x2B6A] |= 1;
        music_stop();                   /* 0x10220(1) */
        snd_stop_all();
        segue_story(1, 0);              /* 0x199F8(1) */
        g.flags |= 0x800;
    }
    k = object_at_cell(c, r, OBJ_NONE, 0x1C);
    if (k != OBJ_NONE) {
        Obj *o = &g_obj[k];
        unsigned i;
        snd_queue(snd(SND_UI, 6), 0, 0, 2);
        i = rnd() % 6;
        if (!(g.flags & 0x80000000u) && (worth[i] >= 0 || (uint32_t)-worth[i] <= g.money))
            g.money += (uint32_t)(int32_t)worth[i];
        o->life = 0x14;
        o->kind = 0;
        o->flags = (uint16_t)((o->flags & ~0x2000u) | OF_DYING | OF_FRAME);
        o->part[1] = part_with_frame(g_anim_items + 2, (i + 1) * 10 - 1);
    }
}

/* 0x2E314: button 1 in the placement view at world (x, y / 2). An object on the cell is
   sold (a crop only when the shovel is not selected), else the selected item is used:
   shovel (0) digs water out of grass or kind 6 and fills water, kind 3/5/7/8/9 cells
   back to grass, kind 4 costs 10 and goes away one time in four; 1 makes kind 3 out of
   grass; 2..7 put cows, guards, walls and saplings; 8 is kind 0x19. Returns 1 when
   something was done (the original plays a sound either way). */
int placement_click(int x, int y)
{
    int c, r, k;
    unsigned t, sel = g.raw_extra[0x5E], kind;
    if (x < g.area_x || x >= g.area_x + g.area_w ||
        y * 2 < g.area_y || y * 2 >= g.area_y + g.area_h || world_to_cell(x, y, &c, &r) < 0) {
        snd_queue(snd(SND_UI, 5), 0, 0, 2);             /* 0x2E839 */
        return 0;
    }
    t = kind_at(c, r);
    k = occupant(c, r);
    if (k != OBJ_NONE) {
        Obj *o = &g_obj[k];
        if (o->kind == 0x1B) {
            nest_click(o);
            g.raw_extra[0x5F] = (uint8_t)sel;
            return 0;
        }
        if (o->kind >= 0x1F && o->kind < 0x22) {
            /* a piece is picked up: held (raw 0x2B66 bit 5..7), the item menu opens on it */
            quest_set(quest_bits() | 1u << (o->kind - 0x1A));
            menu_open_on(o->kind - 0x16);
            o->think = 0;
            o->after = 0;
            o->death = 0;
            object_destroyed(o);
            return 1;
        }
        if (!(o->kind < 9 || o->kind == 0x1A || (o->kind < 0x0C && sel == 0))) {
            g.raw_extra[0x5F] = (uint8_t)sel;
            return 0;
        }
        o->think = 0;
        o->after = 0;
        o->death = 0;
        object_destroyed(o);
        if (sel != 0 || o->kind < 9 || o->kind == 0x1A) {
            g.raw_extra[0x5F] = (uint8_t)sel;
            return 1;
        }
    }
    switch (sel) {
    case 0:
        switch (t) {
        case 3: case 5: case 7: case 8: case 9:
            k = terrain_set(c, r, 0);
            break;
        case 4:
            if ((rnd() & 3) == 0)
                k = terrain_set(c, r, 0);
            else {
                if (!(g.flags & 0x80000000u) && g.money >= 10)
                    g.money -= 10;
                k = 0;
            }
            break;
        case 0: case 2: case 6:
            kind = 2 - (t == 6 ? 0 : t);
            k = terrain_set(c, r, kind);
            break;
        default:
            k = 0;
            break;
        }
        break;
    case 1:
        k = t == 0 ? terrain_set(c, r, 3) : 0;
        break;
    default:
        k = cell_put(c, r, sel == 8 ? 0x19 : sel > 8 && sel < 0x0C ? sel + 0x16 : sel);
        break;
    }
    g.raw_extra[0x5F] = (uint8_t)sel;
    if (!k) {
        if (g.land == 2 && sel == 0 && t == 6)
            dig(c, r);
        else
            snd_queue(snd(SND_UI, 5), 0, 0, 2);         /* 0x2E839 */
        return 0;
    }
    if (sel >= 9)                                       /* 0x2E5CA */
        snd_queue(snd(g_snd_game, 7), 0, 0, 2);
    else if (sel != 8)
        snd_queue(snd(sel == 2 ? SND_UI : g_snd_game, sel), 0, 0, 2);
    if (g.land == 3)
        land3_click(c, r, sel);
    return k;
}

/* after 0x15 (0x196EC): in the placement view, each period, weeds standing on grass
   spread with a chance of 3 in 10 to each diagonal neighbour inside the area that is
   grass-like (terrain 0 or above 6) and empty or a field, while there were fewer than 10
   at the start of the phase; when they spread the old ones die and leave their cell as
   bare ground (terrain 5, free). Weeds on other terrain die. Else the next frame on the
   timer. */
void weed_after(Obj *o)
{
    if ((o->flags & OF_PERIOD) && (g.flags & 0x40) && !(g.prev_flags & 0x800) &&
        g.raw[0x2B78] != 13 && ex16(0x2C) < 10) {
        int c, r, nc[8], nr[8], i, spread = 0;
        unsigned t;
        world_to_cell(o->x, o->y >> 1, &c, &r);
        t = kind_at(c, r);
        if (t != 0 && t < 7) {
            object_destroyed(o);
            return;
        }
        map_neighbours(c, r, nc, nr);
        for (i = 1; i < 8; i += 2) {
            int x, y;
            unsigned oc;
            if (nc[i] < -1 || nr[i] < -1 || nc[i] > 0x50 || nr[i] > 0x28)
                continue;
            t = kind_at(nc[i], nr[i]);
            if (t != 0 && t <= 6)
                continue;
            oc = g.occ[nr[i] + 2][nc[i] + 2] & 0x3F;
            if (oc != 0 && (oc < 9 || oc >= 0x0C))
                continue;
            if (rnd() % 10 >= 3)
                continue;
            x = nc[i] * 32;
            y = ((nc[i] & 1) + nr[i] * 2) * 32;
            if (x >= g.area_x && y >= g.area_y && x < g.area_x + g.area_w && y < g.area_y + g.area_h) {
                spread = 1;
                cell_put(nc[i], nr[i], 0x1A);
            }
        }
        if (spread) {
            object_destroyed(o);
            g.flags |= GS_NOCOST;
            terrain_set(c, r, 5);
            g.flags &= ~GS_NOCOST;
            return;
        }
    }
    if (o->flags & OF_TIMER)
        obj_set_parts(o, 2, part_next(o->part[1]), 0);
}
