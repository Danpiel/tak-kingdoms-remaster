"""bc7(picture, h x w x 4): BC7 blocks, made in several processes, because etcpak holds Python's lock while it works. Call it from a pool of WORKERS threads."""
import os, threading
import etcpak
WORKERS = max(2, min(12, (os.cpu_count() or 4) - 3)); _pool = None; _lock = threading.Lock()
def work(b, w, h): return etcpak.compress_bc7(b, w, h, None)
def bc7(q):
    global _pool
    b = q.tobytes(); h, w = q.shape[:2]
    if len(b) < 60000: return work(b, w, h)      # not worth the way
    with _lock:
        if _pool is None: from concurrent.futures import ProcessPoolExecutor; _pool = ProcessPoolExecutor(WORKERS)
    return _pool.submit(work, b, w, h).result()
