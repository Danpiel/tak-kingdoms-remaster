"""Builds the 4x pack of interface pictures, letters, build pictures and map features (BC7 with mips).
usage: sprite_pack.py <out dir> [index of pictures that are not needed, such as ui.idx]
sprites.bin  pixels; sprites.idx  records sorted by key; sprites.pic  pictures that are recognised by their look (jpg files)."""
import sys, os, re, glob, struct, time, threading, queue, collections
out, skip = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None
import numpy as np, cv2
from bc7 import bc7, WORKERS
from concurrent.futures import ThreadPoolExecutor
from PIL import Image, ImageFilter
from sprkeys import *
from upscaler import Realesrgan
cv2.setNumThreads(2)
S, M, SHEET = 4, 8, 1024; REC = struct.Struct('<QQI6H'); PIC = struct.Struct('<Q4H576s'); M64 = (1 << 64) - 1
SKIP = ('meta', 'boneyards', 'boneyards2')            # screens of the closed online service
def table(p): p = p.astype('u4'); return (p[:, 0] << 16 | p[:, 1] << 8 | p[:, 2]).astype('<u4').tobytes()

def worlds():
    w = collections.defaultdict(set)
    for f in glob.glob(G + '/*/features/**/*.tdf', recursive=True):
        for m in re.finditer(r'\{([^{}]*)\}', open(f, encoding='latin-1').read()):
            d = {a.strip().lower(): b.strip().lower() for a, b in re.findall(r'([\w ]+)=([^;]*);', m[1])}
            if d.get('filename'): w[d['filename']] |= {'creon' if x.strip() == 'cremon' else x.strip() for x in d.get('world', '').split(',')}
    return w

def collect():
    items, W = {}, worlds(); feat = {}
    for w in {x for v in W.values() for x in v}:
        g = glob.glob(G + '/*/palettes/%s_features.pcx' % w)
        if g: p = pcxpal(g[0]); feat[w] = (p, h64(table(p)))
    default = pcxpal(X + '/data/anims/actionbuttons.pcx'); n = collections.Counter()
    def add(kind, key, rgb, mask, tw, th):
        b = (rgb.shape, rgb.tobytes(), mask.tobytes(), tw, th); i = items.setdefault(b, (rgb, mask, tw, th, set(), {'feature': 20, 'interface': 45, 'picture': 0}[kind] if min(mask.shape) >= 24 else 0)); i[4].add(key); n[kind] += 1
    for f in files():
        d, base = f[len(X) + 1:].split('/')[0], os.path.splitext(os.path.basename(f))[0].lower()
        if d in SKIP or not f.lower().endswith('.gaf'): continue
        b = open(f, 'rb').read()
        try: s = gaf.parse(b)
        except Exception: continue
        ws = [w for w in W.get(base, ()) if w in feat]; pal = palette_of(f)
        if pal is None and ('times' in base or 'font' in base): pal = default
        if not ws and pal is None: continue
        for name, fr in s:
            for x in [z for x in fr for z in [x, *x.get('subs', ())]]:      # the game draws the layers of a burning or falling house one by one
                if x['w'] < 2 or x['h'] < 2 or (x['comp'] > 1 and not x.get('subs')): continue
                p = indices(b, x); mask = p >= 0; q = np.maximum(p, 0)
                if not mask.any(): continue
                tw, th = pow2(x['w'], x['h'])
                if ws:
                    raw = h64(pad(np.where(mask, p, x['trans']).astype('u1'), x['trans']).tobytes(), 5)
                    for w in ws: add('feature', raw ^ (feat[w][1] * 3 & M64), feat[w][0][q], mask, tw, th)
                if pal is not None: add('interface', h64(pad(np.where(mask, to1555(pal)[q], 0x7c1f).astype('<u2'), 0x7c1f).tobytes(), 11), pal[q], mask, tw, th)
    pics, seen = [], set()
    for d in DIRS:
        for f in sorted(glob.glob(G + '/%s/anims/**/*.jpg' % d, recursive=True)):
            f = f.replace('\\', '/'); k = '/'.join(f.lower().split('/')[-2:])
            if d in SKIP or k in seen: continue
            seen.add(k); a = np.asarray(Image.open(f).convert('RGB')); h, w = a.shape[:2]; tw, th = pow2(w, h)
            if w < 16 or h < 12: continue
            key = h64(k.encode(), 77); add('picture', key, a, np.ones((h, w), bool), tw, th)
            xs, ys = np.arange(w) * 16 // w, np.arange(h) * 12 // h; sig = np.zeros((12, 16, 3)); cnt = np.zeros((12, 16, 1))
            np.add.at(sig, (ys[:, None], xs[None]), a); np.add.at(cnt, (ys[:, None], xs[None]), 1); pics.append(PIC.pack(key, tw, th, w, h, (sig / cnt).astype('u1').tobytes()))
    print(dict(n), len(items), 'different pictures, %.1f Mpx' % (sum(i[0].shape[0] * i[0].shape[1] for i in items.values()) / 1e6), len(pics), 'by look', flush=True)
    return list(items.values()), pics

def bleed(rgb, mask):
    """Give transparent pixels the colour of the nearest visible one."""
    if mask.all(): return rgb
    _, lab = cv2.distanceTransformWithLabels((~mask).astype('u1'), cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
    ys, xs = np.nonzero(mask); lut = np.zeros(lab.max() + 1, 'i4'); lut[lab[ys, xs]] = np.arange(len(ys)); k = lut[lab]
    return np.where(mask[..., None], rgb, rgb[ys[k], xs[k]])

def sheets(items):
    items.sort(key=lambda i: (-i[0].shape[0], -i[0].shape[1])); cur, x, y, row = [], 0, 0, 0
    for it in items:
        h, w = it[0].shape[0] + 2 * M, it[0].shape[1] + 2 * M
        if w > SHEET or h > SHEET: print('too large', w, h); continue
        if x + w > SHEET: x = 0; y += row; row = 0
        if y + h > SHEET: yield cur; cur, x, y, row = [], 0, 0, 0
        cur.append((it, x, y)); x += w; row = max(row, h)
    if cur: yield cur

def soft(m, sigma, gain, level, border):
    """4x mask with a smooth outline."""
    v = cv2.GaussianBlur(cv2.copyMakeBorder(m.astype('f4'), 4, 4, 4, 4, border, value=0), (0, 0), sigma)
    return np.clip((cv2.resize(v, None, fx=S, fy=S, interpolation=cv2.INTER_CUBIC)[4 * S:-4 * S, 4 * S:-4 * S] - level) * gain + 0.5, 0, 1)

def encode(it, big, x, y):
    rgb, mask, tw, th, keys, _ = it; h, w = mask.shape
    c = big[(y + M) * S:(y + M + h) * S, (x + M) * S:(x + M + w) * S]; col = np.unique(rgb[mask], axis=0)
    if len(col) <= 2 and max(h, w) <= 32 and not mask.all():          # small letters: a light and a shadow colour, only the outline is smoothed
        light = rgb.sum(2) > col.astype('i4').sum(1).mean() if len(col) == 2 else mask; k = soft(light & mask, 0.55, 2.2, 0.36, cv2.BORDER_CONSTANT)[..., None]; col = col[np.argsort(col.astype('i4').sum(1))].astype('f4')
        c = (col[0] * (1 - k) + col[-1] * k + 0.5).astype('u1'); a = np.maximum(soft(mask, 0.55, 2.2, 0.36, cv2.BORDER_CONSTANT), k[..., 0])
    elif mask.all(): a = np.ones(c.shape[:2], 'f4')
    else: a = soft(mask, 0.6, 2.6, 0.42, cv2.BORDER_REPLICATE)
    a = (a * 255 + 0.5).astype('u1')
    px = np.dstack([c, a]); data = b''; mips = 0; W, H = tw * S, th * S
    while mips < 4 and min(W >> mips, H >> mips) >= 4:
        ph, pw = -px.shape[0] % 4, -px.shape[1] % 4; q = np.pad(px, ((0, ph), (0, pw), (0, 0)), 'edge') if ph or pw else px
        data += bc7(q); mips += 1
        px = cv2.resize(px, (max(1, (px.shape[1] + 1) // 2), max(1, (px.shape[0] + 1) // 2)), interpolation=cv2.INTER_AREA)
    return keys, data, (W, H, w * S, h * S, mips)

def main():
    items, pics = collect()
    if skip: have = {REC.unpack_from(b, i)[0] for b in [open(skip, 'rb').read()] for i in range(0, len(b), REC.size)}; items = [i for i in items if i[4] - have]; print(len(items), 'new')
    L = list(sheets(items)); t = time.time(); print(len(L), 'sheets', flush=True); recs = {}; os.makedirs(out, exist_ok=True)
    r = Realesrgan(model=2, tilesize=256); f = open(out + '/sprites.bin', 'wb'); pool = ThreadPoolExecutor(WORKERS); jobs = queue.Queue(3); broken = []
    def writer():
        while (j := jobs.get()) is not None:
            if broken: continue      # (a full disk, say; go on taking, or the other side would wait forever)
            try:
                for k in j:
                    keys, data, dims = k.result(); off = f.tell(); f.write(data)
                    for key in keys: recs[key] = REC.pack(key, off, len(data), *dims, 0)
            except Exception as e: broken.append(e)
    th = threading.Thread(target=writer, daemon=True); th.start()
    for n, sh in enumerate(L):
        if broken: break
        a = np.zeros((SHEET, SHEET, 3), 'u1'); H = 0
        for (rgb, mask, _, _, _, dither), x, y in sh:
            b = bleed(rgb, mask).copy()
            if dither: b = cv2.bilateralFilter(b, 5, dither, 1.2)          # the pictures are dithered to 256 colours
            b = cv2.copyMakeBorder(b, M, M, M, M, cv2.BORDER_REPLICATE); a[y:y + b.shape[0], x:x + b.shape[1]] = b; H = max(H, y + b.shape[0])
        im = Image.fromarray(a[:H]); low = im.filter(ImageFilter.GaussianBlur(0.5)); sz = (SHEET * S, H * S)
        o = np.asarray(r.process_pil(low), 'f4') + 0.6 * (np.asarray(im.resize(sz, Image.LANCZOS), 'f4') - np.asarray(low.resize(sz, Image.BICUBIC), 'f4')); big = np.clip(o + 0.5, 0, 255).astype('u1')
        jobs.put([pool.submit(encode, it, big, x, y) for it, x, y in sh])
        if n % 4 == 0: print('P', n, len(L), round(time.time() - t), 's', flush=True)
    jobs.put(None); th.join()
    if broken: raise broken[0]
    f.close()
    open(out + '/sprites.idx', 'wb').write(b''.join(recs[k] for k in sorted(recs))); open(out + '/sprites.pic', 'wb').write(b''.join(pics)); print('finished', len(recs), 'keys', round(time.time() - t), 's', flush=True)
if __name__ == '__main__': main()
