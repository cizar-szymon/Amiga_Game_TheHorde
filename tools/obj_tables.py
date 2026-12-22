"""Lists the object behaviour tables (filled at run time by module init functions).
   python tools/obj_tables.py"""
import re, subprocess, sys
sys.path.insert(0, 'tools')
TABLES = [('think   (+0x0C)', 0x60708, 25), ('after   (+0x0D)', 0x6076C, 28),
          ('death   (+0x0E)', 0x607DC, 5), ('collide (+0x0F)', 0x607F0, 12)]
out = subprocess.run([sys.executable, 'tools/hre.py', 'grep',
                      r'mov +dword ptr \[0x60[78][0-9a-f]{2}\], 0x'],
                     capture_output=True, text=True).stdout
import hre
hre.scan_calls()
starts = sorted(set(a for a in hre.CALLS))
import bisect
def owner(a):
    i = bisect.bisect_right(starts, a) - 1
    return starts[i] if i >= 0 else 0
w = {}
for line in out.splitlines():
    m = re.match(r'([0-9a-f]+)\s+mov\s+dword ptr \[0x([0-9a-f]+)\], 0x([0-9a-f]+)', line)
    if m:
        at, slot, fn = (int(x, 16) for x in m.groups())
        w.setdefault(slot, []).append((fn, owner(at)))
for name, base, n in TABLES:
    print(name)
    for i in range(n):
        s = base + 4 * i
        if s in w:
            print('  %2d  %s' % (i, ', '.join('%x (init %x)' % e for e in w[s])))
