/* The tax collector at the end of a year (0x2D0E0) */
#ifndef HORDE_TAX_H
#define HORDE_TAX_H

#include <stdint.h>
#include "../data/sprite.h"

/* the screen is up (it replaces the land picture) */
extern int g_tax;

/* opens the screen: palette, collector, first lines */
void tax_begin(void);
/* one input word per game step; 1 = the screen closed */
int tax_input(uint32_t w);
/* after closing: 0 = the taxes could not be paid (g_state 0x400 set) */
int tax_ok(void);
void tax_draw(Surface *s);

#endif
