"""Builds the 4x pack of battle effects (fire, smoke, explosions, spells, blood, splashes): BC7 with alpha and mips.
usage: fx_pack.py <out dir>
The game uploads a frame into a larger texture and leaves old memory around it, so a frame is known by its own w x h pixels only.
effects.bin  pixels; effects.idx  records: key, offset, size, W, H (texture), w, h (frame), mips, 0, 16 sample pixels."""
import sys, os, struct, time
out = sys.argv[1]
import numpy as np, cv2
from bc7 import bc7, WORKERS
from concurrent.futures import ThreadPoolExecutor
from PIL import Image, ImageFilter
from sprkeys import *
cv2.setNumThreads(2)
GAIN = [], []; S, M, SHEET = 4, 8, 1024; REC = struct.Struct('<QQI6H16H')
def raw(b, x): return np.frombuffer(b, '<u2', x['w'] * x['h'], x['data']).reshape(x['h'], x['w'])
def samples(a):
    h, w = a.shape; return [int(a[(2 * j + 1) * h // 8, (2 * i + 1) * w // 8]) for j in range(4) for i in range(4)]
def bleed(rgb, mask):
    """Give invisible pixels the colour of the nearest visible one."""
    if mask.all() or not mask.any(): return rgb
    _, lab = cv2.distanceTransformWithLabels((~mask).astype('u1'), cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
    ys, xs = np.nonzero(mask); lut = np.zeros(lab.max() + 1, 'i4'); lut[lab[ys, xs]] = np.arange(len(ys)); k = lut[lab]
    return np.where(mask[..., None], rgb, rgb[ys[k], xs[k]])
def collect():
    items, seen, n = {}, {}, 0
    for f in files(('anims',)):
        base = os.path.basename(f).lower()
        if not base.endswith('.taf'): continue
        seen.setdefault(base, f)
    for base, f in sorted(seen.items()):
        if not base.endswith('_4444.taf'): continue
        b = open(f, 'rb').read(); g = seen.get(base[:-9] + '_1555.taf'); b2 = open(g, 'rb').read() if g else None; s2 = gaf.parse(b2) if g else []
        for q, (name, fr) in enumerate(gaf.parse(b)):
            for i, x in enumerate(fr):
                a = raw(b, x); n += 1
                if x['w'] < 2 or x['h'] < 2 or not (a >> 12).any(): continue
                k = (a.shape, a.tobytes())
                if k in items: continue
                c = np.stack([(a >> 8 & 15), (a >> 4 & 15), a & 15], -1).astype('i4') * 17; al = (a >> 12).astype('i4') * 17
                if q < len(s2) and i < len(s2[q][1]) and (s2[q][1][i]['w'], s2[q][1][i]['h']) == (x['w'], x['h']):      # the same frame with 5 bits of colour
                    d = raw(b2, s2[q][1][i]); e = np.stack([(d >> 10 & 31), (d >> 5 & 31), d & 31], -1).astype('i4') * 255 // 31
                    c = np.where((d >> 15 > 0)[..., None] & (abs(e - c).max(-1, keepdims=True) <= 17), e, c)
                items[k] = (base[:-9], i, a, bleed(c.astype('u1'), al > min(51, int(al.max()) // 3)), al.astype('u1'))      # almost invisible pixels are dark: no dark outline
    print(n, 'frames,', len(items), 'different, %.2f Mpx' % (sum(v[2].size for v in items.values()) / 1e6), flush=True); return list(items.values())
def sheets(items):
    items.sort(key=lambda i: (-i[2].shape[0], -i[2].shape[1])); cur, x, y, row = [], 0, 0, 0
    for it in items:
        h, w = it[2].shape[0] + 2 * M, it[2].shape[1] + 2 * M
        if x + w > SHEET: x = 0; y += row; row = 0
        if y + h > SHEET: yield cur; cur, x, y, row = [], 0, 0, 0
        cur.append((it, x, y)); x += w; row = max(row, h)
    if cur: yield cur
def up(r, a, share):
    """Upscaler for the detail, bicubic for the softness of fire and smoke."""
    im = Image.fromarray(a); low = im.filter(ImageFilter.GaussianBlur(0.5)); sz = (a.shape[1] * S, a.shape[0] * S)
    o = np.asarray(r.process_pil(low), 'f4') + 0.6 * (np.asarray(im.resize(sz, Image.LANCZOS), 'f4') - np.asarray(low.resize(sz, Image.BICUBIC), 'f4')); return np.clip(o * share + np.asarray(im.resize(sz, Image.BICUBIC), 'f4') * (1 - share) + 0.5, 0, 255).astype('u1')
def encode(it, C, A, x, y):
    a = it[2]; h, w = a.shape; cut = (slice((y + M) * S, (y + M + h) * S), slice((x + M) * S, (x + M + w) * S)); al = A[cut].astype('f4').mean(-1)
    soft = cv2.resize(cv2.GaussianBlur((it[4] > 0).astype('f4'), (0, 0), 0.7), (w * S, h * S), interpolation=cv2.INTER_LINEAR); al = np.clip(al - 3, 0, 252) * 255 / 252 * np.clip(soft * 3, 0, 1)
    src = it[4].astype('f4'); GAIN[0].append(al.mean() / max(src.mean(), 1e-3))
    for _ in range(2):      # keep the glow: around every pixel as much light as before
        k = (cv2.GaussianBlur(src, (0, 0), 1.2) + 1) / (cv2.GaussianBlur(cv2.resize(al, (w, h), interpolation=cv2.INTER_AREA), (0, 0), 1.2) + 1); al = np.minimum(al * cv2.resize(np.clip(k, 0.8, 1.6), (w * S, h * S), interpolation=cv2.INTER_LINEAR), 255)
    GAIN[1].append(al.mean() / max(src.mean(), 1e-3))
    px = np.dstack([C[cut], (al + 0.5).astype('u1')]); data = b''; mips = 0; tw, th = pow2(w, h)
    while mips < 4 and min(tw * S >> mips, th * S >> mips) >= 4:
        ph, pw = -px.shape[0] % 4, -px.shape[1] % 4; q = np.pad(px, ((0, ph), (0, pw), (0, 0)), 'edge') if ph or pw else px
        data += bc7(q); mips += 1
        px = cv2.resize(px, (max(1, (px.shape[1] + 1) // 2), max(1, (px.shape[0] + 1) // 2)), interpolation=cv2.INTER_AREA)
    return h64(a.tobytes(), 12 | w << 16 | h << 32), data, (tw * S, th * S, w * S, h * S, mips, 0), samples(a)
def main():
    from upscaler import Realesrgan
    items = collect(); L = list(sheets(items)); t = time.time(); print(len(L), 'sheets', flush=True); r = Realesrgan(model=2, tilesize=256); os.makedirs(out, exist_ok=True); recs = {}
    with open(out + '/effects.bin', 'wb') as f, ThreadPoolExecutor(WORKERS) as pool:
        for n, sh in enumerate(L):
            c, a, H = np.zeros((SHEET, SHEET, 3), 'u1'), np.zeros((SHEET, SHEET, 3), 'u1'), 0
            for (_, _, _, rgb, al), x, y in sh:
                p = cv2.copyMakeBorder(cv2.bilateralFilter(rgb, 5, 22, 1.2), M, M, M, M, cv2.BORDER_REPLICATE); q = cv2.copyMakeBorder(cv2.bilateralFilter(al, 5, 22, 1.2), M, M, M, M, cv2.BORDER_CONSTANT, value=0)      # 16 levels -> smooth
                c[y:y + p.shape[0], x:x + p.shape[1]] = p; a[y:y + q.shape[0], x:x + q.shape[1]] = q[..., None]; H = max(H, y + p.shape[0])
            C, A = up(r, c[:H], 0.75), up(r, a[:H], 0.5)
            for it, (key, data, dims, smp) in zip([s[0] for s in sh], pool.map(lambda s: encode(s[0], C, A, s[1], s[2]), sh)):
                recs[key] = REC.pack(key, f.tell(), len(data), *dims, *smp); f.write(data)
            print('P', n + 1, len(L), round(time.time() - t), 's', flush=True)
    open(out + '/effects.idx', 'wb').write(b''.join(recs[k] for k in sorted(recs))); print('finished', len(recs), 'frames', round(time.time() - t), 's', flush=True)
    for g in GAIN: print('light kept, percentiles 5 50 95:', np.percentile(g, (5, 50, 95)).round(3))
if __name__ == '__main__': main()
