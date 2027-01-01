"""installer/build.py <folder with dxvk/{d3d11.dll,dxgi.dll,LICENSE}> <packed textures> <out dir>: compiles Setup.exe with everything in its resources. Run build.sh and textures.py first.
dxvk: the 32-bit files of a release of github.com/doitsujin/dxvk. The textures themselves stay outside, Setup.exe only knows which block is where (set.txt).
packed textures: installer/set, or the folder that textures.py has made for new ones."""
import sys, os, re, hashlib, subprocess, zipfile
here = os.path.dirname(os.path.abspath(__file__)); root = os.path.dirname(here); dxvk, textures, out = (os.path.abspath(a) for a in sys.argv[1:4]); os.makedirs(out, exist_ok=True)
version = re.search(r'Version = "([\d.]+)"', open(here + '/Installer.cs', encoding='utf-8').read())[1]
KNOWN = {'KINGDOMS.icd': '1144a394889811ae6d113f8fe470dac5de0b0a7aae3c9ee063f74b8d20b730db', 'ironplague.icd': 'cb3b33c2072839b248048e2f8b472632bbc0084e83357e53756ce909d2f5a7da'}      # GOG 2.1.0.23
files = [('core', 'glide3x.dll', root + '/build/glide3x.dll'), ('core', 'TAK Remaster.exe', root + '/build/TAK Remaster.exe')]
files += [('core', 'takremaster/dxvk/' + f, dxvk + '/' + f) for f in ('d3d11.dll', 'dxgi.dll', 'LICENSE')] + [('core', 'takremaster/licenses/TAK-Remaster.txt', root + '/LICENSE'), ('core', 'takremaster/licenses/THIRD-PARTY.md', root + '/THIRD-PARTY.md')]
for l in ('ru', 'en'): files += [(l, 'takremaster.ini', here + '/files/takremaster.%s.ini' % l), (l, 'takremaster-readme.txt', here + '/files/readme.%s.txt' % l)]
files += [('set', f, textures + '/' + f) for f in ('set.txt', 'launcher.bin')]
part = out + '/payload.zip'; net = os.environ['SystemRoot'] + r'\Microsoft.NET\Framework64\v4.0.30319'; cs = out + '/Installer.cs'
open(cs, 'w', encoding='utf-8', newline='\n').write(open(here + '/Installer.cs', encoding='utf-8').read().replace('@KNOWN@', ', '.join('{ "%s", "%s" }' % k for k in KNOWN.items())))
def program(exe, *more):
    r = subprocess.run([net + r'\csc.exe', '/nologo', '/target:winexe', '/optimize', '/warnaserror', '/utf8output', '/codepage:65001', '/win32manifest:' + here + r'\app.manifest', '/win32icon:' + root + r'\src\takremaster.ico', '/out:' + os.path.normpath(exe), *more,
        *('/r:' + x for x in ('System.dll', 'System.Core.dll', 'System.Drawing.dll', 'System.Windows.Forms.dll', 'System.IO.Compression.dll', 'System.Web.Extensions.dll', 'System.Numerics.dll')), os.path.normpath(cs)], capture_output=True)
    sys.stdout.write(r.stdout.decode('utf-8', 'replace').replace('\r', '')); assert r.returncode == 0
program(out + '/Uninstall.exe'); files.append(('core', 'takremaster/Uninstall.exe', out + '/Uninstall.exe'))      # the same program without the files
rows = []
with zipfile.ZipFile(part, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for p, to, src in files:
        b = open(src, 'rb').read(); i = zipfile.ZipInfo('%s/%s' % (p, to), (2026, 1, 1, 0, 0, 0)); i.compress_type = zipfile.ZIP_DEFLATED; z.writestr(i, b); rows.append('\t'.join((p, hashlib.sha256(b).hexdigest(), str(len(b)), to.replace('/', '\\'))))
    z.writestr(zipfile.ZipInfo('files.txt', (2026, 1, 1, 0, 0, 0)), '\n'.join(rows) + '\n')
exe = out + '/Setup.exe'; program(exe, '/resource:%s,files' % os.path.normpath(part))
for f in (part, cs, out + '/Uninstall.exe'): os.remove(f)
print('Setup.exe', version, os.path.getsize(exe) >> 20, 'MB,', len(rows), 'files; sha256', hashlib.file_digest(open(exe, 'rb'), 'sha256').hexdigest())
