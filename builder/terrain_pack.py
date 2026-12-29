"""Builds the 4x terrain pack: terrain.bin (BC1 with mips) + terrain.idx.
usage: terrain_pack.py <out dir> [limit]
Resumable: textures that are already in the index are skipped."""
import sys, os, struct, time, threading, queue
from concurrent.futures import ThreadPoolExecutor
out = sys.argv[1]; limit = int(sys.argv[2]) if len(sys.argv) > 2 else 1 << 30; os.makedirs(out, exist_ok=True)
import numpy as np, cv2, etcpak
from PIL import Image, ImageFilter
from upscaler import Realesrgan
from terrain_detail import sources
S = 4; P = 256; REC = struct.Struct('<768sQIHHII')     # signature, offset, size, w, mips, texture name, x | y << 16
files = sources()
binp, idxp = os.path.join(out, 'terrain.bin'), os.path.join(out, 'terrain.idx')
done, end = set(), 0
if os.path.exists(idxp):
    b = open(idxp, 'rb').read(); b = b[:len(b) // REC.size * REC.size]; recs = [REC.unpack_from(b, i) for i in range(0, len(b), REC.size)]
    if recs: last = recs[-1][5]; recs = [r for r in recs if r[5] != last]      # (the last one may have been cut off by a full disk)
    with open(idxp, 'r+b') as f: f.truncate(len(recs) * REC.size)
    done = {r[5] for r in recs}; end = max((r[1] + r[2] for r in recs), default=0)
skipped = os.path.join(out, 'skipped.txt'); bad = set(open(skipped).read().split()) if os.path.exists(skipped) else set()
todo = [(n, f) for n, f in files.items() if n not in done and '%08x' % n not in bad][:limit]
print(len(files), 'textures,', len(done), 'done,', len(todo), 'to do', flush=True)
fb = open(binp, 'r+b' if os.path.exists(binp) else 'w+b'); fb.seek(end); fb.truncate(); fi = open(idxp, 'ab')

def fill_black(a):
    """Unused 32x32 cells are black; fill them from the nearest used pixel so they do not bleed over the edge."""
    h, w = a.shape[:2]
    if h % 32 or w % 32: return a
    m = a.reshape(h // 32, 32, w // 32, 32, 3).max(axis=(1, 3, 4)) < 20
    if not m.any() or m.all(): return a
    mask = np.kron(m, np.ones((32, 32), 'u1')).astype('u1')
    _, lab = cv2.distanceTransformWithLabels(mask, cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
    ys, xs = np.nonzero(mask == 0); lut = np.zeros(lab.max() + 1, 'i4'); lut[lab[ys, xs]] = np.arange(len(ys)); k = lut[lab]
    return np.where(mask[..., None] > 0, a[ys[k], xs[k]], a)

def blob(px):
    d = b''; n = 0; w = px.shape[0]
    while w >= 32:
        d += etcpak.compress_bc1(np.dstack([px, np.full(px.shape[:2], 255, 'u1')]).tobytes(), w, w); n += 1
        w //= 2; px = cv2.resize(px, (w, w), interpolation=cv2.INTER_AREA)
    return d, n

def finish(name, src, im, low, o):
    """The network's picture plus the finest detail of the original, cut into pieces."""
    n = (im.size[0] * S, im.size[1] * S); o = np.asarray(o, 'f4') + 0.8 * (np.asarray(im.resize(n, Image.LANCZOS), 'f4') - np.asarray(low.resize(n, Image.BICUBIC), 'f4'))
    big = np.clip(o + 0.5, 0, 255).astype('u1')[pad * S:-pad * S, pad * S:-pad * S]; h, w = src.shape[:2]; p = min(P, w)
    return name, [(cv2.resize(src[y:y + p, x:x + p], (16, 16), interpolation=cv2.INTER_AREA).tobytes(), *blob(big[y * S:(y + p) * S, x * S:(x + p) * S]), p * S, x | y << 16) for y in range(0, h, p) for x in range(0, w, p)]
q = queue.Queue(6); pad = 16; broken = []
def writer():
    while (j := q.get()) is not None:
        if broken: continue      # (a full disk, say; go on taking, or the other side would wait forever)
        try:
            name, parts = j.result(); rec = b''
            for sig, d, n, size, at in parts: rec += REC.pack(sig, fb.tell(), len(d), size, n, name, at); fb.write(d)
            fb.flush(); fi.write(rec); fi.flush()
        except Exception as e: broken.append(e)
th = threading.Thread(target=writer, daemon=True); th.start()
r = Realesrgan(model=2, tilesize=256); t = time.time(); pool = ThreadPoolExecutor(4)
for k, (name, f) in enumerate(todo):
    if broken: break
    src = np.asarray(Image.open(f).convert('RGB')); a = fill_black(src); h, w = a.shape[:2]
    if w & (w - 1) or w < 64 or h % min(P, w): print('skip', f, w, h, flush=True); print('%08x' % name, file=open(skipped, 'a')); continue
    im = Image.fromarray(cv2.copyMakeBorder(a, pad, pad, pad, pad, cv2.BORDER_REFLECT_101)); low = im.filter(ImageFilter.GaussianBlur(0.8)); q.put(pool.submit(finish, name, src, im, low, r.process_pil(low)))
    if k % 20 == 0: print('P', len(done) + k, len(files), round(time.time() - t), 's', flush=True)
q.put(None); th.join()
if broken: raise broken[0]
print('finished', round(time.time() - t), 's', flush=True)
