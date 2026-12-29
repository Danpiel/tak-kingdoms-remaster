"""Real-ESRGAN on the graphics card, behind the interface of the package realesrgan-ncnn-py.
model 2 = realesr-animevideov3 (steady, for most pictures), model 4 = realesrgan-x4plus (sharper, for photographs)
TAKR_GPU: number of the card, 'none' = plain enlarging without a network; TAKR_PHOTO=0: this card cannot run model 4, model 2 stands in for it.
upscaler.py: looks for the best card and prints 'gpu <number or none> photo <0 or 1>'"""
import os, sys, subprocess, time
import numpy as np
from PIL import Image
NAMES = {2: 'realesr-animevideov3-x4', 4: 'realesrgan-x4plus'}
class Realesrgan:
    def __init__(s, model, tilesize, gpu=None):
        s.gpu = os.environ.get('TAKR_GPU', '0') if gpu is None else str(gpu); s.tile = tilesize
        if s.gpu == 'none': return
        if model == 4 and gpu is None and os.environ.get('TAKR_PHOTO') == '0': model = 2
        import realesrgan_ncnn_py; from realesrgan_ncnn_py import realesrgan_ncnn_vulkan_wrapper as w; s.w = w
        s.path = os.path.join(os.path.dirname(realesrgan_ncnn_py.__file__), 'models', NAMES[model]); s.load()
    def load(s):
        if os.name == 'nt': import ctypes as c; k = c.windll.kernel32; k.GetCurrentProcess.restype = c.c_void_p; c.windll.gdi32.D3DKMTSetProcessSchedulingPriorityClass(c.c_void_p(k.GetCurrentProcess()), 1)      # other programs go first on the card
        s.r = s.w.RealESRGANWrapped(int(s.gpu), False); s.r.set_parameters(s.tile, 4); s.r.load(s.path + '.param', s.path + '.bin')
    def process_pil(s, im):
        w, h = im.size
        if s.gpu == 'none': return im.resize((w * 4, h * 4), Image.LANCZOS)
        b = im.tobytes()
        while True:
            try:
                o = s.w.RealESRGANImage(bytes(16 * len(b)), w * 4, h * 4, 3); s.r.process(s.w.RealESRGANImage(b, w, h, 3), o); return Image.frombytes('RGB', (w * 4, h * 4), o.get_data())
            except RuntimeError:      # memory of the card is short: smaller pieces
                if s.tile <= 64: raise
                s.tile //= 2; print('smaller pieces:', s.tile, flush=True); s.load()

def probe(gpu, model):
    """Seconds for one piece; an error if the card gives a wrong picture (some drivers return black or noise)."""
    r = np.random.default_rng(1); a = Image.fromarray(r.integers(40, 215, (12, 12, 3)).astype('u1')).resize((200, 200), Image.BICUBIC); u = Realesrgan(model, 200, gpu); u.process_pil(a); t = time.time(); o = np.asarray(u.process_pil(a), 'f4'); t = time.time() - t
    e = np.abs(o - np.asarray(a.resize((800, 800), Image.BICUBIC), 'f4')).mean(); assert e < 30, 'wrong picture, difference %.1f' % e; print('ok %.4f' % t, flush=True)
def ask(*a, wait=120):
    try: r = subprocess.run([sys.executable, os.path.abspath(__file__), *map(str, a)], capture_output=True, text=True, errors='replace', timeout=wait)
    except subprocess.TimeoutExpired: return None
    k = [l for l in r.stdout.splitlines() if l.startswith('ok ')]; return float(k[-1][3:]) if r.returncode == 0 and k else None
def choose():
    n = int(ask('count') or 0); v = {i: ask(i, 2) for i in range(min(n, 8))}; v = {i: t for i, t in v.items() if t}; print('cards:', n, {i: round(t, 3) for i, t in v.items()})
    if not v: return 'none', 0
    g = min(v, key=v.get); return g, int(ask(g, 4) is not None)
if __name__ == '__main__':
    if sys.argv[1:] == ['count']: from realesrgan_ncnn_py import realesrgan_ncnn_vulkan_wrapper as w; print('ok', w.get_gpu_count(), flush=True)
    elif len(sys.argv) == 3: probe(int(sys.argv[1]), int(sys.argv[2]))
    else: print('gpu %s photo %s' % choose())
