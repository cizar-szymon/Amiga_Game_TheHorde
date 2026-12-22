/* The shop between years (0x2D720, input mode 0x2C6C0). docs/ENGINE.md, "The shop".

   18 entries: 0 "Save game", items 1-16, 0x11 "Done". Entries the land offers (mask
   0x6BAA4, bit k-1 for item k; 0 and 0x11 always) are split into two lists kept in one array
   the way the original keeps them: the shop list (not owned, plus Save and Done) from slot 0
   up, the owned items (bit k+7 of 0x6BAA0) from the last slot down. The shop list is walked
   left / right and shown in the crystal ball; the owned items sit in a three-column grid
   that grows upwards. Button 2 moves between the two, button 1 buys, saves or leaves. */
#include "sound.h"
#include "shop.h"
#include "game.h"
#include "assets.h"
#include "hud.h"
#include "menu.h"
#include "step.h"
#include "le.h"
#include "../data/exe.h"
#include "savegame.h"
#include "mouse.h"
#include <string.h>

#define ST_ITEMS   0x2B68       /* 0x6BAA0: bit k+7 = item k owned */
#define ST_AVAIL   0x2B6C       /* 0x6BAA4: bit k-1 = item k offered in this land */

#define SHOP_ICONS 0x6E0DD01u   /* icons 0-15, frame 16 highlight, 17/18 grid arrows,
                                   19-24 BUY / Done / Save (normal, lit), 25-28 Last / Next */
#define SHOP_BACK  0x6E0DE01u
#define SHOP_DIGIT 0x6E0DF01u   /* small digits and the thousands mark */
#define SHOP_PAL   0x6E02903u
#define PRICES     0x2B9E0u     /* u16 price of each entry */
#define RECTS      0x2BA04u     /* the mouse: BUY sign, Next, Last, the ball {x, y, w, h} */

/* 0x2C49C: what the mouse pointer is on */
enum { HIT_NONE = -6, HIT_BUY = -5, HIT_NEXT = -4, HIT_LAST = -3, HIT_UP = -2, HIT_DOWN = -1 };

#define ENTRIES    18
#define DONE       0x11

int g_shop;

typedef struct {
    uint8_t item, idx;
    uint16_t price;
} Slot;

static Slot slot[ENTRIES];
static int total, nshop, cur, scroll, again, hover = HIT_NONE;
static uint32_t prev_word;
static uint8_t saved_pal[256][3];

static uint32_t items(void) { return rd_le32(g.raw + ST_ITEMS); }
static int owned_item(unsigned k) { return k != 0 && (items() >> ((k + 7) & 31) & 1); }
static int in_grid(int s) { return s >= nshop; }
static int nown(void) { return total - nshop; }
static int grid_slot(int idx) { return total - 1 - idx; }

static uint32_t item_set(unsigned k) { return (uint32_t)(k + 0x38) << 21 | (uint32_t)(k + 0xE0) << 8 | 1; }
static uint32_t item_pal(unsigned k) { return (uint32_t)(k + 0x38) << 21 | (uint32_t)(k + 0x2A) << 8 | 3; }

/* 0x2BE94: a grid entry is on screen when its row is one of the three shown */
static int row_y(int idx) { return 0x9F - 0x1D * (idx / 3 - scroll); }
static int visible(int idx) { int y = (int16_t)row_y(idx); return y < 0xA0 && y > 0x48; }
static int col_x(int idx) { static const int16_t x[3] = { 0xE7, 0xC4, 0x10A }; return x[idx % 3]; }

static void show_scroll_to(int idx)
{
    int step = idx / 3 < scroll ? -1 : 1;
    while (!visible(idx))
        scroll += step;
}

/* the current entry's picture brings its own colours 0x80-0xFF (0x35D28 mode 5) */
static void select_slot(int s)
{
    const uint8_t *l, *b;
    cur = s;
    l = pkg_asset(&ga.pkg, item_pal(slot[s].item), 0);
    b = l ? pkg_blob(l, 0, 0) : 0;
    if (b)
        assets_set_palette(b);
}

/* 0x2BA24 and the start of 0x2D720 */
static void build(void)
{
    const uint8_t *pr = exe_data(PRICES, 2 * ENTRIES);
    uint32_t avail = rd_le32(g.raw + ST_AVAIL);
    Slot tmp[ENTRIES];
    int k, no = 0, b;
    nshop = 0;
    for (k = 0; k < ENTRIES; k++) {
        Slot e;
        if (!(k == 0 || k == DONE || (avail >> ((k - 1) & 31) & 1)))
            continue;
        e.item = (uint8_t)k;
        e.price = pr ? rd_le16(pr + 2 * k) : 0;
        if (!owned_item((unsigned)k)) {
            e.idx = (uint8_t)nshop;
            slot[nshop++] = e;
        } else {
            e.idx = (uint8_t)no;
            tmp[no++] = e;
        }
    }
    total = nshop + no;
    for (k = 0; k < no; k++)
        slot[grid_slot(k)] = tmp[k];
    b = (no + 2) / 3;
    scroll = b < 4 ? 0 : b - 3;
}

void shop_begin(void)
{
    const uint8_t *l = pkg_asset(&ga.pkg, SHOP_PAL, 0), *b = l ? pkg_blob(l, 0, 0) : 0;
    memcpy(saved_pal, ga.palette, sizeof saved_pal);
    if (b)
        assets_set_palette(b);
    build();
    select_slot(again ? nshop - 1 : 0);  /* back from saving: on Done */
    again = 0;
    hover = HIT_NONE;
    prev_word = 0xFFFFFFFFu;            /* what is held on the first step is not new */
    g_shop = 1;
}

void shop_again(void)
{
    again = 1;
    shop_begin();
}

/* 0x2C1DC(0xFF): button 2 moves between the shop and the grid; 0 = went to the grid */
static int toggle(void)
{
    if (!in_grid(cur)) {
        if (nown() == 0)
            return 1;
        select_slot(grid_slot(nown() - 1));
        show_scroll_to(nown() - 1);
        return 0;
    }
    select_slot(nshop > 1 ? 1 : 0);
    return 1;
}

/* button 1 on an item of the shop list */
static void buy(void)
{
    Slot e = slot[cur];
    int b = e.idx, k;
    uint32_t it;
    if (!money_add(-(int32_t)e.price))
        return;
    it = items() | 1u << ((e.item + 7) & 31);
    wr_le32(g.raw + ST_ITEMS, it);
    snd_ui(1);                          /* 0x2CF9E */
    e.idx = (uint8_t)nown();
    nshop--;
    if (b == nshop) {
        cur = 0;
    } else {
        for (k = b; k < nshop; k++) {
            slot[k] = slot[k + 1];
            slot[k].idx = (uint8_t)k;
        }
    }
    slot[nshop] = e;
    if (!visible(e.idx))
        show_scroll_to(e.idx);
    select_slot(cur);
}

static void grid_move(int dx, int dy)
{
    int idx = slot[cur].idx, col = idx % 3, row = idx / 3, c, r, n;
    if (dx == 0)
        c = col;
    else if (col == 0)
        c = dx > 0 ? 2 : 1;
    else if (col == 1)
        c = dx < 1;
    else
        c = dx < 0 ? 0 : 2;
    if (dy == 0 || row - dy < 0) {
        r = row;
    } else {
        r = row - dy;
        if (r * 3 < nown() && nown() <= r * 3 + c)
            c = 0;
    }
    if (c == col && r == row)
        return;
    n = c + r * 3;
    if (n >= nown())
        return;
    snd_ui(0);                          /* 0x2CEA1 */
    select_slot(grid_slot(n));
    if (!visible(n))
        show_scroll_to(n);
}

static int in_rect(int px, int py, int x, int y, int w, int h)
{
    return px >= x && py >= y && px < x + w && py < y + h;
}

static int hit_test(void)
{
    const uint8_t *r = exe_data(RECTS, 32), *icons = pkg_asset(&ga.pkg, SHOP_ICONS, 0);
    int px = rd_les16(g.raw_extra + 0x48), py = rd_les16(g.raw_extra + 0x4A), i;
    Frame f;
    for (i = 0; r && i < 4; i++)
        if (in_rect(px, py, rd_les16(r + 8 * i), rd_les16(r + 8 * i + 2),
                    rd_les16(r + 8 * i + 4), rd_les16(r + 8 * i + 6)))
            return i == 3 ? HIT_BUY : HIT_BUY + i;
    for (i = 0; icons && i < 2; i++)    /* the grid arrows, shown or not */
        if (sprite_frame(icons, 17 + i, &f) == 0 && in_rect(px, py, -f.x, -f.y, f.w, f.h))
            return i ? HIT_DOWN : HIT_UP;
    for (i = 0; icons && i < nown(); i++)
        if (visible(i) && sprite_frame(icons, slot[grid_slot(i)].item - 1, &f) == 0 &&
            in_rect(px, py, col_x(i), row_y(i), f.w, f.h))
            return i;
    return HIT_NONE;
}

/* 0x2C1DC(idx) from the shop list: onto grid entry idx */
static void to_grid(int idx)
{
    select_slot(grid_slot(idx));
    if (!visible(idx))
        show_scroll_to(idx);
}

static void shop_step(int dx)
{
    int i = slot[cur].idx;
    if (nshop < 2)
        return;
    snd_ui_quiet();                     /* 0x2D02E */
    if (dx > 0)
        select_slot(i == nshop - 1 ? 0 : cur + 1);
    else
        select_slot(i == 0 ? nshop - 1 : cur - 1);
}

/* button 1 with the mouse (0x2C8D3) */
static void mouse_click(void)
{
    int grid = in_grid(cur);
    switch (hover) {
    case HIT_NONE:
        break;
    case HIT_BUY:
    case HIT_NEXT:
    case HIT_LAST:
        if (grid) {
            toggle();
            snd_ui_quiet();
        } else
            shop_step(hover == HIT_NEXT ? 1 : -1);
        break;
    case HIT_UP:
        if (nown() > 0 && !visible(nown() - 1)) {
            scroll++;
            snd_ui(0);                  /* 0x2CAFC */
        }
        break;
    case HIT_DOWN:
        if (scroll) {
            scroll--;
            snd_ui(0);
        }
        break;
    default:
        if (!grid)
            to_grid(hover);
        else if (slot[cur].idx != hover)
            select_slot(grid_slot(hover));
        snd_ui(0);
        break;
    }
}

int shop_input(uint32_t w)
{
    uint32_t pw = prev_word;
    int b1, b2, dx, dy, n, mouse = g.raw_extra[0x58], was_mouse = g.raw_extra[0x59];
    prev_word = w;
    hover = mouse ? hit_test() : HIT_NONE;
    b1 = (w & 0x80000u) && !(pw & 0x80000u);
    b2 = (w & 0x100000u) && !(pw & 0x100000u);
    if (b2 && !mouse) {
        if (toggle() == 0)
            snd_ui(0);                      /* 0x2C8AF */
        else
            snd_ui_quiet();
        return 0;
    }
    if (b1 && mouse && (in_grid(cur) || hover != HIT_BUY)) {
        mouse_click();
        return 0;
    }
    if (b1) {
        Slot *e = &slot[cur];
        if (e->item == 0) {                 /* 0x2ADDC(1), then the shop again on Done */
            snd_ui(1);
            memcpy(ga.palette, saved_pal, sizeof saved_pal);
            g_shop = 0;
            saves_open(1);
            return 0;
        }
        if (e->item == DONE) {
            snd_ui(1);
            memcpy(ga.palette, saved_pal, sizeof saved_pal);
            g.flags |= 0x8000;
            g_shop = 0;
            return 1;
        }
        if (!in_grid(cur))
            buy();
        return 0;
    }
    n = in_grid(cur) ? nown() : nshop;
    dx = (int8_t)(w & 0xFF);
    if (n == 1 || (dx && (was_mouse || (uint8_t)dx == (uint8_t)(pw & 0xFF))))
        dx = 0;
    dy = 0;
    if (in_grid(cur)) {
        dy = (int8_t)(w >> 8 & 0xFF);
        if (dy && (was_mouse || (uint8_t)dy == (uint8_t)(pw >> 8 & 0xFF)))
            dy = 0;
    }
    if (!dx && !dy)
        return 0;
    if (in_grid(cur))
        grid_move(dx, dy);
    else
        shop_step(dx);
    return 0;
}

static void frame_at(Surface *s, const uint8_t *set, int n, int x, int y)
{
    Frame f;
    if (set && sprite_frame(set, n, &f) == 0)
        sprite_draw(s, &f, x, y);
}

void shop_draw(Surface *s)
{
    const uint8_t *icons = pkg_asset(&ga.pkg, SHOP_ICONS, 0);
    const uint8_t *digits = pkg_asset(&ga.pkg, SHOP_DIGIT, 0);
    const uint8_t *pic;
    const Slot *e = &slot[cur];
    int i, label;
    if (!g_shop)
        return;
    memset(s->pix, 0, (size_t)s->pitch * (size_t)s->h);
    frame_at(s, pkg_asset(&ga.pkg, SHOP_BACK, 0), 0, 0, 0);
    /* 0x2BD74: the picture in the ball, its text panel, the price, the button */
    pic = pkg_asset(&ga.pkg, item_set(e->item), 0);
    frame_at(s, pic, 0, 0, 0);
    frame_at(s, pic, 1, 0, 0);
    if (e->price && digits)
        hud_number(s, digits, 0x11D, 0x11, e->price);
    label = e->item == 0 ? 23 : e->item == DONE ? 21 : 19;
    frame_at(s, icons, label + (hover == HIT_BUY), 0, 0);
    if (hover == HIT_LAST || hover == HIT_NEXT)     /* the lit Last / Next */
        frame_at(s, icons, hover == HIT_LAST ? 26 : 28, 0, 0);
    /* 0x2BF60: the grid, the arrows when rows are hidden above or below */
    for (i = 0; i < nown(); i++) {
        const Slot *g1 = &slot[grid_slot(i)];
        if (!visible(i))
            continue;
        frame_at(s, icons, g1->item - 1, col_x(i), row_y(i));
        if (grid_slot(i) == cur)
            frame_at(s, icons, 16, col_x(i), row_y(i));
    }
    if (nown() > 0) {
        if (!visible(nown() - 1))
            frame_at(s, icons, 17, 0, 0);
        if (!visible(0))
            frame_at(s, icons, 18, 0, 0);
    }
    if (digits)
        hud_number(s, digits, 0x118, 0xC6, g.money);
    mouse_cursor_draw(s);
}
