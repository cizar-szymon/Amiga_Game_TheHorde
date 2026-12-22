"""LZHUF decoder (Okumura/Yoshizaki LZSS + adaptive Huffman) as used by The Horde's
stream module (EXE: open 0x36AC8, StartHuff 0x36A04).

Parameters found in the EXE: N = 4096, F = 16 (standard LZHUF uses 60), THRESHOLD = 2,
so N_CHAR = 270, T = 539, R = 538; ring buffer filled with spaces, r starts at N - F.
Stream: u32 little-endian output size, then the bit stream (MSB first).

usage: lzhuf.py <in> [<out>]
"""
import struct
import sys

N, F, THRESHOLD = 4096, 16, 2
N_CHAR = 256 - THRESHOLD + F
T = N_CHAR * 2 - 1
R = T - 1
MAX_FREQ = 0x8000

# position decoding tables (standard LZHUF), built as in lzhuf.c
_dc = ([0x00] * 32 + [0x01] * 16 + [0x02] * 16 + [0x03] * 16 +
       [c for c in range(0x04, 0x0C) for _ in range(8)] +
       [c for c in range(0x0C, 0x18) for _ in range(4)] +
       [c for c in range(0x18, 0x30) for _ in range(2)] +
       list(range(0x30, 0x40)))
_dl = [3] * 32 + [4] * 48 + [5] * 64 + [6] * 48 + [7] * 48 + [8] * 16
assert len(_dc) == 256 and len(_dl) == 256
D_CODE, D_LEN = _dc, _dl


class Bits:
    def __init__(self, buf, p):
        self.buf, self.p, self.v, self.n = buf, p, 0, 0

    def bit(self):
        if self.n == 0:
            self.v = self.buf[self.p] if self.p < len(self.buf) else 0
            self.p += 1
            self.n = 8
        self.n -= 1
        return (self.v >> self.n) & 1

    def byte(self):
        x = 0
        for _ in range(8):
            x = (x << 1) | self.bit()
        return x


def decode(buf):
    size = struct.unpack_from('<I', buf, 0)[0]
    freq = [0] * (T + 1)
    son = [0] * T
    prnt = [0] * (T + N_CHAR)
    for i in range(N_CHAR):
        freq[i] = 1
        son[i] = i + T
        prnt[i + T] = i
    i, j = 0, N_CHAR
    while j <= R:
        freq[j] = freq[i] + freq[i + 1]
        son[j] = i
        prnt[i] = prnt[i + 1] = j
        i += 2
        j += 1
    freq[T] = 0xFFFF
    prnt[R] = 0

    def reconst():
        j = 0
        for i in range(T):
            if son[i] >= T:
                freq[j] = (freq[i] + 1) // 2
                son[j] = son[i]
                j += 1
        i, j = 0, N_CHAR
        while j < T:
            k = i + 1
            f = freq[j] = freq[i] + freq[k]
            k = j - 1
            while f < freq[k]:
                k -= 1
            k += 1
            freq[k + 1:j + 1] = freq[k:j]
            freq[k] = f
            son[k + 1:j + 1] = son[k:j]
            son[k] = i
            i += 2
            j += 1
        for i in range(T):
            k = son[i]
            if k >= T:
                prnt[k] = i
            else:
                prnt[k] = prnt[k + 1] = i

    def update(c):
        if freq[R] == MAX_FREQ:
            reconst()
        c = prnt[c + T]
        while True:
            freq[c] += 1
            k = freq[c]
            l = c + 1
            if k > freq[l]:
                while k > freq[l + 1]:
                    l += 1
                freq[c] = freq[l]
                freq[l] = k
                i = son[c]
                prnt[i] = l
                if i < T:
                    prnt[i + 1] = l
                j = son[l]
                son[l] = i
                prnt[j] = c
                if j < T:
                    prnt[j + 1] = c
                son[c] = j
                c = l
            c = prnt[c]
            if c == 0:
                break

    bits = Bits(buf, 4)

    def decode_char():
        c = son[R]
        while c < T:
            c = son[c + bits.bit()]
        c -= T
        update(c)
        return c

    def decode_position():
        i = bits.byte()
        c = D_CODE[i] << 6
        j = D_LEN[i] - 2
        while j:
            i = (i << 1) | bits.bit()
            j -= 1
        return c | (i & 0x3F)

    ring = bytearray(b' ' * N)
    r = N - F
    out = bytearray()
    while len(out) < size:
        c = decode_char()
        if c < 256:
            out.append(c)
            ring[r] = c
            r = (r + 1) & (N - 1)
        else:
            i = (r - decode_position() - 1) & (N - 1)
            j = c - 255 + THRESHOLD
            for k in range(j):
                c = ring[(i + k) & (N - 1)]
                out.append(c)
                ring[r] = c
                r = (r + 1) & (N - 1)
    return bytes(out[:size]), size, bits.p


if __name__ == '__main__':
    data = open(sys.argv[1], 'rb').read()
    out, size, used = decode(data)
    print('declared %d decoded %d used %d of %d input bytes' % (size, len(out), used, len(data)))
    if len(sys.argv) > 2:
        open(sys.argv[2], 'wb').write(out)
