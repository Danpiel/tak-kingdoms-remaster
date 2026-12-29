"""build_all.py --game <folder of the game> --work <empty folder on the same disk> [--launcher-only] [--keep]
Makes the 4x textures and the pictures of the launcher out of an installed copy of Total Annihilation: Kingdoms and puts them into <game>/takremaster.
Every finished step is written down in <work>/done.json: started again, it goes on where it stopped.
Prints for the installer: 'STEP <name>', 'PROGRESS <0..1000>', 'ERROR <text>', 'DONE'. Everything else goes to <work>/build.log"""
import sys, os, json, re, shutil, subprocess, time, argparse
HERE = os.path.dirname(os.path.abspath(__file__)); VERSION = 1
p = argparse.ArgumentParser(); p.add_argument('--game', required=True); p.add_argument('--work', required=True); p.add_argument('--launcher-only', action='store_true'); p.add_argument('--keep', action='store_true'); A = p.parse_args()
G, W = os.path.abspath(A.game), os.path.abspath(A.work); OUT = W + '/out'; END = os.path.join(G, 'takremaster'); os.makedirs(OUT, exist_ok=True)
os.environ.update(TAKR_WORK=W, PYTHONIOENCODING='utf-8', PYTHONUNBUFFERED='1'); sys.stdout.reconfigure(encoding='utf-8')
if os.name == 'nt': import ctypes; k = ctypes.windll.kernel32; k.GetCurrentProcess.restype = ctypes.c_void_p; k.SetPriorityClass(ctypes.c_void_p(k.GetCurrentProcess()), 0x4000)      # below normal, for the programs started from here too
log = open(W + '/build.log', 'a', encoding='utf-8'); state = {}; at = 0.
def say(*a): print(*a, flush=True); print(time.strftime('%H:%M:%S'), *a, file=log, flush=True)
def fail(text): say('ERROR', text); sys.exit(1)
try: state = json.load(open(W + '/done.json'))
except (OSError, ValueError): pass
if state.get('version') != VERSION: state = {'version': VERSION, 'done': []}
def store(): json.dump(state, open(W + '/done.new', 'w')); os.replace(W + '/done.new', W + '/done.json')
def run(name, *args, share=(0., 1.)):
    """A tool of this folder; its lines 'P <n> <of>' move the progress on."""
    r = subprocess.Popen([sys.executable, os.path.join(HERE, name), *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace', cwd=HERE); last = []
    for l in r.stdout:
        l = l.rstrip()
        if re.fullmatch(r'\s*\d+[.,]\d+%', l) or not l: continue
        m = re.match(r'P (\d+) (\d+)', l)
        if m: say('PROGRESS', round(1000 * (at + weight * (share[0] + (share[1] - share[0]) * min(1, int(m[1]) / max(1, int(m[2]))))) / total))
        else: print(time.strftime('%H:%M:%S'), '  ' + l, file=log, flush=True); last = (last + [l])[-4:]
    if r.wait(): raise RuntimeError('%s, code %d: %s' % (name, r.returncode, ' | '.join(last)))
    return last
def clean(*names):
    for n in names: shutil.rmtree(os.path.join(W, n), ignore_errors=True)

def unpack(): run('unpack.py', G)
def card(): state['gpu'] = [l for l in run('upscaler.py') if l.startswith('gpu ')][-1].split()[1::2]
def launcher():
    run('launcher_art.py', W + '/launcher'); d = os.path.join(END, 'launcher'); os.makedirs(d, exist_ok=True)
    for f in os.listdir(W + '/launcher'): shutil.copyfile(os.path.join(W, 'launcher', f), os.path.join(d, f))
def units(): run('unit_pack.py', OUT + '/units.bin')
def effects(): run('fx_pack.py', OUT)
def interface(): run('ui_pack.py', W + '/ui')
def objects(): run('sprite_pack.py', W + '/spr', W + '/ui/ui.idx')
def menu():
    try:
        run('movie_up.py', W + '/mv', os.path.join(G, 'Movies', 'Gui'), share=(0, .5)); run('menu_bg.py', W + '/spr/sprites', W + '/mv/bg.png', share=(.5, .55)); run('movie_pack.py', W + '/mv', W + '/mv/bg.png', W + '/menu', share=(.55, .95)); run('menu_pack.py', W + '/ui/ui', W + '/mv/bg.png', W + '/menu')
    except RuntimeError as e: print('without the moving figures of the menu:', e, file=log, flush=True); clean('menu')      # another edition of the game
def join():
    run('merge.py', OUT + '/sprites', W + '/spr/sprites', W + '/ui/ui', *([W + '/menu/ui'] if os.path.exists(W + '/menu/ui.idx') else [])); shutil.copyfile(W + '/spr/sprites.pic', OUT + '/sprites.pic')
def ground(): run('terrain_pack.py', OUT); run('terrain_detail.py', OUT + '/terrain.idx', OUT + '/terrain.det')
def check():
    try: run('check_pack.py', OUT)
    except RuntimeError:      # damaged on the disk: the next start makes them again
        state['done'] = ['unpack', 'card', 'launcher']; store(); clean('out'); raise
# The large files first: a running game keeps them open, then nothing is replaced yet and the old set stays whole
PACKS = ('terrain.bin', 'sprites.bin', 'effects.bin', 'units.bin', 'terrain.idx', 'terrain.det', 'sprites.idx', 'sprites.pic', 'effects.idx')
def place():
    for f in PACKS:
        if os.path.exists(os.path.join(OUT, f)): os.replace(os.path.join(OUT, f), os.path.join(END, f + '.new'))
    for f in PACKS:
        if os.path.exists(os.path.join(END, f + '.new')): os.replace(os.path.join(END, f + '.new'), os.path.join(END, f))
STEPS = [(unpack, 2), (card, 4), (launcher, 12), (units, 13), (effects, 38), (interface, 190), (objects, 230), (menu, 240), (join, 3), (ground, 620), (check, 4), (place, 2)]      # seconds on a Radeon RX 9060 XT
AFTER = {'join': ('ui', 'spr', 'menu', 'mv')}
if A.launcher_only: STEPS = STEPS[:3]
total = sum(s for _, s in STEPS)
for step, weight in STEPS:
    n = step.__name__
    if n not in state['done']:
        if 'gpu' in state: os.environ['TAKR_GPU'], os.environ['TAKR_PHOTO'] = state['gpu']
        if n == 'units' and state['gpu'][0] == 'none': state['done'] = ['unpack']; del state['gpu']; store(); fail('NOGPU')      # (look for a card again next time, there may be a new driver)
        say('STEP', n); t = time.time()
        try: step()
        except (RuntimeError, OSError) as e: fail('%s: %s' % (n, e))
        state['done'].append(n); store(); print('%s: %.0f s' % (n, time.time() - t), file=log, flush=True)
    clean(*AFTER.get(n, ())); at += weight; say('PROGRESS', round(1000 * at / total))
if not A.launcher_only and not all(os.path.exists(os.path.join(END, f)) for f in PACKS): os.remove(W + '/done.json'); fail('the finished textures are gone, start again to make them')
if not A.keep: clean('x')
say('DONE')
