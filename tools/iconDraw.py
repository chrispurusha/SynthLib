# The parts every application icon is drawn from: a dark tile, shapes given as masks, and a PNG writer. A product's own
# icon/make_icon.py imports it and draws; app-icon puts the PNG in the bundle. Needs a Python that has numpy.
import numpy as np, struct, zlib

S = 2048    # twice the size written, for the edges
y, x = np.mgrid[0:S, 0:S].astype(np.float32) / S
img = np.zeros((S, S, 4), np.float32)

def rounded(cx, cy, w, h, r):
    dx = np.maximum(np.abs(x - cx) - w / 2 + r, 0)
    dy = np.maximum(np.abs(y - cy) - h / 2 + r, 0)
    return np.hypot(dx, dy) <= r

def circle(cx, cy, r):
    return np.hypot(x - cx, y - cy) <= r

def triangle(a, b, c):
    def side(p, q):
        return (q[0] - p[0]) * (y - p[1]) - (q[1] - p[1]) * (x - p[0])
    s = [side(a, b), side(b, c), side(c, a)]
    return ((s[0] >= 0) & (s[1] >= 0) & (s[2] >= 0)) | ((s[0] <= 0) & (s[1] <= 0) & (s[2] <= 0))

def paint(mask, colour, amount=1.0):
    img[mask, :3] = img[mask, :3] * (1 - amount) + np.array(colour, np.float32) * amount
    img[mask, 3] = 1.0

def tile(colour=(.12, .12, .14)):
    m = rounded(.5, .5, .82, .82, .18)
    paint(m, colour)
    img[m, :3] += ((.5 - y[m]) * .12)[:, None]
    return m

def write(path):
    a = img.reshape(S // 2, 2, S // 2, 2, 4)
    alpha = a[..., 3:].mean((1, 3))
    colour = (a[..., :3] * a[..., 3:]).mean((1, 3)) / np.maximum(alpha, 1e-6)
    b = (np.clip(np.concatenate([colour, alpha], 2), 0, 1) * 255 + .5).astype(np.uint8)
    raw = b''.join(b'\0' + r.tobytes() for r in b)
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', S // 2, S // 2, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))
