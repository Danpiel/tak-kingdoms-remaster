"""All sprite frames of the game with the bytes the game uploads for them."""
import sys, os, glob, ctypes, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import gaf
from where import X, G
_h = ctypes.CDLL(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'build', 'hash64.dll')).hash64; _h.restype = ctypes.c_uint64; _h.argtypes = (ctypes.c_char_p, ctypes.c_size_t, ctypes.c_uint64)
def h64(b, seed=0x9E3779B97F4A7C15): return _h(b, len(b), seed)
def pow2(w, h):
    a = 1 << max(0, w - 1).bit_length(); b = 1 << max(0, h - 1).bit_length()
    return max(a, b // 8), max(b, a // 8)
def pcxpal(f):
    b = open(f, 'rb').read(); return np.frombuffer(b[-768:], 'u1').reshape(256, 3) if len(b) > 769 and b[-769] == 12 else None
def to1555(p): p = p.astype('u2'); return (0x8000 | (p[:, 0] >> 3) << 10 | (p[:, 1] >> 3) << 5 | p[:, 2] >> 3).astype('<u2')
def pad(a, fill):
    h, w = a.shape; W, H = pow2(w, h); o = np.full((H, W), fill, a.dtype); o[:h, :w] = a; return o
DIRS = ('IPData', 'IPEnglish', 'IPMissions', 'V3Rocket', 'V2Rocket', 'Jersey', 'data', 'english', 'missions', 'maps', 'meta', 'boneyards', 'boneyards2')
def files(kinds=('anims', 'fonts')):
    for d in DIRS:
        for f in sorted(glob.glob(G + '/%s/*/*.[gGtT][aA][fF]' % d)):
            f = f.replace('\\', '/')
            if f.split('/')[-2].lower() in kinds: yield f
_pc = {}
def palette_of(f):
    """The .pcx with the palette lies next to the .gaf, or under the same name in another archive."""
    if not _pc:
        for d in DIRS[::-1]:
            for g in glob.glob(G + '/%s/*/*.[pP][cC][xX]' % d): g = g.replace('\\', '/').lower().split('/'); _pc[(g[-2], g[-1][:-4])] = '/'.join(g)
    f = f.replace('\\', '/').lower().split('/'); g = _pc.get((f[-2], f[-1][:-4])) or _pc.get(('fonts' if f[-2] == 'anims' else 'anims', f[-1][:-4]))
    return pcxpal(g) if g else None
def indices(b, x):
    """Frame -> array of palette indices, -1 = transparent. Layers are put on top of each other."""
    if not x.get('subs'): p = gaf.pixels(b, x).astype('i4'); p[p == x['trans']] = -1; return p
    o = np.full((x['h'], x['w']), -1, 'i4')
    for y in x['subs']:
        if not (y['w'] and y['h']) or y['comp'] > 1: continue
        p = gaf.pixels(b, y).astype('i4'); p[p == y['trans']] = -1; ox, oy = x['x'] - y['x'], x['y'] - y['y']
        x0, y0, x1, y1 = max(ox, 0), max(oy, 0), min(ox + p.shape[1], x['w']), min(oy + p.shape[0], x['h'])
        if x1 > x0 and y1 > y0: q = p[y0 - oy:y1 - oy, x0 - ox:x1 - ox]; t = o[y0:y1, x0:x1]; t[q >= 0] = q[q >= 0]
    return o
