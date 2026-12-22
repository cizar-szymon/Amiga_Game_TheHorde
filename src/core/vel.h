/* Velocities of the original (0x117CC…0x119D4), kept in the original 20-byte layout so the
   saved state stays byte-equal:
     +0x00 u16 angle (0..63 on the circle, 0x40 = not moving)
     per axis i (x, y, z) at 2 + 6 i: s16 value (1/128 units per step), s8 whole part
     (with sign), s8 sign (+1 / -1), u8 fraction (7 bits), u8 fraction accumulator.
   Directions 0..7 start up and go clockwise; 8 = none (docs/ENGINE.md). */
#ifndef HORDE_VEL_H
#define HORDE_VEL_H

#include <stdint.h>

#define VEL_STOP 0x40

int  vel_tables_load(void);              /* angle and direction tables from the EXE */
int vel_cos(unsigned i);                /* table 0x60630: -cos(2 pi i / 64) * 16384 */
unsigned vel_angle(int dx, int dy);      /* 0x11724: 0..63, 0x40 for (0, 0) */
void vel_clear(uint8_t *v);              /* all zero, angle 0x40 */
void vel_set(uint8_t *v, int dx, int dy, int dz);          /* 0x118C0 */
void vel_add(uint8_t *v, int dx, int dy, int dz);          /* 0x119B8 */
void vel_dir(uint8_t *v, int speed, unsigned dir);         /* 0x119D4 */
void vel_get(const uint8_t *v, int *dx, int *dy, int *dz); /* 0x117CC: the s16 values */
/* 0x117E4: movement for n steps, advances the fraction accumulators */
void vel_step(uint8_t *v, int *dx, int *dy, int *dz, int n);

#endif
