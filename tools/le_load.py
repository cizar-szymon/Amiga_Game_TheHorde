"""Load a Watcom/DOS4GW LE executable into a flat memory image with fixups applied.

usage: le_load.py <exe> <out.bin> [<out_fixups.txt>]

The image starts at linear address IMAGE_BASE (lowest object base). Objects are
placed at their preferred bases (flat model, so 32-bit offset fixups become
linear addresses). Selector fixups are left as zero. Works for bound EXEs too:
the LE header is located by signature and all file offsets are taken relative
to the start of the embedded LE file (header offset - offset stored in MZ stub).
"""
import struct
import sys


def find_le(d):
    # MZ stub stores the LE header offset at 0x3C (relative to the embedded file).
    pos = 0
    while True:
        pos = d.find(b'LE\0\0', pos)
        if pos < 0:
            raise SystemExit('no LE header')
        if struct.unpack_from('<H', d, pos + 8)[0] in (1, 2, 3) and \
           struct.unpack_from('<I', d, pos + 0x28)[0] == 0x1000:
            return pos
        pos += 1


def load(path):
    d = open(path, 'rb').read()
    le = find_le(d)
    g = lambda o, f='<I': struct.unpack_from(f, d, le + o)[0]
    npages, psize, lastp = g(0x14), g(0x28), g(0x2C)
    # data pages offset is relative to the embedded LE file; find its start:
    # for an unbound EXE it is file offset 0. Detect via size consistency.
    datapages = g(0x80)
    fsize = (npages - 1) * psize + lastp
    file_base = len(d) - (datapages + fsize)
    if file_base < 0:
        file_base = 0
    objs = []
    for i in range(g(0x44)):
        vs, base, fl, pidx, pcnt, _ = struct.unpack_from('<IIIIII', d, le + g(0x40) + i * 24)
        objs.append(dict(vsize=vs, base=base, flags=fl, pidx=pidx, pcnt=pcnt))
    lo = min(o['base'] for o in objs)
    hi = max(o['base'] + ((o['vsize'] + 0xFFF) & ~0xFFF) for o in objs)
    img = bytearray(hi - lo)
    page_obj = {}
    for n, o in enumerate(objs):
        for k in range(o['pcnt']):
            pg = o['pidx'] + k
            page_obj[pg] = (n, k)
            off = file_base + datapages + (pg - 1) * psize
            ln = lastp if pg == npages else psize
            dst = o['base'] - lo + k * psize
            img[dst:dst + ln] = d[off:off + ln]
    fpt, frt = le + g(0x68), le + g(0x6C)
    fixups = []
    for pg in range(1, npages + 1):
        start = struct.unpack_from('<I', d, fpt + (pg - 1) * 4)[0]
        end = struct.unpack_from('<I', d, fpt + pg * 4)[0]
        n, k = page_obj[pg]
        page_lin = objs[n]['base'] + k * psize
        p = frt + start
        while p < frt + end:
            src, flg = d[p], d[p + 1]
            p += 2
            if src & 0x20:
                cnt = d[p]; p += 1
                srcoffs = None
            else:
                srcoffs = [struct.unpack_from('<h', d, p)[0]]; p += 2
            if flg & 3 != 0:
                raise SystemExit('import fixups not supported (page %d)' % pg)
            if flg & 0x40:
                tobj = struct.unpack_from('<H', d, p)[0]; p += 2
            else:
                tobj = d[p]; p += 1
            stype = src & 0x0F
            if stype == 2:
                toff = 0
            elif flg & 0x10:
                toff = struct.unpack_from('<I', d, p)[0]; p += 4
            else:
                toff = struct.unpack_from('<H', d, p)[0]; p += 2
            if srcoffs is None:
                srcoffs = list(struct.unpack_from('<%dh' % cnt, d, p)); p += 2 * cnt
            target = objs[tobj - 1]['base'] + toff
            for so in srcoffs:
                at = page_lin + so
                rel = at - lo
                if stype == 7:      # 32-bit offset
                    if 0 <= rel and rel + 4 <= len(img):
                        img[rel:rel + 4] = struct.pack('<I', target)
                elif stype == 8:    # 32-bit self-relative
                    if 0 <= rel and rel + 4 <= len(img):
                        img[rel:rel + 4] = struct.pack('<i', target - (at + 4))
                elif stype == 5:    # 16-bit offset
                    if 0 <= rel and rel + 2 <= len(img):
                        img[rel:rel + 2] = struct.pack('<H', target & 0xFFFF)
                # selectors (2), 16:16 (3), 16:32 (6): left untouched
                fixups.append((at, stype, target))
    return dict(img=img, base=lo, objs=objs, entry=objs[g(0x18) - 1]['base'] + g(0x1C),
                esp=objs[g(0x20) - 1]['base'] + g(0x24), fixups=fixups)


if __name__ == '__main__':
    r = load(sys.argv[1])
    open(sys.argv[2], 'wb').write(r['img'])
    print('base %08x size %x entry %08x esp %08x fixups %d' %
          (r['base'], len(r['img']), r['entry'], r['esp'], len(r['fixups'])))
    for o in r['objs']:
        print('  obj base %08x vsize %x flags %x' % (o['base'], o['vsize'], o['flags']))
    if len(sys.argv) > 3:
        with open(sys.argv[3], 'w') as f:
            for at, t, tg in sorted(r['fixups']):
                f.write('%08x %d %08x\n' % (at, t, tg))
