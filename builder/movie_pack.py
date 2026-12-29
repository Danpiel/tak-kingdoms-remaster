"""movie_pack.py <frames dir of movie_up.py> <menu background 4x.png> <out dir>: the figures of the main menu in motion.
What stands still in a movie is taken from the background itself, so nothing shows where the movie ends; only what moves comes from the enlarged frames.
out: ui.bin, ui.idx for merge.py; keys: hash64("<movie>/<frame from 1>/<piece>", 99), pieces of 128 x 128 points column by column, as the game draws them"""
import sys, os, struct, glob, time
import numpy as np, cv2
from bc7 import bc7, WORKERS
from PIL import Image
from concurrent.futures import ThreadPoolExecutor
from sprkeys import h64
src, bgf, out = sys.argv[1:4]; S = 4; REC = struct.Struct('<QQI6H'); cv2.setNumThreads(2)
AT = {'machine': (40, 192), 'girl': (242, 202), 'knight': (419, 136), 'snort': (67, 20)}      # places in the menu (guis/mainmenu1.gui)
SHARE = {'machine': .5, 'girl': .6, 'knight': .7, 'snort': .6}                              # of the model for photographs
FACE = {'girl': (62, 8, 93, 48)}                                                             # it cannot draw faces
bg = np.asarray(Image.open(bgf).convert('RGB')).astype('f4'); B = lambda a, s: cv2.GaussianBlur(a, (0, 0), s, borderType=cv2.BORDER_REPLICATE)
up = lambda a, m=cv2.INTER_CUBIC: cv2.resize(a, (a.shape[1] * S, a.shape[0] * S), interpolation=m); down = lambda a: cv2.resize(a, (a.shape[1] // S, a.shape[0] // S), interpolation=cv2.INTER_AREA)

def phi(c):
    c = c.reshape(-1, 3) / 255; r, g, b = c.T; return np.stack([np.ones_like(r), r, g, b, r * r, g * g, b * b, r * g, r * b, g * b], 1)
def colours(a, b):
    """The movies have other colours than the 256-colour menu: a smooth map from one to the other, learnt from the figure at rest."""
    x, y = B(a, 1.2), B(b, 1.2); X, Y = phi(x), y.reshape(-1, 3) - x.reshape(-1, 3); v = np.stack(np.meshgrid(*[np.linspace(0, 255, 5)] * 3), -1).reshape(-1, 3); w = np.sqrt(.02 * len(X) / len(v))
    M = np.linalg.lstsq(np.vstack([X, phi(v) * w]), np.vstack([Y, np.tile(np.median(Y, 0), (len(v), 1)) * w * .5]), rcond=None)[0]
    f = lambda c: c + (phi(c) @ M).reshape(c.shape).astype('f4'); e = f(x) - y; print('  colours: error before %.1f, after %.1f' % (np.abs(x - y).mean(), np.abs(e).mean())); return f
def moving(d, lo, hi):
    """Where two frames differ: weak differences count next to strong ones."""
    v = np.abs(d).max(2); n, lab, st, _ = cv2.connectedComponentsWithStats((v > lo).astype('u1'), connectivity=8); keep = np.zeros(n, bool); keep[np.unique(lab[v > hi])] = True; keep[0] = False; keep &= st[:, 4] >= 6
    m = keep[lab].astype('u1'); m = cv2.morphologyEx(m, cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (5, 5))); return cv2.dilate(m, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (5, 5)))
def compose(name):
    fig = name[:-1]; x, y = AT[fig]; z, rest = np.load('%s/%s.npz' % (src, name)), np.load('%s/%s4.npz' % (src, fig))['src'][0].astype('f4'); F = z['src'].astype('f4'); V, P = z['video'], z['photo']; n, h, w = F.shape[:3]
    st4 = bg[y * S:(y + h) * S, x * S:(x + w) * S]; assert st4.shape[:2] == (h * S, w * S); st = down(st4); print(name, n, 'frames'); f = colours(rest, st); share = np.full((h, w), SHARE[fig], 'f4')
    if fig in FACE: a, b, c, d = FACE[fig]; q = np.zeros((h, w), 'f4'); q[b:d, a:c] = 1; share *= 1 - B(q, 2)
    k = up(share)[..., None]; res = []; masks = []
    for i in range(n):
        D = B(F[i], .8) - B(rest, .8); m = moving(D, 11, 26) if fig != 'girl' else moving(D - B(D, 6) * (np.abs(B(D, 6)) < 45), 11, 26) | moving(D, 45, 60)
        free = (1 - m).astype('f4')[..., None]; L = B(D * free, 4) / np.maximum(B(free, 4), .05)[..., None] if B(free, 4).ndim == 2 else B(D * free, 4) / np.maximum(B(free, 4), .05); L = np.sign(L) * np.maximum(np.abs(L) - 4, 0)      # light on what stands still
        a = np.clip(B(up(m.astype('f4'), cv2.INTER_LINEAR), 3) * 1.6 - .3, 0, 1)[..., None]; g = P[i].astype('f4') * k + V[i].astype('f4') * (1 - k); g += up(B(F[i], 3) - B(down(g), 3))
        res.append(((st4 + up(L)) * (1 - a) + f(g) * a).clip(0, 255).round().astype('u1')); masks.append(m)
    return name, np.array(res), np.array(masks), F.astype('u1'), st4.astype('u1')
def encode(px, tw=512, th=512):
    data = b''; mips = 0; h, w = px.shape[:2]; q = np.dstack([px, np.full((h, w), 255, 'u1')])
    while mips < 3:
        ph, pw = -q.shape[0] % 4, -q.shape[1] % 4; e = np.pad(q, ((0, ph), (0, pw), (0, 0)), 'edge') if ph or pw else q; data += bc7(e); mips += 1
        q = cv2.resize(q, (max(1, (q.shape[1] + 1) // 2), max(1, (q.shape[0] + 1) // 2)), interpolation=cv2.INTER_AREA)
    return data, (tw, th, w, h, mips)
if __name__ == '__main__':
    t = time.time(); names = sorted(os.path.basename(f)[:-4] for f in glob.glob(glob.escape(src) + '/*.npz')); names = [n for n in names if n[:-1] in AT]
    pool = ThreadPoolExecutor(4); done = pool.map(compose, names); os.makedirs(out, exist_ok=True); recs = {}; seen = {}
    with open(out + '/ui.bin', 'wb') as o:
        for name, res, masks, F, st4 in done:
            n, h, w = F.shape[:3]; jobs = []; print(name, 'moving share %.2f' % masks.mean(), flush=True)
            for i in range(n):
                for k, (x, y) in enumerate((x, y) for x in range(0, w, 128) for y in range(0, h, 128)):
                    px = res[i][y * S:min(y + 128, h) * S, x * S:min(x + 128, w) * S]; key = h64(px.tobytes(), px.shape[1]); jobs.append((h64(('%s/%d/%d' % (name, i + 1, k)).encode(), 99), key, None if key in seen else pool.submit(encode, px))); seen.setdefault(key, None)
            for rec, key, j in jobs:
                if j is not None: d, dims = j.result(); seen[key] = (o.tell(), len(d), dims); o.write(d)
                at, size, dims = seen[key]; recs[rec] = REC.pack(rec, at, size, *dims, 0)
    open(out + '/ui.idx', 'wb').write(b''.join(recs[k] for k in sorted(recs))); print(len(recs), 'pieces,', len(seen), 'different,', os.path.getsize(out + '/ui.bin') >> 20, 'MB', round(time.time() - t), 's')
