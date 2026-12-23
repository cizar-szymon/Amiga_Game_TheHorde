#include "segue.h"
#include "music.h"
#include "sound.h"
#include "step.h"
#include "game.h"
#include "object.h"
#include "chauncey.h"
#include "vel.h"
#include "hud.h"
#include "menu.h"
#include "ambient.h"
#include "hordling.h"
#include "collide.h"
#include "villager.h"
#include "village.h"
#include "guard.h"
#include "items.h"
#include "tax.h"
#include "shop.h"
#include "savegame.h"
#include "mouse.h"
#include "cow.h"
#include "wall.h"
#include "season.h"
#include "campaign.h"
#include "msgbox.h"
#include "pause.h"
#include "le.h"

#include <stdio.h>
#include <string.h>

uint32_t g_input, g_input_prev;
unsigned long g_step;
unsigned g_clock, g_step_wait;
static int tick_err = 20;
static int sub, sub_count;          /* land_run inner loop: sub-step, steps per outer pass */
static int fresh;                   /* first pass after a snapshot was loaded */

#define XOFS_CAM 0x54

/* ---- not yet ported paths: counted, printed once per name ---- */
#define UNSUP_MAX 32
static const char *unsup_name[UNSUP_MAX];
static unsigned long unsup_count[UNSUP_MAX], unsup_first[UNSUP_MAX];

void step_unsupported(const char *what)
{
    int i;
    for (i = 0; i < UNSUP_MAX && unsup_name[i]; i++)
        if (unsup_name[i] == what || !strcmp(unsup_name[i], what)) {
            unsup_count[i]++;
            return;
        }
    if (i < UNSUP_MAX) {
        unsup_name[i] = what;
        unsup_count[i] = 1;
        unsup_first[i] = g_step;
    }
}

void step_report_unsupported(void)
{
    int i;
    for (i = 0; i < UNSUP_MAX && unsup_name[i]; i++)
        printf("  not ported: %-40s x%lu, first at step %lu\n", unsup_name[i], unsup_count[i],
               unsup_first[i]);
}

int g_land_quit;

static int escape_pending;

/* Esc: on the saved games screen it cancels (bit 0x800000 of the input word, "To cancel,
   Press Esc"); 0 = not taken, the platform quits */
int step_escape(void)
{
    if (!g_saves)
        return 0;
    escape_pending = 1;
    return 1;
}

/* the load key (0x186C4, key 0x8E of the key table; F9 in the port): the saved games
   screen over the land */
void step_open_load(void)
{
    if (g_saves || g_shop || g_tax || g_report || g_msgbox || g_segue)
        return;
    saves_open(0);
}

int g_wait_horn;
static int horn_wait;                   /* a pass waits for the horn (pass_end) */
static int pause_hold;                  /* the pass in the pause has begun already */

void step_reset(void)
{
    int i;
    horn_wait = pause_hold = 0;
    pause_reset();
    g_land_quit = 0;
    tick_err = 20;
    g_step = 0;
    g_clock = 0;
    g_step_wait = 0;
    sub = sub_count = 0;
    fresh = 1;
    g_report = 0;
    menu_reset();
    g_input = g_input_prev = 0;
    view_origin_reset();
    g_snd_game = (g.flags & 0x40) ? SND_PLACE : SND_FIGHT;
    for (i = 0; i < UNSUP_MAX; i++)
        unsup_name[i] = 0;
}

/* bug report (F10): the step counters and the pass of land_run, saved with the state so a
   loaded report goes on as the land went on (14 bytes, little endian) */
void step_store(uint8_t *p)
{
    wr_le32(p, (uint32_t)g_step);
    wr_le32(p + 4, g_clock);
    wr_le16(p + 8, (uint16_t)g_step_wait);
    wr_le16(p + 10, (uint16_t)tick_err);
    p[12] = (uint8_t)sub;
    p[13] = (uint8_t)sub_count;
}

/* after step_reset: no snapshot pass, the counters as they were */
void step_take(const uint8_t *p)
{
    g_step = rd_le32(p);
    g_clock = rd_le32(p + 4);
    g_step_wait = rd_le16(p + 8);
    tick_err = (int16_t)rd_le16(p + 10);
    sub = p[12];
    sub_count = p[13];
    fresh = 0;
}

/* a land started by land_run itself (not a snapshot): the first pass starts normally */
void step_begin_land(void)
{
    fresh = 0;
    view_origin_reset();
}

/* land_run: error accumulator starting at 20, -8 per step, +20 when it drops below 1 */
int step_ticks(void)
{
    tick_err -= 8;
    if (tick_err < 1) {
        tick_err += 20;
        return 7;
    }
    return 6;
}

/* 0x20594 in the action view: the camera with land position (x, y) in the middle, kept
   over the area (x, y, w, h, y doubled); an area smaller than the port's bigger view is
   shown in its middle */
void view_cam(int x, int y, int ax, int ay, int aw, int ah, int *pcx, int *pcy)
{
    int cx = (int16_t)(x - VIEW_W / 2), cy = (int16_t)((y >> 1) - VIEW_H / 2), lim;
    if (aw < VIEW_W)
        cx = ax - (VIEW_W - aw) / 2;
    else if (ax < cx) {
        if (cx + VIEW_W > ax + aw)
            cx = ax + aw - VIEW_W;
    } else
        cx = ax;
    lim = ay >> 1;
    if ((ah >> 1) < VIEW_H)
        cy = lim - (VIEW_H - (((ay + ah) >> 1) - lim)) / 2;
    else if (lim < cy) {
        lim = (ay + ah) >> 1;
        if (lim < cy + VIEW_H)
            cy = lim - VIEW_H;
    } else
        cy = lim;
    *pcx = (int16_t)cx;
    *pcy = (int16_t)cy;
}

static void camera_store(void)
{
    wr_le16(g.raw_extra + XOFS_CAM, (uint16_t)g.cam_x);
    wr_le16(g.raw_extra + XOFS_CAM + 2, (uint16_t)g.cam_y);
}

/* 0x207AC: follows Chauncey (0x20594, action view: Chauncey at (160, 100) of the view,
   kept inside the area); in the overview and with g_state 0x4000 only clamps */
void camera_follow(void)
{
    const Obj *ch;
    int ax, ay, aw, ah, cx, cy, lim;
    if (g.flags & 1) {                  /* the overview is 320 x 320 */
        if (VIEW_W > 320 || g.cam_x < 1 || g.cam_x + VIEW_W > 320)
            g.cam_x = (int16_t)((320 - VIEW_W) / 2);
        if (VIEW_H >= 320)
            g.cam_y = (int16_t)((320 - VIEW_H) / 2);
        else if (g.cam_y < 1)
            g.cam_y = 0;
        else if (g.cam_y + VIEW_H > 320)
            g.cam_y = (int16_t)(320 - VIEW_H);
        camera_store();
        return;
    }
    if (g.flags & 0x4000) {
        if (VIEW_W >= 960)
            g.cam_x = (int16_t)((960 - VIEW_W) / 2);
        else if (g.cam_x < 1)
            g.cam_x = 0;
        else if (g.cam_x + VIEW_W > 960)
            g.cam_x = (int16_t)(960 - VIEW_W);
        if (VIEW_H >= 600)
            g.cam_y = (int16_t)((600 - VIEW_H) / 2);
        else if (g.cam_y < 1)
            g.cam_y = 0;
        else if (g.cam_y + VIEW_H > 600)
            g.cam_y = (int16_t)(600 - VIEW_H);
        camera_store();
        return;
    }
    if (g_chauncey < 0)
        return;
    ch = &g_obj[g_chauncey];
    ax = rd_les16(g.raw + 0x2B70); ay = rd_les16(g.raw + 0x2B72);
    aw = rd_les16(g.raw + 0x2B74); ah = rd_les16(g.raw + 0x2B76);
    view_cam(ch->x, ch->y, ax, ay, aw, ah, &cx, &cy);
    (void)lim;
    g.cam_x = (int16_t)cx;
    g.cam_y = (int16_t)cy;
    camera_store();
}

static void unsupported_n(const char *what, unsigned n);

static void think_handler(Obj *o)
{
    switch (o->think) {
    case 0x01: case 0x14:
        if (o == &g_obj[g_chauncey]) chauncey_think(o);
        break;
    case 6:
        if (o->kind == 0x0F) puff_think(o);
        else unsupported_n("think", o->think);
        break;
    case 0x0D:
        if (o->kind == 0x0F) shot_think(o);
        else unsupported_n("think", o->think);
        break;
    case 0x0F:
        if (o == &g_obj[g_chauncey]) chauncey_swing(o);
        else sword_think(o);
        break;
    case 3:
        critter_think(o);
        break;
    case 4:
        burn_think(o);
        break;
    case 5:
        ripple_think(o);
        break;
    case 0x0A:
        think10(o);
        break;
    case 0x0E:
        if (o->kind >= 0x10 && o->kind < 0x18) hordling_eat(o);
        else step_unsupported("think 0x0E on another object");
        break;
    case 2: case 8: case 0x16: case 0x18:
        if (o->kind >= 0x10 && o->kind < 0x18) hordling_think(o);
        else step_unsupported("hordling think on another object");
        break;
    case 9:
        if (o->kind >= 0x10 && o->kind < 0x18) hordling_swim(o);
        else step_unsupported("think 9 on another object");
        break;
    case 0x11:
        if (o == &g_obj[g_chauncey]) chauncey_dizzy(o);
        else unsupported_n("think", o->think);
        break;
    case 0x10:
        if (o == &g_obj[g_chauncey]) chauncey_hurt_think(o);
        else unsupported_n("think", o->think);
        break;
    case 0x0C:
        if (o->kind >= 0x10 && o->kind < 0x18) hordling_rise(o);
        else unsupported_n("think", o->think);
        break;
    case 0x07:
        if (o->kind == 0x13) hordling3_think(o);
        else unsupported_n("think", o->think);
        break;
    case 0x15:
        if (o->kind == 0x13) hordling3_wait(o);
        else unsupported_n("think", o->think);
        break;
    case 0x0B:
        if (o->kind == 0x14) hordling4_think(o);
        else unsupported_n("think", o->think);
        break;
    case 0x17:
        if (o->kind == 0x17) hordling7_think(o);
        else unsupported_n("think", o->think);
        break;
    case 0x12:                          /* 0x12BA0: hidden Chauncey of the placement view */
        break;
    case 0x13:
        if (o == &g_obj[g_chauncey]) chauncey_teleport(o);
        else step_unsupported("think 0x13 on another object");
        break;
    default:
        unsupported_n("think", o->think);
        break;
    }
}

/* step_unsupported with a handler number in the name */
static void unsupported_n(const char *what, unsigned n)
{
    static char name[UNSUP_MAX][24];
    static int used;
    int i;
    char buf[24];
    snprintf(buf, sizeof buf, "%s %u", what, n);
    for (i = 0; i < used; i++)
        if (!strcmp(name[i], buf))
            break;
    if (i == used && used < UNSUP_MAX)
        strcpy(name[used++], buf);
    step_unsupported(i < UNSUP_MAX ? name[i] : "handler ?");
}

/* 0x19BDC */
void obj_think(Obj *o)
{
    o->px = o->x; o->py = o->y; o->pz = o->z;
    o->flags &= (uint16_t)~OF_FRAME;
    if (o->life != -1) {
        o->rate_acc = (int8_t)(o->rate_acc - o->rate);
        if (o->rate_acc < 1) {
            o->rate_acc = (int8_t)(o->rate_acc + 20);
            o->flags |= OF_TIMER;
        } else
            o->flags &= (uint16_t)~OF_TIMER;
        if (o->period && --o->period_cnt == 0) {
            o->period_cnt = o->period;
            o->flags |= OF_PERIOD;
        } else
            o->flags &= (uint16_t)~OF_PERIOD;
        if (o->life == 0) {
            o->flags |= OF_DYING;
            if (o->death == 4)
                critter_death(o);
            else if (o->death == 1 && o->kind >= 0x10 && o->kind < 0x18)
                hordling_death(o);
            else if (o->death == 2)
                static_death(o);
            else if (o->death == 3 && o->kind == 0x0F)
                chauncey_death(o);
            else if (o->death)
                unsupported_n("death", o->death);
            if (o->flags & OF_DYING) {
                o->life = -1;
                o->think = o->after = o->death = o->coll = 0;
                o->flags = (uint16_t)((o->flags | 0x1240) & 0x3F7F);
                goto done;
            }
        } else if (o->flags & OF_DYING) {
            /* new object: height from its frames; the screen slot (0x1F45C) is the
               renderer's business */
            if (o->height == 0)
                obj_calc_height(o);
        }
        if (o->think)
            think_handler(o);
        if (!(o->flags & OF_NOVEL)) {
            int dx, dy, dz;
            vel_step(o->vel, &dx, &dy, &dz, 1);
            if (dx || dy || dz) {
                o->flags |= OF_MOVED;
                o->x = (int16_t)(o->x + dx);
                o->y = (int16_t)(o->y + dy);
                o->z = (int16_t)(o->z + dz);
            }
        }
        if (o->z < 0)
            o->z = 0;
    }
done:
    o->flags = (uint16_t)((o->flags & 0xFBFD) | OF_DONE);
}

/* 0x19D48 */
static void obj_after(Obj *o)
{
    o->flags |= 0x0004;
    if (!(o->flags & OF_AFTER)) {
        if (o->after == 1 && o == &g_obj[g_chauncey])
            chauncey_after(o);
        else if (o->after == 0x0C && o == &g_obj[g_chauncey])
            chauncey_bump_after(o);
        else if (o->after == 0x1A)
            heal_glow(o);
        else if (o->after == 0x18 && o->kind == 0x1D)
            meteor_after(o);
        else if (o->after == 0x14 && o->kind == 0x0F)
            lure_after(o);
        else if (o->after == 0x16 && o->kind == 0x0F)
            flyer_after(o);
        else if (o->after == 9 && o->kind == 0x14)
            hordling4_after(o);
        else if (o->after == 0x0B && o->kind == 0x17)
            hordling7_after(o);
        else if (o->after == 0x19 && o->kind == 0x17)
            hordling7_shot_after(o);
        else if (o->kind == 0x13 && o->after == 3)
            h3_flame_after(o);
        else if (o->kind == 0x13 && o->after == 0x0F)
            h3_appear(o);
        else if (o->kind == 0x13 && o->after == 0x10)
            h3_teleport(o);
        else if (o->kind == 0x13 && o->after == 0x11)
            h3_aim(o);
        else if (o->kind == 0x13 && o->after == 0x12)
            h3_spell(o);
        else if (o->after == 0x0D)
            heart_after(o);
        else if (o->after == 8)
            crop_after(o);
        else if (o->after == 5 && o->kind == 3)
            guard_after(o);
        else if (o->after == 4 && o->kind == 4)
            archer_after(o);
        else if (o->after == 0x0E)
            item_after(o);
        else if (o->after == 0x17 && o->kind == 0x1B)
            nest_after(o);
        else if (o->after == 0x1B && o->kind >= 0x1E && o->kind < 0x22)
            piece_after(o);
        else if (o->after == 0x15 && o->kind == 0x1A)
            weed_after(o);
        else if (o->after == 19 && o->kind == 2)
            cow_after(o);
        else if (o->after == 6 && (o->kind == 5 || o->kind == 6))
            wall_after(o);
        else if (o->after)
            unsupported_n("after", o->after);
        if ((o->flags & 0x38) || o->think || o->after ||
            (!(o->flags & 0x100) && rd_le16(o->vel) < VEL_STOP)) {
            if (o->flags & OF_MOVED)
                obj_resort((int)(o - g_obj), 0x10);
            o->flags &= (uint16_t)~OF_DONE;
        }
    }
    if ((o->flags & OF_LIFEDOWN) && o->life != 0)
        o->life--;
    if (o->life == 0)
        o->flags &= (uint16_t)~OF_DONE;
    o->flags = (uint16_t)((o->flags & 0xFFE7) | OF_AFTER);
}

static int collides(const Obj *o)
{
    return (o->flags & OF_MOVED) && !(o->flags & 0x40) && o->life != 0 && o->shape &&
           !(o->flags & OF_ACCEPT);
}

/* 0x1A2E4: from object k to the tail: think those not done yet (in list order), then
   from the tail back up collide (mask 3) and run the after handler. */
static void think_rest(int k)
{
    static int16_t chain[OBJ_MAX];
    int n = 0, i;
    while (k != OBJ_NONE && n < OBJ_MAX) {
        Obj *o = &g_obj[k];
        int next = o->down;
        chain[n++] = (int16_t)k;
        if (!(o->flags & (OF_DONE | OF_AFTER))) {
            o->flags |= OF_DONE;
            obj_resort(k, 0);
            obj_think(o);
        }
        k = next;
    }
    for (i = n - 1; i >= 0; i--) {
        Obj *o = &g_obj[chain[i]];
        if (collides(o))
            collide_object(chain[i], OBJ_NONE, 0x101, 3);
        if (!(o->flags & 0x0004))
            obj_after(o);
    }
}

/* objs_think_all + objs_after_all (0x1A3A0) */
static void objects_step(void)
{
    int k, next;
    /* g_state 0x80 = hordlings active, set by their think handlers; until they are
       ported: set while a hordling lives */
    g.flags &= ~0x80u;
    for (k = g_obj_head; k != OBJ_NONE; k = g_obj[k].down)
        if (g_obj[k].kind >= 0x10 && g_obj[k].kind < 0x18 && g_obj[k].life > 0 && g_obj[k].think)
            g.flags |= 0x80;
    for (k = g_obj_head; k != OBJ_NONE; k = next) {
        Obj *o = &g_obj[k];
        g_obj_cur = k;
        o->flags &= (uint16_t)~0x0004;
        if (!(o->flags & OF_DONE))
            obj_think(o);
        else if (o->flags & OF_AFTER)
            o->flags &= (uint16_t)~OF_FRAME;
        if (o->life == -1 && !(o->flags & OF_DYING)) {
            next = o->down;
            obj_unlink(k);
            obj_free(k);
            continue;
        }
        if (collides(o))
            collide_object(k, OBJ_NONE, 0x101, OF_DONE);
        next = o->down;                 /* read last: think and collisions link new objects */
    }
    g_obj_cur = OBJ_NONE;
    camera_follow();
    view_origin(1);
    /* objs_after_all (0x1A354); 0x207AC(1) is the renderer's */
    for (k = g_obj_head; k != OBJ_NONE; k = next) {
        Obj *o = &g_obj[k];
        next = o->down;
        if (o->flags & 0x0004)
            continue;
        if (!(o->flags & OF_DONE)) {
            think_rest(k);
            break;
        }
        obj_after(o);
    }
    while (g_obj_tail != OBJ_NONE && !(g_obj[g_obj_tail].flags & 0x0004))
        think_rest(g_obj_tail);
}

/* One pass of the inner loop of land_run (0x103BC): one input word, then the objects or,
   while the item menu is open, on 3 of 4 passes only the camera. */
/* land_run (0x103BC) after its inner loop: a change of g_state 0x40/0x80/0x400 */
void (*g_land_exit_hook)(void);

static void land_exit(void)
{
    unsigned crops;
    if (g_land_exit_hook)
        g_land_exit_hook();
    music_stop();                       /* 0x10220: the music faded out over 4 ticks, */
    snd_stop_all();                     /* then every sound stopped (0x33584) */
    g.flags &= 0xFFFFEDFEu;
    crops = season_end_objects();
    if (g.raw[0x2B78] == 13) {
        g.raw[0x2B78] = 0;              /* the meteor phase over: 0x2E9A8, placement */
        wr_le32(g.raw_extra + 0, 0x960);
        g.flags |= 0x40;
        if (!(g.flags & 0x400) && g.season != 0xFFFF)
            phase_begin();
        else
            g_land_quit = 1;
    } else if (g.flags & 0x400)
        g_land_quit = 1;                /* land_run returns: game over or quit (0x10409
                                           checks it first, also after the placement) */
    else if (!((g.prev_flags | g.flags) & 0x80))
        phase_begin();                  /* placement over: the fight (0x10409) */
    else
        season_report(crops);           /* 0x16714 frees sounds only */
}

/* the end of a pass of land_run after the message box: the first pass of a phase ends
   g_state 0x800; a change of 0x40 / 0x80 / 0x400 leaves the inner loop */
static void pass_end(void)
{
    if ((g.flags & 0x800) && g.raw[0x2B78] != 13) {
        /* 0x107C0: when the fight begins its music waits until no sound plays (the horn);
           the rest of the pass waits with it. Only in live play (g_wait_horn): the demos
           and the tests run without it. */
        if (g_wait_horn && (g.prev_flags & 0x800) && !(g.flags & 0x40) && snd_busy()) {
            horn_wait = 1;
            return;
        }
        music_phase();                  /* 0x107EE: the land's track of this phase */
        g.flags &= ~0x800u;
    }
    if ((g.prev_flags ^ g.flags) & 0x4C0)
        land_exit();
    sub = 0;
}

void game_step(uint32_t input)
{
    int tail = 0;
    if (g_land_quit)
        return;
    if (horn_wait) {
        if (!snd_busy()) {
            horn_wait = 0;
            pass_end();
        }
        g_clock += g_step_wait = (unsigned)step_ticks();
        g_step++;
        return;
    }
    /* input_read: the keyboard and the joystick first, else the mouse; the screens that
       wait for a click read only its buttons (input_poll) */
    if (!input)
        input = mouse_word(g_tax || g_report || g_msgbox || g_segue);
    if (g_saves || g_shop)
        input_source(input);
    if (g_segue) {
        segue_input(input);
        g_clock += g_step_wait = (unsigned)step_ticks();
        g_step++;
        return;
    }
    if (g_saves) {
        if (escape_pending)
            input |= 0x800000u;
        escape_pending = 0;
        if (saves_input(input)) {
            if (g_saves_from_shop)
                shop_again();
            else if (saves_result() == 2) {
                sub = sub_count = 0;    /* land_run starts its pass again on the loaded game */
                menu_reset();
            }
        }
        g_clock += g_step_wait = (unsigned)step_ticks();
        g_step++;
        return;
    }
    if (g_shop) {
        if (shop_input(input))
            season_after_shop();
        g_clock += g_step_wait = (unsigned)step_ticks();
        g_step++;
        return;
    }
    if (g_tax) {
        if (tax_input(input))
            season_after_tax();
        g_clock += g_step_wait = (unsigned)step_ticks();
        g_step++;
        return;
    }
    if (g_report) {
        if (season_report_input(input))
            season_next();
        g_clock += g_step_wait = (unsigned)step_ticks();
        g_step++;
        return;
    }
    if (g_msgbox) {
        if (msg_input(input, g_clock))
            pass_end();
        g_clock += g_step_wait = (unsigned)step_ticks();
        g_step++;
        return;
    }
    if (sub == 0 && !pause_hold) {
        if (fresh) {
            /* The original loads a demo snapshot while reading the input of a pass
               (0x22B54): either land_run was entered with g_state 0x20 (0x103C7), which
               skips the start of the outer pass, or the start already ran on the old
               state. Either way the first pass on the snapshot keeps its prev_flags, has
               one sub-step and calls no land_ambient (no rnd() on the new seed). */
            fresh = 0;
            sub_count = 1;
        } else {
            g.prev_flags = g.flags;
            sub_count = !(g.flags & 0x40) && (g.flags & 0x1000) ? 4 : 1;
            land_ambient();
        }
    }
    /* input_read (0x22B54 -> 0x32478) after the start of a pass: the pause key */
    if (sub == 0 && pause_step(input)) {
        pause_hold = 1;
        g_clock += g_step_wait = (unsigned)step_ticks();
        g_step++;
        return;
    }
    pause_hold = 0;
    g_step_wait = (unsigned)step_ticks();
    input_step(input, g_clock);
    if (sub == 0) {
        hud_update();                   /* 0x1F95C runs before the objects move */
        if (g.flags & 0x40000000u) {    /* 0x105A4: the word "dolldoor" */
            campaign_land_won();
            g_clock += g_step_wait;
            g_step++;
            return;
        }
    }
    if (g.flags & 2)
        sub = 0;
    else if ((g.prev_flags ^ g.flags) & 0x1000)
        tail = 1;                       /* menu opened or closed: no objects, no drawing */
    if (!tail) {
        if (sub != 0 || (g.flags & 0x2000)) {
            camera_follow();
            view_origin(1);
        } else {
            g.flags &= ~0x80u;
            objects_step();
        }
        /* land_draw 0x2E9BC: the time of the placement phase runs out */
        if ((g.flags & 0x40) && sub == 0 && !(g.flags & 0x2002)) {
            unsigned t = rd_le16(g.raw_extra + 0);
            if (t == 0)
                g.flags &= ~0x40u;
            else
                wr_le16(g.raw_extra + 0, (uint16_t)(t - 1));
        }
        pointer_slot();                 /* land_draw: 0x1F218 */
        g.flags &= ~2u;                 /* cleared by land_draw */
        sub++;
        snd_flush();                    /* 0x1C700 after the inner step's frame */
    }
    if (tail || sub >= sub_count || ((g.prev_flags ^ g.flags) & 0x4C0)) {
        /* 0x10711: the message box (the rest of the pass waits until it closes) */
        msg_check(g_clock);
        if (!g_msgbox)
            pass_end();
    }
    g_clock += g_step_wait;
    g_step++;
}
