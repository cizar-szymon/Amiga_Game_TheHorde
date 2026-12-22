#include "sound.h"
#include "collide.h"
#include "wall.h"
#include "cow.h"
#include "game.h"
#include "object.h"
#include "anim.h"
#include "step.h"
#include "world.h"
#include "rnd.h"
#include "le.h"
#include "vel.h"
#include "hordling.h"
#include "guard.h"
#include "items.h"
#include "chauncey.h"
#include "ambient.h"
#include "menu.h"
#include "village.h"

#include <string.h>
#include <stdio.h>

int g_coll_trace;               /* host -ctrace: print every contact */

/* Collision block of one object (the original's 14-byte record on the stack of 0x19E20):
   sub-step of the last free position, position now and before this step (y halved), and
   the frame of its collision shape (+0x18). */
typedef struct {
    int16_t t, x, y, px, py;
    Frame f;
} Blk;

typedef struct { int16_t x, y, w, h; } Rect;

static int16_t abs16(int v) { v = (int16_t)v; return (int16_t)(v < 0 ? -v : v); }
static int depth_prev(const Obj *o) { return (int16_t)(o->py - o->pz); }

/* 0x342CC: intersection of the rectangles; 0 when they do not overlap */
static unsigned rect_test(const Rect *a, const Rect *b, Rect *out)
{
    unsigned r = 0x80;
    int16_t s = (int16_t)(a->x - b->x), n = a->w, t = (int16_t)(b->w - s);
    int16_t sy, ny;
    if (t < n) { n = t; r &= 0x7F; goto x4; }
    if (t == n) goto x4;
    if (s < 0) goto x3;
    if (s == 0) goto x1;
    goto xend;
x4: r |= 4;
    if (s > 0) goto xend;
    if (s == 0) goto x1;
x3: n = (int16_t)(n + s); s = 0; r &= 0x7F;
x1: r |= 1;
xend:
    if (n <= 0)
        return 0;
    sy = (int16_t)(a->y - b->y); ny = a->h; t = (int16_t)(b->h - sy);
    if (t < ny) { ny = t; r &= 0x7F; goto y4; }
    if (t == ny) goto y4;
    if (sy < 0) goto y3;
    if (sy == 0) goto y1;
    goto yend;
y4: r |= 8;
    if (sy > 0) goto yend;
    if (sy == 0) goto y1;
y3: ny = (int16_t)(ny + sy); sy = 0; r &= 0x7F;
y1: r |= 2;
yend:
    if (ny <= 0)
        return 0;
    out->x = (int16_t)(b->x + s);
    out->y = (int16_t)(b->y + sy);
    out->w = n;
    out->h = ny;
    return r;
}

/* solid (drawn) pixels of one RLE row of f: literal and fill runs, not skips */
static void row_solid(const Frame *f, int row, uint8_t *dst)
{
    const uint8_t *p = f->data, *q, *e;
    int col = 0, i;
    memset(dst, 0, f->w);
    for (i = 0; i < row; i++)
        p += rd_le16(p);
    q = p + 2;
    e = p + rd_le16(p);
    while (q < e && col < f->w) {
        uint8_t c = *q++;
        int n = (c & 0x3F) + 1;
        if (c == 0)
            break;
        switch (c >> 6) {
        case 1: memset(dst + col, 1, n > f->w - col ? f->w - col : n); q += n; break;
        case 3: memset(dst + col, 1, n > f->w - col ? f->w - col : n); q++; break;
        case 2: break;
        default: q = e; break;
        }
        col += n;
    }
}

/* 0x41D74: do the drawn pixels of both shapes meet inside the intersection? Only when both
   frames are RLE; otherwise the rectangles decide. Mirrored frames are read from the right. */
#define ROWMAX 1024
static int pixel_test(const Rect *ra, const Frame *fa, const Rect *rb, const Frame *fb, const Rect *o)
{
    static uint8_t a[ROWMAX], b[ROWMAX];
    int r, j;
    if (!(fa->flags & fb->flags & FRAME_RLE))
        return 1;
    if (fa->w > ROWMAX || fb->w > ROWMAX)
        return 1;
    for (r = 0; r < o->h; r++) {
        row_solid(fa, o->y - ra->y + r, a);
        row_solid(fb, o->y - rb->y + r, b);
        for (j = 0; j < o->w; j++) {
            int ca = o->x - ra->x + j, cb = o->x - rb->x + j;
            if (fa->flags & FRAME_MIRROR) ca = fa->w - 1 - ca;
            if (fb->flags & FRAME_MIRROR) cb = fb->w - 1 - cb;
            if (ca >= 0 && ca < fa->w && cb >= 0 && cb < fb->w && a[ca] && b[cb])
                return 1;
        }
    }
    return 0;
}

/* 0x343F8: walks both shapes along their moves in 256ths of the step, from sub-step
   `start` to `end`; returns the sub-step of first contact (P / Q keep the last free
   top-left corners, A->t / B->t the sub-step they belong to), 0 for none. */
static unsigned walk_steps(Blk *A, int16_t *P, Blk *B, int16_t *Q, unsigned start, unsigned end)
{
    int16_t ax = P[0], ay = P[1], bx = Q[0], by = Q[1];
    int16_t adx = P[2], ady = P[3], bdx = Q[2], bdy = Q[3];
    int16_t sax = 1, say = 1, sbx = 1, sby = 1, MA, MB;
    int16_t eax_, eay, ebx_, eby;
    uint16_t fa, fb;
    int moved_a = 0, moved_b = 0;
    Rect ra, rb, ro;
    if (adx < 0) { sax = -1; adx = (int16_t)-adx; }
    if (ady < 0) { say = -1; ady = (int16_t)-ady; }
    MA = adx > ady ? adx : ady;
    if (bdx < 0) { sbx = -1; bdx = (int16_t)-bdx; }
    if (bdy < 0) { sby = -1; bdy = (int16_t)-bdy; }
    MB = bdx > bdy ? bdx : bdy;
    eax_ = eay = MA;
    ebx_ = eby = MB;
    start &= 0xFFFF;
    if (start < 2) {
        fa = fb = 0;
        if (start == 0) {
            start = 1;
            goto test;
        }
    } else {
        uint16_t v = (uint16_t)(MA * (int)(start - 1)), k;
        int e, s;
        fa = v & 0xFF;
        k = v >> 8;
        if (k) {
            e = MA - (int)k * adx;
            if (e < 1) { s = (int16_t)(1 - e / MA); e = (int16_t)(e + s * MA); ax = (int16_t)(ax + sax * s); }
            eax_ = (int16_t)e;
            e = MA - (int)k * ady;
            if (e < 1) { s = (int16_t)(1 - e / MA); e = (int16_t)(e + s * MA); ay = (int16_t)(ay + say * s); }
            eay = (int16_t)e;
            P[0] = ax; P[1] = ay;
        }
        v = (uint16_t)(MB * (int)(start - 1));
        fb = v & 0xFF;
        k = v >> 8;
        if (k) {
            e = MB - (int)k * bdx;
            if (e < 1) { s = (int16_t)(1 - e / MB); e = (int16_t)(e + s * MB); bx = (int16_t)(bx + sbx * s); }
            ebx_ = (int16_t)e;
            e = MB - (int)k * bdy;
            if (e < 1) { s = (int16_t)(1 - e / MB); e = (int16_t)(e + s * MB); by = (int16_t)(by + sby * s); }
            eby = (int16_t)e;
            Q[0] = bx; Q[1] = by;
        }
    }
    A->t = (int16_t)start;
    B->t = (int16_t)start;
    for (;;) {
        fa = (uint16_t)(fa + MA);
        start = (start + 1) & 0xFFFF;
        if ((int16_t)fa > 0xFF) {
            eax_ = (int16_t)(eax_ - adx);
            if (eax_ < 1) { ax = (int16_t)(ax + sax); eax_ = (int16_t)(eax_ + MA); }
            eay = (int16_t)(eay - ady);
            if (eay < 1) { ay = (int16_t)(ay + say); eay = (int16_t)(eay + MA); }
            moved_a = 1;
            fa = (uint16_t)(fa - 0x100);
        }
        fb = (uint16_t)(fb + MB);
        if ((int16_t)fb > 0xFF) {
            ebx_ = (int16_t)(ebx_ - bdx);
            if (ebx_ < 1) { bx = (int16_t)(bx + sbx); ebx_ = (int16_t)(ebx_ + MB); }
            eby = (int16_t)(eby - bdy);
            if (eby < 1) { by = (int16_t)(by + sby); eby = (int16_t)(eby + MB); }
            moved_b = 1;
            fb = (uint16_t)(fb - 0x100);
        }
        if (moved_a || moved_b) {
test:
            ra.x = ax; ra.y = ay; ra.w = (int16_t)A->f.w; ra.h = (int16_t)A->f.h;
            rb.x = bx; rb.y = by; rb.w = (int16_t)B->f.w; rb.h = (int16_t)B->f.h;
            if (rect_test(&ra, &rb, &ro) && pixel_test(&ra, &A->f, &rb, &B->f, &ro))
                return start;
            if (moved_a) { P[0] = ax; P[1] = ay; moved_a = 0; A->t = (int16_t)start; }
            if (moved_b) { Q[0] = bx; Q[1] = by; moved_b = 0; B->t = (int16_t)start; }
        }
        if ((end & 0xFFFF) < start)
            return 0;
    }
}

static int reach(int16_t lo, int16_t hi, int16_t d)
{
    if (lo > 0)
        return d >= lo;
    if (hi >= 0)
        return 1;
    return d <= hi;
}

static void bounds(int16_t *lo, int16_t *hi, int16_t *d)
{
    if (*hi < 0) {
        int16_t t = *lo;
        *lo = (int16_t)-*hi;
        *hi = (int16_t)-t;
    } else if (*lo <= 0) {
        if (*d < 0)
            *hi = (int16_t)-*lo;
        *lo = 0;
    }
    if (*d < 0)
        *d = (int16_t)-*d;
    if (*d < *hi)
        *hi = *d;
    (*hi)++;
    (*lo)--;
}

/* 0x347DC: do the two shapes meet while both move from their previous to their present
   positions, within the first `lim` 256ths of the step? On contact both blocks get the
   last free positions and the sub-step is returned. */
static unsigned sweep(Blk *A, Blk *B, unsigned lim)
{
    int16_t P[4], Q[4], e, loy, hiy, dy, lox, hix, dx;
    int num, cmax, den, start, end;
    if (lim == 0)
        return 0;
    if (lim > 0x101)
        lim = 0x101;
    A->t = B->t = 0;
    P[2] = (int16_t)(A->x - A->px); P[3] = (int16_t)(A->y - A->py);
    Q[2] = (int16_t)(B->x - B->px); Q[3] = (int16_t)(B->y - B->py);
    P[0] = (int16_t)(A->px - A->f.x); P[1] = (int16_t)(A->py - A->f.y);
    Q[0] = (int16_t)(B->px - B->f.x); Q[1] = (int16_t)(B->py - B->f.y);
    e = (int16_t)(Q[1] - P[1]);
    loy = (int16_t)(e - (int)A->f.h + 1);
    hiy = (int16_t)(e + (int)B->f.h - 1);
    dy = (int16_t)(P[3] - Q[3]);
    if (!reach(loy, hiy, dy))
        return 0;
    e = (int16_t)(Q[0] - P[0]);
    lox = (int16_t)(e - (int)A->f.w + 1);
    hix = (int16_t)(e + (int)B->f.w - 1);
    dx = (int16_t)(P[2] - Q[2]);
    if (!reach(lox, hix, dx))
        return 0;
    if (dx == 0 && dy == 0) {
        start = 0;
        end = 0;
    } else {
        bounds(&loy, &hiy, &dy);
        bounds(&lox, &hix, &dx);
        if (dx == 0) {
            cmax = hiy; num = loy; den = dy;
        } else if (dy == 0) {
            num = lox; cmax = hix; den = dx;
        } else {
            int a1 = lox * dy, a2 = loy * dx, b1 = hix * dy, b2 = hiy * dx;
            num = a1 > a2 ? a1 : a2;
            cmax = b1 < b2 ? b1 : b2;
            den = dy * dx;
        }
        num <<= 8;
        start = den > num ? 0 : (int16_t)(num / den);
        if (cmax >= den || (cmax << 8) >= (int)lim * den)
            end = (int16_t)(lim - 1);
        else
            end = (int16_t)(((cmax << 8) + den - 1) / den) - 1;
    }
    if ((int16_t)end < (int16_t)start)
        return 0;
    {
        unsigned r = walk_steps(A, P, B, Q, (unsigned)start & 0xFFFF, (unsigned)end & 0xFFFF);
        if (!r)
            return 0;
        A->x = (int16_t)(P[0] + A->f.x); A->y = (int16_t)(P[1] + A->f.y);
        B->x = (int16_t)(Q[0] + B->f.x); B->y = (int16_t)(Q[1] + B->f.y);
        return r;
    }
}

static int blk_of(const Obj *o, Blk *b)
{
    b->t = 0;
    b->x = o->x;
    b->y = (int16_t)(o->y >> 1);
    if (o->flags & OF_AFTER) {
        b->px = b->x;
        b->py = b->y;
    } else {
        b->px = o->px;
        b->py = (int16_t)(o->py >> 1);
    }
    return o->shape && anim_frame(o->shape, &b->f);
}

/* the collide handlers (table 0x607F0) */
static void handler(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob)
{
    switch (self->coll) {
    case 0:                             /* 0x19BC8 */
        if (!(other->flags & OF_LIFEDOWN))
            self->flags |= OF_ACCEPT;
        break;
    case 1:
        if (self == &g_obj[g_chauncey]) chauncey_collide(t, self, sb, other, ob);
        break;
    case 2:
        if (self->kind >= 0x10 && self->kind < 0x18) hordling_collide(t, self, sb, other, ob);
        break;
    case 3:
        static_collide(t, self, sb, other, ob);
        break;
    case 4:
        guard_collide(t, self, sb, other, ob);
        break;
    case 11:
        bomb_collide(t, self, sb, other, ob);
        break;
    case 5: case 8:
        weapon_collide(t, self, sb, other, ob);
        break;
    case 6:
        blast_collide(self, other);
        break;
    case 10:
        if (g.land == 1) critter_collide(t, self, sb, other, ob);
        else if (g.land == 2) {
            /* 0x17DD8: a hordling not eating takes the hopper; anything else that
               does not move stops it (flag 0x400), else it hops on (raw 0x17) */
            if (other->kind >= 0x10 && other->kind < 0x18 && other->think != 0x0E) {
                hordling_take(self, other);
                self->life = 0;
            } else if (!(other->flags & OF_MOVED) && t > 1)
                self->flags |= 0x0400;
            else
                self->raw[0x17] = 1;
        }
        break;
    case 7:                             /* 0x25FC0: a thrown thing ends on what it hits */
        if (other->kind < 0x1B && (other->kind < 5 || other->kind > 6) && other->kind != 3 &&
            (other->think != 9 || other->kind == 0x15)) {
            self->flags |= 0x440;
            self->life = 0;
        }
        break;
    case 9:
        if (self->kind == 0x17) hordling7_shot_collide(self, other);
        break;
    default:
        step_unsupported("collide handler 9");
        break;
    }
}

int collide_object(int k, int from, unsigned lim, unsigned mask)
{
    Obj *o = &g_obj[k];
    Blk A, B;
    int p;
    if (!blk_of(o, &A))
        return 0;
    if (from != OBJ_NONE && lim < 0x101)
        p = g_obj[from].down;
    else {
        p = o->up;
        while (p != OBJ_NONE && depth_prev(&g_obj[p]) - depth_prev(o) <= 0x78)
            p = g_obj[p].up;
        p = p == OBJ_NONE ? g_obj_head : g_obj[p].down;
    }
    for (; p != OBJ_NONE; p = g_obj[p].down) {
        Obj *q = &g_obj[p];
        unsigned r;
        if (depth_prev(o) - depth_prev(q) > 0x78)
            break;
        if (!(q->flags & mask))
            obj_think(q);
        if (p == k || p == from || abs16(o->px - q->px) > 0x78)
            continue;
        if (!(q->z < o->z + o->height && q->z + q->height > o->z))
            continue;
        if ((q->flags & 0x40) || q->life == 0 || !q->shape)
            continue;
        if ((o->flags & q->flags & 0x800) && q->kind == o->kind)
            continue;
        if (!blk_of(q, &B))
            continue;
        r = sweep(&A, &B, lim);
        if (!r)
            continue;
        if (r != 1) {
            if ((A.px != A.x || A.py != A.y) && A.t != 0 && collide_object(k, p, (uint16_t)A.t, mask))
                continue;
            if ((B.px != B.x || B.py != B.y) && B.t != 0 && collide_object(p, OBJ_NONE, (uint16_t)B.t, mask))
                continue;
        }
        {
            uint16_t so = o->flags, sq = q->flags;
            int again_o, again_q;
            CollBlk cb_a, cb_b;
            o->flags &= (uint16_t)~OF_ACCEPT;
            q->flags &= (uint16_t)~OF_ACCEPT;
            cb_a.x = A.x; cb_a.y = A.y; cb_a.px = A.px; cb_a.py = A.py;
            cb_b.x = B.x; cb_b.y = B.y; cb_b.px = B.px; cb_b.py = B.py;
            if (g_coll_trace)
                printf("  coll step %lu t %u: #%d kind %02x coll %u think %u (%d,%d) / #%d kind %02x coll %u think %u (%d,%d)\n",
                       g_step, r, k, o->kind, o->coll, o->think, A.x, A.y, p, q->kind, q->coll,
                       q->think, B.x, B.y),
                printf("    shapes %08lx %dx%d hot %d,%d fl %04x z %d h %d / %08lx %dx%d hot %d,%d fl %04x z %d h %d\n",
                       (unsigned long)o->shape, A.f.w, A.f.h, A.f.x, A.f.y, A.f.flags, o->z, o->height,
                       (unsigned long)q->shape, B.f.w, B.f.h, B.f.x, B.f.y, B.f.flags, q->z, q->height);
            if (g_coll_trace > 1) {
                static uint8_t m[1024];
                const Frame *fs[2]; int i, rr, j;
                fs[0] = &A.f; fs[1] = &B.f;
                for (i = 0; i < 2; i++)
                    for (rr = 0; rr < fs[i]->h; rr++) {
                        row_solid(fs[i], rr, m);
                        for (j = 0; j < fs[i]->w; j++) putchar(m[j] ? '#' : '.');
                        putchar('\n');
                    }
            }
            handler(r, o, &cb_a, q, &cb_b);
            handler(r, q, &cb_b, o, &cb_a);
            A.x = cb_a.x; A.y = cb_a.y;
            B.x = cb_b.x; B.y = cb_b.y;
            if (!(o->flags & OF_ACCEPT)) {
                o->flags |= so & OF_ACCEPT;
                again_o = 0;
            } else {
                again_o = !(so & OF_LIFEDOWN) && (o->x != A.x || (int16_t)(o->y >> 1) != A.y);
                o->x = A.x;
                o->y = (int16_t)(A.y * 2);
            }
            if (!(q->flags & OF_ACCEPT)) {
                q->flags |= sq & OF_ACCEPT;
                again_q = 0;
            } else {
                again_q = !(sq & OF_LIFEDOWN) && (q->x != B.x || (int16_t)(q->y >> 1) != B.y);
                q->x = B.x;
                q->y = (int16_t)(B.y * 2);
            }
            if (again_o)
                collide_object(k, p, 0x101, mask);
            if (again_q)
                collide_object(p, k, 0x101, mask);
            if (again_o)
                return 0x400;
            A.x = o->x;
            A.y = (int16_t)(o->y >> 1);
            if (!(o->flags & OF_AFTER)) {
                A.px = o->px;
                A.py = (int16_t)(o->py >> 1);
            }
        }
    }
    return 0;
}

/* 0x19BC8 is inline above; 0x18EF0: crops, buildings, trees and the like */
void static_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob)
{
    static const uint16_t dmg_tab[8] = { 8, 40, 8, 8, 6, 20, 30, 40 };   /* 0x188B8 */
    unsigned dmg, d10;
    if (self->kind == 0x1A) {
        if (other->kind < 0x10 || other->kind >= 0x18)
            object_destroyed(self);
        return;
    }
    if (other->kind >= 0x18)
        return;
    if (other->kind < 0x10 || (self->flags & OF_LIFEDOWN)) {
        if (!(other->flags & OF_LIFEDOWN))
            self->flags |= OF_ACCEPT;
        return;
    }
    if (other->kind == 0x14 && self->kind == 8 && !(other->flags & OF_LIFEDOWN)) {
        hordling4_tree(other, t);
        return;
    }
    if (self->kind != 3 && (other->kind == 0x11 || (other->kind == 0x17 && other->coll != 7)))
        dmg = 0x12C0;
    else
        dmg = dmg_tab[other->kind - 0x10];
    if (dmg == 0)
        return;
    d10 = rnd() % 10;
    if (d10 == 0)
        hit_spark(other, ob, self, sb);
    if (self->kind >= 0xC && self->kind < 0xF && self->think != 0xA) {
        if (dmg >= (uint16_t)self->life) {
            snd_queue(snd(g_snd_game, 6), 0, 0, 3);     /* 0x19013 */
            building_wreck(self);
        } else if (d10 == 0)
            snd_queue(snd(g_snd_game, 5), 0, 0, 3);
    }
    if (other->think == 0x0E) {
        self->flags |= OF_ACCEPT;
        return;
    }
    if ((dmg >= (uint16_t)self->life || self->kind == 2) && !(other->flags & OF_LIFEDOWN) &&
        ((self->kind >= 1 && self->kind <= 4) || self->think == 0xA)) {
        if (self->kind >= 2 && self->kind <= 4)
            object_destroyed(self);
        hordling_take(self, other);
        return;
    }
    if (self->kind == 2)
        return;
    if (dmg < (uint16_t)self->life) {
        self->life = (int16_t)(self->life - dmg);
        return;
    }
    switch (self->kind) {
    case 5: case 6:                     /* keep the frames, no death handler */
        obj_set_parts(self, 3, self->part[0], self->part[1]);
        self->flags |= 0x2040;
        self->death = 0;
        break;
    case 7:
        break;
    case 0x0C: case 0x0D: case 0x0E:
        if (self->think == 0x0A) {
            village_loss();             /* a ruin gone: one building fewer */
            break;
        }
        /* fall through */
    default:                            /* the last frame: the wreck */
        obj_set_parts(self, 2, part_with_frame(self->part[1],
                      (unsigned)(anim_count(PART_SET(self->part[1])) - 1)), 0);
        break;
    }
    object_destroyed(self);
}

static void struck_down(const Obj *w, Obj *o);

/* 0x1EF88: pieces fly off (objects of kind 1: four for a cow, else two), each in another
   random direction at 0x80..0x180, with a timer of 16..20 */
static void debris(const Obj *o)
{
    unsigned used = 0, n = o->kind == 2 ? 4 : 2;
    do {
        Obj *p = item_drop(o, 1);
        if (p) {
            unsigned d;
            p->flags |= 0x810;
            do
                d = rnd() & 7;
            while (used & (1u << d));
            used |= 1u << d;
            vel_dir(p->vel, (int)(rnd() % 3) * 0x80 + 0x80, d);
            obj_set_timer(p, rnd() % 5 + 0x10);
        }
    } while (--n);
}

/* 0x17724 (cow), 0x25768 (guard), 0x25D34 (knight) struck down: pieces fly, it is gone */
static void blown_apart(Obj *o)
{
    debris(o);
    o->death = 0;
    o->flags |= 0x40;
}

/* 0x16F24 for a tree struck down: a big tree (kind 8) burns (think 4, life 16), saplings
   and weeds are gone */
static void tree_struck(Obj *o)
{
    if (o->kind == 8) {
        o->flags |= 0x1080;
        o->life = 0x10;
        o->think = 4;
        obj_set_timer(o, 0x14);
    } else {
        o->death = 0;
        o->flags |= 0x40;
    }
}

/* 0x16B54: a building struck down burns (think 4, life 21); a ruin is blown apart */
static void building_struck(Obj *o)
{
    if (o->think == 0x0A) {
        debris(o);
        village_loss();
        o->death = 0;
        o->flags |= 0x40;
    } else {
        o->flags |= 0x80;
        o->life = 0x15;
        o->think = 4;
        obj_set_timer(o, 0x0F);
    }
}

/* think 4 (0x16F24): a burning tree or building. The flames run through a group of 16
   frames on the timer; a burning tree sets each neighbouring tree alight with a chance
   of 1 in 30 per step; a building leaves its ruin at the end. */
void burn_think(Obj *o)
{
    int c, r, nc[8], nr[8], i, ok;
    unsigned n = PART_FRAME(part_next(o->part[1])) % 16;
    if (n == 1 || (n != 0 && (o->flags & OF_TIMER)))
        obj_set_parts(o, 2, part_next(o->part[1]), 0);
    ok = world_to_cell(o->x, o->y >> 1, &c, &r) >= 0;
    if (ok && o->kind == 8) {
        map_neighbours(c, r, nc, nr);
        for (i = 0; i < 8; i++) {
            if ((g.occ[nr[i] + 2][nc[i] + 2] & 0x3F) == 8 && rnd() % 0x1E == 0) {
                int t = (g.occ[nr[i] + 2][nc[i] + 2] & 0x3F) ?
                        object_at_cell(nc[i], nr[i], (int)(o - g_obj), 8) : OBJ_NONE;    /* 0x191FC */
                if (t != OBJ_NONE && g_obj[t].kind == 8)
                    struck_down(o, &g_obj[t]);
            }
        }
    }
    if (o->life == 1) {
        if (g.land == 4 && ok)
            snow_melt(c, r);
        if (o->kind >= 0x0C && o->kind < 0x0F)
            building_wreck(o);
    }
}

/* 0x2311C: an object destroyed by a weapon (kind w), by kind */
static void struck_down(const Obj *w, Obj *o)
{
    void (*fn)(Obj *) = 0;
    if (o->kind == 0x19) {
        o->flags |= 0xC0;               /* 0x1E77C: the bomb goes off */
        o->life = (int16_t)(o->life + 2);
        g.flags |= 0x80;
        if (!(o->flags & 0x100))
            vel_clear(o->vel);
        return;
    }
    switch (o->kind) {
    case 2: case 3: case 4: fn = blown_apart; break;
    case 8:
        if (g.land == 1 && w->kind == 0x0F)
            wr_le16(g.raw + 0x2B66, (uint16_t)(rd_le16(g.raw + 0x2B66) + 1));   /* 0x6BA9E */
        /* fall through */
    case 7: case 0x1A: fn = tree_struck; break;
    case 0xC: case 0xD: case 0xE: fn = building_struck; break;
    default: break;
    }
    if (fn) {
        if (o->kind != 7 && o->kind != 0x1A)
            snd_queue(snd(g_snd_game, 8), 0, 0, 3);     /* 0x231EC */
        object_destroyed(o);
        fn(o);
    }
    if (!(o->flags & 0x0004))
        o->flags &= (uint16_t)~OF_AFTER;
    else {
        o->flags &= (uint16_t)~OF_DONE;
        if (o->life)
            o->life--;
    }
}

/* collide 6 (0x2321C): blasts and other weapons that damage what they touch */
void blast_collide(Obj *self, Obj *other)
{
    unsigned dmg = 0, k = other->kind;
    int c, r;
    if (other->think == 3) {
        other->flags |= 0xC0;
        other->life = 0;
        return;
    }
    if (k > 0x1A || other->life == 0)
        return;
    if (other->think == 9) {
        if (k != 0x15 || self->after == 0x0D ||
            world_to_cell(other->x, other->y >> 1, &c, &r) < 0 || cell_kind(c, r) != 6)
            return;
    }
    if (!(other->flags & OF_LIFEDOWN) && other != &g_obj[g_chauncey]) {
        if (self->kind == 0x19) {
            if (k < 0x10 || k > 0x17)
                dmg = 0x140;
        } else if (self->kind == 0x0F) {
            if ((k > 6 && k < 9) || (k > 0xB && k < 0xF) || k == 2 ||
                ((k == 4 || k == 3) && !(other->flags & OF_LIFEDOWN)))
                dmg = self->after == 0x16 ? 0x140 : 0x28;
        } else if (k == 2)
            dmg = (uint16_t)other->life;
        else if (k != 6)
            dmg = 0x140;
        if (self->kind == 0x0F && (k == 4 || k == 3) && (other->raw[0x17] & 0x80) &&
            !(other->flags & OF_LIFEDOWN))
            other->raw[0x17] &= 0x7F;
        if (dmg) {
            if (dmg < (uint16_t)other->life)
                other->life = (int16_t)(other->life - dmg);
            else
                struck_down(self, other);
        }
    }
    if (self->kind != 0x19 && self->after != 0x16) {
        self->life = 0;
        self->flags |= 0x440;
    }
}

/* 0x18BD8: the object is gone from its cell and dies (life 0, counting down) */
void object_destroyed(Obj *o)
{
    int c, r;
    world_to_cell(o->x, o->y >> 1, &c, &r);
    g.occ[r + 2][c + 2] = 0;
    if (o->kind > 4 && o->kind < 7)
        wall_neighbours(o->kind, c, r, 1);
    if ((g.flags & 0x40) && !(g.flags & 0x80000000u) && o->kind >= 2 && o->kind <= 8) {
        /* sold in the placement view: the count goes down, money comes back */
        static const uint8_t ofs[9] = { 0, 0, 0x10, 0x24, 0x26, 0x28, 0x2A, 0x22, 0x20 };
        static const uint8_t back[9] = { 0, 0, 100, 30, 60, 5, 20, 1, 5 };
        uint8_t *p = g.raw_extra + ofs[o->kind];
        wr_le16(p, (uint16_t)(rd_le16(p) - 1));
        if (o->kind == 8 && g.land == 1) {
            wr_le16(g.raw + 0x2B66, (uint16_t)(rd_le16(g.raw + 0x2B66) + 1));
            if (g.season != 0 && rd_le16(g.raw + 0x2B7C) > 1 && !(rnd() & 1)) {
                wr_le16(g.raw + 0x2B7C, (uint16_t)(rd_le16(g.raw + 0x2B7C) - 1));
                heart_spawn(o);         /* 0x130C8: a heart of the top life flies off */
                snd_queue(snd(snd_land_bank(), 2), 0, 0, 3);
            }
        }
        money_add(back[o->kind]);
        snd_queue(snd(SND_UI, 6), 0, 0, 2);             /* 0x18D77 */
    }
    o->life = 0;
    o->flags |= OF_LIFEDOWN;
}

/* 0x26D18 for buildings (kinds 0x0C..0x0E): the ruin left behind, think 10 */
void building_wreck(const Obj *b)
{
    int k = obj_alloc();
    Obj *o;
    uint32_t rv;
    if (k < 0)
        return;
    o = &g_obj[k];
    o->raw_len = 0x34;
    o->nparts = 2;
    o->flags = 0x0B18;
    o->x = b->x;
    o->y = b->y;
    o->kind = b->kind;
    o->life = 0x78;
    obj_set_timer(o, 0x14);
    rv = rnd();
    o->part[1] = part_with_frame(part_with_frame(g_anim_pair, 0), (rv & 1) << 3);
    o->shape = part_prev(part_with_frame(g_anim_pair + 1, 0));
    o->think = 0x0A;
    o->coll = 3;
    o->flags |= OF_MOVED;
    obj_link_after(k, g_obj_cur);
}

/* 0x18DC4: the starting life of a placed object of its kind */
static void life_of_kind(Obj *o)
{
    switch (o->kind) {
    case 2: case 0x0E: o->life = 0x500; break;
    case 5: o->life = 0x1E0; break;
    case 6: o->life = 0x12C0; break;
    case 7: o->life = 1; break;
    case 8: o->life = 0xA0; break;
    case 0x0C: o->life = 0x280; break;
    case 0x0D: o->life = 0x140; break;
    default: break;
    }
}

/* 0x26D18: what a hordling was eating comes back when it dies (kind in +0x17 bits 4-7):
   a cow, a guard or kind 4 standing again in its cell, a building as a ruin. For other
   objects their own kind. */
void eaten_restore(const Obj *src)
{
    unsigned kind = src->kind >= 0x10 && src->kind < 0x18 ? (unsigned)(src->raw[0x17] >> 4)
                                                          : src->kind;
    int k, c, r;
    Obj *o;
    if (kind == 0 || kind == 1)
        return;
    if (kind >= 0x0C && kind <= 0x0E) {
        Obj b = *src;
        b.kind = (uint8_t)kind;
        building_wreck(&b);
        return;
    }
    switch (kind) {
    case 2:
        k = cow_new(1);
        break;
    case 3: case 4:
        k = guard_make(kind, 1);
        break;
    default:
        return;
    }
    if (k == OBJ_NONE)
        return;
    o = &g_obj[k];
    obj_set_period(o, rnd() % 20 + 40);
    o->flags |= OF_MOVED;
    if (o->coll == 0)
        o->coll = 3;
    o->death = 2;
    o->kind = (uint8_t)kind;
    o->x = src->x;
    o->y = src->y;
    life_of_kind(o);
    world_to_cell(o->x, o->y >> 1, &c, &r);
    g.occ[r + 2][c + 2] = (uint8_t)kind;
    obj_link_after(k, g_obj_cur);
}

/* coll 5 / 8 (0x22F50): the sword's hit shape and thrown things */
void weapon_collide(unsigned t, Obj *self, CollBlk *sb, Obj *other, CollBlk *ob)
{
    int c, r;
    if (self->kind == 0x0F && self->coll != 8 && g_obj[g_chauncey].think != 0x0F) {
        self->flags |= 0x40;
        self->life = 0;
    }
    if (other->kind > 0x17)
        return;
    if (t < 2 && !(self->flags & OF_MOVED))
        return;
    if (other->think == 9) {
        if (other->kind != 0x15)
            return;
        if (world_to_cell(other->x, other->y >> 1, &c, &r) < 0 || cell_kind(c, r) != 6)
            return;
    }
    hit_spark(self, sb, other, ob);
    if (self->kind == 0x0F && (other->kind == 3 || other->kind == 4) && (other->raw[0x17] & 0x80) &&
        !(other->flags & OF_LIFEDOWN))
        other->raw[0x17] &= 0x7F;
}

/* 0x22DF8: a spark (small object, think 5) where the weapon's path from its position to
   the target's meets the target's shape */
void hit_spark(const Obj *w, const CollBlk *wb, const Obj *o, const CollBlk *ob)
{
    uint32_t spark = part_with_frame(part_with_frame(SET_CHAUNCEY + 1, 0),
                                     (unsigned)(anim_count(SET_CHAUNCEY + 1) - 0x17));  /* 0x7ECF8 */
    uint32_t part = spark;
    Blk A, B;
    int k = obj_alloc();
    Obj *s;
    if (k < 0)
        return;
    s = &g_obj[k];
    s->raw_len = 0x34;
    s->nparts = 2;
    s->flags = 0x13D8;
    A.x = ob->x; A.y = ob->y; A.px = wb->x; A.py = wb->y;
    B.x = ob->x; B.y = ob->y; B.px = ob->x; B.py = ob->y;
    if (anim_frame(spark, &A.f) && o->shape && anim_frame(o->shape, &B.f))
        sweep(&A, &B, 0x101);
    s->x = A.x;
    s->y = (int16_t)(A.y * 2);
    s->think = 5;
    obj_set_timer(s, 0x14);
    if (o->think != 9)
        s->z = 0x3C;
    if (w->kind >= 0x10 && w->kind <= 0x17 && o->kind >= 0x0C && o->kind <= 0x0E &&
        o->think != 0x0A) {
        part = part_prev(part_with_frame(g_anim_proj + 1, 0));
        s->life = (int16_t)anim_count(PART_SET(part));
    } else if (w->coll == 8) {
        part = part_with_frame(g_obj[g_chauncey].part[2], 7);
        s->life = (int16_t)(anim_count(PART_SET(part)) - 8);
    } else {
        /* + the screen slot's colour effect (0x6BC3C), the renderer's business */
        s->life = 10;
    }
    s->part[1] = part;
    obj_link(k, OBJ_NONE);
}

/* 0x23024: the sword swing's hit shape, following Chauncey for 8 steps (think 0x0F) */
void sword_spawn(void)
{
    const Obj *ch = &g_obj[g_chauncey];
    int k = obj_alloc();
    Obj *o;
    if (k < 0)
        return;
    o = &g_obj[k];
    o->raw_len = 0x34;              /* small object */
    o->nparts = 0;
    o->flags = 0x3B98;
    o->life = 8;
    o->x = ch->x;
    o->y = ch->y;
    o->shape = part_prev(ch->shape);
    o->z = (int16_t)(ch->height >> 1);
    o->height = 8;
    o->think = 0x0F;
    o->coll = 5;
    o->kind = 0x0F;
    obj_link(k, OBJ_NONE);
    snd_queue(snd(g_snd_game, 0), 0, 0, 2);
}

/* think 0x0F of anything but Chauncey (0x12A5C): stays on Chauncey's previous position */
void sword_think(Obj *o)
{
    const Obj *ch = &g_obj[g_chauncey];
    if (o->flags & OF_DYING)
        return;
    if (o->x == ch->px && o->y == ch->py)
        return;
    o->flags |= OF_MOVED;
    o->x = ch->px;
    o->y = ch->py;
}

/* death 2 (0x18E18): crops, buildings and the like stay as their remains (life 1, no
   handlers, out of the collisions) */
void static_death(Obj *o)
{
    if (o->kind < 0x0C || o->kind > 0x0E) {
        obj_calc_height(o);
        o->flags |= OF_MOVED;
    }
    o->flags &= (uint16_t)~0x0088;
    o->life = 1;
    o->think = 0;
    o->death = 0;
    if (rd_le16(o->raw + 0x1E) != 0xFFFF) {
        obj_set_parts(o, 1, o->part[0], 0);
        o->part[0] = 0;
    }
    o->flags |= 0x40;
}

static void rect_of(const Blk *b, Rect *r)
{
    r->x = (int16_t)(b->x - b->f.x);
    r->y = (int16_t)(b->y - b->f.y);
    r->w = (int16_t)b->f.w;
    r->h = (int16_t)b->f.h;
}

/* static block of object o at its position with the frame of `part` */
static int blk_static(const Obj *o, uint32_t part, Blk *b)
{
    b->t = 0;
    b->x = b->px = o->x;
    b->y = b->py = (int16_t)(o->y >> 1);
    return part && anim_frame(part, &b->f);
}

/* 0x11208: moves object k to its place in the list (head = front, larger y first).
   Objects with any of `mask` in their flags are passed over. Where k's shape meets
   another one (z ranges, frame rectangles, pixels) the higher top (z + height) goes in
   front; where the rectangles meet but not the pixels, the direction between them
   decides. Returns the last object whose shape k overlaps, OBJ_NONE for none. */
int obj_resort(int k, unsigned mask)
{
    Obj *o = &g_obj[k];
    Blk A, B;
    Rect ro, rq, rx;
    int p, at = -1, frozen = 0, hit = OBJ_NONE, ok_o;
    int dep;
    uint32_t spark = 0;
    if ((o->flags & OF_DYING) && o->height == 0)
        obj_calc_height(o);
    dep = (int16_t)(o->y - o->z);
    p = o->up;
    while (p != OBJ_NONE && ((g_obj[p].flags & mask) ||
                             (int16_t)(g_obj[p].y - g_obj[p].z) - dep < 0x81))
        p = g_obj[p].up;
    obj_unlink(k);
    if (p == OBJ_NONE)
        p = g_obj_head;
    ok_o = o->nparts && blk_static(o, o->shape, &A);
    if (ok_o)
        rect_of(&A, &ro);
    if (mask == 0x10)
        spark = part_with_frame(part_with_frame(SET_CHAUNCEY + 1, 0),
                                (unsigned)(anim_count(SET_CHAUNCEY + 1) - 0x17));   /* 0x7ECF8 */
    for (;;) {
        Obj *q;
        int16_t s;
        if (p == OBJ_NONE)
            break;
        q = &g_obj[p];
        if ((q->flags & OF_DYING) && ((o->flags ^ q->flags) & 1))
            break;
        if (!(q->flags & mask)) {
            if (ok_o && q->nparts && blk_static(q, q->shape, &B) &&
                q->z < o->z + o->height && o->z < q->z + q->height) {
                rect_of(&B, &rq);
                if (rect_test(&ro, &rq, &rx)) {
                    uint32_t apart = mask == 0x10 ? spark : o->shape;
                    int angle_path;
                    if (mask == 0x10 && !((q->flags | o->flags) & 0x40))
                        angle_path = 1;
                    else {
                        Blk a, b = B;
                        angle_path = !blk_static(o, apart, &a) || !sweep(&a, &b, 1);
                        if (!angle_path) {
                            int16_t d = (int16_t)((o->height + o->z) - (q->height + q->z));
                            hit = p;
                            if (d < 1) {
                                if (!frozen && d < 0)
                                    at = q->down;
                                goto tail;
                            }
                        }
                    }
                    if (angle_path) {
                        unsigned a6 = (vel_angle((int16_t)(o->x - q->x), (int16_t)(o->y - q->y)) + 8) & 0x3F;
                        if (a6 < 0x11) {
                            if (!frozen)
                                at = q->down;
                            goto tail;
                        }
                        if (a6 < 0x20 || a6 > 0x30) {
                            Blk a, b = B;
                            if (!(q->flags & 0x40))
                                apart = o->shape;
                            b.y = (int16_t)(b.y - rq.h);
                            if (blk_static(o, apart, &a) && sweep(&a, &b, 0x101)) {
                                if (!frozen)
                                    at = q->down;
                                goto tail;
                            }
                        }
                    }
                    if (mask == 0x10)
                        break;
                    frozen = 1;
                }
            }
tail:
            s = (int16_t)(o->y - q->y);
            if (s < 0) {
                if (!frozen)
                    at = q->down;
            } else {
                if (!frozen && at == -1)
                    at = p;
                if (s > 0x80)
                    break;
            }
        }
        p = q->down;
    }
    if (at == -1)
        at = p;
    obj_link(k, at);
    return hit;
}

/* 0x11654: moves object k out of the shapes it overlaps, as if it came from (dx, dy/2)
   away (y halved) and stopped at the first contact; once, or until it is free. */
int obj_push_apart(int k, int dx, int dy, int repeat)
{
    Obj *o = &g_obj[k];
    int n = 0, q;
    while ((q = obj_resort(k, 0xC0)) != OBJ_NONE) {
        Blk A, B;
        if (++n != 1 && !repeat)
            break;
        if (n > 64)                     /* the original would loop for ever */
            break;
        if (!blk_of(o, &A) || !blk_of(&g_obj[q], &B))
            break;
        A.px = (int16_t)(A.x + dx); A.py = (int16_t)(A.y + dy);
        B.px = B.x; B.py = B.y;
        sweep(&A, &B, 0x101);
        o->x = A.x;
        o->y = (int16_t)(A.y * 2);
    }
    o->flags |= OF_MOVED;
    return n;
}
