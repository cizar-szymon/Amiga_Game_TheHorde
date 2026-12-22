#include "object.h"
#include "anim.h"
#include "game.h"
#include "le.h"
#include "vel.h"

#include <string.h>

Obj g_obj[OBJ_MAX];
int g_obj_head = OBJ_NONE, g_obj_tail = OBJ_NONE;
int g_chauncey = -1;

void objects_clear(void)
{
    memset(g_obj, 0, sizeof(g_obj));
    g_obj_head = g_obj_tail = OBJ_NONE;
    g_chauncey = -1;
}

int obj_alloc(void)
{
    int k;
    for (k = 0; k < OBJ_MAX; k++)
        if (!g_obj[k].used) {
            Obj *o = &g_obj[k];
            memset(o, 0, sizeof(*o));
            o->used = 1;
            o->raw_len = OBJ_RAW;
            o->flags = 0x08;
            o->rate_acc = 20;
            o->vel[0] = VEL_STOP;
            o->up = o->down = OBJ_NONE;
            wr_le16(o->raw + 0x1C, 0xFFFF);
            wr_le16(o->raw + 0x1E, 0xFFFF);
            return k;
        }
    return -1;
}

void obj_free(int k)
{
    g_obj[k].used = 0;
    g_obj[k].life = -1;
}

void obj_link(int k, int below)
{
    Obj *o = &g_obj[k];
    if (below == OBJ_NONE) {
        o->up = (int16_t)g_obj_tail;
        o->down = OBJ_NONE;
        if (g_obj_head == OBJ_NONE)
            g_obj_head = k;
        else
            g_obj[g_obj_tail].down = (int16_t)k;
        g_obj_tail = k;
    } else {
        o->up = g_obj[below].up;
        if (o->up == OBJ_NONE)
            g_obj_head = k;
        else
            g_obj[o->up].down = (int16_t)k;
        o->down = (int16_t)below;
        g_obj[below].up = (int16_t)k;
    }
}

void obj_unlink(int k)
{
    Obj *o = &g_obj[k];
    if (o->down == OBJ_NONE)
        g_obj_tail = o->up;
    else
        g_obj[o->down].up = o->up;
    if (o->up == OBJ_NONE)
        g_obj_head = o->down;
    else
        g_obj[o->up].down = o->down;
    o->up = o->down = OBJ_NONE;
}

void obj_calc_height(Obj *o)
{
    int i, have = 0;
    int16_t y0 = 0, h = 0;
    Frame f;
    for (i = 1; i < o->nparts && i < OBJ_PARTS; i++) {
        int16_t fy, fh;
        if (!o->part[i] || !anim_frame(o->part[i], &f))
            continue;
        fy = (int16_t)-f.y;
        fh = (int16_t)f.h;
        if (!have || h == 0) {
            y0 = fy;
            h = fh;
        } else {
            int16_t lo = y0 < fy ? y0 : fy;
            int16_t hi = (int16_t)(y0 + h) > (int16_t)(fy + fh) ? (int16_t)(y0 + h) : (int16_t)(fy + fh);
            y0 = lo;
            h = (int16_t)(hi - lo);
        }
        have = 1;
    }
    o->height = (uint8_t)(h * 2);
}

int g_obj_cur = OBJ_NONE;

void obj_link_after(int k, int e)
{
    obj_link(k, e < 0 ? OBJ_NONE : g_obj[e].down);
}

long objects_load(const uint8_t *p, long size)
{
    long q = 0;
    objects_clear();
    while (q < size) {
        int len = p[q++], i, k;
        Obj *o;
        if (len == 0)
            return q;
        if (len > OBJ_RAW || q + len > size || (k = obj_alloc()) < 0)
            return -1;
        o = &g_obj[k];
        memset(o, 0, sizeof(*o));
        o->used = 1;
        obj_link(k, OBJ_NONE);
        memcpy(o->raw, p + q, (size_t)len);
        o->raw_len = (uint8_t)len;
        q += len;
        o->flags = rd_le16(o->raw + 0x08);
        o->life = rd_les16(o->raw + 0x0A);
        o->think = o->raw[0x0C];
        o->after = o->raw[0x0D];
        o->death = o->raw[0x0E];
        o->coll = o->raw[0x0F];
        o->rate_acc = (int8_t)o->raw[0x10];
        o->rate = o->raw[0x11];
        o->period_cnt = o->raw[0x12];
        o->period = o->raw[0x13];
        o->kind = o->raw[0x14];
        o->height = o->raw[0x15];
        o->nparts = o->raw[0x16];
        o->shape = rd_le32(o->raw + 0x18);
        o->px = rd_les16(o->raw + 0x20);
        o->py = rd_les16(o->raw + 0x22);
        o->pz = rd_les16(o->raw + 0x24);
        if (len >= 0x48)
            memcpy(o->vel, o->raw + 0x34, 20);
        else
            o->vel[0] = 0x40;
        if (o->kind == 255) {         /* the loader (0x22A04): Chauncey, kind 0x0F */
            if (o->life != -1)
                g_chauncey = k;
            o->kind = 0x0F;
            o->raw[0x14] = 0x0F;
        }
        o->x = rd_les16(o->raw + 0x2A);
        o->y = rd_les16(o->raw + 0x2C);
        o->z = rd_les16(o->raw + 0x2E);
        if (q + 4L * o->nparts > size)
            return -1;
        for (i = 0; i < o->nparts; i++) {
            uint32_t id = rd_le32(p + q + 4 * i);
            if (i < OBJ_PARTS)
                o->part[i] = id;
        }
        q += 4L * o->nparts;
    }
    return -1;
}

uint32_t part_with_frame(uint32_t part, unsigned n)
{
    int count = anim_count(PART_SET(part));
    if (!part || count <= 0)
        return 0;
    return (uint32_t)(n % (unsigned)count) << 16 | PART_SET(part);
}

uint32_t part_next(uint32_t part)
{
    int count = anim_count(PART_SET(part));
    unsigned n;
    if (!part || count <= 0)
        return part;
    n = PART_FRAME(part) + 1;
    return (uint32_t)(n < (unsigned)count ? n : 0) << 16 | PART_SET(part);
}

uint32_t part_prev(uint32_t part)
{
    int count = anim_count(PART_SET(part));
    unsigned n;
    if (!part || count <= 0)
        return part;
    n = PART_FRAME(part);
    return (uint32_t)(n ? n - 1 : (unsigned)count - 1) << 16 | PART_SET(part);
}

uint32_t part_add(uint32_t part, int d)
{
    int count = anim_count(PART_SET(part));
    if (!part || count <= 0)
        return part;
    d = (int16_t)d;
    while (d < 0)
        d += count;
    return (uint32_t)((PART_FRAME(part) + (unsigned)d) % (unsigned)count) << 16 | PART_SET(part);
}

void obj_set_parts(Obj *o, unsigned mask, uint32_t p0, uint32_t p1)
{
    uint32_t a[2];
    unsigned i, n = 0;
    a[0] = p0;
    a[1] = p1;
    for (i = 0; mask && i < OBJ_PARTS; i++, mask >>= 1)
        if (mask & 1)
            o->part[i] = n < 2 ? a[n++] : 0;
    o->flags |= OF_FRAME;
}

void obj_set_timer(Obj *o, unsigned rate)
{
    o->rate = (uint8_t)(rate % 20);
    if (o->rate == 0 && rate != 0)
        o->rate = 20;
    o->rate_acc = 20;
    o->flags &= (uint16_t)~OF_TIMER;
}

void obj_set_period(Obj *o, unsigned n)
{
    o->period = o->period_cnt = (uint8_t)n;
    o->flags &= (uint16_t)~OF_PERIOD;
}

/* Stable insertion sort by depth (y - z), largest first = saved order. The original keeps
   the list sorted with overlap tests (0x11208); this is the simple form. */
/* Screen slots of the original (0x1F45C): the object's slot shows parts 1..n-1 at
   (x, (y - z) / 2); the ground layer slot shows frame "frame number of part 1" of the
   shape's set at (x, y / 2) as a dark silhouette, when shadows are on (g_state bit 2) and flag 0x1000 is clear. */
void objects_draw(Surface *s, int cam_x, int cam_y, int shadows)
{
    int k, i;
    for (k = g_obj_tail; k != OBJ_NONE; k = g_obj[k].up) {
        const Obj *o = &g_obj[k];
        Frame f;
        int sx = o->x - cam_x;
        if (o->life == -1)
            continue;
        if (shadows && o->shape && !(o->flags & 0x1000)) {
            unsigned n = o->nparts > 1 && o->part[1] ? o->part[1] >> 16 : o->shape >> 16;
            if (anim_frame_of_set(o->shape, n, &f))   /* slot word 0xC60302: every pixel in colour 3 */
                sprite_draw_colour(s, &f, sx, (o->y >> 1) - cam_y, 3);
        }
        if (o->flags & 0x2000)
            continue;
        for (i = 1; i < o->nparts && i < OBJ_PARTS; i++)
            if (o->part[i] && anim_frame(o->part[i], &f))
                sprite_draw(s, &f, sx, ((o->y - o->z) >> 1) - cam_y);
    }
}

/* Overview map (land_draw 0x1FE24 with g_state 1, slot positions 0x1F45C): part 0 of every
   shown object at (x / 8, (y - z) / 8); objects hidden by flag 0x2000 only when they are
   not hordlings, and only inside the playable area. */
void objects_draw_overview(Surface *s, int cam_x, int cam_y)
{
    int ax = rd_les16(g.raw + 0x2B70), ay = rd_les16(g.raw + 0x2B72);
    int aw = rd_les16(g.raw + 0x2B74), ah = rd_les16(g.raw + 0x2B76);
    int k;
    for (k = g_obj_tail; k != OBJ_NONE; k = g_obj[k].up) {
        const Obj *o = &g_obj[k];
        Frame f;
        if (o->life == -1 || !o->nparts || !o->part[0])
            continue;
        if ((o->flags & 0x2000) && !(o->kind >= 0x10 && o->kind < 0x18))
            continue;
        if (o->kind != 0x1D && (o->x < ax || o->y < ay || o->x >= ax + aw || o->y >= ay + ah))
            continue;
        if (anim_frame(o->part[0], &f))
            sprite_draw(s, &f, o->x / 8 - cam_x, (o->y - o->z) / 8 - cam_y);
    }
}
