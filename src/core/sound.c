/* Sound effects (docs/ENGINE.md, "Sound"). The game layer keeps per channel the sound it
   started and when (0x7FD0C), an order of the channels from the oldest use (0x60FB0) and a
   queue of 8 sounds for the end of a step (0x7FC98). The driver (0x33028) starts a sound on
   a channel unless the channel still plays one of a higher priority; whether a channel
   still plays is worked out here from the sample's length and rate, so the game layer does
   not depend on the platform. */
#include "sound.h"
#include "game.h"
#include "assets.h"
#include "le.h"
#include <string.h>

uint32_t g_snd_game = SND_PLACE;
uint32_t g_snd_ticks;
SndHw g_snd_hw;
void (*g_snd_trace)(uint32_t bank, unsigned n, int ch, unsigned rate, unsigned prio);

#define BANKS SND_BANKS
static uint32_t bank_id[BANKS];
static int bank_n;

/* the game layer */
static uint32_t ch_sid[SND_CHANNELS];       /* 0x7FD0C */
static uint32_t ch_time[SND_CHANNELS];      /* 0x7FD10 */
static uint8_t order[4] = { 0, 1, 2, 3 };   /* 0x60FB0, [3] the last used */
static struct { uint32_t sid, other; unsigned rate, prio; } queue[8];   /* 0x7FC98 */
static int queue_n;                         /* 0x7FD09 */

/* the driver */
static uint32_t drv_end[SND_CHANNELS];      /* tick when the channel is quiet again */
static unsigned drv_prio[SND_CHANNELS];     /* 0x82739 */
static struct {
    const int8_t *data;
    uint32_t len, pos, step;                /* pos and step 16.16 */
    uint32_t loop_start, loop_len;
} mix[SND_CHANNELS];

static const uint32_t land_bank[5] = { 0x3800B03, 0x3C00E03, 0x4201203, 0x4A01703, 0x5201C03 };
static const uint32_t mod_bank[8] = { 0x2C00803, 0x5601D03, 0x5801E03, 0x5A01F03,
                                      0x4000F03, 0x4601303, 0x4E01803, 0x5C02003 };

uint32_t snd_land_bank(void) { return land_bank[g.land < 5 ? g.land : 0]; }
uint32_t snd_mod_bank(int m) { return m >= 0 && m < 8 ? mod_bank[m] : 0; }

uint32_t snd(uint32_t bank, unsigned n)
{
    const uint8_t *o;
    int i, cnt;
    if (!bank || !(o = pkg_asset(&ga.pkg, bank, 0)) || (cnt = pkg_blob_count(o)) <= 0)
        return 0;
    for (i = 0; i < bank_n && bank_id[i] != bank; i++)
        ;
    if (i == bank_n) {
        if (bank_n == BANKS)
            return 0;
        bank_id[bank_n++] = bank;
    }
    return (uint32_t)(i + 1) << 8 | (n % (unsigned)cnt);
}

const uint8_t *snd_bank_mem(int n, uint32_t *size)
{
    return n >= 0 && n < bank_n ? pkg_asset(&ga.pkg, bank_id[n], size) : 0;
}

static const int8_t *sample(uint32_t sid, uint32_t *len, unsigned *rate)
{
    unsigned b = (sid >> 8) - 1;
    const uint8_t *o, *d;
    uint32_t size;
    if (!sid || b >= (unsigned)bank_n || !(o = pkg_asset(&ga.pkg, bank_id[b], 0)) ||
        !(d = pkg_blob(o, (int)(sid & 0xFF), &size)) || size < 4)
        return 0;
    *len = size - 3;                        /* 0x2FEE8 */
    *rate = rd_le16(d + size - 2);          /* 0x2FEAC */
    return (const int8_t *)d;
}

int snd_playing(int ch)
{
    return (int32_t)(drv_end[ch] - g_snd_ticks) > 0;
}

/* 0x33564: does any channel still play (a looping sound does not count, the port would
   wait for ever) */
int snd_busy(void)
{
    int c;
    for (c = 0; c < SND_CHANNELS; c++) {
        int32_t left = (int32_t)(drv_end[c] - g_snd_ticks);
        if (left > 0 && left < 0x40000000)
            return 1;
    }
    return 0;
}

void snd_start(uint32_t sid, int ch, unsigned loop_start, unsigned loop_len, unsigned rate,
               unsigned prio)
{
    const int8_t *d;
    uint32_t len;
    unsigned own;
    if ((g.flags & 0x10) || ch < 0 || ch >= SND_CHANNELS || !(d = sample(sid, &len, &own)))
        return;
    if (!rate)
        rate = own;
    if (!rate || !len)
        return;
    if (snd_playing(ch) && drv_prio[ch] > prio)  /* 0x33028 */
        return;
    drv_prio[ch] = prio;
    if (g_snd_trace)
        g_snd_trace(bank_id[(sid >> 8) - 1], sid & 0xFF, ch, rate, prio);
    if (loop_len) {
        if (loop_start + loop_len > len)
            return;
        drv_end[ch] = g_snd_ticks + 0x7FFFFFFFu;
        len = loop_start + loop_len;
    } else
        drv_end[ch] = g_snd_ticks + (len * 128u + rate - 1) / rate;
    if (g_snd_hw) {
        unsigned b = (sid >> 8) - 1;
        g_snd_hw(ch, (int)b, (uint32_t)((const uint8_t *)d - pkg_asset(&ga.pkg, bank_id[b], 0)),
                 len, rate, loop_start, loop_len);
        return;
    }
    mix[ch].data = d;
    mix[ch].len = len;
    mix[ch].pos = 0;
    mix[ch].step = rate;                    /* scaled by the output rate in snd_mix */
    mix[ch].loop_start = loop_start;
    mix[ch].loop_len = loop_len;
}

static struct { uint32_t sid, at; int ch; unsigned prio; } later[4];
static int later_n;

void snd_later(uint32_t sid, int ch, unsigned delay, unsigned prio)
{
    if (later_n < 4 && sid) {
        later[later_n].sid = sid;
        later[later_n].at = g_snd_ticks + delay;
        later[later_n].ch = ch;
        later[later_n++].prio = prio;
    }
}

void snd_update(void)
{
    int i = 0;
    while (i < later_n)
        if ((int32_t)(g_snd_ticks - later[i].at) >= 0) {
            snd_start(later[i].sid, later[i].ch, 0, 0, 0, later[i].prio);
            later[i] = later[--later_n];
        } else
            i++;
}

void snd_stop_all(void)
{
    int c;
    later_n = 0;
    for (c = 0; c < SND_CHANNELS; c++) {
        drv_end[c] = g_snd_ticks;
        ch_sid[c] = 0;
        mix[c].data = 0;
        if (g_snd_hw)
            g_snd_hw(c, -1, 0, 0, 0, 0, 0);
    }
    queue_n = 0;
}

void snd_ui(unsigned n)
{
    snd_start(snd(SND_UI, n), 0, 0, 0, 0, 2);
}

void snd_ui_quiet(void)
{
    if (!snd_playing(0))
        snd_ui(0);
}

void snd_pick(uint32_t sid, uint32_t other, unsigned rate, unsigned prio)
{
    uint32_t t = g_snd_ticks;
    int c, k;
    if (!sid)
        return;
    for (c = 0; c < SND_CHANNELS; c++)
        if (sid == ch_sid[c] || (other && other == ch_sid[c])) {
            if (sid == ch_sid[c] && sid == other && t - ch_time[c] < 0x100 && snd_playing(c))
                return;
            break;
        }
    if (c == SND_CHANNELS) {
        for (c = 0; c < SND_CHANNELS && snd_playing(c); c++)
            ;
        if (c == SND_CHANNELS)
            c = order[0];
    }
    ch_sid[c] = sid;
    ch_time[c] = t;
    for (k = 0; k < 3; k++)
        if (order[k] == c) {
            memmove(order + k, order + k + 1, (size_t)(3 - k));
            break;
        }
    order[3] = (uint8_t)c;
    snd_start(sid, c, 0, 0, rate, prio);
}

void snd_queue(uint32_t sid, uint32_t other, unsigned rate, unsigned prio)
{
    int i = queue_n;
    if (!sid)
        return;
    if (other)
        for (i = 0; i < queue_n; i++)
            if (queue[i].sid == other) {
                if (sid == other)
                    return;
                break;
            }
    if (i >= 8)
        return;
    if (i == queue_n)
        queue_n++;
    queue[i].sid = sid;
    queue[i].other = other;
    queue[i].rate = rate;
    queue[i].prio = prio;
}

void snd_flush(void)
{
    while (queue_n) {
        queue_n--;
        snd_pick(queue[queue_n].sid, queue[queue_n].other, queue[queue_n].rate,
                 queue[queue_n].prio);
    }
}

void snd_mix(int16_t *out, int n, unsigned out_rate)
{
    int c, i;
    memset(out, 0, (size_t)n * sizeof *out);
    if (!out_rate)
        return;
    for (c = 0; c < SND_CHANNELS; c++) {
        uint32_t step, end;
        if (!mix[c].data)
            continue;
        step = (uint32_t)(((uint32_t)mix[c].step << 16) / out_rate);
        end = mix[c].len << 16;
        for (i = 0; i < n; i++) {
            int v;
            if (mix[c].pos >= end) {
                if (!mix[c].loop_len) {
                    mix[c].data = 0;
                    break;
                }
                mix[c].pos -= mix[c].loop_len << 16;
            }
            v = out[i] + mix[c].data[mix[c].pos >> 16] * 64;
            out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            mix[c].pos += step;
        }
    }
}
