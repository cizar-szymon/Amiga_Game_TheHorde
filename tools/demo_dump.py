"""Parses the attract-mode demo (resource 4 of HORDE.PKG, unpacked with tools/lzhuf.py)
or any stream in the same snapshot format (the game's own state dump, see docs/ENGINE.md).
   python tools/demo_dump.py extracted/pkg/r04_unpacked.bin [-v]"""
import struct, sys
from collections import Counter

STATE_SIZE = 0x2B82     # g_state at 0x68F38
EXTRA_SIZE = 0x84       # block at 0x6BABC

def u16(b, o): return struct.unpack_from('<H', b, o)[0]
def s16(b, o): return struct.unpack_from('<h', b, o)[0]
def u32(b, o): return struct.unpack_from('<I', b, o)[0]

def parse(d):
    """Yields segments: dict(state, extra, seed, objects[list of (raw, sprites)], inputs[list])."""
    p = 0
    seg = None
    while p + 4 <= len(d):
        w = u32(d, p); p += 4
        if w == 0xFFFFFFFF:
            if seg: yield seg
            seg = {'at': p - 4}
            seg['state'] = d[p:p + STATE_SIZE]; p += STATE_SIZE
            seg['extra'] = d[p:p + EXTRA_SIZE]; p += EXTRA_SIZE
            seg['seed'] = u32(d, p); p += 4
            objs = []
            while True:
                n = d[p]; p += 1
                if n == 0: break
                raw = d[p:p + n]; p += n
                parts = raw[0x16]
                spr = [u32(d, p + 4 * i) for i in range(parts)]; p += 4 * parts
                objs.append((raw, spr))
            seg['objects'] = objs
            seg['inputs'] = []
        elif seg is not None:
            seg['inputs'].append(w)
    if seg: yield seg

def describe_input(w):
    if w == 0: return 'none'
    kind = (w >> 16) & 3
    if kind == 0: return 'key %02x ascii %02x' % ((w >> 8) & 0xFF, w & 0xFF)
    btn = ('L' if w & 0x80000 else '') + ('R' if w & 0x100000 else '')
    src = {1: 'joy', 2: 'mouse'}.get(kind, '?')
    return '%s %s' % (src, btn or '-')

def main():
    d = open(sys.argv[1], 'rb').read()
    verbose = '-v' in sys.argv
    for i, s in enumerate(parse(d)):
        st = s['state']
        print('segment %d at %d: flags %08x land %d season %04x (year %d, season %d) money %d seed %08x'
              % (i, s['at'], u32(st, 0), u16(st, 8), u16(st, 10), u16(st, 10) >> 2, u16(st, 10) & 3,
                 u32(st, 12), s['seed']))
        kinds = Counter(o[0][0x14] for o in s['objects'])
        print('  objects %d, sizes %s, kinds %s' % (len(s['objects']),
              dict(Counter(len(o[0]) for o in s['objects'])), dict(sorted(kinds.items()))))
        inp = s['inputs']
        print('  inputs %d steps (%.1f s at 20 Hz), distinct %d' % (len(inp), len(inp) / 20, len(set(inp))))
        if verbose:
            for raw, spr in s['objects']:
                print('    kind %3d think %2d after %2d death %d coll %2d life %6d x %5d y %5d z %4d parts %d'
                      % (raw[0x14], raw[0xC], raw[0xD], raw[0xE], raw[0xF], s16(raw, 0xA),
                         s16(raw, 0x2A), s16(raw, 0x2C), s16(raw, 0x2E), raw[0x16]))
            c = Counter(inp)
            for w, n in c.most_common(15):
                print('    %08x x%-5d %s' % (w, n, describe_input(w)))

if __name__ == '__main__':
    main()
