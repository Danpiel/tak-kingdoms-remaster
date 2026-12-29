"""installer/build.py <folder with dxvk/{d3d11.dll,dxgi.dll,LICENSE}> <out dir>: packs everything into one Setup.exe. Run build.sh first.
dxvk: the 32-bit files of a release of github.com/doitsujin/dxvk. Nothing of the game goes in: the textures are made on the player's computer."""
import sys, os, re, hashlib, shutil, subprocess, zipfile
here = os.path.dirname(os.path.abspath(__file__)); root = os.path.dirname(here); dxvk, out = (os.path.abspath(a) for a in sys.argv[1:3]); os.makedirs(out, exist_ok=True); rt = out + '/runtime'
version = re.search(r'Version = "([\d.]+)"', open(here + '/Installer.cs', encoding='utf-8').read())[1]
KNOWN = {'KINGDOMS.icd': '1144a394889811ae6d113f8fe470dac5de0b0a7aae3c9ee063f74b8d20b730db', 'ironplague.icd': 'cb3b33c2072839b248048e2f8b472632bbc0084e83357e53756ce909d2f5a7da'}      # GOG 2.1.0.23
if not os.path.exists(rt + '/python.exe'): subprocess.run([sys.executable, here + '/runtime.py', rt], check=True)
files = [('core', 'glide3x.dll', root + '/build/glide3x.dll'), ('core', 'TAK Remaster.exe', root + '/build/TAK Remaster.exe')]
files += [('core', 'takremaster/dxvk/' + f, dxvk + '/' + f) for f in ('d3d11.dll', 'dxgi.dll', 'LICENSE')] + [('core', 'takremaster/licenses/TAK-Remaster.txt', root + '/LICENSE'), ('core', 'takremaster/licenses/THIRD-PARTY.md', root + '/THIRD-PARTY.md')]
for l in ('ru', 'en'): files += [(l, 'takremaster.ini', here + '/files/takremaster.%s.ini' % l), (l, 'takremaster-readme.txt', here + '/files/readme.%s.txt' % l)]
for d, _, fs in os.walk(rt):
    for f in fs: files.append(('build', 'python/' + os.path.relpath(os.path.join(d, f), rt).replace('\\', '/'), os.path.join(d, f)))
files += [('build', 'builder/' + f, root + '/builder/' + f) for f in sorted(os.listdir(root + '/builder')) if f.endswith('.py')] + [('build', 'builder/hash64.dll', root + '/build/hash64.dll')]
files += [('core', 'takremaster/licenses/' + f, rt + '/licenses/' + f) for f in sorted(os.listdir(rt + '/licenses'))]
rows = []; part = out + '/payload.zip'
with zipfile.ZipFile(part, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for p, to, src in files:
        b = open(src, 'rb').read(); i = zipfile.ZipInfo('%s/%s' % (p, to), (2026, 1, 1, 0, 0, 0)); i.compress_type = zipfile.ZIP_DEFLATED; z.writestr(i, b); rows.append('\t'.join((p, hashlib.sha256(b).hexdigest(), str(len(b)), to.replace('/', '\\'))))
    z.writestr(zipfile.ZipInfo('files.txt', (2026, 1, 1, 0, 0, 0)), '\n'.join(rows) + '\n')
exe = out + '/Setup.exe'; net = os.environ['SystemRoot'] + r'\Microsoft.NET\Framework64\v4.0.30319'; cs = out + '/Installer.cs'
open(cs, 'w', encoding='utf-8', newline='\n').write(open(here + '/Installer.cs', encoding='utf-8').read().replace('@KNOWN@', ', '.join('{ "%s", "%s" }' % k for k in KNOWN.items())))
r = subprocess.run([net + r'\csc.exe', '/nologo', '/target:winexe', '/optimize', '/warnaserror', '/utf8output', '/codepage:65001', '/win32manifest:' + here + r'\app.manifest', '/win32icon:' + root + r'\src\takremaster.ico', '/out:' + os.path.normpath(exe),
    *('/r:' + x for x in ('System.dll', 'System.Core.dll', 'System.Drawing.dll', 'System.Windows.Forms.dll', 'System.IO.Compression.dll', 'System.Web.Extensions.dll')), os.path.normpath(cs)], capture_output=True)
sys.stdout.write(r.stdout.decode('utf-8', 'replace').replace('\r', '')); assert r.returncode == 0
start = os.path.getsize(exe)
with open(exe, 'ab') as f, open(part, 'rb') as z: shutil.copyfileobj(z, f, 1 << 24); f.write(start.to_bytes(8, 'little') + b'TAKREMAS')
os.remove(part); os.remove(cs); print('Setup.exe', version, os.path.getsize(exe) >> 20, 'MB,', len(rows), 'files; program', start >> 10, 'KB; sha256', hashlib.file_digest(open(exe, 'rb'), 'sha256').hexdigest())
