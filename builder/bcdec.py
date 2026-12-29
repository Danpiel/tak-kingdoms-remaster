"""BC1 / BC3 blocks to RGBA with numpy (etcpak's own decoder does not work on this Python)."""
import numpy as np
def _colour(b, four):
    c = np.stack([b[:, 0].astype('i4') | b[:, 1].astype('i4') << 8, b[:, 2].astype('i4') | b[:, 3].astype('i4') << 8], 1)
    e = np.stack([(c >> 11 & 31) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31], 2); p = np.zeros((len(b), 4, 4), 'i4'); p[:, :2, :3] = e; p[:, :, 3] = 255
    m = (c[:, 0] > c[:, 1]) | four; p[:, 2, :3] = np.where(m[:, None], (2 * e[:, 0] + e[:, 1]) // 3, (e[:, 0] + e[:, 1]) // 2); p[:, 3, :3] = np.where(m[:, None], (e[:, 0] + 2 * e[:, 1]) // 3, 0); p[:, 3, 3] = np.where(m, 255, 0)
    i = b[:, 4:8].copy().view('<u4')[:, 0]; k = (i[:, None] >> (2 * np.arange(16, dtype='u4'))) & 3
    return p[np.arange(len(b))[:, None], k].astype('u1')
def _image(px, w, h):
    W, H = (w + 3) // 4, (h + 3) // 4; return px.reshape(H, W, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(H * 4, W * 4, 4)[:h, :w]
def bc1(d, w, h): return _image(_colour(np.frombuffer(d, 'u1').reshape(-1, 8), False), w, h)
def bc3(d, w, h):
    b = np.frombuffer(d, 'u1').reshape(-1, 16); px = _colour(b[:, 8:], True); a0, a1 = b[:, 0].astype('i4'), b[:, 1].astype('i4'); t = np.zeros((len(b), 8), 'i4'); t[:, 0] = a0; t[:, 1] = a1; m = a0 > a1
    for i in range(1, 7): t[:, i + 1] = np.where(m, ((7 - i) * a0 + i * a1) // 7, ((5 - i) * a0 + i * a1) // 5 if i < 5 else (0 if i == 5 else 255))
    z = np.zeros((len(b), 8), 'u1'); z[:, :6] = b[:, 2:8]; i = z.view('<u8')[:, 0]; k = ((i[:, None] >> (3 * np.arange(16, dtype='u8'))) & 7).astype('i4'); px[:, :, 3] = t[np.arange(len(b))[:, None], k]
    return _image(px, w, h)
