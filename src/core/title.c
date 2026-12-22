/* The title screen: 0x2B0E0 shows a picture with three entries (asset 0x800201: frames
   0-2 lit, 3-5 plain, 6 the background) over palette 0x800203 and runs input mode
   0x2A740 with g_state 0x400 until an entry is taken:
   - entry 0 (new game): g_state 0x400 cleared, game_main makes land 0;
   - entry 1 (load): g_state 0x20 too; land_run then opens the saved games screen
     (0x2ADDC(0)), and a cancel there (0x420) goes back to the title;
   - entry 2 (quit): 0x400 kept, game_main writes horde.ini and ends (0x10348).
   No input for 0x500 ticks (10 s) starts the demo (g_state 0x20, 0x22870); any input
   stops it again. The keyboard / joystick moves the lit entry up and down (wrapping, no
   repeat); with the mouse the entry under the pointer is lit, outside them none. */
#include "hud.h"
#include "version.h"
#include "music.h"
#include "title.h"
#include "game.h"
#include "assets.h"
#include "mouse.h"
#include "menu.h"
#include "savegame.h"
#include "le.h"
#include "sound.h"
#include <stdio.h>
#include <string.h>

#define TITLE_SET  0x800201u
#define TITLE_PAL  0x800203u
#define ITEMS      3
#define IDLE_TICKS 0x500u       /* 0x4FF < elapsed */
#define EX_PTR     0x48
#define EX_MOUSE   0x58

int g_title;
uint32_t g_options;

static int cur;                 /* frame of the lit entry: 0-2, 3 or more = none */
static uint32_t prev_word, idle5;   /* idle time in ticks * 5 (6.4 ticks per step) */

void options_load(void)
{
    char path[260];
    uint8_t b[4];
    FILE *f;
    savegame_path(path, sizeof path, "horde.ini");
    f = fopen(path, "rb");
    if (!f)
        return;
    if (fread(b, 1, 4, f) == 4)
        g_options = rd_le32(b) & OPTION_BITS;
    fclose(f);
}

void options_save(void)
{
    char path[260];
    uint8_t b[4];
    FILE *f;
    savegame_path(path, sizeof path, "horde.ini");
    f = fopen(path, "wb");
    if (!f)
        return;
    wr_le32(b, g_options & OPTION_BITS);
    fwrite(b, 1, 4, f);
    fclose(f);
}

static int frame_rect(int n, int *x, int *y, int *w, int *h)
{
    const uint8_t *set = pkg_asset(&ga.pkg, TITLE_SET, 0);
    Frame f;
    if (!set || sprite_frame(set, n, &f))
        return 0;
    *x = -f.x;
    *y = -f.y;
    *w = f.w;
    *h = f.h;
    return 1;
}

static void pointer_to(int x, int y)
{
    wr_le16(g.raw_extra + EX_PTR, (uint16_t)x);
    wr_le16(g.raw_extra + EX_PTR + 2, (uint16_t)y);
    mouse_warp(x, y);
}

void title_open(void)
{
    /* blob 0 is black, blob 1 the colours faded in over 0x40 ticks (not yet: at once) */
    const uint8_t *l = pkg_asset(&ga.pkg, TITLE_PAL, 0), *b = l ? pkg_blob(l, 1, 0) : 0;
    int x, y, w, h;
    music_stop();
    if (b)
        assets_set_palette(b);
    g.flags = (g.flags & ~OPTION_BITS) | g_options;
    cur = 0;
    prev_word = 0;                  /* the state block is cleared before the title */
    idle5 = 0;
    g.raw_extra[EX_MOUSE] = g.raw_extra[EX_MOUSE + 1] = 0;
    if (frame_rect(0, &x, &y, &w, &h))  /* the pointer on the middle of entry 0 */
        pointer_to(x + (w >> 1), y + (h >> 1));
    g_title = 1;
}

static int entry_under_pointer(void)
{
    int px = rd_les16(g.raw_extra + EX_PTR), py = rd_les16(g.raw_extra + EX_PTR + 2), i;
    for (i = 0; i < ITEMS; i++) {
        int x, y, w, h;
        if (frame_rect(i, &x, &y, &w, &h) && x <= px && y <= py && px < x + w && py < y + h)
            return i;
    }
    return ITEMS;
}

int title_step(uint32_t w)
{
    uint32_t pw = prev_word;
    int mouse, was_mouse, dy;
    if (!w)
        w = mouse_word(0);
    input_source(w);
    prev_word = w;
    mouse = g.raw_extra[EX_MOUSE];
    was_mouse = g.raw_extra[EX_MOUSE + 1];
    if (w) {
        idle5 = 0;
    } else if ((idle5 += 32) > IDLE_TICKS * 5) {
        g_title = 0;
        return TITLE_DEMO;
    }
    if (mouse) {
        int c = entry_under_pointer();
        if (c != cur)
            snd_ui(0);                  /* 0x2A8AD */
        cur = c;
    } else if (was_mouse && cur >= ITEMS) {
        cur = 0;                        /* back from the mouse with none lit: entry 0 */
        snd_ui(0);
    }
    if ((w & 0x80000u) && !(pw & 0x80000u)) {
        if (cur < ITEMS) {
            snd_ui(1);                  /* 0x2ADCC */
            g_title = 0;
            return cur == 0 ? TITLE_NEW : cur == 1 ? TITLE_LOAD : TITLE_QUIT;
        }
        return TITLE_STAY;
    }
    if (mouse)
        return TITLE_STAY;
    dy = (int8_t)(w >> 8 & 0xFF);
    if (dy && (uint8_t)dy == (uint8_t)(pw >> 8 & 0xFF))
        dy = 0;
    if (dy) {
        cur += dy;
        if (cur < 0)
            cur = ITEMS - 1;
        else if (cur == ITEMS)
            cur = 0;
        snd_ui(0);
    }
    return TITLE_STAY;
}

void title_draw(Surface *s)
{
    const uint8_t *set = pkg_asset(&ga.pkg, TITLE_SET, 0);
    Frame f;
    int i;
    memset(s->pix, 0, (size_t)s->pitch * (size_t)s->h);
    if (!set)
        return;
    if (sprite_frame(set, 6, &f) == 0)
        sprite_draw(s, &f, 0, 0);
    for (i = 0; i < ITEMS; i++)
        if (sprite_frame(set, i == cur ? i : i + ITEMS, &f) == 0)
            sprite_draw(s, &f, 0, 0);
    {   /* the port's release number, bottom right in the brightest colour */
        const uint8_t *font = pkg_asset(&ga.pkg, 0x2000C01u, 0);
        int best = 0, bv = -1;
        for (i = 1; i < 256; i++) {
            int v = ga.palette[i][0] + ga.palette[i][1] + ga.palette[i][2];
            if (v > bv) {
                bv = v;
                best = i;
            }
        }
        if (font)
            hud_text(s, font, 316, 196, "RELEASE " HORDE_VERSION, 2, best);
    }
    mouse_cursor_draw(s);
}
