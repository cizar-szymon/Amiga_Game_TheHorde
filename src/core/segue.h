/* Between the lands: the map of the lands (0x2B488) and the end of the game (0x2FA60) */
#ifndef HORDE_SEGUE_H
#define HORDE_SEGUE_H

#include <stdint.h>
#include "../data/sprite.h"

/* a screen of this module is up (it replaces the land picture) */
extern int g_segue;

/* the map scrolls from place `from` to place `to` (0-4 the lands, 5 the castle); then
   done() (may be NULL) */
void segue_map(unsigned from, unsigned to, void (*done)(void));
/* the end of the game: 17 pictures, each faded in and out; then done() */
void segue_ending(void (*done)(void));
/* a story picture (0x199F8): land 1 the picture 0x600D201 with frame 1 (after the first
   spring, extra = 1) or 2 (the felled trees, extra = 0) over it, else 0x4808F01; it stays
   until a key or a button is pressed; then done() */
void segue_story(int extra, void (*done)(void));
/* a full-screen picture: frame 0 of sprite set `set` (and frame `extra` over it when not 0),
   palette list `pal` (blob 0 dark, blob 1 the colours), until a key; then done() */
void segue_picture(uint32_t set, uint32_t pal, int extra, void (*done)(void));
/* one input word per game step */
void segue_input(uint32_t w);
void segue_draw(Surface *s);

#endif
