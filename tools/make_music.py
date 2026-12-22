"""CD music of The Horde for the Amiga build.

Reads the audio tracks 2-13 ripped from the user's own CD (WAV, 16-bit PCM, normally
44.1 kHz stereo; a file counts as track N when its name ends in N, e.g. track02.wav,
"Track 02.wav", 02.wav) and writes OUTDIR/trackNN.raw: 16-bit signed big-endian mono
at 22 050 Hz, the format the Amiga version streams (about 2.6 MB a minute).

    python tools/make_music.py RIPDIR OUTDIR
"""
import os
import re
import struct
import sys
import wave

RATE = 22050


def convert(src, dst):
    w = wave.open(src, 'rb')
    ch, width, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
    if width != 2:
        raise SystemExit('%s: only 16-bit WAV files' % src)
    data = w.readframes(n)
    w.close()
    s = struct.unpack('<%dh' % (n * ch), data)
    mono = s if ch == 1 else [(s[i] + s[i + 1]) // 2 for i in range(0, n * ch, ch)]
    out = []
    if rate == 2 * RATE:
        out = [(mono[i] + mono[i + 1]) // 2 for i in range(0, len(mono) - 1, 2)]
    else:
        step = rate / RATE
        pos = 0.0
        while int(pos) < len(mono):
            out.append(mono[int(pos)])
            pos += step
    with open(dst, 'wb') as f:
        f.write(struct.pack('>%dh' % len(out), *out))
    return len(out) / RATE


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 1
    src, dst = sys.argv[1], sys.argv[2]
    os.makedirs(dst, exist_ok=True)
    done = 0
    for name in sorted(os.listdir(src)):
        m = re.search(r'(\d+)\.wav$', name, re.I)
        if not m or not 2 <= int(m.group(1)) <= 13:
            continue
        out = os.path.join(dst, 'track%02d.raw' % int(m.group(1)))
        sec = convert(os.path.join(src, name), out)
        print('%s -> %s (%d:%02d)' % (name, out, sec // 60, sec % 60))
        done += 1
    print('%d tracks' % done)
    return 0 if done else 1


if __name__ == '__main__':
    sys.exit(main())
