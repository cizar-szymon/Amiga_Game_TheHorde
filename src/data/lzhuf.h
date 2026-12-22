/* LZHUF streams (saved games, demo resource 4): Okumura/Yoshizaki LZSS + adaptive
   Huffman with N = 4096, F = 16, THRESHOLD = 2. Stream = u32 LE size + bits (MSB first). */
#ifndef HORDE_LZHUF_H
#define HORDE_LZHUF_H

#include <stdint.h>

/* Returns a malloc'd buffer with the unpacked data (size in *out_size) or NULL. */
uint8_t *lzhuf_decode(const uint8_t *in, uint32_t in_size, uint32_t *out_size);

/* Packs size bytes into a stream the decoder (and the original) reads; malloc'd. */
uint8_t *lzhuf_encode(const uint8_t *in, uint32_t size, uint32_t *out_size);

#endif
