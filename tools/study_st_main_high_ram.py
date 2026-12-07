# SPDX-License-Identifier: GPL-2.0-or-later
"""Check that no stock MAIN code writes the retired sample blob (<syntakt/high-ram.h>).

    python tools/study_st_main_high_ram.py [--stock OS.syx] [--out report.json]

Reads section 3 (the MAIN image, loaded at 40000400) of the stock Syntakt OS
1.42 file ($SYNTAKT_STOCK by default) and:

1. checks, instruction by instruction, the facts below: the blob's getter, the
   builder's single call site and the sender's two blob reads, and the 16-word
   ring that ends just below the blob;
2. checks that the core (mods/core-st/mod.json) replaces that call site and
   those reads, so that with the core no stock path reaches the blob;
3. walks the code (tools/study_st_audio_memory.py's tracer: entry points,
   pointer tables, prologues) and lists every absolute value the reached code
   names inside [4584f2c0,4784f2c0) or its uncached alias (+08000000). Each one
   must be a fact below or a known non-address immediate; anything else fails.

Static evidence only: a base register from outside the area, a computed
address or a peripheral DMA can still reach it. Nothing from the firmware is
written but addresses and counts.
"""
import argparse
import json
import os
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT)); sys.path.insert(0, str(ROOT / 'tools'))
from elekloader import syx  # noqa: E402
from elekloader.isa import coldfire as cf  # noqa: E402
import study_st_audio_memory as study  # noqa: E402

BASE = 0x40000400
AREA = (0x4584f2c0, 0x4784f2c0)
UNCACHED = 0x08000000
# (address, instruction bytes, what it shows)
FACTS = ((0x40082a48, '203c4d84f2c04e75', 'the blob getter returns 4d84f2c0'),
         (0x4008233c, '4eb940082a48', 'only the builder calls the getter ...'),
         (0x4008287a, '4ebafab8', '... and the builder has this one call site'),
         (0x40082fb6, '24394d84f2c1', 'sender: reads the blob length'),
         (0x40082fe0, '06804d84f2c5', 'sender: adds the blob base to the page offset'),
         (0x40003c90, '43f94d84f280', 'a 16-word ring at 4d84f280 ...'),
         (0x40003cc0, '720fc280', '... index & 15: it ends at 4d84f2c0, below the area'))
# The core's patches that keep every stock path away from the blob.
CORE_SITES = {0x4008287a: 'core_pool_blob', 0x40082fb6: 'core_pool_count', 0x40082fce: 'core_pool_map'}
# Values in the area that the reached code uses as data, not as addresses.
NOT_ADDRESSES = {0x46666666: 'a pushed Q31 coefficient, 0.55',
                 0x4e4f4d4f: "ASCII 'NOMO', stored as data",
                 0x4e560418: 'a Q31 coefficient, 0.612, a MAC operand',
                 0x4ead99ff: 'a compare immediate', 0x4f000000: 'the float 2^31, a pushed argument',
                 0x4f433150: "ASCII 'OC1P', stored as data", 0x4f433154: "ASCII 'OC1T', stored as data",
                 0x4f433250: "ASCII 'OC2P', stored as data", 0x4f433254: "ASCII 'OC2T', stored as data"}
# The blob's own addresses, named only by the facts above.
BLOB = {0x4d84f2c1: (0x40082fb6,), 0x4d84f2c5: (0x40082fe0,)}


def in_area(v):
    return AREA[0] <= v < AREA[1] or AREA[0] + UNCACHED <= v < AREA[1] + UNCACHED


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--stock', default=os.environ.get('SYNTAKT_STOCK'), help='stock Syntakt OS 1.42 .syx ($SYNTAKT_STOCK)')
    p.add_argument('--out', type=Path, help='write the report as JSON')
    a = p.parse_args()
    if not a.stock: p.error('give --stock or set $SYNTAKT_STOCK')
    img = syx.Syx.load(a.stock).section(3)
    report = {'image': [hex(BASE), hex(BASE + len(img))], 'area': [hex(x) for x in AREA],
              'facts': [], 'failed': [], 'core_sites': [], 'references': [], 'unexplained': []}
    for at, words, what in FACTS:
        got = img[at - BASE:at - BASE + len(words) // 2].hex()
        (report['facts'] if got == words else report['failed']).append('%08x %s %s' % (at, got, what))
    patches = {int(x['addr'], 16): x for x in json.loads((ROOT / 'mods/core-st/mod.json').read_text())['sites']
               if 'addr' in x}
    for at, target in CORE_SITES.items():
        ok = at in patches and patches[at].get('target') == target
        (report['core_sites'] if ok else report['failed']).append('%08x -> %s' % (at, target))
    study.SRAM_COPIES = ()
    study.BSS = (BASE + len(img), 0)
    seen, refs, _rejected = study.trace(study.Image(img), BASE + len(img))
    report['reached_instructions'] = len(seen)
    for value in sorted(v for v in refs if in_area(v)):
        pcs = sorted(refs[value])
        row = {'value': '%08x' % value, 'at': ['%08x' % x for x in pcs]}
        if value in NOT_ADDRESSES: row['why'] = NOT_ADDRESSES[value]
        elif value in BLOB and tuple(pcs) == BLOB[value]: row['why'] = 'the sender, replaced by the core'
        else: report['unexplained'].append(row)
        report['references'].append(row)
    # The getter is a move #imm, which the tracer lists only when reached.
    getter = struct.unpack_from('>I', img, 0x40082a4a - BASE)[0]
    report['getter_returns'] = '%08x' % getter
    report['free_of_stock_writes'] = not report['failed'] and not report['unexplained']
    text = json.dumps(report, indent=2)
    if a.out: a.out.write_text(text + '\n')
    print(text)
    sys.exit(0 if report['free_of_stock_writes'] else 1)


if __name__ == '__main__':
    main()
