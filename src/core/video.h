/* The videos of the CD (play_video 0x101A0, player 0x308F8 / 0x30B84; docs/ENGINE.md,
   "Videos"). The game asks for a video by name; the platform runs it in real time while
   the game stands still, then the game goes on with done(). */
#ifndef HORDE_VIDEO_H
#define HORDE_VIDEO_H

#include <stdint.h>

/* a video is up: the platform calls video_update instead of a game step */
extern int g_video;
/* the frames have started (after the wait): the sound may go */
extern volatile int g_video_playing;
/* the platform's lock around the sound reader (the sound may be read in another thread) */
extern void (*g_video_audio_lock)(int on);
/* where NAME.VDO / NAME.VDX are; NULL = no videos (the tests, NOVIDEO): video_play only
   reports the name and goes on */
extern const char *g_video_dir;
/* the platform's report of a video asked for (may be NULL) */
extern void (*g_video_log)(const char *name);

/* the video `name` after `wait` ticks (1/128 s) of black; then done() (may be NULL).
   Music and sound effects stop. A missing file goes on at once. */
void video_play(const char *name, void (*done)(void), unsigned wait);
/* the time now (ticks of 1/128 s) and the input word: the frames due are decoded, a new
   key or button ends the video; 1 = the picture changed */
int video_update(uint32_t now, uint32_t input);
/* the picture (320x200) in the size of the VIDEO option; ga.palette holds its colours */
void video_draw(uint8_t *screen);
/* the sound as 16-bit samples at out_rate, n of them; 0 when no video plays */
int video_audio(int16_t *out, int n, unsigned out_rate);
/* a key went down (a platform key event): the video ends, then done() */
void video_key(void);
/* ends a video at once (quit), without done() */
void video_stop(void);

#endif
