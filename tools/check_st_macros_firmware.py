"""Check macros-st's firmware assumptions against the stock Syntakt OS 1.42.

Runs the stock MAIN routines in Unicorn (pip install unicorn==2.1.4) after
the native boot step that builds the per-machine slot tables (400a5ec4):

  * for every stock machine type and Sound slot 1..70 whose engine ID
    (400a6464) has the LFO-destination flag 200h (400a66e2), the setter's
    slot 400a5cc2(id) is the slot itself, so macros-st reads the value the
    Sound setter (40013304) writes;
  * the distribution of the destinations' ranges (the parameter record's +8,
    as 400a6340 copies it), which is why macros-st looks each range up.

    python tools/check_st_macros_firmware.py --stock "$SYNTAKT_STOCK"

Nothing is written; the stock file is only read. Exit status 1 on a mismatch.
"""
import argparse
import collections
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from elekloader.syx import Syx  # noqa: E402

TABLE = 0x4022d83c      # 52-byte parameter records
LOAD = 0x40000400


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--stock', required=True)
    a = ap.parse_args()
    from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN
    from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A7, UC_M68K_REG_D0
    s = Syx.load(a.stock)
    if s.sha256 != 'ded3c59fdb909eb9e2c3307b30a486452c8fa6947b12c14e0ce35a187b7f37c1':
        sys.exit('not the official Syntakt OS 1.42 file')
    main_image = s.section(3)
    mu = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
    mu.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
    mu.mem_map(0x40000000, 0x08000000)
    mu.mem_write(LOAD, main_image)
    mu.mem_map(0x80000000, 0x10000)
    ret = 0x47ff0000
    mu.mem_write(ret, b'\x4e\x71' * 4)

    def call(fn, *args):
        sp = 0x47fe0000 - 4 * len(args) - 4
        mu.mem_write(sp, ret.to_bytes(4, 'big') + b''.join(x.to_bytes(4, 'big') for x in args))
        mu.reg_write(UC_M68K_REG_A7, sp)
        mu.emu_start(fn, ret, count=5000000)
        return mu.reg_read(UC_M68K_REG_D0) & 0xffffffff

    call(0x400a5ec4)
    pairs = mismatches = 0
    ranges = collections.Counter()
    for t in range(64):
        for slot in range(1, 71):
            pid = call(0x400a6464, slot, t)
            if not pid or not call(0x400a66e2, pid) & 0x200:
                continue
            pairs += 1
            if call(0x400a5cc2, pid) != slot:
                mismatches += 1
                print('MISMATCH type %d slot %d id %#x' % (t, slot, pid))
            o = TABLE + pid * 52 + 8 - LOAD
            lo, hi, _ = struct.unpack('>iii', main_image[o:o + 12])
            ranges['%#x..%#x' % (lo, hi)] += 1
    print('LFO-destination pairs: %d, setter slot mismatches: %d' % (pairs, mismatches))
    for r, n in ranges.most_common():
        print('  range %-16s %d' % (r, n))
    return 1 if mismatches or not pairs else 0


if __name__ == '__main__':
    sys.exit(main())
