"""Index of the Ghidra decompile dump: per function its size in lines, callees and
string labels used. Reads extracted/ghidra/decomp/*.c, prints to stdout.
   python tools/decomp_index.py [func_hex ...]   (no args: all functions)"""
import glob, re, sys

FUNCS = {}

def load():
    for fn in sorted(glob.glob('extracted/ghidra/decomp/code_*.c')):
        cur = None
        for line in open(fn, encoding='utf-8', errors='replace'):
            m = re.match(r'// ===== ([0-9a-f]{8}) ', line)
            if m:
                cur = int(m.group(1), 16)
                FUNCS[cur] = []
                continue
            if cur is not None:
                FUNCS[cur].append(line)
    return FUNCS

def info(a):
    body = ''.join(FUNCS[a])
    calls = sorted(set(int(x, 16) for x in re.findall(r'FUN_([0-9a-f]{8})\(', body)) - {a})
    strs = sorted(set(re.findall(r'\bs_([A-Za-z0-9_%]+?)_[0-9a-f]{8}\b', body)))
    glob_ = sorted(set(re.findall(r'DAT_(000[6-9a][0-9a-f]{4})', body)))
    return len(FUNCS[a]), calls, strs, glob_

if __name__ == '__main__':
    load()
    want = [int(x, 16) for x in sys.argv[1:]] or sorted(FUNCS)
    for a in want:
        if a not in FUNCS:
            print('%08x ?' % a); continue
        n, calls, strs, g = info(a)
        print('%08x %4d lines  calls %s' % (a, n, ' '.join('%x' % c for c in calls)))
        if strs: print('          strings ' + ' | '.join(strs))
        if g: print('          globals ' + ' '.join(g[:30]))
