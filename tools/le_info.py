"""Summarise the LE (DOS/4GW) part of a bound Watcom executable."""
import struct, sys
d = open(sys.argv[1], 'rb').read()
le = d.find(b'LE\0\0')
while le >= 0 and struct.unpack_from('<H', d, le+8)[0] not in (1, 2, 3):
    le = d.find(b'LE\0\0', le+1)
g = lambda o, f='<I': struct.unpack_from(f, d, le+o)[0]
print('LE header at', hex(le))
print('cpu', g(8, '<H'), 'pages', g(0x14), 'page size', hex(g(0x28)), 'last page', hex(g(0x2c)))
print('entry obj', g(0x18), 'eip', hex(g(0x1c)), 'esp obj', g(0x20), 'esp', hex(g(0x24)))
nobj, otab = g(0x44), g(0x40)
for i in range(nobj):
    vs, base, fl, pidx, pcnt, _ = struct.unpack_from('<IIIIII', d, le+otab+i*24)
    print('obj %d vsize %7d base %08x flags %04x pages %d..%d' % (i+1, vs, base, fl, pidx, pidx+pcnt-1),
          'code' if fl & 4 else 'data')
print('fixup records size', g(0x30) - 0, 'data pages offset', hex(g(0x80)))
