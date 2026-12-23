#include "anim.h"
#include "assets.h"

#include <string.h>

static uint32_t reg_id[ANIM_MAX + 1];
static const uint8_t *reg_set[ANIM_MAX + 1];
static int reg_count;
unsigned g_anim_proj, g_anim_items, g_anim_pair, g_anim_guard, g_anim_cow, g_anim_wall;
unsigned g_anim_piece, g_anim_land6, g_anim_house, g_anim_tree, g_anim_vill, g_anim_weed;
HordeMod g_hmod[HMOD_MAX];
static void reg_run(uint32_t id, int n);

/* 0x2A068: three sets of a hordling module and its frame numbers */
static void reg_module(int m, uint32_t id, unsigned walk, unsigned b, unsigned swim)
{
    g_hmod[m].base = (unsigned)reg_count + 1;
    g_hmod[m].walk = (uint16_t)walk;
    g_hmod[m].b = (uint16_t)b;
    g_hmod[m].swim = (uint16_t)swim;
    reg_run(id, 3);
}

static void reg(uint32_t id)
{
    if (reg_count < ANIM_MAX) {
        reg_count++;
        reg_id[reg_count] = id;
        reg_set[reg_count] = pkg_asset(&ga.pkg, id, 0);
    }
}

/* n sets with consecutive numbers starting at id */
static void reg_run(uint32_t id, int n)
{
    int i;
    for (i = 0; i < n; i++)
        reg(id + ((uint32_t)i << 8));
}

/* per land: 0x1B020 (two runs), 0x270EC, 0x26824(0) */
static const uint32_t land_run5[5]  = { 0x3804201, 0x3C05A01, 0x4207501, 0x4A09101, 0x520AE01 };
static const uint32_t land_run8[5]  = { 0x3804701, 0x3C05F01, 0x4207A01, 0x4A09601, 0x520B301 };
static const uint32_t land_run6[5]  = { 0x3805101, 0x3C06901, 0x4208401, 0x4A0A001, 0x520BD01 };
static const uint32_t land_pair[5]  = { 0x3804F01, 0x3C06701, 0x4208201, 0x4A09E01, 0x520BB01 };
/* 0x26824(1) at the start of land_run: the villagers of the placement view (0x824AE) */
static const uint32_t land_vill[5]  = { 0x3A05701, 0x3E06F01, 0x4408A01, 0x4C0A701, 0x540C301 };

unsigned g_anim_hflags;

int anim_register_land(int land, unsigned hflags)
{
    reg_count = 0;
    g_anim_hflags = hflags;
    if (land < 0 || land > 4)
        return -1;
    /* once per program (0x102A8): Chauncey 0x13A94, projectiles 0x2422C + 0x1F044,
       0x17328, 0x17738, 0x25C0C, 0x262D8, 0x19938 */
    reg_run(0x2201001, 9);
    g_anim_proj = (unsigned)reg_count + 1;     /* 0x7FD88 (0x2422C) */
    reg(0x2401901); reg(0x2401A01); reg(0x2401E01); reg(0x2401F01); reg(0x2402001);
    g_anim_items = (unsigned)reg_count + 1;    /* 0x7FD40 (0x1F044) */
    reg_run(0x2401B01, 3);
    g_anim_wall = (unsigned)reg_count + 1;     /* 0x7EDC4 (0x17328): walls, 3 sets per kind */
    reg_run(0x2E02901, 6);
    g_anim_cow = (unsigned)reg_count + 1;      /* 0x7EDC8 (0x17738) */
    reg(0x3002F01); reg(0x3003201); reg(0x3003301); reg(0x3003001); reg(0x3003101);
    g_anim_guard = (unsigned)reg_count + 1;    /* 0x824A4 (0x25C0C) */
    reg_run(0x3203401, 3);
    reg_run(0x3403701, 3);
    g_anim_weed = (unsigned)reg_count + 1;     /* 0x7EDD8 (0x19938): kind 0x1A */
    reg_run(0x2402101, 3);
    /* land (0x1B020) */
    g_anim_house = (unsigned)reg_count + 1;    /* 0x7EDBC (0x16B8C) */
    reg_run(land_run5[land], 5);
    g_anim_tree = (unsigned)reg_count + 1;     /* 0x7EDC0 (0x17098) */
    reg_run(land_run8[land], 8);
    g_anim_land6 = (unsigned)reg_count + 1;    /* 0x824B0: first of the 6 sets */
    reg_run(land_run6[land], 6);
    g_anim_pair = (unsigned)reg_count + 1;     /* 0x824AC (0x26824) */
    reg_run(land_pair[land], 2);
    if (land == 3) {
        g_anim_piece = (unsigned)reg_count + 1;
        reg(0x4A0A601);                 /* 0x2F8CC */
    }
    /* hordlings and friends (0x16548): three sets per enabled kind (0x2A068) */
    memset(g_hmod, 0, sizeof g_hmod);
    if (hflags & 1)
        reg_module(0, 0x2C02601, 0xA0, 0xB2, 0xC8);
    if (hflags & 2)
        reg_module(1, 0x560C501, 0xA0, 0xB2, 0xB6);
    if (hflags & 4)
        reg_module(2, 0x580C801, 0x50, 0x62, 0x78);
    if ((hflags & 0x10) && land == 2)
        reg_module(5, 0x4608C01, 0xA0, 0xB2, 0xC8);
    if ((hflags & 0x10) && land == 3)
        reg_module(6, 0x4E0A901, 0x50, 0x62, 0x78);
    if (hflags & 8)
        reg_module(3, 0x5A0CB01, 0xC5, 0xD7, 0xED);       /* 0x255FC; base = 0x824A0 */
    if ((hflags & 0x10) && land == 1)
        reg_module(4, 0x4007101, 0x60, 0x72, 0x88);       /* 0x27910 */
    if ((hflags & 0x10) && land == 4)
        reg_module(7, 0x5C0CE01, 0xA0, 0xB2, 0);          /* 0x29B14 */
    g_anim_vill = (unsigned)reg_count + 1;
    reg_run(land_vill[land], 2);
    return 0;
}

int anim_frame_of_set(uint32_t id, unsigned n, Frame *f)
{
    unsigned idx = id & 0xFFFF, cnt;
    if (idx == 0 || (int)idx > reg_count || !reg_set[idx])
        return 0;
    cnt = (unsigned)sprite_count(reg_set[idx]);
    if (cnt == 0)
        return 0;
    return sprite_frame(reg_set[idx], (int)(n % cnt), f) == 0;
}

int anim_count(unsigned idx)
{
    if (idx == 0 || (int)idx > reg_count || !reg_set[idx])
        return 0;
    return sprite_count(reg_set[idx]);
}

int anim_frame(uint32_t id, Frame *f)
{
    return anim_frame_of_set(id, id >> 16, f);
}
