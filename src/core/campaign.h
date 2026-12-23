/* A new game: making a land and the start of a phase (land_run 0x103BC / 0x10409). */
#ifndef HORDE_CAMPAIGN_H
#define HORDE_CAMPAIGN_H

void game_new(void);                /* cleared state of a new game */
int  land_new(unsigned land);       /* 0x28900(1): a new land from rnd(); -1 = not ported */
int  land_make(unsigned land);      /* the same from the map seed already in g */
void phase_begin(void);             /* 0x10409: Chauncey, season start, hordlings */
void waves_make(void);
int  hordling_new(unsigned type, unsigned side, unsigned dist);   /* 0x1678C */
void season_next(void);
/* season_next after the tax screen (0x2D0E0) closed */
void season_after_tax(void);
/* season_after_tax after the shop (0x2D720) closed */
void season_after_shop(void);             /* after the report: the next placement phase */              /* 0x16208: this season's hordlings */

/* a saved game made between two lands: the next land (or the end of the game) */
void campaign_next_land(void);
/* a new land from the title or after the last: its video (segue0N), then the map */
void campaign_enter(void);
/* the video of a lost game, or NULL (game_main after land_run) */
const char *campaign_fail_video(void);
/* the word "dolldoor": the land won at once */
void campaign_land_won(void);
/* the word "rollout": every video (0x1AAC8) instead of the one of the lost game; 0 = none */
int campaign_all_videos(void);

#endif
