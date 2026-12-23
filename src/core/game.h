/* Game state. The original keeps one 0x2B82-byte block at 0x68F38 (saved as is) plus a
   0x84-byte block at 0x6BABC; the port keeps the known fields as native values and the
   original bytes for the rest (docs/ENGINE.md, "Global game state"). */
#ifndef HORDE_GAME_H
#define HORDE_GAME_H

#include <stdint.h>

#define STATE_SIZE 0x2B82
#define EXTRA_SIZE 0x84

/* Map arrays include a border of 2 cells on every side: cell (c, r) of the 80 x 40 land is
   at [r + 2][c + 2]. */
#define MAP_W  80
#define MAP_H  40
#define MAPA_W 84
#define MAPA_H 44

/* g_state flag bits (first dword) */
#define GS_BUILD      0x00000001u   /* overview / build mode */
#define GS_DEMO       0x00000020u
#define GS_QUIT       0x00000400u

typedef struct {
    uint32_t flags, prev_flags;
    uint16_t land, season;
    uint32_t money;
    uint32_t map_seed;
    uint16_t map[MAPA_H][MAPA_W];   /* low nibble terrain kind, bits 4-7 redraw, high byte edges */
    uint8_t  occ[MAPA_H][MAPA_W];   /* bits 0-5 what stands on the cell */
    uint8_t  variant[MAPA_H][MAPA_W];   /* not saved: random tile choice from map_seed */
    int16_t  area_x, area_y, area_w, area_h;   /* playable area in pixels */
    int16_t  cam_x, cam_y;                     /* top-left of the view in pixels */
    uint32_t rnd_seed;
    uint8_t  raw[STATE_SIZE];
    uint8_t  raw_extra[EXTRA_SIZE];
} Game;

extern Game g;

/* Port: size of the land view in pixels. The original's is 320 x 200; the port can show a
   bigger part of the land (SCREEN=320x240 / 640x480). The game's own screens (title, map,
   tax collector, shop, saved games, videos) stay 320 x 200. */
extern int g_view_w, g_view_h;
#define VIEW_W  g_view_w
#define VIEW_H  g_view_h

/* Snapshot = demo segment or saved game: state block, extra block, seed, objects.
   Parses the state part from a buffer; returns the number of bytes used or -1. */
long game_load_snapshot_state(const uint8_t *p, long size);
/* The 0x2B82-byte state block from the game (store) and into it (take, 0x2A3FC). */
void game_store_state(uint8_t *s);
void game_take_state(const uint8_t *s);
/* Generates the variant map from map_seed (original 0x27D04). Changes the random seed. */
void game_make_variants(void);
/* Recomputes the edge bytes of the whole map (done after every land load). */
void game_compute_edges(void);
void map_neighbours(int c, int r, int nc[8], int nr[8]);

#endif
