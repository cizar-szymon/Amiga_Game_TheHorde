/* AmiHorde launcher: the settings window on the Workbench (GadTools), copied from the
   Alien vs Predator (Jaguar) launcher and fitted to The Horde.
   Tabs "Game" (picture size, sound, videos) and "Controls" (a key and a mouse button for
   each action; port 2 as a CD32 pad or a two-button joystick, its buttons shown; lamps
   light when a key or the stick is pressed). "Play" saves the settings (PROGDIR:Horde.prefs), starts PROGDIR:HordeGame
   with them (KEYS=, MOUSEBTN=, SCALE= / SCREEN=, SOUND=PAULA, NOSOUND, NOVIDEO, NOMOUSE, PORT2=JOY) and
   quits.
   The window fits a 640x480 Workbench with an 8 point font; when it does not fit, it gets
   scrollers in its border, a size gadget and mouse wheel scrolling (GadTools does not move
   gadgets, so they are made again for every scroll position).
   Polish texts without diacritics (Workbench fonts), by the language of the system.
   Test switches (ENV:): HordeLaunchPage=1 opens on "Controls", HordeLaunchScroll forces
   the scrollers, HordeAutoPlay plays at once, HordeLaunchGame=name another game program,
   HordeLaunchExtra=options added to the game's command line. */
#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>
#include <intuition/icclass.h>
#include <graphics/regions.h>
#include <libraries/gadtools.h>
#include <libraries/locale.h>
#include <graphics/text.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <dos/var.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <proto/dos.h>
#include <proto/locale.h>
#include <libraries/lowlevel.h>
#include <proto/lowlevel.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "../../core/version.h"

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase       *GfxBase = NULL;
struct Library       *GadToolsBase = NULL;
struct LocaleBase    *LocaleBase = NULL;
struct Library       *LowLevelBase = NULL;
struct Library       *LayersBase = NULL;

static const char vers[] __attribute__((used)) = "$VER: Horde " HORDE_VERSION " (" HORDE_DATE ")";

/* ------------------------------------------------------------------ texts */
enum { T_TITLE, T_GAME, T_SCREEN, T_SOUND, T_VIDEO, T_CONTROL, T_MOUSE, T_KEYB, T_MOUSECOL,
       T_JOYCOL, T_CHANGE, T_PLAY, T_SAVE, T_QUIT, T_DEFAULT, T_PRESS, T_NOGAME, T_NODATA,
       T_MOVE, T_NOTE1, T_NOTE2, T_NOTE3, T_NOTE4, T_COUNT };
static const char *txt_pl[T_COUNT] = {
    "The Horde " HORDE_VERSION " - ustawienia", "Gra", "Obraz:", "Dzwiek:", "Filmy:",
    "Sterowanie", "Mysz:", "Klawiatura USB", "Mysz", "Joystick / pad CD32", "Zmien",
    "Graj", "Zapisz", "Wyjdz", "Domyslne", "Nacisnij klawisz...",
    "Nie mozna uruchomic gry (%s).",
    "Brak plikow gry.\nSkopiuj z plyty PC HORDE.EXE, HORDE.PKG i filmy\ndo szuflady data - patrz doc/Install.txt.",
    "Ruch myszy",
    "Do gry z klawiatury potrzebna klawiatura USB.",
    "Joystick / pad CD32 w porcie 2 dziala zawsze.",
    "F1 pauza, F2 zapisane gry, F3 opcje, Esc powrot do tytulu.",
    "Muzyka, dzwiek, wielkosc filmow, szczegoly: opcje w grze (F3).",
};
static const char *txt_en[T_COUNT] = {
    "The Horde " HORDE_VERSION " - settings", "Game", "Picture:", "Sound:", "Videos:",
    "Controls", "Mouse:", "USB keyboard", "Mouse", "Joystick / CD32 pad", "Change",
    "Play", "Save", "Quit", "Default", "Press a key...",
    "Cannot start the game (%s).",
    "The game's files are missing.\nCopy HORDE.EXE, HORDE.PKG and the videos from the PC CD\ninto the data drawer - see doc/Install.txt.",
    "Mouse motion",
    "Playing with the keyboard needs a USB keyboard.",
    "A joystick / CD32 pad in port 2 always works.",
    "F1 pause, F2 saved games, F3 options, Esc back to the title.",
    "Music, sound, video size, detail: the game's options (F3).",
};
static const char **T = txt_en;

/* actions: 0-3 directions, 4 button 1, 5 button 2, 6 pause (the game: main_amiga.c, kmap) */
#define NA 7
#define A_B1 4
#define A_PAUSE 6
static const char *act_pl[NA] = { "Gora", "Dol", "Lewo", "Prawo", "Przycisk 1 (miecz)",
    "Przycisk 2 (przedmioty)", "Pauza" };
static const char *act_en[NA] = { "Up", "Down", "Left", "Right", "Button 1 (sword)",
    "Button 2 (items)", "Pause" };
static const char **ACT = act_en;
/* port 2: [0] the CD32 pad (lowlevel.library senses it; its other buttons do nothing),
   [1] a two-button joystick (PORT2=JOY); the buttons are fixed */
static const char *joy_pl[2][NA] = {
    { "Krzyzak", "Krzyzak", "Krzyzak", "Krzyzak", "Czerwony", "Niebieski", "Play" },
    { "Drazek", "Drazek", "Drazek", "Drazek", "Fire 1", "Fire 2", "-" } };
static const char *joy_en[2][NA] = {
    { "D-pad", "D-pad", "D-pad", "D-pad", "Red", "Blue", "Play" },
    { "Stick", "Stick", "Stick", "Stick", "Fire 1", "Fire 2", "-" } };
static const char *(*JOY)[NA] = joy_en;
static STRPTR port_pl[] = { "Pad CD32", "Joystick", NULL };
static STRPTR port_en[] = { "CD32 pad", "Joystick", NULL };

/* picture: SCALE=2 (default), 1, SCREEN=320x240, 640x480 */
#define NSCR 4
static STRPTR scr_pl[] = { "640x400 (oryginal x2)", "320x200 (oryginal)",
    "320x240 (wiekszy widok)", "640x480 (wiekszy widok)", NULL };
static STRPTR scr_en[] = { "640x400 (original x2)", "320x200 (original)",
    "320x240 (bigger view)", "640x480 (bigger view)", NULL };
static const char *scr_opt[NSCR] = { "SCALE=2", "SCALE=1", "SCREEN=320x240", "SCREEN=640x480" };
static const char *scr_pref[NSCR] = { "640x400", "320x200", "320x240", "640x480" };
static STRPTR snd_pl[] = { "AHI", "Paula", "Bez dzwieku", NULL };
static STRPTR snd_en[] = { "AHI", "Paula", "No sound", NULL };
static STRPTR onoff_pl[] = { "Wlaczone", "Wylaczone", NULL };
static STRPTR onoff_en[] = { "On", "Off", NULL };
static STRPTR mon_pl[] = { "Wlaczona", "Wylaczona", NULL };
static STRPTR mon_en[] = { "On", "Off", NULL };
/* mouse buttons: 0 none, 1 left, 2 right, 3 middle */
static STRPTR mb_pl[] = { "-", "Lewy", "Prawy", "Srodkowy", NULL };
static STRPTR mb_en[] = { "-", "Left", "Right", "Middle", NULL };

/* arrows, Z, X, P (the key standard of the ports) */
static const UBYTE def_keys[NA] = { 0x4C, 0x4D, 0x4F, 0x4E, 0x31, 0x32, 0x19 };
static const UBYTE def_mb[3] = { 1, 2, 0 };

/* ---------------------------------------------------------------- settings */
static struct {
    int screen, sound, novideo, nomouse, joy;      /* sound: 0 AHI, 1 Paula, 2 none */
    UBYTE keys[NA];
    UBYTE mb[3];                                    /* actions 4..6 */
} P;

#define PREFS_FILE "PROGDIR:Horde.prefs"

static void prefs_default(void)
{
    P.screen = 0; P.sound = 0; P.novideo = 0; P.nomouse = 0; P.joy = 0;
    memcpy(P.keys, def_keys, NA);
    memcpy(P.mb, def_mb, 3);
}
static int key_reserved(UBYTE c)
{
    c &= 0x7F;      /* Esc, F1 (pause), F2, F3, F10 (bug report); nothing past the Amiga keys */
    return c == 0x45 || c == 0x50 || c == 0x51 || c == 0x52 || c == 0x59 || c >= 0x68;
}
static void prefs_load(void)
{
    FILE *f = fopen(PREFS_FILE, "r");
    char line[200];
    prefs_default();
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *v = strchr(line, '=');
        if (!v) continue;
        *v++ = 0;
        if (!strcmp(line, "SCREEN")) {
            for (int i = 0; i < NSCR; i++) if (!strncmp(v, scr_pref[i], strlen(scr_pref[i]))) P.screen = i;
        } else if (!strcmp(line, "SOUND")) P.sound = !strncmp(v, "OFF", 3) ? 2 : !strncmp(v, "PAULA", 5);
        else if (!strcmp(line, "VIDEO")) P.novideo = !strncmp(v, "OFF", 3);
        else if (!strcmp(line, "MOUSE")) P.nomouse = !strncmp(v, "OFF", 3);
        else if (!strcmp(line, "PORT2")) P.joy = !strncmp(v, "JOY", 3);
        else if (!strcmp(line, "KEYS")) {
            UBYTE k[NA];
            char *s = v;
            int a, ok = 1;
            memcpy(k, def_keys, NA);
            for (a = 0; a < NA; a++) {
                unsigned long c = strtoul(s, NULL, 16);
                if (key_reserved((UBYTE)c) || c > 0x7F) ok = 0;
                k[a] = (UBYTE)c;
                s = strchr(s, ',');
                if (!s) break;
                s++;
            }
            for (a = 0; a < NA && ok; a++)           /* every key once */
                for (int o = a + 1; o < NA; o++) if (k[a] == k[o]) ok = 0;
            if (ok) memcpy(P.keys, k, NA);
        } else if (!strcmp(line, "MOUSEBTN")) {
            char *s = v;
            for (int a = 0; a < 3; a++) {
                int b = atoi(s);
                if (b >= 0 && b <= 3) P.mb[a] = (UBYTE)b;
                s = strchr(s, ',');
                if (!s) break;
                s++;
            }
            for (int a = 0; a < 3; a++)               /* a button once */
                for (int o = a + 1; o < 3; o++) if (P.mb[a] && P.mb[a] == P.mb[o]) P.mb[o] = 0;
        }
    }
    fclose(f);
}
static void keys_str(char *b)
{
    for (int a = 0; a < NA; a++) b += sprintf(b, a ? ",%02X" : "%02X", P.keys[a]);
}
static void mb_str(char *b)
{
    sprintf(b, "%d,%d,%d", P.mb[0], P.mb[1], P.mb[2]);
}
static void prefs_save(void)
{
    char k[40], m[16];
    FILE *f = fopen(PREFS_FILE, "w");
    if (!f) return;
    keys_str(k); mb_str(m);
    fprintf(f, "SCREEN=%s\nSOUND=%s\nVIDEO=%s\nMOUSE=%s\nPORT2=%s\nKEYS=%s\nMOUSEBTN=%s\n",
            scr_pref[P.screen], P.sound == 2 ? "OFF" : P.sound ? "PAULA" : "AHI", P.novideo ? "OFF" : "ON",
            P.nomouse ? "OFF" : "ON", P.joy ? "JOY" : "PAD", k, m);
    fclose(f);
}

/* ------------------------------------------------------------- key names */
static const struct { UBYTE code; const char *name; } keynames[] = {
    {0x00,"`"},{0x01,"1"},{0x02,"2"},{0x03,"3"},{0x04,"4"},{0x05,"5"},{0x06,"6"},{0x07,"7"},{0x08,"8"},
    {0x09,"9"},{0x0A,"0"},{0x0B,"-"},{0x0C,"="},{0x0D,"\\"},{0x0F,"Num 0"},
    {0x10,"Q"},{0x11,"W"},{0x12,"E"},{0x13,"R"},{0x14,"T"},{0x15,"Y"},{0x16,"U"},{0x17,"I"},{0x18,"O"},
    {0x19,"P"},{0x1A,"["},{0x1B,"]"},{0x1D,"Num 1"},{0x1E,"Num 2"},{0x1F,"Num 3"},
    {0x20,"A"},{0x21,"S"},{0x22,"D"},{0x23,"F"},{0x24,"G"},{0x25,"H"},{0x26,"J"},{0x27,"K"},{0x28,"L"},
    {0x29,";"},{0x2A,"'"},{0x2D,"Num 4"},{0x2E,"Num 5"},{0x2F,"Num 6"},
    {0x31,"Z"},{0x32,"X"},{0x33,"C"},{0x34,"V"},{0x35,"B"},{0x36,"N"},{0x37,"M"},{0x38,","},{0x39,"."},
    {0x3A,"/"},{0x3C,"Num ."},{0x3D,"Num 7"},{0x3E,"Num 8"},{0x3F,"Num 9"},
    {0x40,"Spacja"},{0x41,"Backspace"},{0x42,"Tab"},{0x43,"Num Enter"},{0x44,"Return"},{0x46,"Del"},
    {0x4A,"Num -"},{0x4C,"Kursor gora"},{0x4D,"Kursor dol"},{0x4E,"Kursor prawo"},{0x4F,"Kursor lewo"},
    {0x53,"F4"},{0x54,"F5"},{0x55,"F6"},{0x56,"F7"},{0x57,"F8"},
    {0x58,"F9"},{0x59,"F10"},{0x5A,"Num ("},{0x5B,"Num )"},{0x5C,"Num /"},{0x5D,"Num *"},{0x5E,"Num +"},
    {0x5F,"Help"},
    {0x60,"Lewy Shift"},{0x61,"Prawy Shift"},{0x62,"Caps Lock"},{0x63,"Ctrl"},
    {0x64,"Lewy Alt"},{0x65,"Prawy Alt"},{0x66,"Lewa Amiga"},{0x67,"Prawa Amiga"},
};
static const char *keyname(UBYTE c, char *buf)
{
    c &= 0x7F;
    if (T == txt_en) {                             /* English names of a few keys */
        static const struct { UBYTE c; const char *n; } en[] = { {0x40,"Space"},{0x4C,"Cursor Up"},{0x4D,"Cursor Down"},
            {0x4E,"Cursor Right"},{0x4F,"Cursor Left"},{0x60,"Left Shift"},{0x61,"Right Shift"},{0x64,"Left Alt"},
            {0x65,"Right Alt"},{0x66,"Left Amiga"},{0x67,"Right Amiga"} };
        for (unsigned i = 0; i < sizeof en / sizeof en[0]; i++) if (en[i].c == c) return en[i].n;
    }
    for (unsigned i = 0; i < sizeof keynames / sizeof keynames[0]; i++)
        if (keynames[i].code == c) return keynames[i].name;
    sprintf(buf, "$%02X", c);
    return buf;
}

/* ------------------------------------------------------------------ window */
enum { G_SCREEN = 1, G_SOUND, G_VIDEO, G_MOUSE, G_PORT2, G_PLAY = 10, G_SAVE, G_QUIT, G_DEFAULT,
       G_CHGK = 100, G_MB = 200, G_VPROP = 900, G_HPROP, G_UP, G_DN, G_LF, G_RT };
static struct Screen *scr;
static APTR vi;
static struct Gadget *glist, *g_fk[NA], *g_mb[NA], *g_jt[NA];
static struct Window *win;
static int wait_a = -1;                             /* the field waiting for a key */
static char fbk[NA][24];
/* places in content coordinates (0,0 = top left of the window's inside before scrolling) */
static WORD row_y[NA], colk, colm, colj, sec_y[3], sec_h[3], hdr_y, fh;
static WORD FW, MW, JW, GW;                         /* key field, mouse cycle, joystick field, game cycles */
#define CW 56
static UBYTE lamp[NA], lamp_shown[NA], lamp_key[NA];

/* scrolling: content cw x ch, visible vw x vh from (ox, oy); bl / bt = left / top border */
static WORD cw, ch, ox, oy, bl, bt, vw, vh;
static int scrl;                                    /* the window has scrollers */
/* tabs: 0 = "Game", 1 = "Controls"; the gadgets of the hidden page do not exist */
static int page, bpg;                               /* page shown / page of the gadget made (-1 = both) */
static WORD tab_x[2], tab_w[2], tab_y, tab_h;
static int dry;                                     /* a measuring pass (no gadgets) */
static struct DrawInfo *dri;
static Object *im_up, *im_dn, *im_lf, *im_rt;
static struct Gadget *sg_v, *sg_h, *sg_up, *sg_dn, *sg_lf, *sg_rt;
static struct Region *creg, *creg_old;
/* the screen's font for the texts drawn in the window too (tabs, notes): tlen() measures
   with it and GadTools draws with it */
static struct TextFont *wfont;
#define WX(x) (bl + (x) - ox)
#define WY(y) (bt + (y) - oy)

static const char *fk_text(int a)
{
    if (wait_a == a) return T[T_PRESS];
    return keyname(P.keys[a], fbk[a]);
}
static void show_fields(void)
{
    for (int a = 0; a < NA; a++)                    /* a gadget out of view does not exist (NULL) */
        if (g_fk[a]) GT_SetGadgetAttrs(g_fk[a], win, NULL, GTTX_Text, (ULONG)fk_text(a), TAG_DONE);
    for (int a = A_B1; a < NA; a++)
        if (g_mb[a]) GT_SetGadgetAttrs(g_mb[a], win, NULL, GTCY_Active, P.mb[a - A_B1],
                                       GA_Disabled, P.nomouse, TAG_DONE);
    for (int a = 0; a < NA; a++)
        if (g_jt[a]) GT_SetGadgetAttrs(g_jt[a], win, NULL, GTTX_Text, (ULONG)JOY[P.joy][a], TAG_DONE);
}
/* drawing clipped to the window's inside (frames, texts, lamps); the layer locked so that
   Intuition does not draw the border with our clip region */
static void clip_begin(void)
{
    LockLayer(0, win->WLayer);
    creg_old = InstallClipRegion(win->WLayer, creg);
}
static void clip_end(void)
{
    InstallClipRegion(win->WLayer, creg_old);
    UnlockLayer(win->WLayer);
}
static void draw_lamps(int force)
{
    struct RastPort *rp = win->RPort;
    int locked = 0;
    if (page != 1) return;                          /* the lamps are on "Controls" */
    for (int a = 0; a < NA; a++) {
        UBYTE st = (lamp[a] || lamp_key[a]) ? 2 : 0;
        if (!force && st == lamp_shown[a]) continue;
        lamp_shown[a] = st;
        if (!locked) { clip_begin(); locked = 1; }
        int x = WX(colj + JW + 8), y = WY(row_y[a] + (fh - 3) / 2);
        SetAPen(rp, st); RectFill(rp, x, y, x + 7, y + 6);
        SetAPen(rp, 1);
        Move(rp, x, y); Draw(rp, x + 7, y); Draw(rp, x + 7, y + 6); Draw(rp, x, y + 6); Draw(rp, x, y);
    }
    if (locked) clip_end();
}
/* the port type the launcher set (1 = joystick); sensing again before the game starts and
   at the end */
static int port_set;
static void port_type(int joy)
{
    if (!LowLevelBase || joy == port_set) return;
    SetJoyPortAttrs(1, SJA_Type, joy ? SJA_TYPE_JOYSTK : SJA_TYPE_AUTOSENSE, TAG_END);
    port_set = joy;
}
/* the joystick / pad in port 2 (as the game reads it: ReadJoyPort(1), the type as chosen) */
static void poll_joy(void)
{
    memset(lamp, 0, sizeof lamp);
    if (!LowLevelBase) return;
    port_type(P.joy);
    ULONG st = ReadJoyPort(1);
    if ((st & JP_TYPE_MASK) != JP_TYPE_JOYSTK && (st & JP_TYPE_MASK) != JP_TYPE_GAMECTLR) return;
    lamp[0] = (st & JPF_JOY_UP) != 0; lamp[1] = (st & JPF_JOY_DOWN) != 0;
    lamp[2] = (st & JPF_JOY_LEFT) != 0; lamp[3] = (st & JPF_JOY_RIGHT) != 0;
    lamp[A_B1] = (st & JPF_BUTTON_RED) != 0; lamp[A_B1 + 1] = (st & JPF_BUTTON_BLUE) != 0;
    lamp[A_PAUSE] = !P.joy && (st & JPF_BUTTON_PLAY) != 0;
}
static int tlen(const char *s) { return TextLength(&scr->RastPort, (STRPTR)s, strlen(s)); }
static void text_at(struct RastPort *rp, int x, int y, const char *s) { Move(rp, x, y + rp->TxBaseline); Text(rp, s, strlen(s)); }
#define NNOTE 4
static void draw_frames(void)
{
    struct RastPort *rp = win->RPort;
    UWORD *pen = dri->dri_Pens;
    clip_begin();
    for (int i = 0; i < 2; i++) {                   /* tabs: the active one filled */
        const char *s = T[i ? T_CONTROL : T_GAME];
        int x = WX(tab_x[i]), y = WY(tab_y);
        SetAPen(rp, pen[i == page ? FILLPEN : BACKGROUNDPEN]);
        RectFill(rp, x, y, x + tab_w[i] - 1, y + tab_h - 1);
        DrawBevelBox(rp, x, y, tab_w[i], tab_h, GT_VisualInfo, (ULONG)vi, TAG_DONE);
        SetAPen(rp, pen[i == page ? FILLTEXTPEN : TEXTPEN]);
        SetDrMd(rp, JAM1);
        text_at(rp, x + (tab_w[i] - tlen(s)) / 2, y + (tab_h - fh) / 2, s);
    }
    DrawBevelBox(rp, WX(8), WY(sec_y[0]), cw - 16, sec_h[0], GT_VisualInfo, (ULONG)vi, GTBB_Recessed, TRUE, TAG_DONE);
    SetAPen(rp, pen[TEXTPEN]);
    if (page == 1) {
        text_at(rp, WX(colk), WY(hdr_y), T[T_KEYB]);
        text_at(rp, WX(colm), WY(hdr_y), T[T_MOUSECOL]);
        text_at(rp, WX(colj), WY(hdr_y), T[T_JOYCOL]);
    }
    for (int i = 0; i < NNOTE; i++) text_at(rp, WX(16), WY(sec_y[2] + i * (fh + 2)), T[T_NOTE1 + i]);
    clip_end();
}

/* a gadget from content to window coordinates; NULL when it is not wholly in view (with
   its text on the left: el = width of a text on the left, er = on the right) */
static struct NewGadget ngw;
static struct NewGadget *place(const struct NewGadget *ng, int el, int er, int h)
{
    if (dry || (bpg >= 0 && bpg != page)) return NULL;
    if (!h) h = ng->ng_Height;
    if (ng->ng_GadgetText && (ng->ng_Flags & PLACETEXT_LEFT)) el = tlen((const char *)ng->ng_GadgetText) + 8;
    int x = ng->ng_LeftEdge - ox, y = ng->ng_TopEdge - oy;
    if (x - el < 0 || x + ng->ng_Width + er > vw || y < 0 || y + h > vh) return NULL;
    ngw = *ng;
    ngw.ng_LeftEdge = bl + x; ngw.ng_TopEdge = bt + y;
    return &ngw;
}
#define MKX(dst, el, er, h, kind, ...) do { struct NewGadget *n_ = place(&ng, el, er, h); \
    if (n_) { g = CreateGadget(kind, g, n_, __VA_ARGS__); dst = g; if (!g) fail = 1; } } while (0)
#define MK(dst, kind, ...) MKX(dst, 0, 0, 0, kind, __VA_ARGS__)

/* the layout: dry = 1 only measures ch (content height), otherwise makes the gadgets of the
   page shown at (ox, oy); both pages start at the same height, the frame and the common
   part below the taller one */
static int build(void)
{
    struct NewGadget ng;
    struct Gadget *g = NULL, *gd;
    int pl = T == txt_pl, fail = 0;
    for (int a = 0; a < NA; a++) g_fk[a] = g_mb[a] = g_jt[a] = NULL;
    if (!dry) { glist = NULL; g = CreateContext(&glist); if (!g) return 0; }
    memset(&ng, 0, sizeof ng);
    ng.ng_TextAttr = scr->Font; ng.ng_VisualInfo = vi;

    tab_y = 4; tab_h = fh + 6;
    for (int i = 0; i < 2; i++) {
        tab_w[i] = tlen(T[i ? T_CONTROL : T_GAME]) + 32;
        tab_x[i] = i ? tab_x[0] + tab_w[0] + 4 : 12;
    }
    sec_y[0] = tab_y + tab_h + 2;
    int ytop = sec_y[0] + 8;

    /* "Game" */
    bpg = 0;
    int y = ytop;
    {
        const int sl[3] = { T_SCREEN, T_SOUND, T_VIDEO }, gid[3] = { G_SCREEN, G_SOUND, G_VIDEO };
        STRPTR *lab[3] = { pl ? scr_pl : scr_en, pl ? snd_pl : snd_en, pl ? onoff_pl : onoff_en };
        int act[3] = { P.screen, P.sound, P.novideo };
        for (int i = 0; i < 3; i++) {
            ng.ng_LeftEdge = colk; ng.ng_TopEdge = y; ng.ng_Width = GW; ng.ng_Height = fh + 6;
            ng.ng_GadgetText = (UBYTE *)T[sl[i]]; ng.ng_GadgetID = gid[i]; ng.ng_Flags = PLACETEXT_LEFT;
            MK(gd, CYCLE_KIND, GTCY_Labels, (ULONG)lab[i], GTCY_Active, act[i], TAG_DONE);
            y += fh + 8;
        }
    }
    int yend = y;

    /* "Controls" */
    bpg = 1;
    y = ytop;
    ng.ng_LeftEdge = colm; ng.ng_TopEdge = y; ng.ng_Width = MW; ng.ng_Height = fh + 6;
    ng.ng_GadgetText = (UBYTE *)T[T_MOUSE]; ng.ng_GadgetID = G_MOUSE; ng.ng_Flags = PLACETEXT_LEFT;
    MK(gd, CYCLE_KIND, GTCY_Labels, (ULONG)(pl ? mon_pl : mon_en), GTCY_Active, P.nomouse, TAG_DONE);
    ng.ng_LeftEdge = colj; ng.ng_Width = JW; ng.ng_GadgetText = NULL; ng.ng_GadgetID = G_PORT2;
    MK(gd, CYCLE_KIND, GTCY_Labels, (ULONG)(pl ? port_pl : port_en), GTCY_Active, P.joy, TAG_DONE);
    y += fh + 6 + 4;
    hdr_y = y;                                      /* column heads */
    y += fh + 3;
    for (int a = 0; a < NA; a++) {
        row_y[a] = y;
        ng.ng_LeftEdge = colk; ng.ng_TopEdge = y; ng.ng_Width = FW; ng.ng_Height = fh + 4;
        ng.ng_GadgetText = (UBYTE *)ACT[a]; ng.ng_GadgetID = 0; ng.ng_Flags = PLACETEXT_LEFT;
        MK(g_fk[a], TEXT_KIND, GTTX_Text, (ULONG)"", GTTX_Border, TRUE, TAG_DONE);
        ng.ng_LeftEdge = colk + FW + 6; ng.ng_Width = CW; ng.ng_GadgetText = (UBYTE *)T[T_CHANGE];
        ng.ng_GadgetID = G_CHGK + a; ng.ng_Flags = PLACETEXT_IN;
        MK(gd, BUTTON_KIND, TAG_DONE);
        ng.ng_LeftEdge = colm; ng.ng_Width = MW; ng.ng_GadgetText = NULL;
        if (a >= A_B1) {
            ng.ng_GadgetID = G_MB + a;
            MK(g_mb[a], CYCLE_KIND, GTCY_Labels, (ULONG)(pl ? mb_pl : mb_en), GTCY_Active, P.mb[a - A_B1],
               GA_Disabled, P.nomouse, TAG_DONE);
        } else {
            ng.ng_GadgetID = 0;
            MK(gd, TEXT_KIND, GTTX_Text, (ULONG)T[T_MOVE], GTTX_Border, TRUE, TAG_DONE);
        }
        ng.ng_LeftEdge = colj; ng.ng_Width = JW; ng.ng_GadgetID = 0;
        MK(g_jt[a], TEXT_KIND, GTTX_Text, (ULONG)JOY[P.joy][a], GTTX_Border, TRUE, TAG_DONE);
        y += fh + 5;
    }
    y += 3;
    ng.ng_LeftEdge = colk + FW + 6; ng.ng_TopEdge = y; ng.ng_Width = CW; ng.ng_Height = fh + 4;
    ng.ng_GadgetText = (UBYTE *)T[T_DEFAULT]; ng.ng_GadgetID = G_DEFAULT; ng.ng_Flags = PLACETEXT_IN;
    MK(gd, BUTTON_KIND, TAG_DONE);
    y += fh + 4 + 4;
    if (y < yend) y = yend;
    sec_h[0] = y - sec_y[0];

    /* both: notes and buttons */
    bpg = -1;
    y += 6;
    sec_y[2] = y;
    y += NNOTE * (fh + 2) + 6;
    int bwid = (cw - 16 - 2 * 12) / 3;
    const int ids[3] = { G_PLAY, G_SAVE, G_QUIT };
    const int tx[3] = { T_PLAY, T_SAVE, T_QUIT };
    for (int i = 0; i < 3; i++) {
        ng.ng_LeftEdge = 8 + i * (bwid + 12); ng.ng_TopEdge = y; ng.ng_Width = bwid; ng.ng_Height = fh + 6;
        ng.ng_GadgetText = (UBYTE *)T[tx[i]]; ng.ng_GadgetID = ids[i]; ng.ng_Flags = PLACETEXT_IN;
        MK(gd, BUTTON_KIND, TAG_DONE);
    }
    y += fh + 6 + 6;
    ch = y;
    (void)gd;
    return dry || !fail;
}

/* scrollers in the window border (BOOPSI propgclass + arrows) */
static Object *sysimg(ULONG which)
{
    return NewObject(NULL, SYSICLASS, SYSIA_DrawInfo, (ULONG)dri, SYSIA_Which, which,
                     SYSIA_Size, (scr->Flags & SCREENHIRES) ? SYSISIZE_MEDRES : SYSISIZE_LOWRES, TAG_DONE);
}
static ULONG img_attr(Object *o, ULONG a) { ULONG v = 0; GetAttr(a, o, &v); return v; }
static void scrollers_free(void)
{
    struct Gadget **gs[6] = { &sg_v, &sg_h, &sg_up, &sg_dn, &sg_lf, &sg_rt };
    Object **im[4] = { &im_up, &im_dn, &im_lf, &im_rt };
    for (int i = 0; i < 6; i++) if (*gs[i]) { DisposeObject((Object *)*gs[i]); *gs[i] = NULL; }
    for (int i = 0; i < 4; i++) if (*im[i]) { DisposeObject(*im[i]); *im[i] = NULL; }
}
static int scrollers_make(int top, ULONG *sw, ULONG *sh)
{
    Object *si = sysimg(SIZEIMAGE);
    im_up = sysimg(UPIMAGE); im_dn = sysimg(DOWNIMAGE); im_lf = sysimg(LEFTIMAGE); im_rt = sysimg(RIGHTIMAGE);
    if (!si || !im_up || !im_dn || !im_lf || !im_rt) { if (si) DisposeObject(si); return 0; }
    ULONG sizew = img_attr(si, IA_Width), sizeh = img_attr(si, IA_Height);
    DisposeObject(si);
    ULONG upw = img_attr(im_up, IA_Width), uph = img_attr(im_up, IA_Height);
    ULONG dnw = img_attr(im_dn, IA_Width), dnh = img_attr(im_dn, IA_Height);
    ULONG lfw = img_attr(im_lf, IA_Width), lfh = img_attr(im_lf, IA_Height);
    ULONG rtw = img_attr(im_rt, IA_Width), rth = img_attr(im_rt, IA_Height);
    sg_v = (struct Gadget *)NewObject(NULL, PROPGCLASS, GA_ID, G_VPROP,
        GA_RelRight, -(LONG)(sizew - 5), GA_Top, top + 1, GA_Width, sizew - 8,
        GA_RelHeight, -(LONG)(top + sizeh + uph + dnh + 2), GA_RightBorder, TRUE,
        GA_RelVerify, TRUE, GA_Immediate, TRUE, PGA_Freedom, FREEVERT, PGA_NewLook, TRUE, PGA_Borderless, TRUE,
        PGA_Total, ch, PGA_Visible, ch, PGA_Top, 0, ICA_TARGET, ICTARGET_IDCMP, TAG_DONE);
    sg_up = (struct Gadget *)NewObject(NULL, BUTTONGCLASS, GA_ID, G_UP, GA_Image, (ULONG)im_up,
        GA_RelRight, 1 - (LONG)upw, GA_RelBottom, 1 - (LONG)(sizeh + dnh + uph), GA_Width, upw, GA_Height, uph,
        GA_RightBorder, TRUE, GA_Previous, (ULONG)sg_v, ICA_TARGET, ICTARGET_IDCMP, TAG_DONE);
    sg_dn = (struct Gadget *)NewObject(NULL, BUTTONGCLASS, GA_ID, G_DN, GA_Image, (ULONG)im_dn,
        GA_RelRight, 1 - (LONG)dnw, GA_RelBottom, 1 - (LONG)(sizeh + dnh), GA_Width, dnw, GA_Height, dnh,
        GA_RightBorder, TRUE, GA_Previous, (ULONG)sg_up, ICA_TARGET, ICTARGET_IDCMP, TAG_DONE);
    sg_h = (struct Gadget *)NewObject(NULL, PROPGCLASS, GA_ID, G_HPROP,
        GA_Left, 3, GA_RelBottom, -(LONG)(sizeh - 3), GA_Height, sizeh - 4,
        GA_RelWidth, -(LONG)(4 + lfw + rtw + sizew + 1), GA_BottomBorder, TRUE,
        GA_RelVerify, TRUE, GA_Immediate, TRUE, PGA_Freedom, FREEHORIZ, PGA_NewLook, TRUE, PGA_Borderless, TRUE,
        PGA_Total, cw, PGA_Visible, cw, PGA_Top, 0, GA_Previous, (ULONG)sg_dn, ICA_TARGET, ICTARGET_IDCMP, TAG_DONE);
    sg_lf = (struct Gadget *)NewObject(NULL, BUTTONGCLASS, GA_ID, G_LF, GA_Image, (ULONG)im_lf,
        GA_RelRight, 1 - (LONG)(sizew + rtw + lfw), GA_RelBottom, 1 - (LONG)lfh, GA_Width, lfw, GA_Height, lfh,
        GA_BottomBorder, TRUE, GA_Previous, (ULONG)sg_h, ICA_TARGET, ICTARGET_IDCMP, TAG_DONE);
    sg_rt = (struct Gadget *)NewObject(NULL, BUTTONGCLASS, GA_ID, G_RT, GA_Image, (ULONG)im_rt,
        GA_RelRight, 1 - (LONG)(sizew + rtw), GA_RelBottom, 1 - (LONG)rth, GA_Width, rtw, GA_Height, rth,
        GA_BottomBorder, TRUE, GA_Previous, (ULONG)sg_lf, ICA_TARGET, ICTARGET_IDCMP, TAG_DONE);
    if (!sg_v || !sg_up || !sg_dn || !sg_h || !sg_lf || !sg_rt) return 0;
    *sw = sizew; *sh = sizeh;
    return 1;
}
/* the view after a size change: inside, scroll limits, scrollers */
static void view_update(void)
{
    struct Rectangle r;
    bl = win->BorderLeft; bt = win->BorderTop;
    vw = win->Width - bl - win->BorderRight; vh = win->Height - bt - win->BorderBottom;
    if (vw > cw) vw = cw;
    if (vh > ch) vh = ch;
    if (ox > cw - vw) ox = cw - vw;
    if (oy > ch - vh) oy = ch - vh;
    if (ox < 0) ox = 0;
    if (oy < 0) oy = 0;
    if (creg) {
        ClearRegion(creg);
        r.MinX = bl; r.MinY = bt; r.MaxX = bl + vw - 1; r.MaxY = bt + vh - 1;
        OrRectRegion(creg, &r);
    }
    if (sg_v) SetGadgetAttrs(sg_v, win, NULL, PGA_Total, ch, PGA_Visible, vh, PGA_Top, oy, TAG_DONE);
    if (sg_h) SetGadgetAttrs(sg_h, win, NULL, PGA_Total, cw, PGA_Visible, vw, PGA_Top, ox, TAG_DONE);
}
/* the GadTools gadgets again at the scroll position, then frames, texts, fields, lamps */
static int rebuild(void)
{
    if (glist) { RemoveGList(win, glist, -1); FreeGadgets(glist); glist = NULL; }
    EraseRect(win->RPort, bl, bt, win->Width - win->BorderRight - 1, win->Height - win->BorderBottom - 1);
    if (!build()) return 0;
    AddGList(win, glist, ~0, -1, NULL);
    RefreshGList(glist, win, NULL, -1);
    GT_RefreshWindow(win, NULL);
    draw_frames();
    show_fields();
    draw_lamps(1);
    return 1;
}
static int scroll_to(int nx, int ny)
{
    if (nx > cw - vw) nx = cw - vw;
    if (ny > ch - vh) ny = ch - vh;
    if (nx < 0) nx = 0;
    if (ny < 0) ny = 0;
    if (nx == ox && ny == oy) return 0;
    if (sg_v && ny != oy) SetGadgetAttrs(sg_v, win, NULL, PGA_Top, ny, TAG_DONE);
    if (sg_h && nx != ox) SetGadgetAttrs(sg_h, win, NULL, PGA_Top, nx, TAG_DONE);
    ox = nx; oy = ny;
    return 1;
}
static int env_set(const char *name, char *buf, int n)
{
    return GetVar((STRPTR)name, (STRPTR)buf, n, GVF_GLOBAL_ONLY) > 0;
}
static int maxlen(STRPTR *l, int w)
{
    for (; *l; l++) { int x = tlen((const char *)*l); if (x > w) w = x; }
    return w;
}

static int open_window(void)
{
    char ev[8];
    int pl;
    scr = LockPubScreen(NULL);
    if (!scr) return 0;
    vi = GetVisualInfo(scr, TAG_DONE);
    dri = GetScreenDrawInfo(scr);
    if (!vi || !dri) return 0;
    pl = T == txt_pl;
    fh = scr->Font->ta_YSize;
    int lw = 0;
    for (int a = 0; a < NA; a++) { int w = tlen(ACT[a]); if (w > lw) lw = w; }
    const int sl[] = { T_SCREEN, T_SOUND, T_VIDEO };
    for (int i = 0; i < 3; i++) { int w = tlen(T[sl[i]]); if (w > lw) lw = w; }
    colk = 16 + lw + 10;
    /* field widths from the texts (fonts differ) */
    FW = 104;
    for (unsigned i = 0; i < sizeof keynames / sizeof keynames[0]; i++) {
        char b[8];
        int w = tlen(keyname(keynames[i].code, b)) + 12;
        if (w > FW) FW = w;
    }
    { int w = tlen(T[T_PRESS]) + 12; if (w > FW) FW = w; }
    MW = maxlen(pl ? mb_pl : mb_en, maxlen(pl ? mon_pl : mon_en, 0)) + 32;
    { int w = tlen(T[T_MOVE]) + 12; if (w > MW) MW = w; }
    { int w = tlen(T[T_MOUSECOL]); if (w > MW) MW = w; }
    JW = tlen(T[T_JOYCOL]);
    for (int j = 0; j < 2; j++)
        for (int a = 0; a < NA; a++) { int w = tlen(JOY[j][a]) + 12; if (w > JW) JW = w; }
    { int w = maxlen(pl ? port_pl : port_en, 0) + 32; if (w > JW) JW = w; }
    GW = maxlen(pl ? scr_pl : scr_en, maxlen(pl ? snd_pl : snd_en, maxlen(pl ? onoff_pl : onoff_en, 0))) + 32;
    colm = colk + FW + 6 + CW + 12;
    colj = colm + MW + 12;
    cw = colj + JW + 8 + 8 + 16;
    { int w = tlen(T[T_MOUSE]) + 8; if (colm - w < 16) { colm = 16 + w; colj = colm + MW + 12; cw = colj + JW + 32; } }
    { int w = colk + GW + 16; if (cw < w) cw = w; }
    for (int i = 0; i < NNOTE; i++) { int w = 16 + tlen(T[T_NOTE1 + i]) + 16; if (cw < w) cw = w; }
    { int tw = 12 + tlen(T[T_GAME]) + 32 + 4 + tlen(T[T_CONTROL]) + 32 + 12; if (cw < tw) cw = tw; }
    if (env_set("HordeLaunchPage", ev, sizeof ev)) page = ev[0] == '1';
    dry = 1; ox = oy = 0; build(); dry = 0;         /* ch */

    /* does the window fit the screen; if not: scrollers in the border and a size gadget */
    int top = scr->WBorTop + scr->Font->ta_YSize + 1;
    int wl = scr->WBorLeft, wr = scr->WBorRight, wb = scr->WBorBottom;
    ULONG sizew = 0, sizeh = 0;
    int force = env_set("HordeLaunchScroll", ev, sizeof ev);
    scrl = wl + cw + wr > scr->Width || top + ch + wb > scr->Height || force;
    if (scrl && !scrollers_make(top, &sizew, &sizeh)) { scrollers_free(); scrl = 0; }
    if (scrl) { wr = sizew; wb = sizeh; }
    int maxw = wl + cw + wr, maxh = top + ch + wb;
    int ww = maxw < scr->Width ? maxw : scr->Width, wh = maxh < scr->Height ? maxh : scr->Height;
    if (scrl && force && wh > maxh * 2 / 3)
        wh = maxh * 2 / 3;
    creg = NewRegion();
    if (!creg) return 0;
    win = OpenWindowTags(NULL, WA_Title, (ULONG)T[T_TITLE], WA_Gadgets, (ULONG)(scrl ? sg_v : NULL),
                         WA_Left, (scr->Width - ww) / 2, WA_Top, wh < scr->Height ? (scr->Height - wh) / 3 : 0,
                         WA_Width, ww, WA_Height, wh,
                         WA_SizeGadget, scrl, WA_SizeBRight, scrl, WA_SizeBBottom, scrl,
                         WA_MinWidth, 160, WA_MinHeight, top + wb + 4 * (fh + 5),
                         WA_MaxWidth, maxw, WA_MaxHeight, maxh,
                         WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_Activate, TRUE,
                         WA_PubScreen, (ULONG)scr,
                         WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_GADGETDOWN | IDCMP_RAWKEY |
                                   IDCMP_REFRESHWINDOW | IDCMP_INTUITICKS | IDCMP_NEWSIZE | IDCMP_IDCMPUPDATE |
                                   IDCMP_MOUSEBUTTONS | CYCLEIDCMP | BUTTONIDCMP,
                         TAG_DONE);
    if (!win) return 0;
    wfont = OpenFont(scr->Font);
    if (wfont) SetFont(win->RPort, wfont);
    view_update();
    if (!rebuild()) return 0;
    return 1;
}

static void close_window(void)
{
    if (win) { CloseWindow(win); win = NULL; }
    if (wfont) { CloseFont(wfont); wfont = NULL; }
    if (glist) { FreeGadgets(glist); glist = NULL; }
    scrollers_free();
    if (creg) { DisposeRegion(creg); creg = NULL; }
    if (dri) { FreeScreenDrawInfo(scr, dri); dri = NULL; }
    if (vi) { FreeVisualInfo(vi); vi = NULL; }
    if (scr) { UnlockPubScreen(NULL, scr); scr = NULL; }
}

static void key_lamps(UBYTE k, int down)
{
    for (int a = 0; a < NA; a++) if (P.keys[a] == k) lamp_key[a] = (UBYTE)down;
    if (k == 0x50) lamp_key[A_PAUSE] = (UBYTE)down;          /* F1 */
}
static void prog_dir(char *dir, int n)
{
    /* the full path of the game's drawer: "PROGDIR:" in a SystemTags command is the new
       shell's, not this program's */
    BPTR pd = GetProgramDir();
    if (!pd || !NameFromLock(pd, (STRPTR)dir, n - 2)) strcpy(dir, "PROGDIR:");
    int dl = strlen(dir);
    if (dl && dir[dl - 1] != ':' && dir[dl - 1] != '/') { dir[dl++] = '/'; dir[dl] = 0; }
}
static int run_async(const char *cmd)
{
    /* SYS_Asynch: the system closes the handles at the program's end, so separate ones */
    BPTR in = Open("NIL:", MODE_OLDFILE), out = Open("NIL:", MODE_NEWFILE);
    if (!in || !out) { if (in) Close(in); if (out) Close(out); return 0; }
    LONG rc = SystemTags((STRPTR)cmd, SYS_Input, (ULONG)in, SYS_Output, (ULONG)out,
                         SYS_Asynch, TRUE, NP_StackSize, 65536, TAG_DONE);
    if (rc == -1) { Close(in); Close(out); return 0; }
    return 1;
}
static int file_ok(const char *path)
{
    BPTR l = Lock((STRPTR)path, ACCESS_READ);
    if (l) UnLock(l);
    return l != 0;
}
static char game_prog[64] = "HordeGame";
/* 1 started, 0 not started, 2 the CD files missing */
static int run_game(void)
{
    char cmd[600], dir[256] = "", path[320], k[40], m[16], ex[200];
    int extra = env_set("HordeLaunchExtra", ex, sizeof ex);
    prog_dir(dir, sizeof dir);
    if (!extra || !strstr(ex, "DATA=")) {          /* a test with DATA= has the files elsewhere */
        snprintf(path, sizeof path, "%sdata/HORDE.EXE", dir);
        if (!file_ok(path)) return 2;
        snprintf(path, sizeof path, "%sdata/HORDE.PKG", dir);
        if (!file_ok(path)) return 2;
    }
    /* a missing program left the asynchronous shell running at full CPU (WinUAE) */
    snprintf(path, sizeof path, "%s%s", dir, game_prog);
    if (!file_ok(path)) return 0;
    keys_str(k); mb_str(m);
    int n = snprintf(cmd, sizeof cmd, "\"%s%s\" KEYS=%s MOUSEBTN=%s %s LOG=RAM:Horde.log", dir, game_prog, k, m,
                     scr_opt[P.screen]);
    if (P.sound == 2) n += snprintf(cmd + n, sizeof cmd - n, " NOSOUND");
    if (P.sound == 1) n += snprintf(cmd + n, sizeof cmd - n, " SOUND=PAULA");
    if (P.novideo) n += snprintf(cmd + n, sizeof cmd - n, " NOVIDEO");
    if (P.nomouse) n += snprintf(cmd + n, sizeof cmd - n, " NOMOUSE");
    if (P.joy) n += snprintf(cmd + n, sizeof cmd - n, " PORT2=JOY");
    if (extra) snprintf(cmd + n, sizeof cmd - n, " %s", ex);
    return run_async(cmd);
}

/* a tag's value in an IDCMP_IDCMPUPDATE list (without utility.library) */
static ULONG tag_val(struct TagItem *t, Tag id, ULONG def)
{
    while (t) {
        if (t->ti_Tag == TAG_DONE) break;
        if (t->ti_Tag == TAG_MORE) { t = (struct TagItem *)t->ti_Data; continue; }
        if (t->ti_Tag == TAG_SKIP) { t += 1 + t->ti_Data; continue; }
        if (t->ti_Tag == id) return t->ti_Data;
        t++;
    }
    return def;
}

int main(void)
{
    char ev[64];
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    GadToolsBase = OpenLibrary("gadtools.library", 39);
    LocaleBase = (struct LocaleBase *)OpenLibrary("locale.library", 38);
    LayersBase = OpenLibrary("layers.library", 39);
    LowLevelBase = OpenLibrary("lowlevel.library", 40);
    if (!IntuitionBase || !GfxBase || !GadToolsBase || !LayersBase) goto out;
    if (LocaleBase) {
        struct Locale *loc = OpenLocale(NULL);
        if (loc) {
            const char *n = (const char *)loc->loc_LanguageName;
            if (n && (n[0] == 'p' || n[0] == 'P') && (n[1] == 'o' || n[1] == 'O')) {
                T = txt_pl; ACT = act_pl; JOY = joy_pl;
            }
            CloseLocale(loc);
        }
    }
    if (env_set("HordeLaunchGame", ev, sizeof ev)) snprintf(game_prog, sizeof game_prog, "%s", ev);
    prefs_load();
    if (!open_window()) goto out;
    int done = 0;
    if (env_set("HordeAutoPlay", ev, sizeof ev) && run_game() == 1) done = 1;
    while (!done) {
        ULONG got = Wait((1UL << win->UserPort->mp_SigBit) | SIGBREAKF_CTRL_C);
        if (got & SIGBREAKF_CTRL_C) break;
        struct IntuiMessage *msg;
        int redo = 0, redraw = 0;                   /* gadgets again (scrolled) / only drawings */
        while ((msg = GT_GetIMsg(win->UserPort))) {
            ULONG cls = msg->Class; UWORD code = msg->Code;
            int id = 0, mx = msg->MouseX, my = msg->MouseY;
            ULONG ptop = ~0UL;
            /* before the reply: the tag list and the gadget belong to Intuition */
            if (cls == IDCMP_GADGETUP || cls == IDCMP_GADGETDOWN) id = ((struct Gadget *)msg->IAddress)->GadgetID;
            else if (cls == IDCMP_IDCMPUPDATE) {
                id = (int)tag_val((struct TagItem *)msg->IAddress, GA_ID, 0);
                ptop = tag_val((struct TagItem *)msg->IAddress, PGA_Top, ~0UL);
            }
            GT_ReplyIMsg(msg);
            if (cls == IDCMP_REFRESHWINDOW) {
                GT_BeginRefresh(win); GT_EndRefresh(win, TRUE);
                redraw = 1;
            } else if (cls == IDCMP_NEWSIZE) {
                view_update(); redo = 1;
            } else if (cls == IDCMP_IDCMPUPDATE) {
                int step = fh + 5;
                if (id == G_VPROP && ptop != ~0UL) redo |= scroll_to(ox, (int)ptop);
                else if (id == G_HPROP && ptop != ~0UL) redo |= scroll_to((int)ptop, oy);
                else if (id == G_UP) redo |= scroll_to(ox, oy - step);
                else if (id == G_DN) redo |= scroll_to(ox, oy + step);
                else if (id == G_LF) redo |= scroll_to(ox - 16, oy);
                else if (id == G_RT) redo |= scroll_to(ox + 16, oy);
            } else if (cls == IDCMP_RAWKEY && ((code & 0x7F) == 0x7A || (code & 0x7F) == 0x7B)) {
                if (!(code & 0x80)) redo |= scroll_to(ox, oy + ((code & 0x7F) == 0x7A ? -3 : 3) * (fh + 5));
            } else if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
                int cx = mx - bl + ox, cy = my - bt + oy;       /* a click on a tab */
                if (mx >= bl && mx < bl + vw && my >= bt && my < bt + vh && cy >= tab_y && cy < tab_y + tab_h)
                    for (int i = 0; i < 2; i++)
                        if (i != page && cx >= tab_x[i] && cx < tab_x[i] + tab_w[i]) {
                            wait_a = -1;
                            page = i; redo = 1;
                        }
            } else if (cls == IDCMP_CLOSEWINDOW) done = 1;
            else if (cls == IDCMP_RAWKEY && wait_a >= 0 && !(code & 0x80)) {
                UBYTE kc = (UBYTE)(code & 0x7F);
                int a = wait_a;
                wait_a = -1;
                if (!key_reserved(kc)) {            /* Esc (and a reserved key) cancels */
                    for (int o = 0; o < NA; o++) if (o != a && P.keys[o] == kc) P.keys[o] = P.keys[a];   /* swap */
                    P.keys[a] = kc;
                }
                show_fields();
            } else if (cls == IDCMP_RAWKEY && wait_a < 0) {
                key_lamps((UBYTE)(code & 0x7F), !(code & 0x80));
                draw_lamps(0);
            } else if (cls == IDCMP_INTUITICKS) {
                poll_joy(); draw_lamps(0);
            } else if (cls == IDCMP_GADGETUP || cls == IDCMP_GADGETDOWN) {
                if (id == G_SCREEN) P.screen = code;
                else if (id == G_SOUND) P.sound = code;
                else if (id == G_VIDEO) P.novideo = code;
                else if (id == G_MOUSE) { P.nomouse = code; show_fields(); }
                else if (id == G_PORT2) { P.joy = code; show_fields(); }
                else if (id >= G_MB + A_B1 && id < G_MB + NA) {
                    int r = id - G_MB - A_B1;
                    if (code)                       /* a button once: the other action gets this one's old */
                        for (int o = 0; o < 3; o++) if (o != r && P.mb[o] == code) P.mb[o] = P.mb[r];
                    P.mb[r] = (UBYTE)code;
                    show_fields();
                } else if (id >= G_CHGK && id < G_CHGK + NA) {
                    wait_a = id - G_CHGK;
                    show_fields();
                } else if (id == G_DEFAULT) {
                    memcpy(P.keys, def_keys, NA); memcpy(P.mb, def_mb, 3);
                    wait_a = -1;
                    show_fields();
                } else if (id == G_SAVE) prefs_save();
                else if (id == G_PLAY) {
                    prefs_save();
                    wait_a = -1;
                    port_type(0);           /* the game sets its own type */
                    int ok = run_game();
                    if (ok != 1) {                  /* 0 not started, 2 no CD files */
                        char t[160];
                        snprintf(t, sizeof t, T[T_NOGAME], game_prog);
                        struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"The Horde",
                                                 (UBYTE *)(ok == 2 ? T[T_NODATA] : t), (UBYTE *)"OK" };
                        EasyRequestArgs(win, &es, NULL, NULL);
                        ActivateWindow(win);
                        break;
                    }
                    done = 1;
                    break;
                } else if (id == G_QUIT) done = 1;
            }
        }
        if (!done && redo) { if (!rebuild()) done = 1; }
        else if (!done && redraw) { draw_frames(); draw_lamps(1); }
    }
out:
    close_window();
    port_type(0);
    if (LowLevelBase) CloseLibrary(LowLevelBase);
    if (LayersBase) CloseLibrary(LayersBase);
    if (LocaleBase) CloseLibrary((struct Library *)LocaleBase);
    if (GadToolsBase) CloseLibrary(GadToolsBase);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
