/* The title screen (0x2B0E0 with input mode 0x2A740, g_state 0x400) and the settings of
   the options menu kept in horde.ini. docs/ENGINE.md, "The title screen". */
#ifndef HORDE_TITLE_H
#define HORDE_TITLE_H

#include <stdint.h>
#include "../data/sprite.h"

enum { TITLE_STAY, TITLE_NEW, TITLE_LOAD, TITLE_QUIT, TITLE_DEMO };

extern int g_title;                 /* the title screen is up */
extern uint32_t g_options;          /* the g_state bits below, as set */

/* the g_state bits of the options menu (8 music off, 0x10 sound off, 0x60000 video
   level, 0x80000 low detail): horde.ini in the save directory, read at the start and
   written at the end (0x109F4, 0x10348) */
#define OPTION_BITS 0xE0018u
void options_load(void);
void options_save(void);

void title_open(void);
/* one step (20 Hz) with the keyboard / joystick word (0 = none, the mouse then) */
int title_step(uint32_t w);
void title_draw(Surface *s);

#endif
