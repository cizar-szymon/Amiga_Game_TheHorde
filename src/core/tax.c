/* The tax collector at the end of a year (0x2D0E0). docs/ENGINE.md, "The tax collector".

   The screen is a state machine run one input word per game step: the original waits in
   its own loops (0x21F80, wait_until_tick, 0x21FD0); here each wait is a state that looks
   at the tick clock g_clock and the input word of the step. */
#include "tax.h"
#include "game.h"
#include "assets.h"
#include "hud.h"
#include "step.h"
#include "le.h"
#include <stdio.h>
#include <string.h>

#define ST_TAXES   0x10         /* 0x68F48: taxes of the year */
#define ST_EVENT   0x2B78       /* 0x6BAB0: event of the year (1 = no taxes) */

#define TAX_BACK   0x6A0D701u   /* "Tax Time!" picture */
#define TAX_DIGITS 0x6A0D801u   /* digits 0-9 and the thousands mark (frame 10) */
#define TAX_FACE   0x6A0D901u   /* the collector: 0 asking, 1 raising, 2 cross */
#define TAX_FONT   0x6A0DA01u
#define TAX_PALS   0x6A02603u   /* blob 0: colours 0-255 (text), blob 1: 0-127 (pictures) */
#define TAX_TEXT   0x6A02703u   /* 85 lines */

#define COL_TEXT   0x96
#define COL_SUM    0xA9

enum { T_OFF, T_FADE, T_SHOWSUM, T_COUNT, T_LAST };

int g_tax;

static int state, ok, face, nlines, sum_shown;
static char lines[3][48], sum[24];
static int sum_x, sum_y;
static unsigned deadline, delay, count;
static uint32_t first_word;
static int first_seen;
static uint8_t saved_pal[256][3];

static const uint8_t *table(void) { return pkg_asset(&ga.pkg, TAX_TEXT, 0); }

/* line i of the table (0x33BC8 / 0x33CB4 / 0x33C68) */
static void get_line(unsigned i, char *out, size_t n)
{
    uint32_t sz = 0;
    const uint8_t *t = table(), *b = t ? pkg_blob(t, (int)i, &sz) : 0;
    if (!b)
        sz = 0;
    if (sz >= n)
        sz = (uint32_t)n - 1;
    memcpy(out, b ? (const char *)b : "", sz);
    out[sz] = 0;
}

static unsigned line_count(void)
{
    const uint8_t *t = table();
    return t ? (unsigned)pkg_blob_count(t) : 0;
}

static void set_lines(unsigned first)
{
    int i;
    for (i = 0; i < 3; i++)
        get_line(first + (unsigned)i, lines[i], sizeof lines[i]);
    nlines = 3;
}

static void set_sum(unsigned v)
{
    snprintf(sum, sizeof sum, "%u crowns", v);   /* 0x21FF8 + " crowns" (0x60348) */
    sum_x = 0x44;
    sum_y = 0x8B;
    sum_shown = 1;
}

/* 0x21F80 / 0x21FD0: a word is taken only after one 0 word when the first one was not 0 */
static int clicked(uint32_t w)
{
    if (!first_seen) {
        first_seen = 1;
        first_word = w;
        return 0;
    }
    if (first_word != 0) {
        first_word = w;
        return 0;
    }
    return w != 0;
}

static void wait_reset(void) { first_seen = 0; }

void tax_begin(void)
{
    const uint8_t *pals = pkg_asset(&ga.pkg, TAX_PALS, 0);
    memcpy(saved_pal, ga.palette, sizeof saved_pal);
    if (pals) {
        const uint8_t *b = pkg_blob(pals, 0, 0);
        if (b)
            assets_set_palette(b);
        b = pkg_blob(pals, 1, 0);         /* faded in over the pictures' colours */
        if (b)
            assets_set_palette(b);
    }
    ok = 1;
    sum_shown = 0;
    nlines = 0;
    if (g.raw[ST_EVENT] == 1) {
        face = 2;
        set_lines(1);                       /* "NO taxes are due. Bah!" */
    } else {
        face = 0;
        set_lines(line_count() - 3);        /* "Your tax contribution for this year is..." */
    }
    nlines = 0;                             /* the lines come after the fade (0x21F80(0x80)) */
    state = T_FADE;
    deadline = g_clock + 0x80;
    wait_reset();
    g_tax = 1;
}

/* the end of the counting: the next text (0x2D452..0x2D5FE) */
static void count_end(void)
{
    unsigned year = g.season >> 2, idx, a;     /* the winter just ended */
    sum_shown = 0;
    nlines = 0;
    if (g.money == 0xFFFFFFFFu) {
        g.money = 0;
        g.flags |= 0x400;                   /* FAILTAX */
        ok = 0;
        set_lines(line_count() - 6);        /* "Your failure to pay taxes is an OUTRAGE!" */
        face = 2;
        return;
    }
    if (year == g.land + 2u) {
        get_line(0, sum, sizeof sum);       /* "Return to the castle!" */
        sum_x = 0x44 - 0x1C;
        sum_y = 0x8B;
        sum_shown = 1;
        face = 2;
    } else {
        wr_le16(g.raw + ST_TAXES, (uint16_t)(rd_le16(g.raw + ST_TAXES) + 50));
        set_sum(rd_le16(g.raw + ST_TAXES));
        face = 1;
    }
    /* three lines per year: the years of the lands before this one, then this one */
    idx = year;
    for (a = 3; a < g.land + 3u; a++)
        idx += a;
    set_lines((idx + 1) * 3 + 1);
}

/* one round of the counting loop (0x2D3A0..0x2D44C); 0 = done */
static int count_round(uint32_t w)
{
    uint32_t m;
    if (count == 0)
        return 0;
    m = g.money;
    g.money--;
    if (m == 0)
        return 0;                           /* money is 0xFFFFFFFF: not enough */
    if (clicked(w)) {                       /* the rest at once */
        count--;
        if (count > g.money)
            g.money = 0xFFFFFFFFu;
        else
            g.money -= count;
        count = 0;
        return 0;
    }
    if (delay && (count & 1))
        delay--;
    count--;
    return 1;
}

int tax_input(uint32_t w)
{
    switch (state) {
    case T_FADE:
        if (clicked(w) || (int)(g_clock - deadline) > 0) {
            nlines = 3;
            if (g.raw[ST_EVENT] == 1) {
                state = T_LAST;
            } else {
                set_sum(rd_le16(g.raw + ST_TAXES));
                state = T_SHOWSUM;
                deadline = g_clock + 0x100;
            }
            wait_reset();
        }
        return 0;
    case T_SHOWSUM:
        if (clicked(w) || (int)(g_clock - deadline) > 0) {
            state = T_COUNT;
            count = rd_le16(g.raw + ST_TAXES);
            delay = 0x19;
            wait_reset();
            (void)clicked(w);               /* the first word of the counting (0x32478) */
            deadline = g_clock;
        }
        return 0;
    case T_COUNT:
        while ((int)(g_clock - deadline) >= 0) {
            unsigned d = delay;
            if (!count_round(w)) {
                count_end();
                state = T_LAST;
                wait_reset();
                break;
            }
            deadline += d;
            w = 0;                          /* one input word per step */
        }
        return 0;
    case T_LAST:
        if (clicked(w)) {
            memcpy(ga.palette, saved_pal, sizeof saved_pal);
            g.flags |= 0x8000;              /* the land is drawn again */
            g_tax = 0;
            state = T_OFF;
            return 1;
        }
        return 0;
    }
    return 0;
}

int tax_ok(void) { return ok; }

void tax_draw(Surface *s)
{
    const uint8_t *back = pkg_asset(&ga.pkg, TAX_BACK, 0);
    const uint8_t *faces = pkg_asset(&ga.pkg, TAX_FACE, 0);
    const uint8_t *digits = pkg_asset(&ga.pkg, TAX_DIGITS, 0);
    const uint8_t *font = pkg_asset(&ga.pkg, TAX_FONT, 0);
    Frame f;
    int i;
    if (!g_tax)
        return;
    memset(s->pix, 0, (size_t)s->pitch * (size_t)s->h);
    if (back && sprite_frame(back, 0, &f) == 0)
        sprite_draw(s, &f, 0, 0);
    if (faces && sprite_frame(faces, face, &f) == 0)
        sprite_draw(s, &f, 0, 0);
    if (digits)
        hud_number(s, digits, 0x8D, 0xBE, g.money == 0xFFFFFFFFu ? 0 : g.money);
    if (!font)
        return;
    for (i = 0; i < nlines; i++)
        hud_text(s, font, 0x14, 0x5B + 16 * i, lines[i], 0, COL_TEXT);
    if (sum_shown)
        hud_text(s, font, sum_x, sum_y, sum, 0, COL_SUM);
}
