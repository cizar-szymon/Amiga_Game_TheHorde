/* CD music (0x1C49C set, 0x1C4C8 stop, 0x1C448 MUSIC on/off; g_state 8 = off). The
   platform plays CD track n of the user's copy (docs/ENGINE.md, "Music"). */
#ifndef HORDE_MUSIC_H
#define HORDE_MUSIC_H

/* the platform: play track n (2-13) from its start, looping if loop; n 0 = stop */
typedef void (*MusicHw)(int track, int loop);
extern MusicHw g_music_hw;
/* the platform: the music silent (1) or back (0) while the game is paused; may be NULL */
extern void (*g_music_pause)(int paused);

/* 0x1C49C: the current track; it plays unless the music is off */
void music_set(int track, int loop);
/* 0x1C4C8: stopped, no current track */
void music_stop(void);
/* 0x1C448: MUSIC toggled (g_state 8): stops or starts the current track again */
void music_toggle(void);
/* land_run, the first pass of a phase (0x107EE): the land's track, looping */
void music_phase(void);
int music_track(void);

#endif
