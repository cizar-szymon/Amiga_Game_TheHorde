#include "lzhuf.h"
#include "../core/le.h"

#include <stdlib.h>
#include <string.h>

#define N         4096
#define F         16
#define THRESHOLD 2
#define N_CHAR    (256 - THRESHOLD + F)
#define T         (N_CHAR * 2 - 1)
#define R         (T - 1)
#define MAX_FREQ  0x8000

typedef struct {
    uint16_t freq[T + 1];
    int16_t  prnt[T + N_CHAR];
    int16_t  son[T];
    uint8_t  d_code[256], d_len[256];
    const uint8_t *in, *end;
    unsigned bitbuf, bitcnt;
} Lz;

static int get_bit(Lz *z)
{
    if (z->bitcnt == 0) {
        z->bitbuf = z->in < z->end ? *z->in : 0;
        z->in++;
        z->bitcnt = 8;
    }
    z->bitcnt--;
    return (z->bitbuf >> z->bitcnt) & 1;
}

static int get_byte(Lz *z)
{
    int i, x = 0;
    for (i = 0; i < 8; i++)
        x = (x << 1) | get_bit(z);
    return x;
}

static void build_tables(Lz *z)
{
    /* runs of (count, code length) as in the original lzhuf.c tables */
    static const struct { int count, len; } runs[] = {
        {32, 3}, {48, 4}, {64, 5}, {48, 6}, {48, 7}, {16, 8}
    };
    static const int per_code[] = {32, 16, 8, 4, 2, 1};
    int r, i = 0, code = 0;
    for (r = 0; r < 6; r++) {
        int k;
        for (k = 0; k < runs[r].count; k++, i++) {
            z->d_len[i] = (uint8_t)runs[r].len;
            z->d_code[i] = (uint8_t)(code + k / per_code[r]);
        }
        code += runs[r].count / per_code[r];
    }
}

static void start_huff(Lz *z)
{
    int i, j;
    for (i = 0; i < N_CHAR; i++) {
        z->freq[i] = 1;
        z->son[i] = (int16_t)(i + T);
        z->prnt[i + T] = (int16_t)i;
    }
    i = 0;
    j = N_CHAR;
    while (j <= R) {
        z->freq[j] = (uint16_t)(z->freq[i] + z->freq[i + 1]);
        z->son[j] = (int16_t)i;
        z->prnt[i] = z->prnt[i + 1] = (int16_t)j;
        i += 2;
        j++;
    }
    z->freq[T] = 0xFFFF;
    z->prnt[R] = 0;
}

static void reconst(Lz *z)
{
    int i, j, k;
    unsigned f, l;
    j = 0;
    for (i = 0; i < T; i++) {
        if (z->son[i] >= T) {
            z->freq[j] = (uint16_t)((z->freq[i] + 1) / 2);
            z->son[j] = z->son[i];
            j++;
        }
    }
    for (i = 0, j = N_CHAR; j < T; i += 2, j++) {
        k = i + 1;
        f = z->freq[j] = (uint16_t)(z->freq[i] + z->freq[k]);
        for (k = j - 1; f < z->freq[k]; k--)
            ;
        k++;
        l = (unsigned)(j - k) * sizeof(z->freq[0]);
        memmove(&z->freq[k + 1], &z->freq[k], l);
        z->freq[k] = (uint16_t)f;
        l = (unsigned)(j - k) * sizeof(z->son[0]);
        memmove(&z->son[k + 1], &z->son[k], l);
        z->son[k] = (int16_t)i;
    }
    for (i = 0; i < T; i++) {
        k = z->son[i];
        if (k >= T)
            z->prnt[k] = (int16_t)i;
        else
            z->prnt[k] = z->prnt[k + 1] = (int16_t)i;
    }
}

static void update(Lz *z, int c)
{
    int i, j, k, l;
    if (z->freq[R] == MAX_FREQ)
        reconst(z);
    c = z->prnt[c + T];
    do {
        k = ++z->freq[c];
        l = c + 1;
        if ((unsigned)k > z->freq[l]) {
            while ((unsigned)k > z->freq[++l])
                ;
            l--;
            z->freq[c] = z->freq[l];
            z->freq[l] = (uint16_t)k;
            i = z->son[c];
            z->prnt[i] = (int16_t)l;
            if (i < T)
                z->prnt[i + 1] = (int16_t)l;
            j = z->son[l];
            z->son[l] = (int16_t)i;
            z->prnt[j] = (int16_t)c;
            if (j < T)
                z->prnt[j + 1] = (int16_t)c;
            z->son[c] = (int16_t)j;
            c = l;
        }
    } while ((c = z->prnt[c]) != 0);
}

static int decode_char(Lz *z)
{
    int c = z->son[R];
    while (c < T)
        c = z->son[c + get_bit(z)];
    c -= T;
    update(z, c);
    return c;
}

static int decode_position(Lz *z)
{
    int i = get_byte(z), j, c;
    c = z->d_code[i] << 6;
    j = z->d_len[i] - 2;
    while (j--)
        i = (i << 1) | get_bit(z);
    return c | (i & 0x3F);
}

uint8_t *lzhuf_decode(const uint8_t *in, uint32_t in_size, uint32_t *out_size)
{
    Lz *z;
    uint8_t *out, ring[N];
    uint32_t size, n = 0;
    int r;

    if (in_size < 4)
        return NULL;
    size = rd_le32(in);
    z = (Lz *)calloc(1, sizeof(Lz));
    out = (uint8_t *)malloc(size ? size : 1);
    if (!z || !out) {
        free(z);
        free(out);
        return NULL;
    }
    z->in = in + 4;
    z->end = in + in_size;
    build_tables(z);
    start_huff(z);
    memset(ring, ' ', N);
    r = N - F;
    while (n < size) {
        int c = decode_char(z);
        if (c < 256) {
            out[n++] = (uint8_t)c;
            ring[r] = (uint8_t)c;
            r = (r + 1) & (N - 1);
        } else {
            int i = (r - decode_position(z) - 1) & (N - 1);
            int j = c - 255 + THRESHOLD, k;
            for (k = 0; k < j && n < size; k++) {
                uint8_t b = ring[(i + k) & (N - 1)];
                out[n++] = b;
                ring[r] = b;
                r = (r + 1) & (N - 1);
            }
        }
    }
    free(z);
    *out_size = size;
    return out;
}

/* ---- encoder: the mirror of the decoder above (greedy matches, hash chains) ---- */

typedef struct {
    uint8_t *out;
    uint32_t n, cap;
    unsigned acc, nbits;
} Bits;

static void put_bits(Bits *b, unsigned v, int n)   /* the low n bits of v, highest first */
{
    while (n--) {
        b->acc = (b->acc << 1) | ((v >> n) & 1);
        if (++b->nbits == 8) {
            if (b->n < b->cap)
                b->out[b->n] = (uint8_t)b->acc;
            b->n++;
            b->acc = b->nbits = 0;
        }
    }
}

static void encode_char(Lz *z, Bits *b, int c)
{
    uint8_t path[T];
    int k = z->prnt[c + T], n = 0;
    do {
        path[n++] = (uint8_t)(k & 1);
    } while ((k = z->prnt[k]) != R);
    while (n--)
        put_bits(b, path[n], 1);
    update(z, c);
}

static void encode_position(Lz *z, Bits *b, unsigned pos)
{
    unsigned hi = pos >> 6, i;
    for (i = 0; i < 256; i++)              /* the first byte value whose code is hi */
        if (z->d_code[i] == hi)
            break;
    put_bits(b, i >> (8 - z->d_len[i]), z->d_len[i]);
    put_bits(b, pos & 0x3F, 6);
}

#define HBITS 12
uint8_t *lzhuf_encode(const uint8_t *in, uint32_t size, uint32_t *out_size)
{
    Lz *z = (Lz *)calloc(1, sizeof(Lz));
    int32_t *head = (int32_t *)malloc(sizeof(int32_t) << HBITS);
    int32_t *prev = (int32_t *)malloc(sizeof(int32_t) * (size ? size : 1));
    Bits b;
    uint32_t p = 0, q;
    b.cap = size + size / 8 + 64;
    b.out = (uint8_t *)malloc(b.cap);
    b.n = 4;
    b.acc = b.nbits = 0;
    if (!z || !head || !prev || !b.out) {
        free(z); free(head); free(prev); free(b.out);
        return NULL;
    }
    for (q = 0; q < (1u << HBITS); q++)
        head[q] = -1;
    build_tables(z);
    start_huff(z);
    while (p < size) {
        unsigned best = 0, bestd = 0, h = 0;
        if (p + 2 < size) {
            int32_t c;
            h = ((unsigned)in[p] << 8 ^ (unsigned)in[p + 1] << 4 ^ in[p + 2]) & ((1u << HBITS) - 1);
            for (c = head[h]; c >= 0 && p - (uint32_t)c <= N - F; c = prev[c]) {
                unsigned len = 0;
                while (len < F && p + len < size && in[c + len] == in[p + len])
                    len++;
                if (len > best) {
                    best = len;
                    bestd = p - (uint32_t)c;
                    if (len == F)
                        break;
                }
            }
        }
        if (best > THRESHOLD) {
            encode_char(z, &b, (int)(best + 255 - THRESHOLD));
            encode_position(z, &b, bestd - 1);
        } else {
            best = 1;
            encode_char(z, &b, in[p]);
        }
        while (best--) {                     /* every position goes into the chains */
            if (p + 2 < size) {
                h = ((unsigned)in[p] << 8 ^ (unsigned)in[p + 1] << 4 ^ in[p + 2]) & ((1u << HBITS) - 1);
                prev[p] = head[h];
                head[h] = (int32_t)p;
            }
            p++;
        }
    }
    if (b.nbits)
        put_bits(&b, 0, 8 - (int)b.nbits);
    free(z); free(head); free(prev);
    if (b.n > b.cap) {
        free(b.out);
        return NULL;
    }
    wr_le32(b.out, size);
    *out_size = b.n;
    return b.out;
}
