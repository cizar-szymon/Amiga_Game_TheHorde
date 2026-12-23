/* One 20 Hz step of a land (original land_run 0x103BC): input, objects, camera. */
#ifndef HORDE_STEP_H
#define HORDE_STEP_H

#include <stdint.h>
#include "object.h"

extern uint32_t g_input;            /* 0x7ED00: input word of this step */
extern uint32_t g_input_prev;       /* 0x6BB0C */
extern unsigned long g_step;        /* steps since the snapshot */
extern unsigned g_clock;            /* 128 Hz ticks since the snapshot (rtc_ticks) */
extern unsigned g_step_wait;        /* ticks to wait after the last step */

/* Ticks of the 128 Hz clock to wait after step n (pattern 6,6,7,6,7 = 20 steps/s). */
int  step_ticks(void);
void step_reset(void);
void game_step(uint32_t input);
void camera_follow(void);           /* 0x207AC / 0x20594 */
void view_cam(int x, int y, int ax, int ay, int aw, int ah, int *cx, int *cy);
/* Counts of original code paths the port does not do yet (printed by the host). */
void step_report_unsupported(void);
void step_unsupported(const char *what);
/* the load key: the saved games screen (0x2ADDC(0)) */
void step_open_load(void);
extern int g_wait_horn;             /* port: live play waits for the horn before the fight's music */
/* Esc: 1 = taken by a screen (the saved games screen closes), else the game quits */
int step_escape(void);
/* Called when the land loop ends, before the objects are cleared: the screen keeps this
   last frame under the season report (the platform renders it now). */
extern void (*g_land_exit_hook)(void);
extern int g_land_quit;             /* land_run has ended (g_state 0x400: game over / quit) */
void step_begin_land(void);         /* after step_reset: a land started without a snapshot */
#define STEP_STORE 14
void step_store(uint8_t *p);        /* bug report: counters and the pass of land_run */
void step_take(const uint8_t *p);   /* after step_reset: a loaded bug report */
/* 0x19BDC: one object's step (think, velocity, timers) */
void obj_think(Obj *o);

#endif
