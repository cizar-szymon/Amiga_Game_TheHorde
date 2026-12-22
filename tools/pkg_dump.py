"""Decode The Horde .PKG archives (format in docs/FORMATS.md) and export resources.

usage:
  pkg_dump.py list   <file.pkg> [-v]
  pkg_dump.py export <file.pkg> <outdir> [--pal R.O]   sprite sets -> PNG sheets, others -> .bin

Archive  : header, entry table (u32 id, u24 offset | 0xFF << 24), resources.
Resource : a sequence of objects, each starting with FF FF FF FF, 4-byte aligned
           inside the resource. id high byte = number of objects.
Objects  : 'sprites' (u16 flags, u16 0x3000 | (frames-1), frame table, pixel data),
           'blobs'   (u16 count, u32 0, count x u32 size, data) - palettes, texts, ...,
           'font'    (glyph widths + sprite-like frame table), 'unknown'.
"""
import collections
import os
import struct
import sys

U16 = lambda d, o: struct.unpack_from('<H', d, o)[0]
U32 = lambda d, o: struct.unpack_from('<I', d, o)[0]
SIG = b'\xff\xff\xff\xff'


class Pkg:
    def __init__(self, path):
        d = self.d = open(path, 'rb').read()
        (self.sig, self.hdr_end, self.a, self.b, self.count,
         self.nextra, self.first) = struct.unpack_from('<HIIIHHI', d, 0)
        self.entries = []
        for i in range(self.count):
            rid = U32(d, 0x16 + i * 8)
            raw = U32(d, 0x1A + i * 8)
            self.entries.append((rid, raw & 0xFFFFFF))
        p = 0x16 + self.count * 8
        self.extra_ids = [U16(d, p + k * 2) for k in range(self.nextra)]

    def res(self, i):
        o = self.entries[i][1]
        e = self.entries[i + 1][1] if i + 1 < self.count else len(self.d)
        return self.d[o:e]


# ---------------------------------------------------------------- sprites

FONT_TABLE = 0x6C      # fonts: 6 header bytes + 98 bytes per-glyph data, then 96 frames (chars 32..127)


def frames(r, o, font=False):
    if font:
        n, t = 96, o + FONT_TABLE
    else:
        n, t = (U16(r, o + 6) & 0x0FFF) + 1, o + 8
    out = []
    for k in range(n):
        e = t + 16 * k
        idx, fl, x, y, w, h, off = struct.unpack_from('<HHhhHHI', r, e)
        out.append(dict(idx=idx, flags=fl, x=x, y=y, w=w, h=h, data=e + off))
    return out


def frame_end(r, f):
    if f['flags'] & 0x4000:          # RLE rows, each starts with its u16 byte length
        p = f['data']
        for _ in range(f['h']):
            p += U16(r, p)
        return p
    return f['data'] + f['w'] * f['h']   # raw pixels


def is_sprites(r, o):
    if o + 24 > len(r) or (U16(r, o + 6) & 0xF000) != 0x3000:
        return False
    fl = U16(r, o + 10)
    return fl & 0x1FFF == 0


OPS = collections.Counter()


def decode_frame(r, f):
    """w*h list of palette indices, -1 = transparent."""
    w, h = f['w'], f['h']
    if not f['flags'] & 0x4000:
        p = f['data']
        px = list(r[p:p + w * h])
    else:
        px = [-1] * (w * h)
        o = f['data']
        for y in range(h):
            n = U16(r, o)
            p, e, x = o + 2, o + n, 0
            while p < e:
                c = r[p]; p += 1
                if c == 0:
                    break
                t, cnt = c >> 6, c & 0x3F
                if t == 1:                       # 01nnnnnn: n+1 literal pixels
                    for k in range(cnt + 1):
                        if x < w:
                            px[y * w + x] = r[p + k]
                        x += 1
                    p += cnt + 1
                elif t == 2:                     # 10nnnnnn: skip n+1 transparent pixels
                    x += cnt + 1
                else:                            # 11nnnnnn v: n+1 times value v (shadows use v=0)
                    v = r[p]; p += 1
                    for k in range(cnt + 1):
                        if x < w:
                            px[y * w + x] = v
                        x += 1
                    OPS['run'] += 1
            o += n
    if f['flags'] & 0x2000:                      # horizontally mirrored copy
        px = [px[y * w + (w - 1 - x)] for y in range(h) for x in range(w)]
    return px


# ---------------------------------------------------------------- objects

def objects(r):
    """List of (kind, offset, length)."""
    o, out = 0, []
    while o + 4 <= len(r):
        if r[o:o + 3] == b'CDA':                 # CD-Audio track reference
            out.append(('cda%d' % r[o + 3], o, 4))
            o += 4
            continue
        if r[o:o + 4] != SIG:
            rest = r[o:]
            out.append(('zeros' if not any(rest) else 'junk', o, len(r) - o))
            break
        if is_sprites(r, o):
            fr = frames(r, o)
            e = max([o + 8 + 16 * len(fr)] + [frame_end(r, f) for f in fr])
            out.append(('sprites', o, e - o))
        else:
            n = U16(r, o + 4)
            sizes = [U32(r, o + 10 + 4 * k) for k in range(n)] if o + 10 + 4 * n <= len(r) else []
            e = o + 10 + 4 * n + sum(sizes)
            if n and U32(r, o + 6) == 0 and e <= len(r):
                out.append(('blobs', o, e - o))
            else:
                nxt = r.find(SIG, o + 4)
                while nxt > 0 and nxt % 4:
                    nxt = r.find(SIG, nxt + 1)
                e = nxt if nxt > 0 else len(r)
                out.append(('font' if U16(r, o + 4) == 0 and r[o + 9] == 1 else 'unknown', o, e - o))
        o = (e + 3) & ~3
    return out


def blobs(r, o):
    n = U16(r, o + 4)
    sizes = [U32(r, o + 10 + 4 * k) for k in range(n)]
    p, out = o + 10 + 4 * n, []
    for s in sizes:
        out.append(r[p:p + s]); p += s
    return out


def is_palette(c):
    return len(c) == 770 and max(c[2:]) <= 63


def palette_rgb(c):
    return [tuple(v * 255 // 63 for v in c[2 + 3 * i:5 + 3 * i]) for i in range(256)]


# ---------------------------------------------------------------- output

def sheet(r, o, pal, path, font=False):
    from PIL import Image
    fr = frames(r, o, font)
    cw = max(f['w'] for f in fr) + 2
    ch = max(f['h'] for f in fr) + 2
    cols = max(1, min(len(fr), 1280 // cw))
    rows = (len(fr) + cols - 1) // cols
    img = Image.new('RGB', (cols * cw, rows * ch), (255, 0, 255))
    pix = img.load()
    for k, f in enumerate(fr):
        if f['w'] == 0 or f['h'] == 0:
            continue
        try:
            px = decode_frame(r, f)
        except (struct.error, IndexError):
            continue
        ox, oy = (k % cols) * cw + 1, (k // cols) * ch + 1
        for i, v in enumerate(px):
            if v >= 0:
                pix[ox + i % f['w'], oy + i // f['w']] = pal[v]
    img.save(path)


def main():
    cmd, path = sys.argv[1], sys.argv[2]
    pk = Pkg(path)
    if cmd == 'list':
        print('count %d first %x extra ids %s' % (pk.count, pk.first, [hex(x) for x in pk.extra_ids]))
        for i, (rid, off) in enumerate(pk.entries):
            r = pk.res(i)
            obs = objects(r)
            c = collections.Counter(k for k, _, _ in obs)
            nobj = len([1 for k, _, _ in obs if k != 'zeros'])
            flag = '' if nobj == rid >> 8 else '  (id says %d objects)' % (rid >> 8)
            print('%2d id %04x off %06x size %7d  %s%s' % (i, rid, off, len(r), dict(c), flag))
            if '-v' in sys.argv:
                for k, o, ln in obs:
                    info = ''
                    if k == 'sprites':
                        fr = frames(r, o)
                        info = 'flags %04x, %d frames, %dx%d' % (U16(r, o + 4), len(fr), fr[0]['w'], fr[0]['h'])
                    elif k == 'blobs':
                        bs = blobs(r, o)
                        info = '%d blobs %s%s' % (len(bs), [len(b) for b in bs[:6]],
                                                  ' PALETTE' if any(is_palette(b) for b in bs) else '')
                    print('      %-8s +%06x %7d  %s' % (k, o, ln, info))
    elif cmd == 'export':
        out = sys.argv[3]
        os.makedirs(out, exist_ok=True)
        pals = {}
        for i in range(pk.count):
            r = pk.res(i)
            for j, (k, o, ln) in enumerate(objects(r)):
                if k == 'blobs':
                    for b in blobs(r, o):
                        if is_palette(b):
                            pals.setdefault((i, j), palette_rgb(b))
        if '--pal' in sys.argv:
            ri, oj = map(int, sys.argv[sys.argv.index('--pal') + 1].split('.'))
            pal = pals[(ri, oj)]
        else:
            pal = pals[min(pals)]
        for i in range(pk.count):
            r = pk.res(i)
            for j, (k, o, ln) in enumerate(objects(r)):
                name = os.path.join(out, 'r%02d_%d_%s' % (i, j, k))
                if k == 'sprites':
                    sheet(r, o, pal, name + '.png')
                elif k == 'blobs':
                    for b, data in enumerate(blobs(r, o)):
                        open('%s_%02d.bin' % (name, b), 'wb').write(data)
                else:
                    open(name + '.bin', 'wb').write(r[o:o + ln])
                    if k == 'font':
                        sheet(r, o, pal, name + '.png', font=True)
        print('palettes', sorted(pals), 'unknown RLE ops', dict(OPS))


if __name__ == '__main__':
    main()
