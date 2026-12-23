/* Bug report (F10, an addition of the port): bugNNN drawer in the save directory */
#ifndef HORDE_BUGREPORT_H
#define HORDE_BUGREPORT_H

#include "../data/sprite.h"

/* info: machine and options (one line); shot(path) writes the screen as a BMP, 0 = done;
   now: the platform's 128 Hz clock (for the note). Returns NNN, 0 when something failed. */
int bugreport_write(const char *info, int (*shot)(const char *path), unsigned now);
/* loads a bugNNN.bin: the land goes on from that step (1 = done; the platform starts the
   palette cycling) */
int bugreport_load(const char *path);
/* the drawer and the name of the last report written ("" before) */
extern char g_bug_dir[260], g_bug_name[16];
/* the note "Bug report saved: bugNNN" at the top of the frame for 3 s after F10 */
void bugreport_note(Surface *s, unsigned now);

#endif
