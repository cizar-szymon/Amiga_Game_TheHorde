/* HORDE.PKG resource archive (docs/FORMATS.md). Objects are addressed like in the game:
   asset id = resource << 21 | number << 8 | kind, resource 1-based, the number is the
   global number of the object within its kind (each resource lists, per kind, the first
   number and the count). Kinds: 1 sprite set or font, 2 CD-audio reference, 3 blob list. */
#ifndef HORDE_PKG_H
#define HORDE_PKG_H

#include <stdint.h>

#define ASSET_ID(res, num, kind) (((uint32_t)(res) << 21) | ((uint32_t)(num) << 8) | (uint32_t)(kind))
#define ASSET_SPRITES 1
#define ASSET_CDA     2
#define ASSET_BLOBS   3

typedef struct {
    uint8_t  kind;
    uint16_t first;
    uint16_t count;
} PkgGroup;

typedef struct {
    uint32_t  offset;     /* file offset of the resource */
    uint32_t  size;
    uint8_t   ngroups;
    uint16_t  nobjects;
    PkgGroup *groups;
    uint32_t *obj_offset; /* per object, relative to the resource */
    uint32_t *obj_size;
    uint8_t  *data;       /* loaded resource or NULL */
} PkgRes;

typedef struct {
    char     path[512];
    void    *file;        /* FILE * */
    uint32_t file_size;
    uint16_t count;
    PkgRes  *res;
} Pkg;

int  pkg_open(Pkg *pk, const char *path);   /* 0 = ok */
void pkg_close(Pkg *pk);
/* Loads (once) and returns the resource data, index 0-based. */
const uint8_t *pkg_res(Pkg *pk, int index);
/* Object by asset id; size optional. NULL if missing. */
const uint8_t *pkg_asset(Pkg *pk, uint32_t id, uint32_t *size);

/* Blob list object: number of blobs and pointer/size of blob i. */
int pkg_blob_count(const uint8_t *obj);
const uint8_t *pkg_blob(const uint8_t *obj, int i, uint32_t *size);

#endif
