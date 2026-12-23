/* AmiHorde host build (PC, SDL2): the game from its title screen, or (tests) a demo
   segment or a new game straight away.
   horde [-data DIR] [-demo N] [-shot FILE.bmp] [-steps N] [-trace] [-scale N] [-noobj]
         [-cycle N] [-pause] [-new L ...] [-load N] [-savedir DIR]
   DIR must hold HORDE.PKG and HORDE.EXE from the CD (default extracted/cd).
   Without -demo, -new and -load the game starts at the title screen: New game, Load
   game, Quit; 10 s without input plays the demo. In a game: F2 the saved games screen,
   F3 the options menu, Esc back to the title (at the title: quit).
   -steps N: run N logic steps first (with -shot: headless, then save the frame).
   -trace: print Chauncey's state after every step.
   -otrace K: also the objects of kind K (256 = all) after every step.
   -ctrace: print every contact of two objects (collision handlers called).
   -nosound: no sound output. -wav FILE: (headless) the sound mixed to a WAV file.
   -strace: print every sound started.
   -music DIR: the CD tracks as trackNN.wav (rips of the CD, 44.1 kHz) or trackNN.raw (made
   by tools/make_music.py for the Amiga: 16-bit big-endian mono, 22 050 Hz); default
   extracted/audio. -nomusic: no music.
   -loadstate FILE: a bug report's bugNNN.bin, the land goes on from that step.
   -bugreport (test, with -steps): the F10 report after the steps, then quit.
   F10: bug report, a drawer bugNNN in the save directory with bugNNN.txt,
   bugNNN-screen.bmp and bugNNN.bin (src/core/bugreport.c).
   -cheat STEP WORD (test): from step STEP the pause key and the joystick enter WORD in
   the game's pause like a player (both buttons and up with the key held, a letter per
   press: Z o, X t, arrows l r u d), then the pause ends.
   Keys: P or F1 the game's pause, Pause stops the program (N one step, arrows scroll),
   D next demo segment, O objects on/off, S screenshot, Esc quit (-demo / -new). */
#include "../../core/version.h"
#include "../../core/video.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../core/game.h"
#include "../../core/bugreport.h"
#include "../../core/assets.h"
#include "../../core/terrain.h"
#include "../../core/object.h"
#include "../../core/anim.h"
#include "../../core/palcycle.h"
#include "../../core/hud.h"
#include "../../core/season.h"
#include "../../core/landgen.h"
#include "../../core/campaign.h"
#include "../../core/msgbox.h"
#include "../../core/pause.h"
#include "../../core/sound.h"
#include "../../core/music.h"
#include "../../core/segue.h"
#include "../../core/newgame.h"
#include "../../core/le.h"
#include "../../core/rnd.h"
#include "../../core/step.h"
#include "../../core/collide.h"
#include "../../core/vel.h"
#include "../../core/hordling.h"
#include "../../core/world.h"
#include "../../core/menu.h"
#include "../../core/items.h"
#include "../../core/tax.h"
#include "../../core/shop.h"
#include "../../core/savegame.h"
#include "../../core/sys.h"
#include "../../core/mouse.h"
#include "../../core/village.h"
#include "../../core/title.h"
#include "../../data/exe.h"
#include "../../data/lzhuf.h"

#define SCR_W 320
#define SCR_H 200

static uint8_t screen[640 * 480];
static int cur_w = SCR_W, cur_h = SCR_H;    /* what screen holds: the land view or 320 x 200 */
static int disp_w = SCR_W, disp_h = SCR_H;  /* -screen WxH: the window's picture */
static uint8_t *demo;
static uint32_t demo_size;
static int draw_objects = 1;
static int cycle_steps;            /* -cycle N: palette cycle steps before -shot */
static long demo_pos;              /* next input word of the demo */
static int cur_seg;
static int trace;
static int gen_test;
static int new_land = -1;           /* -new N: a new game on land N */
static int load_slot = -1;          /* -load N: the saved game of slot N (0-9) */
static unsigned long f9_step;       /* -f9 STEP: test, the load key at that step */
static int nosound;                  /* -nosound */
static int nomouse;                 /* -nomouse: the window leaves the mouse alone */
static int win_scale = 3;
static int demo_given;              /* -demo N: the demo viewer */

/* the game from the title (no -demo / -new / -load): what runs now */
enum { FL_TITLE, FL_LOAD, FL_GAME, FL_DEMO };
static int flow = -1;               /* -1: the test modes */
static unsigned long flow_steps;    /* steps since the start, for -input in the title */

#include <dirent.h>
int sys_list_dir(const char *dir, char names[][SYS_NAME], int max)
{
    DIR *d = opendir(dir && *dir ? dir : ".");
    struct dirent *e;
    int n = 0;
    if (!d)
        return 0;
    while (n < max && (e = readdir(d)) != NULL)
        if (strlen(e->d_name) < SYS_NAME)
            strcpy(names[n++], e->d_name);
    closedir(d);
    return n;
}

#include <sys/stat.h>
int sys_make_dir(const char *path)
{
#ifdef _WIN32
    return mkdir(path) == 0;
#else
    return mkdir(path, 0777) == 0;
#endif
}

static char run_opts[300];          /* the options of this run, for the bug report */
static const char *load_file;       /* -loadstate FILE */
static int bug_test;                /* -bugreport */
static uint32_t new_seed = 1;
static int nolose;                 /* -nolose: g_state bit 26, a lost village is no game over (test) */
static int place_steps = -1;        /* -place N: the placement phase lasts N steps (test) */       /* -seed S: random seed before the land is made */                /* -gen: make the land from the snapshot's map seed and compare */

/* -gen: the land made from the map seed against the map of the snapshot (which the game
   changed since): equal terrain kinds and occupancy, and a picture of the differences */
static void gen_compare(void)
{
    static uint16_t map0[MAPA_H][MAPA_W];
    static uint8_t occ0[MAPA_H][MAPA_W];
    int r, c, same_t = 0, same_o = 0, n = 0;
    memcpy(map0, g.map, sizeof map0);
    memcpy(occ0, g.occ, sizeof occ0);
    if (land_generate()) {
        printf("land %u: generator not ported\n", g.land);
        return;
    }
    for (r = 0; r < MAP_H; r++) {
        char line[MAP_W + 1];
        for (c = 0; c < MAP_W; c++) {
            unsigned t0 = map0[r + 2][c + 2] & 15, t1 = g.map[r + 2][c + 2] & 15;
            unsigned o0 = occ0[r + 2][c + 2] & 63, o1 = g.occ[r + 2][c + 2] & 63;
            n++;
            same_t += t0 == t1;
            same_o += o0 == o1;
            line[c] = t0 != t1 ? 'T' : o0 != o1 ? (o1 == 8 ? 'g' : o0 == 8 ? 't' : 'o') : ".:~^"[t1 == 2 ? 2 : t1 == 4 ? 3 : o1 == 8];
        }
        line[MAP_W] = 0;
        printf("%s\n", line);
    }
    printf("land %u seed %08lx: terrain %d/%d equal, occupancy %d/%d equal\n", g.land,
           (unsigned long)g.map_seed, same_t, n, same_o, n);
    {
        /* the village of the first seasons: houses of the snapshot and made ones */
        unsigned seasons = g.season + 1u, land = g.land, i;
        uint32_t seed = g.map_seed;
        game_new();
        g.map_seed = seed;
        if (land_make(land))
            return;
        for (i = 0; i < seasons; i++) {
            phase_begin();
            g.flags |= 0x40;
            for (r = 0; r < MAP_H; r++)
                for (c = 0; c < MAP_W; c++) {
                    unsigned o0 = occ0[r + 2][c + 2] & 63, o1 = g.occ[r + 2][c + 2] & 63;
                    if ((o0 >= 12 && o0 < 15) || (o1 >= 12 && o1 < 15))
                        if (i + 1 == seasons || o1 != o0)
                            printf("season %u house cell %2d,%2d: snapshot %2u made %2u%s\n", i, c, r,
                                   o0, o1, o0 == o1 ? "" : "  <>");
                }
        }
    }
}

/* 128 Hz clock like the original RTC tick counter */
static uint32_t ticks128(void)
{
    return (uint32_t)((uint64_t)SDL_GetTicks() * 128 / 1000);
}

/* ---- sound: SDL audio (live) or a WAV file of the mix (headless -wav) ---- */
#define AUDIO_RATE 22050
static SDL_AudioDeviceID audio_dev;
static const char *wav_name;
static int16_t *wav_buf;
static size_t wav_n, wav_cap;
static uint32_t wav_ticks, wav_done;

/* the music: the whole track in memory as mono 16-bit at mus_rate */
static const char *music_dir = "extracted/audio";
static int16_t *mus;
static uint32_t mus_n, mus_rate, mus_pos, mus_frac;
static int mus_loop, nomusic, mus_paused;

static void music_free(void)
{
    free(mus);
    mus = NULL;
    mus_n = 0;
}

static uint8_t *file_read(const char *path, long *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *d;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    *size = ftell(f);
    fseek(f, 0, SEEK_SET);
    d = malloc((size_t)*size + 1);
    if (d && fread(d, 1, (size_t)*size, f) != (size_t)*size) {
        free(d);
        d = NULL;
    }
    fclose(f);
    return d;
}

/* a WAV (16-bit PCM, mono or stereo) or the Amiga raw file */
static int music_load(int track)
{
    char path[512];
    long size, i;
    uint8_t *d;
    music_free();
    snprintf(path, sizeof path, "%s/track%02d.wav", music_dir, track);
    if ((d = file_read(path, &size)) && size > 44 && !memcmp(d, "RIFF", 4)) {
        long p = 12, ch = 2;
        while (p + 8 <= size) {
            uint32_t len = rd_le32(d + p + 4);
            if (!memcmp(d + p, "fmt ", 4)) {
                ch = rd_le16(d + p + 10);
                mus_rate = rd_le32(d + p + 12);
            } else if (!memcmp(d + p, "data", 4)) {
                long n = (long)(len > (uint32_t)(size - p - 8) ? (uint32_t)(size - p - 8) : len) / (2 * ch);
                mus = malloc((size_t)n * 2);
                for (i = 0; mus && i < n; i++) {
                    int v = (int16_t)rd_le16(d + p + 8 + i * 2 * ch);
                    if (ch == 2)
                        v = (v + (int16_t)rd_le16(d + p + 10 + i * 4)) / 2;
                    mus[i] = (int16_t)v;
                }
                mus_n = mus ? (uint32_t)n : 0;
                break;
            }
            p += 8 + len + (len & 1);
        }
    } else {
        free(d);
        snprintf(path, sizeof path, "%s/track%02d.raw", music_dir, track);
        d = file_read(path, &size);
        if (d && (mus = malloc((size_t)size))) {
            for (i = 0; i < size / 2; i++)
                mus[i] = (int16_t)(d[2 * i] << 8 | d[2 * i + 1]);
            mus_n = (uint32_t)(size / 2);
            mus_rate = 22050;
        }
    }
    free(d);
    mus_pos = mus_frac = 0;
    return mus_n != 0;
}

static void audio_lock(void);
static void audio_unlock(void);

static void music_play(int track, int loop)
{
    audio_lock();
    if (track && !nomusic)
        music_load(track);
    else
        music_free();
    mus_loop = loop;
    audio_unlock();
}

static void music_pause(int on)
{
    mus_paused = on;
}

static void audio_cb(void *u, Uint8 *stream, int len)
{
    int16_t *out = (int16_t *)stream;
    int i, n = len / 2;
    uint32_t step;
    (void)u;
    snd_mix(out, n, AUDIO_RATE);
    if (g_video_playing) {
        static int16_t vb[4096];
        int m = n > 4096 ? 4096 : n;
        m = video_audio(vb, m, AUDIO_RATE);
        for (i = 0; i < m; i++) {
            int v = out[i] + vb[i] / 2;
            out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    }
    if (!mus_n || mus_paused)
        return;
    step = (uint32_t)(((uint64_t)mus_rate << 16) / AUDIO_RATE);
    for (i = 0; i < n && mus_n; i++) {
        int v;
        if (mus_pos >= mus_n) {
            if (!mus_loop) {
                music_free();
                break;
            }
            mus_pos = 0;
        }
        v = out[i] + mus[mus_pos] / 2;
        out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        mus_frac += step;
        mus_pos += mus_frac >> 16;
        mus_frac &= 0xFFFF;
    }
}

static void audio_open(void)
{
    SDL_AudioSpec want, have;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0)
        return;
    memset(&want, 0, sizeof want);
    want.freq = AUDIO_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = audio_cb;
    audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (audio_dev)
        SDL_PauseAudioDevice(audio_dev, 0);
}

static void print_music(int track, int loop)
{
    if (track) printf("step %lu: music track %d%s\n", g_step, track, loop ? " (loop)" : ""); else printf("step %lu: music stop\n", g_step);
}

static void print_sound(uint32_t bank, unsigned n, int ch, unsigned rate, unsigned prio)
{
    printf("step %lu: sound %07lx/%u on %d, %u Hz, priority %u\n", g_step, (unsigned long)bank, n,
           ch, rate, prio);
}

static void audio_lock(void) { if (audio_dev) SDL_LockAudioDevice(audio_dev); }
static void audio_unlock(void) { if (audio_dev) SDL_UnlockAudioDevice(audio_dev); }
static void video_lock(int on) { if (on) audio_lock(); else audio_unlock(); }

/* headless: the sound clock follows the game's steps; the mix up to it goes to the file */
static void wav_step(void)
{
    uint32_t want;
    size_t n;
    wav_ticks += g_step_wait ? g_step_wait : 6;
    g_snd_ticks = wav_ticks;
    snd_update();
    if (!wav_name)
        return;
    want = (uint32_t)((uint64_t)wav_ticks * AUDIO_RATE / 128);
    n = want - wav_done;
    if (wav_n + n > wav_cap) {
        wav_cap = (wav_n + n) * 2;
        wav_buf = realloc(wav_buf, wav_cap * sizeof *wav_buf);
        if (!wav_buf)
            exit(1);
    }
    snd_mix(wav_buf + wav_n, (int)n, AUDIO_RATE);
    wav_n += n;
    wav_done = want;
}

static void put32(FILE *f, uint32_t v) { uint8_t b[4]; wr_le32(b, v); fwrite(b, 1, 4, f); }
static void put16(FILE *f, unsigned v) { uint8_t b[2]; wr_le16(b, (uint16_t)v); fwrite(b, 1, 2, f); }

static void wav_write(void)
{
    FILE *f;
    size_t i;
    if (!wav_name || !(f = fopen(wav_name, "wb")))
        return;
    fwrite("RIFF", 1, 4, f); put32(f, (uint32_t)(36 + wav_n * 2));
    fwrite("WAVEfmt ", 1, 8, f); put32(f, 16); put16(f, 1); put16(f, 1);
    put32(f, AUDIO_RATE); put32(f, AUDIO_RATE * 2); put16(f, 2); put16(f, 16);
    fwrite("data", 1, 4, f); put32(f, (uint32_t)(wav_n * 2));
    for (i = 0; i < wav_n; i++)
        put16(f, (uint16_t)wav_buf[i]);
    fclose(f);
}

/* offset of demo segment n (0-based) or -1 */
static long demo_segment(int n)
{
    long p = 0;
    int k = -1;
    while (p + 4 <= (long)demo_size) {
        if (demo[p] == 0xFF && demo[p + 1] == 0xFF && demo[p + 2] == 0xFF && demo[p + 3] == 0xFF) {
            if (++k == n)
                return p;
            p += 4 + STATE_SIZE + EXTRA_SIZE + 4;
            /* skip object records */
            while (p < (long)demo_size && demo[p]) {
                int len = demo[p];
                int parts = demo[p + 1 + 0x16];
                p += 1 + len + 4 * parts;
            }
            p++;
            continue;
        }
        p += 4;
    }
    return -1;
}

static int load_demo(const char *dir)
{
    char path[600];
    const uint8_t *blob;
    uint32_t n;
    blob = pkg_asset(&ga.pkg, 0x00A00303, 0);     /* resource 4 */
    (void)path; (void)dir;
    if (!blob)
        return -1;
    blob = pkg_blob(blob, 0, &n);
    demo = lzhuf_decode(blob, n, &demo_size);
    return demo ? 0 : -1;
}

static int show_segment(int n)
{
    long p = demo_segment(n), used;
    if (p < 0 || (used = game_load_snapshot_state(demo + p, (long)demo_size - p)) < 0)
        return -1;
    p += used;
    if ((used = objects_load(demo + p, (long)demo_size - p)) < 0)
        return -1;
    demo_pos = p + used;
    game_make_variants();
    rnd_seed(g.rnd_seed);
    game_compute_edges();
    step_reset();
    hud_update();
    cur_seg = n;
    if (assets_load_land(g.land) || anim_register_land(g.land, g.raw_extra[0x5A]))
        return -1;
    palcycle_start(g.land, g.season, ticks128());
    printf("segment %d: land %u season %04x money %lu cam %d,%d area %d,%d %dx%d seed %08lx\n",
           n, g.land, g.season, (unsigned long)g.money, g.cam_x, g.cam_y,
           g.area_x, g.area_y, g.area_w, g.area_h, (unsigned long)g.map_seed);
    return 0;
}

/* -new: a new game on land n from random seed new_seed (no demo) */
static int start_new(int n)
{
    if (newgame_start(n, new_seed, place_steps))
        return -1;
    if (nolose)
        g.flags |= 0x04000000u;
    cur_seg = -1;
    palcycle_start(g.land, g.season, ticks128());
    printf("new land %d: season %04x money %lu area %d,%d %dx%d seed %08lx, %u hordlings\n",
           n, g.season, (unsigned long)g.money, g.area_x, g.area_y, g.area_w, g.area_h,
           (unsigned long)g.map_seed, g.raw_extra[0x5C]);
    if (n == 2)
        printf("land 2 treasure at cell %d,%d\n", (int16_t)rd_le16(g.raw + 0x2B7E), (int16_t)rd_le16(g.raw + 0x2B80));
    return 0;
}

static int otrace = -1;             /* -otrace K: objects of kind K (256 = all) */

static void print_trace(void)
{
    const Obj *c = g_chauncey >= 0 ? &g_obj[g_chauncey] : NULL;
    int k;
    if (otrace >= 0)
        for (k = g_obj_head; k != OBJ_NONE; k = g_obj[k].down) {
            const Obj *o = &g_obj[k];
            if (otrace != 256 && o->kind != otrace)
                continue;
            printf("  obj %3d kind %02x x %5d y %5d z %3d think %02x after %u coll %u life %3d fl %04x frame %3u/%u vel %2u per %u/%u\n",
                   k, o->kind, o->x, o->y, o->z, o->think, o->after, o->coll, o->life, o->flags,
                   PART_FRAME(o->part[1]), PART_SET(o->part[1]), (unsigned)(o->vel[0] | o->vel[1] << 8),
                   o->period, o->period_cnt);
        }
    if (!c)
        return;
    printf("step %5lu in %08lx  x %5d y %5d z %3d  frame %3u  vel %2u  think %02x after %u  cam %d,%d  fl %05lx sel %u cur %u\n",
           g_step, (unsigned long)g_input, c->x, c->y, c->z, PART_FRAME(c->part[1]),
           (unsigned)(c->vel[0] | c->vel[1] << 8), c->think, c->after, g.cam_x, g.cam_y,
           (unsigned long)(g.flags & 0xFFFFF), g.raw_extra[0x5E], g.raw_extra[0x5F]);
}

/* One logic step with the next demo input; a 0xFFFFFFFF word loads the next snapshot. */
static int demo_step(void)
{
    uint32_t w;
    g_wait_horn = 0;
    if (demo_pos + 4 > (long)demo_size)
        return -1;
    w = (uint32_t)demo[demo_pos] | (uint32_t)demo[demo_pos + 1] << 8 |
        (uint32_t)demo[demo_pos + 2] << 16 | (uint32_t)demo[demo_pos + 3] << 24;
    if (w == 0xFFFFFFFFu) {
        step_report_unsupported();
        if (show_segment(cur_seg + 1))
            return -1;
        return demo_step();
    }
    demo_pos += 4;
    game_step(w);
    if (trace)
        print_trace();
    return 0;
}

static int bot;
static int god;                     /* -god: test, g_state 0x20000000 (Chauncey takes no damage) */

/* -new: one logic step with the keyboard as the joystick (arrows, Z button 1, X button 2) */
/* -input FILE: lines "step word" (hex word), each word held from its step on;
   "step m x y buttons": the mouse moves to (x, y) of the screen at that step, the buttons
   (1 left, 2 right) held from then on */
static unsigned long in_step[256];
static uint32_t in_word[256];
static int in_n = -1;
static unsigned long ms_step[256];
static int ms_x[256], ms_y[256], ms_b[256], ms_n, ms_held;
static unsigned long ky_step[64];   /* "step key f2|f3|esc": a key pressed at that step */
static char ky_name[64][8];
static int ky_n;

static int input_load(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[128];
    if (!f)
        return 0;
    in_n = 0;
    while (in_n < 256 && fgets(line, sizeof line, f)) {
        unsigned long st;
        char w[32];
        int mx, my, mb;
        if (line[0] == '#')
            continue;
        if (ky_n < 64 && sscanf(line, "%lu key %7s", &st, ky_name[ky_n]) == 2) {
            ky_step[ky_n++] = st;
            continue;
        }
        if (ms_n < 256 && sscanf(line, "%lu m %d %d %d", &st, &mx, &my, &mb) == 4) {
            ms_step[ms_n] = st;
            ms_x[ms_n] = mx;
            ms_y[ms_n] = my;
            ms_b[ms_n++] = mb;
            continue;
        }
        if (sscanf(line, "%lu %31s", &st, w) != 2)
            continue;
        in_step[in_n] = st;
        in_word[in_n++] = (uint32_t)strtoul(w, NULL, 16);
    }
    fclose(f);
    return 1;
}

/* the input of this step: the script, else the bot, else nothing */
/* test: placement clicks on cells at given steps (-click STEP C R ITEM [FREE]) */
static struct { unsigned long step; int c, r, item, free; } clk[32];
static int clk_n;

static struct { unsigned long step; int item; } use[16];
static int use_n;

static void test_clicks(void)
{
    int i, x, y, cc, rr;
    if (f9_step && g_step == f9_step)
        step_open_load();
    for (i = 0; i < use_n; i++)
        if (use[i].step == g_step && use[i].item >= 98) {
            /* test: a meteor, 99 = random target (event 13), 98 = 100 right of Chauncey */
            if (use[i].item == 99)
                meteor_fall(0);
            else if (g_chauncey >= 0) {
                Obj *ch = &g_obj[g_chauncey];
                ch->x = (int16_t)(ch->x + 100);
                meteor_fall(ch);
                ch->x = (int16_t)(ch->x - 100);
            }
            printf("step %lu: meteor %d\n", g_step, use[i].item);
        } else if (use[i].step == g_step) {    /* test: item used in the action view, owned and free */
            uint32_t fl = g.flags, it = rd_le32(g.raw + 0x2B68);
            int res;
            wr_le32(g.raw + 0x2B68, it | 1u << (use[i].item + 8));
            g.flags |= 0x80000000u;
            if (use[i].item == 6 && g_chauncey >= 0)
                g_obj[g_chauncey].life = 10;     /* room for the heal */
            res = item_use((unsigned)use[i].item, 1);
            g.flags = (g.flags & 0x7FFFFFFFu) | (fl & 0x80000000u);
            printf("step %lu: item %d used -> %d\n", g_step, use[i].item, res);
        }
    for (i = 0; i < clk_n; i++) {
        if (clk[i].step != g_step)
            continue;
        for (y = -24; y <= 24; y++)
            for (x = -40; x <= 40; x++) {
                int wx = clk[i].c * 32 + x, wy = (clk[i].r * 2 + (clk[i].c & 1)) * 16 + y;
                if (world_to_cell(wx, wy, &cc, &rr) == 0 && cc == clk[i].c && rr == clk[i].r) {
                    uint32_t fl = g.flags;
                    int res;
                    int16_t ar[4];
                    ar[0] = g.area_x; ar[1] = g.area_y; ar[2] = g.area_w; ar[3] = g.area_h;
                    if (clk[i].free & 2) {      /* the whole land as the area */
                        g.area_x = 0; g.area_y = 0; g.area_w = 80 * 32; g.area_h = 80 * 32;
                    }
                    g.raw_extra[0x5E] = (uint8_t)clk[i].item;
                    if (clk[i].free & 1)
                        g.flags |= 0x80000000u;
                    res = placement_click(wx, wy);
                    if (clk[i].free & 1)
                        g.flags = (g.flags & 0x7FFFFFFFu) | (fl & 0x80000000u);
                    g.area_x = ar[0]; g.area_y = ar[1]; g.area_w = ar[2]; g.area_h = ar[3];
                    printf("step %lu: click cell %d,%d item %d -> %d (quest %04x)\n", g_step,
                           clk[i].c, clk[i].r, clk[i].item, res, rd_le16(g.raw + 0x2B66));
                    goto next;
                }
            }
        printf("step %lu: no point found for cell %d,%d\n", g_step, clk[i].c, clk[i].r);
next:;
    }
}

/* the scripted mouse of this step */
static unsigned long script_step(void) { return flow >= 0 ? flow_steps : g_step; }

static void scripted_mouse(void)
{
    int i, x, y, dx = 0, dy = 0;
    if (!ms_n)
        return;
    for (i = 0; i < ms_n; i++)
        if (ms_step[i] == script_step()) {
            mouse_get(&x, &y);
            dx = ms_x[i] - x;
            dy = ms_y[i] - y;
            ms_held = ms_b[i];
        }
    mouse_feed(dx, dy, (unsigned)ms_held);
}

static uint32_t scripted_input(void)
{
    int i;
    uint32_t w = 0;
    unsigned long first = in_n > 0 ? in_step[0] : (unsigned long)-1;
    scripted_mouse();
    if (ms_n && ms_step[0] < first)
        first = ms_step[0];
    if (in_n >= 0 && !(bot && script_step() < first)) {   /* -bot until the script starts */
        for (i = 0; i < in_n && in_step[i] <= script_step(); i++)
            w = in_word[i];
        return w;
    }
    if (god)
        g.flags |= 0x20000000u;         /* the original's bit: no damage to Chauncey */
    return bot ? newgame_bot() : 0;
}

/* the next land: its colours */
static void land_check(void)
{
    static unsigned cur_land = 0xFFFF;
    if (cur_land != 0xFFFF && g.land != cur_land)
        palcycle_start(g.land, g.season, ticks128());
    cur_land = g.land;
}

/* -cheat STEP WORD: the input of the steps from STEP on; the pause key held, the word */
static long cheat_at = -1;
static const char *cheat_word;
static int cheat_input(uint32_t *w)
{
    static long i;
    size_t n;
    if (cheat_at < 0 || g_step < (unsigned long)cheat_at)
        return 0;
    n = strlen(cheat_word);
    *w = 0;
    if (i > 0 && i < 3 + 2 * (long)n && !g_paused)
        i = 0;                          /* the pause opens at the start of a pass only */
    i++;
    if (i == 1) {                       /* the pause opens */
        pause_key(1);
    } else if (i == 2) {                /* both buttons and up, the key still held */
        *w = 0x190000u | 0xFF00u;
    } else if (i == 3) {
        pause_key(0);
    } else if (i < 4 + 2 * (long)n) {   /* a letter, then nothing */
        if (!((i - 4) & 1)) {
            switch (cheat_word[(i - 4) / 2]) {
            case 'o': *w = 0x80000u; break;
            case 't': *w = 0x100000u; break;
            case 'l': *w = 0xFFu; break;
            case 'r': *w = 0x01u; break;
            case 'u': *w = 0xFF00u; break;
            case 'd': *w = 0x0100u; break;
            }
            if (*w)
                *w |= 0x10000u;
        }
    } else if (i == 4 + 2 * (long)n) {
        pause_key(1);                   /* the key again ends the pause */
    } else if (i == 5 + 2 * (long)n) {
        pause_key(0);
    } else {
        printf("cheat %s entered by step %lu (g_state %08lx, money %ld)\n", cheat_word, g_step,
               (unsigned long)g.flags, (long)(int32_t)g.money);
        cheat_at = -1;
        return 0;
    }
    return 1;
}

static int waithorn;                /* -waithorn: headless runs wait for the horn like live play */
static int live = 0;                /* the window is up: the keyboard and the mouse */

/* the word of this step from the keyboard (arrows, Z button 1, X button 2) and the
   script; the mouse is fed */
static uint32_t input_word(void)
{
    const Uint8 *k;
    uint32_t w;
    int dx, dy;
    if (!live)
        return scripted_input();
    k = SDL_GetKeyboardState(NULL);
    pause_key(k[SDL_SCANCODE_F1] || k[SDL_SCANCODE_P]);
    dx = k[SDL_SCANCODE_RIGHT] - k[SDL_SCANCODE_LEFT];
    dy = k[SDL_SCANCODE_DOWN] - k[SDL_SCANCODE_UP];
    w = (uint32_t)(uint8_t)(int8_t)dx | (uint32_t)(uint8_t)(int8_t)dy << 8;
    if (k[SDL_SCANCODE_Z])
        w |= 0x80000u;
    if (k[SDL_SCANCODE_X])
        w |= 0x100000u;
    if (SDL_GetRelativeMouseMode()) {   /* window pixels to screen pixels */
        static int rx, ry;
        int mx, my;
        Uint32 b = SDL_GetRelativeMouseState(&mx, &my);
        rx += mx;
        ry += my;
        mouse_feed(rx / win_scale, ry / win_scale, ((b & SDL_BUTTON_LMASK) ? MOUSE_B1 : 0) |
                                                 ((b & SDL_BUTTON_RMASK) ? MOUSE_B2 : 0));
        rx %= win_scale;
        ry %= win_scale;
    }
    if (!w)
        w = scripted_input();
    if (w)
        w |= 0x10000u;
    return w;
}

static int live_step(void)
{
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    int dx = k[SDL_SCANCODE_RIGHT] - k[SDL_SCANCODE_LEFT];
    int dy = k[SDL_SCANCODE_DOWN] - k[SDL_SCANCODE_UP];
    uint32_t w = (uint32_t)(uint8_t)(int8_t)dx | (uint32_t)(uint8_t)(int8_t)dy << 8;
    if (k[SDL_SCANCODE_Z])
        w |= 0x80000u;
    if (k[SDL_SCANCODE_X])
        w |= 0x100000u;
    if (SDL_GetRelativeMouseMode()) {   /* window pixels to screen pixels */
        static int rx, ry;
        int mx, my;
        Uint32 b = SDL_GetRelativeMouseState(&mx, &my);
        rx += mx;
        ry += my;
        mouse_feed(rx / win_scale, ry / win_scale, ((b & SDL_BUTTON_LMASK) ? MOUSE_B1 : 0) |
                                                 ((b & SDL_BUTTON_RMASK) ? MOUSE_B2 : 0));
        rx %= win_scale;
        ry %= win_scale;
    }
    if (!w)
        w = scripted_input();
    if (w)
        w |= 0x10000u;
    if (live)
        pause_key(k[SDL_SCANCODE_F1] || k[SDL_SCANCODE_P]);
    cheat_input(&w);
    game_step(w);
    if (trace)
        print_trace();
    land_check();
    return 0;
}

static void key_press(const char *name);

static void scripted_keys(void)
{
    int i;
    for (i = 0; i < ky_n; i++)
        if (ky_step[i] == script_step())
            key_press(ky_name[i]);
}

static void title_back(void)
{
    pause_reset();                      /* Esc in the pause */
    flow = FL_TITLE;
    title_open();
    printf("step %lu: title\n", flow_steps);
}

/* land_run: a new game has its video and the map first, a loaded one not (g_state 0x20) */
static void game_from_title(int loaded)
{
    flow = FL_GAME;
    cur_seg = -1;
    palcycle_start(g.land, g.season, ticks128());
    if (!loaded)
        campaign_enter();
}

/* game_main after land_run: back to the title, a lost game with its video first */
static void land_left(void)
{
    const char *v = campaign_fail_video();
    title_back();
    if (campaign_all_videos())
        return;
    if (v)
        video_play(v, NULL, 0);
}

static void print_video(const char *name)
{
    printf("step %lu: video %s%s\n", flow >= 0 ? flow_steps : g_step, name, g_video_dir ? "" : " (not shown)");
}

/* the keys F2, F3 and Esc of the game from the title; 1 = quit the program */
static int key_esc(void)
{
    if (step_escape())
        return 0;
    if (flow == FL_TITLE || flow < 0)
        return 1;
    if (flow == FL_GAME && !g_tax && !g_shop && !g_report && !g_msgbox) {
        g.flags |= 0x420;               /* like Quit of the options menu */
        g_land_quit = 1;
        title_back();
    } else if (flow == FL_DEMO)
        title_back();
    return 0;
}

static int quit_now;

static void key_press(const char *name)
{
    if (!strcmp(name, "esc"))
        quit_now |= key_esc();
    else if (!strcmp(name, "f2") && (new_land >= 0 || flow == FL_GAME))
        step_open_load();
    else if (!strcmp(name, "f3") && (new_land >= 0 || flow == FL_GAME))
        step_open_options();
}

/* the game from the title: one step of what runs now */
static int flow_step(void)
{
    uint32_t w;
    int r;
    scripted_keys();
    if (quit_now)
        return -1;
    w = input_word();
    flow_steps++;
    switch (flow) {
    case FL_TITLE:
        r = title_step(w);
        if (r == TITLE_NEW || r == TITLE_LOAD) {
            if (newgame_start(0, new_seed ? new_seed : ticks128(), place_steps)) {
                fprintf(stderr, "land 0 cannot be made\n");
                return -1;
            }
            if (nolose)
                g.flags |= 0x04000000u;
            if (r == TITLE_NEW) {
                game_from_title(0);
                printf("step %lu: new game, seed %08lx\n", flow_steps, (unsigned long)g.map_seed);
            } else {
                flow = FL_LOAD;
                saves_open(0);
                printf("step %lu: load from the title\n", flow_steps);
            }
        } else if (r == TITLE_QUIT) {
            printf("step %lu: quit\n", flow_steps);
            return -1;
        } else if (r == TITLE_DEMO) {
            if (show_segment(0))
                title_back();
            else {
                flow = FL_DEMO;
                palcycle_start(g.land, g.season, ticks128());
                printf("step %lu: demo\n", flow_steps);
            }
        }
        return 0;
    case FL_LOAD:
        game_step(w);
        if (!g_saves) {
            if (saves_result() == 2) {
                game_from_title(1);
                printf("step %lu: loaded land %u season %04x\n", flow_steps, g.land, g.season);
            } else
                title_back();
        }
        return 0;
    case FL_DEMO:
        if (w || mouse_moved() || demo_step())
            title_back();
        return 0;
    default:
        test_clicks();
        if (!cheat_input(&w) && !w && bot)
            w = newgame_bot();
        g_wait_horn = live || waithorn;
        game_step(w);
        if (trace)
            print_trace();
        land_check();
        if (g_land_quit) {
            printf("step %lu: land_run left (g_state %08lx)\n", flow_steps, (unsigned long)g.flags);
            land_left();
        }
        return 0;
    }
}

/* -saveshop LAND SLOT (test): the first shop on land LAND or later writes the game to slot
   SLOT, like Save in the shop (a late land for measurements on the Amiga) */
static int saveshop_land = -1, saveshop_slot;
static void saveshop_check(void)
{
    if (saveshop_land >= 0 && g_shop && g.land >= saveshop_land) {
        printf("saveshop: land %u season %u money %ld -> slot %d: %s\n", g.land, g.season,
               (long)(int32_t)g.money, saveshop_slot, savegame_write(saveshop_slot) ? "ok" : "failed");
        saveshop_land = -1;
    }
}

/* headless -new / -load: one step of the scripted input */
static int headless_step(void)
{
    uint32_t w;
    test_clicks();
    if (!cheat_input(&w))
        w = scripted_input();
    game_step(w);
    if (trace)
        print_trace();
    land_check();
    return g_land_quit;
}

static int next_step(void)
{
    saveshop_check();
    if (flow >= 0)
        return flow_step();
    if (new_land < 0)
        return demo_step();
    g_wait_horn = live || waithorn;   /* live play: the fight's music waits for the horn */
    live_step();
    if (g_land_quit) {
        printf("game over at step %lu\n", g_step);
        return -1;
    }
    return 0;
}

static void render_world(void)
{
    Surface s;
    Frame f;
    int px, py;
    uint32_t part;
    cur_w = VIEW_W;
    cur_h = VIEW_H;
    surf_init(&s, screen, cur_w, cur_h, cur_w);
    if (g.flags & 1) {
        memset(screen, 0, (size_t)cur_w * cur_h);
        terrain_draw_overview(&s, g.cam_x, g.cam_y);
        if (draw_objects)
            objects_draw_overview(&s, g.cam_x, g.cam_y);
        if (pointer_part(&px, &py, &part) && anim_frame(part, &f))
            sprite_draw(&s, &f, px, py);
        hud_draw(&s);
        return;
    }
    terrain_draw(&s, g.cam_x, g.cam_y);
    if (draw_objects)
        objects_draw(&s, g.cam_x, g.cam_y, (g.flags & 4) != 0);
    hud_draw(&s);
}

/* the last frame of the land loop, kept under the season report */
static uint8_t frozen[640 * 480];
static void freeze_frame(void)
{
    render_world();
    memcpy(frozen, screen, sizeof(frozen));
}

/* the 320 x 200 middle of the land view (message boxes, season report) */
static void view_middle(Surface *s)
{
    Surface v;
    surf_init(&v, screen, cur_w, cur_h, cur_w);
    surf_sub(s, &v, (cur_w - SCR_W) / 2, (cur_h - SCR_H) / 2, SCR_W, SCR_H);
}

static void render(void)
{
    Surface s;
    cur_w = SCR_W;
    cur_h = SCR_H;
    if (g_video) {
        video_draw(screen);
        return;
    }
    if (g_title) {
        surf_init(&s, screen, SCR_W, SCR_H, SCR_W);
        title_draw(&s);
        return;
    }
    if (g_tax || g_shop || g_saves || g_segue) {
        surf_init(&s, screen, SCR_W, SCR_H, SCR_W);
        if (g_segue)
            segue_draw(&s);
        else if (g_tax)
            tax_draw(&s);
        else if (g_shop)
            shop_draw(&s);
        else
            saves_draw(&s);
        return;
    }
    if (!g_report) {
        render_world();
        if (g_msgbox || g_paused) {
            view_middle(&s);
            msg_draw(&s);
        }
        return;
    }
    memcpy(screen, frozen, sizeof(screen));
    cur_w = VIEW_W;
    cur_h = VIEW_H;
    view_middle(&s);
    season_report_draw(&s);
}

static int save_bmp(const char *path)
{
    SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormatFrom(screen, cur_w, cur_h, 8, cur_w,
                                                         SDL_PIXELFORMAT_INDEX8);
    SDL_Color cols[256];
    int i, rc;
    if (!sf)
        return -1;
    for (i = 0; i < 256; i++) {
        cols[i].r = ga.palette[i][0];
        cols[i].g = ga.palette[i][1];
        cols[i].b = ga.palette[i][2];
        cols[i].a = 255;
    }
    SDL_SetPaletteColors(sf->format->palette, cols, 0, 256);
    rc = SDL_SaveBMP(sf, path);
    SDL_FreeSurface(sf);
    return rc;
}

static int shot_bmp(const char *path) { return save_bmp(path); }

/* F10 */
static void bug_report(void)
{
    char info[400];
    snprintf(info, sizeof info, "PC (SDL2), picture %dx%d; options:%s", disp_w, disp_h,
             run_opts[0] ? run_opts : " none");
    bugreport_write(info, shot_bmp, ticks128());
}

int main(int argc, char **argv)
{
    const char *dir = "extracted/cd", *shot = NULL, *video_dir = NULL, *vshot = NULL;
    int novideo = 0, vshot_frame = 0, vshot_level = 0;
    char path[600];
    int seg = 0, scale = 3, i, running = 1, paused = 0, cam_set = 0, cam_x = 0, cam_y = 0;
    long steps = 0;
    uint32_t next_tick;
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex;

    for (i = 1; i < argc; i++)
        if (strlen(run_opts) + strlen(argv[i]) + 2 < sizeof run_opts) {
            strcat(run_opts, " ");
            strcat(run_opts, argv[i]);
        }
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-data") && i + 1 < argc) dir = argv[++i];
        else if (!strcmp(argv[i], "-demo") && i + 1 < argc) { seg = atoi(argv[++i]); demo_given = 1; }
        else if (!strcmp(argv[i], "-shot") && i + 1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "-scale") && i + 1 < argc) scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-noobj")) draw_objects = 0;
        else if (!strcmp(argv[i], "-cycle") && i + 1 < argc) cycle_steps = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-steps") && i + 1 < argc) steps = atol(argv[++i]);
        else if (!strcmp(argv[i], "-trace")) trace = 1;
        else if (!strcmp(argv[i], "-gen")) gen_test = 1;
        else if (!strcmp(argv[i], "-new") && i + 1 < argc) new_land = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-load") && i + 1 < argc) load_slot = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-loadstate") && i + 1 < argc) { load_file = argv[++i]; load_slot = 99; }
        else if (!strcmp(argv[i], "-bugreport")) bug_test = 1;
        else if (!strcmp(argv[i], "-f9") && i + 1 < argc) f9_step = strtoul(argv[++i], 0, 10);
        else if (!strcmp(argv[i], "-nomouse")) nomouse = 1;
        else if (!strcmp(argv[i], "-nosound")) nosound = 1;
        else if (!strcmp(argv[i], "-nomusic")) nomusic = 1;
        else if (!strcmp(argv[i], "-music") && i + 1 < argc) music_dir = argv[++i];
        else if (!strcmp(argv[i], "-strace")) { g_snd_trace = print_sound; g_music_hw = print_music; g_video_log = print_video; }
        else if (!strcmp(argv[i], "-novideo")) novideo = 1;
        else if (!strcmp(argv[i], "-videodir") && i + 1 < argc) video_dir = argv[++i];
        else if (!strcmp(argv[i], "-vshot") && i + 3 < argc) {
            vshot = argv[++i];
            vshot_frame = atoi(argv[++i]);
            vshot_level = atoi(argv[++i]);
        }
        else if (!strcmp(argv[i], "-wav") && i + 1 < argc) wav_name = argv[++i];
        else if (!strcmp(argv[i], "-savedir") && i + 1 < argc)
            snprintf(g_save_dir, sizeof g_save_dir, "%s", argv[++i]);
        else if (!strcmp(argv[i], "-bot")) bot = 1;
        else if (!strcmp(argv[i], "-god")) god = 1;
        else if (!strcmp(argv[i], "-nolose")) nolose = 1;
        else if (!strcmp(argv[i], "-groundcheck")) g_ground_check = 1;
        else if (!strcmp(argv[i], "-waithorn")) waithorn = 1;
        else if (!strcmp(argv[i], "-cheat") && i + 2 < argc) { cheat_at = atol(argv[++i]); cheat_word = argv[++i]; }
        else if (!strcmp(argv[i], "-screen") && i + 1 < argc) {   /* 320x240 or 640x480 */
            if (sscanf(argv[++i], "%dx%d", &disp_w, &disp_h) != 2 ||
                !((disp_w == 320 && disp_h == 240) || (disp_w == 640 && disp_h == 480))) {
                fprintf(stderr, "-screen: 320x240 or 640x480\n");
                return 1;
            }
            g_view_w = disp_w;
            g_view_h = disp_h;
        }
        else if (!strcmp(argv[i], "-nogroundcache")) g_ground_check = -1;
        else if (!strcmp(argv[i], "-saveshop") && i + 2 < argc) {
            saveshop_land = atoi(argv[++i]);
            saveshop_slot = atoi(argv[++i]);
        }
        else if (!strcmp(argv[i], "-input") && i + 1 < argc) {
            if (!input_load(argv[++i])) {
                fprintf(stderr, "cannot read %s\n", argv[i]);
                return 1;
            }
        }
        else if (!strcmp(argv[i], "-place") && i + 1 < argc) place_steps = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-seed") && i + 1 < argc) new_seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-otrace") && i + 1 < argc) { trace = 1; otrace = (int)strtol(argv[++i], NULL, 0); }
        else if (!strcmp(argv[i], "-ctrace")) g_coll_trace++;
        else if (!strcmp(argv[i], "-pause")) paused = 1;
        else if (!strcmp(argv[i], "-use") && i + 2 < argc && use_n < 16) {
            use[use_n].step = strtoul(argv[++i], 0, 10);
            use[use_n].item = atoi(argv[++i]);
            use_n++;
        }
        else if (!strcmp(argv[i], "-click") && i + 5 < argc && clk_n < 32) {
            clk[clk_n].step = strtoul(argv[++i], 0, 10);
            clk[clk_n].c = atoi(argv[++i]);
            clk[clk_n].r = atoi(argv[++i]);
            clk[clk_n].item = atoi(argv[++i]);
            clk[clk_n].free = atoi(argv[++i]);
            clk_n++;
        }
        else if (!strcmp(argv[i], "-cam") && i + 2 < argc) {    /* test: view at x y for the shot */
            cam_set = 1;
            cam_x = atoi(argv[++i]);
            cam_y = atoi(argv[++i]);
        }
    }
    snprintf(path, sizeof(path), "%s/HORDE.EXE", dir);
    if (exe_load(path)) {
        fprintf(stderr, "cannot use %s (CD version of HORDE.EXE needed)\n", path);
        return 1;
    }
    if (vel_tables_load() || world_tables_load() || hordling_tables_load()) {
        fprintf(stderr, "tables missing in %s\n", path);
        return 1;
    }
    snprintf(path, sizeof(path), "%s/HORDE.PKG", dir);
    if (assets_open(path)) {
        fprintf(stderr, "cannot open %s\n", path);
        return 1;
    }
    g_land_exit_hook = freeze_frame;
    if (!video_dir)
        video_dir = dir;
    if (vshot) {                        /* test: frame N of a video in a VIDEO level, to -shot */
        g.flags = (uint32_t)vshot_level << 17;
        g_video_dir = video_dir;
        video_play(vshot, NULL, 0);
        if (!g_video) {
            fprintf(stderr, "no video %s in %s\n", vshot, video_dir);
            return 1;
        }
        video_update(1000, 0);
        video_update(1001 + (uint32_t)vshot_frame * 128 / 15 + 1, 0);
        video_draw(screen);
        return save_bmp(shot ? shot : "vshot.bmp") ? 1 : 0;
    }
    g_wait_horn = waithorn;
    if (load_slot >= 0 && new_land < 0)
        new_land = 0;
    if (new_land < 0 && !demo_given && !gen_test) {    /* the game: its title screen */
        if (load_demo(dir)) {
            fprintf(stderr, "no demo in %s\n", dir);
            return 1;
        }
        options_load();
        title_back();
    } else if (new_land >= 0) {
        if (load_demo(dir) || start_new(new_land)) {
            fprintf(stderr, "land %d cannot be made yet\n", new_land);
            return 1;
        }
        if (load_slot >= 0) {
            if (load_file ? !bugreport_load(load_file) : !savegame_read(load_slot)) {
                fprintf(stderr, "no saved game or state in %s\n", load_file ? load_file : g_save_dir);
                return 1;
            }
            if (nolose)
                g.flags |= 0x04000000u;
            palcycle_start(g.land, g.season, ticks128());
            printf("loaded slot %d: land %u season %04x money %lu\n", load_slot, g.land, g.season,
                   (unsigned long)g.money);
        }
    } else if (load_demo(dir) || show_segment(seg)) {
        fprintf(stderr, "demo segment %d not available\n", seg);
        return 1;
    }
    if (gen_test) {
        gen_compare();
        return 0;
    }
    if (shot && cycle_steps > 0) {
        palcycle_start(g.land, g.season, 0);
        palcycle_update((uint32_t)cycle_steps * PALCYCLE_TICKS);
    }
    {
        unsigned last_season = g.season;
        int last_tax = 0, last_shop = 0, last_saves = 0;
        while (steps-- > 0) {
            wav_step();
            saveshop_check();
            if (g_ground_check > 0)
                render();       /* -groundcheck: every frame */
            if (flow >= 0 ? flow_step() : new_land >= 0 ? headless_step() : demo_step())
                break;
            if (g_tax != last_tax) {
                last_tax = g_tax;
                printf("step %lu: tax screen %s, money %lu, taxes %u\n", g_step, g_tax ? "up" : "closed",
                       (unsigned long)g.money, rd_le16(g.raw + 0x10));
            }
            if (g_saves != last_saves) {
                last_saves = g_saves;
                printf("step %lu: saved games screen %s, land %u season %04x money %lu\n", g_step,
                       g_saves ? "up" : "closed", g.land, g.season, (unsigned long)g.money);
            }
            if (g_shop != last_shop) {
                last_shop = g_shop;
                printf("step %lu: shop %s, money %lu, items %08lx\n", g_step, g_shop ? "up" : "closed",
                       (unsigned long)g.money, (unsigned long)rd_le32(g.raw + 0x2B68));
            }
            if (new_land >= 0 && g.season != last_season) {
                last_season = g.season;
                printf("step %lu: season %u (year %u), money %lu, event %u, max life %u\n",
                       g_step, g.season & 3, (g.season >> 2) + 1, (unsigned long)g.money,
                       g.raw[0x2B78], rd_le16(g.raw + 0x2B7C));
            }
        }
    }
    if (g_land_quit)
        printf("land_run left at step %lu (g_state %08lx, money %ld)\n", g_step,
               (unsigned long)g.flags, (long)(int32_t)g.money);
    if (cam_set) {
        g.cam_x = (int16_t)cam_x;
        g.cam_y = (int16_t)cam_y;
    }
    render();
    if (bug_test) {
        bug_report();
        return 0;
    }
    wav_write();
    if (g_ground_check > 0)
        printf("ground cache: %ld differing pixels\n", g_ground_diff);
    if (shot) {
        step_report_unsupported();
        if (flow >= 0)
            options_save();
        return save_bmp(shot) ? 1 : 0;
    }

    if (SDL_Init(SDL_INIT_VIDEO) < 0)
        return 1;
    win = SDL_CreateWindow("AmiHorde " HORDE_VERSION, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                           disp_w * scale, disp_h * scale, 0);
    ren = SDL_CreateRenderer(win, -1, 0);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, disp_w, disp_h);
    win_scale = scale;
    if ((new_land >= 0 || flow >= 0) && !nomouse)  /* the game draws its own pointer */
        SDL_SetRelativeMouseMode(SDL_TRUE);
    live = 1;
    if (!nosound) {
        audio_open();
        if (audio_dev) {
            g_music_hw = music_play;
            g_music_pause = music_pause;
        }
    }
    g_video_audio_lock = video_lock;
    if (!novideo && (flow >= 0 || new_land >= 0))
        g_video_dir = video_dir;
    if (flow == FL_TITLE)
        video_play("intro", NULL, 0);   /* game_main 0x10A58 */
    next_tick = ticks128();
    while (running) {
        SDL_Event ev;
        uint32_t *px;
        int pitch, k;
        while (SDL_PollEvent(&ev)) {
            audio_lock();               /* keys can start sounds (menus) */
            if (ev.type == SDL_QUIT)
                running = 0;
            else if (ev.type == SDL_KEYDOWN && g_video) {
                if (!ev.key.repeat)
                    video_key();        /* a key ends the video */
            } else if (ev.type == SDL_KEYDOWN) {
                switch (ev.key.keysym.sym) {
                case SDLK_ESCAPE: if (key_esc()) running = 0; break;
                case SDLK_PAUSE: paused = !paused; next_tick = ticks128(); break;
                case SDLK_n: if (paused) { next_step(); print_trace(); } break;
                case SDLK_LEFT: if (new_land < 0) g.cam_x -= 16; break;
                case SDLK_RIGHT: if (new_land < 0) g.cam_x += 16; break;
                case SDLK_UP: if (new_land < 0) g.cam_y -= 16; break;
                case SDLK_DOWN: if (new_land < 0) g.cam_y += 16; break;
                case SDLK_e:        /* test key: the placement phase ends now */
                    if (new_land >= 0 && (g.flags & 0x40))
                        g.raw_extra[0] = g.raw_extra[1] = 0;
                    break;
                case SDLK_d: if (new_land < 0) { if (show_segment(seg + 1) == 0) seg++; else { seg = 0; show_segment(0); } } break;
                case SDLK_s: save_bmp("horde_shot.bmp"); break;
                case SDLK_F2: key_press("f2"); break;
                case SDLK_F3: key_press("f3"); break;
                case SDLK_F10: bug_report(); break;
                case SDLK_o: draw_objects = !draw_objects; break;
                default: break;
                }
                render();
            }
            audio_unlock();
        }
        if (!paused && g_video) {
            audio_lock();
            if (video_update(ticks128(), input_word()))
                render();
            audio_unlock();
            next_tick = ticks128();
        } else if (!paused) {
            int n = 0;
            audio_lock();
            g_snd_ticks = ticks128();
            snd_update();
            while ((int32_t)(ticks128() - next_tick) >= 0 && n++ < 4) {
                if (next_step()) {
                    paused = 1;
                    break;
                }
                next_tick += g_step_wait;
            }
            audio_unlock();
            if (n)
                render();
        }
        if (!g_tax && !g_shop && !g_saves && !g_title && !g_segue && !g_video)
            palcycle_update(ticks128());
        {
            Surface ns;
            surf_init(&ns, screen, cur_w, cur_h, cur_w);
            bugreport_note(&ns, ticks128());
        }
        SDL_LockTexture(tex, NULL, (void **)&px, &pitch);
        {   /* the 320 x 200 screens are doubled in a 640-wide picture, all in the middle */
            int f = disp_w >= cur_w * 2 && disp_h >= cur_h * 2 ? 2 : 1, y, x;
            int ox = (disp_w - cur_w * f) / 2, oy = (disp_h - cur_h * f) / 2;
            for (y = 0; y < disp_h; y++)
                for (x = 0; x < disp_w; x++) {
                    int sx = (x - ox) / f, sy = (y - oy) / f;
                    uint32_t v = 0xFF000000u;
                    if (x >= ox && y >= oy && sx < cur_w && sy < cur_h) {
                        const uint8_t *c = ga.palette[screen[sy * cur_w + sx]];
                        v |= (uint32_t)c[0] << 16 | c[1] << 8 | c[2];
                    }
                    px[y * (pitch / 4) + x] = v;
                }
            (void)k;
        }
        SDL_UnlockTexture(tex);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    if (audio_dev)
        SDL_CloseAudioDevice(audio_dev);
    SDL_Quit();
    step_report_unsupported();
    if (flow >= 0)
        options_save();
    return 0;
}
