#include "world.h"
#include "mouse.h"
#include "music.h"
#include "sound.h"
#include "menu.h"
#include "village.h"
#include "items.h"
#include "collide.h"
#include "game.h"
#include "object.h"
#include "step.h"
#include "vel.h"
#include "anim.h"
#include "le.h"
#include "chauncey.h"
#include "hordling.h"
#include "../data/exe.h"
#include "mouse.h"
#include "title.h"
#include "assets.h"
#include "msgbox.h"
#include "tax.h"
#include "shop.h"
#include "season.h"
#include "savegame.h"

#include <string.h>
#include <stdlib.h>

/* state block (g.raw, original 0x68F38) */
#define ST_ITEMS    0x2B68      /* 0x6BAA0: low nibble item in hand, 0x80 latch, bit n+8 owned */
#define ST_SCEN     0x2B78      /* 0x6BAB0: scenario byte (13 = no item menu) */
#define ST_MAXLIFE  0x2B7C      /* 0x6BAB4: Chauncey's maximal health */
/* extra block (g.raw_extra, original 0x6BABC) */
#define EX_SWINGS   0x04        /* 0x6BAC0 */
#define EX_ITEMTIME 0x06        /* 0x6BAC2 */
#define EX_SPEEDUP  0x08        /* 0x6BAC4 */
#define EX_TIME3    0x0A        /* 0x6BAC6 */
#define EX_TIME4    0x0C        /* 0x6BAC8 */
#define EX_BUSY     0x00        /* 0x6BABC: steps until the next meteor may be placed */
#define EX_PTR      0x48        /* 0x6BB04: pointer x, y on the screen */
#define EX_CAM      0x54        /* 0x6BB10: camera x, y */
#define EX_MOUSE    0x58        /* 0x6BB14: input came from the mouse, +1 previous */
#define EX_RADAR    0x5C        /* 0x6BB18: number shown on the radar */
#define EX_PSPEED   0x80        /* 0x6BB3C: joystick pointer speed */
#define EX_PDELAY   0x82        /* 0x6BB3E: steps (x 8) until the speed grows */
#define EX_SEL      0x5E        /* 0x6BB1A: selected item */
#define EX_CURSOR   0x5F        /* 0x6BB1B: item under the menu cursor */

#define IN_B1       0x80000u
#define IN_B2       0x100000u

int g_mode;
unsigned g_ptr_frame;           /* frame of the pointer set 0x824BC: 0, or 1..4 scrolling */
static unsigned rep_at, rep_delay = 0x40;      /* 0x7EDD4, 0x7EDD0: key auto-repeat */

void menu_reset(void)
{
    g_mode = MODE_LAND;
    g_ptr_frame = 0;
    rep_at = 0;
    rep_delay = 0x40;
}

static uint32_t items(void) { return rd_le32(g.raw + ST_ITEMS); }
static void set_items(uint32_t v) { wr_le32(g.raw + ST_ITEMS, v); }
static void set_ex16(int o, unsigned v) { wr_le16(g.raw_extra + o, (uint16_t)v); }
static int ex16s(int o) { return rd_les16(g.raw_extra + o); }
static int area(int i) { return rd_les16(g.raw + 0x2B70 + 2 * i); }
static int new_b1(void) { return (g_input & IN_B1) && !(g_input_prev & IN_B1); }
static int new_b2(void) { return (g_input & IN_B2) && !(g_input_prev & IN_B2); }

/* 0x2EC4C: add (or with a negative sum take) money; 0 = not enough. g_state 0x80000000
   makes everything free. */
int money_add(int32_t sum)
{
    if (g.flags & 0x80000000u)
        return 1;
    if (sum < 0 && g.money < (uint32_t)-sum)
        return 0;
    g.money += (uint32_t)sum;
    return 1;
}

/* Price of placement-menu item n (table of 13 words at 0x11A72; guards and knights cost
   half as much again in event 4). Negative: greyed, the limit of that kind is reached
   (30 cows, 20 guards / knights, 100 walls of a kind, 400 trees) or the money is short. */
static int placement_price(unsigned n)
{
    const uint8_t *t = exe_data(0x11A72, 26);
    const uint8_t *x = g.raw_extra;
    int p, full = 0;
    if (!t || n > 12)
        return 0;
    p = rd_les16(t + 2 * n);
    if (g.raw[ST_SCEN] == 4 && (n == 3 || n == 4))
        p = (int16_t)(p * 3 / 2);
    switch (n) {
    case 2: full = rd_le16(x + 0x10) >= 0x1E; break;
    case 3: full = rd_le16(x + 0x24) >= 0x14; break;
    case 4: full = rd_le16(x + 0x26) >= 0x14; break;
    case 5: full = rd_le16(x + 0x28) >= 100; break;
    case 6: full = rd_le16(x + 0x2A) >= 100; break;
    case 7: full = rd_le16(x + 0x20) + rd_le16(x + 0x22) >= 400; break;
    }
    if (full)
        p = -p;
    if ((int32_t)g.money < p)
        p = -p;
    return p;
}

/* Prices of the items of the action-view menu: 15 words inside the code at 0x11A54. */
static int price(unsigned n)
{
    const uint8_t *t = exe_data(0x11A54, 30);
    return t && n < 15 ? rd_les16(t + 2 * n) : 0;
}

int item_use(unsigned n, int apply)
{
    Obj *ch = g_chauncey >= 0 ? &g_obj[g_chauncey] : 0;
    int cost = price(n);
    uint32_t it;
    if (!apply) {
        if (g.flags & 0x40)
            return placement_price(n);
        if (g.raw[ST_SCEN] == 11 && n == 5)
            cost = 0;
        return (int32_t)g.money < cost ? -cost : cost;
    }
    if ((n == 6 && ch && rd_le16(g.raw + ST_MAXLIFE) <= (uint16_t)ch->life) ||
        (((n != 5 && n != 14) ||
          (g.money < (uint32_t)cost && (n == 14 || (n == 5 && g.raw[ST_SCEN] != 11)))) &&
         !money_add(-cost)))
        return -cost;
    it = items() & ~0x0Fu;
    switch (n) {
    case 0:
        set_ex16(EX_ITEMTIME, 0);
        set_ex16(EX_SWINGS, 0);
        set_items(it);
        break;
    case 4:
        set_ex16(EX_SPEEDUP, 600);
        break;
    case 5: case 14:
        if (!(g.flags & 1))
            overview_on();
        break;
    case 6:
        if (ch) {
            ch->life = (int16_t)(ch->life + 25);
            if ((uint16_t)ch->life > rd_le16(g.raw + ST_MAXLIFE))
                ch->life = (int16_t)rd_le16(g.raw + ST_MAXLIFE);
        }
        heal_glow(0);
        break;
    case 11:
        set_ex16(EX_ITEMTIME, 600);
        set_items(it | 11);
        set_ex16(EX_SWINGS, 0);
        break;
    case 13:
        set_ex16(EX_ITEMTIME, 200);
        set_items(it | 13);
        set_ex16(EX_SWINGS, 0);
        break;
    case 3: case 7:
        if (ch)
            item_drop(ch, n == 3 ? 1 : 0x19);
        break;
    case 8:
        if (ch && rd_le16(g.raw_extra + EX_TIME3) == 0)
            lure_new(ch, 600);
        set_ex16(EX_TIME3, 600);
        break;
    case 12:
        if (rd_le16(g.raw_extra + EX_TIME4) == 0) {
            if (g.flags & 1)
                overview_off();
            flyer_new();
        }
        set_ex16(EX_TIME4, 400);
        break;
    default:
        break;
    }
    set_items(items() | 0x80);
    return cost;
}

static int16_t div8(int v) { return (int16_t)(v / 8); }     /* x86 idiv: towards zero */

/* 0x28E64: pointer position, kept on the screen; the mouse driver goes along */
void pointer_set(int x, int y)
{
    x = (int16_t)x;
    y = (int16_t)y;
    x = x < 0 ? 0 : x > mouse_w() - 1 ? mouse_w() - 1 : x;
    y = y < 0 ? 0 : y > mouse_h() - 1 ? mouse_h() - 1 : y;
    set_ex16(EX_PTR, x);
    set_ex16(EX_PTR + 2, y);
    mouse_warp(x, y);
}

static int org_ok;
static int16_t org_x, org_y;

void view_origin_reset(void)
{
    org_ok = 0;
}

void view_origin(int shift)
{
    int dx = (int16_t)(g.cam_x - org_x), dy = (int16_t)(g.cam_y - org_y);
    if (org_ok && shift && (dx || dy) && (!g.raw_extra[EX_MOUSE] || !(g.flags & 0x41)))
        pointer_set(ex16s(EX_PTR) - dx, ex16s(EX_PTR + 2) - dy);
    org_x = g.cam_x;
    org_y = g.cam_y;
    org_ok = 1;
}

/* 0x82678: the pointer while the item menu is open (it sits in the screen centre, where
   the mouse moves from) */
static int16_t menu_ptr_x, menu_ptr_y;

static void menu_ptr_keep(void)
{
    menu_ptr_x = (int16_t)ex16s(EX_PTR);
    menu_ptr_y = (int16_t)ex16s(EX_PTR + 2);
    pointer_set(VIEW_W / 2, VIEW_H / 2);
}

/* 0x20B84 (the parts the port needs): camera clamped, full redraw, the pointer put on the
   given land position; in placement mode Chauncey (hidden) moves to the view centre. */
static void view_changed(int px, int py)
{
    camera_follow();
    view_origin(0);
    if ((g.flags & 0x40) && g_chauncey >= 0) {
        Obj *ch = &g_obj[g_chauncey];
        if (g.flags & 1) {
            ch->x = (int16_t)((g.cam_x + VIEW_W / 2) * 8);
            ch->y = (int16_t)((g.cam_y + VIEW_H / 2) * 8);
        } else {
            ch->x = (int16_t)(g.cam_x + VIEW_W / 2);
            ch->y = (int16_t)((g.cam_y + VIEW_H / 2) * 2);
        }
        ch->px = ch->x;
        ch->py = ch->y;
        obj_resort(g_chauncey, 0);
    }
    g.flags |= 2;
    if (g.flags & 1)
        pointer_set(div8(px) - g.cam_x, div8(py) - g.cam_y);
    else
        pointer_set(px - g.cam_x, (py >> 1) - g.cam_y);
}

void overview_on(void)
{
    uint32_t old = g.flags;
    const Obj *ch = &g_obj[g_chauncey];
    int cx, cy, x = ch->x, y = ch->y;
    g.flags = (g.flags & ~0x0204u) | 1;
    if ((old & 0x40) && g.raw[ST_SCEN] != 13) {
        /* from the placement view: the place under the pointer */
        x = (int16_t)(ex16s(EX_PTR) + g.cam_x);
        y = (int16_t)((ex16s(EX_PTR + 2) + g.cam_y) * 2);
    }
    cx = (int16_t)(div8(x) - VIEW_W / 2);
    if (VIEW_W > 320 || cx < 1 || cx + VIEW_W > 320)
        cx = (320 - VIEW_W) / 2;
    cy = (int16_t)(div8(y) - VIEW_H / 2);
    if (VIEW_H >= 320)
        cy = (320 - VIEW_H) / 2;
    else if (cy < 1)
        cy = 0;
    else if (cy + VIEW_H > 320)
        cy = 320 - VIEW_H;
    g.cam_x = (int16_t)cx;
    g.cam_y = (int16_t)cy;
    view_changed(x, y);
}

void overview_off(void)
{
    uint32_t old = g.flags;
    Obj *ch = &g_obj[g_chauncey];
    int x = ch->x, y = ch->y;
    g.flags = (g.flags & ~0x0201u) | 4;
    if (old & 0x40) {
        if (!(old & 0x800)) {
            x = (int16_t)((ex16s(EX_PTR) + g.cam_x) * 8);
            y = (int16_t)((ex16s(EX_PTR + 2) + g.cam_y) * 8);
            ch->x = (int16_t)x;
            ch->y = (int16_t)y;
        }
        camera_follow();            /* 0x20594 for Chauncey's place */
    }
    view_changed(x, y);
}

/* 0x2DE0C with the options menu (g_state 0x2000): 0 music (g_state 8 = off), 1 sound
   (0x10 = off), 2 video (level 0-2 in 0x60000, 0x306AC), 3 detail (0x80000 = low),
   4 quit (0x420: back to the title), 5 exit. All but exit keep the menu open. */
static int option_use(unsigned n)
{
    unsigned level;
    switch (n) {
    case 0: music_toggle(); break;      /* 0x1C448 */
    case 1: g.flags ^= 0x10; break;
    case 2:
        level = ((g.flags >> 17) & 3) + 1;
        g.flags = (g.flags & ~0x60000u) | (uint32_t)(level % 3) << 17;
        break;
    case 3: g.flags ^= 0x80000u; break;
    case 4: g.flags |= 0x420; break;
    default:
        set_items(items() | 0x80);
        g.flags &= ~0x2000u;
        return 0;
    }
    snd_ui(1);                          /* 0x2DEB6 */
    g_options = g.flags & OPTION_BITS;
    pointer_set(VIEW_W / 2, VIEW_H / 2);
    return 1;
}

/* 0x2DE0C: button 1 takes the item under the cursor, button 2 just closes */
static void menu_confirm(void)
{
    uint32_t old;
    uint8_t cur = g.raw_extra[EX_CURSOR];
    pointer_set(menu_ptr_x, menu_ptr_y);
    if (g_input & IN_B1) {
        if (g.flags & 0x2000) {
            if (option_use(cur))
                return;
        } else {
        if ((g.flags & 0x40) && cur == 12) {
            g.flags &= ~0x1000u;
            set_ex16(0, 0);
            return;
        }
        if (!(g.flags & 0x40) && item_use(cur, 1) < 0) {
            pointer_set(VIEW_W / 2, VIEW_H / 2);
            return;
        }
        g.raw_extra[EX_SEL] = cur;
        }
    }
    if (g.flags & 0x2000)
        return;
    snd_pick(snd(SND_UI, 1), 0, 0, 1);  /* 0x2DF87 */
    old = g.flags;
    g.flags &= ~0x1000u;
    if (!(old & 1))
        g_mode = MODE_LAND;
    else if (!(old & 0x40) && ((g.raw_extra[EX_SEL] != 5 && g.raw_extra[EX_SEL] != 14) ||
                               !(g_input & IN_B1))) {
        g_mode = MODE_LAND;
        overview_off();
    } else
        g_mode = MODE_BUILD;
    g.raw_extra[EX_CURSOR] = g.raw_extra[EX_SEL];
}

static int skip_action(unsigned n)
{
    return !(items() & (1u << (n + 8))) || n == 1 || n == 2 || n == 9 || n == 10 || n == 15 ||
           (n == 5 && g.raw[ST_SCEN] == 7);
}

static void menu_input(int opening);

void menu_open_on(unsigned item)
{
    g_input_prev = 0xFFFFFFFFu;
    menu_input(1);
    g.raw_extra[EX_CURSOR] = (uint8_t)item;
}

/* 0x2E2C1: a new item under the cursor sounds */
static void menu_cursor(uint8_t c)
{
    if (c != g.raw_extra[EX_CURSOR])
        snd_pick(snd(SND_UI, 0), 0, 0, 1);
    g.raw_extra[EX_CURSOR] = c;
}

/* 0x2DFFC */
static void menu_input(int opening)
{
    int8_t dx, dy;
    if (opening) {
        g.raw_extra[EX_CURSOR] = (g.flags & 0x2000) ? 0 : g.raw_extra[EX_SEL];
        g_mode = MODE_MENU;
        g.flags |= 0x1000;
        menu_ptr_keep();
        return;
    }
    if (new_b1() || new_b2()) {
        menu_confirm();
        return;
    }
    dy = (int8_t)(g_input >> 8);
    if (dy && dy != (int8_t)(g_input_prev >> 8) && !(g.flags & 0x2000)) {
        pointer_set(menu_ptr_x, menu_ptr_y);
        if (!(g.flags & 1)) {
            if ((int16_t)g_input < 0)
                overview_on();
        } else if (dy > 0)
            overview_off();
        menu_ptr_keep();
        return;
    }
    dx = (int8_t)g_input;
    if (dx && dx == (int8_t)g_input_prev)
        dx = 0;
    if (dx) {
        uint8_t c = g.raw_extra[EX_CURSOR];
        int guard = 0;
        if (g.flags & 0x2000) {         /* options 0-5 round (video is always there) */
            c = (uint8_t)(c + dx);
            if (c > 5)
                c = c == 6 ? 0 : 5;
            menu_cursor(c);
            return;
        }
        if (g.flags & 0x40) {
            uint32_t it = items();
            unsigned bits = rd_le16(g.raw + 0x2B66);
            do {
                c = (uint8_t)(c + dx);
                if (c > 12)
                    c = c == 13 ? 0 : 12;
            } while (((c == 3 && !(it & 0x20000)) ||
                      (c == 4 && (!(it & 0x40000) || g.raw[ST_SCEN] == 3)) ||
                      (c == 6 && !(it & 0x800000)) ||
                      (c == 8 && (!(it & 0x8000) || g.land != 4)) ||
                      (c > 8 && c < 12 && (g.land != 3 || !(bits & (1u << (c - 4)))))) &&
                     ++guard < 64);
            menu_cursor(c);
            return;
        }
        do {
            c = (uint8_t)(c + dx);
            if (c > 15)
                c = c == 16 ? 0 : 15;
        } while (skip_action(c) && ++guard < 64);
        menu_cursor(c);
    }
}

static int div32(int v) { return (int16_t)(v / 32); }   /* x86 idiv: towards zero */

/* 0x212E4 in the placement view: the pointer jumps from cell to cell, one cell per new
   press (or input repeat) of a direction, and stays on cells inside the play area; a
   horizontal move that leaves it tries the next cell once more. */
static void pointer_cell(int16_t *px, int16_t *py, int dx, int dy)
{
    int x = (int16_t)(*px + g.cam_x), y = (int16_t)(*py + g.cam_y);
    int c, r, row, cx = 0, cy = 0, ok = 1, again = 0;
    int prev_mouse = g.raw_extra[EX_MOUSE + 1];
    int8_t pdx = (int8_t)g_input_prev, pdy = (int8_t)(g_input_prev >> 8);
    if (g.flags & 1) {
        x = (int16_t)(x * 8);
        y = (int16_t)((y * 8) >> 1);
    }
    c = div32(x);
    r = div32(y);
    if (dx && (prev_mouse || pdx == dx || (dx > 0 && c == 0x4F) || (dx < 0 && c == 0)))
        dx = 0;
    if (dy && (prev_mouse || pdy == dy || (dy > 0 && r == 0x27) || (dy < 0 && r == 0)))
        dy = 0;
    if (!prev_mouse && !dx && !dy)
        return;
    row = (int16_t)((r + dy) * 2);
    again = dy;
    for (;;) {
        c = (int16_t)(c + dx);
        if (!ok)
            again = 1;
        if (g.flags & 1) {
            cx = (int16_t)(c * 4);
            cy = (int16_t)(((c & 1) + row) * 4);
            ok = cx * 8 >= area(0) && cy * 8 >= area(1) && cx * 8 < area(0) + area(2) &&
                 cy * 8 < area(1) + area(3);
        } else {
            cx = (int16_t)(c * 32);
            cy = (int16_t)(((c & 1) + row) * 16);
            ok = cx >= area(0) && cy * 2 >= area(1) && cx < area(0) + area(2) &&
                 cy * 2 < area(1) + area(3);
        }
        if (ok || again)
            break;
    }
    if (!ok)
        return;
    *px = (int16_t)(cx - g.cam_x);
    *py = (int16_t)(cy - g.cam_y);
    pointer_set(*px, *py);
}

/* 0x212E4, joystick in the action view or the overview: the pointer moves by the
   direction times a speed that grows by 1 (up to 8) after 1, 5, 9 ... steps of a held
   direction, and stays over the playable area. */
static void pointer_move(int16_t *px, int16_t *py)
{
    int8_t dx = (int8_t)g_input, dy = (int8_t)(g_input >> 8);
    int speed = ex16s(EX_PSPEED), delay = ex16s(EX_PDELAY), v;
    *px = (int16_t)ex16s(EX_PTR);
    *py = (int16_t)ex16s(EX_PTR + 2);
    if (g.raw_extra[EX_MOUSE])
        return;
    if (g.flags & 0x40) {
        pointer_cell(px, py, dx, dy);
        return;
    }
    if (!dx && !dy) {
        set_ex16(EX_PSPEED, 0);
        set_ex16(EX_PDELAY, 8);
        return;
    }
    if ((int16_t)(delay - 8) < 1) {
        speed = speed + 1 > 7 ? 8 : speed + 1;
        set_ex16(EX_PSPEED, speed);
        set_ex16(EX_PDELAY, delay + 0x20);
    } else
        set_ex16(EX_PDELAY, delay - 8);
    *px = (int16_t)(*px + dx * speed);
    *py = (int16_t)(*py + dy * speed);
    v = (int16_t)((*px + g.cam_x) * 8);
    if (v < area(0))
        *px = (int16_t)(div8(area(0)) - g.cam_x);
    else if (v >= area(0) + area(2))
        *px = (int16_t)(div8(area(0) + area(2) - 1) - g.cam_x);
    v = (int16_t)((*py + g.cam_y) * 8);
    if (v < area(1))
        *py = (int16_t)(div8(area(1)) - g.cam_y);
    else if (v >= area(1) + area(3))
        *py = (int16_t)(div8(area(1) + area(3) - 1) - g.cam_y);
    pointer_set(*px, *py);
}

/* 0x20594 in the overview: camera for a land position, x always 0, y 0..0x74 */
static void overview_cam(int px, int py, int *cx, int *cy)
{
    *cx = (int16_t)(div8(px) - VIEW_W / 2);
    if (VIEW_W > 320 || *cx < 1 || *cx + VIEW_W > 320)
        *cx = (320 - VIEW_W) / 2;
    *cy = (int16_t)(div8(py) - VIEW_H / 2);
    if (VIEW_H >= 0x13D)
        *cy = (0x13D - 1 - VIEW_H) / 2;
    else if (*cy < 1)
        *cy = 0;
    else if (*cy + VIEW_H >= 0x13D)
        *cy = (int16_t)(0x13D - 1 - VIEW_H);
}

/* 0x20594 in the action view: the camera that shows a land position in the middle,
   kept over the play area */
static void action_cam(int px, int py, int *cx, int *cy)
{
    view_cam(px, py, area(0), area(1), area(2), area(3), cx, cy);
}

/* 0x206A4: moves a view centre (overview: 64 land units, action view: 16 across, 32
   down) in direction d (0..7, up first, clockwise; 8 = no move) and puts it in the middle
   of the camera that shows it; returns 1 when that camera changed. In the overview the
   camera changes at once. */
static int view_scroll(int *px, int *py, unsigned d)
{
    int cx0, cy0, cx, cy, ov = g.flags & 1;
    if (ov)
        overview_cam(*px, *py, &cx0, &cy0);
    else
        action_cam(*px, *py, &cx0, &cy0);
    if ((uint16_t)(d * 8) < 0x40) {
        unsigned a = (d * 8) & 0x3F;
        *px = (int16_t)(*px + ((vel_cos(a + 16) << (ov ? 6 : 4)) >> 14));
        *py = (int16_t)(*py + ((vel_cos(a) << (ov ? 6 : 5)) >> 14));
    }
    if (ov)
        overview_cam(*px, *py, &cx, &cy);
    else
        action_cam(*px, *py, &cx, &cy);
    if (ov) {
        *px = (int16_t)((cx + VIEW_W / 2) * 8);
        *py = (int16_t)((cy + VIEW_H / 2) * 8);
    } else {
        *px = (int16_t)(cx + VIEW_W / 2);
        *py = (int16_t)((cy + VIEW_H / 2) * 2);
    }
    if (cx == cx0 && cy == cy0)
        return 0;
    if (ov) {
        g.cam_x = (int16_t)cx;
        g.cam_y = (int16_t)cy;
        camera_follow();                /* stores the camera */
    }
    return 1;
}

/* 0x20E38: a pointer at the screen edge (32 pixels, 4 / 8 in the overview) scrolls the
   view; g_state 0x200 is set while it does, and the pointer frame shows the direction.
   In the placement view the hidden Chauncey is the view centre: he moves, the camera
   follows him. */
static void edge_scroll(int px, int py)
{
    unsigned h = 0, v = 0, d, frame = 0, dir = 8;
    int lx = 0x20, ly = 0x20, cx, cy;
    int mouse = g.raw_extra[EX_MOUSE];
    g.flags &= ~0x200u;
    if (mouse) {                        /* the edge is as wide as the arrow is high */
        const uint8_t *set = pkg_asset(&ga.pkg, 0x200001u, 0);
        Frame f;
        if (set && sprite_frame(set, 0, &f) == 0)
            lx = ly = f.h;
    } else if (g.flags & 1) {
        lx = 4;
        ly = 8;
    }
    if (px < lx)
        h = 7;
    else if (px > VIEW_W - lx)
        h = 3;
    if (py < ly)
        v = 1;
    else if (py > VIEW_H - ly)
        v = 5;
    if (!h && !v) {
        g_ptr_frame = 0;
        return;
    }
    while (h || v) {
        if (g.flags & 0x40) {
            cx = g_obj[g_chauncey].x;
            cy = g_obj[g_chauncey].y;
        } else {
            cx = (g.cam_x + VIEW_W / 2) * 8;
            cy = (g.cam_y + VIEW_H / 2) * 8;
        }
        g.flags |= 0x200;
        if (h) {
            d = h;
            h = 0;
        } else {
            d = v;
            v = 0;
        }
        dir = d - 1;
        if ((!g_input || !mouse) && view_scroll(&cx, &cy, dir)) {   /* the mouse scrolls only
                                                                     while it rests */
            frame = (d >> 1) + 1;
            break;
        }
        dir = 8;
        g.flags &= ~0x200u;
        frame = 0;
    }
    if (g.flags & 0x40) {
        Obj *ch = &g_obj[g_chauncey];
        cx = ch->x;
        cy = ch->y;
        view_scroll(&cx, &cy, dir);
        ch->x = (int16_t)cx;
        ch->y = (int16_t)cy;
        if (ch->x != ch->px || ch->y != ch->py)
            ch->flags |= OF_MOVED;
    }
    g_ptr_frame = frame;
}

/* 0x21000: back to the action view and the land input mode */
static void build_leave(void)
{
    overview_off();
    g_mode = MODE_LAND;
    g.raw_extra[EX_CURSOR] = g.raw_extra[EX_SEL];
}

/* 0x12310: item 5, Chauncey teleports to (x, y) of the land */
static void teleport(int x, int y)
{
    Obj *ch = &g_obj[g_chauncey];
    ch->x = (int16_t)x;
    ch->y = (int16_t)y;
    obj_push_apart(g_chauncey, 0, 100, 1);
    build_leave();
    ch = &g_obj[g_chauncey];
    ch->part[1] = part_with_frame(ch->part[1], 0xAB);
    ch->flags |= OF_FRAME;
    ch->think = 0x13;
    ch->after = 0;
    /* sound 3 of bank 0x68F20 (0x1C57C): no sound yet */
}

/* 0x21020: input while an item (5 teleport, 14 meteor) is placed on the overview map.
   Button 1 places it at the pointer, button 2 goes back; without the money for it the
   mode ends at once. */
static void build_input(void)
{
    unsigned sel = g.raw_extra[EX_SEL];
    int busy = rd_le16(g.raw_extra + EX_BUSY) != 0;
    int16_t px, py;
    int x, y;
    Obj *ch;
    if (!(g.flags & 0x40) && !busy &&
        ((sel == 14 && (g.money == 0xFFFFFFFFu || g.money < 50)) ||
         (sel == 5 && g.money < 50 && g.raw[ST_SCEN] != 11))) {
        if (g.money == 0xFFFFFFFFu) {
            village_loss();             /* 0x16AFC */
            return;
        }
    } else {
        if (g.money == 0xFFFFFFFFu)
            return;
        if (!new_b2()) {
            pointer_move(&px, &py);
            if (!new_b1()) {
                edge_scroll(px, py);
                return;
            }
            x = (int16_t)((px + g.cam_x) * 8);
            y = (int16_t)((py + g.cam_y) * 8);
            if (g.flags & 0x40) {
                /* the placement phase: the cell under the pointer as a placement click */
                int c, r;
                if (world_to_cell(x, y >> 1, &c, &r) >= 0)
                    placement_click(c * 32, ((c & 1) + 2 * r) * 16);
                return;
            }
            if (x < area(0) || y < area(1) || x >= area(0) + area(2) || y >= area(1) + area(3) ||
                !g.raw_extra[EX_RADAR])
                return;
            ch = &g_obj[g_chauncey];
            if (sel == 14) {
                if (ch->think != 1 || !money_add(-50))
                    return;
                {
                    int16_t ox = ch->x, oy = ch->y;
                    ch->x = (int16_t)x;
                    ch->y = (int16_t)y;
                    meteor_fall(ch);
                    ch->x = ox;
                    ch->y = oy;
                }
                g.raw_extra[EX_CURSOR] = (uint8_t)sel;
                return;
            }
            if (ch->think == 1 && (x / 8 != ch->x / 8 || y / 8 != ch->y / 8) &&
                (g.raw[ST_SCEN] == 11 || money_add(-50))) {
                teleport(x, y);
                return;
            }
        } else {
            if (g.flags & 0x40) {
                g_input_prev = 0xFFFFFFFFu;
                menu_input(1);
                return;
            }
            if (busy)
                return;
        }
    }
    build_leave();
}

/* Pointer of the overview in build mode (0x1F218: screen slot of the pointer). With the
   joystick only Chauncey's map picture (part 0) at the pointer is shown, and only while
   the view is not scrolling. Returns 1 and the part to draw. */
int pointer_part(int *x, int *y, uint32_t *part)
{
    if ((g.flags & 0x1000) || (g.prev_flags & 0x800) || ((g.prev_flags ^ g.flags) & 0xC0) ||
        g.raw[ST_SCEN] == 13 || !(g.flags & 0x41) || g_chauncey < 0)
        return 0;
    if (g.flags & 0x240)
        return 0;                       /* the arrows: pointer_arrow */
    *x = ex16s(EX_PTR);
    *y = ex16s(EX_PTR + 2);
    *part = g_obj[g_chauncey].part[0];
    return 1;
}

/* 0x1F218, the rest of the pointer's screen slot, once per drawn pass (land_draw):
   - action view: the arrow (set 0x824BC frame 0) at the pointer, shown for the mouse; the
     pointer then goes onto Chauncey - with the joystick always, with the mouse when it is
     closer than 5 pixels on both axes (so he stops under it);
   - overview / placement view while it scrolls: the scroll arrow (frame 1-4) moved to the
     screen edge it points at, shown for the mouse. */
static int arrow_on, arrow_x, arrow_y, arrow_frame;

void pointer_slot(void)
{
    const Obj *ch;
    int px, py, mouse = g.raw_extra[EX_MOUSE];
    arrow_on = 0;
    if ((g.flags & 0x1000) || (g.prev_flags & 0x800) || ((g.prev_flags ^ g.flags) & 0xC0) ||
        g.raw[ST_SCEN] == 13 || g_chauncey < 0)
        return;
    ch = &g_obj[g_chauncey];
    px = ex16s(EX_PTR);
    py = ex16s(EX_PTR + 2);
    if (!(g.flags & 0x41)) {
        int sy = ch->y >> 1;
        arrow_on = mouse;
        arrow_x = px;
        arrow_y = py;
        arrow_frame = 0;
        if (!mouse || (abs((int16_t)(px + g.cam_x - ch->x)) < 5 &&
                       abs((int16_t)(py + g.cam_y - sy)) < 5))
            pointer_set(ch->x - g.cam_x, sy - g.cam_y);
        return;
    }
    if (!(g.flags & 0x240))
        return;
    arrow_on = mouse && g_ptr_frame != 0 && !(g.flags & 0x40);  /* placement: hud.c */
    arrow_frame = (int)g_ptr_frame;
    pointer_arrow_pos(&px, &py);
    arrow_x = px;
    arrow_y = py;
}

/* while the view scrolls the arrow sits at the edge it points at */
void pointer_arrow_pos(int *x, int *y)
{
    const uint8_t *set;
    Frame f;
    if (!(g.flags & 0x200) || g_ptr_frame == 0)
        return;
    set = pkg_asset(&ga.pkg, 0x200001u, 0);
    if (!set || sprite_frame(set, (int)g_ptr_frame, &f))
        return;
    switch (g_ptr_frame) {
    case 1: *y = 0; break;
    case 2: *x = VIEW_W - f.w; break;
    case 3: *y = VIEW_H - f.h; break;
    default: *x = 0; break;
    }
}

int pointer_arrow(int *x, int *y, int *frame)
{
    if (!arrow_on)
        return 0;
    *x = arrow_x;
    *y = arrow_y;
    *frame = arrow_frame;
    return 1;
}

/* 0x216E4 */
static void land_input(void)
{
    const Obj *ch = g_chauncey >= 0 ? &g_obj[g_chauncey] : 0;
    if (g.raw[ST_SCEN] == 13)
        return;
    if (!new_b2()) {
        if (g.flags & 0x40) {
            int16_t px, py;
            pointer_move(&px, &py);
            if (!(g.flags & 0x200) && new_b1())
                placement_click(px + g.cam_x, py + g.cam_y);
            edge_scroll(px, py);
        }
        return;
    }
    if ((g.flags & 0x40) || (ch && ch->after == 1 && (items() & 0x0F) != 13)) {
        g_input_prev = 0xFFFFFFFFu;
        menu_input(1);
    }
}

/* the part of 0x186C4 the screens outside the land need: which device the word came from */
void input_source(uint32_t w)
{
    if (!w)
        return;
    g.raw_extra[EX_MOUSE + 1] = g.raw_extra[EX_MOUSE];
    g.raw_extra[EX_MOUSE] = ((w >> 16) & 3) == 2;
}

/* F3 (0x186C4, key 0x8F of the key table): the options menu, not while a phase starts
   (g_state 0x800), the menu is already the options or the meteor falls; taken at the
   start of the next input_step like the original's key check */
static int options_key;

void step_open_options(void)
{
    /* the screens with their own loops do not read the key */
    if (!g_msgbox && !g_tax && !g_report && !g_shop && !g_saves)
        options_key = 1;
}

void input_step(uint32_t input, unsigned ticks)
{
    if (options_key && !(g.flags & 0x2800) && g.raw[0x2B78] != 13) {
        g.flags |= 0x2000;
        menu_open_on(0);
    }
    options_key = 0;
    /* g_state 0x800 (first pass of a phase) only blocks the keyboard menu keys of
       0x186C4, which the port does not read yet */
    g_input_prev = g_input;             /* input_read 0x22B54 */
    g_input = input;
    if (g_input) {
        g.raw_extra[EX_MOUSE + 1] = g.raw_extra[EX_MOUSE];
        g.raw_extra[EX_MOUSE] = ((g_input >> 16) & 3) == 2;
        if (!g.raw_extra[EX_MOUSE]) {
            if (g_input == g_input_prev) {
                if (rep_at <= ticks) {
                    if (rep_at)
                        g_input_prev = 0;
                    rep_at = ticks + rep_delay;
                    rep_delay = rep_delay < 13 ? 12 : rep_delay - 12;
                }
            } else {
                rep_at = 0;
                rep_delay = 0x40;
            }
        }
    }
    switch (g_mode) {
    case MODE_LAND: land_input(); break;
    case MODE_MENU: menu_input(0); break;
    default: build_input(); break;
    }
}
