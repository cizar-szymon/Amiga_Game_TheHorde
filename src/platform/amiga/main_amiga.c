/* AmiHorde, Amiga (AmigaOS 3.x, RTG 8-bit): the game from its title screen (New game,
   Load game, Quit; 10 s without input plays the demo), like the PC host build.
   Horde [DATA=dir] [DEMO=n] [STEPS=n] [SHOT=file.bmp] [SCALE=1|2|3] [STATS]
         [SCREEN=320x240|640x480] [NODIRECT] [BENCH=n]
         [NEW=land SEED=n PLACE=n BOT NOLOSE] [LOAD=n] [SAVEDIR=dir]
   DATA must hold HORDE.PKG and HORDE.EXE from the CD (default PROGDIR:data).
   DEMO=n, NEW=n and LOAD=n (tests) skip the title. In a game: F2 the saved games screen,
   F3 the options menu (kept in horde.ini in SAVEDIR), Esc back to the title.
   STEPS=n: run n logic steps first; with SHOT: no screen, save the frame and quit (test).
   NEW=n [SEED=s] [PLACE=n] [BOT]: a new game on land n (0, 1) instead of the demo,
   played with the joystick (port 2) or the keyboard: arrows, Z button 1, X button 2;
   E ends the placement phase (test), PLACE=n shortens the first one, BOT plays itself.
   LOAD=n: the saved game of slot n (0-9); SAVEDIR=dir where the sg*.* files are
   (default PROGDIR:). LOADSTATE=file: a bug report's bugNNN.bin, the land goes on from that step.
   F10: bug report, a drawer bugNNN in SAVEDIR with bugNNN.txt, bugNNN-screen.bmp and
   bugNNN.bin (src/core/bugreport.c); then, when PROGDIR:WarpReport is there (the shared
   report program of the ports, AmigaGAMES/MegaDrive_REPORT.md), the game waits for it
   (music silent), the Workbench comes to the front and WarpReport sends the three files to
   the game server; when its window closes the game's screen comes back.
   REPORTSERVER=host:port (test): WarpReport's SERVER.
   The mouse plays too (left button 1, right button 2); NOMOUSE leaves it out.
   Sound through AHI (the mode set in the AHI prefs, unit 0), or SOUND=PAULA: mixed by the
   game, 8-bit about 22 kHz on two Paula channels (audio.device); NOSOUND leaves it out.
   MUSIC=dir: the CD music as trackNN.raw made by tools/make_music.py (default
   PROGDIR:music); NOMUSIC leaves it out.
   SCREEN=320x240 / 640x480: a screen of that size with a bigger land view, 1:1 (the
   title, map, tax collector, shop, saved games and videos stay 320 x 200 in the middle,
   doubled at 640x480). NODIRECT: frames through WriteChunkyPixels, not straight into the
   Picasso96 screen bitmap. BENCH=n (test): see bench().
   Keys: Esc quit at the title (Ctrl-C always), F1 / P / CD32 Play the game's pause (with
   DEMO=n P stops the program and D shows the next demo segment).
   The launcher (src/platform/amiga/launcher.c) starts the game with KEYS=u,d,l,r,b1,b2,p
   (hex raw key codes), MOUSEBTN=b1,b2,p (0 none, 1 left, 2 right, 3 middle mouse button)
   LOG=file (errors to that file) and PORT2=JOY (port 2 read as a two-button joystick:
   fire 1 button 1, fire 2 button 2; without it lowlevel.library senses the CD32 pad, whose
   Play is the pause and whose other extra buttons do nothing). */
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
#include <dos/dostags.h>
#include <proto/exec.h>
#include <exec/execbase.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <proto/lowlevel.h>
#include <proto/Picasso96.h>
#include <libraries/Picasso96.h>
#include <libraries/lowlevel.h>
#include <devices/ahi.h>
#include <devices/audio.h>
#include <graphics/gfxbase.h>
#include <proto/ahi.h>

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
#include "../../core/pause.h"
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

/* the game's pause: the music silent, then on from where it was */
static void mus_pause(int on)
{
    if (mus_on && !mus_video)
        AHI_SetVol(MUS_CH, on ? 0 : 0x8000, 0x8000, ahi_ctrl, AHISF_IMM);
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
    g_music_pause = mus_pause;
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
    g_music_pause = 0;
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

/* ---- sound: Paula (SOUND=PAULA) through audio.device: the game mixes its four channels
   (snd_mix, as the PC build) with the music or a video's sound into one 8-bit stream that
   plays on a left and a right channel at once; buffers in Chip RAM, refilled from the
   main loop as they end (PA_NBUF of PA_LEN samples, about 0.12 s ahead). Levels as the AHI
   mix: an effect at 1/2, the music at 1/4 (paused: 0), a video's sound at 1/2. ---- */
#define PA_NBUF 5
#define PA_LEN 512
#define PA_MUSBUF 8192
static int paula;                       /* SOUND=PAULA is open */
static struct MsgPort *pa_port;
static struct IOAudio *pa_alloc;        /* the open / allocation request */
static struct IOAudio pa_io[PA_NBUF][2];
static int8_t *pa_buf[PA_NBUF];         /* Chip RAM */
static int pa_busy[PA_NBUF];            /* writes of this buffer not back yet (0-2) */
static UBYTE pa_out[PA_NBUF][2];        /* this write is out (not taken back by GetMsg):
                                           only those may be aborted and waited for, a
                                           WaitIO of one already taken unlinks it again */
static ULONG pa_chan[2];                /* the channel bits: left, right */
static UWORD pa_period;
static unsigned pa_rate;
static int16_t pa_mix[PA_LEN], pa_mus[PA_LEN];
static int16_t *pa_musbuf;              /* music read ahead from the file */
static int pa_mus_n, pa_mus_pos, pa_mus_mute, pa_started;

/* n samples of the music / the video's sound at pa_rate (0 when none) */
static int pa_music(int16_t *out, int n)
{
    int got = 0;
    if (mus_video)
        return video_audio(out, n, pa_rate);
    if (!mus_on || !mus_file)
        return 0;
    while (got < n) {
        if (pa_mus_pos >= pa_mus_n) {
            LONG r = Read(mus_file, pa_musbuf, PA_MUSBUF * 2);
            if (r <= 0 && mus_loop) {
                Seek(mus_file, 0, OFFSET_BEGINNING);
                r = Read(mus_file, pa_musbuf, PA_MUSBUF * 2);
            }
            if (r <= 1) {               /* the end (not looping) or an error */
                mus_on = 0;
                break;
            }
            pa_mus_n = (int)(r / 2);
            pa_mus_pos = 0;
        }
        while (got < n && pa_mus_pos < pa_mus_n)
            out[got++] = pa_musbuf[pa_mus_pos++];
    }
    return got;
}

static void pa_fill(int b)
{
    int i, m = pa_music(pa_mus, PA_LEN);
    int8_t *d = pa_buf[b];
    snd_mix(pa_mix, PA_LEN, pa_rate);  /* an effect channel adds sample * 64 */
    if (pa_mus_mute && !mus_video)
        m = 0;
    for (i = 0; i < PA_LEN; i++) {
        int32_t v = (int32_t)pa_mix[i] * 2;
        if (i < m)
            v += mus_video ? pa_mus[i] / 2 : pa_mus[i] / 4;
        v >>= 8;
        d[i] = (int8_t)(v > 127 ? 127 : v < -128 ? -128 : v);
    }
}

/* the device's BeginIO vector (LVO -30), without amiga.lib */
static void pa_begin_io(struct IORequest *io)
{
    register struct IORequest *a1 __asm("a1") = io;
    register struct Device *a6 __asm("a6") = io->io_Device;
    __asm volatile ("jsr -30(%%a6)" : "+r" (a1), "+r" (a6) : : "d0", "d1", "a0", "cc", "memory");
}

static void pa_write(int b)
{
    int c;
    for (c = 0; c < 2; c++) {
        struct IOAudio *io = &pa_io[b][c];
        *io = *pa_alloc;
        io->ioa_Request.io_Message.mn_ReplyPort = pa_port;
        io->ioa_Request.io_Unit = (struct Unit *)pa_chan[c];
        io->ioa_Request.io_Command = CMD_WRITE;
        io->ioa_Request.io_Flags = ADIOF_PERVOL;
        io->ioa_Data = (UBYTE *)pa_buf[b];
        io->ioa_Length = PA_LEN;
        io->ioa_Period = pa_period;
        io->ioa_Volume = 64;
        io->ioa_Cycles = 1;
        pa_out[b][c] = 1;
        pa_begin_io((struct IORequest *)io);
    }
    pa_busy[b] = 2;
}

/* both channels stopped, every buffer queued, then started together (they stay in step:
   the same lengths and period) */
static void pa_cmd(UWORD cmd)
{
    struct IOAudio io = *pa_alloc;
    io.ioa_Request.io_Message.mn_ReplyPort = pa_port;
    io.ioa_Request.io_Unit = (struct Unit *)(pa_chan[0] | pa_chan[1]);
    io.ioa_Request.io_Command = cmd;
    io.ioa_Request.io_Flags = 0;
    DoIO((struct IORequest *)&io);
}

/* main loop: the buffers whose writes came back are filled and queued again */
static void pa_poll(void)
{
    struct IOAudio *io;
    int b, any = 0;
    if (!paula)
        return;
    while ((io = (struct IOAudio *)GetMsg(pa_port)))
        for (b = 0; b < PA_NBUF; b++)
            if (io == &pa_io[b][0] || io == &pa_io[b][1]) {
                pa_out[b][io == &pa_io[b][1]] = 0;
                pa_busy[b]--;
            }
    for (b = 0; b < PA_NBUF; b++)
        if (pa_busy[b])
            any = 1;
    if (!any && pa_started) {           /* every buffer ran out: start in step again */
        pa_cmd(CMD_STOP);
        for (b = 0; b < PA_NBUF; b++) {
            pa_fill(b);
            pa_write(b);
        }
        pa_cmd(CMD_START);
        return;
    }
    for (b = 0; b < PA_NBUF; b++)
        if (!pa_busy[b]) {
            pa_fill(b);
            pa_write(b);
        }
}

static void pa_mus_stop(void)
{
    mus_video = 0;
    mus_on = 0;
    if (mus_file) {
        Close(mus_file);
        mus_file = 0;
    }
}

static void pa_mus_play(int track, int loop)
{
    char path[300];
    pa_mus_stop();
    if (!track)
        return;
    snprintf(path, sizeof path, "%s/track%02d.raw", music_dir, track);
    if (!(mus_file = Open((STRPTR)path, MODE_OLDFILE)))
        return;
    mus_loop = loop;
    pa_mus_n = pa_mus_pos = 0;
    mus_on = 1;
}

static void pa_mus_pause(int on)
{
    pa_mus_mute = on;
}

/* a video's sound from its first frame to its end (as mus_video_poll for AHI) */
static void pa_video_poll(void)
{
    if (g_video_playing && !mus_video) {
        pa_mus_stop();
        mus_video = 1;
    } else if (!g_video_playing && mus_video)
        mus_video = 0;
}

static void paula_close(void)
{
    int b, c;
    if (paula) {
        /* the queued writes play to their end (at most PA_NBUF x PA_LEN samples, about
           0.12 s) rather than AbortIO: one exit of 5 hung after aborting them (WinUAE) */
        for (b = 0; b < PA_NBUF; b++)
            for (c = 0; c < 2; c++)
                if (pa_out[b][c]) {
                    WaitIO((struct IORequest *)&pa_io[b][c]);
                    pa_out[b][c] = 0;
                }
        memset(pa_busy, 0, sizeof pa_busy);
        paula = 0;
        pa_mus_stop();
        g_music_hw = 0;
        g_music_pause = 0;
    }
    if (pa_alloc) {
        if (pa_alloc->ioa_Request.io_Device)
            CloseDevice((struct IORequest *)pa_alloc);
        DeleteIORequest((struct IORequest *)pa_alloc);
        pa_alloc = NULL;
    }
    for (b = 0; b < PA_NBUF; b++)
        if (pa_buf[b]) { FreeMem(pa_buf[b], PA_LEN); pa_buf[b] = NULL; }
    if (pa_musbuf) { FreeVec(pa_musbuf); pa_musbuf = NULL; }
    if (pa_port) { DeleteMsgPort(pa_port); pa_port = NULL; }
}

static void paula_open(int music)
{
    static UBYTE pairs[4] = { 3, 5, 10, 12 };   /* a left (0, 3) and a right (1, 2) channel */
    ULONG clock = (GfxBase->DisplayFlags & PAL) ? 3546895UL : 3579545UL;
    int b;
    pa_port = CreateMsgPort();
    pa_alloc = pa_port ? (struct IOAudio *)CreateIORequest(pa_port, sizeof(struct IOAudio)) : NULL;
    if (!pa_alloc)
        goto fail;
    for (b = 0; b < PA_NBUF; b++)
        if (!(pa_buf[b] = AllocMem(PA_LEN, MEMF_CHIP | MEMF_CLEAR)))
            goto fail;
    if (music && !(pa_musbuf = AllocVec(PA_MUSBUF * 2, MEMF_PUBLIC)))
        music = 0;
    pa_alloc->ioa_Request.io_Message.mn_Node.ln_Pri = 0;
    pa_alloc->ioa_Data = pairs;
    pa_alloc->ioa_Length = sizeof pairs;
    if (OpenDevice((STRPTR)AUDIONAME, 0, (struct IORequest *)pa_alloc, 0)) {
        pa_alloc->ioa_Request.io_Device = NULL;
        goto fail;
    }
    b = (int)(ULONG)pa_alloc->ioa_Request.io_Unit;
    pa_chan[0] = b & 9;                 /* channel 0 or 3 */
    pa_chan[1] = b & 6;                 /* channel 1 or 2 */
    pa_period = (UWORD)((clock + 22049) / 22050);   /* rounded up: not above 22 050 Hz */
    pa_rate = (unsigned)(clock / pa_period);
    paula = 1;
    g_snd_hw = 0;                       /* the game mixes (snd_mix) */
    if (music) {
        g_music_hw = pa_mus_play;
        g_music_pause = pa_mus_pause;
    }
    pa_cmd(CMD_STOP);
    for (b = 0; b < PA_NBUF; b++) {
        pa_fill(b);
        pa_write(b);
    }
    pa_cmd(CMD_START);
    pa_started = 1;
    return;
fail:
    paula_close();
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

int sys_make_dir(const char *path)
{
    BPTR lock = CreateDir((STRPTR)path);
    if (!lock)
        return 0;
    UnLock(lock);
    return 1;
}

static char run_opts[200];          /* the options of this run, for the bug report */
static uint8_t keys[0x80];          /* raw keys held (new game) */
/* KEYS=: raw key codes of up, down, left, right, button 1, button 2, pause (the launcher);
   F1 pauses too */
static uint8_t kmap[7] = { 0x4C, 0x4D, 0x4F, 0x4E, 0x31, 0x32, 0x19 };
/* MOUSEBTN=: the mouse button of button 1, button 2, pause: 0 none, 1 left, 2 right,
   3 middle */
static uint8_t mmap[3] = { 1, 2, 0 };
/* PORT2=JOY: port 2 set to a joystick (lowlevel SJA_TYPE_JOYSTK), back to sensing at the end */
static int port2_joy, port2_set;

static struct MsgPort *timer_port;
static struct timerequest *timer_io;
static int timer_open;
static ULONG eclock_freq;
static struct Screen *scr;
static struct Window *win;
static uint8_t screen[640 * 480] __attribute__((aligned(16)));
static int cur_w = SCR_W, cur_h = SCR_H;    /* what screen holds: the land view or 320 x 200 */
static int disp_w, disp_h;              /* the picture: 320 x 200 x SCALE or SCREEN=WxH */
static int cur_f = 1;                   /* factor of the frame on the screen (set by layout) */
static int lay_w, lay_h;                /* frame size of the last layout */
static uint8_t *big;                    /* scaled copy for WriteChunkyPixels */
struct Library *P96Base;
static int direct;                      /* frames written into the screen bitmap (NODIRECT: off) */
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
static unsigned mouse_phys;             /* held: bit 0 left, 1 right, 2 middle */
static UWORD *blank_pointer;

static void cleanup(void)
{
    paula_close();
    sound_close();
    if (LowLevelBase) {
        if (port2_set)
            SetJoyPortAttrs(1, SJA_Type, SJA_TYPE_AUTOSENSE, TAG_END);
        port2_set = 0;
        CloseLibrary(LowLevelBase);
        LowLevelBase = NULL;
    }
    if (win) { if (blank_pointer) ClearPointer(win); CloseWindow(win); win = NULL; }
    if (blank_pointer) { FreeMem(blank_pointer, 12); blank_pointer = NULL; }
    if (scr) { CloseScreen(scr); scr = NULL; }
    if (P96Base) { CloseLibrary(P96Base); P96Base = NULL; }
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
    g_wait_horn = 0;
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
    int dx = keys[kmap[3]] - keys[kmap[2]], dy = keys[kmap[1]] - keys[kmap[0]];
    uint32_t w;
    int b1 = keys[kmap[4]], b2 = keys[kmap[5]], pause = keys[0x50] || keys[kmap[6]];   /* F1 */
    if (!nomouse && mmap[2] && (mouse_phys & 1u << (mmap[2] - 1)))
        pause = 1;
    if (LowLevelBase) {
        ULONG j = ReadJoyPort(1);
        if ((j & JP_TYPE_MASK) == JP_TYPE_JOYSTK || (j & JP_TYPE_MASK) == JP_TYPE_GAMECTLR) {
            if (j & JPF_JOY_RIGHT) dx = 1;
            if (j & JPF_JOY_LEFT) dx = -1;
            if (j & JPF_JOY_DOWN) dy = 1;
            if (j & JPF_JOY_UP) dy = -1;
            if (j & JPF_BUTTON_RED) b1 = 1;
            if (j & JPF_BUTTON_BLUE) b2 = 1;
            if ((j & JPF_BUTTON_PLAY) && !port2_joy) pause = 1;
        }
    }
    pause_key(pause);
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
        mouse_feed(mouse_rx / cur_f, mouse_ry / cur_f, mouse_b);
        mouse_rx %= cur_f;
        mouse_ry %= cur_f;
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
    pause_reset();                      /* Esc in the pause */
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
    if (campaign_all_videos())
        return;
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
        g_wait_horn = 1;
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
    g_wait_horn = 1;               /* live play: the fight's music waits for the horn */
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
    cur_w = VIEW_W;
    cur_h = VIEW_H;
    surf_init(&s, screen, cur_w, cur_h, cur_w);
    if (g.flags & 1) {
        memset(screen, 0, (size_t)cur_w * cur_h);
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
    put_le32(h + 2, sizeof(h) + cur_w * cur_h);
    put_le32(h + 10, sizeof(h));
    put_le32(h + 14, 40);
    put_le32(h + 18, cur_w);
    put_le32(h + 22, cur_h);
    h[26] = 1; h[28] = 8;
    put_le32(h + 34, cur_w * cur_h);
    put_le32(h + 46, 256);
    for (i = 0; i < 256; i++) {
        h[54 + 4 * i] = ga.palette[i][2];
        h[54 + 4 * i + 1] = ga.palette[i][1];
        h[54 + 4 * i + 2] = ga.palette[i][0];
    }
    fwrite(h, 1, sizeof(h), f);
    for (i = cur_h - 1; i >= 0; i--)
        fwrite(screen + i * cur_w, 1, cur_w, f);
    fclose(f);
    return 0;
}

static int open_display(void)
{
    ULONG id;
    int w, h;
    if (VIEW_W == SCR_W && VIEW_H == SCR_H) {
        disp_w = SCR_W * scale;
        disp_h = SCR_H * scale;
    } else {
        disp_w = VIEW_W;
        disp_h = VIEW_H;
    }
    id = BestModeID(BIDTAG_NominalWidth, disp_w, BIDTAG_NominalHeight, disp_h,
                    BIDTAG_Depth, 8, TAG_DONE);
    if (id == INVALID_ID) {
        err("no 8-bit screen mode for %dx%d\n", disp_w, disp_h);
        return -1;
    }
    scr = OpenScreenTags(NULL, SA_DisplayID, id, SA_Width, disp_w, SA_Height, disp_h,
                         SA_Depth, 8, SA_Quiet, TRUE, SA_ShowTitle, FALSE,
                         SA_Type, CUSTOMSCREEN, SA_Title, (ULONG)"AmiHorde", TAG_DONE);
    if (!scr) {
        err("cannot open the screen\n");
        return -1;
    }
    w = scr->Width; h = scr->Height;
    if (disp_w > w || disp_h > h) {
        if (VIEW_W != SCR_W || VIEW_H != SCR_H) {
            err("the screen mode is smaller than %dx%d\n", disp_w, disp_h);
            return -1;
        }
        while (scale > 1 && (SCR_W * scale > w || SCR_H * scale > h))
            scale--;
        disp_w = SCR_W * scale;
        disp_h = SCR_H * scale;
    }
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
    if (direct)
        P96Base = OpenLibrary("Picasso96API.library", 2);
    direct = P96Base != NULL;
    big = AllocVec((ULONG)disp_w * disp_h, MEMF_ANY);
    if (!big)
        return -1;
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

/* Picasso96 8-bit (CLUT) screen bitmap: the frame goes straight into the card's memory,
   only written, in longs, rows doubled on the way (WarpBench: about 55 MB/s, like
   MOVE16; no copy in Fast RAM and no WriteChunkyPixels). 0 = not possible here. */
/* factor and place of the frame (cur_w x cur_h) on the screen; a new layout clears the
   screen (bars around a smaller picture) */
static void layout(void)
{
    int f = disp_w / cur_w < disp_h / cur_h ? disp_w / cur_w : disp_h / cur_h;
    cur_f = f < 1 ? 1 : f > 3 ? 3 : f;
    ox = ((scr->Width - cur_w * cur_f) / 2) & ~3;
    oy = (scr->Height - cur_h * cur_f) / 2;
    if (cur_w != lay_w || cur_h != lay_h) {
        lay_w = cur_w;
        lay_h = cur_h;
        SetRast(&scr->RastPort, 0);
    }
}

static int write_direct(void)
{
    struct BitMap *bm = scr->RastPort.BitMap;
    struct RenderInfo ri;
    LONG lock;
    int y, x, n = cur_w / 4;
    if (cur_f > 2)
        return 0;
    lock = p96LockBitMap(bm, (UBYTE *)&ri, sizeof ri);
    if (!lock)
        return 0;
    if (ri.RGBFormat != RGBFB_CLUT || !ri.Memory || (ri.BytesPerRow & 3) ||
        ri.BytesPerRow < ox + cur_w * cur_f) {
        p96UnlockBitMap(bm, lock);
        return 0;
    }
    for (y = 0; y < cur_h; y++) {
        const uint32_t *s = (const uint32_t *)(screen + y * cur_w);
        uint8_t *row = (uint8_t *)ri.Memory + (oy + y * cur_f) * (LONG)ri.BytesPerRow + ox;
        volatile uint32_t *d0 = (volatile uint32_t *)row;
        if (cur_f == 1) {
            for (x = 0; x < n; x++)
                d0[x] = s[x];
        } else {
            volatile uint32_t *d1 = (volatile uint32_t *)(row + ri.BytesPerRow);
            for (x = 0; x < n; x++) {           /* big endian: pixels a b c d */
                uint32_t v = s[x];
                uint32_t hi = (v & 0xFF000000u) | (v >> 8 & 0x00FFFF00u) | (v >> 16 & 0xFF);
                uint32_t lo = (v << 16 & 0xFF000000u) | (v << 8 & 0x00FFFF00u) | (v & 0xFF);
                d0[2 * x] = hi;
                d0[2 * x + 1] = lo;
                d1[2 * x] = hi;
                d1[2 * x + 1] = lo;
            }
        }
    }
    p96UnlockBitMap(bm, lock);
    return 1;
}

static void scale_frame(void)
{
    int y, x, k, f = cur_f, w = cur_w * cur_f;
    if (f == 1 || direct)
        return;
    for (y = 0; y < cur_h; y++) {
        const uint8_t *s = screen + y * cur_w;
        uint8_t *d = big + y * f * w;
        if (f == 2) {
            uint16_t *d2 = (uint16_t *)d;
            for (x = 0; x < cur_w; x++)
                d2[x] = (uint16_t)(s[x] << 8 | s[x]);
        } else
            for (x = 0; x < cur_w; x++)
                for (k = 0; k < f; k++)
                    d[x * f + k] = s[x];
        for (k = 1; k < f; k++)
            memcpy(d + k * w, d, w);
    }
}

static void write_frame(void)
{
    if (direct) {
        if (write_direct())
            return;
        direct = 0;                     /* not this screen: the system's way from now on */
        scale_frame();
    }
    WriteChunkyPixels(win->RPort, ox, oy, ox + cur_w * cur_f - 1, oy + cur_h * cur_f - 1,
                      cur_f == 1 ? screen : big, cur_w * cur_f);
}

static void show_frame(void)
{
    Surface s;
    surf_init(&s, screen, cur_w, cur_h, cur_w);
    bugreport_note(&s, ticks128());
    layout();
    scale_frame();
    write_frame();
}

/* BENCH=n (test, with NEW or LOAD, best with BOT): n steps without waiting, every one drawn
   and shown; every 500 steps and at the end the mean time per step of the logic, the
   drawing, the scaling and WriteChunkyPixels (ms), the slowest step and the objects */
static uint32_t eclk(void)
{
    struct EClockVal ev;
    ReadEClock(&ev);
    return ev.ev_lo;
}

static void bench_line(long from, long n, const uint32_t t[4], uint32_t worst, int objs)
{
    char line[160];
    int i;
    unsigned long us[4], khz = eclock_freq / 1000, w = worst * 1000UL / khz;  /* no FPU */
    for (i = 0; i < 4; i++)
        us[i] = n ? t[i] / n * 1000UL / khz : 0;
    snprintf(line, sizeof line, "steps %5ld-%5ld land %u season %04x objects %3d: logic %lu.%02lu "
             "draw %lu.%02lu scale %lu.%02lu write %lu.%02lu ms, worst step %lu.%02lu ms\n",
             from, from + n - 1, g.land, g.season, objs,
             us[0] / 1000, us[0] % 1000 / 10, us[1] / 1000, us[1] % 1000 / 10,
             us[2] / 1000, us[2] % 1000 / 10, us[3] / 1000, us[3] % 1000 / 10,
             w / 1000, w % 1000 / 10);
    fputs(line, stdout);
    fflush(stdout);
}

static int count_objects(void)
{
    int i, n = 0;
    for (i = g_obj_head; i != OBJ_NONE && n < OBJ_MAX; i = g_obj[i].down)
        n++;
    return n;
}

static void bench(long n)
{
    uint32_t t[4] = {0, 0, 0, 0}, a, b, c, d, e, worst = 0, now = ticks128();
    long i, from = 0;
    for (i = 0; i < n; i++) {
        if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
            break;
        a = eclk();
        if (next_step(now))
            break;
        b = eclk();
        render();
        c = eclk();
        layout();
        scale_frame();
        d = eclk();
        show_palette();
        write_frame();
        e = eclk();
        t[0] += b - a; t[1] += c - b; t[2] += d - c; t[3] += e - d;
        if (e - a > worst)
            worst = e - a;
        now += g_step_wait;
        if ((i + 1) % 500 == 0) {
            bench_line(from, i + 1 - from, t, worst, count_objects());
            t[0] = t[1] = t[2] = t[3] = worst = 0;
            from = i + 1;
        }
    }
    if (i > from)
        bench_line(from, i - from, t, worst, count_objects());
}

/* errors: on the Shell's stderr; from the Workbench (no console wanted) to RAM:Horde.log;
   LOG=file (the launcher) to that file */
extern struct WBStartup *_WBenchMsg;
static const char *log_file;
static void err(const char *fmt, ...)
{
    va_list ap;
    FILE *f = log_file ? fopen(log_file, "a") : _WBenchMsg ? fopen("RAM:Horde.log", "a") : stderr;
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

static int shot_bmp(const char *path) { return save_bmp(path); }

/* ---- WarpReport (AmigaGAMES/MegaDrive_REPORT.md): called and waited for; the game stands
   meanwhile (no steps, the music silent, the clock taken again after it). A process of its
   own as in the Mega Drive ports froze WinUAE twice (once at F10, once at a Ctrl-C of the
   game with the window open), so this simpler way. ---- */
static const char *report_server;       /* REPORTSERVER= */

/* the full name of a path (WarpReport has no PROGDIR: of the game) */
static int full_name(const char *path, char *out, LONG n)
{
    BPTR l = Lock((STRPTR)path, ACCESS_READ);
    int ok = l && NameFromLock(l, (STRPTR)out, n);
    if (l)
        UnLock(l);
    return ok;
}

/* 1 = WarpReport ran */
static int warp_report(void)
{
    static char cmd[1400];
    char prog[300], dir[300], f[3][340], t[340];
    static const char *const suffix[3] = { ".txt", "-screen.bmp", ".bin" };
    BPTR pd = GetProgramDir(), in, out;
    int i, n;
    if (!pd || !NameFromLock(pd, (STRPTR)prog, sizeof prog) ||
        !AddPart((STRPTR)prog, (STRPTR)"WarpReport", sizeof prog) || !full_name(prog, prog, sizeof prog) ||
        !full_name(g_bug_dir, dir, sizeof dir))
        return 0;                       /* no WarpReport: the files stay in bugNNN */
    for (i = 0; i < 3; i++) {
        snprintf(t, sizeof t, "%s", dir);
        snprintf(f[i], sizeof f[i], "%s%s", g_bug_name, suffix[i]);
        if (!AddPart((STRPTR)t, (STRPTR)f[i], sizeof t))
            return 0;
        memcpy(f[i], t, sizeof t);
    }
    n = snprintf(cmd, sizeof cmd, "\"%s\" GAME=\"The Horde\" VERSION=Horde-%s%s%s FILE \"%s\" \"%s\" \"%s\"",
                 prog, HORDE_VERSION, report_server ? " SERVER=" : "", report_server ? report_server : "",
                 f[0], f[1], f[2]);
    if (n <= 0 || n >= (int)sizeof cmd)
        return 0;
    if (g_music_pause && !g_paused)
        g_music_pause(1);
    WBenchToFront();
    in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    out = Open((STRPTR)"NIL:", MODE_NEWFILE);
    SystemTags((STRPTR)cmd, SYS_Input, (ULONG)in, SYS_Output, (ULONG)out, SYS_Asynch, FALSE,
               NP_StackSize, 65536, TAG_DONE);
    if (in)
        Close(in);
    if (out)
        Close(out);
    if (scr)
        ScreenToFront(scr);
    if (win)
        ActivateWindow(win);
    if (g_music_pause && !g_paused)
        g_music_pause(0);
    return 1;
}

/* F10 */
static void bug_report(void)
{
    char info[400];
    UWORD a = SysBase->AttnFlags;
    const char *cpu = a & 0x80 ? "68060" : a & AFF_68040 ? "68040" : a & AFF_68030 ? "68030" : "68020";
    snprintf(info, sizeof info, "Amiga %s%s, Kickstart %u.%u, screen %dx%d, sound %s, chip %lu KB free, "
             "fast %lu KB free; options:%s", cpu, a & AFF_FPU40 ? "" : " (no FPU)",
             SysBase->LibNode.lib_Version, SysBase->SoftVer, disp_w, disp_h,
             paula ? "Paula" : ahi_ctrl ? "AHI" : "none", (unsigned long)AvailMem(MEMF_CHIP) >> 10,
             (unsigned long)AvailMem(MEMF_FAST) >> 10, run_opts[0] ? run_opts : " none");
    if (bugreport_write(info, shot_bmp, ticks128()))
        warp_report();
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
    {
        int i;
        for (i = 1; i < argc; i++)
            if (strlen(run_opts) + strlen(argv[i]) + 2 < sizeof run_opts) {
                strcat(run_opts, " ");
                strcat(run_opts, argv[i]);
            }
    }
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

    log_file = opt(argc, argv, "LOG");
    if ((v = opt(argc, argv, "KEYS"))) {       /* the launcher: 7 hex key codes */
        int i;
        for (i = 0; i < 7 && *v; i++) {
            unsigned long c = strtoul(v, (char **)&v, 16);
            if (c < 0x68)
                kmap[i] = (uint8_t)c;
            if (*v == ',')
                v++;
        }
    }
    if ((v = opt(argc, argv, "MOUSEBTN"))) {   /* the launcher: buttons of 1, 2, pause */
        int i;
        for (i = 0; i < 3 && *v; i++) {
            unsigned long b = strtoul(v, (char **)&v, 10);
            if (b <= 3)
                mmap[i] = (uint8_t)b;
            if (*v == ',')
                v++;
        }
    }
    if ((v = opt(argc, argv, "PORT2")))
        port2_joy = !strcmp(v, "JOY") || !strcmp(v, "joy");
    if ((v = opt(argc, argv, "DATA")))
        dir = v;
    if ((v = opt(argc, argv, "DEMO")))
        seg = atoi(v);
    else if (!opt(argc, argv, "NEW") && !opt(argc, argv, "LOAD") && !opt(argc, argv, "LOADSTATE"))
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
    report_server = opt(argc, argv, "REPORTSERVER");
    if ((opt(argc, argv, "LOAD") || opt(argc, argv, "LOADSTATE")) && new_land < 0)
        new_land = 0;
    stats = flag(argc, argv, "STATS");
    if ((v = opt(argc, argv, "SCREEN"))) {     /* a bigger land view, 1:1 */
        if (!strcmp(v, "320x240") || !strcmp(v, "320X240")) {
            g_view_w = 320;
            g_view_h = 240;
        } else if (!strcmp(v, "640x480") || !strcmp(v, "640X480")) {
            g_view_w = 640;
            g_view_h = 480;
        } else {
            err("SCREEN=320x240 or SCREEN=640x480\n");
            return 20;
        }
    }
    direct = !flag(argc, argv, "NODIRECT");
    if ((v = opt(argc, argv, "MUSIC")))
        music_dir = v;
    if (!shot && !flag(argc, argv, "NOSOUND")) {
        v = opt(argc, argv, "SOUND");
        if (v && (!strcmp(v, "PAULA") || !strcmp(v, "paula")))
            paula_open(!flag(argc, argv, "NOMUSIC"));
        else
            sound_open(!flag(argc, argv, "NOMUSIC"));
    }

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
        if (LowLevelBase && port2_joy)
            port2_set = SetJoyPortAttrs(1, SJA_Type, SJA_TYPE_JOYSTK, TAG_END) != 0;
        options_load();
        title_back();
    } else if (new_land >= 0) {
        const char *sv = opt(argc, argv, "SEED"), *pv = opt(argc, argv, "PLACE");
        uint32_t seed = sv ? (uint32_t)strtoul(sv, NULL, 0) : (uint32_t)ticks128() ^ last_lo;
        LowLevelBase = OpenLibrary("lowlevel.library", 40);
        if (LowLevelBase && port2_joy)
            port2_set = SetJoyPortAttrs(1, SJA_Type, SJA_TYPE_JOYSTK, TAG_END) != 0;
        if (newgame_start(new_land, seed, pv ? atoi(pv) : -1)) {
            err("land %d cannot be made yet\n", new_land);
            return 20;
        }
        if ((v = opt(argc, argv, "LOAD")) && !savegame_read(atoi(v))) {
            err("no saved game in slot %s of %s\n", v, g_save_dir);
            return 20;
        }
        if ((v = opt(argc, argv, "LOADSTATE")) && !bugreport_load(v)) {
            err("no game state in %s\n", v);
            return 20;
        }
        if (flag(argc, argv, "NOLOSE"))     /* test: g_state bit 26, no game over for the village */
            g.flags |= 0x04000000u;
        palcycle_start(g.land, g.season, ticks128());
        pal_valid = 0;
        if (flag(argc, argv, "MAP") && !opt(argc, argv, "LOAD") && !opt(argc, argv, "LOADSTATE"))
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
    if ((v = opt(argc, argv, "BENCH"))) {
        bench(atol(v));
        return 0;
    }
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
                case SELECTDOWN: mouse_phys |= 1; break;
                case SELECTUP: mouse_phys &= ~1u; break;
                case MENUDOWN: mouse_phys |= 2; break;
                case MENUUP: mouse_phys &= ~2u; break;
                case MIDDLEDOWN: mouse_phys |= 4; break;
                case MIDDLEUP: mouse_phys &= ~4u; break;
                default: break;
                }
                mouse_b = 0;                /* MOUSEBTN= */
                if (mmap[0] && (mouse_phys & 1u << (mmap[0] - 1)))
                    mouse_b |= MOUSE_B1;
                if (mmap[1] && (mouse_phys & 1u << (mmap[1] - 1)))
                    mouse_b |= MOUSE_B2;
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
            case 0x19:                                           /* P: test freeze (DEMO=) */
                if (new_land < 0 && flow < 0) { paused = !paused; next_tick = ticks128(); }
                break;
            case 0x51: if (new_land >= 0 || flow == FL_GAME) step_open_load(); break;    /* F2 */
            case 0x52: if (new_land >= 0 || flow == FL_GAME) step_open_options(); break; /* F3 */
            case 0x59: bug_report(); render(); show_frame(); next_tick = ticks128(); break; /* F10 */
            case 0x12:                                           /* E */
                if (new_land >= 0 && (g.flags & 0x40))
                    wr_le16(g.raw_extra, 0);
                break;
            case 0x22:                                           /* D (DEMO=) */
                if (new_land >= 0 || flow >= 0)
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
        pa_poll();
        if (!paused && g_video) {
            if (video_update(now, input_word()))
                n = 1;
            if (n || !g_video)
                render();
            next_tick = now;
            mus_video_poll();
            if (paula) pa_video_poll();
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
        if (paula) pa_video_poll();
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
