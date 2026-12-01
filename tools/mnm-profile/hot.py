"""hot.py TRACE ELF SYMBOL: instructions per block by 16-byte line inside SYMBOL, with disassembly"""
import os, sys, subprocess
from pathlib import Path


def sgdk_bin():
    """$SGDK_BIN as a Windows or POSIX path (Git Bash's /c/... too)."""
    raw = os.environ['SGDK_BIN']
    if len(raw) > 2 and raw[0] == '/' and raw[2] == '/':
        raw = raw[1].upper() + ':' + raw[2:]
    return Path(raw)
from array import array
from collections import Counter
trace, elf, sym = sys.argv[1:4]
nm = subprocess.check_output([str(sgdk_bin() / 'nm.exe'), '-S', elf], text=True)
lo = size = None
for l in nm.splitlines():
    p = l.split()
    if len(p) == 4 and p[3] == sym: lo, size = int(p[0], 16), int(p[1], 16)
words = array('I'); words.frombytes(open(trace, 'rb').read())
c = Counter(); blocks = 0
for w in words:
    if not w: blocks += 1
    elif w >> 28 == 4:
        a = 0x40000000 | (w & 0x07fffff0)
        if lo <= a < lo + size: c[a] += 1
for a in sorted(c): print(f'{a:08x} {c[a]/blocks:8.1f}')
