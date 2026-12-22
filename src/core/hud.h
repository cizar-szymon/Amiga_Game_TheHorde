/* Status panel of the action view (original 0x1F900 / 0x1F95C / 0x2EC74): a 40 x 41
   picture in the bottom right corner with Chauncey's health, a radar and the weapon. */
#ifndef HORDE_HUD_H
#define HORDE_HUD_H

#include "../data/sprite.h"

/* Redraws the panel picture (original: at the start of every step, before the objects
   move, so the radar shows the previous positions). */
void hud_update(void);
/* Copies the panel picture to the screen. */
void hud_draw(Surface *s);
/* Text of a font, baseline y; align 0 left, 1 centred, 2 right (ends at x). */
void hud_text(Surface *s, const uint8_t *font, int x, int y, const char *str, int align, int c);
/* 0x2BBD4: a number of digit frames 0-9 (10 = thousands mark), the last digit at x */
void hud_number(Surface *s, const uint8_t *set, int x, int y, uint32_t v);

#endif
