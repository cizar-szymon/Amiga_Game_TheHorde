/* Saved games (0x2A340 / 0x2A3FC) and the saved games screen (0x2ADDC) */
#ifndef HORDE_SAVEGAME_H
#define HORDE_SAVEGAME_H

#include <stdint.h>
#include <stddef.h>
#include "../data/sprite.h"

/* where the sgN*.* files are ("" = the current directory, "PROGDIR:" on the Amiga) */
extern char g_save_dir[200];
/* a file of the save directory */
void savegame_path(char *out, size_t n, const char *name);
/* the screen is up */
extern int g_saves;
/* opened from the shop (saving): it comes back after the screen */
extern int g_saves_from_shop;

/* slot 0-9: 1 = done */
int savegame_write(int slot);
/* the game of a slot replaces the running one and its placement phase starts; 1 = done */
int savegame_read(int slot);
int savegame_slot_used(int slot);

/* save != 0: "Save Game", else "Load Game" */
void saves_open(int save);
/* one input word per step; 1 = closed, then saves_result(): 0 back, 1 saved, 2 loaded */
int saves_input(uint32_t w);
int saves_result(void);
void saves_draw(Surface *s);

#endif
