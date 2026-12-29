"""The pictures of the unit models and the key by which the renderer finds them."""
import os, glob
import gaf
from where import G
M = 0xffffffff
def key(px):
    h0, h1 = 0x811c9dc5, 0x01234567
    for b in px: h0 = ((h0 ^ b) * 16777619) & M; h1 = ((h1 + b) * 2654435761) & M; h1 ^= h1 >> 15
    return h0, h1
def pictures():
    """{(w, h, bytes): [(file, name, frame number, frames)]} of all textures/*.gaf except logos.gaf"""
    r = {}
    for f in sorted(glob.glob(G + '/*/textures/*.gaf')):
        n = os.path.basename(f).lower(); b = open(f, 'rb').read()
        if n == 'logos.gaf': continue
        for name, fr in gaf.parse(b):
            for i, q in enumerate(fr): r.setdefault((q['w'], q['h'], gaf.pixels(b, q).tobytes()), []).append((n, name, i, len(fr)))
    return r
