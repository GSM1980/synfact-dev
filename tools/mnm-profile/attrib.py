"""Attribute per-block I/D misses and instructions of a kept trace to bank symbols."""
import os, sys, re, subprocess
from pathlib import Path


def sgdk_bin():
    """$SGDK_BIN as a Windows or POSIX path (Git Bash's /c/... too)."""
    raw = os.environ['SGDK_BIN']
    if len(raw) > 2 and raw[0] == '/' and raw[2] == '/':
        raw = raw[1].upper() + ':' + raw[2:]
    return Path(raw)
from collections import Counter
from pathlib import Path
sys.path.insert(0, 'tools/stock-profile')
import audio_cache_replay as c
from array import array
trace, elf = Path(sys.argv[1]), Path(sys.argv[2])
nm = subprocess.check_output([str(sgdk_bin() / 'nm.exe'), '-S', '-n', elf], text=True)
syms = []
for l in nm.splitlines():
    p = l.split()
    if len(p) == 4: syms.append((int(p[0], 16), int(p[1], 16), p[3]))
def name(a):
    for s, n, nm_ in syms:
        if s <= a < s + max(n, 16): return nm_
    return 'stock' if a < 0x40400000 else f'{a>>16:04x}xxxx'
blocks = c.blocks(trace)
hist = (Counter(), Counter())
c.replay(blocks[:4], histograms=None)
counts = c.replay(blocks[4:], warm=blocks[:4], histograms=hist)
nb = len(counts)
for k, h in (('I', hist[0]), ('D', hist[1])):
    agg = Counter()
    for a, n in h.items(): agg[name(a)] += n
    print(k, 'misses/block total', round(sum(agg.values()) / nb))
    for s, n in agg.most_common(18): print(f'   {s:<32} {n / nb:8.1f}')
words = array('I'); words.frombytes(trace.read_bytes())
ins = Counter(); cur = None
for w in words:
    if w >> 28 == 4: ins[w & 0x07fffff0] += 1
agg = Counter()
for a, n in ins.items(): agg[name(0x40000000 | a)] += n
nbt = len(blocks)
print('instructions/block by symbol')
for s, n in agg.most_common(25): print(f'   {s:<32} {n / nbt:9.1f}')
