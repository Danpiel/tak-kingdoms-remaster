"""HPI v2 (Total Annihilation: Kingdoms) archive reader."""
import struct, zlib


def lz77(src, out_size):
    win = bytearray(4096)
    out = bytearray()
    wp = 1
    p = 0
    mask = 1
    tag = src[p]; p += 1
    while True:
        if mask & tag == 0:
            out.append(src[p]); win[wp] = src[p]
            wp = (wp + 1) & 0xFFF; p += 1
        else:
            v = src[p] | (src[p + 1] << 8); p += 2
            rp = v >> 4
            if rp == 0:
                return bytes(out)
            for _ in range((v & 0xF) + 2):
                c = win[rp]; out.append(c); win[wp] = c
                rp = (rp + 1) & 0xFFF; wp = (wp + 1) & 0xFFF
        mask <<= 1
        if mask & 0x100:
            mask = 1
            if p >= len(src):
                return bytes(out)
            tag = src[p]; p += 1


def unsqsh(b):
    """Decode one SQSH chunk; return (data, bytes consumed)."""
    if b[:4] != b'SQSH':
        raise ValueError('no SQSH marker: %r' % b[:8])
    _, _, method, enc, csize, dsize, _ = struct.unpack_from('<4sBBBIII', b, 0)
    d = bytearray(b[19:19 + csize])
    if enc:
        for x in range(len(d)):
            k = x & 0xFF
            d[x] = ((d[x] - k) & 0xFF) ^ k
    if method == 0:
        r = bytes(d)
    elif method == 1:
        r = lz77(d, dsize)
    elif method == 2:
        r = zlib.decompress(bytes(d))
    else:
        raise ValueError('method %d' % method)
    if len(r) != dsize:
        raise ValueError('size %d != %d' % (len(r), dsize))
    return r, 19 + csize


class Hpi:
    def __init__(self, path):
        self.path = path
        self.f = open(path, 'rb')
        h = self.f.read(32)
        marker, ver, dp, ds, np_, ns, self.data, self.last78 = struct.unpack('<4s7I', h)
        if marker != b'HAPI' or ver != 0x20000:
            raise ValueError('not HPI v2: %s' % path)
        self.dir = self._block(dp, ds)
        self.names = self._block(np_, ns)
        self.files = {}
        self._walk(0, '')

    def _block(self, pos, size):
        self.f.seek(pos)
        b = self.f.read(size)
        return unsqsh(b)[0] if b[:4] == b'SQSH' else b

    def _name(self, p):
        return self.names[p:self.names.index(b'\0', p)].decode('latin-1')

    def _walk(self, off, prefix):
        _, fsub, nsub, ffile, nfile = struct.unpack_from('<5I', self.dir, off)
        for i in range(nfile):
            n, start, dsize, csize, date, chk = struct.unpack_from('<6I', self.dir, ffile + i * 24)
            self.files[prefix + self._name(n)] = (start, dsize, csize, date, chk)
        for i in range(nsub):
            o = fsub + i * 20
            self._walk(o, prefix + self._name(struct.unpack_from('<I', self.dir, o)[0]) + '/')

    def read(self, name):
        start, dsize, csize, _, _ = self.files[name]
        self.f.seek(start)
        if csize == 0:
            return self.f.read(dsize)
        b = self.f.read(csize)
        out = bytearray(); p = 0
        while len(out) < dsize:
            r, used = unsqsh(b[p:])
            out += r; p += used
        return bytes(out)
