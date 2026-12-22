/* The shop between years (0x2D720) */
#ifndef HORDE_SHOP_H
#define HORDE_SHOP_H

#include <stdint.h>
#include "../data/sprite.h"

/* the screen is up (it replaces the land picture) */
extern int g_shop;

void shop_begin(void);
/* back from the saved games screen: the shop again, on Done */
void shop_again(void);
/* one input word per game step; 1 = "Done": back to the land */
int shop_input(uint32_t w);
void shop_draw(Surface *s);

#endif
