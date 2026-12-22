"""Enclosing function and caller tree of code addresses (uses Ghidra decompile export).

    python tools/callers.py ADDR [ADDR ...] [--depth N]
"""
import bisect, glob, re, sys

HDR = re.compile(r'^// ===== ([0-9a-f]{8}) (\S+) =====')
CALL = re.compile(r'\b(?:FUN_)?([0-9a-f]{8})\b|\b([A-Za-z_]\w*)\s*\(')


def load():
    funcs, names, body = [], {}, {}
    cur = None
    for fn in sorted(glob.glob('extracted/ghidra/decomp/code_*.c')):
        for line in open(fn, encoding='utf-8', errors='replace'):
            m = HDR.match(line)
            if m:
                cur = int(m.group(1), 16); funcs.append(cur); names[cur] = m.group(2); body[cur] = []
            elif cur is not None:
                body[cur].append(line)
    funcs.sort()
    byname = {v: k for k, v in names.items()}
    callers = {}
    for f, lines in body.items():
        text = ''.join(lines)
        for m in re.finditer(r'\b(FUN_[0-9a-f]{8}|[A-Za-z_]\w*)\s*\(', text):
            t = m.group(1)
            a = int(t[4:], 16) if t.startswith('FUN_') else byname.get(t)
            if a is not None and a != f:
                callers.setdefault(a, set()).add(f)
    return funcs, names, callers


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    depth = 3
    if '--depth' in sys.argv:
        depth = int(sys.argv[sys.argv.index('--depth') + 1]); args.remove(str(depth))
    funcs, names, callers = load()
    for a in args:
        x = int(a, 16)
        f = funcs[bisect.bisect_right(funcs, x) - 1]
        print('%x in %x %s' % (x, f, names[f]))
        def walk(g, d, seen):
            if d >= depth:
                return
            for c in sorted(callers.get(g, ())):
                print('  ' * (d + 1) + '<- %x %s' % (c, names[c]))
                if c not in seen:
                    walk(c, d + 1, seen | {c})
        walk(f, 0, {f})


if __name__ == '__main__':
    main()
