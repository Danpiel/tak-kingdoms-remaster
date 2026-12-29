"""How large are the pictures of the unit models drawn? scales() = {texture name: game pixels per texel of the largest face}"""
import struct, glob, collections, numpy as np
from where import G
def faces(b):
    """[(texture name, 4 corner points)] of a .3do"""
    s = lambda p: b[p:b.index(b'\0', p)].decode('latin-1').lower(); r = []; st = [0]; seen = set()
    while st:
        o = st.pop()
        if o in seen: continue
        seen.add(o); ver, nv, np_, sel, x, y, z, nm, _, pv, pp, sib, ch = struct.unpack_from('<13i', b, o); V = np.frombuffer(b, '<i4', nv * 3, pv).reshape(nv, 3) / 65536.
        for i in range(np_):
            c, n, _, pi, pt, *_ = struct.unpack_from('<8i', b, pp + 32 * i)
            if pt and n == 4: r.append((s(pt), V[np.frombuffer(b, '<u2', n, pi)]))
        if sib: st.append(sib)
        if ch: st.append(ch)
    return r
def scales(sizes):
    m = collections.defaultdict(float); n = 0
    for f in glob.glob(G + '/*/objects3d/*.3do'):
        for t, v in faces(open(f, 'rb').read()):
            if t not in sizes: continue
            w, h = sizes[t]; e = np.linalg.norm(v - np.roll(v, -1, 0), axis=1); a, c = max(e[0], e[2]), max(e[1], e[3]); m[t] = max(m[t], a / w, c / h); n += 1
    return m, n
