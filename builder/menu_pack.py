"""menu_pack.py <pack of ui_pack.py> <menu background 4x.png> <dir of ui.bin/ui.idx to add to>: the background itself and the two round buttons of the main menu.
A button has a piece of the background painted into it: where it does not differ from the button at rest it gets the background, so its box cannot be seen."""
import sys
import numpy as np, cv2, etcpak
from bc7dec import stored
from sprkeys import *
from movie_pack import moving, B, up, down, colours, bg, S, REC
pack, d = sys.argv[1], sys.argv[3]
def encode(px, tw, th):
    data = b''; mips = 0; h, w = px.shape[:2]; q = np.dstack([px, np.full((h, w), 255, 'u1')])
    while mips < 4 and min(tw >> mips, th >> mips) >= 4:
        e = np.pad(q, ((0, -q.shape[0] % 4), (0, -q.shape[1] % 4), (0, 0)), 'edge'); data += etcpak.compress_bc7(np.ascontiguousarray(e).tobytes(), e.shape[1], e.shape[0], None); mips += 1
        q = cv2.resize(q, (max(1, (q.shape[1] + 1) // 2), max(1, (q.shape[0] + 1) // 2)), interpolation=cv2.INTER_AREA)
    return data, (tw, th, w, h, mips)
new = [(h64(b'anims/titlescreen.jpg', 77), encode(bg.astype('u1'), 4096, 2048))]; assert new[0][0] == 0x820b15f2a6bfc653
f = X + '/data/anims/mainscreen.gaf'; b = open(f, 'rb').read(); pal = palette_of(f); s = dict(gaf.parse(b))
for name, (x, y) in (('ExitButton', (68, 407)), ('OptionsButton', (524, 406))):
    I = [indices(b, z) for z in s[name]]; F = [pal[np.maximum(p, 0)].astype('f4') for p in I]; h, w = I[0].shape; st4 = bg[y * S:(y + h) * S, x * S:(x + w) * S]; m = colours(F[0], down(st4))
    for p, a in zip(I, F):
        key = h64(pad(np.where(p >= 0, to1555(pal)[np.maximum(p, 0)], 0x7c1f).astype('<u2'), 0x7c1f).tobytes(), 11); old, r = stored(pack, key); assert (p >= 0).all() and old.shape[:2] == (h * S, w * S); old = old[..., :3].astype('f4')
        k = moving(B(a, .8) - B(F[0], .8), 14, 34); q = np.clip(B(up(k.astype('f4'), cv2.INTER_LINEAR), 3) * 1.6 - .3, 0, 1)[..., None]; px = (st4 * (1 - q) + m(old) * q).clip(0, 255).round().astype('u1')
        new.append((key, encode(px, r[3], r[4]))); print(name, 'changed share %.2f' % k.mean(), r[3:])
recs = {r[0]: r for r in REC.iter_unpack(open(d + '/ui.idx', 'rb').read())}
with open(d + '/ui.bin', 'ab') as o:
    for key, (data, dims) in new: recs[key] = (key, o.tell(), len(data), *dims, 0); o.write(data)
open(d + '/ui.idx', 'wb').write(b''.join(REC.pack(*recs[k]) for k in sorted(recs))); print(len(recs), 'records')
