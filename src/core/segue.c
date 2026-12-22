/* The map of the lands and the end of the game (docs/ENGINE.md, "Between the lands") */
#include "segue.h"
#include "game.h"
#include "assets.h"
#include <string.h>

int g_segue;

#define MAP_PAL     0xC00403u
#define END_BLACK   0x9404D03u
#define FADE_STEPS  10                  /* 0x40 ticks */
#define END_STEPS   60                  /* 0x180 ticks from the start of the fade in */
#define END_PICS    17

/* place n on the map of 960x600 (0x60FD4): 0-4 the lands, 5 the castle */
static const int16_t place[6][2] = {
    { 312, 404 }, { 704, 300 }, { 392, 488 }, { 160, 268 }, { 640, 100 }, { 400, 220 } };
/* the map pictures (3 x 3 of 320x200) shown on each land (0x2B388) */
static const uint16_t pics_of_land[5] = { 0xFEDB, 0xFFBF, 0xFEDB, 0xFE1B, 0xFE3F };

enum { S_MAP = 1, S_MAP_OUT, S_END, S_STORY, S_STORY_OUT };

static void (*done_fn)(void);
static uint8_t saved[256][3], from_pal[256][3], to_pal[256][3];
static int fade_n, fade_k;
static int cam_x, cam_y, dx, dy, sx, sy, len, ex, ey, left, dest_x, dest_y, prev_in;
static int pic, pic_t;
static uint32_t story_set, story_pal;
static int story_extra;

/* the palette goes from the current one to blob (NULL = black) over FADE_STEPS steps */
static void fade_to(const uint8_t *blob)
{
    int i;
    memcpy(from_pal, ga.palette, sizeof from_pal);
    if (blob) {
        memcpy(ga.palette, from_pal, sizeof from_pal);
        assets_set_palette(blob);
        memcpy(to_pal, ga.palette, sizeof to_pal);
        memcpy(ga.palette, from_pal, sizeof from_pal);
    } else
        for (i = 0; i < 256; i++)
            to_pal[i][0] = to_pal[i][1] = to_pal[i][2] = 0;
    fade_n = FADE_STEPS;
    fade_k = 0;
}

static void fade_step(void)
{
    int i, c;
    if (fade_k >= fade_n)
        return;
    fade_k++;
    for (i = 0; i < 256; i++)
        for (c = 0; c < 3; c++)
            ga.palette[i][c] = (uint8_t)(from_pal[i][c] + (to_pal[i][c] - from_pal[i][c]) * fade_k / fade_n);
}

static const uint8_t *pal_blob(uint32_t id)
{
    const uint8_t *l = pkg_asset(&ga.pkg, id, 0);
    return l ? pkg_blob(l, 0, 0) : 0;
}

static void finish(void)
{
    void (*fn)(void) = done_fn;
    g_segue = 0;
    memcpy(ga.palette, saved, sizeof saved);
    done_fn = 0;
    if (fn)
        fn();
}

void segue_map(unsigned from, unsigned to, void (*done)(void))
{
    int ax = place[from][0], ay = place[from][1];
    memcpy(saved, ga.palette, sizeof saved);
    memset(ga.palette, 0, sizeof ga.palette);
    done_fn = done;
    dx = place[to][0] - ax;
    dy = place[to][1] - ay;
    sx = dx < 0 ? -1 : 1;
    sy = dy < 0 ? -1 : 1;
    dx *= sx;
    dy *= sy;
    len = dx > dy ? dx : dy;
    ex = ey = len >> 1;
    left = len;
    cam_x = ax - 160;
    cam_y = ay - 100;
    dest_x = place[to][0] - 160;
    dest_y = place[to][1] - 100;
    prev_in = 1;                        /* a key held from before does not skip it */
    fade_to(pal_blob(MAP_PAL));
    g_segue = S_MAP;
}

/* two steps along the line a frame (0x2B86F) */
static void map_move(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        if ((ex -= dx) < 1) {
            ex += len;
            cam_x += sx;
        }
        if ((ey -= dy) < 1) {
            ey += len;
            cam_y += sy;
        }
    }
}

void segue_ending(void (*done)(void))
{
    memcpy(saved, ga.palette, sizeof saved);
    done_fn = done;
    pic = 0;
    pic_t = 0;
    fade_to(pal_blob(END_BLACK));
    g_segue = S_END;
}

void segue_story(int extra, void (*done)(void))
{
    if (g.land == 1)
        segue_picture(0x600D201u, 0x6002103u, extra ? 1 : 2, done);
    else
        segue_picture(0x4808F01u, 0x4801403u, 0, done);
}

void segue_picture(uint32_t set, uint32_t pal, int extra, void (*done)(void))
{
    const uint8_t *l = pkg_asset(&ga.pkg, pal, 0), *b;
    memcpy(saved, ga.palette, sizeof saved);
    done_fn = done;
    story_set = set;
    story_pal = pal;
    story_extra = extra;
    memset(ga.palette, 0, sizeof ga.palette);
    if (l && (b = pkg_blob(l, 0, 0)))  /* blob 0: the dark colours, blob 1 the picture's */
        assets_set_palette(b);
    fade_to(l ? pkg_blob(l, 1, 0) : 0);
    prev_in = 1;
    g_segue = S_STORY;
}

void segue_input(uint32_t w)
{
    /* a key or a button: the mouse's words (source 2) count only with a button */
    if (((w >> 16) & 3) == 2)
        w &= 0x980000u;
    fade_step();
    switch (g_segue) {
    case S_MAP:
        if (!w)
            prev_in = 0;
        else if (!prev_in) {
            prev_in = 1;                /* any input: straight to the end of the way */
            cam_x = dest_x;
            cam_y = dest_y;
            left = 0;
            break;
        }
        map_move();
        if ((left -= 2) < 0) {
            fade_to(NULL);              /* 0x34DF0(1) */
            g_segue = S_MAP_OUT;
        }
        break;
    case S_STORY:                       /* 0x21FD0: a new key or button */
        if (fade_k < fade_n)
            break;
        if (!w)
            prev_in = 0;
        else if (!prev_in) {
            const uint8_t *l = pkg_asset(&ga.pkg, story_pal, 0);
            fade_to(l ? pkg_blob(l, 0, 0) : 0);
            g_segue = S_STORY_OUT;
        }
        break;
    case S_STORY_OUT:
    case S_MAP_OUT:
        if (fade_k >= fade_n)
            finish();
        break;
    case S_END:
        /* a picture: black, then its colours over 0x40 ticks, shown until 0x180 ticks
           (0x2FB79..0x2FC1D); after the last one black again (0x2FC59) */
        if (pic_t == FADE_STEPS) {
            if (pic >= END_PICS) {
                finish();
                return;
            }
        {
            /* the CD's credits palettes are zero-filled (resource 73): the port uses the
               map's colours with colour 2 (the background of some pictures) black */
            const uint8_t *b = pal_blob((uint32_t)(0x3C + pic) << 8 | 0x9400003u);
            fade_to(b ? b : pal_blob(MAP_PAL));
            if (!b)
                to_pal[2][0] = to_pal[2][1] = to_pal[2][2] = 0;
        }
        } else if (pic_t == FADE_STEPS + END_STEPS) {
            pic_t = 0;
            pic++;
            fade_to(pal_blob(END_BLACK));
            return;
        }
        pic_t++;
        break;
    }
}

void segue_draw(Surface *s)
{
    Frame f;
    memset(s->pix, 0, (size_t)s->pitch * (size_t)s->h);
    if (g_segue == S_STORY || g_segue == S_STORY_OUT) {
        const uint8_t *set = pkg_asset(&ga.pkg, story_set, 0);
        if (set && sprite_frame(set, 0, &f) == 0)
            sprite_draw(s, &f, 0, 0);
        if (set && story_extra && sprite_frame(set, story_extra, &f) == 0)
            sprite_draw(s, &f, 0, 0);
    } else if (g_segue == S_END) {
        /* the picture changes while the screen is black */
        int n = pic_t < FADE_STEPS && pic > 0 ? pic - 1 : pic;
        const uint8_t *set;
        if (n >= END_PICS)
            return;
        set = pkg_asset(&ga.pkg, (uint32_t)(0xF2 + n) << 8 | 0x9400001u, 0);
        if (set && sprite_frame(set, 0, &f) == 0)
            sprite_draw(s, &f, 0, 0);
    } else {
        unsigned mask = g.land < 5 ? pics_of_land[g.land] : 0x1FF, u;
        for (u = 0; u < 9; u++) {
            const uint8_t *set;
            int x = (int)(u % 3) * 320 - cam_x, y = (int)(u / 3) * 200 - cam_y;
            if (!(mask & (1u << u)) || x <= -320 || x >= 320 || y <= -200 || y >= 200)
                continue;
            set = pkg_asset(&ga.pkg, (uint32_t)(7 + u) << 21 | (uint32_t)(3 + u) << 8 | 1u, 0);
            if (set && sprite_frame(set, 0, &f) == 0)
                sprite_draw(s, &f, x, y);
        }
    }
}
