"""installer/test_textures.py <folder with dxvk>: fetching the textures, with a small set of stand-ins, a Setup.exe made for it and a server on this computer that also fails on purpose. Run build.sh first."""
import sys, os, json, random, shutil, subprocess, tempfile, threading, time, atexit, winreg
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
sys.dont_write_bytecode = True; import textures
here = os.path.dirname(os.path.abspath(__file__)); top = os.path.realpath(tempfile.mkdtemp(prefix='takr-test-')); failed = 0; random.seed(1)
GAME = {'Kingdoms.exe': b'game', 'KINGDOMS.icd': b'game', 'data.hpi': b'stand-in data', 'terrain.hpi': b'stand-in terrain'}
def write(folder, files):
    for name, data in files.items():
        p = os.path.join(folder, name); os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f: f.write(data)
def read(folder): return {os.path.relpath(os.path.join(d, f), folder).replace('\\', '/'): open(os.path.join(d, f), 'rb').read() for d, _, fs in os.walk(folder) for f in fs}
SET = {f: b'tiny' if f == 'sprites.pic' else (random.randbytes(40000) + bytes(60000)) * random.randint(1, 30) for f in textures.FILES}; ART = {f: random.randbytes(5000) for f in ('menu.jpg', 'exit1.png', 'launcher.ico')}
write(top + '/game', GAME); write(top + '/made', SET); write(top + '/made/launcher', ART); packed = top + '/packed'
for a in ([here + '/textures.py', top + '/made', top + '/game', packed, '--block', '.5', '--volume', '1500000'], [here + '/build.py', sys.argv[1], packed, top + '/setup']): subprocess.run([sys.executable, '-B', *a], check=True, stdout=subprocess.DEVNULL)
volumes = {f: open(packed + '/' + f, 'rb').read() for f in os.listdir(packed) if f.startswith('TAK-')}; blocks = sum(l.count('\t') == 6 for l in open(packed + '/set.txt'))

class Server(BaseHTTPRequestHandler):      # like GitHub: sends on to another address, that one serves parts of the files
    asked = served = 0; mode = 'good'; seen = {}; lock = threading.Lock(); protocol_version = 'HTTP/1.1'
    def log_message(s, *a): pass
    def answer(s, code, data=b'', length=None, **more):
        s.send_response(code); [s.send_header(k.replace('_', '-'), v) for k, v in more.items()]; s.send_header('Content-Length', str(len(data) if length is None else length)); s.end_headers(); s.wfile.write(data)
    def do_GET(s):
        if not s.path.startswith('/store/'): return s.answer(302, Location='/store' + s.path)
        with Server.lock: Server.asked += 1; k = s.path + s.headers['Range']; first = k not in Server.seen; n = Server.seen.setdefault(k, len(Server.seen)) % 4 if first else 0
        if Server.mode == 'gone' or Server.mode == 'stops' and Server.served >= blocks // 2: return s.answer(404)
        if Server.mode == 'slow': time.sleep(.4)
        a, b = map(int, s.headers['Range'][6:].split('-')); f = volumes[s.path[7:]]; data = f[a:b + 1]
        if Server.mode == 'bad' and n == 1: return s.answer(503)
        if Server.mode == 'bad' and n == 2: data = bytes([data[0] ^ 1]) + data[1:]
        if Server.mode == 'bad' and n == 3: s.close_connection = True; return s.answer(206, data[:len(data) // 2], len(data), Content_Range='bytes %d-%d/%d' % (a, b, len(f)))
        with Server.lock: Server.served += 1
        s.answer(206, data, Content_Range='bytes %d-%d/%d' % (a, b, len(f)))
server = ThreadingHTTPServer(('127.0.0.1', 0), Server); server.handle_error = lambda *a: None; threading.Thread(target=server.serve_forever, daemon=True).start()
env = dict(os.environ, TAKR_LANGUAGE='en', TAKR_DESKTOP=top, TAKR_TEXTURES='http://127.0.0.1:%d/' % server.server_port)
KEY = r'Software\Cavedog Entertainment\Kingdoms\RendererOptions'
def renderer(*value):      # the installer changes it, so it is put back in the end
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, KEY) as k:
        if value and value[0]: winreg.SetValueEx(k, 'RendererType', 0, value[0][1], value[0][0]); return
        try: return winreg.DeleteValue(k, 'RendererType') if value else winreg.QueryValueEx(k, 'RendererType')
        except FileNotFoundError: return None
atexit.register(renderer, renderer())
def start(d, *more, setup=top + '/setup/Setup.exe', what='--install'): return subprocess.Popen([setup, what, d, *(['--no-shortcuts'] if what == '--install' else []), *more], stdout=subprocess.PIPE, env=env)
def run(mode, d, *more, **k): Server.mode = mode; Server.asked = Server.served = 0; Server.seen = {}; p = start(d, *more, **k); o = p.communicate(timeout=100)[0].decode('utf-8').strip().split('\n'); return p.returncode, ' / '.join(o[-2:])
def new(name, **more): d = os.path.join(top, name); write(d, dict(GAME, **more)); return d
def whole(d): f = read(d); r = json.loads(f['takremaster/installed.json']); return r['textures'] == 1 and all(f.get('takremaster/' + n) == b for n, b in SET.items()) and all(f.get('takremaster/launcher/' + n) == b for n, b in ART.items()) and not os.path.exists(d + '/takremaster/build')
def check(name, ok, *info):
    global failed; failed += not ok; print('ok    ' if ok else 'FAILED', name, *(() if ok else info), flush=True)

d = new('plain'); r = run('good', d); check('fetches everything', r[0] == 0 and whole(d) and Server.asked == blocks, r, Server.asked, blocks)
r = run('gone', d); check('an update fetches nothing', r[0] == 0 and whole(d) and Server.asked == 0, r, Server.asked)
write(d, {'takremaster/terrain.bin': b'damaged'}); r = run('good', d, '--again'); check('--again fetches everything anew', r[0] == 0 and whole(d) and Server.asked == blocks, r)
r = run('good', d, what='--remove'); check('removes everything', r[0] == 0 and read(d) == GAME, r, sorted(read(d)))
d = new('bad'); r = run('bad', d); check('errors, damaged data and broken connections', r[0] == 0 and whole(d) and Server.asked == blocks + sum(i % 4 > 0 for i in range(blocks)), r, Server.asked)
d = new('stops', **{'takremaster/build/python/python.exe': b'left by 1.4', 'takremaster/build/ready-1.4': b''}); r = run('stops', d); had = Server.served
check('the connection ends halfway: everything else is installed', r[0] == 2 and 'not complete' in r[1] and os.path.exists(d + '/glide3x.dll') and not os.path.exists(d + '/takremaster/terrain.bin') and not os.path.exists(d + '/takremaster/build/python') and json.load(open(d + '/takremaster/installed.json'))['textures'] == 0, r)
e = os.path.join(top, 'copy'); shutil.copytree(d, e); r = run('good', d); check('goes on with the rest only', r[0] == 0 and whole(d) and Server.asked == blocks - had, r, Server.asked, blocks, had)
r = run('good', e, what='--remove'); check('removes a half fetched set', r[0] == 0 and read(e) == GAME, r, sorted(read(e)))
d = new('killed'); Server.mode = 'slow'; Server.asked = Server.served = 0; p = start(d); t = time.time()
while Server.served < 12 and time.time() < t + 30: time.sleep(.05)
p.kill(); p.wait(); time.sleep(.5); r = run('good', d); check('goes on after it was killed', r[0] == 0 and whole(d) and 0 < Server.asked < blocks, r, Server.asked)
d = new('playing'); run('good', d); write(d, {'takremaster/sprites.bin': b'an older set'}); before = read(d)
with open(d + '/takremaster/terrain.bin', 'rb'): r = run('good', d, '--again'); after = read(d)
check('files in use: the old set stays whole', r[0] == 1 and all(after['takremaster/' + n] == before['takremaster/' + n] for n in SET), r); r = run('gone', d); check('and the new one is put there later', r[0] == 0 and whole(d) and Server.asked == 0, r, Server.asked)
b = top + '/beside'; shutil.copytree(packed, b); shutil.copy(top + '/setup/Setup.exe', b); d = new('beside_game'); r = run('gone', d, setup=b + '/Setup.exe'); check('takes the files next to Setup.exe', r[0] == 0 and whole(d) and Server.asked == 0, r)
v = sorted(volumes)[0]; write(b, {v: bytes(len(volumes[v]))}); d = new('beside_damaged'); r = run('good', d, setup=b + '/Setup.exe'); check('fetches what is damaged there', r[0] == 0 and whole(d) and 0 < Server.asked < blocks, r, Server.asked)
d = new('other', **{'data.hpi': b'another edition'}); r = run('good', d); check('another edition: installed without the textures', r[0] == 2 and 'GOG' in r[1] and os.path.exists(d + '/glide3x.dll') and Server.asked == 0, r)
r = run('good', d, what='--remove'); check('removes it there', r[0] == 0 and read(d) == dict(GAME, **{'data.hpi': b'another edition'}), r, sorted(read(d)))
print(top); sys.exit(failed > 0)
