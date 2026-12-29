"""Pictures of the launcher: the game's own main menu and options window, enlarged 4x the same way as the packs.
usage: launcher_art.py <out dir>   -> *.png, *.jpg, launcher.ico"""
import sys, os
import numpy as np, cv2, gaf
from PIL import Image, ImageFilter
from upscaler import Realesrgan
from where import X
OUT = sys.argv[1]; os.makedirs(OUT, exist_ok=True); S = 4
up = Realesrgan(model=2, tilesize=256); photo = Realesrgan(model=4, tilesize=200)      # photo: sharper, but it cannot draw faces and small letters

def frames(name, seq):
    b = open(f'{X}/data/anims/{name}.gaf', 'rb').read(); P = np.array(Image.open(f'{X}/data/anims/{name}.pcx').getpalette()[:768], 'u1').reshape(-1, 3); out = []
    for f in dict(gaf.parse(b))[seq]:
        q = f['subs'][0] if f.get('subs') else f; a = gaf.pixels(b, q); out.append(np.dstack([P[a], np.where(a == q['trans'], 0, 255).astype('u1')]))
    return out
def put(dst, src, x, y):
    h, w = src.shape[:2]; m = src[..., 3:] / 255.0; d = dst[y:y + h, x:x + w]; d[:] = (d * (1 - m) + src[..., :3] * m + 0.5).astype('u1')
def big(rgb, dither=45, share=None):
    """share: how much of the sharper model, for every pixel of rgb"""
    b = cv2.copyMakeBorder(cv2.bilateralFilter(rgb.astype('u1').copy(), 5, dither, 1.2), 8, 8, 8, 8, cv2.BORDER_REPLICATE); im = Image.fromarray(b); low = im.filter(ImageFilter.GaussianBlur(0.5)); sz = (im.width * S, im.height * S)
    o = np.asarray(up.process_pil(low), 'f4') + 0.6 * (np.asarray(im.resize(sz, Image.LANCZOS), 'f4') - np.asarray(low.resize(sz, Image.BICUBIC), 'f4')); o = o[8 * S:-8 * S, 8 * S:-8 * S]
    if share is not None:
        h, w = rgb.shape[:2]; f = np.asarray(photo.process_pil(im), 'f4')[8 * S:-8 * S, 8 * S:-8 * S]; k = cv2.resize(cv2.GaussianBlur(share.astype('f4'), (0, 0), 1.5), (w * S, h * S))[..., None]; o = f * k + o * (1 - k)
        low = cv2.GaussianBlur(cv2.resize(o, (w, h), interpolation=cv2.INTER_AREA), (0, 0), 4); o = o + cv2.resize(cv2.GaussianBlur(b[8:-8, 8:-8].astype('f4'), (0, 0), 4) - low, (w * S, h * S), interpolation=cv2.INTER_CUBIC)
    return np.clip(o + 0.5, 0, 255).astype('u1')
def bigA(px, share=None):
    """A picture with transparent parts."""
    m = px[..., 3] > 0; rgb = px[..., :3].copy()
    if not m.all():
        _, lab = cv2.distanceTransformWithLabels((~m).astype('u1'), cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL); ys, xs = np.nonzero(m); lut = np.zeros(lab.max() + 1, 'i4'); lut[lab[ys, xs]] = np.arange(len(ys)); k = lut[lab]; rgb = np.where(m[..., None], rgb, rgb[ys[k], xs[k]]).astype('u1')
    v = cv2.GaussianBlur(cv2.copyMakeBorder(m.astype('f4'), 4, 4, 4, 4, cv2.BORDER_CONSTANT, value=0), (0, 0), 0.6); a = np.clip((cv2.resize(v, None, fx=S, fy=S, interpolation=cv2.INTER_CUBIC)[4 * S:-4 * S, 4 * S:-4 * S] - 0.42) * 2.6 + 0.5, 0, 1)
    return np.dstack([big(rgb, share=share), (a * 255 + 0.5).astype('u1')])
def save(name, a, q=None): Image.fromarray(a).save(f'{OUT}/{name}', **(dict(quality=q, subsampling=0) if q else dict(optimize=True))); print(name, a.shape[1], a.shape[0], os.path.getsize(f'{OUT}/{name}') // 1024, 'KB')
def cut(a, x, y, w, h): return a[y * S:(y + h) * S, x * S:(x + w) * S]

# the main menu with its two buttons in every state
bg = frames('mainscreen', 'MainBG')[0]; ex, op = frames('mainscreen', 'ExitButton'), frames('mainscreen', 'OptionsButton'); base = bg[..., :3].copy(); EX, OP = (68, 407), (524, 406)
MS = np.full(bg.shape[:2], .8, 'f4'); MS[421:434, 205:432] = 0; MS[405:470, 525:592] = .5
for i in range(3):
    c = base.copy(); put(c, ex[i], *EX); put(c, op[i], *OP); B = big(c, share=MS)
    if i == 0: save('menu.jpg', B, 92); main = B
    else: save(f'exit{i}.png', cut(B, *EX, ex[i].shape[1], ex[i].shape[0])); save(f'options{i}.png', cut(B, *OP, op[i].shape[1], op[i].shape[0]))
# who stands in the doors, and a glow behind the chosen door
for n, (g, s) in enumerate((('singlemachine', 'SingleMachine0'), ('bodgirl', 'BODGirl0'), ('multiknight', 'MultiKnight0'))):
    q = frames(g, s)[0]; m = np.full(q.shape[:2], (.5, .6, .7)[n], 'f4')
    if n == 1: m[:int(q.shape[0] * .27)] = 0      # her face
    f = bigA(q, m); save(f'figure{n}.png', f); p = 24 * S; a = cv2.copyMakeBorder(f[..., 3], p, p, p, p, cv2.BORDER_CONSTANT, value=0)
    k = cv2.dilate(a, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (6 * S + 1, 6 * S + 1))).astype('f4') / 255; k = np.clip(0.75 * cv2.GaussianBlur(k, (0, 0), 7 * S) + 0.6 * cv2.GaussianBlur(k, (0, 0), 2.5 * S), 0, 1) * 255
    k = cv2.resize(k, None, fx=.25, fy=.25, interpolation=cv2.INTER_AREA); save(f'glow{n}.png', np.dstack([np.full(k.shape, c, 'u1') for c in (255, 196, 64)] + [k.astype('u1')]))
# the options window: plain parchment in place of the four buttons, then the two that are needed
d = frames('optionsdialogue', 'OptionsDialogue')[0]; D = d[..., :3].copy(); hole = d[..., 3] == 0
tabs = [frames('optionsdialogue', s) for s in ('DisplayButton', 'InterfaceButton')]; TX, TY = (177, 254), (41, 42)
# the shade of the parchment comes from around the holes, its grain from the piece left of them
F = D.astype('f4'); v = (~hole).astype('f4'); v[:, :28] = 0; v[:, 458:] = 0; v[:28] = 0; v[107:] = 0; blur = lambda q: cv2.GaussianBlur(q, (0, 0), 11); low = blur(F * v[..., None]) / np.maximum(blur(v), 1e-4)[..., None]
grain = np.pad((F - low)[46:100, 42:96], ((6, 6), (0, 13), (0, 0)), 'reflect'); grain -= cv2.GaussianBlur(grain, (0, 0), 6); grain = np.clip(grain, -12, 12)
for n, (x, y) in enumerate(((100, 42), (177, 41), (254, 42), (327, 41))):
    g = grain[:64, ::-1] if n % 2 else grain[1:65][::-1]; F[y:y + 64, x:x + 67] = low[y:y + 64, x:x + 67] + g; hole[y:y + 64, x:x + 67] = False
D = np.clip(F + .5, 0, 255).astype('u1')
yy, xx = np.mgrid[0:64, 0:67]; ring = np.clip((1 - np.sqrt(((xx - 32) / 35.) ** 2 + ((yy - 31) / 33.) ** 2)) * 9 + .5, 0, 1)
CA, OK, DEF = frames('optionsdialogue', 'CancelButton'), frames('optionsdialogue', 'OKButton'), frames('optionsdialogue', 'DeleteButton'); XCA, XOK, XDEF = (44, 281), (405, 281), (213, 246)
for i in range(3):
    c = D.copy(); put(c, CA[i], *XCA); put(c, OK[i], *XOK); put(c, DEF[i], *XDEF)
    for t, x, y in zip(tabs, TX, TY): f = t[i].copy(); f[..., 3] = (ring * 255).astype('u1'); put(c, f[:64], x, y)
    B = big(c)
    if i == 0: save('window.jpg', B, 92)
    for n, (x, y), f in (('cancel', XCA, CA), ('ok', XOK, OK), ('default', XDEF, DEF)):
        if i: save(f'{n}{i}.png', cut(B, x, y, f[i].shape[1], f[i].shape[0]))
    for k, x in enumerate(TX):
        if i: save(f'tab{k}_{i}.png', cut(B, x, TY[k], 67, 64))
# small things
for i, f in enumerate(frames('btcheckbox', 'BTcheckbox')):
    if i in (0, 2): save(f'knob{int(i == 2)}.png', bigA(f))
for i in range(3): save(f'left{i}.png', bigA(frames('slider', 'HorizArrowLFT')[i])); save(f'right{i}.png', bigA(frames('slider', 'HorizArrowRGHT')[i]))
for i, f in enumerate(frames('exitpanels', 'ExitPanelBTLargeC')): save(f'plate{i}.png', bigA(f))
k = cut(main, 124, 42, 74, 129); a = np.zeros((560, 560, 4), 'u1'); a[22:22 + 516, 132:132 + 296] = np.dstack([k, np.full(k.shape[:2], 255, 'u1')])
Image.fromarray(a).save(OUT + '/launcher.ico', sizes=[(256, 256), (64, 64), (48, 48), (32, 32), (24, 24), (16, 16)])
