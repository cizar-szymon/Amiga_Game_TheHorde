/* AmiHorde, Amiga (AmigaOS 3.x, RTG 8-bit): the game from its title screen (New game,
   Load game, Quit; 10 s without input plays the demo), like the PC host build.
   Horde [DATA=dir] [DEMO=n] [STEPS=n] [SHOT=file.bmp] [SCALE=1|2|3] [STATS]
         [NEW=land SEED=n PLACE=n BOT NOLOSE] [LOAD=n] [SAVEDIR=dir]
   DATA must hold HORDE.PKG and HORDE.EXE from the CD (default PROGDIR:data).
   DEMO=n, NEW=n and LOAD=n (tests) skip the title. In a game: F2 the saved games screen,
   F3 the options menu (kept in horde.ini in SAVEDIR), Esc back to the title.
   STEPS=n: run n logic steps first; with SHOT: no screen, save the frame and quit (test).
   NEW=n [SEED=s] [PLACE=n] [BOT]: a new game on land n (0, 1) instead of the demo,
   played with the joystick (port 2) or the keyboard: arrows, Z button 1, X button 2;
   E ends the placement phase (test), PLACE=n shortens the first one, BOT plays itself.
   LOAD=n: the saved game of slot n (0-9); SAVEDIR=dir where the sg*.* files are
   (default PROGDIR:).
   The mouse plays too (left button 1, right button 2); NOMOUSE leaves it out.
   Sound through AHI (the mode set in the AHI prefs, unit 0); NOSOUND leaves it out.
   MUSIC=dir: the CD music as trackNN.raw made by tools/make_music.py (default
   PROGDIR:music); NOMUSIC leaves it out.
   Keys: Esc quit at the title (Ctrl-C always), P pause, D next demo segment (DEMO=n). */
#include <proto/icon.h>
#include <workbench/workbench.h>
#include <workbench/startup.h>
#include <stdarg.h>
#include "../../core/version.h"
#include "../../core/campaign.h"
#include "../../core/video.h"
#include <exec/exec.h>
#include <intuition/intuition.h>
#include <graphics/gfx.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <devices/timer.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <proto/lowlevel.h>
#include <libraries/lowlevel.h>
#include <devices/ahi.h>
#include <proto/ahi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../core/game.h"
#include "../../core/assets.h"
#include "../../core/terrain.h"
#include "../../core/object.h"
#include "../../core/anim.h"
#include "../../core/palcycle.h"
#include "../../core/title.h"
#include "../../core/hud.h"
#include "../../core/season.h"
#include "../../core/rnd.h"
#include "../../core/step.h"
#include "../../core/vel.h"
#include "../../core/hordling.h"
#include "../../core/world.h"
#include "../../core/menu.h"
#include "../../core/msgbox.h"
#include "../../core/newgame.h"
#include "../../core/le.h"
#include "../../core/tax.h"
#include "../../core/shop.h"
#include "../../core/savegame.h"
#include "../../core/sys.h"
#include "../../core/mouse.h"
#include "../../core/sound.h"
#include "../../core/music.h"
#include "../../core/segue.h"
#include "../../data/exe.h"
#include "../../data/lzhuf.h"

static void err(const char *fmt, ...);
static const char version_tag[] = "$VER: Horde " HORDE_VERSION " (" HORDE_DATE ")";

unsigned long __stack = 200000;
extern void __stkinit(void);
void (*const amiga_stack_swap)(void) = __stkinit;     /* links libnix swapstack.o */

#define SCR_W 320
#define SCR_H 200

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Device *TimerBase;
struct Library *LowLevelBase;
struct Library *AHIBase;

/* ---- sound: AHI, 4 channels; every bank of samples is one AHI sound, a sample is played
   as its part (offset, length) ---- */
static struct MsgPort *ahi_port;
static struct AHIRequest *ahi_io;
static int ahi_open;
static struct AHIAudioCtrl *ahi_ctrl;
static uint8_t ahi_loaded[SND_BANKS];

/* the music: channel 4, two buffers of 1 s (AHI sounds SND_BANKS and SND_BANKS + 1) played
   one after the other; the sound hook queues the next one and asks the main loop to fill
   the one that has just ended */
#define MUS_CH SND_CHANNELS
#define MUS_RATE 22050
#define MUS_BUF MUS_RATE
static const char *music_dir = "PROGDIR:music";
static int16_t *mus_buf[2];
static BPTR mus_file;
static int mus_loop;
static volatile int mus_on;
static volatile ULONG mus_starts;
static struct Task *mus_task;
static BYTE mus_sigbit = -1;
static struct Hook mus_hook;

static ULONG mus_hook_func(register struct Hook *h __asm("a0"),
                           register struct AHIAudioCtrl *a __asm("a2"),
                           register struct AHISoundMessage *m __asm("a1"))
{
    ULONG n;
    if (m->ahism_Channel != MUS_CH || !mus_on)
        return 0;
    n = ++mus_starts;
    AHI_SetSound(MUS_CH, (UWORD)(SND_BANKS + (n & 1)), 0, 0, a, AHISF_NONE);
    if (n > 1)
        Signal(mus_task, 1UL << mus_sigbit);
    return 0;
}

/* buffer b from the file (looping or silence at its end) */
static int mus_video;                   /* the channel plays the sound of a video */

static void mus_fill(int b)
{
    LONG got = 0, r;
    int rewound = 0;
    UBYTE *p = (UBYTE *)mus_buf[b];
    if (mus_video) {
        int n = video_audio(mus_buf[b], MUS_BUF, MUS_RATE);
        if (n < MUS_BUF)
            memset(mus_buf[b] + n, 0, (size_t)(MUS_BUF - n) * 2);
        return;
    }
    while (mus_file && got < MUS_BUF * 2) {
        r = Read(mus_file, p + got, MUS_BUF * 2 - got);
        if (r > 0) {
            got += r;
            rewound = 0;
            continue;
        }
        if (r < 0 || !mus_loop || rewound)     /* error, end, or an empty file */
            break;
        Seek(mus_file, 0, OFFSET_BEGINNING);
        rewound = 1;
    }
    if (got < MUS_BUF * 2)
        memset(p + got, 0, MUS_BUF * 2 - got);
}

static void mus_stop(void)
{
    mus_video = 0;
    if (mus_on) {
        mus_on = 0;
        AHI_SetSound(MUS_CH, AHI_NOSOUND, 0, 0, ahi_ctrl, AHISF_IMM);
    }
    if (mus_file) {
        Close(mus_file);
        mus_file = 0;
    }
}

static void mus_play(int track, int loop)
{
    char path[300];
    mus_stop();
    if (!track || !mus_buf[0])
        return;
    snprintf(path, sizeof path, "%s/track%02d.raw", music_dir, track);
    if (!(mus_file = Open((STRPTR)path, MODE_OLDFILE)))
        return;
    mus_loop = loop;
    mus_fill(0);
    mus_fill(1);
    SetSignal(0, 1UL << mus_sigbit);
    mus_starts = 0;
    mus_on = 1;
    AHI_SetFreq(MUS_CH, MUS_RATE, ahi_ctrl, AHISF_IMM);
    AHI_SetVol(MUS_CH, 0x8000, 0x8000, ahi_ctrl, AHISF_IMM);
    AHI_SetSound(MUS_CH, SND_BANKS, 0, 0, ahi_ctrl, AHISF_IMM);
}

/* the sound of a video on the music channel, from its first frame to its end */
static void mus_video_poll(void)
{
    if (g_video_playing && !mus_video && mus_buf[0] && ahi_ctrl) {
        mus_stop();
        mus_video = 1;
        mus_fill(0);
        mus_fill(1);
        SetSignal(0, 1UL << mus_sigbit);
        mus_starts = 0;
        mus_on = 1;
        AHI_SetFreq(MUS_CH, MUS_RATE, ahi_ctrl, AHISF_IMM);
        AHI_SetVol(MUS_CH, 0x10000, 0x8000, ahi_ctrl, AHISF_IMM);
        AHI_SetSound(MUS_CH, SND_BANKS, 0, 0, ahi_ctrl, AHISF_IMM);
    } else if (!g_video_playing && mus_video)
        mus_stop();
}

/* main loop: the buffer that has just ended gets the next second */
static void mus_poll(void)
{
    if (mus_on && (SetSignal(0, 1UL << mus_sigbit) & (1UL << mus_sigbit)))
        mus_fill((int)(mus_starts & 1));
}

static void mus_open(void)
{
    struct AHISampleInfo si;
    int b;
    if ((mus_sigbit = AllocSignal(-1)) < 0)
        return;
    mus_task = FindTask(NULL);
    for (b = 0; b < 2; b++) {
        if (!(mus_buf[b] = AllocVec(MUS_BUF * 2, MEMF_PUBLIC | MEMF_CLEAR)))
            return;
        si.ahisi_Type = AHIST_M16S;
        si.ahisi_Address = mus_buf[b];
        si.ahisi_Length = MUS_BUF;
        if (AHI_LoadSound((UWORD)(SND_BANKS + b), AHIST_DYNAMICSAMPLE, &si, ahi_ctrl) != AHIE_OK) {
            FreeVec(mus_buf[b]);
            mus_buf[b] = NULL;
            return;
        }
    }
    g_music_hw = mus_play;
}

static void ahi_play(int ch, int bank, uint32_t offset, uint32_t len, unsigned rate,
                     uint32_t loop_start, uint32_t loop_len)
{
    if (bank < 0 || bank >= SND_BANKS) {
        AHI_SetSound((UWORD)ch, AHI_NOSOUND, 0, 0, ahi_ctrl, AHISF_IMM);
        return;
    }
    if (!ahi_loaded[bank]) {
        struct AHISampleInfo si;
        uint32_t size;
        const uint8_t *mem = snd_bank_mem(bank, &size);
        if (!mem)
            return;
        si.ahisi_Type = AHIST_M8S;
        si.ahisi_Address = (APTR)mem;
        si.ahisi_Length = size;
        if (AHI_LoadSound((UWORD)bank, AHIST_SAMPLE, &si, ahi_ctrl) != AHIE_OK)
            return;
        ahi_loaded[bank] = 1;
    }
    AHI_SetFreq((UWORD)ch, rate, ahi_ctrl, AHISF_IMM);
    AHI_SetVol((UWORD)ch, 0x10000, 0x8000, ahi_ctrl, AHISF_IMM);
    if (loop_len) {
        AHI_SetSound((UWORD)ch, (UWORD)bank, offset, loop_start + loop_len, ahi_ctrl, AHISF_IMM);
        AHI_SetSound((UWORD)ch, (UWORD)bank, offset + loop_start, loop_len, ahi_ctrl, AHISF_NONE);
    } else {
        AHI_SetSound((UWORD)ch, (UWORD)bank, offset, len, ahi_ctrl, AHISF_IMM);
        AHI_SetSound((UWORD)ch, AHI_NOSOUND, 0, 0, ahi_ctrl, AHISF_NONE);   /* then quiet */
    }
}

static void sound_close(void)
{
    int i;
    int b;
    g_snd_hw = 0;
    g_music_hw = 0;
    if (ahi_ctrl) {
        mus_stop();
        AHI_ControlAudio(ahi_ctrl, AHIC_Play, FALSE, TAG_DONE);
        for (b = 0; b < 2; b++)
            if (mus_buf[b])
                AHI_UnloadSound((UWORD)(SND_BANKS + b), ahi_ctrl);
        for (i = 0; i < SND_BANKS; i++)
            if (ahi_loaded[i]) {
                AHI_UnloadSound((UWORD)i, ahi_ctrl);
                ahi_loaded[i] = 0;
            }
        AHI_FreeAudio(ahi_ctrl);
        ahi_ctrl = NULL;
    }
    for (b = 0; b < 2; b++)
        if (mus_buf[b]) { FreeVec(mus_buf[b]); mus_buf[b] = NULL; }
    if (mus_sigbit >= 0) { FreeSignal(mus_sigbit); mus_sigbit = -1; }
    if (ahi_open) { CloseDevice((struct IORequest *)ahi_io); ahi_open = 0; AHIBase = NULL; }
    if (ahi_io) { DeleteIORequest((struct IORequest *)ahi_io); ahi_io = NULL; }
    if (ahi_port) { DeleteMsgPort(ahi_port); ahi_port = NULL; }
}

static void sound_open(int music)
{
    ahi_port = CreateMsgPort();
    ahi_io = ahi_port ? (struct AHIRequest *)CreateIORequest(ahi_port, sizeof(*ahi_io)) : NULL;
    if (!ahi_io)
        return;
    ahi_io->ahir_Version = 4;
    if (OpenDevice((STRPTR)AHINAME, AHI_NO_UNIT, (struct IORequest *)ahi_io, 0))
        return;
    ahi_open = 1;
    AHIBase = (struct Library *)ahi_io->ahir_Std.io_Device;
    mus_hook.h_Entry = (void *)mus_hook_func;
    ahi_ctrl = AHI_AllocAudio(AHIA_AudioID, AHI_DEFAULT_ID, AHIA_MixFreq, AHI_DEFAULT_FREQ,
                              AHIA_Channels, SND_CHANNELS + 1, AHIA_Sounds, SND_BANKS + 2,
                              AHIA_SoundFunc, (ULONG)&mus_hook, TAG_DONE);
    if (!ahi_ctrl || AHI_ControlAudio(ahi_ctrl, AHIC_Play, TRUE, TAG_DONE) != AHIE_OK) {
        sound_close();
        return;
    }
    g_snd_hw = ahi_play;
    if (music)
        mus_open();
}

static int new_land = -1, bot, nomouse;

/* the game from the title (no DEMO / NEW / LOAD): what runs now */
enum { FL_TITLE, FL_LOAD, FL_GAME, FL_DEMO };
static int flow = -1;               /* -1: the test modes */

int sys_list_dir(const char *dir, char names[][SYS_NAME], int max)
{
    struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
    BPTR lock = Lock((STRPTR)(dir && *dir ? dir : ""), ACCESS_READ);
    int n = 0;
    if (lock && fib && Examine(lock, fib))
        while (n < max && ExNext(lock, fib))
            if (fib->fib_DirEntryType < 0 && strlen(fib->fib_FileName) < SYS_NAME)
                strcpy(names[n++], fib->fib_FileName);
    if (lock)
        UnLock(lock);
    if (fib)
        FreeDosObject(DOS_FIB, fib);
    return n;
}
static uint8_t keys[0x80];          /* raw keys held (new game) */

static struct MsgPort *timer_port;
static struct timerequest *timer_io;
static int timer_open;
static ULONG eclock_freq;
static struct Screen *scr;
static struct Window *win;
static uint8_t screen[SCR_W * SCR_H];
static uint8_t *big;                    /* scaled copy for WriteChunkyPixels */
static int scale = 2, ox, oy;
static uint8_t shown_pal[256][3];
static int pal_valid;

static uint8_t *demo;
static uint32_t demo_size;
static long demo_pos;
static int cur_seg;

/* the mouse (new game): motion summed from IDCMP_DELTAMOVE, the buttons held; the
   Intuition pointer is hidden, the game draws its own */
static int mouse_dx, mouse_dy, mouse_rx, mouse_ry;
static unsigned mouse_b;
static UWORD *blank_pointer;

static void cleanup(void)
{
    sound_close();
    if (LowLevelBase) {
        CloseLibrary(LowLevelBase);
        LowLevelBase = NULL;
    }
    if (win) { if (blank_pointer) ClearPointer(win); CloseWindow(win); win = NULL; }
    if (blank_pointer) { FreeMem(blank_pointer, 12); blank_pointer = NULL; }
    if (scr) { CloseScreen(scr); scr = NULL; }
    if (big) { FreeVec(big); big = NULL; }
    if (timer_open) { CloseDevice((struct IORequest *)timer_io); timer_open = 0; }
    if (timer_io) { DeleteIORequest((struct IORequest *)timer_io); timer_io = NULL; }
    if (timer_port) { DeleteMsgPort(timer_port); timer_port = NULL; }
    if (GfxBase) { CloseLibrary((struct Library *)GfxBase); GfxBase = NULL; }
    if (IntuitionBase) { CloseLibrary((struct Library *)IntuitionBase); IntuitionBase = NULL; }
}

/* 128 Hz clock from the E clock, without 64-bit arithmetic */
static uint32_t tick_count, tick_rest;
static ULONG last_lo;

static uint32_t ticks128(void)
{
    struct EClockVal ev;
    ULONG d;
    ReadEClock(&ev);
    d = ev.ev_lo - last_lo;
    last_lo = ev.ev_lo;
    while (d > 0x01000000UL) {          /* keep d * 128 in 32 bits */
        tick_rest += 0x01000000UL * 128 % eclock_freq;
        tick_count += 0x01000000UL * 128 / eclock_freq;
        d -= 0x01000000UL;
    }
    tick_rest += d * 128;
    tick_count += tick_rest / eclock_freq;
    tick_rest %= eclock_freq;
    return tick_count;
}

static long demo_segment(int n)
{
    long p = 0;
    int k = -1;
    while (p + 4 <= (long)demo_size) {
        if (demo[p] == 0xFF && demo[p + 1] == 0xFF && demo[p + 2] == 0xFF && demo[p + 3] == 0xFF) {
            if (++k == n)
                return p;
            p += 4 + STATE_SIZE + EXTRA_SIZE + 4;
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

static int load_demo(void)
{
    const uint8_t *blob;
    uint32_t n;
    blob = pkg_asset(&ga.pkg, 0x00A00303, 0);
    if (!blob)
        return -1;
    blob = pkg_blob(blob, 0, &n);
    demo = lzhuf_decode(blob, n, &demo_size);
    return demo ? 0 : -1;
}

static int show_segment(int n, uint32_t now)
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
    palcycle_start(g.land, g.season, now);
    pal_valid = 0;
    return 0;
}

static int demo_step(uint32_t now)
{
    uint32_t w;
    if (demo_pos + 4 > (long)demo_size)
        return -1;
    w = (uint32_t)demo[demo_pos] | (uint32_t)demo[demo_pos + 1] << 8 |
        (uint32_t)demo[demo_pos + 2] << 16 | (uint32_t)demo[demo_pos + 3] << 24;
    if (w == 0xFFFFFFFFu) {
        if (show_segment(cur_seg + 1, now))
            return -1;
        return demo_step(now);
    }
    demo_pos += 4;
    game_step(w);
    return 0;
}

/* the word of a step from the joystick (port 2, read once per step) and the keyboard;
   the mouse is fed */
static uint32_t input_word(void)
{
    int dx = keys[0x4E] - keys[0x4F], dy = keys[0x4D] - keys[0x4C];
    uint32_t w;
    int b1 = keys[0x31], b2 = keys[0x32];
    if (LowLevelBase) {
        ULONG j = ReadJoyPort(1);
        if ((j & JP_TYPE_MASK) == JP_TYPE_JOYSTK || (j & JP_TYPE_MASK) == JP_TYPE_GAMECTLR) {
            if (j & JPF_JOY_RIGHT) dx = 1;
            if (j & JPF_JOY_LEFT) dx = -1;
            if (j & JPF_JOY_DOWN) dy = 1;
            if (j & JPF_JOY_UP) dy = -1;
            if (j & JPF_BUTTON_RED) b1 = 1;
            if (j & JPF_BUTTON_BLUE) b2 = 1;
        }
    }
    w = (uint32_t)(uint8_t)(int8_t)dx | (uint32_t)(uint8_t)(int8_t)dy << 8;
    if (b1)
        w |= 0x80000u;
    if (b2)
        w |= 0x100000u;
    if (w)
        w |= 0x10000u;
    if (!nomouse) {                     /* screen pixels to game pixels */
        mouse_rx += mouse_dx;
        mouse_ry += mouse_dy;
        mouse_dx = mouse_dy = 0;
        mouse_feed(mouse_rx / scale, mouse_ry / scale, mouse_b);
        mouse_rx %= scale;
        mouse_ry %= scale;
    }
    return w;
}

/* new game: one step */
static void live_step(void)
{
    uint32_t w = input_word();
    if (!w && bot)
        w = newgame_bot();
    game_step(w);
}

static unsigned cur_land = 0xFFFF;

static void title_back(void)
{
    flow = FL_TITLE;
    title_open();
    pal_valid = 0;
}

/* land_run: a new game has its video and the map first, a loaded one not (g_state 0x20) */
static void game_from_title(uint32_t now, int loaded)
{
    flow = FL_GAME;
    cur_land = g.land;
    palcycle_start(g.land, g.season, now);
    pal_valid = 0;
    if (!loaded)
        campaign_enter();
}

/* game_main after land_run: back to the title, a lost game with its video first */
static void land_left(void)
{
    const char *v = campaign_fail_video();
    title_back();
    if (v)
        video_play(v, NULL, 0);
}

/* the game from the title: one step of what runs now; -1 = quit */
static int flow_step(uint32_t now)
{
    uint32_t w = input_word();
    int r;
    switch (flow) {
    case FL_TITLE:
        r = title_step(w);
        if (r == TITLE_NEW || r == TITLE_LOAD) {
            if (newgame_start(0, (uint32_t)ticks128() ^ last_lo, -1))
                return -1;
            if (r == TITLE_NEW)
                game_from_title(now, 0);
            else {
                flow = FL_LOAD;
                saves_open(0);
                pal_valid = 0;
            }
        } else if (r == TITLE_QUIT)
            return -1;
        else if (r == TITLE_DEMO) {
            if (!demo && load_demo())
                title_back();
            else if (show_segment(0, now))
                title_back();
            else
                flow = FL_DEMO;
        }
        return 0;
    case FL_LOAD:
        game_step(w);
        if (!g_saves) {
            if (saves_result() == 2)
                game_from_title(now, 1);
            else
                title_back();
        }
        return 0;
    case FL_DEMO:
        if (w || mouse_moved() || demo_step(now))
            title_back();
        return 0;
    default:
        if (!w && bot)
            w = newgame_bot();
        game_step(w);
        if (g.land != cur_land) {       /* the next land: its colours */
            cur_land = g.land;
            palcycle_start(g.land, g.season, now);
            pal_valid = 0;
        }
        if (g_land_quit)
            land_left();
        return 0;
    }
}

/* Esc: 1 = quit the program */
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

static int next_step(uint32_t now)
{
    if (flow >= 0)
        return flow_step(now);
    if (new_land < 0)
        return demo_step(now);
    live_step();
    if (g.land != cur_land) {           /* the next land: its colours */
        cur_land = g.land;
        palcycle_start(g.land, g.season, now);
        pal_valid = 0;
    }
    return g_land_quit ? -1 : 0;        /* game over: the game stands still */
}

static void render_world(void)
{
    Surface s;
    Frame f;
    int px, py;
    uint32_t part;
    memset(screen, 0, sizeof(screen));
    surf_init(&s, screen, SCR_W, SCR_H, SCR_W);
    if (g.flags & 1) {
        terrain_draw_overview(&s, g.cam_x, g.cam_y);
        objects_draw_overview(&s, g.cam_x, g.cam_y);
        if (pointer_part(&px, &py, &part) && anim_frame(part, &f))
            sprite_draw(&s, &f, px, py);
        hud_draw(&s);
        return;
    }
    terrain_draw(&s, g.cam_x, g.cam_y);
    objects_draw(&s, g.cam_x, g.cam_y, (g.flags & 4) != 0);
    hud_draw(&s);
}

/* the last frame of the land loop, kept under the season report */
static uint8_t frozen[SCR_W * SCR_H];
static void freeze_frame(void)
{
    render_world();
    memcpy(frozen, screen, sizeof(frozen));
}

static void render(void)
{
    Surface s;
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
        if (g_msgbox) {
            surf_init(&s, screen, SCR_W, SCR_H, SCR_W);
            msg_draw(&s);
        }
        return;
    }
    memcpy(screen, frozen, sizeof(screen));
    surf_init(&s, screen, SCR_W, SCR_H, SCR_W);
    season_report_draw(&s);
}

static void put_le32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

/* 8-bit BMP of the frame (bottom-up rows) */
static int save_bmp(const char *path)
{
    uint8_t h[54 + 1024];
    FILE *f = fopen(path, "wb");
    int i;
    if (!f)
        return -1;
    memset(h, 0, sizeof(h));
    h[0] = 'B'; h[1] = 'M';
    put_le32(h + 2, sizeof(h) + SCR_W * SCR_H);
    put_le32(h + 10, sizeof(h));
    put_le32(h + 14, 40);
    put_le32(h + 18, SCR_W);
    put_le32(h + 22, SCR_H);
    h[26] = 1; h[28] = 8;
    put_le32(h + 34, SCR_W * SCR_H);
    put_le32(h + 46, 256);
    for (i = 0; i < 256; i++) {
        h[54 + 4 * i] = ga.palette[i][2];
        h[54 + 4 * i + 1] = ga.palette[i][1];
        h[54 + 4 * i + 2] = ga.palette[i][0];
    }
    fwrite(h, 1, sizeof(h), f);
    for (i = SCR_H - 1; i >= 0; i--)
        fwrite(screen + i * SCR_W, 1, SCR_W, f);
    fclose(f);
    return 0;
}

static int open_display(void)
{
    ULONG id;
    int w, h;
    id = BestModeID(BIDTAG_NominalWidth, SCR_W * scale, BIDTAG_NominalHeight, SCR_H * scale,
                    BIDTAG_Depth, 8, TAG_DONE);
    if (id == INVALID_ID) {
        err("no 8-bit screen mode for %dx%d\n", SCR_W * scale, SCR_H * scale);
        return -1;
    }
    scr = OpenScreenTags(NULL, SA_DisplayID, id, SA_Width, SCR_W * scale, SA_Height, SCR_H * scale,
                         SA_Depth, 8, SA_Quiet, TRUE, SA_ShowTitle, FALSE,
                         SA_Type, CUSTOMSCREEN, SA_Title, (ULONG)"AmiHorde", TAG_DONE);
    if (!scr) {
        err("cannot open the screen\n");
        return -1;
    }
    w = scr->Width; h = scr->Height;
    while (scale > 1 && (SCR_W * scale > w || SCR_H * scale > h))
        scale--;
    ox = (w - SCR_W * scale) / 2;
    oy = (h - SCR_H * scale) / 2;
    win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 0, WA_Top, 0,
                         WA_Width, w, WA_Height, h, WA_Borderless, TRUE, WA_Backdrop, TRUE,
                         WA_Activate, TRUE, WA_RMBTrap, TRUE, WA_ReportMouse, TRUE,
                         WA_IDCMP, IDCMP_RAWKEY | IDCMP_MOUSEMOVE | IDCMP_MOUSEBUTTONS |
                                   IDCMP_DELTAMOVE,
                         WA_Title, (ULONG)"AmiHorde", TAG_DONE);
    if (!win) {
        err("cannot open the window\n");
        return -1;
    }
    SetRast(&scr->RastPort, 0);
    blank_pointer = (UWORD *)AllocMem(12, MEMF_CHIP | MEMF_CLEAR);
    if (blank_pointer)
        SetPointer(win, blank_pointer, 1, 16, 0, 0);
    if (scale > 1) {
        big = AllocVec(SCR_W * scale * SCR_H * scale, MEMF_ANY);
        if (!big)
            return -1;
    }
    return 0;
}

static void show_palette(void)
{
    static ULONG tab[1 + 256 * 3 + 1];
    int i;
    if (pal_valid && !memcmp(shown_pal, ga.palette, sizeof(shown_pal)))
        return;
    memcpy(shown_pal, ga.palette, sizeof(shown_pal));
    tab[0] = 256UL << 16;
    for (i = 0; i < 256; i++) {
        tab[1 + 3 * i] = (ULONG)ga.palette[i][0] * 0x01010101UL;
        tab[2 + 3 * i] = (ULONG)ga.palette[i][1] * 0x01010101UL;
        tab[3 + 3 * i] = (ULONG)ga.palette[i][2] * 0x01010101UL;
    }
    tab[1 + 256 * 3] = 0;
    LoadRGB32(&scr->ViewPort, tab);
    pal_valid = 1;
}

static void show_frame(void)
{
    int y, x, k;
    if (scale == 1) {
        WriteChunkyPixels(win->RPort, ox, oy, ox + SCR_W - 1, oy + SCR_H - 1, screen, SCR_W);
        return;
    }
    for (y = 0; y < SCR_H; y++) {
        const uint8_t *s = screen + y * SCR_W;
        uint8_t *d = big + y * scale * SCR_W * scale;
        if (scale == 2) {
            uint16_t *d2 = (uint16_t *)d;
            for (x = 0; x < SCR_W; x++)
                d2[x] = (uint16_t)(s[x] << 8 | s[x]);
        } else
            for (x = 0; x < SCR_W; x++)
                for (k = 0; k < scale; k++)
                    d[x * scale + k] = s[x];
        for (k = 1; k < scale; k++)
            memcpy(d + k * SCR_W * scale, d, SCR_W * scale);
    }
    WriteChunkyPixels(win->RPort, ox, oy, ox + SCR_W * scale - 1, oy + SCR_H * scale - 1,
                      big, SCR_W * scale);
}

/* errors: on the Shell's stderr; from the Workbench (no console wanted) to RAM:Horde.log */
extern struct WBStartup *_WBenchMsg;
static void err(const char *fmt, ...)
{
    va_list ap;
    FILE *f = _WBenchMsg ? fopen("RAM:Horde.log", "a") : stderr;
    if (!f)
        return;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    if (f != stderr)
        fclose(f);
}

/* started from the icon: its Tool Types are the arguments ("(NAME)" ones are hints) */
static char *wb_argv[33];
static int wb_args(char ***argv)
{
    struct Library *IconBase;
    struct WBArg *a;
    struct DiskObject *dob;
    BPTR old;
    int n = 1, i;
    wb_argv[0] = "Horde";
    if (!_WBenchMsg || _WBenchMsg->sm_NumArgs < 1)
        return 0;
    if (!(IconBase = OpenLibrary("icon.library", 36)))
        return 0;
    a = &_WBenchMsg->sm_ArgList[_WBenchMsg->sm_NumArgs > 1 ? 1 : 0];
    old = CurrentDir(a->wa_Lock);
    if ((dob = GetDiskObject(a->wa_Name)) != NULL) {
        for (i = 0; dob->do_ToolTypes && dob->do_ToolTypes[i] && n < 32; i++) {
            const char *t = (const char *)dob->do_ToolTypes[i];
            if (t[0] && t[0] != '(' && (wb_argv[n] = strdup(t)) != NULL)
                n++;
        }
        FreeDiskObject(dob);
    }
    CurrentDir(old);
    CloseLibrary(IconBase);
    *argv = wb_argv;
    return n;
}

static const char *opt(int argc, char **argv, const char *name)
{
    size_t n = strlen(name);
    int i;
    for (i = 1; i < argc; i++)
        if (!strncasecmp(argv[i], name, n) && argv[i][n] == '=')
            return argv[i] + n + 1;
    return NULL;
}

static int flag(int argc, char **argv, const char *name)
{
    int i;
    for (i = 1; i < argc; i++)
        if (!strcasecmp(argv[i], name))
            return 1;
    return 0;
}

int main(int argc, char **argv)
{
    const char *dir = "PROGDIR:data", *shot, *v, *video_dir = NULL;
    int novideo;
    char path[300];
    long steps = 0;
    int seg = 0, running = 1, paused = 0, stats;
    uint32_t next_tick, frames = 0, steps_done = 0, t_stat;

    (void)version_tag;
    if (argc == 0)
        argc = wb_args(&argv);
    atexit(cleanup);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 40);
    if (!IntuitionBase || !GfxBase) {
        err("AmigaOS 3.1 or newer needed\n");
        return 20;
    }
    timer_port = CreateMsgPort();
    timer_io = timer_port ? (struct timerequest *)CreateIORequest(timer_port, sizeof(*timer_io)) : NULL;
    if (!timer_io || OpenDevice(TIMERNAME, UNIT_MICROHZ, (struct IORequest *)timer_io, 0))
        return 20;
    timer_open = 1;
    TimerBase = timer_io->tr_node.io_Device;
    {
        struct EClockVal ev;
        eclock_freq = ReadEClock(&ev);
        last_lo = ev.ev_lo;
    }

    if ((v = opt(argc, argv, "DATA")))
        dir = v;
    if ((v = opt(argc, argv, "DEMO")))
        seg = atoi(v);
    else if (!opt(argc, argv, "NEW") && !opt(argc, argv, "LOAD"))
        flow = FL_TITLE;
    if ((v = opt(argc, argv, "STEPS")))
        steps = atol(v);
    if ((v = opt(argc, argv, "SCALE")))
        scale = atoi(v) < 1 ? 1 : atoi(v) > 3 ? 3 : atoi(v);
    shot = opt(argc, argv, "SHOT");
    if ((v = opt(argc, argv, "NEW")))
        new_land = atoi(v);
    bot = flag(argc, argv, "BOT");
    nomouse = flag(argc, argv, "NOMOUSE");
    novideo = flag(argc, argv, "NOVIDEO");
    if ((v = opt(argc, argv, "VIDEO")))
        video_dir = v;
    snprintf(g_save_dir, sizeof g_save_dir, "%s", (v = opt(argc, argv, "SAVEDIR")) ? v : "PROGDIR:");
    if ((v = opt(argc, argv, "LOAD")) && new_land < 0)
        new_land = 0;
    stats = flag(argc, argv, "STATS");
    if ((v = opt(argc, argv, "MUSIC")))
        music_dir = v;
    if (!shot && !flag(argc, argv, "NOSOUND"))
        sound_open(!flag(argc, argv, "NOMUSIC"));

    snprintf(path, sizeof(path), "%s/HORDE.EXE", dir);
    if (exe_load(path)) {
        err("cannot use %s (CD version of HORDE.EXE needed)\n", path);
        return 20;
    }
    if (vel_tables_load() || world_tables_load() || hordling_tables_load()) {
        err("tables missing in %s\n", path);
        return 20;
    }
    snprintf(path, sizeof(path), "%s/HORDE.PKG", dir);
    if (assets_open(path)) {
        err("cannot open %s\n", path);
        return 20;
    }
    g_land_exit_hook = freeze_frame;
    if (flow >= 0) {
        LowLevelBase = OpenLibrary("lowlevel.library", 40);
        options_load();
        title_back();
    } else if (new_land >= 0) {
        const char *sv = opt(argc, argv, "SEED"), *pv = opt(argc, argv, "PLACE");
        uint32_t seed = sv ? (uint32_t)strtoul(sv, NULL, 0) : (uint32_t)ticks128() ^ last_lo;
        LowLevelBase = OpenLibrary("lowlevel.library", 40);
        if (newgame_start(new_land, seed, pv ? atoi(pv) : -1)) {
            err("land %d cannot be made yet\n", new_land);
            return 20;
        }
        if ((v = opt(argc, argv, "LOAD")) && !savegame_read(atoi(v))) {
            err("no saved game in slot %s of %s\n", v, g_save_dir);
            return 20;
        }
        if (flag(argc, argv, "NOLOSE"))     /* test: g_state bit 26, no game over for the village */
            g.flags |= 0x04000000u;
        palcycle_start(g.land, g.season, ticks128());
        pal_valid = 0;
        if (flag(argc, argv, "MAP") && !opt(argc, argv, "LOAD"))
            segue_map(5, g.land, NULL);     /* test: begin as from the title */
    } else if (load_demo() || show_segment(seg, ticks128())) {
        err("demo segment %d not available\n", seg);
        return 20;
    }
    if (shot) {
        uint32_t t0 = ticks128();
        long n = steps;
        while (n-- > 0 && !next_step(0))
            ;
        t0 = ticks128() - t0;
        render();
        step_report_unsupported();
        if (flow >= 0)
            options_save();
        printf("%ld steps in %lu ms, land %u season %u money %ld\n", steps, (unsigned long)(t0 * 1000 / 128),
               g.land, g.season, (long)(int32_t)g.money);
        return save_bmp(shot) ? 10 : 0;
    }
    while (steps-- > 0 && !next_step(0))
        ;
    if (open_display())
        return 20;
    if (!novideo && (flow >= 0 || new_land >= 0))
        g_video_dir = video_dir ? video_dir : dir;
    if (flow == FL_TITLE)
        video_play("intro", NULL, 0);   /* game_main 0x10A58 */
    render();
    next_tick = t_stat = ticks128();
    while (running) {
        struct IntuiMessage *m;
        uint32_t now;
        int n = 0;
        if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
            break;
        while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            ULONG cl = m->Class;
            UWORD code = m->Code, qual = m->Qualifier;
            WORD mx = m->MouseX, my = m->MouseY;
            ReplyMsg((struct Message *)m);
            if (cl == IDCMP_MOUSEMOVE) {
                mouse_dx += mx;
                mouse_dy += my;
                continue;
            }
            if (cl == IDCMP_MOUSEBUTTONS) {
                switch (code) {
                case SELECTDOWN: mouse_b |= MOUSE_B1; break;
                case SELECTUP: mouse_b &= ~(unsigned)MOUSE_B1; break;
                case MENUDOWN: mouse_b |= MOUSE_B2; break;
                case MENUUP: mouse_b &= ~(unsigned)MOUSE_B2; break;
                default: break;
                }
                continue;
            }
            if (cl != IDCMP_RAWKEY)
                continue;
            keys[code & 0x7F] = !(code & IECODE_UP_PREFIX);
            if (code & IECODE_UP_PREFIX)
                continue;
            if (g_video) {                  /* a key ends the video */
                if (!(qual & IEQUALIFIER_REPEAT))
                    video_key();
                continue;
            }
            switch (code) {
            case 0x45: if (key_esc()) running = 0; break;       /* Esc */
            case 0x19: paused = !paused; next_tick = ticks128(); break;   /* P */
            case 0x51: if (new_land >= 0 || flow == FL_GAME) step_open_load(); break;    /* F2 */
            case 0x52: if (new_land >= 0 || flow == FL_GAME) step_open_options(); break; /* F3 */
            case 0x12:                                           /* E */
                if (new_land >= 0 && (g.flags & 0x40))
                    wr_le16(g.raw_extra, 0);
                break;
            case 0x22:                                           /* D */
                if (new_land >= 0)
                    break;
                if (show_segment(seg + 1, ticks128()) == 0) seg++;
                else { seg = 0; show_segment(0, ticks128()); }
                render();
                break;
            default: break;
            }
        }
        now = ticks128();
        g_snd_ticks = now;
        snd_update();
        mus_poll();
        if (!paused && g_video) {
            if (video_update(now, input_word()))
                n = 1;
            if (n || !g_video)
                render();
            next_tick = now;
            mus_video_poll();
        } else if (!paused) {
            while ((int32_t)(now - next_tick) >= 0 && n++ < 4) {
                if (next_step(now)) {
                    if (flow >= 0)
                        running = 0;    /* Quit at the title */
                    else
                        paused = 1;
                    break;
                }
                steps_done++;
                next_tick += g_step_wait;
            }
            if ((int32_t)(now - next_tick) > 64)
                next_tick = now;        /* too slow: do not catch up forever */
            if (n)
                render();
        }
        mus_video_poll();
        if (!g_tax && !g_shop && !g_saves && !g_title && !g_segue && !g_video && palcycle_update(now))
            n = 1;
        show_palette();
        if (n) {
            show_frame();
            frames++;
        }
        if (stats && now - t_stat >= 256) {
            static char title[80];
            snprintf(title, sizeof(title), "AmiHorde %lu fps %lu steps/s",
                     (unsigned long)(frames * 128 / (now - t_stat)),
                     (unsigned long)(steps_done * 128 / (now - t_stat)));
            SetWindowTitles(win, (UBYTE *)title, (UBYTE *)-1);
            frames = steps_done = 0;
            t_stat = now;
        }
        WaitTOF();
    }
    step_report_unsupported();
    if (flow >= 0)
        options_save();
    return 0;
}
