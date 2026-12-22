"""Decode The Horde RATVID videos (.VDO / .VDX), format in docs/FORMATS.md.

usage: ratvid.py <file> <outdir> [--frames a,b,c | --every N] [--sheet]

Writes outdir/audio.wav (8-bit mono, rate from the header) and PNG frames.
Decoder follows the game's player (EXE 0x3CCB4 header, 0x3D0BC frame, 0x451F2 RLE,
0x45B80 / 0x45BC8 mask apply).
"""
import os
import struct
import sys
import wave


def rle(buf, p):
    """Game RLE: u16 out size, u16 unused, then c&0x80: run of (c&0x7f [0x7f -> u16]) + 1 of
    next byte; else c literal bytes."""
    size = struct.unpack_from('<H', buf, p)[0]
    p += 4
    out = bytearray()
    while len(out) < size:
        c = buf[p]; p += 1
        if c & 0x80:
            n = c & 0x7F
            if n == 0x7F:
                n = struct.unpack_from('<H', buf, p)[0]; p += 2
            n += 1
            out += bytes([buf[p]]) * n; p += 1
        else:
            out += buf[p:p + c]; p += c
    return bytes(out[:size])


class RatVid:
    """One RATVID stream. A .VDX file is u16 segment count + that many streams back to back."""

    def __init__(self, path, data=None, base=None):
        d = self.d = data if data is not None else open(path, 'rb').read()
        if base is None:
            base = d.find(b'RATVID')
        if d[base:base + 6] != b'RATVID':
            raise SystemExit('no RATVID header at %d' % base)
        self.base = base
        self.frame = bytearray()
        (self.version, self.fps, self.audio, self.rate, self.abytes, self.unk,
         self.frames, self.w, self.h, self.ncol) = struct.unpack_from('<HBBHHHHHHH', d, base + 6)
        p = base + 0x18
        self.palette = d[p:p + 3 * self.ncol]
        self.pos = p + 3 * self.ncol
        self.frame = bytearray(self.w * self.h)
        self.sound = bytearray()

    def start_next(self):
        """Re-read the header of the next segment, keeping the picture (as the game does)."""
        old = self.frame
        self.__init__(None, self.d, self.pos)
        if len(old) == len(self.frame):
            self.frame[:] = old

    def u16(self):
        v = struct.unpack_from('<H', self.d, self.pos)[0]
        self.pos += 2
        return v

    def read(self, n):
        b = self.d[self.pos:self.pos + n]
        self.pos += n
        return b

    def apply_mask(self, mask, pix, vert):
        w, h = self.w, self.h
        f = self.frame
        pi = 0
        for y in range(h):
            row = y * w
            if vert and y > 0:
                f[row:row + w] = f[row - w:row]
            for bx in range(w // 8):
                m = mask[y * (w // 8) + bx]
                if not m:
                    continue
                for bit in range(8):
                    if m & (0x80 >> bit):
                        f[row + bx * 8 + bit] = pix[pi]; pi += 1
        return pi

    def next_frame(self):
        """Decode one frame; returns kind string."""
        t = self.u16()
        kind = 'repeat'
        vert = False
        if t != 0:
            if t == 2:
                vert = True
                t = self.u16()
            if t == 1:
                n = self.u16()
                self.frame[:] = rle(self.read(n), 0)
                kind = 'key'
            else:
                if t & 0x8000:
                    mask = rle(self.read(t & 0x7FFF), 0)
                else:
                    mask = self.read(t)
                n = self.u16()
                if n == 0xFFFF:
                    n = self.u16()
                    pix = rle(self.read(n), 0)
                elif n:
                    pix = self.read(n)
                else:
                    pix = b''
                self.apply_mask(mask, pix, vert)
                kind = 'vdelta' if vert else 'delta'
        if self.audio:
            self.sound += self.read(self.abytes)
        return kind

    def rgb(self):
        pal = self.palette
        return [tuple(pal[3 * i:3 * i + 3]) for i in range(self.ncol)]


def main():
    path, out = sys.argv[1], sys.argv[2]
    raw = open(path, 'rb').read()
    nseg = 1 if raw[:6] == b'RATVID' else struct.unpack_from('<H', raw, 0)[0]
    v = RatVid(path, raw)
    os.makedirs(out, exist_ok=True)
    print('version %d fps %d audio %d rate %d bytes/frame %d unk %d frames %d size %dx%d colours %d' %
          (v.version, v.fps, v.audio, v.rate, v.abytes, v.unk, v.frames, v.w, v.h, v.ncol))
    want = set()
    every = 0
    if '--frames' in sys.argv:
        want = set(int(x) for x in sys.argv[sys.argv.index('--frames') + 1].split(','))
    if '--every' in sys.argv:
        every = int(sys.argv[sys.argv.index('--every') + 1])
    from PIL import Image
    pal = v.rgb()
    flat = [c for rgbv in pal for c in rgbv] + [0] * (768 - 3 * len(pal))
    kinds = {}
    shots = []
    sound = bytearray()
    total = 0
    for seg in range(nseg):
        if seg:
            sound += v.sound
            v.start_next()
            pal = v.rgb()
            flat = [c for rgbv in pal for c in rgbv] + [0] * (768 - 3 * len(pal))
        for j in range(v.frames):
            i = total + j
            k = v.next_frame()
            kinds[k] = kinds.get(k, 0) + 1
            if i in want or (every and i % every == 0):
                im = Image.frombytes('P', (v.w, v.h), bytes(v.frame))
                im.putpalette(flat)
                shots.append(im.convert('RGB'))
                im.convert('RGB').save(os.path.join(out, 'f%04d.png' % i))
        total += v.frames
    sound += v.sound
    print('segments %d frames %d (%.1f s) kinds %s end at %d of %d' %
          (nseg, total, total / v.fps, kinds, v.pos, len(v.d)))
    if v.audio:
        w = wave.open(os.path.join(out, 'audio.wav'), 'wb')
        w.setnchannels(1); w.setsampwidth(1); w.setframerate(v.rate)
        w.writeframes(bytes(sound)); w.close()
    if '--sheet' in sys.argv and shots:
        cols = min(6, len(shots))
        rows = (len(shots) + cols - 1) // cols
        sh = Image.new('RGB', (cols * v.w, rows * v.h))
        for k, im in enumerate(shots):
            sh.paste(im, ((k % cols) * v.w, (k // cols) * v.h))
        sh.save(os.path.join(out, 'sheet.png'))


if __name__ == '__main__':
    main()
