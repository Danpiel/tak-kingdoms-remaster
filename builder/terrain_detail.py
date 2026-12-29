"""terrain.det: how rough each terrain piece is (8x8 cells), to tell look-alikes with the same average colours apart.
usage: terrain_detail.py <terrain.idx> <terrain.det>; the records follow the order of the index: 64 bytes of each piece,
then 1024 bytes of each piece: average brightness of 32x32 cells, to choose among the pieces that are left."""
import sys, os, glob, struct, numpy as np, cv2
from where import G
from concurrent.futures import ThreadPoolExecutor
def detail(a):
    """a: piece of a picture, w x w x 3. Sum of |difference to the right and lower neighbour| of the 2x2 averaged brightness, x4."""
    w = a.shape[0]; y = a.astype('i4').sum(2); y = y.reshape(w // 2, 2, w // 2, 2).sum(axis=(1, 3)); n = w // 2      # 0..3060
    d = np.zeros((n, n), 'i4'); d[:, :-1] += np.abs(y[:, 1:] - y[:, :-1]); d[:-1] += np.abs(y[1:] - y[:-1]); c = n // 8
    return np.minimum(d.reshape(8, c, 8, c).sum(axis=(1, 3)) // (c * c * 6), 255).astype('u1')
def fine(a):
    c = a.shape[0] // 32; return (a.astype('i4').sum(2).reshape(32, c, 32, c).sum(axis=(1, 3)) // (3 * c * c)).astype('u1')
def sources():
    files = {}
    for f in sorted(glob.glob(G + '/*/terrain/*.jpg')): files.setdefault(int(os.path.splitext(os.path.basename(f))[0], 16), f)
    return files
if __name__ == '__main__':
    b = open(sys.argv[1], 'rb').read(); need = {}; files = sources(); out = np.zeros((len(b) // 792, 64), 'u1'); cells = np.zeros((len(out), 1024), 'u1')
    for i in range(len(out)): need.setdefault(struct.unpack_from('<II', b, i * 792 + 784), []).append(i)
    names = {}
    for (n, xy), v in need.items(): names.setdefault(n, []).append((xy & 0xffff, xy >> 16, v))
    def go(n):
        a = cv2.imdecode(np.fromfile(files[n], 'u1'), 1); p = min(256, a.shape[1])
        for x, y, v in names[n]: out[v] = detail(a[y:y + p, x:x + p]).ravel(); cells[v] = fine(a[y:y + p, x:x + p]).ravel()
    with ThreadPoolExecutor(8) as e: list(e.map(go, names))
    open(sys.argv[2], 'wb').write(out.tobytes() + cells.tobytes()); print(len(out), 'pieces')
