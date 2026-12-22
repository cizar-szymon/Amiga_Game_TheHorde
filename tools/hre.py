"""Small reverse-engineering helper over the flat image made by le_load.py.

usage:
  hre.py str  <text>            find a string, list code references to it
  hre.py xref <hexaddr>         list code places whose fixup targets <addr>
  hre.py dis  <hexaddr> [n]     disassemble n instructions (default 80)
  hre.py func <hexaddr>         disassemble until the first ret/jmp-out at depth 0
  hre.py calls <hexaddr>        list callers (direct call rel32) of a function
Files: extracted/re/horde_flat.bin, extracted/re/fixups.txt
"""
import bisect
import os
import struct
import sys

from capstone import Cs, CS_ARCH_X86, CS_MODE_32

ROOT = os.path.join(os.path.dirname(__file__), '..', 'extracted', 're')
BASE = 0x10000
IMG = open(os.path.join(ROOT, 'horde_flat.bin'), 'rb').read()
CODE_END = 0x10000 + 0x3A173
FIX = []
for line in open(os.path.join(ROOT, 'fixups.txt')):
    a, t, g = line.split()
    FIX.append((int(a, 16), int(t), int(g, 16)))
MD = Cs(CS_ARCH_X86, CS_MODE_32)


def cstr(addr):
    o = addr - BASE
    e = IMG.index(b'\0', o)
    return IMG[o:e].decode('latin-1')


def dis(addr, n=80):
    o = addr - BASE
    out = []
    for i in MD.disasm(IMG[o:o + n * 16], addr):
        out.append(i)
        if len(out) >= n:
            break
    return out


def fmt(i):
    s = '%08x  %-8s %s' % (i.address, i.mnemonic, i.op_str)
    # annotate immediates that point at strings in the data object
    for tok in i.op_str.replace('[', ' ').replace(']', ' ').replace(',', ' ').split():
        if tok.startswith('0x'):
            v = int(tok, 16)
            if 0x60000 <= v < 0x60000 + 0x450E0:
                try:
                    t = cstr(v)
                    if 3 <= len(t) <= 60 and all(32 <= ord(c) < 127 for c in t):
                        s += '   ; "%s"' % t
                except ValueError:
                    pass
    return s


def xref(addr):
    return [a for a, t, g in FIX if g == addr and a < CODE_END]


def func_start(at):
    """Walk back to a likely function start (Watcom pads with lea/nop, prologue push)."""
    starts = sorted({g for a, t, g in FIX if g < CODE_END} | set(CALLS))
    k = bisect.bisect_right(starts, at) - 1
    return starts[k] if k >= 0 else None


CALLS = {}


def scan_calls():
    o = 0
    end = CODE_END - BASE
    while o < end - 5:
        if IMG[o] == 0xE8:
            tgt = BASE + o + 5 + struct.unpack_from('<i', IMG, o + 1)[0]
            if BASE <= tgt < CODE_END:
                CALLS.setdefault(tgt, []).append(BASE + o)
        o += 1


def main():
    cmd, arg = sys.argv[1], sys.argv[2]
    scan_calls()
    if cmd == 'str':
        key = arg.encode('latin-1')
        p = 0
        while True:
            p = IMG.find(key, p)
            if p < 0:
                break
            a = BASE + p
            # string start
            s = p
            while s > 0 and IMG[s - 1] != 0:
                s -= 1
            sa = BASE + s
            print('string %08x "%s"' % (sa, cstr(sa)))
            for r in xref(sa):
                print('   ref at %08x in func ~%08x' % (r, func_start(r) or 0))
            p += 1
    elif cmd == 'xref':
        for r in xref(int(arg, 16)):
            print('%08x func ~%08x' % (r, func_start(r) or 0))
    elif cmd == 'dis':
        n = int(sys.argv[3]) if len(sys.argv) > 3 else 80
        for i in dis(int(arg, 16), n):
            print(fmt(i))
    elif cmd == 'func':
        for i in dis(int(arg, 16), 2000):
            print(fmt(i))
            if i.mnemonic == 'ret':
                break
    elif cmd in ("at", "grep"):
        pass
    elif cmd == "calls":
        for c in CALLS.get(int(arg, 16), []):
            print('%08x func ~%08x' % (c, func_start(c) or 0))


if __name__ == '__main__':
    main()


def around(addr, before=40, after=20):
    """Disassemble from the nearest known function start so that addr is decoded aligned."""
    scan_calls()
    st = func_start(addr) or addr
    out = []
    for i in dis(st, 4000):
        out.append(i)
        if i.address > addr + 4 * after:
            break
    k = next((n for n, i in enumerate(out) if i.address <= addr < i.address + i.size), len(out) - 1)
    return out[max(0, k - before):k + after]


if __name__ == '__main__' and len(sys.argv) > 2 and sys.argv[1] == 'at':
    for i in around(int(sys.argv[2], 16), int(sys.argv[3]) if len(sys.argv) > 3 else 30):
        print(fmt(i))


def sweep(start=BASE, end=CODE_END):
    """Linear sweep over the code object that survives undecodable bytes."""
    a = start
    while a < end:
        last = None
        for i in MD.disasm(IMG[a - BASE:end - BASE], a):
            yield i
            last = i
        a = (last.address + last.size) if last else a + 1
        if last is None or last.address + last.size < end:
            a = max(a, (last.address + last.size) if last else a) + (0 if last is None else 1)


def grep(pattern):
    import re as _re
    rx = _re.compile(pattern)
    for i in sweep():
        if rx.search(i.mnemonic + ' ' + i.op_str):
            print(fmt(i))


if __name__ == '__main__' and len(sys.argv) > 2 and sys.argv[1] == 'grep':
    grep(sys.argv[2])
