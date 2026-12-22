#include "vel.h"
#include "le.h"
#include "../data/exe.h"

#include <string.h>

static const uint8_t *atan_tab;     /* 0x606B0: 33 u16 */
static const uint8_t *cos_tab;      /* 0x60630: 64 s16, -cos(2 pi i / 64) * 16384 */

int vel_tables_load(void)
{
    atan_tab = exe_data(0x606B0, 33 * 2);
    cos_tab = exe_data(0x60630, 64 * 2);
    return atan_tab && cos_tab ? 0 : -1;
}

int vel_cos(unsigned i)
{
    return rd_les16(cos_tab + 2 * (i & 63));
}

unsigned vel_angle(int dx, int dy)
{
    int ax, ay;
    unsigned a;
    dx = (int16_t)dx;
    dy = (int16_t)dy;
    if (dx == 0 && dy == 0)
        return VEL_STOP;
    ax = dx < 0 ? -dx : dx;
    ay = dy < 0 ? -dy : dy;
    if (ay < ax)
        a = 0x10u - rd_le16(atan_tab + 2 * (((unsigned)(ay * 32 + (ax >> 1))) / (unsigned)ax));
    else
        a = rd_le16(atan_tab + 2 * (((unsigned)(ax * 32 + (ay >> 1))) / (unsigned)ay));
    if (dx < 0)
        a = 0x40u - a;
    if (dy > 0)
        a = 0x20u - a;
    return a & 0x3F;
}

void vel_clear(uint8_t *v)
{
    memset(v, 0, 20);
    wr_le16(v, VEL_STOP);
}

static void set_axis(uint8_t *a, int val)
{
    int mag;
    int8_t sign;
    wr_le16(a, (uint16_t)val);
    if ((int16_t)val < 0) {
        mag = -(int16_t)val;
        sign = -1;
    } else {
        mag = (int16_t)val;
        sign = 1;
    }
    a[3] = (uint8_t)sign;
    a[2] = (uint8_t)((int8_t)(mag >> 7) * sign);
    a[4] = (uint8_t)(mag & 0x7F);
    a[5] = 0;
}

void vel_set(uint8_t *v, int dx, int dy, int dz)
{
    unsigned a = vel_angle(dx, dy);
    if (a == VEL_STOP && (int16_t)dz == 0) {
        vel_clear(v);
        return;
    }
    set_axis(v + 2, dx);
    set_axis(v + 8, dy);
    set_axis(v + 14, dz);
    wr_le16(v, (uint16_t)a);
}

void vel_get(const uint8_t *v, int *dx, int *dy, int *dz)
{
    *dx = rd_les16(v + 2);
    *dy = rd_les16(v + 8);
    *dz = rd_les16(v + 14);
}

void vel_add(uint8_t *v, int dx, int dy, int dz)
{
    int x, y, z;
    vel_get(v, &x, &y, &z);
    vel_set(v, (int16_t)(dx + x), (int16_t)(dy + y), (int16_t)(dz + z));
}

void vel_dir(uint8_t *v, int speed, unsigned dir)
{
    unsigned a = (dir & 7) * 8;
    int16_t sx = (int16_t)((rd_les16(cos_tab + 2 * ((a + 0x10) & 0x3F)) * speed) >> 14);
    int16_t sy = (int16_t)((speed * rd_les16(cos_tab + 2 * a)) >> 14);
    int x = sx > 0 ? speed : sx < 0 ? -speed : 0;
    int y = sy > 0 ? speed : sy < 0 ? -speed : 0;
    vel_set(v, x, y, 0);
}

static int16_t step_axis(uint8_t *a, int n)
{
    unsigned u = (unsigned)a[5] + (unsigned)(n * a[4]);
    a[5] = (uint8_t)(u & 0x7F);
    return (int16_t)((int8_t)a[2] * n + (int8_t)a[3] * (int)((u & 0xFFFF) >> 7));
}

void vel_step(uint8_t *v, int *dx, int *dy, int *dz, int n)
{
    *dx = step_axis(v + 2, n);
    *dy = step_axis(v + 8, n);
    *dz = step_axis(v + 14, n);
}
