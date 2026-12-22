/* End of a season (land loop 0x103BC after the last hordling): the object pass 0x188C8,
   the map counts 0x1CF54 and the report box 0x1D970. */
#ifndef HORDE_SEASON_H
#define HORDE_SEASON_H
#include "../data/sprite.h"

/* 0x188C8: objects after a phase; returns the crops harvested (kinds 9..0x0B) */
unsigned season_end_objects(void);
/* 0x1CF54: counts of what stands on the map (layout in season.c); returns bad cows */
unsigned map_counts(uint32_t n[8]);
/* 0x1D970 up to the box: counts, income, the box texts; then the report waits for a click */
void season_report(unsigned crops);
/* the report box is on the screen (waiting for a click, 0x21FD0) */
extern int g_report;
/* one input word while the report is up; 1 = the click came */
int season_report_input(uint32_t w);
void season_report_draw(Surface *s);

#endif
