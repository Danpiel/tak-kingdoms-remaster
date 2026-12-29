"""movie_up.py <out dir> <folder of the movies>: every frame of the small menu movies, four times larger, with two models.
out: <movie>.npz with src (n,h,w,3), video (model for moving pictures) and photo (model for photographs), RGB"""
import sys, os, time
import numpy as np, cv2
from PIL import Image, ImageFilter
from upscaler import Realesrgan
out, src = sys.argv[1:3]; os.makedirs(out, exist_ok=True); M, S = 16, 4
def frames(f):
    c = cv2.VideoCapture(f); r = []
    while True:
        ok, x = c.read()
        if not ok: return np.array(r)
        r.append(x[..., ::-1].copy())
R = {k: Realesrgan(model=m, tilesize=160) for k, m in (('video', 2), ('photo', 4))}
L = ['%s/%s%d.bik' % (src, n, i) for n in ('girl', 'knight', 'machine', 'snort') for i in (4, 5, 6, 7)]
for j, f in enumerate(L):
    t = time.time(); F = frames(f); assert len(F), 'no picture in ' + f; n, h, w = F.shape[:3]; o = {'src': F}
    for k, r in R.items():
        o[k] = np.empty((n, h * S, w * S, 3), 'u1'); at = 0
        while at < n:      # several frames side by side: fewer calls
            q = F[at:at + 4]; sheet = np.hstack([cv2.copyMakeBorder(x, M, M, M, M, cv2.BORDER_REFLECT_101) for x in q]); im = Image.fromarray(sheet)
            b = np.asarray(r.process_pil(im)); W = w + 2 * M
            for i in range(len(q)): o[k][at + i] = b[M * S:(M + h) * S, (i * W + M) * S:(i * W + M + w) * S]
            at += 4
    np.savez(out + '/' + os.path.basename(f).lower()[:-4] + '.npz', **o); print('P', j + 1, len(L), os.path.basename(f), F.shape, round(time.time() - t, 1), flush=True)
