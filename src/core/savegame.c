/* Saved games (0x2A340 save, 0x2A3FC load) and their screen (0x2ADDC, input mode 0x2A740).
   docs/ENGINE.md, "Saved games".

   A saved game is the 0x2B82-byte state block packed as an LZHUF stream, with the edge
   bytes of the map cleared (0x1BE54; they are rebuilt on loading). Its name says what it
   holds: "sg" + slot digit + money (5 digits) + "." + year digit ('X' at the castle) +
   land digit, e.g. sg300128.10. Ten slots. */
#include "sound.h"
#include "savegame.h"
#include "sys.h"
#include "game.h"
#include "assets.h"
#include "anim.h"
#include "campaign.h"
#include "hud.h"
#include "object.h"
#include "step.h"
#include "le.h"
#include "../data/exe.h"
#include "../data/lzhuf.h"
#include "mouse.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAVE_SET   0x6C0DB01u   /* 0 scroll, 1 "Load Game", 2 "Save Game", 3-12 slot numbers,
                                   13-22 the same lit */
#define SAVE_FONT  0x6C0DC01u
#define SAVE_PALS  0x6C02803u   /* blob 0 black, blob 1 the screen's colours */
#define LAND_NAMES 0x605F8u     /* char * per land */

#define COL_SLOT   0x54         /* 0x2A62C: 0x8254 normal, 0x6A5D lit, 0x4B14 being replaced */
#define COL_LIT    0x5D
#define COL_GONE   0x14

#define SLOTS      10
#define MAX_FILES  64

char g_save_dir[200] = "";
int g_saves;

static char files[MAX_FILES][SYS_NAME];
static int nfiles;
static int mode_save, cur, result, gone_slot = -1;
static unsigned deadline;
static uint32_t prev_word;
static uint8_t saved_pal[256][3];

void savegame_path(char *out, size_t n, const char *name)
{
    size_t l = strlen(g_save_dir);
    if (l == 0 || g_save_dir[l - 1] == ':' || g_save_dir[l - 1] == '/' || g_save_dir[l - 1] == '\\')
        snprintf(out, n, "%s%s", g_save_dir, name);
    else
        snprintf(out, n, "%s/%s", g_save_dir, name);
}

static int is_save_name(const char *s)
{
    return strlen(s) == 11 && (s[0] == 's' || s[0] == 'S') && (s[1] == 'g' || s[1] == 'G') &&
           s[2] >= '0' && s[2] <= '9' && s[8] == '.';
}

static void rescan(void)
{
    char names[MAX_FILES][SYS_NAME];
    int n = sys_list_dir(g_save_dir, names, MAX_FILES), i;
    nfiles = 0;
    for (i = 0; i < n; i++)
        if (is_save_name(names[i]))
            memcpy(files[nfiles++], names[i], SYS_NAME);
}

/* 0x2A4A0: the file of a slot, or 0 */
static const char *slot_file(int slot)
{
    int i;
    for (i = 0; i < nfiles; i++)
        if (files[i][2] - '0' == slot)
            return files[i];
    return 0;
}

static const char *land_name(unsigned land)
{
    const uint8_t *p = exe_data(LAND_NAMES + 4 * land, 4);
    const char *s = p ? (const char *)exe_data(rd_le32(p), 1) : 0;
    return s ? s : "?";
}

/* "Shimto, Year 2, $128" or "Shimto, Castle, $128" from the name */
static void describe(const char *name, char *out, size_t n)
{
    char money[6];
    const char *m;
    unsigned land = (unsigned)(name[10] - '0');
    memcpy(money, name + 3, 5);
    money[5] = 0;
    for (m = money; *m == '0'; m++)
        ;
    if (name[9] == 'X' || name[9] == 'x')
        snprintf(out, n, "%s, Castle, $%lu", land_name(land), strtoul(m, 0, 10));
    else
        snprintf(out, n, "%s, Year %d, $%lu", land_name(land), name[9] - '0' + 1, strtoul(m, 0, 10));
}

static void make_name(int slot, char *out)
{
    uint32_t m = g.money;
    int i;
    out[0] = 's';
    out[1] = 'g';
    out[2] = (char)('0' + slot);
    for (i = 7; i > 2; i--) {
        out[i] = (char)('0' + m % 10);
        m /= 10;
    }
    out[8] = '.';
    out[9] = g.season == 0xFFFF ? 'X' : (char)('0' + (g.season >> 2));
    out[10] = (char)('0' + g.land);
    out[11] = 0;
}

int savegame_write(int slot)
{
    uint8_t *s = (uint8_t *)malloc(STATE_SIZE), *packed;
    uint32_t n = 0;
    char name[SYS_NAME], path[260];
    FILE *f;
    int r, ok;
    if (!s)
        return 0;
    game_store_state(s);
    /* 0x1BE54: every second byte from the map's first edge byte up to 0x6ACD6 goes: the
       edge bytes and, past the map, the odd bytes of the first 0xA8 occupancy bytes */
    for (r = 0x17; r < 0x6ACD6 - 0x68F38; r += 2)
        s[r] = 0;
    packed = lzhuf_encode(s, STATE_SIZE, &n);
    free(s);
    if (!packed)
        return 0;
    rescan();
    for (r = 0; r < nfiles; r++)             /* the slot's old files go first */
        if (files[r][2] - '0' == slot) {
            savegame_path(path, sizeof path, files[r]);
            remove(path);
        }
    make_name(slot, name);
    savegame_path(path, sizeof path, name);
    f = fopen(path, "wb");
    ok = f && fwrite(packed, 1, n, f) == n;
    if (f && fclose(f))
        ok = 0;
    if (!ok)
        remove(path);
    free(packed);
    rescan();
    return ok;
}

/* 0x2A3FC + the end of 0x2ADDC: the state block, then the land from it (0x28900(0):
   land graphics, variants from the map seed, edges; 0x2E9A8: the placement view) */
int savegame_read(int slot)
{
    char path[260];
    const char *name;
    uint8_t *packed, *s;
    uint32_t n, size = 0;
    long len;
    FILE *f;
    rescan();
    name = slot_file(slot);
    if (!name)
        return 0;
    savegame_path(path, sizeof path, name);
    f = fopen(path, "rb");
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    packed = len > 4 ? (uint8_t *)malloc((size_t)len) : 0;
    n = packed ? (uint32_t)fread(packed, 1, (size_t)len, f) : 0;
    fclose(f);
    s = n == (uint32_t)len ? lzhuf_decode(packed, n, &size) : 0;
    free(packed);
    if (!s || size < STATE_SIZE) {
        free(s);
        return 0;
    }
    objects_clear();
    game_take_state(s);
    free(s);
    if (g.season == 0xFFFF) {
        if (assets_load_land(g.land) || anim_register_land(g.land, 0))
            return 0;
        step_begin_land();
        campaign_next_land();
        return 1;
    }
    if (assets_load_land(g.land) || anim_register_land(g.land, 0))
        return 0;
    game_make_variants();
    game_compute_edges();
    wr_le16(g.raw_extra + 0, 0x960);
    g.flags |= 0x40;
    step_begin_land();
    phase_begin();
    anim_register_land(g.land, g.raw_extra[0x5A]);
    hud_update();
    return 1;
}

int savegame_slot_used(int slot)
{
    rescan();
    return slot_file(slot) != 0;
}

/* ---- the screen ---- */

int g_saves_from_shop;

void saves_open(int save)
{
    g_saves_from_shop = save;
    const uint8_t *l = pkg_asset(&ga.pkg, SAVE_PALS, 0), *b = l ? pkg_blob(l, 1, 0) : 0;
    memcpy(saved_pal, ga.palette, sizeof saved_pal);
    if (b)
        assets_set_palette(b);
    rescan();
    mode_save = save;
    cur = 0;
    result = 0;
    gone_slot = -1;
    deadline = 0;
    prev_word = 0xFFFFFFFFu;
    g_saves = 1;
}

static int close_screen(int r)
{
    memcpy(ga.palette, saved_pal, sizeof saved_pal);
    result = r;
    g_saves = 0;
    return 1;
}

int saves_result(void) { return result; }

/* 0x2A740 with the mouse: the slot whose number (widened by 154 pixels for the text,
   one line lower) is under the pointer is lit; outside every slot none is (-1) */
static int slot_under_pointer(void)
{
    const uint8_t *set = pkg_asset(&ga.pkg, SAVE_SET, 0);
    int px = rd_les16(g.raw_extra + 0x48), py = rd_les16(g.raw_extra + 0x4A), i;
    Frame f;
    for (i = 0; set && i < SLOTS; i++) {
        int x, y;
        if (sprite_frame(set, 3 + i, &f))
            continue;
        x = -f.x;
        y = -f.y;
        if (x <= px && y <= py && px < x + f.w + 0x9A && py < y + f.h + 1)
            return i;
    }
    return -1;
}

int saves_input(uint32_t w)
{
    uint32_t pw = prev_word;
    int dy, mouse = g.raw_extra[0x58], was_mouse = g.raw_extra[0x59];
    prev_word = w;
    if (deadline) {                         /* 0x80 ticks after saving */
        if ((int)(g_clock - deadline) >= 0)
            return close_screen(1);
        return 0;
    }
    if (mouse) {
        int c = slot_under_pointer();
        if (c != cur)
            snd_ui(0);                      /* 0x2AB74 */
        cur = c;
    }
    if ((w & 0x900000u) && !(pw & 0x900000u))   /* button 2 or Esc: back */
        return close_screen(0);
    if ((w & 0x80000u) && !(pw & 0x80000u) && cur >= 0) {
        if (mode_save) {
            snd_ui(1);                      /* 0x2AC57 */
            gone_slot = slot_file(cur) ? cur : -1;
            savegame_write(cur);            /* a failed file is removed (0x2ACE7) */
            gone_slot = -1;
            deadline = g_clock + 0x80;
            return 0;
        }
        if (!slot_file(cur))
            return 0;
        snd_ui(1);                          /* 0x2AC2C */
        memcpy(ga.palette, saved_pal, sizeof saved_pal);
        g_saves = 0;
        result = savegame_read(cur) ? 2 : 0;
        return 1;
    }
    if (mouse)
        return 0;
    dy = (int8_t)(w >> 8 & 0xFF);
    if (dy && (was_mouse || (uint8_t)dy == (uint8_t)(pw >> 8 & 0xFF)))
        dy = 0;
    if (dy && cur >= 0 && cur + dy >= 0 && cur + dy < SLOTS) {
        cur += dy;
        snd_ui(0);                          /* 0x2ADCC */
    }
    return 0;
}

static void frame_at(Surface *s, const uint8_t *set, int n, int x, int y, Frame *out)
{
    Frame f;
    if (set && sprite_frame(set, n, &f) == 0) {
        sprite_draw(s, &f, x, y);
        if (out)
            *out = f;
    }
}

void saves_draw(Surface *s)
{
    const uint8_t *set = pkg_asset(&ga.pkg, SAVE_SET, 0);
    const uint8_t *font = pkg_asset(&ga.pkg, SAVE_FONT, 0);
    char text[48];
    int i;
    if (!g_saves)
        return;
    memset(s->pix, 0, (size_t)s->pitch * (size_t)s->h);
    frame_at(s, set, 0, 0, 0, 0);
    frame_at(s, set, mode_save ? 2 : 1, 0, 0, 0);
    for (i = 0; i < SLOTS; i++) {
        Frame f;
        const char *name = slot_file(i);
        f.w = 0;
        frame_at(s, set, (i == cur ? 13 : 3) + i, 0, 0, &f);
        if (!name || !font || !f.w)
            continue;
        describe(name, text, sizeof text);
        hud_text(s, font, -f.x + f.w + 4, -f.y + f.h - 2, text, 0,
                 i == gone_slot ? COL_GONE : i == cur ? COL_LIT : COL_SLOT);
    }
    mouse_cursor_draw(s);
}
