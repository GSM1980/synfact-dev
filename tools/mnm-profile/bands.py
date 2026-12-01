"""bands.py A.wav B.wav: per channel, PCM identity or level / error / band differences (dB).
Pure Python (no numpy): Hann windows of 1024, one every 4096 samples."""
import sys, wave, cmath, math
from array import array


def read(p):
    with wave.open(p) as f:
        a = array('h'); a.frombytes(f.readframes(f.getnframes())); return a


def fft(z):
    n = len(z)
    if n == 1: return z
    e, o = fft(z[0::2]), fft(z[1::2])
    t = [cmath.exp(-2j * math.pi * k / n) * o[k] for k in range(n // 2)]
    return [e[k] + t[k] for k in range(n // 2)] + [e[k] - t[k] for k in range(n // 2)]


EDGES = [0, 250, 1000, 4000, 8000, 12000, 16000, 24001]
W = [0.5 - 0.5 * math.cos(2 * math.pi * i / 1024) for i in range(1024)]


def spectrum(v):
    acc = [0.0] * 513
    for s in range(4096, len(v) - 1024, 4096):
        z = fft([complex(v[s + i] * W[i]) for i in range(1024)])
        for k in range(513): acc[k] += abs(z[k]) ** 2
    out = [0.0] * (len(EDGES) - 1)
    for k in range(513):
        f = k * 48000 / 1024
        for j in range(len(EDGES) - 1):
            if EDGES[j] <= f < EDGES[j + 1]: out[j] += acc[k]
    return out


a, b = read(sys.argv[1]), read(sys.argv[2])
n = min(len(a), len(b)) // 8
for ch in range(8):
    x, y = a[ch::8][:n], b[ch::8][:n]
    if x == y: print(ch, 'same PCM'); continue
    px = sum(v * v for v in x); py = sum(v * v for v in y)
    if not px: print(ch, 'reference silent'); continue
    er = sum((p - q) ** 2 for p, q in zip(x, y))
    sx, sy = spectrum(x), spectrum(y)
    tot = sum(sx)
    bands = [round(10 * math.log10(q / p), 2) if p > tot * 1e-5 and q > 0 else None for p, q in zip(sx, sy)]
    print(ch, 'level', round(10 * math.log10(py / px), 2), 'dB  error', round(10 * math.log10(er / px), 1),
          'dB  bands', bands, flush=True)
