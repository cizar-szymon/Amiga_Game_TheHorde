#include "sprite.h"
#include "../core/le.h"

#define FONT_TABLE 0x6C

int sprite_count(const uint8_t *set)
{
    return (rd_le16(set + 6) & 0x0FFF) + 1;
}

static void read_entry(const uint8_t *e, Frame *f)
{
    f->flags = rd_le16(e + 2);
    f->x = rd_les16(e + 4);
    f->y = rd_les16(e + 6);
    f->w = rd_le16(e + 8);
    f->h = rd_le16(e + 10);
    f->data = e + rd_le32(e + 12);   /* relative to the table entry */
}

int sprite_frame(const uint8_t *set, int i, Frame *f)
{
    if (i < 0 || i >= sprite_count(set))
        return -1;
    read_entry(set + 8 + 16 * i, f);
    return 0;
}

int font_frame(const uint8_t *font, int ch, Frame *f)
{
    if (ch < 32 || ch > 127)
        return -1;
    read_entry(font + FONT_TABLE + 16 * (ch - 32), f);
    return 0;
}

void surf_sub(Surface *d, const Surface *s, int x, int y, int w, int h)
{
    surf_init(d, s->pix + y * s->pitch + x, w, h, s->pitch);
}

void surf_init(Surface *s, uint8_t *pix, int w, int h, int pitch)
{
    s->pix = pix;
    s->w = w;
    s->h = h;
    s->pitch = pitch;
    s->cx0 = 0;
    s->cy0 = 0;
    s->cx1 = w;
    s->cy1 = h;
}

/* Puts pixel run [x, x+n) of row dst, source values src (or one value), honouring clip.
   mirror: frame column c goes to x0 + w - 1 - c. */
static int colour_override = -1;   /* sprite_draw_colour: every drawn pixel in one colour */

static void put_row(const Surface *s, uint8_t *row, int x0, int w, int mirror,
                    int col, int n, const uint8_t *src, int value)
{
    int k;
    for (k = 0; k < n; k++, col++) {
        int x;
        if (col >= w)
            break;
        x = mirror ? x0 + w - 1 - col : x0 + col;
        if (x < s->cx0 || x >= s->cx1)
            continue;
        {
            int v = src ? src[k] : value;
            if (colour_override >= 0)
                v = colour_override;
            row[x] = (uint8_t)v;
        }
    }
}

void sprite_draw(Surface *s, const Frame *f, int x, int y)
{
    int mirror = (f->flags & FRAME_MIRROR) != 0;
    int x0, y0, r;
    const uint8_t *p = f->data;

    x0 = x - f->x;          /* mirrored frames carry their own (mirrored) hot spot */
    y0 = y - f->y;
    if (x0 >= s->cx1 || x0 + f->w <= s->cx0 || y0 >= s->cy1 || y0 + f->h <= s->cy0)
        return;

    for (r = 0; r < f->h; r++) {
        int yy = y0 + r;
        uint8_t *row = s->pix + yy * s->pitch;
        int visible = yy >= s->cy0 && yy < s->cy1;
        if (!(f->flags & FRAME_RLE)) {
            if (visible)
                put_row(s, row, x0, f->w, mirror, 0, f->w, p, 0);
            p += f->w;
            continue;
        } else {
            uint16_t len = rd_le16(p);
            const uint8_t *q = p + 2, *e = p + len;
            int col = 0;
            if (visible) {
                while (q < e) {
                    uint8_t c = *q++;
                    int n = c & 0x3F;
                    if (c == 0)
                        break;
                    switch (c >> 6) {
                    case 1: put_row(s, row, x0, f->w, mirror, col, n + 1, q, 0); q += n + 1; col += n + 1; break;
                    case 2: col += n + 1; break;
                    case 3: put_row(s, row, x0, f->w, mirror, col, n + 1, 0, *q); q++; col += n + 1; break;
                    default: q = e; break;
                    }
                }
            }
            p += len;
        }
    }
}

void sprite_draw_colour(Surface *s, const Frame *f, int x, int y, int colour)
{
    colour_override = colour;
    sprite_draw(s, f, x, y);
    colour_override = -1;
}

