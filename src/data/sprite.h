/* Sprite sets and fonts from HORDE.PKG (docs/FORMATS.md, "Sprite set"). */
#ifndef HORDE_SPRITE_H
#define HORDE_SPRITE_H

#include <stdint.h>

typedef struct {
    uint8_t *pix;     /* 8-bit pixels */
    int w, h, pitch;
    int cx0, cy0, cx1, cy1;   /* clip rectangle, x1/y1 exclusive */
} Surface;

typedef struct {
    uint16_t flags;   /* 0x4000 RLE rows, 0x2000 mirrored */
    int16_t  x, y;    /* hot spot */
    uint16_t w, h;
    const uint8_t *data;
} Frame;

#define FRAME_RLE    0x4000
#define FRAME_MIRROR 0x2000

/* Number of frames of a sprite-set object (font: 96). */
int  sprite_count(const uint8_t *set);
int  sprite_frame(const uint8_t *set, int i, Frame *f);
int  font_frame(const uint8_t *font, int ch, Frame *f);

void surf_init(Surface *s, uint8_t *pix, int w, int h, int pitch);
/* A w x h window of s at (x, y) (port: the 320 x 200 screen parts inside a bigger view). */
void surf_sub(Surface *d, const Surface *s, int x, int y, int w, int h);
/* Draws frame with its hot spot at (x, y). */
void sprite_draw(Surface *s, const Frame *f, int x, int y);
/* Same, every drawn pixel in colour (font glyphs: the text colour). */
void sprite_draw_colour(Surface *s, const Frame *f, int x, int y, int colour);

#endif
