#include "exe.h"
#include "../core/le.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EXE_OBJS 4
static uint8_t *g_obj[EXE_OBJS];
static uint32_t g_obj_base[EXE_OBJS], g_obj_size[EXE_OBJS];
static int g_nobj;

static long find_le(const uint8_t *d, long n)
{
    long p;
    for (p = 0; p + 0x84 < n; p++) {
        if (d[p] == 'L' && d[p + 1] == 'E' && d[p + 2] == 0 && d[p + 3] == 0) {
            uint16_t cpu = rd_le16(d + p + 8);
            if (cpu >= 1 && cpu <= 3 && rd_le32(d + p + 0x28) == 0x1000)
                return p;
        }
    }
    return -1;
}

/* loaded object holding linear address a, -1 for none */
static int obj_of(uint32_t a, uint32_t len)
{
    int i;
    for (i = 0; i < g_nobj; i++)
        if (a >= g_obj_base[i] && a - g_obj_base[i] + len <= g_obj_size[i])
            return i;
    return -1;
}

/* 32-bit offset fixups (source type 7) of the loaded objects: the pointer tables in the
   data object (names of lands and seasons, ...) hold linear addresses after this */
static void apply_fixups(const uint8_t *d, long n, long le, uint32_t npages, uint32_t psize,
                         uint32_t objtab, uint32_t nobj)
{
    uint32_t fpt = rd_le32(d + le + 0x68), frt = rd_le32(d + le + 0x6C), pg, i;
    for (pg = 1; pg <= npages; pg++) {
        uint32_t start, end, page_lin = 0, p;
        int found = 0;
        if (le + (long)fpt + 4L * (long)pg + 4 > n)
            return;
        start = rd_le32(d + le + fpt + 4 * (pg - 1));
        end = rd_le32(d + le + fpt + 4 * pg);
        for (i = 0; i < nobj && !found; i++) {
            const uint8_t *o = d + le + objtab + 24 * i;
            uint32_t pidx = rd_le32(o + 12), pcnt = rd_le32(o + 16);
            if (pg >= pidx && pg < pidx + pcnt) {
                page_lin = rd_le32(o + 4) + (pg - pidx) * psize;
                found = 1;
            }
        }
        if (!found)
            continue;
        p = frt + start;
        while (p < frt + end && le + (long)p + 16 < n) {
            const uint8_t *q = d + le;
            uint8_t src = q[p], flg = q[p + 1];
            uint32_t cnt = 1, tobj, toff = 0, target, k;
            long offs_at = -1;
            int16_t one = 0;
            p += 2;
            if (src & 0x20)
                cnt = q[p++];
            else {
                one = (int16_t)rd_le16(q + p);
                p += 2;
            }
            if (flg & 3)
                return;                 /* imports: not in this EXE */
            if (flg & 0x40) {
                tobj = rd_le16(q + p);
                p += 2;
            } else
                tobj = q[p++];
            if ((src & 0x0F) != 2) {
                if (flg & 0x10) {
                    toff = rd_le32(q + p);
                    p += 4;
                } else {
                    toff = rd_le16(q + p);
                    p += 2;
                }
            }
            if (src & 0x20) {
                offs_at = (long)p;
                p += 2 * cnt;
            }
            if (tobj < 1 || tobj > nobj)
                continue;
            target = rd_le32(d + le + objtab + 24 * (tobj - 1) + 4) + toff;
            if ((src & 0x0F) != 7)
                continue;
            for (k = 0; k < cnt; k++) {
                int16_t so = offs_at >= 0 ? (int16_t)rd_le16(q + offs_at + 2 * k) : one;
                uint32_t at = page_lin + (uint32_t)(int32_t)so;
                int oi = obj_of(at, 4);
                if (oi >= 0)
                    wr_le32(g_obj[oi] + (at - g_obj_base[oi]), target);
            }
        }
    }
}

int exe_load(const char *path)
{
    FILE *f = fopen(path, "rb");
    uint8_t *d;
    long n, le, file_base;
    uint32_t npages, psize, lastp, datapages, objtab, nobj, i;
    int ok = -2;

    if (!f)
        return -1;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    d = (uint8_t *)malloc((size_t)n);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(d);
        return -1;
    }
    fclose(f);
    le = find_le(d, n);
    if (le < 0)
        goto done;
    npages = rd_le32(d + le + 0x14);
    psize = rd_le32(d + le + 0x28);
    lastp = rd_le32(d + le + 0x2C);
    datapages = rd_le32(d + le + 0x80);
    objtab = rd_le32(d + le + 0x40);
    nobj = rd_le32(d + le + 0x44);
    /* bound EXE: the data page offset is relative to the embedded LE file */
    file_base = n - (long)(datapages + (npages - 1) * psize + lastp);
    if (file_base < 0)
        file_base = 0;
    /* code object (0x10000: small tables inside functions) and data object (0x60000) */
    for (i = 0; i < nobj && g_nobj < EXE_OBJS; i++) {
        const uint8_t *o = d + le + objtab + 24 * i;
        uint32_t vsize = rd_le32(o), base = rd_le32(o + 4);
        uint32_t pidx = rd_le32(o + 12), pcnt = rd_le32(o + 16), k, size;
        uint8_t *m;
        if (base != EXE_DATA_BASE && base != EXE_CODE_BASE)
            continue;
        size = (vsize + 0xFFF) & ~0xFFFu;
        m = (uint8_t *)calloc(1, size);
        if (!m)
            goto done;
        g_obj[g_nobj] = m;
        g_obj_base[g_nobj] = base;
        g_obj_size[g_nobj++] = size;
        for (k = 0; k < pcnt; k++) {
            uint32_t pg = pidx + k;
            long off = file_base + (long)datapages + (long)(pg - 1) * (long)psize;
            uint32_t len = pg == npages ? lastp : psize;
            if (off + (long)len > n || (k + 1) * psize > size)
                goto done;
            memcpy(m + k * psize, d + off, len);
        }
        /* identity check: the CD build has "horde.ini" at 0x600A4 */
        if (base == EXE_DATA_BASE && memcmp(m + 0xA4, "horde.ini", 9) == 0)
            ok = 0;
    }
    if (ok == 0)
        apply_fixups(d, n, le, npages, psize, objtab, nobj);
done:
    free(d);
    if (ok != 0)
        exe_free();
    return ok;
}

void exe_free(void)
{
    int i;
    for (i = 0; i < g_nobj; i++)
        free(g_obj[i]);
    g_nobj = 0;
}

const uint8_t *exe_data(uint32_t addr, uint32_t len)
{
    int i;
    for (i = 0; i < g_nobj; i++)
        if (addr >= g_obj_base[i] && addr - g_obj_base[i] + len <= g_obj_size[i])
            return g_obj[i] + (addr - g_obj_base[i]);
    return NULL;
}
