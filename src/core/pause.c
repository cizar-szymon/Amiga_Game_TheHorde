/* The pause of a land (0x21DF8) and the cheat words (0x21BAC). docs/ENGINE.md,
   "Pause and cheats". */
#include "pause.h"
#include "game.h"
#include "le.h"
#include "music.h"
#include "village.h"
#include "campaign.h"

#include <string.h>

int g_paused;
static int key_down, init_hold, leaving, state;
static unsigned char word[24];

/* the words of the table at 0x21798, in the order of their effects */
static const char *const cheats[8] = {
    "trot", "turdodor", "lootlord", "trolldrool", "loudtoot", "dolldoor", "rollout", "oddrod"
};

void pause_key(int down)
{
    key_down = down != 0;
}

void pause_reset(void)
{
    if (g_paused && g_music_pause)
        g_music_pause(0);
    g_paused = init_hold = leaving = state = 0;
}

/* 0x21D2F: the effect of word n; g_state 0x80000000 is set while it runs */
static void cheat(int n)
{
    uint32_t keep = g.flags & 0x80000000u;
    g.flags |= 0x80000000u;
    switch (n) {
    case 0: g.flags |= 0x10000000u; break;                  /* Chauncey twice as fast */
    case 1: g.flags |= 0x20000000u; break;                  /* Chauncey takes no harm */
    case 2: if (g.money < 30000) g.money = 30000; break;    /* 30000 crowns */
    case 3: wr_le16(g.raw + 0x2B6C, 0xFFFF); break;          /* every item in the shop */
    case 4: area_grow(0xA00, 0xA00); break;                 /* the whole land to play on */
    case 5: g.flags |= 0x40000000u; break;                  /* the land is won (land_run) */
    case 6: g.flags |= 0x08000000u | 0x400; break;          /* the game ends, every video */
    case 7: g.flags |= 0x04000000u; break;                  /* the village is never lost */
    }
    g.flags = (g.flags & ~0x80000000u) | keep;
}

/* one turn of the loop 0x21BAC: state 0 waits for both buttons and up with the key still
   held, 1 for everything let go; then a letter per press (odd states wait for a change):
   button 1 'o', button 2 't', left 'l', right 'r', up 'u', down 'd'. A press of two that
   makes no letter starts again, so does a word of 20 letters. */
static void letters(uint32_t w)
{
    int c = 0, i, n;
    if (state == 0) {
        state = ((w & 0x180000u) == 0x180000u && (int8_t)(w >> 8) == -1 && key_down) ? 1 : 0;
        return;
    }
    if (state == 1) {
        state = (w == 0 && !key_down) ? 2 : 1;
        return;
    }
    if (w & 0x80000u)
        c = 0x6F;
    if (w & 0x100000u)
        c += 0x74;
    if ((int8_t)w < 0)
        c += 0x6C;
    else if ((int8_t)w > 0)
        c += 0x72;
    if ((int8_t)(w >> 8) < 0)
        c += 0x75;
    else if ((int8_t)(w >> 8) > 0)
        c += 0x64;
    n = (state - 2) >> 1;
    if (state & 1) {
        if (c != word[n])
            state++;
        return;
    }
    if (c == 0)
        return;
    if (c < 0x64 || c > 0x75) {
        state = 0;
        return;
    }
    state++;
    word[n] = (unsigned char)c;
    word[n + 1] = 0;
    for (i = 0; i < 8; i++)
        if (!strcmp((const char *)word, cheats[i])) {
            cheat(i);
            state = 0;
        }
    if (n + 1 == 20)
        state = 0;
}

int pause_step(uint32_t w)
{
    int held;
    if (!g_paused) {
        /* 0x21DF8 from input_read: the key held opens the pause */
        if (!key_down)
            return 0;
        g_paused = 1;
        init_hold = 1;
        state = 0;
        g.flags |= 0x100;
        if (g_music_pause)
            g_music_pause(1);           /* 0x32EC4: the CD music faded out */
        return 1;
    }
    if (leaving) {                      /* 0x21E6C: until the key goes up */
        if (key_down)
            return 1;
        g_paused = leaving = 0;
        g.flags &= ~0x100u;
        if (g_music_pause)
            g_music_pause(0);           /* 0x32F34 */
        return 0;                       /* input_read goes on with this step */
    }
    letters(w);
    held = key_down;
    if (init_hold) {                    /* the press that opened the pause does not end it */
        init_hold = held;
        held = 0;
    }
    if (held)
        leaving = 1;
    return 1;
}
