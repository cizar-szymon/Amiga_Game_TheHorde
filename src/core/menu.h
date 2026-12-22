/* Input modes of a land (original g_input_mode 0x7EDCC) and the item menu of button 2:
   item choice in the action view, overview map of the whole land (docs/ENGINE.md,
   "Item menu and overview"). */
#ifndef HORDE_MENU_H
#define HORDE_MENU_H

#include <stdint.h>

enum {
    MODE_LAND,      /* 0x216E4: action view / placement view */
    MODE_MENU,      /* 0x2DFFC: item menu open (g_state 0x1000) */
    MODE_BUILD      /* 0x21020: placing item 5 or 14 on the overview map */
};

extern int g_mode;
extern unsigned g_ptr_frame;    /* pointer frame: 0, 1..4 = scrolling up/right/down/left */

void menu_reset(void);
/* the item menu opened with the cursor on `item` (land 3: a piece picked up, 0x2E314) */
void menu_open_on(unsigned item);
/* 0x186C4 input_step: takes the next input word, auto-repeat, calls the mode handler. */
void input_step(uint32_t input, unsigned ticks);
/* the device of a word (0x6BB14 / 0x6BB15) on the shop and saved games screens */
void input_source(uint32_t w);
/* F3: the options menu at the next step (0x186C4) */
void step_open_options(void);
/* 0x11C00: price of item n (negative = not possible now); apply != 0 buys and uses it. */
int  item_use(unsigned n, int apply);
/* 0x2EC4C: add (negative: take) money; 0 = not enough. g_state 0x80000000: all free. */
int  money_add(int32_t sum);
void overview_on(void);         /* 0x20CBC */
void overview_off(void);        /* 0x20D98 */
/* Pointer picture to draw in the overview: screen position and part (0 = none). */
int  pointer_part(int *x, int *y, uint32_t *part);
/* 0x28E64: the pointer (screen position), kept on the screen */
void pointer_set(int x, int y);
/* 0x1F218 once per drawn pass: the pointer's picture, the pointer back on Chauncey */
void pointer_slot(void);
/* the mouse arrow to draw (set 0x200001): screen position and frame; 0 = none */
int  pointer_arrow(int *x, int *y, int *frame);
/* the scroll arrow's place at the screen edge while the view scrolls */
void pointer_arrow_pos(int *x, int *y);
/* 0x207AC: the screen origin follows the camera; shift != 0 (the renderer's call) also
   moves the pointer the other way, except for the mouse in the overview and the
   placement view (the pointer stays over the same land spot) */
void view_origin(int shift);
void view_origin_reset(void);

#endif
