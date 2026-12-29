"""units.bin: the pictures of the unit models 2 and 4 times larger, in the game's own colours.
usage: unit_pack.py <out file>
file: 'TKU2', n, start of the part for detail 4, 0; n records {hash, hash, w, h, offset for detail 2, for detail 4, factor for detail 2, for 4, 0}; pixels"""
import sys, os, struct, time
out = sys.argv[1]
import numpy as np, cv2
from PIL import Image, ImageFilter
from upscaler import Realesrgan
import unit_bin, unit_scale
from where import X
S, M, SHEET, KEY = 4, 8, 1024, 5
def palette(s):
    for d in ('data', 'IPData'):
        f = X + '/%s/palettes/%s_textures.pcx' % (d, s)
        if os.path.exists(f): b = open(f, 'rb').read(); assert b[-769] == 12; return np.frombuffer(b[-768:], 'u1').reshape(256, 3)
def bleed(rgb, mask):
    if mask.all() or not mask.any(): return rgb
    _, lab = cv2.distanceTransformWithLabels((~mask).astype('u1'), cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
    ys, xs = np.nonzero(mask); lut = np.zeros(lab.max() + 1, 'i4'); lut[lab[ys, xs]] = np.arange(len(ys)); k = lut[lab]
    return np.where(mask[..., None], rgb, rgb[ys[k], xs[k]])
class Colours:
    """Nearest colour of the game's palette (only those its own pictures use, never the transparent one), errors spread."""
    def __init__(s, pal, used):
        s.ix = np.array([i for i in range(256) if used[i] and i != KEY]); p = pal[s.ix]; p, u = np.unique(p, axis=0, return_index=True); s.ix = s.ix[u]; s.p = p.astype('f4')
        q = Image.new('P', (1, 1)); q.putpalette(np.concatenate([p, np.repeat(p[-1:], 256 - len(p), 0)]).astype('u1').tobytes()); s.q = q; s.n = len(p)
    def __call__(s, a, strength=0.4):
        im = Image.fromarray(a); near = np.minimum(np.asarray(im.quantize(palette=s.q, dither=Image.Dither.NONE)), s.n - 1); c = s.p[near]
        b = np.clip(c + strength * (a.astype('f4') - c) + 0.5, 0, 255).astype('u1')
        return s.ix[np.minimum(np.asarray(Image.fromarray(b).quantize(palette=s.q, dither=Image.Dither.FLOYDSTEINBERG)), s.n - 1)].astype('u1')
def main():
    P = unit_bin.pictures(); pal = {}; used = {}; size = {}
    for (w, h, px), L in P.items():
        s = L[0][0][:3]; pal.setdefault(s, palette(s)); used.setdefault(s, np.zeros(256, 'i8')); used[s] += np.bincount(np.frombuffer(px, 'u1'), minlength=256)
        for l in L: size[l[1].lower()] = (w, h)
    for s in pal:
        if pal[s] is None: pal[s] = palette('ara'); print('no palette for', s)
    col = {s: Colours(pal[s], used[s] if (used[s] > 0).sum() > 1 else np.ones(256)) for s in pal}; m, _ = unit_scale.scales(size)
    fit = lambda v: 4 if v >= 2.8 else 2 if v >= 1.4 else 1
    items = sorted(P.items(), key=lambda i: (-i[0][1], -i[0][0])); x = y = row = 0; sheets = [[]]
    for (w, h, px), L in items:
        if x + w + 2 * M > SHEET: x = 0; y += row; row = 0
        if y + h + 2 * M > SHEET: sheets.append([]); x = y = row = 0
        sheets[-1].append((w, h, px, L, x, y)); x += w + 2 * M; row = max(row, h + 2 * M)
    print(len(items), 'pictures,', len(sheets), 'sheets', flush=True); r = Realesrgan(model=2, tilesize=256); t = time.time(); res = {}; kinds = {}
    for n, sh in enumerate(sheets):
        a = np.zeros((SHEET, SHEET, 3), 'u1'); H = 0
        for w, h, px, L, x, y in sh:
            i = np.frombuffer(px, 'u1').reshape(h, w); b = bleed(pal[L[0][0][:3]][i], i != KEY).copy()
            if min(w, h) >= 8: b = cv2.bilateralFilter(b, 5, 22, 1.2)
            b = cv2.copyMakeBorder(b, M, M, M, M, cv2.BORDER_REPLICATE); a[y:y + b.shape[0], x:x + b.shape[1]] = b; H = max(H, y + b.shape[0])
        im = Image.fromarray(a[:H]); low = im.filter(ImageFilter.GaussianBlur(0.5)); sz = (SHEET * S, H * S)
        o = np.asarray(r.process_pil(low), 'f4') + 0.6 * (np.asarray(im.resize(sz, Image.LANCZOS), 'f4') - np.asarray(low.resize(sz, Image.BICUBIC), 'f4')); big = np.clip(o + 0.5, 0, 255).astype('u1')
        for w, h, px, L, x, y in sh:
            i = np.frombuffer(px, 'u1').reshape(h, w); mask = i != KEY; s = L[0][0][:3]; c = big[(y + M) * S:(y + M + h) * S, (x + M) * S:(x + M + w) * S]; e = {}
            z = max((m.get(l[1].lower(), 1.) for l in L)); ks = tuple(min(fit(z * d), max(256 // w, 1)) for d in (2, 4))      # the game does not draw a picture wider than 256
            cov = None if mask.all() else np.clip(cv2.resize(cv2.GaussianBlur(cv2.copyMakeBorder(mask.astype('f4'), 4, 4, 4, 4, cv2.BORDER_REPLICATE), (0, 0), 0.6), None, fx=S, fy=S, interpolation=cv2.INTER_CUBIC)[4 * S:-4 * S, 4 * S:-4 * S], 0, 1)
            for k in {*ks} - {1}:
                q, v = (c, cov) if k == 4 else (cv2.resize(c, (w * k, h * k), interpolation=cv2.INTER_AREA), None if cov is None else cv2.resize(cov, (w * k, h * k), interpolation=cv2.INTER_AREA))
                g = col[s](np.ascontiguousarray(q)) if mask.any() else np.full((h * k, w * k), KEY, 'u1')
                if v is not None: g[v < 0.42] = KEY
                e[k] = g.tobytes()
            res[w, h, px] = (e.get(ks[0]), ks[0], e.get(ks[1]), ks[1]); kinds[ks] = kinds.get(ks, 0) + 1
        print('P', n + 1, len(sheets), round(time.time() - t), 's', flush=True)
    print('factors for detail 2 and 4:', kinds)
    R = sorted((unit_bin.key(k[2]), k[0], k[1], v) for k, v in res.items()); at = 16 + 24 * len(R); off = [{}, {}]; blob = []; start = 0
    for part in (0, 1):
        if part: start = at
        for *_, v in R:
            b = v[part * 2]
            if b and b not in off[part]: off[part][b] = at; blob.append(b); at += len(b)
    rec = b''.join(struct.pack('<2I2H2I2BH', *k, w, h, off[0].get(v[0], 0), off[1].get(v[2], 0), v[1], v[3], 0) for k, w, h, v in R)
    open(out, 'wb').write(struct.pack('<4s3I', b'TKU2', len(R), start, 0) + rec + b''.join(blob)); print('finished', len(R), 'pictures', at >> 20, 'MB, part for detail 4 from', start, flush=True)
main()
