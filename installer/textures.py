"""installer/textures.py <folder with the finished textures and launcher/> <folder of the game> <out dir> [--block MiB] [--volume bytes]
Packs the 4x textures that builder/build_all.py has made for the download: TAK-Remaster-textures-<n>.bin, set.txt (what is where) and launcher.bin (the pictures of the launcher). The last two go into Setup.exe, from installer/set.
New textures: other names for the files (TextureSet.FileName), so that an older Setup.exe doesn't take them for its own.
The key is made of data.hpi and terrain.hpi of the game: only who has the game can unpack them."""
import sys, os, io, ctypes, hashlib, argparse, zipfile, threading
from concurrent.futures import ThreadPoolExecutor
FILES = ('units.bin', 'effects.idx', 'effects.bin', 'sprites.idx', 'sprites.pic', 'sprites.bin', 'terrain.idx', 'terrain.det', 'terrain.bin')
KEY_FILES = ('data.hpi', 'terrain.hpi'); SALT = b'TAK Remaster textures\n'
P, N = ctypes.c_void_p, ctypes.c_size_t; cabinet, bcrypt = ctypes.WinDLL('cabinet', use_last_error=True), ctypes.WinDLL('bcrypt')
cabinet.CreateCompressor.argtypes = [ctypes.c_uint32, P, P]; cabinet.SetCompressorInformation.argtypes = [P, ctypes.c_int, P, N]; cabinet.Compress.argtypes = [P, P, N, P, N, P]; cabinet.CloseCompressor.argtypes = [P]
bcrypt.BCryptOpenAlgorithmProvider.argtypes = [P, ctypes.c_wchar_p, P, ctypes.c_uint32]; bcrypt.BCryptGenerateSymmetricKey.argtypes = [P, P, P, ctypes.c_uint32, P, ctypes.c_uint32, ctypes.c_uint32]; bcrypt.BCryptDestroyKey.argtypes = [P]
bcrypt.BCryptEncrypt.argtypes = [P, P, ctypes.c_uint32, P, P, ctypes.c_uint32, P, ctypes.c_uint32, P, ctypes.c_uint32]
def key_of(game):
    h = hashlib.sha256(SALT)
    for f in KEY_FILES:
        with open(os.path.join(game, f), 'rb') as x:
            while b := x.read(1 << 24): h.update(b)
    return h.digest()
def compress(b):      # LZMS, Windows 8 and later unpack it themselves
    c, size, n = P(), ctypes.c_uint32(len(b)), N(); out = ctypes.create_string_buffer(len(b) + len(b) // 8 + 65536)
    if not cabinet.CreateCompressor(5, None, ctypes.byref(c)): raise ctypes.WinError(ctypes.get_last_error())
    if size.value >= 1 << 20: cabinet.SetCompressorInformation(c, 1, ctypes.byref(size), 4)
    ok = cabinet.Compress(c, b, len(b), out, len(out), ctypes.byref(n)); e = ctypes.get_last_error(); cabinet.CloseCompressor(c)
    if not ok: raise ctypes.WinError(e)
    return out.raw[:n.value]
aes = P(); assert bcrypt.BCryptOpenAlgorithmProvider(ctypes.byref(aes), 'AES', None, 0) == 0      # (CBC, unless told otherwise)
def encrypt(b, key, name):      # AES-256-CBC, every block with a start of its own
    k, n = P(), ctypes.c_uint32(); start = ctypes.create_string_buffer(hashlib.sha256(name.encode()).digest()[:16], 16); out = ctypes.create_string_buffer(len(b) + 16)
    assert bcrypt.BCryptGenerateSymmetricKey(aes, ctypes.byref(k), None, 0, key, len(key), 0) == 0
    r = bcrypt.BCryptEncrypt(k, b, len(b), None, start, 16, out, len(out), ctypes.byref(n), 1); bcrypt.BCryptDestroyKey(k); assert r == 0, hex(r & 0xffffffff)
    return out.raw[:n.value]

if __name__ == '__main__':
    p = argparse.ArgumentParser(); p.add_argument('folder'); p.add_argument('game'); p.add_argument('out'); p.add_argument('--block', type=float, default=32); p.add_argument('--volume', type=int, default=2000000000); A = p.parse_args()      # GitHub takes files below 2 GiB
    ctypes.windll.kernel32.SetPriorityClass(P(-1), 0x4000); os.makedirs(A.out, exist_ok=True); key = key_of(A.game); size = int(A.block * (1 << 20)); lines = []; volume, at, out = 0, 0, None
    z = io.BytesIO()
    with zipfile.ZipFile(z, 'w') as f:
        for n in sorted(os.listdir(A.folder + '/launcher')): f.writestr(zipfile.ZipInfo(n, (2026, 1, 1, 0, 0, 0)), open(A.folder + '/launcher/' + n, 'rb').read())
    open(A.out + '/launcher.bin', 'wb').write(encrypt(z.getvalue(), key, 'launcher'))
    jobs = [(f, o, min(size, os.path.getsize(A.folder + '/' + f) - o)) for f in FILES for o in range(0, os.path.getsize(A.folder + '/' + f), size)]; threads = max(1, (os.cpu_count() or 2) - 4); room = threading.Semaphore(threads * 2)
    def work(j):
        with room, open(A.folder + '/' + j[0], 'rb') as x: x.seek(j[1]); return encrypt(compress(x.read(j[2])), key, '%s %d' % j[:2])
    with ThreadPoolExecutor(threads) as e:
        for i, (j, b) in enumerate(zip(jobs, e.map(work, jobs))):
            if out is None or at + len(b) > A.volume: volume, at = volume + 1, 0; out and out.close(); out = open(A.out + '/TAK-Remaster-textures-%d.bin' % volume, 'wb')
            out.write(b); lines.append('\t'.join(map(str, (*j, volume, at, len(b), hashlib.sha256(b).hexdigest())))); at += len(b)
            if i % 20 == 0: print('%d of %d blocks' % (i + 1, len(jobs)), flush=True)
    out.close(); text = '\n'.join(['key\t' + hashlib.sha256(key + b'check').hexdigest()] + lines) + '\n'; open(A.out + '/set.txt', 'w', newline='\n').write(text)
    print(volume, 'files,', sum(int(l.split('\t')[5]) for l in lines), 'bytes for', sum(j[2] for j in jobs))
