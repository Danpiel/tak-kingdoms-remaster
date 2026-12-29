"""runtime.py <out dir>: a small Python that needs no installation, with the packages the texture tools use.
Taken from the Python (python.org) and the packages (requirements.txt) that run this script. msvcp140.dll and vcomp140.dll are Microsoft's redistributable runtime."""
import sys, os, glob, shutil, zipfile, py_compile, tempfile
from importlib import metadata
from importlib.util import find_spec
out = os.path.abspath(sys.argv[1]); base = sys.base_prefix; V = '%d%d' % sys.version_info[:2]; shutil.rmtree(out, ignore_errors=True); os.makedirs(out + '/licenses')
for f in ('python.exe', 'python3.dll', 'python%s.dll' % V, 'vcruntime140.dll', 'vcruntime140_1.dll'): shutil.copy2(os.path.join(base, f), out)
for f in ('msvcp140.dll', 'vcomp140.dll'): shutil.copy2(os.path.join(os.environ['SystemRoot'], 'System32', f), out)
for f in ('_ctypes.pyd', 'libffi-8.dll', '_bz2.pyd', '_lzma.pyd', '_socket.pyd', 'select.pyd', '_queue.pyd', '_multiprocessing.pyd', '_decimal.pyd', '_overlapped.pyd', '_asyncio.pyd', 'unicodedata.pyd', 'pyexpat.pyd', '_uuid.pyd', '_wmi.pyd'):
    if os.path.exists(os.path.join(base, 'DLLs', f)): shutil.copy2(os.path.join(base, 'DLLs', f), out)
shutil.copy2(base + '/LICENSE.txt', out + '/licenses/Python.txt')
SKIP = {'test', 'tests', 'idlelib', 'tkinter', 'turtledemo', 'ensurepip', 'site-packages', 'lib2to3', '__pycache__', 'pydoc_data', 'venv', 'sqlite3', 'curses', 'dbm', 'wsgiref', 'xmlrpc'}
with zipfile.ZipFile('%s/python%s.zip' % (out, V), 'w', zipfile.ZIP_DEFLATED) as z, tempfile.TemporaryDirectory() as t:
    for d, ds, fs in os.walk(base + '/Lib'):
        ds[:] = [x for x in ds if x not in SKIP]
        for f in fs:
            if f.endswith('.py'): n = os.path.relpath(os.path.join(d, f), base + '/Lib').replace('\\', '/'); py_compile.compile(os.path.join(d, f), t + '/m.pyc', n, doraise=True, optimize=0, invalidation_mode=py_compile.PycInvalidationMode.UNCHECKED_HASH); z.write(t + '/m.pyc', n + 'c')
def put(package, *skip):
    src = os.path.dirname(find_spec(package).origin)
    shutil.copytree(src, '%s/site/%s' % (out, package), ignore=lambda d, n: [x for x in n if x == '__pycache__' or x.endswith(('.pyi', '.lib', '.a')) or os.path.relpath(os.path.join(d, x), src).replace('\\', '/') in skip])
    libs = os.path.join(os.path.dirname(src), package + '.libs')
    if os.path.isdir(libs): shutil.copytree(libs, '%s/site/%s.libs' % (out, package))
put('numpy', *('tests', 'f2py', 'core/tests', '_core/tests', 'lib/tests', 'linalg/tests', 'random/tests', 'fft/tests', 'polynomial/tests', 'ma/tests', 'matrixlib/tests', 'typing/tests', '_pyinstaller', 'testing/tests', 'distutils', '_core/include', '_core/lib', 'random/lib', 'random/_examples', 'doc'))
put('cv2', 'data', 'gapi'); put('PIL'); put('etcpak'); put('archspec', 'json/tests')
put('realesrgan_ncnn_py', *('models/%s.%s' % (n, e) for n in ('realesr-animevideov3-x2', 'realesr-animevideov3-x3', 'realesrgan-x4plus-anime') for e in ('bin', 'param')))
for n in ('numpy', 'opencv-python', 'pillow', 'etcpak', 'archspec', 'realesrgan-ncnn-py'):
    for f in metadata.files(n) or ():
        if '.dist-info' in str(f) and any(w in f.name.upper() for w in ('LICENSE', 'COPYING', 'NOTICE')): shutil.copyfile(f.locate(), '%s/licenses/%s-%s' % (out, n, f.name))
for f in ('LICENSE.txt', 'LICENSE-3RD-PARTY.txt'): shutil.move('%s/site/cv2/%s' % (out, f), '%s/licenses/opencv-%s' % (out, f))
open('%s/python%s._pth' % (out, V), 'w', newline='\n').write('python%s.zip\n.\nsite\n../builder\n' % V)
print('runtime: %d files, %d MB' % (sum(len(f) for _, _, f in os.walk(out)), sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(out) for f in fs) >> 20))
