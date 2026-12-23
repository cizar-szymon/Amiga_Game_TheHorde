/* Message box (0x21EAC, 0x21980, 0x21938, 0x217C0). docs/ENGINE.md, "Message box". */
#include "msgbox.h"
#include "game.h"
#include "hud.h"
#include "assets.h"
#include "step.h"
#include "le.h"
#include "pause.h"
#include "../data/exe.h"

#include <stdio.h>
#include <string.h>

#define MSG_FONT   0x2000C01u   /* 0x7FD5C (0x1F07C) */
#define COL_LIGHT  13           /* colour words 0x7B0D, 0x8C06, 0x940A, 0xFF0F */
#define COL_DARK   6
#define COL_FILL   10
#define COL_TEXT   15
#define LINE_H     11
#define MSG_BASE   8            /* baseline of a line below its top */

#define WAIT_TICKS 0x280

char g_msg[MSG_LINES][64];
int g_msgbox;
static unsigned opened_at;
static uint32_t first_word;
static int first_read;

static const char *exe_str(uint32_t table, unsigned i)
{
    const uint8_t *p = exe_data(table + 4 * i, 4);
    const char *s = p ? (const char *)exe_data(rd_le32(p), 1) : 0;
    return s ? s : "";
}

void msg_clear(void)
{
    int i;
    for (i = 0; i < MSG_LINES; i++)
        g_msg[i][0] = 0;
}

void msg_check(unsigned clock)
{
    if (!g_msg[0][0])
        return;
    if ((uint8_t)g_msg[0][0] == 0xFF) {
        const char *kind = exe_str(0x6060C, g.land), *name = exe_str(0x605F8, g.land);
        /* "Tree Realms of Alburga", "Shimto Plains": a kind starting with a space follows */
        if (kind[0] == ' ')
            snprintf(g_msg[0], sizeof g_msg[0], "%s%s", name, kind);
        else
            snprintf(g_msg[0], sizeof g_msg[0], "%s%s", kind, name);
        snprintf(g_msg[1], sizeof g_msg[1], "%s, Year %u", exe_str(0x60620, g.season & 3),
                 (unsigned)(g.season / 4 + 1));
        if (g.money == 0xFFFFFFFFu)
            g.flags |= 0x400;
    }
    g_msgbox = 1;
    opened_at = clock;
    first_read = 0;
}

/* 0x21938: the first word is read at once; a new word that is not 0 after a 0 word ends
   the wait, else 0x280 ticks */
int msg_input(uint32_t w, unsigned clock)
{
    if (!g_msgbox)
        return 1;
    if (!first_read) {
        first_read = 1;
        first_word = w;
        return 0;
    }
    if (first_word != 0)
        first_word = w;
    else if (w != 0)
        goto done;
    if (clock - opened_at < WAIT_TICKS)
        return 0;
done:
    g_msgbox = 0;
    msg_clear();
    g_input = 0x180000;         /* 0x21EAC: both buttons count as held */
    return 1;
}

static void fill(Surface *s, int x, int y, int w, int h, int c)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            if (i >= s->cx0 && i < s->cx1 && j >= s->cy0 && j < s->cy1)
                s->pix[j * s->pitch + i] = (uint8_t)c;
}

static int text_w(const uint8_t *font, const char *str)
{
    Frame f;
    int w = 0;
    for (; *str; str++)
        if (font_frame(font, (unsigned char)*str, &f) == 0)
            w += f.w + 1;
    return w > 0 ? w - 1 : 0;
}

static void draw_box(Surface *s, const char *const *lines, int count)
{
    const uint8_t *font = pkg_asset(&ga.pkg, MSG_FONT, 0);
    int n, i, w = 0, h, x, y;
    if (!font)
        return;
    for (n = 0; n < count && lines[n][0]; n++) {
        int lw = text_w(font, lines[n]);
        if (lw > w)
            w = lw;
    }
    if (!n)
        return;
    h = n * LINE_H;
    x = 160 - w / 2 - 4;
    y = 100 - h / 2 - 4;
    w += 8;
    h += 8;
    /* 0x217C0, frame 2: light top and left, dark right and bottom, then the inside */
    fill(s, x, y, w, 1, COL_LIGHT);
    fill(s, x + 1, y + 1, w - 2, 1, COL_LIGHT);
    fill(s, x, y, 1, h, COL_LIGHT);
    fill(s, x + 1, y + 1, 1, h - 2, COL_LIGHT);
    fill(s, x + w - 1, y + 1, 1, h - 1, COL_DARK);
    fill(s, x + w - 2, y + 2, 1, h - 3, COL_DARK);
    fill(s, x, y + h - 1, w, 1, COL_DARK);
    fill(s, x + 1, y + h - 2, w - 2, 1, COL_DARK);
    fill(s, x + 2, y + 2, w - 4, h - 4, COL_FILL);
    for (i = 0; i < n; i++)
        hud_text(s, font, 160, y + 4 + MSG_BASE + i * LINE_H, lines[i], 1, COL_TEXT);
}

void msg_draw(Surface *s)
{
    if (g_msgbox) {
        const char *lines[MSG_LINES];
        int i;
        for (i = 0; i < MSG_LINES; i++)
            lines[i] = g_msg[i];
        draw_box(s, lines, MSG_LINES);
    } else if (g_paused) {
        /* 0x21980 with the lines at 0x217B8: "Game Paused" and an empty one */
        const uint8_t *t = exe_data(0x602CC, 12);
        const char *line = t ? (const char *)t : "Game Paused";
        draw_box(s, &line, 1);
    }
}
