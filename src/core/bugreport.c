/* Bug report (F10, an addition of the port, not in the original).

   A new drawer bugNNN in the save directory (the first number without one) gets:
     bugNNN.txt         release, machine and options (from the platform), land, year,
                        season, money, life, step, what is on the screen; room for the
                        player's description
     bugNNN-screen.bmp  the frame with the game's palette (written by the platform)
     bugNNN.bin         the state of the land at that step (LZHUF packed, byte order
                        fixed, so a report of the Amiga loads on the PC): magic, format,
                        release, the state block, the extra block, the random seed, and
                        every object of the pool with its index and list links. Loaded
                        (PC -loadstate FILE, Amiga LOADSTATE=FILE) it goes on from that step
                        like a demo snapshot of the original: the land, the money, the
                        objects and the random numbers as they were; an open menu, message
                        box or pause is not kept, the step counters start at 0.
   A saved game of the original is not used: it holds only the state block and starts the
   next placement phase (made in the middle of a season it loses the houses).
   The saved games screen lists only the sg*.* files of the save directory, so these stay
   out of it. */
#include "bugreport.h"
#include "game.h"
#include "hud.h"
#include "le.h"
#include "assets.h"
#include "object.h"
#include "savegame.h"
#include "rnd.h"
#include "ambient.h"
#include "anim.h"
#include "hud.h"
#include "../data/lzhuf.h"
#include <stdlib.h>
#include "step.h"
#include "sys.h"
#include "title.h"
#include "video.h"
#include "tax.h"
#include "shop.h"
#include "segue.h"
#include "season.h"
#include "msgbox.h"
#include "pause.h"
#include "version.h"
#include "../data/exe.h"
#include <stdio.h>
#include <string.h>

#define LAND_NAMES 0x605F8u     /* char * per land */
#define MSG_TICKS  (3 * 128)    /* the note stays 3 s */
#define BIN_MAGIC  "HORDEBUG"
#define BIN_FORMAT 1
#define OBJ_REC    (2 + OBJ_RAW + 1 + 2 + 2 + 8 + 1 + 1 + 1 + 4 + 12 + 20 + 4 * OBJ_PARTS + 4 + 1)

char g_bug_dir[260], g_bug_name[16];
static char note[48];
static unsigned note_until;
static int note_on;

static const char *land_name(unsigned land)
{
    const uint8_t *p = land < 5 ? exe_data(LAND_NAMES + 4 * land, 4) : 0;
    const char *s = p ? (const char *)exe_data(rd_le32(p), 1) : 0;
    return s ? s : "?";
}

static const char *screen_name(void)
{
    if (g_video) return "video";
    if (g_title) return "title screen (or the attract demo)";
    if (g_segue) return "map of the lands / story picture";
    if (g_tax) return "tax collector";
    if (g_shop) return "shop";
    if (g_saves) return "saved games";
    if (g_report) return "season report";
    if (g_paused) return "game paused";
    if (g_msgbox) return "message box";
    if (g.flags & 1) return "overview map";
    if (g.flags & 0x40) return "placement view";
    return "action view";
}

static int write_text(const char *path, const char *name, const char *info)
{
    static const char *const seasons[4] = { "spring", "summer", "fall", "winter" };
    FILE *f = fopen(path, "w");
    int i, used = 0, ok;
    if (!f)
        return 0;
    for (i = 0; i < OBJ_MAX; i++)
        used += g_obj[i].used != 0;
    fprintf(f, "The Horde %s (%s) - bug report %s\n\n", HORDE_VERSION, HORDE_DATE, name);
    fprintf(f, "What happened (please write it here):\n\n\n\n");
    fprintf(f, "Machine and options: %s\n", info ? info : "?");
    fprintf(f, "Screen: %s\n", screen_name());
    if (g.season == 0xFFFF)
        fprintf(f, "Land: %u %s, castle\n", g.land, land_name(g.land));
    else
        fprintf(f, "Land: %u %s, year %u, %s\n", g.land, land_name(g.land), (g.season >> 2) + 1u,
                seasons[g.season & 3]);
    fprintf(f, "Money: %lu\n", (unsigned long)g.money);
    if (g_chauncey >= 0 && g_obj[g_chauncey].used)
        fprintf(f, "Chauncey: life %u, at %d,%d\n", (unsigned)(uint16_t)g_obj[g_chauncey].life,
                g_obj[g_chauncey].x, g_obj[g_chauncey].y / 2);
    fprintf(f, "Objects: %d\n", used);
    fprintf(f, "Step %lu, clock %u, flags %08lx, camera %d,%d, view %dx%d\n", g_step, g_clock,
            (unsigned long)g.flags, g.cam_x, g.cam_y, g_view_w, g_view_h);
    fprintf(f, "\nFiles: %s.txt (this text), %s-screen.bmp (the screen), %s.bin (the state\n"
               "of the land at this step: PC -loadstate FILE, Amiga LOADSTATE=FILE).\n",
            name, name, name);
    ok = !ferror(f);
    if (fclose(f))
        ok = 0;
    return ok;
}

static uint8_t *put16(uint8_t *p, uint16_t v) { wr_le16(p, v); return p + 2; }
static uint8_t *put32(uint8_t *p, uint32_t v) { wr_le32(p, v); return p + 4; }

/* the state of the land: see the top of the file */
static int write_state(const char *path)
{
    uint32_t size = 8 + 2 + 8 + 4 + STATE_SIZE + EXTRA_SIZE + 4 + STEP_STORE + 8 + MAPA_W * MAPA_H + 2 * 4 + (uint32_t)OBJ_MAX * OBJ_REC, n = 0;
    uint8_t *b = (uint8_t *)malloc(size), *p, *packed;
    FILE *f;
    int k, i, cnt = 0, ok;
    if (!b)
        return 0;
    memset(b, 0, size);
    memcpy(b, BIN_MAGIC, 8);
    p = put16(b + 8, BIN_FORMAT);
    strncpy((char *)p, HORDE_VERSION, 8);
    p += 8;
    p = put32(p, 0xFFFFFFFFu);              /* as a demo snapshot: game_load_snapshot_state */
    game_store_state(p);
    p += STATE_SIZE;
    memcpy(p, g.raw_extra, EXTRA_SIZE);
    wr_le16(p + 0x54, (uint16_t)g.cam_x);   /* the camera of the extra block */
    wr_le16(p + 0x56, (uint16_t)g.cam_y);
    p += EXTRA_SIZE;
    p = put32(p, g_rnd_seed);
    step_store(p);
    p += STEP_STORE;
    p = put32(p, g_bird_last);
    p = put32(p, g_anim_hflags);
    memcpy(p, g.variant, MAPA_W * MAPA_H);  /* the game changes tiles after the map seed */
    p += MAPA_W * MAPA_H;
    for (k = 0; k < OBJ_MAX; k++)
        cnt += g_obj[k].used != 0;
    p = put16(p, (uint16_t)cnt);
    p = put16(p, (uint16_t)g_obj_head);
    p = put16(p, (uint16_t)g_obj_tail);
    p = put16(p, (uint16_t)g_chauncey);
    for (k = 0; k < OBJ_MAX; k++) {
        const Obj *o = &g_obj[k];
        if (!o->used)
            continue;
        p = put16(p, (uint16_t)k);
        memcpy(p, o->raw, OBJ_RAW);
        p += OBJ_RAW;
        *p++ = o->raw_len;
        p = put16(p, o->flags);
        p = put16(p, (uint16_t)o->life);
        *p++ = o->think; *p++ = o->after; *p++ = o->death; *p++ = o->coll;
        *p++ = (uint8_t)o->rate_acc; *p++ = o->rate; *p++ = o->period_cnt; *p++ = o->period;
        *p++ = o->kind; *p++ = o->height; *p++ = o->nparts;
        p = put32(p, o->shape);
        p = put16(p, (uint16_t)o->px); p = put16(p, (uint16_t)o->py); p = put16(p, (uint16_t)o->pz);
        p = put16(p, (uint16_t)o->x); p = put16(p, (uint16_t)o->y); p = put16(p, (uint16_t)o->z);
        memcpy(p, o->vel, 20);
        p += 20;
        for (i = 0; i < OBJ_PARTS; i++)
            p = put32(p, o->part[i]);
        p = put16(p, (uint16_t)o->up);
        p = put16(p, (uint16_t)o->down);
        *p++ = o->used;
    }
    packed = lzhuf_encode(b, (uint32_t)(p - b), &n);
    free(b);
    if (!packed)
        return 0;
    f = fopen(path, "wb");
    ok = f && fwrite(packed, 1, n, f) == n;
    if (f && fclose(f))
        ok = 0;
    free(packed);
    return ok;
}

static uint16_t get16(const uint8_t **p) { uint16_t v = rd_le16(*p); *p += 2; return v; }
static uint32_t get32(const uint8_t **p) { uint32_t v = rd_le32(*p); *p += 4; return v; }

int bugreport_load(const char *path)
{
    uint8_t *packed, *b;
    const uint8_t *p, *end;
    uint32_t n, size = 0;
    long len, used;
    int cnt, j, i, head, tail, ch, bad = 0;
    uint8_t stepbuf[STEP_STORE];
    uint32_t bird, hflags;
    static uint8_t variant[MAPA_H][MAPA_W];
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    packed = len > 8 ? (uint8_t *)malloc((size_t)len) : 0;
    n = packed ? (uint32_t)fread(packed, 1, (size_t)len, f) : 0;
    fclose(f);
    b = n == (uint32_t)len ? lzhuf_decode(packed, n, &size) : 0;
    free(packed);
    if (!b || size < 18 + 4 + STATE_SIZE + EXTRA_SIZE + 4 + STEP_STORE + 8 + MAPA_W * MAPA_H + 8 || memcmp(b, BIN_MAGIC, 8) ||
        rd_le16(b + 8) != BIN_FORMAT) {
        free(b);
        return 0;
    }
    end = b + size;
    p = b + 18;
    used = game_load_snapshot_state(p, (long)(end - p));
    if (used < 0) {
        free(b);
        return 0;
    }
    p += used;
    memcpy(stepbuf, p, STEP_STORE);
    p += STEP_STORE;
    bird = get32(&p);
    hflags = get32(&p);
    memcpy(variant, p, MAPA_W * MAPA_H);
    p += MAPA_W * MAPA_H;
    cnt = get16(&p);
    head = (int16_t)get16(&p);
    tail = (int16_t)get16(&p);
    ch = (int16_t)get16(&p);
    objects_clear();
    for (j = 0; j < cnt && !bad; j++) {
        Obj *o;
        int k;
        if (end - p < OBJ_REC) {
            bad = 1;
            break;
        }
        k = get16(&p);
        if (k >= OBJ_MAX) {
            bad = 1;
            break;
        }
        o = &g_obj[k];
        memcpy(o->raw, p, OBJ_RAW);
        p += OBJ_RAW;
        o->raw_len = *p++;
        o->flags = get16(&p);
        o->life = (int16_t)get16(&p);
        o->think = *p++; o->after = *p++; o->death = *p++; o->coll = *p++;
        o->rate_acc = (int8_t)*p++; o->rate = *p++; o->period_cnt = *p++; o->period = *p++;
        o->kind = *p++; o->height = *p++; o->nparts = *p++;
        o->shape = get32(&p);
        o->px = (int16_t)get16(&p); o->py = (int16_t)get16(&p); o->pz = (int16_t)get16(&p);
        o->x = (int16_t)get16(&p); o->y = (int16_t)get16(&p); o->z = (int16_t)get16(&p);
        memcpy(o->vel, p, 20);
        p += 20;
        for (i = 0; i < OBJ_PARTS; i++)
            o->part[i] = get32(&p);
        o->up = (int16_t)get16(&p);
        o->down = (int16_t)get16(&p);
        o->used = *p++;
    }
    free(b);
    if (bad) {
        objects_clear();
        return 0;
    }
    g_obj_head = head;
    g_obj_tail = tail;
    g_chauncey = ch;
    /* the screens and boxes of the game running before (its start message) close */
    msg_clear();
    g_msgbox = 0;
    g_segue = 0;
    g_saves = 0;
    g_saves_from_shop = 0;
    g_shop = 0;
    g_tax = 0;
    g_title = 0;
    /* as a demo segment is started (host show_segment) */
    game_make_variants();
    memcpy(g.variant, variant, MAPA_W * MAPA_H);
    rnd_seed(g.rnd_seed);
    /* the edge bytes stay as saved: the game updates them cell by cell, and a rebuild of
       the whole map can differ from that */
    step_reset();
    step_take(stepbuf);
    g_bird_last = bird;
    hud_update();
    if (assets_load_land(g.land) || anim_register_land(g.land, hflags))
        return 0;
    return 1;
}

int bugreport_write(const char *info, int (*shot)(const char *path), unsigned now)
{
    char dir[260], name[16], file[300];
    int n, ok = 1;
    for (n = 1; n < 1000; n++) {
        snprintf(name, sizeof name, "bug%03d", n);
        savegame_path(dir, sizeof dir, name);
        if (sys_make_dir(dir))
            break;
    }
    if (n == 1000) {
        snprintf(note, sizeof note, "Bug report not saved");
        note_until = now + MSG_TICKS;
        note_on = 1;
        return 0;
    }
    snprintf(g_bug_dir, sizeof g_bug_dir, "%s", dir);
    snprintf(g_bug_name, sizeof g_bug_name, "%s", name);
    snprintf(file, sizeof file, "%s/%s.txt", dir, name);
    ok &= write_text(file, name, info);
    snprintf(file, sizeof file, "%s/%s-screen.bmp", dir, name);
    if (shot)
        ok &= shot(file) == 0;
    snprintf(file, sizeof file, "%s/%s.bin", dir, name);
    ok &= write_state(file);
    snprintf(note, sizeof note, ok ? "Bug report saved: %s" : "Bug report %s incomplete", name);
    note_until = now + MSG_TICKS;
    note_on = 1;
    return ok ? n : 0;
}

void bugreport_note(Surface *s, unsigned now)
{
    const uint8_t *font;
    int i, best = 0, bv = -1, x0, y0, x, y, w = 200;
    if (!note_on)
        return;
    if ((int)(now - note_until) >= 0) {
        note_on = 0;
        return;
    }
    font = pkg_asset(&ga.pkg, 0x2000C01u, 0);
    if (!font)
        return;
    for (i = 1; i < 256; i++) {             /* the brightest colour of the palette */
        int v = ga.palette[i][0] + ga.palette[i][1] + ga.palette[i][2];
        if (v > bv) {
            bv = v;
            best = i;
        }
    }
    x0 = (s->w - w) / 2;
    y0 = 4;
    for (y = y0; y < y0 + 12 && y < s->h; y++)  /* colour 0 = black in every palette */
        for (x = x0 < 0 ? 0 : x0; x < x0 + w && x < s->w; x++)
            s->pix[y * s->pitch + x] = 0;
    hud_text(s, font, s->w / 2, y0 + 9, note, 1, best);
}
