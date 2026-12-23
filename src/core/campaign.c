/* A new game: making a land (0x28900 with 1, 0x27DCC) and the start of a phase of a land
   (land_run 0x10409): Chauncey (0x13928), the start of a season (0x16C48). */
#include "video.h"
#include "music.h"
#include "segue.h"
#include "sound.h"
#include "campaign.h"
#include "game.h"
#include "landgen.h"
#include "village.h"
#include "object.h"
#include "anim.h"
#include "rnd.h"
#include "le.h"
#include "items.h"
#include "tax.h"
#include "shop.h"
#include "menu.h"
#include "season.h"
#include "step.h"
#include "collide.h"
#include "hordling.h"
#include "msgbox.h"
#include "world.h"
#include "assets.h"

#include "../data/exe.h"

#include <stdio.h>
#include <string.h>

static void raw16(unsigned o, unsigned v) { wr_le16(g.raw + o, (uint16_t)v); }

/* 0x13928: Chauncey at the castle; in the placement phase he is hidden (think 0x12) */
static void chauncey_begin(void)
{
    Obj *o;
    int k = g_chauncey;
    if (k < 0) {
        k = obj_alloc();
        if (k < 0)
            return;
        g_obj[k].nparts = 3;
        g_chauncey = k;
        obj_link(k, OBJ_NONE);
    }
    o = &g_obj[k];
    o->flags = 0x0A08;
    o->part[0] = part_with_frame(SET_CHAUNCEY + 2, 0);
    o->part[1] = part_with_frame(SET_CHAUNCEY, 4);
    o->part[2] = 0;
    o->coll = 1;
    o->death = 0;
    o->shape = part_prev(part_with_frame(SET_CHAUNCEY + 1, 0));
    o->kind = 0x0F;
    o->life = (int16_t)rd_le16(g.raw + 0x2B7C);
    o->x = 0x500;
    o->y = 0x500;
    o->z = 0;
    o->px = o->x;
    o->py = o->y;
    o->pz = o->z;
    g.raw_extra[0x5E] = 0;                      /* 0x6BB1A: item selected */
    if (!(g.flags & 0x40)) {
        o->think = 1;
        o->after = 1;
        o->flags &= 0xCFBF;
        obj_push_apart(k, 0, 100, 1);
        item_use(0, 1);
    } else {
        o->think = 0x12;
        o->after = 0;
        o->flags |= 0x3040;
        obj_resort(k, 0);
    }
    wr_le16(g.raw_extra + 0x0C, 0);
    wr_le16(g.raw_extra + 0x0A, 0);
    wr_le16(g.raw_extra + 0x08, 0);
    g.raw[0x2B68] &= 0x7F;
    memset(g.raw_extra + 0x34, 0, 20);
    wr_le16(g.raw_extra + 0x34, 0x40);
}

/* a new game (main 0x109F4): cleared state, pointer in the middle (0x28E64) */
void game_new(void)
{
    memset(&g, 0, sizeof g);
    wr_le16(g.raw_extra + 0x48, 160);
    wr_le16(g.raw_extra + 0x4A, 100);
}

/* land_run 0x103BC for a land not loaded from a snapshot: the map seed, the land made
   (0x28900 with 1, 0x27DCC with 1), then the placement phase starts */
int land_new(unsigned land)
{
    g.map_seed = rnd();
    return land_make(land);
}

int land_make(unsigned land)
{
    int r, c;
    g.land = (uint16_t)land;
    objects_clear();                    /* 0x27D04: pool (0x10FD8), no Chauncey */
    if (land_generate())
        return -1;
    raw16(0x2B66, 0);                   /* 0x6BA9E */
    g.raw[0x2B78] = 0;                  /* 0x6BAB0: event */
    g.season = 0xFFFF;
    switch (land) {
    case 0:
        raw16(0x2B7C, 0x2A);            /* Chauncey's life */
        raw16(0x10, 0x14);              /* taxes */
        g.money = 0x19;
        g.raw[0x2B6D] |= 0x82;
        g.raw[0x2B69] |= 0x07;
        g.raw[0x2B6C] |= 0xAF;
        break;
    case 1:
        raw16(0x10, 100);
        g.raw[0x2B6C] |= 0x40;
        g.raw[0x2B6D] |= 0x0C;
        break;
    case 2:
        raw16(0x10, 100);
        g.raw[0x2B6C] |= 0x10;
        g.raw[0x2B6D] |= 0x10;
        break;
    case 3:
        raw16(0x10, 100);
        g.raw[0x2B6D] |= 0x21;
        break;
    case 4:
        raw16(0x10, 100);
        g.raw[0x2B6D] |= 0x40;
        break;
    }
    g.area_w = 0x182;
    g.area_h = 0x204;
    g.area_x = 0x43F;
    g.area_y = 0x3FE;
    area_grow(0, 0);
    wr_le16(g.raw_extra + 0, 0x960);    /* 0x2E9A8: the placement phase */
    g.flags |= 0x40;
    g.raw_extra[0x5D] = 0;              /* 0x26D10 */
    /* 0x27DCC(1): every cell set again (edge bits), objects for what stands on it */
    g.flags |= 0x80000002u;
    for (r = -2; r < MAP_H + 2; r++)
        for (c = -2; c < MAP_W + 2; c++) {
            unsigned o = g.occ[r + 2][c + 2] & 0x3F;
            map_set_kind(c, r, g.map[r + 2][c + 2] & 0x0F);
            if (o != 0 && o != 8)
                cell_put(c, r, o);
        }
    g.flags &= 0x7FFFFFFDu;
    decorations_add(0);
    return 0;
}

/* 0x16208: the hordlings of this season from the land's list (0x60B6C: per land, per
   season a list ended by 0xA0; byte = type << 5 | side << 3 | group size, type 6 repeats
   the next byte), with the extra hordlings of land 1 and of events 5 and 9. Makes the
   spawn list (0x6BB1C), its length (0x6BB18) and the types present (0x6BB16). */
void waves_make(void)
{
    uint8_t *list = g.raw_extra + 0x60;
    const uint8_t *tp = exe_data(0x60B6C + 4u * g.land, 4), *p;
    unsigned per[8] = { 0 }, n = 0, s, hf = 0, ev = g.raw[0x2B78];
    if (!tp)
        return;
    p = exe_data(rd_le32(tp) + g.land * 4u + 12, 1);
    if (!p)
        return;
    for (s = g.season; s != 0; s--)
        for (;;) {
            uint8_t b = *p++;
            if (b == 0xA0)
                break;
            if ((b >> 5) == 6)
                p++;
        }
    for (;;) {
        uint8_t b = *p++, b2;
        unsigned cnt;
        if (b == 0xA0)
            break;
        if ((b >> 5) == 6) {
            b2 = *p++;
            for (cnt = b & 0x1F; cnt != 0; cnt--) {
                list[n++] = b2;
                per[b2 >> 5]++;
                if (n == 30)
                    break;
            }
            hf |= 1u << (b2 >> 5);
        } else {
            per[b >> 5]++;
            list[n++] = b;
            hf |= 1u << (b >> 5);
        }
        if (n == 30)
            break;
    }
    if (g.land == 1 && (int16_t)rd_le16(g.raw + 0x2B66) > 0 && n < 30) {
        unsigned extra = (unsigned)(((int16_t)rd_le16(g.raw + 0x2B66) >> 3) & 0xFF);
        if (extra != 0) {
            if (extra + n > 30)
                extra = 30 - n;
            hf |= 0x10;
            do {
                unsigned b = rnd() & 0xFF;
                list[n++] = (uint8_t)((b & 3) << 3 | 0x80 | ((b >> 2) & 7));
            } while (--extra != 0);
        }
    }
    if (n == 0) {
        for (s = 0; s < 5; s++)
            list[n++] = 0;
        hf |= 1;
    }
    if (ev == 5) {
        unsigned t, i;
        for (t = 0; t < 5; t++) {
            if (per[t] < 2)
                per[t] = 0;
            else {
                unsigned x = (rnd() & 3) + 1;
                if ((int)(per[t] - x) < 1)
                    per[t]--;
                else
                    per[t] = x;
            }
        }
        for (i = 0; i < n; i = (i + 1) & 0xFF) {
            unsigned t = list[i] >> 5;
            if (per[t] != 0) {
                n--;
                list[i] = list[n];
                per[t]--;
                list[n] = 0xA0;
            }
        }
    } else if (n < 30 && ev == 9) {
        unsigned k = 0, q, t;
        for (t = 0; t < 5; t++)
            if (hf & (1u << t))
                k++;
        q = (rnd() & 7) + 3;
        if (q + n > 30)
            q = 30 - n;
        q = (q & 0xFF) / k;
        if (q == 0)
            q = 1;
        for (t = 0; t < 5 && n < 30; t++) {
            unsigned c;
            if (t == 3 || !(hf & (1u << t)))
                continue;
            for (c = q; c != 0 && n < 30; c = (c - 1) & 0xFF) {
                unsigned b = rnd() & 0xFF;
                list[n++] = (uint8_t)((b & 3) << 3 | t << 5 | ((b >> 2) & 7));
            }
        }
    }
    list[n] = 0xA0;
    g.raw_extra[0x5C] = (uint8_t)n;
    g.raw_extra[0x5A] = (uint8_t)hf;
}

/* 0x22064: the season's advice (res 21 blob land * 4 + season) under the land name */
static void season_message(void)
{
    const uint8_t *obj = pkg_asset(&ga.pkg, 0x2A00703u, 0);
    uint32_t n = 0;
    const uint8_t *t = obj ? pkg_blob(obj, g.land * 4 + g.season, &n) : 0;
    g_msg[0][0] = (char)0xFF;
    g_msg[0][1] = 0;
    if (n >= sizeof g_msg[2])
        n = sizeof g_msg[2] - 1;
    if (t)
        memcpy(g_msg[2], t, n);
    g_msg[2][n] = 0;
}

static unsigned exe16(uint32_t a)
{
    const uint8_t *p = exe_data(a, 2);
    return p ? rd_le16(p) : 0;
}

/* 0x1678C: a hordling of module `type` coming from side 0..3 (above, below, right,
   left of the play area), `dist` groups further out; placed again while it overlaps
   another object */
int hordling_new(unsigned type, unsigned side, unsigned dist)
{
    int k = obj_alloc(), hit;
    Obj *o;
    unsigned speed, lim;
    int16_t d;
    if (k < 0)
        return OBJ_NONE;
    o = &g_obj[k];
    o->nparts = 2;
    obj_link(k, OBJ_NONE);
    o->life = (int16_t)exe16(0x13DB2 + 2 * type);
    o->kind = (uint8_t)(type + 0x10);
    obj_set_timer(o, 0x14);
    obj_set_period(o, 1);
    o->death = 1;
    o->coll = 2;
    o->shape = part_prev(g_hmod[type].base + 1);
    o->part[1] = g_hmod[type].base;
    o->part[0] = g_hmod[type].base + 2;
    if (type == 3)
        hordling3_init(o);
    else if (type == 4)
        hordling4_init(o);
    else if (type == 7)
        hordling7_init(o);
    else {
        o->think = 2;
        if (type == 1 || type == 2)
            obj_set_timer(o, 10);
    }
    speed = exe16(0x606F4 + 2 * type);
    d = type == 3 ? 0x1900 : (int16_t)((int16_t)(dist * 0x50) * (int)(speed >> 7));
    lim = (speed << 8) / 0x180;
    do {
        int ax = g.area_x, ay = g.area_y, aw = g.area_w, ah = g.area_h;
        switch (side) {
        case 0:
            o->x = (int16_t)(ax + rnd() % (uint32_t)aw);
            o->y = (int16_t)(ay - (int)(rnd() % lim) - d / 2);
            break;
        case 1:
            o->x = (int16_t)(ax + rnd() % (uint32_t)aw);
            o->y = (int16_t)(ay + ah + (int)(rnd() % lim) + d / 2);
            break;
        case 2:
            o->x = (int16_t)(ax + aw + (int)(rnd() % lim) + d);
            o->y = (int16_t)(ay + rnd() % (uint32_t)ah);
            break;
        default:
            o->x = (int16_t)(ax - (int)(rnd() % lim) - d);
            o->y = (int16_t)(ay + rnd() % (uint32_t)ah);
            break;
        }
        o->px = o->x;
        o->py = o->y;
        hit = obj_resort(k, 0);
    } while (hit != OBJ_NONE);
    return k;
}

/* 0x16A48: the hordlings of the spawn list come; the message box tells how many */
static void hordlings_come(void)
{
    const uint8_t *p = g.raw_extra + 0x60;
    unsigned n = g.raw_extra[0x5C];
    anim_register_land(g.land, g.raw_extra[0x5A]);     /* 0x16548: hordling modules */
    for (; *p != 0xA0 && p < g.raw_extra + 0x60 + 0x40; p++) {
        unsigned type = *p >> 5;
        if (type == 4)
            type = g.land + 3;
        hordling_new(type, (*p & 0x18) >> 3, *p & 7);
    }
    g_msg[0][0] = (char)0xFF;
    g_msg[0][1] = 0;
    if (n == 1)
        snprintf(g_msg[2], sizeof g_msg[2], "1 Hordling approaches.");
    else
        snprintf(g_msg[2], sizeof g_msg[2], "%u Hordlings approach.", n);
    if (n)
        g.flags |= 0x80;
}

static int land_ok(int c, int r) { return c + 2 >= 0 && r + 2 >= 0 && c + 2 < MAPA_W && r + 2 < MAPA_H; }
static unsigned tk(int c, int r) { return g.map[r + 2][c + 2] & 0x0F; }
static unsigned ok6(int c, int r) { return g.occ[r + 2][c + 2] & 0x3F; }

/* the inner test of 0x1D090: a neighbour of a neighbour of kind `want` (land 2: a grown
   tree; land 3: terrain 2) not marked, one rnd() per neighbour ring */
static int near_kind(int c, int r, unsigned land)
{
    int nc[8], nr[8], mc[8], mr[8], i, j, found = 0;
    uint8_t b1, b2;
    map_neighbours(c, r, nc, nr);
    for (i = 0; i < 8; i++)
        g.occ[nr[i] + 2][nc[i] + 2] |= 0x40;
    b1 = (uint8_t)rnd();
    for (i = 0; i < 8 && !found; i++, b1 >>= 1) {
        if (((land == 2 && ok6(nc[i], nr[i]) == 8) || (land == 3 && tk(nc[i], nr[i]) == 2)) &&
            (b1 & 1)) {
            found = 1;
            break;
        }
        map_neighbours(nc[i], nr[i], mc, mr);
        b2 = (uint8_t)rnd();
        for (j = 0; j < 8 && !found; j++, b2 >>= 1)
            if (land_ok(mc[j], mr[j]) && !(g.occ[mr[j] + 2][mc[j] + 2] & 0x40) &&
                ((land == 2 && ok6(mc[j], mr[j]) == 8) || (land == 3 && tk(mc[j], mr[j]) == 2)) &&
                (b2 & 1))
                found = 1;
    }
    for (i = 0; i < 8; i++)
        g.occ[nr[i] + 2][nc[i] + 2] &= (uint8_t)~0x40;
    return found;
}

/* 0x1D090: the land changes with the season. At the start of a fight (0) lands 0, 1 and
   2 lose the terrain 6 (and land 2's trees on terrain > 1, terrain 3 at random) that has
   no tree (land 3: no terrain 2) near it; after a season (1) lands 2 and 3 grow terrain
   6 again where none of it is near. Event 14 instead: 0x1CE34. */
static void land_season(int after)
{
    unsigned land = g.land, use;
    int c, r;
    if (after && g.raw[0x2B78] == 14) {
        /* 0x1CE34: terrain 2 with more than 3 neighbours of another kind becomes 6 or 0
           at random (one rnd() per such cell, row by row) */
        int i, nc[8], nr[8];
        for (r = 0; r < MAP_H; r++)
            for (c = 0; c < MAP_W; c++) {
                unsigned other = 0;
                if (tk(c, r) != 2)
                    continue;
                map_neighbours(c, r, nc, nr);
                for (i = 0; i < 8; i++)
                    if (tk(nc[i], nr[i]) != 2)
                        other++;
                if (other > 3)
                    g.occ[r + 2][c + 2] |= 0x40;
            }
        for (r = 0; r < MAP_H; r++)
            for (c = 0; c < MAP_W; c++)
                if (g.occ[r + 2][c + 2] & 0x40) {
                    g.occ[r + 2][c + 2] &= (uint8_t)~0x40;
                    map_set_kind(c, r, (rnd() & 1) ? 0 : 6);
                }
        return;
    }
    if (!after && land < 2)
        use = 2;
    else if (land == 2 || land == 3)
        use = land;
    else
        return;
    for (r = 0; r < MAP_H; r++)
        for (c = 0; c < MAP_W; c++) {
            if (!after) {
                if (use == 2 && ok6(c, r) == 8) {
                    if (tk(c, r) > 1)
                        map_set_kind(c, r, 0);
                } else if (land == 2 && tk(c, r) == 3) {
                    if (rnd() & 1)
                        map_set_kind(c, r, 6);
                } else if (tk(c, r) == 6) {
                    if (near_kind(c, r, use) && ok6(c, r) != 0x1E)
                        map_set_kind(c, r, 0);
                }
            } else {
                unsigned o = ok6(c, r), t = tk(c, r);
                if ((use != 2 || (o != 8 && (o < 9 || o > 0x0B))) && (use != 3 || t != 2) &&
                    (t == 0 || t > 6) && !near_kind(c, r, use) && o != 0x1E) {
                    if (use != 2 || !land_middle(c, r))
                        map_set_kind(c, r, 6);
                }
            }
        }
}

/* 0x1D7C0: a cow on grass next to another cow may graze its cell bare (terrain 4, one
   rnd() per cow); cows on grass eat (after 0x13) */
static void cows_graze(void)
{
    int c, r, k, i, nc[8], nr[8];
    for (r = 0; r < MAP_H; r++)
        for (c = 0; c < MAP_W; c++) {
            Obj *o;
            if (ok6(c, r) != 2 || (k = object_at_cell(c, r, OBJ_NONE, 2)) == OBJ_NONE ||
                g_obj[k].kind != 2)
                continue;
            o = &g_obj[k];
            if (tk(c, r) == 0 || (g.land == 2 && tk(c, r) == 6)) {
                unsigned b;
                map_neighbours(c, r, nc, nr);
                b = (uint16_t)rnd();
                for (i = 0; i < 8; i++, b >>= 2)
                    if (ok6(nc[i], nr[i]) == 2 && !(b & 3)) {
                        map_set_kind(c, r, 4);
                        break;
                    }
            } else if (g.land == 4 && tk(c, r) == 6)
                map_set_kind(c, r, 0);
            if (tk(c, r) != 0) {
                if (o->after == 0x13)
                    obj_set_period(o, 1);
            } else if (o->after != 0x13) {
                o->flags &= ~1u;
                o->after = 0x13;
            }
        }
}

/* land_run after the report box (0x1D970 end, 0x2E9A8, 0x1A888): the land changes, the
   next placement phase starts */
static void summer_event(void);
static void flood(void);
static void land_next(void);

void season_next(void)
{
    unsigned s;
    g.flags |= 2;
    cows_graze();
    land_season(1);
    houses_fields(1);
    g.flags &= ~2u;
    if (g.raw[0x2B78] == 7 || g.raw[0x2B78] == 11)
        g.raw[0x2B78] = 0;
    wr_le16(g.raw_extra + 0, 0x960);    /* 0x2E9A8 */
    g.flags |= 0x40;
    s = g.season & 3;
    if (s == 0) {
        if (g.land == 1 && g.season == 0)
            segue_story(1, NULL);       /* 0x108FC */
    } else if (s == 1)
        summer_event();
    else if (s == 3) {
        /* land 1: 25 trees felled bring a story once (bits 0x6BAA4 / 0x6BAA1 0x10) */
        if (g.land == 1 && !(g.raw[0x2B6C] & 0x10) && -(int16_t)rd_le16(g.raw + 0x2B66) >= 0x19) {
            g.raw[0x2B6C] |= 0x10;
            g.raw[0x2B69] |= 0x10;
            segue_story(0, tax_begin);  /* 0x1095F, then the tax collector */
            return;
        }
        tax_begin();                    /* 0x2D0E0: the screen runs in game_step */
        return;
    }
    phase_begin();
}

/* season_next after the tax collector's screen closed */
void season_after_tax(void)
{
    if (!tax_ok()) {
        g_land_quit = 1;                /* land_run returns: FAILTAX */
        return;
    }
    if ((unsigned)(g.season >> 2) == g.land + 2u) {   /* season: the winter just ended */
        land_next();
        return;
    }
    shop_begin();                       /* 0x2D720: the screen runs in game_step */
}

/* season_after_tax after the shop closed with "Done" */
void season_after_shop(void)
{
    wr_le16(g.raw + 0x2B7C, (uint16_t)(rd_le16(g.raw + 0x2B7C) + 10));
    phase_begin();
}

/* the end of a land (0x1B1E0 frees it, 0x2B984 shows its end video; land 4 ends the
   game with "victory"), then game_main goes on with the next land: land_run makes it
   from a new map seed; money and Chauncey's life carry over. */
static void game_won(void)
{
    g.flags |= 0x8000;                  /* 0x2FC8B; game_main goes back to the title */
    g_land_quit = 1;
}

static void map_in(void)
{
    segue_map(5, g.land, NULL);         /* 0x2B940: from the castle to the land */
}

/* land_run of a new land (not a loaded game, g_state 0x20): 0x2B940, its video segue0N,
   then the map from the castle to the land */
void campaign_enter(void)
{
    char name[12];
    snprintf(name, sizeof name, "segue0%u", (unsigned)g.land);
    video_play(name, map_in, 0);
}

/* game_main after land_run left with g_state 0x400 (and not 0x20, Quit): the video of the
   lost game, faildead when Chauncey is dead (think 3 or life 0), failtax with no money,
   else failvill; NULL for none */
const char *campaign_fail_video(void)
{
    const Obj *ch = &g_obj[g_chauncey];
    if (!(g.flags & 0x400) || (g.flags & 0x20))
        return NULL;
    if (ch->think == 3 || ch->life == 0)
        return "faildead";
    return g.money == 0 ? "failtax" : "failvill";
}

/* game_main, then land_run of the next land: the land made, then its video and the map
   from the castle to it (0x2B940) */
static void land_after_map(void)
{
    unsigned land = g.land + 1u;
    if (g.land >= 4) {
        segue_ending(game_won);         /* 0x10348, 0x2FA60 */
        return;
    }
    if (assets_load_land((int)land) || anim_register_land((int)land, 0) || land_new(land)) {
        step_unsupported("next land cannot be made");
        g_land_quit = 1;
        return;
    }
    step_begin_land();
    phase_begin();
    anim_register_land((int)land, g.raw_extra[0x5A]);
    campaign_enter();
}

/* a saved game made at the castle (season 0xFFFF): land_run leaves at once and game_main
   goes on with the next land (0x2B0A9, 0x109CD) */
void campaign_next_land(void)
{
    land_after_map();
}

/* 0x2B984 after the map: 0x100 ticks, then segue1N (land 4: victory) */
static void land_end_video(void)
{
    char name[12];
    if (g.land == 4)
        snprintf(name, sizeof name, "victory");
    else
        snprintf(name, sizeof name, "segue1%u", (unsigned)g.land);
    video_play(name, land_after_map, 0x100);
}

static void land_next(void)
{
    music_stop();
    segue_map(g.land, 5, land_end_video);       /* 0x2B984: from the land to the castle */
}

/* land_run 0x105A4, g_state 0x40000000 (the word "dolldoor"): the land is won at once,
   like after its last winter: the music stops (0x10220), the land ends (0x1098E) */
void campaign_land_won(void)
{
    g.flags &= ~0x40000000u;
    g.season = 0xFFFF;                  /* 0x1098E: between two lands */
    snd_stop_all();
    land_next();
}

/* 0x1AAC8 (game_main after a land left with g_state 0x08000000, the word "rollout"):
   every video one after another, then the title */
static unsigned all_n;
static void all_next(void)
{
    char name[13];
    unsigned i = all_n++;
    if (i == 0)
        snprintf(name, sizeof name, "intro");
    else if (i <= 9) {                  /* segue00, segue10 ... segue03, segue13, segue04 */
        unsigned k = i - 1;
        snprintf(name, sizeof name, "segue%u%u", k & 1, k / 2);
    } else if (i <= 12)
        snprintf(name, sizeof name, "%s", i == 10 ? "failvill" : i == 11 ? "failtax" : "faildead");
    else if (i <= 29) {                 /* the 17 advisor videos of the table at 0x60820 */
        const uint8_t *t = exe_data(0x60820 + 6 * (i - 13), 4);
        const uint8_t *s = t ? exe_data(rd_le32(t), 12) : NULL;
        memcpy(name, s ? (const char *)s : "", s ? 12 : 1);
        name[12] = 0;
    } else if (i == 30)
        snprintf(name, sizeof name, "victory");
    else {
        g.flags &= ~0x08000000u;
        return;
    }
    video_play(name, all_next, 0);
}

int campaign_all_videos(void)
{
    if (!(g.flags & 0x08000000u))
        return 0;
    all_n = 0;
    all_next();
    return 1;
}

/* May advisor event e happen? Each one once per game (bits e + 8 of the dword at
   0x6BAB0), some only on some lands or with some items owned. */
static int event_ok(unsigned e)
{
    uint32_t sc = rd_le32(g.raw + 0x2B78), it = rd_le32(g.raw + 0x2B68);
    if (sc & (1u << ((e + 8) & 31)))
        return 0;
    switch (e) {
    case 10: return g.land != 3;
    case 14: return g.land >= 2;
    case 7: case 11: return (it & 0x2000) != 0;
    case 3: return (it & 0x40000) != 0;
    case 4: return (it & 0x60000) != 0;
    case 15: return g.money > 9;
    case 5: return g.land != 0;
    case 17: return (it & 0x80000) != 0;
    }
    return 1;
}

/* 0x1A888 after a summer: half the time (always in the demo) an advisor event, picked
   at random from the 17 of the table at 0x60820 (video name, event number) and searched
   on in a random direction until one may happen. The event number goes into the event
   byte; then its video is played and the money events take effect. */
static void summer_event(void)
{
    const uint8_t *t = exe_data(0x60820, 17 * 6);
    uint32_t sc;
    unsigned i, e = 0, n;
    int dir;
    if (!t)
        return;
    if (rnd() & 1) {                    /* 0x22864: not in the demo */
        g.raw[0x2B78] = 0;
        return;
    }
    i = rnd() % 17;
    dir = (rnd() & 1) ? 1 : -1;
    for (n = 17; n; n--) {
        e = rd_le16(t + 6 * i + 4);
        if (event_ok(e))
            break;
        i = (unsigned)((int)i + dir);
        if (i == 17)
            i = 0;
        else if (i > 17)
            i = 16;
    }
    if (!n) {
        g.raw[0x2B78] = 0;
        return;
    }
    sc = rd_le32(g.raw + 0x2B78) | 1u << ((e + 8) & 31);
    wr_le32(g.raw + 0x2B78, (sc & ~0xFFu) | e);
    {
        const uint8_t *s = exe_data(rd_le32(t + 6 * i), 12);
        char name[13];
        memcpy(name, s ? (const char *)s : "", s ? 12 : 1);
        name[12] = 0;
        video_play(name, NULL, 0);      /* 0x10220(1): the music stops; 0x101A0 */
    }
    if (e == 10)
        flood();
    else if (e == 12)
        money_add((int32_t)(g.land + 1) * 200);
    else if (e == 15)
        money_add(-(int32_t)((g.money + 5) / 10));
}

/* 0x1CC54, event 10: the water rises. Around every water cell of the map each neighbour
   that is not water, ground 1 or 6 and not a house becomes, by a random bit per
   neighbour, water (whatever stood there is gone) or mud (terrain 6: fields, trees,
   saplings and walls are gone, cows and guards stay standing). */
static void flood(void)
{
    uint32_t keep = g.flags;
    int c, r, i;
    g.flags |= 0x80000000u;
    for (r = 0; r < MAP_H; r++)
        for (c = 0; c < MAP_W; c++)
            if ((g.map[r + 2][c + 2] & 0x0F) == 2)
                g.occ[r + 2][c + 2] |= 0x40;
    for (r = 0; r < MAP_H; r++)
        for (c = 0; c < MAP_W; c++) {
            int nc[8], nr[8];
            unsigned bits;
            if (!(g.occ[r + 2][c + 2] & 0x40))
                continue;
            g.occ[r + 2][c + 2] &= (uint8_t)~0x40;
            map_neighbours(c, r, nc, nr);
            bits = rnd() & 0xFF;
            for (i = 0; i < 8; i++, bits >>= 1) {
                unsigned t = g.map[nr[i] + 2][nc[i] + 2] & 0x0F, k;
                int obj = OBJ_NONE, find;
                if (t == 2 || t == 6 || t == 1)
                    continue;
                k = g.occ[nr[i] + 2][nc[i] + 2] & 0x3F;
                if (k >= 0x0C && k < 0x0F)
                    continue;
                if (bits & 1) {
                    terrain_set(nc[i], nr[i], 2);
                    find = k != 0;
                } else {
                    terrain_set(nc[i], nr[i], 6);
                    find = k >= 5 && k < 0x0C;
                }
                if (find)
                    obj = object_at_cell(nc[i], nr[i], OBJ_NONE, k);          /* 0x191FC */
                cell_put(nc[i], nr[i], 0);
                if (obj != OBJ_NONE) {
                    obj_unlink(obj);
                    obj_free(obj);
                }
            }
        }
    g.flags = keep;
}

/* land_run 0x10409: the start of a phase of a land (placement with g_state 0x40) */
void phase_begin(void)
{
    uint32_t n[8];
    int i;
    g.flags |= 0x800;
    g_mode = MODE_LAND;
    chauncey_begin();
    if (g.raw[0x2B78] == 13) {
        /* event 13, the meteor phase: the overview and a meteor on a random place; the
           phase lasts while the meteor holds g_state 0x80 (land_exit then goes on with
           the placement phase) */
        overview_on();
        meteor_fall(0);
        return;
    }
    if (!(g.flags & 0x40)) {
        uint32_t horn;
        land_season(0);
        /* 0x10490: the fight's sounds, its horn on channels 0, 1 and 2 (the original
           waits 0x100 and 0x55 ticks between them with the game stopped) */
        g_snd_game = SND_FIGHT;
        horn = snd(SND_FIGHT, 0);
        snd_start(horn, 0, 0, 0, 0, 12);
        snd_later(horn, 1, 0x100, 12);
        snd_later(horn, 2, 0x155, 12);
        hordlings_come();
    } else {
        g_snd_game = SND_PLACE;          /* 0x1044C */
        season_begin();
        waves_make();
        if (g.season < 4)
            season_message();
    }
    overview_off();
    map_counts(n);
    for (i = 0; i < 8; i++)
        wr_le32(g.raw_extra + 0x10 + 4 * i, n[i]);
}
