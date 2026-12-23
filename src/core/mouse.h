/* The mouse: the driver position, the input word it gives (0x28F64) and the pointer
   pictures of the screens. docs/ENGINE.md, "The mouse". */
#ifndef HORDE_MOUSE_H
#define HORDE_MOUSE_H

#include <stdint.h>
#include "../data/sprite.h"

#define MOUSE_B1 1
#define MOUSE_B2 2

/* set by the platform when it feeds the mouse (0x29104: a mouse driver is there) */
extern int g_mouse_on;

/* once per step before game_step: the motion in screen pixels and the buttons held */
void mouse_feed(int dx, int dy, unsigned buttons);
/* the game moved the pointer (0x28E64 moves the driver's position with it) */
void mouse_warp(int x, int y);
/* the demo: was the mouse moved or a button held since the last call (stops the demo) */
int mouse_moved(void);
/* the driver's position (tests: moving the mouse to a place) */
void mouse_get(int *x, int *y);
/* the pointer's screen: the land view (VIEW_W x VIEW_H) or 320 x 200 */
int mouse_w(void);
int mouse_h(void);
/* the word of the mouse when the keyboard and the joystick gave none: 0x28F64 for the land,
   the shop and the saved games screen, only the buttons (input_poll 0x32478) on the
   screens that wait for a click (raw != 0) */
uint32_t mouse_word(int raw);

/* the arrow (set 0x200001 frame 0) at the pointer on the shop and saved games screens
   (0x28C7C), when the last input word came from the mouse */
void mouse_cursor_draw(Surface *s);

#endif
