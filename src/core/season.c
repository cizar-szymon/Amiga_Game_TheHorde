#include "sound.h"
#include "season.h"
#include "game.h"
#include "object.h"
#include "collide.h"
#include "hordling.h"
#include "world.h"
#include "menu.h"
#include "hud.h"
#include "assets.h"
#include "step.h"
#include "village.h"
#include "rnd.h"
#include "le.h"
#include "../data/exe.h"

#include <stdio.h>
#include <string.h>

#define EX_COUNTS  0x10         /* 0x6BACC: counts of the last report, 8 dwords */
#define ST_TAXES   0x10         /* 0x68F48: taxes of the next season */
#define ST_EVENT   0x2B78       /* 0x6BAB0: advisor event of the season */

#define REPORT_BOX  0x5E0D101u  /* res 47: the 298 x 168 box */
#define REPORT_FONT 0x2000C01u
#define COL_YELLOW  74          /* colour word 0xA34A */
#define COL_RED     114         /* colour word 0x6072 */

int g_report;

static unsigned occ(int c, int r) { return g.occ[r + 2][c + 2] & 0x3F; }

/* 0x188C8. Quirk: the hordling's own cell is cleared only when the cell search finds it
   with "kind" = the low byte of the object's address (a register reused as the kind
   argument of 0x191FC); the port never finds it, the mark stays. */
unsigned season_end_objects(void)
{
    unsigned crops = 0;
    int k, next, gold = 0, kind18 = 0;
    int prev_action = (g.prev_flags & 0x80) != 0;
    g.raw_extra[0x5D] = 0;                      /* 0x26D10 */
    for (k = g_obj_head; k != OBJ_NONE; k = next) {
        Obj *o = &g_obj[k];
        unsigned kind = o->kind;
        int c, r;
        next = o->down;
        if (k == g_chauncey)
            continue;
        if (!(o->flags & OF_LIFEDOWN) && o->life != -1 && !(kind >= 0x10 && kind < 0x18) &&
            kind != 1 && kind != 0x19) {
            if (!prev_action) {
                if (kind >= 0x0C && kind <= 0x0E)
                    g.raw_extra[0x5D]++;
                else if (kind == 0x18)
                    kind18++;
            } else if (kind == 0x1C) {
                gold = 1;
                money_add(o->life);
                o->life = -1;
            } else if (kind < 3 || kind > 4) {
                if (o->think == 10) {
                    /* a ruin: the cell gets its object again (a house is rebuilt) */
                    world_to_cell(o->x, o->y >> 1, &c, &r);
                    cell_put(c, r, kind);
                    o->life = -1;
                } else if ((kind >= 9 && kind <= 0x0B) || kind == 0x1B) {
                    if (kind >= 9 && kind <= 0x0B)
                        crops++;
                    object_destroyed(o);
                    o->life = -1;
                } else if (kind == 7) {
                    int s = g.land == 3 ? 5 : 20, i, nc[8], nr[8];
                    world_to_cell(o->x, o->y >> 1, &c, &r);
                    map_neighbours(c, r, nc, nr);
                    for (i = 0; i < 8; i++) {
                        kind = g.occ[nr[i] + 2][nc[i] + 2] & 0x3F;
                        if (kind > 6 && kind < 9)
                            s -= 2;
                    }
                    if (s > 0 && (int16_t)(rnd() % 100) < s)
                        tree_grow(o, c, r);
                }
            } else if (o->raw[0x17] & 0x80) {
                o->raw[0x17] &= 0x7F;
                o->part[2] = 0;
            }
        } else
            o->life = -1;
        if (o->life == -1 ||
            ((o->flags & 0x40) && !(kind >= 9 && kind <= 0x0B) && kind != 0 && kind < 0x18)) {
            obj_unlink(k);
            obj_free(k);
        }
    }
    if (!prev_action)
        decorations_add((unsigned)kind18);
    else if (gold)
        snd_start(snd(SND_UI, 6), 0, 0, 0, 0, 2);       /* 0x18BA8 */
    return crops;
}

/* 0x1CF54: what stands on the map. [0] cows, [1] buildings (villagers), [2] crops,
   [4] trees (high half: young trees), [5] guards (high: kind 4), [6] walls kind 5
   (high: kind 6), [7] kind 0x1A. Returns the cows on other ground than grass. */
unsigned map_counts(uint32_t n[8])
{
    unsigned bad = 0;
    int c, r;
    memset(n, 0, 8 * sizeof n[0]);
    for (r = 0; r < MAP_H; r++)
        for (c = 0; c < MAP_W; c++) {
            unsigned o = occ(c, r), t = cell_kind(c, r);
            switch (o) {
            case 2: n[0]++; if (t != 0 && (g.land != 2 || t != 6)) bad++; break;
            case 3: n[5]++; break;
            case 4: n[5] += 0x10000; break;
            case 5: n[6]++; break;
            case 6: n[6] += 0x10000; break;
            case 7: n[4] += 0x10000; break;
            case 8: n[4]++; break;
            case 9: case 10: case 11: n[2]++; break;
            case 12: case 13: case 14: n[1]++; break;
            case 0x1A: n[7]++; break;
            }
        }
    return bad;
}

/* the box texts */
typedef struct { int16_t x, y; uint8_t align, colour; char s[48]; } Text;
static Text texts[24];
static int ntexts;
static uint32_t wait_first;
static int wait_started;

static void put(int x, int y, int align, int colour, const char *s)
{
    Text *t;
    if (ntexts >= (int)(sizeof texts / sizeof texts[0]))
        return;
    t = &texts[ntexts++];
    t->x = (int16_t)x; t->y = (int16_t)y; t->align = (uint8_t)align; t->colour = (uint8_t)colour;
    snprintf(t->s, sizeof t->s, "%s", s);
}

static const char *exe_str(uint32_t table, unsigned i)
{
    const uint8_t *p = exe_data(table + 4 * i, 4);
    const char *s = p ? (const char *)exe_data(rd_le32(p), 1) : 0;
    return s ? s : "";
}

static uint32_t prev_count(int i) { return rd_le32(g.raw_extra + EX_COUNTS + 4 * i); }
static void set_prev_count(int i, uint32_t v) { wr_le32(g.raw_extra + EX_COUNTS + 4 * i, v); }

/* 0x1D970: counts, income (cows on grass 25, crops 4, twice as much after the advisor's
   "more crops" event 2), then the texts of the box; a row whose count changed since the
   last report shows the change in brackets and stores the new count. */
void season_report(unsigned crops)
{
    uint32_t n[8];
    int32_t cow_money, crop_money, d = 0;
    unsigned bad, dx;
    int align = 2;
    char buf[48];
    const char *kind;
    bad = map_counts(n);
    n[2] += crops;
    crop_money = (int32_t)n[2] * 4;
    if (g.raw[ST_EVENT] == 2) {
        g.raw[ST_EVENT] = 0;
        crop_money = (int32_t)n[2] * 8;
    }
    cow_money = ((int32_t)n[0] - (int32_t)bad) * 25;
    money_add(cow_money + crop_money);
    ntexts = 0;
    kind = exe_str(0x6060C, g.land);
    if (kind[0] == ' ')
        sprintf(buf, "%s%s - %s, Year %u", exe_str(0x605F8, g.land), kind,
                exe_str(0x60620, g.season & 3), (unsigned)(g.season / 4 + 1));
    else
        sprintf(buf, "%s%s - %s, Year %u", kind, exe_str(0x605F8, g.land),
                exe_str(0x60620, g.season & 3), (unsigned)(g.season / 4 + 1));
    put(0xA0, 0x21, 1, COL_YELLOW, buf);
    for (dx = 0; dx < 7; dx++) {
        int x = 0, y = 0;
        int32_t v;
        if (dx <= 5) {
            d = (int32_t)(n[dx] - prev_count((int)dx));
            if (d != 0) {
                sprintf(buf, "(%+ld)", (long)d);
                align = 0;
            }
        }
        switch (dx) {
        case 0: case 2:
            y = (dx == 0 ? 0x1F : 0x29) + 0x12;
            if (d != 0) {
                put(0x70, y, align, d < 0 ? COL_RED : COL_YELLOW, buf);
                align = 2;
            }
            sprintf(buf, "+%lu", (unsigned long)(uint32_t)(dx == 0 ? cow_money : crop_money));
            put(0xC1, y, align, COL_YELLOW, buf);
            x = 0x68;
            break;
        case 1:
            y = 0x5F;
            if (d != 0) {
                put(0x80, y, align, d < 0 ? COL_RED : COL_YELLOW, buf);
                align = 2;
            }
            x = 0x78;
            break;
        case 3:
            align = 2;
            sprintf(buf, "+%lu", (unsigned long)(uint32_t)(cow_money + crop_money));
            put(0xC1, 0x47, align, cow_money + crop_money < 0 ? COL_RED : COL_YELLOW, buf);
            x = 0x10E;
            y = 0x50;
            n[3] = g.money;
            break;
        case 4:
            y = 0x67;
            if (d != 0) {
                d = (int32_t)(n[4] & 0xFFFF) - (int32_t)(prev_count(4) & 0xFFFF);
                sprintf(buf, "(%+ld)", (long)d);
                put(0x80, y, align, d < 0 ? COL_RED : COL_YELLOW, buf);
                align = 2;
            }
            x = 0x78;
            break;
        case 5:
            y = 0x6F;
            if (d != 0) {
                uint32_t p = prev_count(5);
                d = (int32_t)((n[5] & 0xFFFF) + (n[5] >> 16)) - (int32_t)((p & 0xFFFF) + (p >> 16));
                sprintf(buf, "(%+ld)", (long)d);
                put(0x80, y, align, COL_RED, buf);
                align = 2;
            }
            sprintf(buf, "%ld", -(long)((n[5] >> 16) * 60 + (n[5] & 0xFFFF) * 30));
            put(0x10E, 0x6F, align, d < 0 ? COL_RED : COL_YELLOW, buf);
            x = 0x78;
            break;
        case 6:
            x = 0x10E;
            y = 0x81;
            n[6] = (uint32_t)-(int32_t)rd_le16(g.raw + ST_TAXES);
            break;
        }
        /* d is the value of the row before for row 6 (quirk kept: the walls count of the
           last report then takes minus the taxes) */
        if (d != 0)
            set_prev_count((int)dx, n[dx]);
        if (dx == 4)
            v = (int32_t)(n[4] & 0xFFFF);
        else if (dx == 5)
            v = (int32_t)((n[5] & 0xFFFF) + (n[5] >> 16));
        else
            v = (int32_t)n[dx];
        d = v;
        sprintf(buf, "%ld", (long)v);
        put(x, y, align, v < 0 ? COL_RED : COL_YELLOW, buf);
    }
    g_report = 1;
    wait_started = 0;
}

/* 0x21FD0: one word read first, then words until one is not 0 after a 0 */
int season_report_input(uint32_t w)
{
    if (!wait_started) {
        wait_started = 1;
        wait_first = w;
        return 0;
    }
    if (wait_first != 0) {
        wait_first = w;
        return 0;
    }
    if (w == 0)
        return 0;
    g_report = 0;
    return 1;
}

void season_report_draw(Surface *s)
{
    const uint8_t *box = pkg_asset(&ga.pkg, REPORT_BOX, 0);
    const uint8_t *font = pkg_asset(&ga.pkg, REPORT_FONT, 0);
    Frame f;
    int bx, by, i;
    if (!g_report || !box || !font || sprite_frame(box, 0, &f))
        return;
    /* box and text origin (160 - w/2, 100 - h/2 - 16); the box picture itself goes
       8 lines higher (origin offset (0, -8) set for its blit, 0x35CC0) */
    bx = 160 - f.w / 2;
    by = 100 - f.h / 2 - 16;
    sprite_draw(s, &f, bx + f.x, by - 8 + f.y);
    for (i = 0; i < ntexts; i++)
        hud_text(s, font, bx + texts[i].x, by + texts[i].y, texts[i].s, texts[i].align,
                 texts[i].colour);
}
