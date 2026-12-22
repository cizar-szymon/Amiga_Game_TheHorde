#include "hud.h"
#include "game.h"
#include "object.h"
#include "assets.h"
#include "menu.h"

#include <stdio.h>
#include <string.h>

#define HUD_SET   0x2000D01u    /* panel pieces (res 16) */
#define HUD_FONT  0x2000C01u    /* small font (res 16) */
#define HUD_PLACE 0x2802501u    /* item pictures of the placement menu */
#define HUD_ITEMS 0x2000E01u    /* item pictures of the menu (res 16 object 2) */
#define HUD_OPTS  0x2000F01u    /* option pictures (0x7FD50): n on, n + 6 off, video 2 / 8 / 14 */


/* colours (low byte of the original colour words) */
#define COL_TEXT     74         /* yellow: health */
#define COL_COUNT    114        /* orange: number in the radar */
#define COL_SELF     176        /* green: Chauncey */
#define COL_KIND2    153        /* object kind 2 */
#define COL_HORDLING 208        /* kinds 16..23 */
#define COL_DIM      199        /* price of an item that cannot be bought now */

static void fill(Surface *s, int x, int y, int w, int h, int c)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            if (i >= s->cx0 && i < s->cx1 && j >= s->cy0 && j < s->cy1)
                s->pix[j * s->pitch + i] = (uint8_t)c;
}

/* Text of a font, baseline y. align 0 = left at x, 1 = centred on x, 2 = right: ends at x. */
void hud_text(Surface *s, const uint8_t *font, int x, int y, const char *str, int align, int c)
{
    Frame f;
    const char *p;
    if (align == 1 || align == 2) {
        int w = 0;
        for (p = str; *p; p++)
            if (font_frame(font, (unsigned char)*p, &f) == 0)
                w += f.w + 1;
        x = align == 2 ? x + 1 - w : x - (w - 1) / 2;
    }
    for (p = str; *p; p++)
        if (font_frame(font, (unsigned char)*p, &f) == 0) {
            sprite_draw_colour(s, &f, x, y, c);
            x += f.w + 1;
        }
}

/* 0x2BBD4: a number ending at x, digits right to left, the thousands mark every three */
void hud_number(Surface *s, const uint8_t *set, int x, int y, uint32_t v)
{
    Frame f;
    unsigned n = 0;
    do {
        n++;
        if ((n & 3) == 0 && sprite_frame(set, 10, &f) == 0) {
            sprite_draw(s, &f, x, y);
            x -= f.w + 1;
        }
        if (sprite_frame(set, (int)(v % 10), &f) == 0) {
            sprite_draw(s, &f, x, y);
            x -= f.w + 1;
        }
        v /= 10;
    } while (v);
}

static const Obj *chauncey(void)
{
    return g_chauncey >= 0 && g_obj[g_chauncey].life != -1 ? &g_obj[g_chauncey] : 0;
}

#define PANEL_W 40
#define PANEL_H 41
static uint8_t panel[PANEL_H][PANEL_W];
static uint8_t panel_mask[PANEL_H][PANEL_W];   /* pixels covered by the panel frame */
static int panel_ok;

static void panel_draw(Surface *s);

void hud_update(void)
{
    Surface p;
    int x, y;
    /* drawn twice over different backgrounds: the pixels that differ are not drawn */
    surf_init(&p, &panel[0][0], PANEL_W, PANEL_H, PANEL_W);
    panel_ok = 0;
    memset(panel, 0x00, sizeof(panel));
    panel_draw(&p);
    memcpy(panel_mask, panel, sizeof(panel));
    memset(panel, 0xFF, sizeof(panel));
    panel_draw(&p);
    for (y = 0; y < PANEL_H; y++)
        for (x = 0; x < PANEL_W; x++)
            panel_mask[y][x] = panel_mask[y][x] != 0x00 || panel[y][x] != 0xFF;
}

/* 0x1F218 in the placement view: the pointer picture (set 0x824BC = asset 0x200001,
   loaded when a mouse is there; frames 1..4 while the view scrolls) at the pointer */
static void place_pointer_draw(Surface *s)
{
    const uint8_t *set;
    Frame f;
    if (!(g.flags & 0x40) || (g.flags & 0x1000) || (g.prev_flags & 0x800) ||
        ((g.prev_flags ^ g.flags) & 0xC0) || g.raw[0x2B78] == 13)
        return;
    set = pkg_asset(&ga.pkg, 0x200001u, 0);
    if (set && sprite_frame(set, (int)g_ptr_frame, &f) == 0) {
        int x = (int16_t)(g.raw_extra[0x48] | g.raw_extra[0x49] << 8);
        int y = (int16_t)(g.raw_extra[0x4A] | g.raw_extra[0x4B] << 8);
        pointer_arrow_pos(&x, &y);
        sprite_draw(s, &f, x, y);
    }
}

/* the mouse arrow of the action view and the overview's scroll arrows (0x1F218) */
static void mouse_arrow_draw(Surface *s)
{
    const uint8_t *set;
    Frame f;
    int x, y, n;
    if (!pointer_arrow(&x, &y, &n))
        return;
    set = pkg_asset(&ga.pkg, 0x200001u, 0);
    if (set && sprite_frame(set, n, &f) == 0)
        sprite_draw(s, &f, x, y);
}

void hud_draw(Surface *s)
{
    int y;
    place_pointer_draw(s);
    mouse_arrow_draw(s);
    if (!panel_ok)
        return;
    for (y = 0; y < PANEL_H; y++) {
        uint8_t *d = s->pix + (s->h - 1 - PANEL_H + y) * s->pitch + s->w - 1 - PANEL_W;
        int x;
        for (x = 0; x < PANEL_W; x++)
            if (panel_mask[y][x])
                d[x] = panel[y][x];
    }
}

/* 0x2DA88 with 0x2D9A4: panel of the item menu: money and the item under the cursor */
/* 0x2DA88 with the options menu (g_state 0x2000): frame 2 of the panel set, the option's
   name centred at the top and its picture for the current setting */
static void options_panel_draw(Surface *s, const uint8_t *set, const uint8_t *font)
{
    static const char *const name[6] = { "MUSIC", "SOUND", "VIDEO", "DETAIL", "QUIT", "EXIT" };
    const uint8_t *pics = pkg_asset(&ga.pkg, HUD_OPTS, 0);
    unsigned cur = g.raw_extra[0x5F], pic = cur;
    Frame f;
    if (cur > 5 || sprite_frame(set, 2, &f))
        return;
    panel_ok = 1;
    sprite_draw(s, &f, 0, 0);
    if ((cur == 0 && (g.flags & 0x08)) || (cur == 1 && (g.flags & 0x10)) ||
        (cur == 3 && (g.flags & 0x80000u)))
        pic += 6;
    else if (cur == 2)
        pic += ((g.flags >> 17) & 3) * 6;
    hud_text(s, font, f.w >> 1, 9, name[cur], 1, COL_TEXT);
    if (pics && sprite_frame(pics, (int)pic, &f) == 0)
        sprite_draw(s, &f, 0, 0);
}

static void menu_panel_draw(Surface *s, const uint8_t *set, const uint8_t *font)
{
    /* placement view: its own pictures (0x7FD4C, loaded with the land), greyed from 13 */
    int place = (g.flags & 0x40) != 0;
    const uint8_t *pics = pkg_asset(&ga.pkg, place ? HUD_PLACE : HUD_ITEMS, 0);
    unsigned cur = g.raw_extra[0x5F];
    Frame f;
    char buf[16];
    int cost, col = COL_TEXT;
    if (g.flags & 0x2000) {
        options_panel_draw(s, set, font);
        return;
    }
    if (sprite_frame(set, 1, &f))      /* frame with the yellow border */
        return;
    panel_ok = 1;
    sprite_draw(s, &f, 0, 0);
    fill(s, 3, 2, 33, 7, 0);
    if (g.money < 10000 && sprite_frame(set, 4, &f) == 0)      /* coin */
        sprite_draw(s, &f, 0, 0);
    sprintf(buf, "%lu", (unsigned long)g.money);
    hud_text(s, font, 36, 9, buf, 2, COL_TEXT);
    cost = item_use(cur, 0);
    if (cost < 0) {
        col = COL_DIM;
        cur += place ? 13 : 16;
        cost = -cost;
    }
    if (pics && sprite_frame(pics, (int)cur, &f) == 0)
        sprite_draw(s, &f, 0, 0);
    if (cost) {
        sprintf(buf, "%d", cost);
        hud_text(s, font, 36, 19, buf, 2, col);
    }
}

static void panel_draw(Surface *s)
{
    const uint8_t *set = pkg_asset(&ga.pkg, HUD_SET, 0);
    const uint8_t *font = pkg_asset(&ga.pkg, HUD_FONT, 0);
    const Obj *ch = chauncey();
    Frame f;
    Surface r;
    char buf[16];
    int px, py, k, refx, refy, weapon;
    if (!set || !font || !ch || sprite_frame(set, 0, &f))
        return;
    if (g_mode == MODE_MENU || g_mode == MODE_BUILD || (g.flags & 0x1000)) {   /* 0x2DA88 */
        menu_panel_draw(s, set, font);
        return;
    }
    if (g.flags & 0x41)                 /* placement / overview: other panel (not yet) */
        return;
    if (f.w != PANEL_W || f.h != PANEL_H)
        return;
    panel_ok = 1;
    px = 0;                             /* on the screen at (319 - 40, 199 - 41) */
    py = 0;
    sprite_draw(s, &f, px, py);
    if (sprite_frame(set, 3, &f) == 0)  /* heart */
        sprite_draw(s, &f, px, py);
    /* health */
    fill(s, px + 11, py + 2, 25, 7, 0);
    sprintf(buf, "%u", (unsigned)(uint16_t)ch->life);
    hud_text(s, font, px + 36, py + 9, buf, 2, COL_TEXT);
    /* radar: 34 x 26 window, 960 x 600 world units around Chauncey */
    r = *s;
    r.cx0 = px + 3; r.cy0 = py + 12; r.cx1 = px + 3 + 34; r.cy1 = py + 12 + 26;
    fill(&r, r.cx0, r.cy0, 34, 26, 0);
    sprintf(buf, "%u", (unsigned)g.raw_extra[0x5C]);
    hud_text(&r, font, r.cx0 + 1, r.cy0 + 7, buf, 0, COL_COUNT);
    refx = (int16_t)(ch->x * 34 / 960) - 17;
    refy = (int16_t)(ch->y * 26 / 600) - 13;
    for (k = g_obj_tail; k != OBJ_NONE; k = g_obj[k].up) {
        const Obj *o = &g_obj[k];
        int dx = o->x - ch->x, dy = (o->y - o->z) - ch->y, c;
        if (dx <= -0x1E1 || dx >= 0x1E1 || dy <= -0x259 || dy >= 0x259)
            continue;
        if (o->life == -1 || (o->flags & 0x40) || (g.flags & 0x1040))
            continue;
        if (o->kind == 2)
            c = COL_KIND2;
        else if (o->kind >= 0x10 && o->kind <= 0x17)
            c = COL_HORDLING;
        else
            continue;
        fill(&r, r.cx0 + (int16_t)(o->x * 34 / 960) - refx - 1,
             r.cy0 + (int16_t)(o->y * 26 / 600) - refy - 1, 2, 2, c);
    }
    fill(&r, r.cx0 + 16, r.cy0 + 12, 2, 2, COL_SELF);
    /* weapon */
    weapon = g.raw[0x2B68] & 0x0F;
    k = weapon == 0 ? 5 : weapon == 0x0B ? 6 : weapon == 0x0D ? 7 : -1;
    if (k >= 0 && sprite_frame(set, k, &f) == 0)
        sprite_draw(s, &f, px, py);
}
