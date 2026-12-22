#include "pkg.h"
#include "../core/le.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Header: u16 flag, u32 end of group block, u32, u32, u16 count, u8 extra ids, u32 first data.
   Entries (8 bytes each) at 0x16: u32 id (low byte = number of groups, bits 8-20 = objects),
   u32 offset (low 24 bits). The group block at 0x16 + 8 * count + 2 * extra holds, per
   resource, the group descriptors (u32 kind | first << 8 | count << 21) and the object sizes
   (u16, in units of 4 bytes). Objects follow each other in the resource. */

static int read_at(Pkg *pk, uint32_t off, void *dst, uint32_t n)
{
    FILE *f = (FILE *)pk->file;
    if (fseek(f, (long)off, SEEK_SET) != 0)
        return -1;
    return fread(dst, 1, n, f) == n ? 0 : -1;
}

int pkg_open(Pkg *pk, const char *path)
{
    uint8_t hdr[0x16];
    uint8_t *tab = NULL;
    uint32_t tab_end, i, p;

    memset(pk, 0, sizeof(*pk));
    strncpy(pk->path, path, sizeof(pk->path) - 1);
    pk->file = fopen(path, "rb");
    if (!pk->file)
        return -1;
    fseek((FILE *)pk->file, 0, SEEK_END);
    pk->file_size = (uint32_t)ftell((FILE *)pk->file);
    if (read_at(pk, 0, hdr, sizeof(hdr)))
        goto fail;
    tab_end = rd_le32(hdr + 0x06);
    pk->count = rd_le16(hdr + 0x0E);
    if (tab_end > pk->file_size || pk->count == 0 || pk->count > 4096)
        goto fail;
    tab = (uint8_t *)malloc(tab_end);
    if (!tab || read_at(pk, 0, tab, tab_end))
        goto fail;
    pk->res = (PkgRes *)calloc(pk->count, sizeof(PkgRes));
    if (!pk->res)
        goto fail;
    p = 0x16 + 8u * pk->count + 2u * hdr[0x10];
    for (i = 0; i < pk->count; i++) {
        PkgRes *r = &pk->res[i];
        uint32_t id = rd_le32(tab + 0x16 + 8 * i);
        uint32_t k, off = 0;
        r->offset = rd_le32(tab + 0x1A + 8 * i) & 0xFFFFFFu;
        r->ngroups = (uint8_t)id;
        r->nobjects = (uint16_t)((id >> 8) & 0x1FFF);
        if (p + 4u * r->ngroups + 2u * r->nobjects > tab_end)
            goto fail;
        r->groups = (PkgGroup *)calloc(r->ngroups ? r->ngroups : 1, sizeof(PkgGroup));
        r->obj_offset = (uint32_t *)calloc(r->nobjects ? r->nobjects : 1, sizeof(uint32_t));
        r->obj_size = (uint32_t *)calloc(r->nobjects ? r->nobjects : 1, sizeof(uint32_t));
        if (!r->groups || !r->obj_offset || !r->obj_size)
            goto fail;
        for (k = 0; k < r->ngroups; k++, p += 4) {
            uint32_t g = rd_le32(tab + p);
            r->groups[k].kind = (uint8_t)g;
            r->groups[k].first = (uint16_t)((g >> 8) & 0x1FFF);
            r->groups[k].count = (uint16_t)(g >> 21);
        }
        for (k = 0; k < r->nobjects; k++, p += 2) {
            r->obj_offset[k] = off;
            r->obj_size[k] = 4u * rd_le16(tab + p);
            off += r->obj_size[k];
        }
        r->size = off;
    }
    free(tab);
    return 0;
fail:
    free(tab);
    pkg_close(pk);
    return -1;
}

void pkg_close(Pkg *pk)
{
    int i;
    if (pk->res) {
        for (i = 0; i < pk->count; i++) {
            free(pk->res[i].groups);
            free(pk->res[i].obj_offset);
            free(pk->res[i].obj_size);
            free(pk->res[i].data);
        }
        free(pk->res);
    }
    if (pk->file)
        fclose((FILE *)pk->file);
    memset(pk, 0, sizeof(*pk));
}

const uint8_t *pkg_res(Pkg *pk, int index)
{
    PkgRes *r;
    if (index < 0 || index >= pk->count)
        return NULL;
    r = &pk->res[index];
    if (!r->data) {
        if (r->offset + r->size > pk->file_size)
            return NULL;
        r->data = (uint8_t *)malloc(r->size ? r->size : 1);
        if (!r->data)
            return NULL;
        if (read_at(pk, r->offset, r->data, r->size)) {
            free(r->data);
            r->data = NULL;
        }
    }
    return r->data;
}

const uint8_t *pkg_asset(Pkg *pk, uint32_t id, uint32_t *size)
{
    int res = (int)(id >> 21) - 1;
    unsigned kind = id & 0xFF, num = (id >> 8) & 0x1FFF;
    unsigned k, obj = 0;
    const uint8_t *d;
    PkgRes *r;

    if (res < 0 || res >= pk->count)
        return NULL;
    r = &pk->res[res];
    for (k = 0; k < r->ngroups; k++) {
        const PkgGroup *g = &r->groups[k];
        if (g->kind == kind) {
            if (num < g->first || num >= (unsigned)g->first + g->count)
                return NULL;
            obj += num - g->first;
            break;
        }
        obj += g->count;
    }
    if (k == r->ngroups || obj >= r->nobjects)
        return NULL;
    d = pkg_res(pk, res);
    if (!d)
        return NULL;
    if (size)
        *size = r->obj_size[obj];
    return d + r->obj_offset[obj];
}

int pkg_blob_count(const uint8_t *obj)
{
    return rd_le16(obj + 4);
}

const uint8_t *pkg_blob(const uint8_t *obj, int i, uint32_t *size)
{
    int n = rd_le16(obj + 4), k;
    uint32_t off = 4 + 2 + 4 + 4u * (uint32_t)n;
    if (i < 0 || i >= n)
        return NULL;
    for (k = 0; k < i; k++)
        off += rd_le32(obj + 10 + 4 * k);
    if (size)
        *size = rd_le32(obj + 10 + 4 * i);
    return obj + off;
}
