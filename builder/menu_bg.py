"""menu_bg.py <pack with the picture of sprite_pack.py> <out.png>: the background of the main menu four times larger, with the model for photographs.
The face, the small letters and the inside of the machine come (partly) from the older picture: there the strong model invents things."""
import sys
import numpy as np, cv2
from PIL import Image
from bc7dec import stored
from sprkeys import *
from upscaler import Realesrgan
src = np.asarray(Image.open(X + '/IPData/anims/titlescreen.jpg').convert('RGB')).astype('f4'); H, W = src.shape[:2]
f = X + '/data/anims/mainscreen.gaf'; b = open(f, 'rb').read(); g = palette_of(f)[np.maximum(indices(b, dict(gaf.parse(b))['MainBG'][0]), 0)].astype('f4')
def box(x0, y0, x1, y1, soft):
    m = np.zeros((H, W), 'f4'); m[y0:y1, x0:x1] = 1; return cv2.GaussianBlur(m, (0, 0), soft)[..., None]
B = lambda a, s: cv2.GaussianBlur(a, (0, 0), s)
# under the platform of the lady a strip of the picture was pasted with another brightness: the older picture of the game is clean there
k = box(256, 400, 470, 419, 1.2) * (np.arange(H)[:, None, None] > 397); clean = src * (1 - k) + (cv2.bilateralFilter(g, 5, 40, 1.2)) * k
r = Realesrgan(model=4, tilesize=200); new = np.asarray(r.process_pil(Image.fromarray(clean.clip(0, 255).astype('u1')))).astype('f4')
old = stored(sys.argv[1], h64(b'anims/titlescreen.jpg', 77))[0][..., :3].astype('f4'); up = lambda a: cv2.resize(a, (W * 4, H * 4), interpolation=cv2.INTER_CUBIC)
old += up(clean - src)      # the clean strip
share = np.full((H, W, 1), .8, 'f4')
for (x0, y0, x1, y1, s), v in (((306, 212, 333, 250, 2.5), 0.), ((205, 422, 432, 434, 1.5), 0.), ((75, 235, 175, 372, 5), .5), ((525, 405, 592, 470, 2), .5)): q = box(x0, y0, x1, y1, s); share = share * (1 - q) + v * q
a = new * up(share)[..., None] + old * (1 - up(share)[..., None])
low = cv2.resize(a, (W, H), interpolation=cv2.INTER_AREA); a += up(B(clean, 4) - B(low, 4)); Image.fromarray(a.clip(0, 255).round().astype('u1')).save(sys.argv[2])
