"""Extract the data track of a BIN/CUE image to .iso and the audio tracks to .wav,
and list/extract the ISO9660 file tree (no external dependencies).
usage: cd_extract.py <file.cue> <outdir>"""
import os, re, struct, sys, wave

def parse_cue(path):
    tracks, cur = [], None
    for line in open(path):
        w = line.split()
        if not w: continue
        if w[0] == 'TRACK':
            cur = {'no': int(w[1]), 'mode': w[2], 'index': {}}; tracks.append(cur)
        elif w[0] == 'INDEX':
            m, s, f = map(int, w[2].split(':')); cur['index'][int(w[1])] = (m*60+s)*75+f
    return tracks

def iso_walk(img, lba, size, prefix, out):
    data = b''.join(img(lba+i) for i in range((size+2047)//2048))
    p = 0
    while p < size:
        n = data[p]
        if n == 0:
            p = (p//2048+1)*2048; continue
        rec = data[p:p+n]
        elba, esize = struct.unpack_from('<I', rec, 2)[0], struct.unpack_from('<I', rec, 10)[0]
        flags, nl = rec[25], rec[32]
        name = rec[33:33+nl]
        if name not in (b'\0', b'\1'):
            name = name.decode('latin-1').split(';')[0]
            full = prefix + '/' + name
            if flags & 2: iso_walk(img, elba, esize, full, out)
            else: out.append((full, elba, esize))
        p += n

def main():
    cue, outdir = sys.argv[1], sys.argv[2]
    binf = os.path.join(os.path.dirname(cue), re.search(r'FILE "(.+?)"', open(cue).read()).group(1))
    tracks = parse_cue(cue); total = os.path.getsize(binf)//2352
    os.makedirs(outdir, exist_ok=True)
    f = open(binf, 'rb')
    for i, t in enumerate(tracks):
        start = t['index'][1] if i == 0 else t['index'].get(0, t['index'][1])
        start = t['index'][1]
        end = tracks[i+1]['index'].get(0, tracks[i+1]['index'][1]) if i+1 < len(tracks) else total
        t['start'], t['end'] = start, end
    t = tracks[0]
    def sector(l):
        f.seek((t['start']+l)*2352+16); return f.read(2048)
    pvd = sector(16)
    assert pvd[1:6] == b'CD001'
    root = pvd[156:156+34]
    files = []
    iso_walk(sector, struct.unpack_from('<I', root, 2)[0], struct.unpack_from('<I', root, 10)[0], '', files)
    for name, lba, size in files:
        dst = os.path.join(outdir, 'cd', name.lstrip('/'))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, 'wb') as o:
            left = size; l = lba
            while left > 0:
                b = sector(l); o.write(b[:min(2048, left)]); left -= 2048; l += 1
        print('%-40s %10d' % (name, size))
    for t in tracks[1:]:
        dst = os.path.join(outdir, 'audio', 'track%02d.wav' % t['no'])
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        f.seek(t['start']*2352)
        w = wave.open(dst, 'wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(44100)
        w.writeframes(f.read((t['end']-t['start'])*2352)); w.close()
        print('audio track %02d %6.1f s' % (t['no'], (t['end']-t['start'])/75))

main()
