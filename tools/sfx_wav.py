"""Write PKG sound blobs (8-bit signed PCM, tentative) as WAV files for listening.
usage: sfx_wav.py <pkg export dir> <outdir> [rate]"""
import glob, os, sys, wave
src, out = sys.argv[1], sys.argv[2]
rate = int(sys.argv[3]) if len(sys.argv) > 3 else 11000
os.makedirs(out, exist_ok=True)
for f in sorted(glob.glob(os.path.join(src, 'r18_0_blobs_*.bin')) + glob.glob(os.path.join(src, 'r02_0_blobs_*.bin'))):
    d = open(f, 'rb').read()
    w = wave.open(os.path.join(out, os.path.basename(f)[:-4] + '.wav'), 'wb')
    w.setnchannels(1); w.setsampwidth(1); w.setframerate(rate)
    w.writeframes(bytes((b ^ 0x80) for b in d)); w.close()
print('done', rate)
