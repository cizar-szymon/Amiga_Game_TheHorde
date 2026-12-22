"""Compares a frame of the port with a frame of the DOS original (both 320x200 images).

    python tools/cmp_frame.py PORT.bmp ORIG.png [--search N] [--diff OUT.png]

Finds the offset (dx, dy) with the most equal pixels (searching +-N pixels, default 16),
prints the share of equal pixels and optionally writes a difference image
(black = equal, red = different, yellow = black hole in the port's frame).
The original is grabbed unscaled with tools/dosbox_raw.bat + tools/winshot.py shot.
"""
import argparse
from PIL import Image


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('port'); ap.add_argument('orig')
    ap.add_argument('--search', type=int, default=16)
    ap.add_argument('--diff')
    a = ap.parse_args()
    A = Image.open(a.port).convert('RGB'); B = Image.open(a.orig).convert('RGB')
    w, h = min(A.width, B.width), min(A.height, B.height)
    pa, pb = A.load(), B.load()
    m = a.search
    best = (-1, 0, 0)
    for dy in range(-m, m + 1):
        for dx in range(-m, m + 1):
            n = 0
            for y in range(m, h - m, 4):
                for x in range(m, w - m, 4):
                    n += pa[x, y] == pb[x + dx, y + dy]
            best = max(best, (n, dx, dy))
    _, dx, dy = best
    d = Image.new('RGB', (w, h)); pd = d.load()
    same = total = 0
    for y in range(h):
        for x in range(w):
            if not (0 <= x + dx < w and 0 <= y + dy < h):
                continue
            total += 1
            o, p = pb[x + dx, y + dy], pa[x, y]
            if o == p:
                same += 1
            else:
                pd[x, y] = (255, 255, 0) if p == (0, 0, 0) else (255, 0, 0)
    print('offset dx=%d dy=%d: %d of %d pixels equal (%.1f%%)' % (dx, dy, same, total, 100.0 * same / max(total, 1)))
    if a.diff:
        d.save(a.diff)


if __name__ == '__main__':
    main()
