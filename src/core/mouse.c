/* The mouse. The DOS driver (int 33h function 3, 0x37380) gives a position in 640 x 200
   (halved to 320 x 200) and two buttons. 0x28EC4 reads it: a position other than the
   pointer (0x6BB04) moves the pointer there and makes a word with source 2; 0x28E64 moves
   the driver along with every pointer move of the game. 0x28F64 then adds a direction:
   - with the item menu open (g_state 0x1000): a pointer 32 pixels or more away from the
     screen centre gives that direction and goes back to the centre (160, 100);
   - in the action view (g_state 0x41 clear, not in the shop): the direction from Chauncey
     to the pointer's land position, each axis only from 7 units on (y doubled);
   - on the saved games screen: none. */
#include "mouse.h"
#include "game.h"
#include "object.h"
#include "assets.h"
#include "le.h"
#include "shop.h"
#include "savegame.h"
#include "title.h"
#include "tax.h"
#include "segue.h"

#define EX_PTR   0x48           /* 0x6BB04 */
#define EX_CAM   0x54           /* 0x6BB10 */
#define EX_MOUSE 0x58           /* 0x6BB14 */
#define PTR_SET  0x200001u      /* 0x824BC: frame 0 the arrow, 1-4 the scroll arrows */

int g_mouse_on;
/* the driver's position is always the pointer's (0x28E64 moves it along), so only the
   motion since the last read is kept */
static int pend_x, pend_y;
static unsigned drv_buttons;

static int clamp(int v, int hi) { return v < 0 ? 0 : v > hi ? hi : v; }
static int ex16s(int o) { return rd_les16(g.raw_extra + o); }

void mouse_feed(int dx, int dy, unsigned buttons)
{
    g_mouse_on = 1;
    pend_x += dx;
    pend_y += dy;
    drv_buttons = buttons;
}

/* a pointer move of the game drops the motion not read yet (the driver is moved) */
void mouse_warp(int x, int y)
{
    (void)x;
    (void)y;
    pend_x = pend_y = 0;
}

int mouse_moved(void)
{
    int r = pend_x || pend_y || drv_buttons;
    pend_x = pend_y = 0;
    return r;
}

void mouse_get(int *x, int *y)
{
    *x = ex16s(EX_PTR) + pend_x;
    *y = ex16s(EX_PTR + 2) + pend_y;
}

/* the screen the pointer is on: the land view, or 320 x 200 for the game's other screens */
static int in_view(void) { return !g_title && !g_shop && !g_saves && !g_tax && !g_segue; }
int mouse_w(void) { return in_view() ? VIEW_W : 320; }
int mouse_h(void) { return in_view() ? VIEW_H : 200; }

static void ptr_set(int x, int y)
{
    x = clamp((int16_t)x, mouse_w() - 1);
    y = clamp((int16_t)y, mouse_h() - 1);
    wr_le16(g.raw_extra + EX_PTR, (uint16_t)x);
    wr_le16(g.raw_extra + EX_PTR + 2, (uint16_t)y);
    mouse_warp(x, y);
}

static int sign7(int d)
{
    if (d >= 7)
        return 1;
    if (d <= -7)
        return -1;
    return 0;
}

uint32_t mouse_word(int raw)
{
    uint32_t w = 0;
    int px, py;
    if (!g_mouse_on)
        return 0;
    if (drv_buttons & MOUSE_B1)
        w |= 0x80000u;
    if (drv_buttons & MOUSE_B2)
        w |= 0x100000u;
    if (raw)                            /* input_poll: the buttons only */
        return w ? w | 0x20000u : 0;
    px = ex16s(EX_PTR);
    py = ex16s(EX_PTR + 2);
    if (pend_x || pend_y) {             /* 0x28EC4: the driver moved */
        int nx = clamp(px + pend_x, mouse_w() - 1), ny = clamp(py + pend_y, mouse_h() - 1);
        pend_x = pend_y = 0;
        if (nx != px || ny != py) {
            ptr_set(nx, ny);
            px = nx;
            py = ny;
            w |= 0x20000u;
        }
    }
    if (!g_saves && !g_title) {
        if (g.flags & 0x1000) {
            int mx = VIEW_W / 2, my = VIEW_H / 2;     /* (160, 100) */
            if (px != mx || py != my) {
                int dx = px - mx >= 0x20 ? 1 : px - mx < -0x1F ? -1 : 0;
                int dy = py - my >= 0x20 ? 1 : py - my < -0x1F ? -1 : 0;
                if (dx || dy) {
                    w = (w & 0xFFFF0000u) | (uint8_t)(int8_t)dx | (uint32_t)(uint8_t)(int8_t)dy << 8;
                    ptr_set(mx, my);
                }
            }
        } else if (!(g.flags & 0x41) && !g_shop && g_chauncey >= 0) {
            const Obj *ch = &g_obj[g_chauncey];
            int dx = (int16_t)(px + ex16s(EX_CAM) - ch->x);
            int dy = (int16_t)((py + ex16s(EX_CAM + 2)) * 2 - ch->y);
            if (dx || dy)
                w = (w & 0xFFFF0000u) | (uint8_t)(int8_t)sign7(dx) |
                    (uint32_t)(uint8_t)(int8_t)sign7(dy) << 8;
        }
    }
    return w ? (w & ~0x30000u) | 0x20000u : 0;
}

void mouse_cursor_draw(Surface *s)
{
    const uint8_t *set;
    Frame f;
    if (!g.raw_extra[EX_MOUSE])
        return;
    set = pkg_asset(&ga.pkg, PTR_SET, 0);
    if (set && sprite_frame(set, 0, &f) == 0)
        sprite_draw(s, &f, ex16s(EX_PTR), ex16s(EX_PTR + 2));
}
