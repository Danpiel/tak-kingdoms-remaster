"""installer/test.py <Setup.exe>: installing, updating and removing in new folders with small stand-ins for the files of the game. No game is needed, no textures are made.
The real desktop is not touched (a folder stands in for it), and the choice of the renderer in the registry is put back."""
import sys, os, json, subprocess, tempfile, atexit, winreg, threading, http.server
setup = os.path.abspath(sys.argv[1]); top = os.path.realpath(tempfile.mkdtemp(prefix='takr-test-')); failed = 0; desktop = os.path.join(top, 'desktop'); os.mkdir(desktop); link = os.path.join(desktop, 'TAK Remaster.lnk')
if 'TAKR_DESKTOP'.encode('utf-16le') not in open(setup, 'rb').read(): sys.exit('This Setup.exe is older than 1.4.2 and would change the shortcut on the real desktop.')
def renderer(*value):
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, r'Software\Cavedog Entertainment\Kingdoms\RendererOptions') as k:
        if value and value[0]: winreg.SetValueEx(k, 'RendererType', 0, value[0][1], value[0][0]); return
        try: return winreg.DeleteValue(k, 'RendererType') if value else winreg.QueryValueEx(k, 'RendererType')
        except FileNotFoundError: return None
atexit.register(renderer, renderer())
GAME = {'Kingdoms.exe': b'game', 'KINGDOMS.icd': b'game', 'data.hpi': b'data', 'SavedGames/one.tak': b'saved'}
def write(folder, files):
    for name, data in files.items():
        p = os.path.join(folder, name); os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f: f.write(data)
def read(folder): return {os.path.relpath(os.path.join(d, f), folder).replace('\\', '/'): open(os.path.join(d, f), 'rb').read() for d, _, fs in os.walk(folder) for f in fs}
def new(name, **more): d = os.path.join(top, name); write(d, dict(GAME, **{'takremaster/launcher/menu.jpg': b'picture'}, **more)); return d      # with this picture the installer has none to make
def run(what, folder, *more): r = subprocess.run([setup, what, folder, *more], stdout=subprocess.PIPE, env=dict(os.environ, TAKR_LANGUAGE='en', TAKR_DESKTOP=desktop)); return r.returncode, r.stdout.decode('utf-8').strip().split('\n')[-1]
def install(folder, shortcut=False): return run('--install', folder, '--no-textures', *([] if shortcut else ['--no-shortcuts']))
def leads_to(folder): return os.path.exists(link) and os.path.join(folder, 'TAK Remaster.exe').encode('utf-16le') in open(link, 'rb').read()
def check(name, ok, *info):
    global failed; failed += not ok; print('ok    ' if ok else 'FAILED', name, *(() if ok else info))
record = lambda d: os.path.join(d, 'takremaster/installed.json')
RELEASES = [dict(tag_name='v' + v, draft=v == '99.11.0', prerelease=False, body=b.replace('\n', '\r\n'), assets=[]) for v, b in (
    ('99.11.0', 'New in 99.11.0: a draft'), ('99.9.0', 'x\n\nNew in 99.9:\n\n* **One** thing\n* `Two`\n\nNew in 99.8: old\n\n---\n\nНовое в 99.9: да'), ('99.10.0', '**New in 99.10.0:** see [this](https://x). Good.\n\nNew in 99.9:\n\n* **One** thing'), ('1.0.0', 'New in 1.0.0: nothing'))]
class Latest(http.server.BaseHTTPRequestHandler):      # stands in for GitHub: /<version>/releases/latest leads to that version
    def do_HEAD(self): v = self.path.split('/')[1]; self.send_response(302 if v != 'none' else 404); self.send_header('Location', 'http://localhost/releases/tag/v' + v); self.end_headers()
    def do_GET(self): self.send_response(200); self.end_headers(); self.wfile.write(json.dumps(RELEASES).encode())
    def log_message(self, *a): pass
server = http.server.HTTPServer(('127.0.0.1', 0), Latest); threading.Thread(target=server.serve_forever, daemon=True).start()
def asked(version, port=server.server_port):
    r = subprocess.run([setup, '--check-updates'], stdout=subprocess.PIPE, env=dict(os.environ, TAKR_LANGUAGE='en', TAKR_UPDATES='http://127.0.0.1:%d/%s' % (port, version))); return r.returncode, r.stdout.decode('utf-8').strip()

d = new('plain'); r = install(d); f = read(d); check('installs', r[0] == 0 and 'glide3x.dll' in f and 'takremaster/Uninstall.exe' in f and all(f[k] == v for k, v in GAME.items()), r)
write(d, {'takremaster.ini': b'[Mode]\nGame=classic\n'}); install(d); check('an update keeps the settings', read(d)['takremaster.ini'] == b'[Mode]\nGame=classic\n')
r = run('--remove', d); check('removes everything it brought', r[0] == 0 and read(d) == GAME, r, sorted(read(d)))
d = new('wrapper', **{'glide3x.dll': b'A'}); install(d); write(d, {'glide3x.dll': b'B'}); install(d); f = read(d); check('two other wrappers are kept', f['takremaster/backup/glide3x.dll'] == b'B' and f['takremaster/backup/glide3x.1.dll'] == b'A', sorted(f))
run('--remove', d); f = read(d); check('the last wrapper comes back, the older one stays', f['glide3x.dll'] == b'B' and f['takremaster/backup/glide3x.1.dll'] == b'A' and len(f) == len(GAME) + 2, sorted(f))
d = new('damaged'); install(d); write(d, {record(d): bytes(500)}); r = install(d); check('installs over a damaged record', r[0] == 0 and json.load(open(record(d)))['version'], r)
write(d, {record(d): bytes(500)}); r = run('--remove', d); check('removes with a damaged record', r[0] == 0 and read(d) == GAME, r, sorted(read(d)))
d = new('gone'); install(d); e = os.path.join(top, 'left'); write(e, {k: v for k, v in read(d).items() if k not in GAME}); r = run('--remove', e); check('removes when the game is gone', r[0] == 0 and not read(e), r, sorted(read(e)))
r = install(os.path.join(top, 'left')); check('refuses a folder without the game', r[0] == 1, r)
a, b = new('one'), new('Вторая игра'); install(a, True); check('makes a shortcut', leads_to(a)); install(b, True); check('the shortcut leads to the copy installed last', leads_to(b))
r = run('--remove', a); check('the shortcut to another copy stays', r[0] == 0 and leads_to(b) and read(a) == GAME, r)
a = new('three'); install(a); write(a, {record(a): bytes(500)}); r = run('--remove', a); check('it stays with a damaged record too', r[0] == 0 and leads_to(b) and read(a) == GAME, r)
write(b, {record(b): bytes(500)}); r = run('--remove', b); check('its own shortcut goes, even with a damaged record', r[0] == 0 and not os.path.exists(link) and read(b) == GAME, r)
a = new('four'); install(a, True); r = run('--remove', a); check('its own shortcut goes', r[0] == 0 and not os.listdir(desktop) and read(a) == GAME, r)
a = new('five'); install(a, True); write(desktop, {link: b'not a shortcut'}); r = run('--remove', a); check('a file that is no shortcut stays', r[0] == 0 and os.path.exists(link) and open(link, 'rb').read() == b'not a shortcut' and read(a) == GAME, r)
r = asked('99.10.0'); check('tells of a new version', r[0] == 0 and 'new version 99.10.0: https://github.com/Danpiel/' in r[1], r)
check('and of the changes since the own one', [l.strip(' •') for l in r[1].split('\n')[1:] if l.strip()] == ['Version 99.10.0', 'see this. Good.', 'Version 99.9.0', 'One thing', 'Two'], r)
r = asked('1.0.9'); check('an older release is no new version', r[0] == 0 and 'no newer' in r[1], r)
r = asked(r[1].split(':')[0]); check('nor is the same one', r[0] == 0 and 'no newer' in r[1], r)
for what, r in (('no release', asked('none')), ('a strange answer', asked('next')), ('no internet', asked('99.0.0', 9))): check(what + ': says so and goes on', r[0] == 1 and 'Could not' in r[1], r)
# A commit of this project with its signature by the release key, and the same with one bit changed somewhere
here = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'signed', 'commit'); text, sig = (open(here + e, 'rb').read() for e in ('', '.sig'))
def good(text, sig):
    with tempfile.TemporaryDirectory() as d:
        for e, b in (('', text), ('.sig', sig)):
            with open(os.path.join(d, 'x' + e), 'wb') as f: f.write(b)
        return subprocess.run([setup, '--verify', os.path.join(d, 'x')], stdout=subprocess.PIPE).stdout.decode().strip()
def changed(b, i): return b[:i] + bytes([b[i] ^ 1]) + b[i + 1:]
check('the real signature is good', good(text, sig) == 'good')
bad = {'text': (changed(text, 50), sig), 'longer text': (text + b'x', sig), 'empty': (text, b''), 'cut off': (text, sig[:-5]), 'longer': (text, sig + sig)}; bad.update({'byte %d' % i: (text, changed(sig, i)) for i in (0, 1, 3, 5, 10, len(sig) - 60, len(sig) - 10, len(sig) - 1)})
results = {n: good(*b) for n, b in bad.items()}; check('no other one is', set(results.values()) == {'BAD'}, results)
print(top); sys.exit(failed > 0)
