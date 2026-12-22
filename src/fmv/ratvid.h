/* RATVID video streams (.VDO, .VDX of the CD; docs/FORMATS.md). The decoder reads the
   file a frame at a time; a second reader on the same file can take only the sound. */
#ifndef HORDE_RATVID_H
#define HORDE_RATVID_H

#include <stdint.h>
#include <stdio.h>

typedef struct {
    FILE *f;
    int audio_only;
    unsigned nseg, seg;             /* segments of a .VDX (1 for a .VDO), the current one */
    unsigned frames, frame;         /* frames of the segment, the next one */
    unsigned fps, rate, abytes, w, h, ncol;
    uint8_t pal[768];               /* the segment's colours, 8 bits a component */
    int pal_new;                    /* set when a segment starts: its colours apply */
    uint8_t *pix;                   /* w * h, carried over from segment to segment */
    uint8_t *in, *mask, *vals;      /* scratch: the frame's bytes, its mask and pixels */
    uint32_t in_cap, mask_cap, vals_cap;
    uint8_t audio[4000];            /* the frame's sound, unsigned 8-bit */
    unsigned alen;
} Ratvid;

/* 0 = open, -1 = no such file or not a video */
int rv_open(Ratvid *v, const char *path, int audio_only);
/* the next frame: 1 = decoded (pix, audio), 0 = the end, -1 = a broken file */
int rv_next(Ratvid *v);
void rv_close(Ratvid *v);

#endif
