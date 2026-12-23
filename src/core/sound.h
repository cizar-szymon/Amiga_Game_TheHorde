/* Sound effects: the game's sound layer (0x1C4E8, 0x1C57C, 0x1C5E8, 0x1C700) over a
   four-channel driver like the Sound Blaster one (0x33028: priorities, loops), and a small
   integer mixer for platforms without hardware channels. docs/ENGINE.md, "Sound". */
#ifndef HORDE_SOUND_H
#define HORDE_SOUND_H

#include <stdint.h>

#define SND_CHANNELS 4

/* banks (blob lists of 8-bit signed samples, each ending in 0xFF and its rate as u16) */
#define SND_UI     0x0600103u   /* 0x68F1C: menus and screens */
#define SND_FIGHT  0x2600503u   /* 0x68F20 during the fight */
#define SND_PLACE  0x2800603u   /* 0x68F20 during the placement phase */
extern uint32_t g_snd_game;     /* 0x68F20: SND_FIGHT or SND_PLACE */
uint32_t snd_land_bank(void);   /* 0x7EDE8: the bank of the current land */
uint32_t snd_mod_bank(int m);   /* 0x7ED1E + 0x16 m: the bank of hordling module m */

/* a sample: 0x33BC8 (n modulo the bank's count); 0 = none */
uint32_t snd(uint32_t bank, unsigned n);
/* 0x1C57C: queued for the end of the step (8 at most); `other`: a queued sound it
   replaces (the same as sid: not queued twice) */
void snd_queue(uint32_t sid, uint32_t other, unsigned rate, unsigned prio);
/* 0x1C700: the queue played (land_run, after each inner step) */
void snd_flush(void);
/* 0x1C5E8: on a free or the oldest channel; the same sound again within 0x100 ticks
   while it still plays is dropped */
void snd_pick(uint32_t sid, uint32_t other, unsigned rate, unsigned prio);
/* 0x1C4E8: on channel ch (rate 0 = the sample's own) */
void snd_start(uint32_t sid, int ch, unsigned loop_start, unsigned loop_len, unsigned rate,
               unsigned prio);
/* snd_start after `delay` ticks (the original waits with the game stopped, 0x32FD4) */
void snd_later(uint32_t sid, int ch, unsigned delay, unsigned prio);
/* the platform, after setting g_snd_ticks: starts the delayed sounds that are due */
void snd_update(void);
void snd_stop_all(void);
/* the screens' sounds: snd_start of SND_UI n on channel 0, priority 2 (0 a move, 1 a choice) */
void snd_ui(unsigned n);
int snd_busy(void);
/* snd_ui(0) only while channel 0 is quiet (0x3350C) */
void snd_ui_quiet(void);
int snd_playing(int ch);
/* the clock of the sound layer in 128 Hz ticks (the platform's) */
extern uint32_t g_snd_ticks;

/* the platform: either plays the channels itself (hw != 0) or mixes with snd_mix. A sound
   is len bytes at offset in the memory of bank number `bank` (snd_bank_mem); bank < 0
   stops the channel. loop_len 0: once, else the part from loop_start repeats. */
typedef void (*SndHw)(int ch, int bank, uint32_t offset, uint32_t len, unsigned rate,
                      uint32_t loop_start, uint32_t loop_len);
extern SndHw g_snd_hw;
#define SND_BANKS 32
/* the memory of bank number n (8-bit signed samples between the blob headers) */
const uint8_t *snd_bank_mem(int n, uint32_t *size);
/* tests: called with every sound started (bank, n, channel, rate, priority) */
extern void (*g_snd_trace)(uint32_t bank, unsigned n, int ch, unsigned rate, unsigned prio);
/* n samples of signed 16-bit mono at out_rate Hz added from the channels */
void snd_mix(int16_t *out, int n, unsigned out_rate);

#endif
