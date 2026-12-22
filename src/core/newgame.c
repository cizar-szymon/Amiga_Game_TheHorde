#include "segue.h"
#include "title.h"
#include "newgame.h"
#include "tax.h"
#include "shop.h"
#include "savegame.h"
#include "game.h"
#include "campaign.h"
#include "assets.h"
#include "anim.h"
#include "object.h"
#include "step.h"
#include "hud.h"
#include "rnd.h"
#include "season.h"
#include "msgbox.h"
#include "le.h"

int newgame_start(int land, uint32_t seed, int place)
{
    game_new();
    g.flags |= g_options;               /* the options menu's settings (horde.ini) */
    g.land = (uint16_t)land;
    rnd_seed(seed);
    if (assets_load_land(land) || anim_register_land(land, 0) || land_new((unsigned)land))
        return -1;
    if (land > 0) {
        /* test start on a later land: what land 0 gives (Chauncey's life, money) */
        wr_le16(g.raw + 0x2B7C, 0x2A);
        g.money = 0x19;
    }
    step_reset();
    step_begin_land();
    phase_begin();
    if (anim_register_land(land, g.raw_extra[0x5A]))
        return -1;
    if (place >= 0)
        wr_le16(g.raw_extra, (uint16_t)place);
    hud_update();
    return 0;
}

static long labs32(long v) { return v < 0 ? -v : v; }

uint32_t newgame_bot(void)
{
    const Obj *c;
    int k, best = -1, dx, dy, sx, sy;
    long bd = 0;
    uint32_t w;
    if (g_chauncey < 0 || g_segue || g_msgbox || g_report || g_tax || g_shop || g_saves)
        return (g_step & 8) ? 0x90000u : 0;
    c = &g_obj[g_chauncey];
    for (k = g_obj_head; k != OBJ_NONE; k = g_obj[k].down) {
        const Obj *o = &g_obj[k];
        long d;
        if (o->kind < 0x10 || o->kind >= 0x18 || o->life == -1 || o->think == 0 ||
            (o->flags & (OF_LIFEDOWN | 0x40)))
            continue;
        d = labs32((long)o->x - c->x) + labs32((long)(o->y - c->y) / 2);
        if (best < 0 || d < bd) {
            best = k;
            bd = d;
        }
    }
    if (best < 0)
        return 0;
    dx = g_obj[best].x - c->x;
    dy = (g_obj[best].y - c->y) / 2;
    sx = dx > 6 ? 1 : dx < -6 ? -1 : 0;
    sy = dy > 6 ? 1 : dy < -6 ? -1 : 0;
    w = (uint32_t)(uint8_t)(int8_t)sx | (uint32_t)(uint8_t)(int8_t)sy << 8;
    if (bd < 40 && (g_step & 2))
        w |= 0x80000u;
    return w ? w | 0x10000u : 0;
}
