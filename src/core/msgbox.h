/* Message box of a land (original 0x21EAC / 0x21980): up to four centred lines on a grey
   box, open until a new input word or 0x280 ticks (0x21938). The game stands still while
   it is open. Line 0 = "\xFF" asks for the land name and the season as lines 0 and 1. */
#ifndef HORDE_MSGBOX_H
#define HORDE_MSGBOX_H

#include <stdint.h>
#include "../data/sprite.h"

#define MSG_LINES 4
extern char g_msg[MSG_LINES][64];   /* line buffers (pointers 0x605E8..0x605F4) */
extern int  g_msgbox;               /* the box is open */

void msg_clear(void);
/* end of a land_run pass (0x10711): opens the box when line 0 is not empty */
void msg_check(unsigned clock);
/* while open: returns 1 when the box closes */
int  msg_input(uint32_t w, unsigned clock);
/* the open box, or "Game Paused" while the pause runs */
void msg_draw(Surface *s);

#endif
