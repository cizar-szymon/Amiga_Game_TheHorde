/* The pause of a land (F1, 0x21DF8) and the words entered with the joystick while it is
   on (0x21BAC). docs/ENGINE.md, "Pause and cheats". */
#ifndef HORDE_PAUSE_H
#define HORDE_PAUSE_H

#include <stdint.h>

extern int g_paused;                /* the game stands, "Game Paused" is shown */

/* the platform: the pause key (F1, also P) is held or not */
void pause_key(int down);
/* game_step at the start of an input step: 1 = the pause runs (the step does nothing else);
   0 = no pause, or it has just ended and the pass goes on */
int  pause_step(uint32_t input);
/* the end of a game: no pause left over */
void pause_reset(void);

#endif
