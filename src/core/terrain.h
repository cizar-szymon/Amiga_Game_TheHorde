#ifndef HORDE_TERRAIN_H
#define HORDE_TERRAIN_H

#include "../data/sprite.h"

/* Draws the land ground for the view whose top-left is at (cam_x, cam_y) in pixels
   (original 0x1B890: every 64x32 cell = four 30x16 quadrant tiles). */
/* (the view is drawn over whatever the surface held: no clearing needed first) */
void terrain_draw(Surface *s, int cam_x, int cam_y);
/* The same without the port's ground cache (terrain_draw uses it for a whole-screen view). */
void terrain_draw_direct(Surface *s, int cam_x, int cam_y);
extern int g_ground_check;      /* test: 1 = compare the cache with direct drawing, -1 = no cache */
extern long g_ground_diff;      /* differing pixels found so far */
/* Overview map (g_state 1, original 0x1C09C), view top-left (cam_x, cam_y). */
void terrain_draw_overview(Surface *s, int cam_x, int cam_y);

#endif
