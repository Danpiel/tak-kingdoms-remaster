"""check_pack.py <takremaster folder>: is every record of the packs whole and readable? Decodes a sample of the pictures."""
import sys, os, struct, random, numpy as np; from bcdec import bc1
import io; from PIL import Image
def bc7(b, w, h): return np.asarray(Image.open(io.BytesIO(struct.pack('<4s7I44x2I4s5I5I', b'DDS ', 124, 0x81007, h, w, len(b), 0, 1, 32, 4, b'DX10', 0, 0, 0, 0, 0, 0x1000, 0, 0, 0, 0) + struct.pack('<5I', 98, 3, 0, 1, 0) + b)).convert('RGBA'))
d = sys.argv[1]; bad = 0; random.seed(1)
def mips(w, h, n, bb):
    s = 0
    for _ in range(n): s += (w + 3) // 4 * ((h + 3) // 4) * bb; w, h = (w + 1) // 2, (h + 1) // 2
    return s
T = open(d + '/terrain.idx', 'rb').read(); S = open(d + '/sprites.idx', 'rb').read(); P = open(d + '/sprites.pic', 'rb').read()
assert len(T) % 792 == 0 and len(S) % 32 == 0 and len(P) % 592 == 0, 'index sizes'
ter = [struct.unpack_from('<QIHHII', T, i + 768) + (T[i:i + 768],) for i in range(0, len(T), 792)]; spr = list(struct.iter_unpack('<QQI6H', S))
nt, ns = os.path.getsize(d + '/terrain.bin'), os.path.getsize(d + '/sprites.bin'); assert os.path.getsize(d + '/terrain.det') == len(ter) * 1088, 'terrain.det'
for o, n, w, m, name, xy, sig in ter: bad += o + n > nt or n != mips(w, w, m, 8) or w not in (256, 512, 1024)
for k, o, n, W, H, w, h, m, _ in spr: bad += o + n > ns or n != mips(w, h, m, 16) or w > W or h > H or w % 4 or h % 4 or m < 1
keys = [s[0] for s in spr]; bad += keys != sorted(set(keys)); ks = set(keys); pics = [struct.unpack_from('<Q4H', P, i) for i in range(0, len(P), 592)]; bad += sum(p[0] not in ks for p in pics)
f = open(d + '/terrain.bin', 'rb'); worst = 0
for o, n, w, m, name, xy, sig in random.sample(ter, 60):
    f.seek(o); a = bc1(f.read(w * w // 2), w, w)[..., :3].astype('f4'); q = w // 16; s = np.frombuffer(sig, 'u1').reshape(16, 16, 3).astype('f4'); use = s.max(2) > 12
    c = [np.abs(b.reshape(16, q, 16, q, 3).mean(axis=(1, 3)) - s)[use].mean() if use.any() else 0 for b in (a, a[..., ::-1])]; worst = max(worst, min(c))
g = open(d + '/sprites.bin', 'rb'); empty = 0
for k, o, n, W, H, w, h, m, _ in random.sample(spr, min(300, len(spr))): g.seek(o); empty += bc7(g.read(w * h), w, h)[..., 3].max() == 0
print('empty sprites in a sample of 300:', empty)
print(len(ter), 'terrain pieces from', len({t[4] for t in ter}), 'textures;', len(spr), 'sprite keys;', len(pics), 'pictures; bad records:', bad, '; colour difference of 60 decoded pieces: at most %.2f' % worst)
U = open(d + '/units.bin', 'rb').read(); mg, nu, at4, _ = struct.unpack_from('<4s3I', U, 0); ur = list(struct.iter_unpack('<2I2H2I2BH', U[16:16 + 24 * nu])); assert mg == b'TKU2' and 16 + 24 * nu <= at4 <= len(U), 'units.bin'
ub = sum((k2 > 1 and not 16 + 24 * nu <= o2 <= at4 - w * h * k2 * k2) + (k4 > 1 and not at4 <= o4 <= len(U) - w * h * k4 * k4) + (k2 not in (1, 2, 4)) + (k4 not in (1, 2, 4)) for h0, h1, w, h, o2, o4, k2, k4, _ in ur) + ([u[:2] for u in ur] != sorted(u[:2] for u in ur))
print(nu, 'unit pictures; bad records:', ub); bad += ub
E = open(d + '/effects.idx', 'rb').read(); fx = list(struct.iter_unpack('<QQI6H16H', E)); ne = os.path.getsize(d + '/effects.bin'); ek = [e[0] for e in fx]
eb = sum(e[1] + e[2] > ne or e[2] != mips(e[5], e[6], e[7], 16) or e[5] > e[3] or e[6] > e[4] or e[7] < 1 for e in fx) + (ek != sorted(set(ek)) or not fx); g = open(d + '/effects.bin', 'rb'); empty = 0
for e in random.sample(fx, min(200, len(fx))): g.seek(e[1]); empty += bc7(g.read(e[5] * e[6]), e[5], e[6])[..., 3].max() == 0
print(len(fx), 'effect frames; bad records:', eb, '; empty in a sample of 200:', empty); bad += eb + empty
sys.exit(int(bad > 0))
