/* CD music (docs/ENGINE.md, "Music") */
#include "music.h"
#include "game.h"
#include "assets.h"

MusicHw g_music_hw;
void (*g_music_pause)(int paused);
static int cur, cur_loop;               /* 0x7FC94, 0x7FD0A */

void music_set(int track, int loop)
{
    cur = track;
    cur_loop = loop;
    if (!(g.flags & 8) && g_music_hw)
        g_music_hw(track, loop);
}

void music_stop(void)
{
    if (g_music_hw)
        g_music_hw(0, 0);
    cur = 0;
}

void music_toggle(void)
{
    g.flags ^= 8;
    if (!g_music_hw)
        return;
    if (g.flags & 8)
        g_music_hw(0, 0);
    else if (cur)
        g_music_hw(cur, cur_loop);
}

int music_track(void)
{
    return cur;
}

/* the land's "CDA" objects (0x7EDF4: the fight, 0x7EDF6: the placement phase) */
static const uint32_t cda[5][2] = {
    { 0x3800002, 0x3800102 }, { 0x3C00202, 0x3C00302 }, { 0x4200402, 0x4200502 },
    { 0x4A00602, 0x4A00702 }, { 0x5200802, 0x5200902 } };

void music_phase(void)
{
    uint32_t size = 0;
    const uint8_t *o = g.land < 5 ? pkg_asset(&ga.pkg, cda[g.land][(g.flags & 0x40) != 0], &size) : 0;
    if (o && size >= 4 && o[0] == 'C' && o[1] == 'D' && o[2] == 'A')
        music_set(o[3], 1);
}
