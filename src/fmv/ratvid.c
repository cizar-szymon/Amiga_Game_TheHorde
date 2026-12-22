/* RATVID decoder after the game's player (0x3CCB4 header, 0x3CFA8 / 0x3D0BC frame, 0x451F2
   RLE, 0x45B80 / 0x45BC8 mask apply); the format is in docs/FORMATS.md. */
#include <stdlib.h>
#include <string.h>
#include "ratvid.h"
#include "../core/le.h"

static int get(Ratvid *v, void *p, uint32_t n)
{
    return fread(p, 1, n, v->f) == n ? 0 : -1;
}

static int get16(Ratvid *v, unsigned *x)
{
    uint8_t b[2];
    if (get(v, b, 2))
        return -1;
    *x = rd_le16(b);
    return 0;
}

static int grow(uint8_t **p, uint32_t *cap, uint32_t n)
{
    uint8_t *q;
    if (n <= *cap)
        return 0;
    if (!(q = (uint8_t *)realloc(*p, n)))
        return -1;
    *p = q;
    *cap = n;
    return 0;
}

/* n bytes of the file into the scratch buffer */
static uint8_t *take(Ratvid *v, uint32_t n)
{
    if (grow(&v->in, &v->in_cap, n ? n : 1) || get(v, v->in, n))
        return NULL;
    return v->in;
}

/* 0x451F2: u16 size, u16 unused, then c: bit 7 a run of (c & 0x7F, 0x7F -> u16) + 1 copies
   of the next byte, else c bytes as they are. Returns the size, -1 on a broken stream. */
static long rle(const uint8_t *s, uint32_t n, uint8_t **out, uint32_t *cap)
{
    uint32_t size, o = 0, p = 4, k;
    uint8_t *d;
    if (n < 4)
        return -1;
    size = rd_le16(s);
    if (grow(out, cap, size ? size : 1))
        return -1;
    d = *out;
    while (o < size) {
        unsigned c;
        if (p >= n)
            return -1;
        c = s[p++];
        if (c & 0x80) {
            k = c & 0x7F;
            if (k == 0x7F) {
                if (p + 2 > n)
                    return -1;
                k = rd_le16(s + p);
                p += 2;
            }
            k++;
            if (p >= n)
                return -1;
            if (k > size - o)
                k = size - o;
            memset(d + o, s[p++], k);
        } else {
            if (c > n - p)
                return -1;
            k = c > size - o ? size - o : c;
            memcpy(d + o, s + p, k);
            p += c;
        }
        o += k;
    }
    return (long)size;
}

/* 0x3CCB4: a segment's header and colours; the picture stays when the size does */
static int header(Ratvid *v)
{
    uint8_t h[0x18];
    unsigned w, hh;
    if (get(v, h, sizeof h) || memcmp(h, "RATVID", 6))
        return -1;
    v->fps = h[8] ? h[8] : 15;
    v->abytes = h[9] ? rd_le16(h + 0x0C) : 0;
    v->rate = rd_le16(h + 0x0A);
    v->frames = rd_le16(h + 0x10);
    w = rd_le16(h + 0x12);
    hh = rd_le16(h + 0x14);
    v->ncol = rd_le16(h + 0x16);
    if (v->abytes > sizeof v->audio || v->ncol > 256 || !w || !hh || (w & 7))
        return -1;
    if (h[9] == 2)                      /* the other layout: twice the bytes */
        v->abytes *= 2;
    if (v->abytes > sizeof v->audio)
        return -1;
    memset(v->pal, 0, sizeof v->pal);
    if (get(v, v->pal, v->ncol * 3))
        return -1;
    v->pal_new = 1;
    if (!v->pix || w != v->w || hh != v->h) {
        free(v->pix);
        if (!(v->pix = (uint8_t *)calloc(w, hh)))
            return -1;
        v->w = w;
        v->h = hh;
    }
    v->frame = 0;
    return 0;
}

int rv_open(Ratvid *v, const char *path, int audio_only)
{
    uint8_t m[6];
    memset(v, 0, sizeof *v);
    v->audio_only = audio_only;
    if (!(v->f = fopen(path, "rb")))
        return -1;
    setvbuf(v->f, NULL, _IOFBF, 32768);
    v->nseg = 1;
    if (get(v, m, 6))
        goto bad;
    if (memcmp(m, "RATVID", 6)) {       /* .VDX: u16 number of segments */
        v->nseg = rd_le16(m);
        if (!v->nseg || fseek(v->f, 2, SEEK_SET))
            goto bad;
    } else if (fseek(v->f, 0, SEEK_SET))
        goto bad;
    if (header(v))
        goto bad;
    return 0;
bad:
    rv_close(v);
    return -1;
}

void rv_close(Ratvid *v)
{
    if (v->f)
        fclose(v->f);
    free(v->pix);
    free(v->in);
    free(v->mask);
    free(v->vals);
    memset(v, 0, sizeof *v);
}

/* 0x45B80 / 0x45BC8: the pixels go in order to the set bits of the mask (MSB leftmost);
   in the vertical mode each row starts as a copy of the row above */
static void apply(Ratvid *v, const uint8_t *mask, uint32_t mlen, const uint8_t *px, uint32_t n, int vert)
{
    unsigned x, y, bw = v->w / 8;
    uint32_t pi = 0, mi = 0;
    for (y = 0; y < v->h; y++) {
        uint8_t *row = v->pix + y * v->w;
        if (vert && y)
            memcpy(row, row - v->w, v->w);
        for (x = 0; x < bw; x++, mi++) {
            unsigned m, b;
            if (mi >= mlen)
                break;
            if (!(m = mask[mi]))
                continue;
            for (b = 0; b < 8; b++)
                if ((m & (0x80u >> b)) && pi < n)
                    row[x * 8 + b] = px[pi++];
        }
    }
}

int rv_next(Ratvid *v)
{
    unsigned t, n;
    int vert = 0;
    if (!v->f)
        return 0;
    if (v->frame >= v->frames) {
        if (++v->seg >= v->nseg)
            return 0;
        if (header(v))
            return -1;
    }
    v->frame++;
    if (get16(v, &t))
        return -1;
    if (t == 2) {
        vert = 1;
        if (get16(v, &t))
            return -1;
    }
    if (t == 1) {                       /* a key frame */
        const uint8_t *s;
        long r;
        if (get16(v, &n) || !(s = take(v, n)))
            return -1;
        if (!v->audio_only) {
            if ((r = rle(s, n, &v->vals, &v->vals_cap)) < 0)
                return -1;
            memcpy(v->pix, v->vals, (uint32_t)r < v->w * v->h ? (uint32_t)r : v->w * v->h);
        }
    } else if (t) {                     /* a change mask and the new pixels */
        uint32_t ml = t & 0x7FFF, pl;
        const uint8_t *s;
        const uint8_t *mask, *px;
        long r;
        if (!(s = take(v, ml)))
            return -1;
        if (v->audio_only)
            mask = NULL;
        else if (t & 0x8000) {
            if ((r = rle(s, ml, &v->mask, &v->mask_cap)) < 0)
                return -1;
            mask = v->mask;
            ml = (uint32_t)r;
        } else {
            if (grow(&v->mask, &v->mask_cap, ml ? ml : 1))
                return -1;
            memcpy(v->mask, s, ml);
            mask = v->mask;
        }
        if (get16(v, &n))
            return -1;
        if (n == 0xFFFF) {
            if (get16(v, &n) || !(s = take(v, n)))
                return -1;
            if (v->audio_only)
                px = NULL, pl = 0;
            else if ((r = rle(s, n, &v->vals, &v->vals_cap)) < 0)
                return -1;
            else
                px = v->vals, pl = (uint32_t)r;
        } else {
            if (!(s = take(v, n)))
                return -1;
            px = s;
            pl = n;
        }
        if (mask)
            apply(v, mask, ml, px, pl, vert);
    } else if (vert && !v->audio_only) {
        /* t 2 then 0: only the row copies */
        apply(v, NULL, 0, NULL, 0, 1);
    }
    v->alen = 0;
    if (v->abytes) {
        if (get(v, v->audio, v->abytes))
            return -1;
        v->alen = v->abytes;
    }
    return 1;
}
