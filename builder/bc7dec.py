"""BC7 blocks to an RGBA array, by way of a DDS file in memory (Pillow decodes it)."""
import io, struct, numpy as np
from PIL import Image
def bc7(d, w, h):
    n = ((w + 3) // 4) * ((h + 3) // 4) * 16; assert len(d) >= n
    hd = b'DDS ' + struct.pack('<7I44x', 124, 0x81007, h, w, n, 0, 0) + struct.pack('<2I4s5I', 32, 4, b'DX10', 0, 0, 0, 0, 0) + struct.pack('<5I', 0x1000, 0, 0, 0, 0) + struct.pack('<5I', 98, 3, 0, 1, 0)
    return np.asarray(Image.open(io.BytesIO(hd + d[:n])).convert('RGBA'))
def stored(pack, key):
    """The largest level of a picture of <pack>.idx, <pack>.bin."""
    R = struct.Struct('<QQI6H')
    for r in R.iter_unpack(open(pack + '.idx', 'rb').read()):
        if r[0] == key: f = open(pack + '.bin', 'rb'); f.seek(r[1]); return bc7(f.read(r[2]), r[5], r[6]), r
