"""List the places that play a sound: calls of 0x1C57C (queue), 0x1C5E8 (pick a channel)
and 0x1C4E8 (start on a channel), with the bank (global of the 0x33BC8 call before), the
sample number and the register arguments, for mapping them onto the port's code.
usage: sfx_calls.py [-v]"""
import re
import struct
import sys

import hre

TARGETS = {0x1C57C: 'queue', 0x1C5E8: 'pick', 0x1C4E8: 'start'}
BANKS = {0x68F1C: 'UI', 0x68F20: 'GAME', 0x7EDE8: 'LAND', 0x7ED34: 'ed34', 0x7ED60: 'ed60',
         0x824CC: '824cc', 0x7EDF0: 'edf0', 0x7EDB8: 'edb8'}


def func_starts():
    starts = []
    for name in ('code_10000.c', 'code_20000.c', 'code_30000.c', 'code_40000.c'):
        try:
            for line in open('extracted/ghidra/decomp/' + name, encoding='latin-1'):
                m = re.match(r'// ===== ([0-9a-f]{8}) (\S+)', line)
                if m:
                    starts.append((int(m.group(1), 16), m.group(2)))
        except OSError:
            pass
    starts.sort()
    return starts


def back(addr, n=24):
    """instructions ending at addr (synchronised linear sweep from a bit before)"""
    for d in range(120, 20, -1):
        ins = hre.dis(addr - d, 60)
        out = []
        for i in ins:
            if i.address == addr:
                return out[-n:]
            if i.address > addr:
                break
            out.append(i)
    return []


def main():
    verbose = '-v' in sys.argv
    img, base = hre.IMG, hre.BASE
    starts = func_starts()
    import bisect
    keys = [s[0] for s in starts]
    for o in range(0, hre.CODE_END - base - 5):
        if img[o] != 0xE8:
            continue
        tgt = base + o + 5 + struct.unpack_from('<i', img, o + 1)[0]
        if tgt not in TARGETS:
            continue
        a = base + o
        k = bisect.bisect_right(keys, a) - 1
        fn = '%05x %s' % starts[k] if k >= 0 else '?'
        prev = back(a)
        regs = {}
        bank = num = None
        for i in prev:
            m = re.match(r'(e?[a-d]x|[a-d]l), (.*)$', i.op_str)
            if i.mnemonic == 'call' and i.op_str == '0x33bc8':
                bank, num = regs.get('eax'), regs.get('edx')
                regs = {'eax': 'id', 'ebx': regs.get('ebx'), 'ecx': regs.get('ecx')}
                continue
            if i.mnemonic == 'call':
                regs = {}
                continue
            if i.mnemonic == 'push':
                regs.setdefault('push', []).append(i.op_str)
                continue
            if i.mnemonic in ('mov', 'movzx', 'movsx') and m:
                r, v = m.group(1), m.group(2)
                r = {'ax': 'eax', 'bx': 'ebx', 'cx': 'ecx', 'dx': 'edx', 'al': 'eax', 'bl': 'ebx',
                     'cl': 'ecx', 'dl': 'edx'}.get(r, r)
                mm = re.match(r'dword ptr \[(0x[0-9a-f]+)\]', v)
                if mm and int(mm.group(1), 16) in BANKS:
                    v = BANKS[int(mm.group(1), 16)]
                regs[r] = v
            elif i.mnemonic == 'xor' and m and m.group(1) in i.op_str.split(', ')[1]:
                r = {'bx': 'ebx', 'cx': 'ecx', 'dx': 'edx', 'ax': 'eax', 'bl': 'ebx', 'cl': 'ecx'}.get(m.group(1), m.group(1))
                regs[r] = '0'
        print('%05x %-5s in %-28s bank %-6s n %-6s edx %-10s ebx %-10s ecx %s' % (
            a, TARGETS[tgt], fn, bank, num, regs.get('edx'), regs.get('ebx'), regs.get('ecx')) + ('  push ' + ','.join(regs['push']) if 'push' in regs else ''))
        if verbose:
            for i in prev[-12:]:
                print('      ' + hre.fmt(i))


if __name__ == '__main__':
    main()
