"""installer/test.py <Setup.exe>: installing, updating and removing in new folders with small stand-ins for the files of the game. No game is needed, no textures are made."""
import sys, os, json, subprocess, tempfile
setup = os.path.abspath(sys.argv[1]); top = tempfile.mkdtemp(prefix='takr-test-'); failed = 0
GAME = {'Kingdoms.exe': b'game', 'KINGDOMS.icd': b'game', 'data.hpi': b'data', 'SavedGames/one.tak': b'saved'}
def write(folder, files):
    for name, data in files.items():
        p = os.path.join(folder, name); os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f: f.write(data)
def read(folder): return {os.path.relpath(os.path.join(d, f), folder).replace('\\', '/'): open(os.path.join(d, f), 'rb').read() for d, _, fs in os.walk(folder) for f in fs}
def new(name, **more): d = os.path.join(top, name); write(d, dict(GAME, **{'takremaster/launcher/menu.jpg': b'picture'}, **more)); return d      # with this picture the installer has none to make
def run(what, folder, *more): r = subprocess.run([setup, what, folder, *more], stdout=subprocess.PIPE, env=dict(os.environ, TAKR_LANGUAGE='en')); return r.returncode, r.stdout.decode('utf-8').strip().split('\n')[-1]
def install(folder): return run('--install', folder, '--no-shortcuts', '--no-textures')
def check(name, ok, *info):
    global failed; failed += not ok; print('ok    ' if ok else 'FAILED', name, *(() if ok else info))
record = lambda d: os.path.join(d, 'takremaster/installed.json')

d = new('plain'); r = install(d); f = read(d); check('installs', r[0] == 0 and 'glide3x.dll' in f and 'takremaster/Uninstall.exe' in f and all(f[k] == v for k, v in GAME.items()), r)
write(d, {'takremaster.ini': b'[Mode]\nGame=classic\n'}); install(d); check('an update keeps the settings', read(d)['takremaster.ini'] == b'[Mode]\nGame=classic\n')
r = run('--remove', d); check('removes everything it brought', r[0] == 0 and read(d) == GAME, r, sorted(read(d)))
d = new('wrapper', **{'glide3x.dll': b'A'}); install(d); write(d, {'glide3x.dll': b'B'}); install(d); f = read(d); check('two other wrappers are kept', f['takremaster/backup/glide3x.dll'] == b'B' and f['takremaster/backup/glide3x.1.dll'] == b'A', sorted(f))
run('--remove', d); f = read(d); check('the last wrapper comes back, the older one stays', f['glide3x.dll'] == b'B' and f['takremaster/backup/glide3x.1.dll'] == b'A' and len(f) == len(GAME) + 2, sorted(f))
d = new('damaged'); install(d); write(d, {record(d): bytes(500)}); r = install(d); check('installs over a damaged record', r[0] == 0 and json.load(open(record(d)))['version'], r)
write(d, {record(d): bytes(500)}); r = run('--remove', d); check('removes with a damaged record', r[0] == 0 and read(d) == GAME, r, sorted(read(d)))
d = new('gone'); install(d); e = os.path.join(top, 'left'); write(e, {k: v for k, v in read(d).items() if k not in GAME}); r = run('--remove', e); check('removes when the game is gone', r[0] == 0 and not read(e), r, sorted(read(e)))
r = install(os.path.join(top, 'left')); check('refuses a folder without the game', r[0] == 1, r)
print(top); sys.exit(failed > 0)
