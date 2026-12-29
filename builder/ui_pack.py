"""Second, better 4x version of everything the menus and panels are made of: letters are drawn again from real outlines,
antialiased headings are taken off the background baked into them, all other frames get smooth edges.
usage: ui_pack.py <out dir>   -> ui.bin, ui.idx (same records as sprites.idx); merge with merge.py"""
import sys, os, struct, time, collections
out = sys.argv[1]
import numpy as np, cv2
from bc7 import bc7, WORKERS
from concurrent.futures import ThreadPoolExecutor
from PIL import Image, ImageDraw, ImageFont, ImageFilter
from sprkeys import *
cv2.setNumThreads(2); S, M, SHEET = 4, 8, 1024; REC = struct.Struct('<QQI6H')
SKIP = ('meta', 'boneyards', 'boneyards2')
TIMES = {'times new roman (100).gaf': 'times.ttf', 'times new roman (100b).gaf': 'timesbd.ttf', 'b_times new roman (100).gaf': 'times.ttf', 'b_times new roman (100b).gaf': 'timesbd.ttf', 'ig_times new roman (100).gaf': 'times.ttf'}
INK = ('lombardic (cd).gaf', 'boneyard_heading.gaf', 'bodfontbody.gaf', 'bodfontdecor.gaf')      # flat ink, smoothed against parchment

def features():
    import re, glob; w = set()
    for f in glob.glob(G + '/*/features/**/*.tdf', recursive=True):
        for m in re.finditer(r'\{([^{}]*)\}', open(f, encoding='latin-1').read()):
            d = {a.strip().lower(): b.strip().lower() for a, b in re.findall(r'([\w ]+)=([^;]*);', m[1])}
            if d.get('filename'): w.add(d['filename'])
    return w

class Item:
    __slots__ = ('rgb', 'mask', 'tw', 'th', 'keys', 'kind', 'char', 'font', 'name')
def collect():
    items, W = {}, features(); default = pcxpal(X + '/data/anims/actionbuttons.pcx')
    for f in files():
        d, base = f[len(X) + 1:].split('/')[0], os.path.basename(f).lower()
        if d in SKIP or not base.endswith('.gaf') or base[:-4] in W: continue
        b = open(f, 'rb').read()
        try: s = gaf.parse(b)
        except Exception: continue
        pal = palette_of(f)
        if pal is None and ('times' in base or 'font' in base): pal = default
        if pal is None: continue
        for name, fr in s:
            for n, x in enumerate(fr):
                for y in [x, *x.get('subs', ())]:
                    if y['w'] < 2 or y['h'] < 2 or (y['comp'] > 1 and not y.get('subs')): continue
                    p = indices(b, y); mask = p >= 0; q = np.maximum(p, 0)
                    if not mask.any(): continue
                    tw, th = pow2(y['w'], y['h']); rgb = pal[q]; flat = mask.all() and (rgb == rgb[0, 0]).all(); kind = 'art' if flat else 'times' if base in TIMES else 'ink' if base in INK else 'art'      # (a dot of a font is also the black square that darkens the screen)
                    k = (rgb.shape, rgb.tobytes(), mask.tobytes()); i = items.get(k)
                    if i is None: i = items[k] = Item(); i.rgb, i.mask, i.tw, i.th, i.keys, i.kind, i.char, i.font, i.name = rgb, mask, tw, th, set(), kind, n, TIMES.get(base), base + ':' + name
                    elif kind != 'art' and i.kind == 'art': i.kind, i.char, i.font = kind, n, TIMES.get(base)
                    i.keys.add(h64(pad(np.where(mask, to1555(pal)[q], 0x7c1f).astype('<u2'), 0x7c1f).tobytes(), 11))
    return list(items.values())

# ---- letters of Times New Roman: the outline is fitted into the box of the original letter, the shadow lies one original pixel lower right
_fonts = {}; Q = 8; FAT = 0.10      # Q: drawn Q times finer than the pack; FAT: hairlines a little stronger, in original pixels
def outline(font, code):
    c = bytes([code]).decode('cp1252', 'ignore')
    if code < 33 or not c or not c.isprintable(): return None
    f = _fonts.setdefault(font, ImageFont.truetype(os.environ.get('SystemRoot', 'C:/Windows') + '/Fonts/' + font, 1200)); im = Image.new('L', (2400, 2000)); ImageDraw.Draw(im).text((500, 200), c, 255, font=f); a = np.asarray(im)
    if not a.any(): return None
    y, x = np.nonzero(a.max(1))[0], np.nonzero(a.max(0))[0]; return a[y[0]:y[-1] + 1, x[0]:x[-1] + 1]
stat = collections.Counter()
def times(it):
    lum = it.rgb.astype('i4').sum(2); hi = lum[it.mask].max(); L = it.mask & (lum == hi); col = it.rgb[L][0].astype('f4'); dark = it.rgb[it.mask & ~L]; dark = dark[0].astype('f4') if len(dark) else col * 0
    g = outline(it.font, it.char); h, w = L.shape
    if g is None or not L.any(): stat['kept'] += 1; return None
    ys, xs = np.nonzero(L.any(1))[0], np.nonzero(L.any(0))[0]; y0, y1, x0, x1 = ys[0], ys[-1] + 1, xs[0], xs[-1] + 1; k = S * Q
    big = np.zeros((h * k, w * k), 'f4'); big[y0 * k:y1 * k, x0 * k:x1 * k] = cv2.resize(g, ((x1 - x0) * k, (y1 - y0) * k), interpolation=cv2.INTER_AREA) / 255.0
    if min(x1 - x0, y1 - y0) >= 3: e = int(FAT * k) | 1; big = cv2.dilate(big, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * (e // 2) + 1,) * 2))
    low = cv2.resize(big, (w, h), interpolation=cv2.INTER_AREA); a, b = low.ravel(), L.astype('f4').ravel(); c = 1 if L.all() else np.corrcoef(a, b)[0, 1] if a.std() > 0 and b.std() > 0 else 1
    if c < 0.3: stat['differs'] += 1; stat['differs ' + it.font + ' ' + str(it.char)] += 1; return None
    stat['drawn'] += 1; sh = np.zeros_like(big); sh[k:, k:] = big[:-k, :-k]; small = lambda q: cv2.resize(q, (w * S, h * S), interpolation=cv2.INTER_AREA)
    l, d = small(big), small(sh); a = l + (1 - l) * d; c = (col * l[..., None] + dark * ((1 - l) * d)[..., None]) / np.maximum(a, 1e-3)[..., None]; c[a < 1e-3] = dark
    return np.dstack([np.clip(c + .5, 0, 255), a * 255 + .5]).astype('u1')

# ---- everything that goes through the upscaler
def bleed(rgb, mask):
    if mask.all(): return rgb
    _, lab = cv2.distanceTransformWithLabels((~mask).astype('u1'), cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
    ys, xs = np.nonzero(mask); lut = np.zeros(lab.max() + 1, 'i4'); lut[lab[ys, xs]] = np.arange(len(ys)); k = lut[lab]
    return np.where(mask[..., None], rgb, rgb[ys[k], xs[k]])
def ink(it):
    """How much ink covers a pixel, and the colour of the ink."""
    c = it.rgb.astype('f4'); lum = c.sum(2); v = lum[it.mask]; lo, hi = np.percentile(v, 8), max(np.percentile(v, 98), 1); d = c[it.mask & (lum <= lo + 1)].mean(0); b = c[it.mask & (lum >= hi - 1)].mean(0)
    if hi - lo < 90: return np.where(it.mask, 1.0, 0.0).astype('f4'), d
    x = b - d; k = np.clip(((b - c) @ x) / (x @ x), 0, 1) ** 0.62; return np.where(it.mask, k, 0).astype('f4'), d
def plan(items):
    """Two planes per item where needed: 'c' colours, 'm' the mask or the ink as a grey picture."""
    P = []
    for it in items:
        if it.kind == 'ink': k, d = ink(it); P.append((it, 'm', np.repeat((k * 255 + .5).astype('u1')[..., None], 3, 2), 0)); continue
        b = bleed(it.rgb, it.mask).astype('u1').copy()
        if min(it.mask.shape) >= 24: b = cv2.bilateralFilter(b, 5, 45, 1.2)      # the pictures are dithered to 256 colours
        elif min(it.mask.shape) >= 10: b = cv2.bilateralFilter(b, 3, 30, 1.0)
        P.append((it, 'c', b, cv2.BORDER_REPLICATE))
        if not it.mask.all(): P.append((it, 'm', np.repeat((it.mask * 255).astype('u1')[..., None], 3, 2), cv2.BORDER_REPLICATE))
    return P
def sheets(P):
    P.sort(key=lambda i: (-i[2].shape[0], -i[2].shape[1])); cur, x, y, row = [], 0, 0, 0
    for p in P:
        h, w = p[2].shape[0] + 2 * M, p[2].shape[1] + 2 * M; assert w <= SHEET and h <= SHEET
        if x + w > SHEET: x = 0; y += row; row = 0
        if y + h > SHEET: yield cur; cur, x, y, row = [], 0, 0, 0
        cur.append((p, x, y)); x += w; row = max(row, h)
    if cur: yield cur
def finish(it, c, m):
    if it.kind == 'ink':
        a = np.clip((m - .44) * 1.5 + .5, 0, 1); _, d = ink(it); c = np.empty(a.shape + (3,), 'u1'); c[:] = np.clip(d + .5, 0, 255).astype('u1')
    elif m is None: a = np.ones(c.shape[:2], 'f4')
    else:
        k = it.mask.astype('u1'); P = cv2.copyMakeBorder(k, 2, 2, 2, 2, cv2.BORDER_REPLICATE); thin = (P & ~cv2.morphologyEx(P, cv2.MORPH_OPEN, np.ones((3, 3), 'u1')))[2:-2, 2:-2]      # lines one or two pixels wide keep their width
        a = np.clip((cv2.GaussianBlur(m, (0, 0), 3.0, borderType=cv2.BORDER_REPLICATE) - .5) * 2.6 + .5, 0, 1)
        if thin.any(): t = cv2.resize(cv2.GaussianBlur(cv2.dilate(thin, np.ones((3, 3), 'u1')).astype('f4'), (0, 0), 0.8), (a.shape[1], a.shape[0]), interpolation=cv2.INTER_LINEAR); a = a * (1 - t) + np.maximum(a, np.clip((m - .42) * 1.6 + .5, 0, 1)) * t
    return np.dstack([c, (a * 255 + .5).astype('u1')])
def encode(it, px):
    data = b''; mips = 0; W, H = it.tw * S, it.th * S; h, w = it.mask.shape
    while mips < 4 and min(W >> mips, H >> mips) >= 4:
        ph, pw = -px.shape[0] % 4, -px.shape[1] % 4; q = np.pad(px, ((0, ph), (0, pw), (0, 0)), 'edge') if ph or pw else px
        data += bc7(q); mips += 1
        f = px.astype('f4'); f[..., :3] *= f[..., 3:] / 255; f = cv2.resize(f, (max(1, (px.shape[1] + 1) // 2), max(1, (px.shape[0] + 1) // 2)), interpolation=cv2.INTER_AREA); a = f[..., 3:]      # a transparent pixel gives its neighbour no colour
        lo = cv2.resize(px[..., :3], (f.shape[1], f.shape[0]), interpolation=cv2.INTER_AREA); px = np.dstack([np.where(a > 2, np.clip(f[..., :3] * 255 / np.maximum(a, 1), 0, 255), lo), a]); px = (px + .5).clip(0, 255).astype('u1')
    return data, (W, H, w * S, h * S, mips)

def main():
    from upscaler import Realesrgan
    t = time.time(); items = collect(); print(len(items), 'frames', dict(collections.Counter(i.kind for i in items)), '%.1f Mpx' % (sum(i.mask.size for i in items) / 1e6), round(time.time() - t), 's', flush=True)
    done, rest = [], []
    for it in items:
        px = times(it) if it.kind == 'times' else None
        if px is None: rest.append(it)
        else: done.append((it, px))
    print(dict(stat), flush=True); os.makedirs(out, exist_ok=True); r = Realesrgan(model=2, tilesize=256); L = list(sheets(plan(rest))); print(len(L), 'sheets', flush=True); got = {}; res = []
    pool = ThreadPoolExecutor(WORKERS)
    for n, sh in enumerate(L):
        a = np.zeros((SHEET, SHEET, 3), 'u1'); H = 0
        for (it, k, b, border), x, y in sh: b = cv2.copyMakeBorder(b, M, M, M, M, border, value=0); a[y:y + b.shape[0], x:x + b.shape[1]] = b; H = max(H, y + b.shape[0])
        im = Image.fromarray(a[:H]); low = im.filter(ImageFilter.GaussianBlur(0.5)); sz = (SHEET * S, H * S); o = np.asarray(r.process_pil(low), 'f4'); full = np.clip(o + 0.6 * (np.asarray(im.resize(sz, Image.LANCZOS), 'f4') - np.asarray(low.resize(sz, Image.BICUBIC), 'f4')) + .5, 0, 255).astype('u1')
        for (it, k, b, _), x, y in sh:
            h, w = it.mask.shape; box = np.s_[(y + M) * S:(y + M + h) * S, (x + M) * S:(x + M + w) * S]; g = got.setdefault(id(it), {}); g[k] = full[box].copy() if k == 'c' else (o[box].mean(2) / 255)
            if len(g) == (1 if it.kind == 'ink' or it.mask.all() else 2): done.append((it, finish(it, g.get('c'), g.get('m')))); del got[id(it)]
        if n % 4 == 0: print('P', n, 2 * len(L), round(time.time() - t), 's', flush=True)
    f = open(out + '/ui.bin', 'wb'); recs = {}
    for n, (it, (data, dims)) in enumerate(zip([d[0] for d in done], pool.map(lambda d: encode(*d), done))):
        if n % 200 == 0: print('P', len(done) + n, 2 * len(done), flush=True)
        off = f.tell(); f.write(data)
        for k in it.keys: recs[k] = REC.pack(k, off, len(data), *dims, 0)
    f.close(); open(out + '/ui.idx', 'wb').write(b''.join(recs[k] for k in sorted(recs))); print('finished', len(recs), 'keys', os.path.getsize(out + '/ui.bin') >> 20, 'MB', round(time.time() - t), 's', flush=True)
if __name__ == '__main__': main()
