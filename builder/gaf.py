"""GAF / TAF reader (Total Annihilation: Kingdoms): structure and pixels."""
import struct
import numpy as np


def parse(b):
    """Return [(name, [frame dict])] without decoding the pixels."""
    ver, n, _ = struct.unpack_from('<3I', b, 0)
    if ver != 0x00010100:
        raise ValueError('GAF version %#x' % ver)
    res = []
    for p in struct.unpack_from('<%dI' % n, b, 12):
        cnt, _, _ = struct.unpack_from('<HHI', b, p)
        name = b[p + 8:p + 40].split(b'\0')[0].decode('latin-1')
        res.append((name, [frame(b, struct.unpack_from('<II', b, p + 40 + i * 8)) for i in range(cnt)]))
    return res


def frame(b, ent):
    ptr, dur = ent
    w, h, x, y, trans, comp, sub, fl, u2, data, u3 = struct.unpack_from('<HHhhBBBBIII', b, ptr)
    fr = dict(w=w, h=h, x=x, y=y, trans=trans, comp=comp, sub=sub, fl=fl, data=data, dur=dur, ptr=ptr, u2=u2, u3=u3)
    if sub:
        fr['subs'] = [frame(b, (q, 0)) for q in struct.unpack_from('<%dI' % sub, b, data)]
    return fr


def pixels(b, f):
    """8-bit frame -> index array (transparent = f['trans'])."""
    w, h, p, t = f['w'], f['h'], f['data'], f['trans']
    if f['comp'] == 0:
        return np.frombuffer(b, 'u1', w * h, p).reshape(h, w).copy()
    if f['comp'] != 1:
        raise ValueError('compression %d' % f['comp'])
    out = np.full((h, w), t, 'u1')
    for y in range(h):
        n, = struct.unpack_from('<H', b, p); p += 2; e = p + n; x = 0; row = out[y]
        while p < e and x < w:
            m = b[p]; p += 1
            if m & 1: x += m >> 1
            elif m & 2:
                k = (m >> 2) + 1; row[x:x + k] = b[p]; p += 1; x += k
            else:
                k = (m >> 2) + 1; k2 = min(k, w - x); row[x:x + k2] = np.frombuffer(b, 'u1', k2, p); p += k; x += k
        p = e
    return out
