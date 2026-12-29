"""unpack.py <folder of the game>: what the texture tools need out of the game's .hpi archives -> <TAKR_WORK>/x/<archive>/"""
import os, sys
from concurrent.futures import ProcessPoolExecutor, as_completed
import hpi
from where import X
ARCHIVES = ('IPData', 'IPEnglish', 'IPMissions', 'IPSections', 'Jersey', 'V2Rocket', 'V3Rocket', 'boneyards', 'boneyards2', 'data', 'english', 'maps', 'meta', 'missions', 'sections', 'terrain')
WANTED = ('anims', 'features', 'fonts', 'objects3d', 'palettes', 'terrain', 'textures')
def part(path, dst, names):
    h = hpi.Hpi(path)
    for n in names:
        p = os.path.join(dst, *n.split('/')); os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as o: o.write(h.read(n))
    return len(names)
if __name__ == '__main__':
    jobs = []
    for a in ARCHIVES:
        f = os.path.join(sys.argv[1], a + '.hpi')
        if not os.path.exists(f): print('no', a + '.hpi', flush=True); continue
        names = [n for n in hpi.Hpi(f).files if n.split('/')[0].lower() in WANTED and '..' not in n and ':' not in n]; jobs += [(f, X + '/' + a, names[i:i + 60]) for i in range(0, len(names), 60)]
    total = sum(len(j[2]) for j in jobs); done = 0
    with ProcessPoolExecutor(min(6, os.cpu_count() or 2)) as e:
        for r in as_completed([e.submit(part, *j) for j in jobs]): done += r.result(); print('P', done, total, flush=True)
