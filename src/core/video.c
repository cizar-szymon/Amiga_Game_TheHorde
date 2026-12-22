/* The videos of the CD (docs/ENGINE.md, "Videos") */
#include "video.h"
#include "game.h"
#include "assets.h"
#include "sound.h"
#include "music.h"
#include "../fmv/ratvid.h"
#include <stdio.h>
#include <string.h>

int g_video;
volatile int g_video_playing;
const char *g_video_dir;
void (*g_video_log)(const char *name);
void (*g_video_audio_lock)(int on);

static Ratvid pic, aud;                 /* two readers of one file: picture and sound */
static int pic_open, snd_open, level, prev_in, waiting;
static void (*done_fn)(void);
static uint8_t saved[256][3];
static uint32_t t0;                     /* the time of frame 0 */
static unsigned shown;                  /* frames decoded */
static uint32_t snd_pos, snd_frac;      /* in the sound reader's current frame */

static void lock(int on)
{
    if (g_video_audio_lock)
        g_video_audio_lock(on);
}

/* the segment's colours; level 1 (the doubled picture with gaps) brightens them by a
   quarter as 0x3CCB4 does: four bytes at a time from byte 4, the fourth left alone */
static void colours(void)
{
    uint8_t p[768];
    int i;
    memcpy(p, pic.pal, sizeof p);
    if (level == 1)
        for (i = 4; i < 768; i++)
            if ((i & 3) != 3) {
                unsigned v = p[i] + (p[i] >> 2);
                p[i] = (uint8_t)(v > 255 ? 255 : v);
            }
    for (i = 0; i < 768; i++) {
        unsigned v = p[i] >> 2;         /* the VGA's 6 bits */
        ga.palette[i / 3][i % 3] = (uint8_t)((v << 2) | (v >> 4));
    }
    pic.pal_new = 0;
}

static void close_all(void)
{
    lock(1);
    if (snd_open)
        rv_close(&aud);
    snd_open = 0;
    lock(0);
    if (pic_open)
        rv_close(&pic);
    pic_open = 0;
}

static void finish(void)
{
    void (*fn)(void) = done_fn;
    close_all();
    memcpy(ga.palette, saved, sizeof saved);
    g_video = g_video_playing = 0;
    done_fn = 0;
    if (fn)
        fn();
}

void video_key(void)
{
    if (g_video)
        finish();
}

void video_stop(void)
{
    if (!g_video)
        return;
    close_all();
    memcpy(ga.palette, saved, sizeof saved);
    g_video = g_video_playing = 0;
    done_fn = 0;
}

/* 0x308F8: NAME.VDO, else NAME.VDX */
static int open_file(Ratvid *v, const char *name, int audio_only)
{
    char path[300], up[16];
    int i;
    for (i = 0; name[i] && i < 15; i++)
        up[i] = (char)(name[i] >= 'a' && name[i] <= 'z' ? name[i] - 32 : name[i]);
    up[i] = 0;
    snprintf(path, sizeof path, "%s/%s.VDO", g_video_dir, up);
    if (!rv_open(v, path, audio_only))
        return 0;
    snprintf(path, sizeof path, "%s/%s.VDX", g_video_dir, up);
    return rv_open(v, path, audio_only);
}

void video_play(const char *name, void (*done)(void), unsigned wait)
{
    if (g_video_log)
        g_video_log(name);
    video_stop();
    if (!g_video_dir || open_file(&pic, name, 0)) {
        if (done)
            done();
        return;
    }
    pic_open = 1;
    lock(1);
    snd_open = !open_file(&aud, name, 1);
    snd_pos = snd_frac = 0;
    aud.alen = 0;
    lock(0);
    music_stop();                       /* 0x10220 */
    snd_stop_all();
    memcpy(saved, ga.palette, sizeof saved);
    memset(ga.palette, 0, sizeof ga.palette);
    level = (int)(((g.flags & 0x60000u) >> 17) % 3);   /* 0x306AC */
    done_fn = done;
    shown = 0;
    prev_in = -1;                       /* a key held at the start must go up first */
    waiting = (int)wait;
    t0 = 0;
    g_video = 1;
}

int video_update(uint32_t now, uint32_t in)
{
    int changed = 0;
    if (!g_video)
        return 0;
    if (((in >> 16) & 3) == 2)          /* the mouse's words count only with a button */
        in &= 0x980000u;
    if (in && prev_in == 0) {           /* play_video: a new key or button ends it */
        finish();
        return 1;
    }
    prev_in = in ? 1 : 0;
    if (!t0)
        t0 = now + (uint32_t)waiting + 1;
    if ((int32_t)(now - t0) < 0)
        return 0;
    g_video_playing = 1;
    /* frame k is due at t0 + k * 128 / fps */
    while ((uint32_t)(now - t0) * pic.fps >= (uint32_t)shown * 128u) {
        int r = rv_next(&pic);
        if (r <= 0) {
            finish();
            return 1;
        }
        if (pic.pal_new)
            colours();
        shown++;
        changed = 1;
    }
    return changed;
}

void video_draw(uint8_t *s)
{
    unsigned x, y, w = pic.w, h = pic.h;
    memset(s, 0, 320 * 200);
    if (!g_video || !pic_open || !shown)
        return;
    if (level == 0) {                   /* the picture as it is, centred */
        unsigned ox = w < 320 ? (320 - w) / 2 : 0, oy = h < 200 ? (200 - h) / 2 : 0;
        for (y = 0; y < h && y < 200; y++)
            memcpy(s + (oy + y) * 320 + ox, pic.pix + y * w, w < 320 ? w : 320);
        return;
    }
    if (w * 2 > 320 || h * 2 > 200)
        return;
    {
        unsigned ox = (320 - 2 * w) / 2, oy = (200 - 2 * h) / 2;
        for (y = 0; y < h; y++) {
            const uint8_t *p = pic.pix + y * w;
            uint8_t *d = s + (oy + 2 * y) * 320 + ox;
            if (level == 1)             /* 0x45A42: every second pixel of every second row */
                for (x = 0; x < w; x++)
                    d[2 * x] = p[x];
            else {                      /* 0x456EA: each pixel 2 x 2 */
                for (x = 0; x < w; x++)
                    d[2 * x] = d[2 * x + 1] = p[x];
                memcpy(d + 320, d, 2 * w);
            }
        }
    }
}

int video_audio(int16_t *out, int n, unsigned out_rate)
{
    uint32_t step;
    int i;
    if (!g_video || !snd_open || !out_rate || !g_video_playing)
        return 0;
    step = ((uint32_t)aud.rate << 16) / out_rate;
    for (i = 0; i < n; i++) {
        while (snd_pos >= aud.alen) {
            if (rv_next(&aud) <= 0) {
                aud.alen = 0;
                snd_open = 0;
                rv_close(&aud);
                return i;
            }
            snd_pos = 0;
        }
        out[i] = (int16_t)(((int)aud.audio[snd_pos] - 128) << 8);
        snd_frac += step;
        snd_pos += snd_frac >> 16;
        snd_frac &= 0xFFFF;
    }
    return n;
}
