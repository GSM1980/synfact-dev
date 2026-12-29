"""mods/sram-code-st's AUDIO initializer in Unicorn: the three stock tables
moved, the code windows filled, and nothing else written.

A small bank image is made here: instructions that name the table, others that
only look like it, and two windows of invented code. The stock tables and the
stock sites are stand-ins, so no firmware is needed.

    python tests/test_st_sram_code.py [--cc m68k-elf-gcc]
"""
import argparse
import json
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from unicorn import Uc, UC_ARCH_M68K, UC_HOOK_CODE, UC_HOOK_MEM_WRITE, UC_MODE_BIG_ENDIAN  # noqa: E402
from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A7, UC_M68K_REG_PC, UC_M68K_REG_SR  # noqa: E402

MOD = ROOT / 'mods/sram-code-st'
BANK, STOP, STACK, TABLE = 0x4204f750, 0x46fffff0, 0x47fffff0, 0x8000a888
SITES = {0x400025fa: 0x41f9, 0x400026e4: 0x43f9, 0x40006116: 0x41f9,
         0x40006748: 0x41f9, 0x40007aae: 0x41f9, 0x4000915e: 0x41f9}
# SD VINTAGE's table and SY BITS': where, bytes, and the instructions that name them
VOICES = {'st_vintage_table': (0x8000a080, 2056, {0x40008372: (0x223c, 0x404), 0x40008392: (0x203c, 0)}),
          'st_bits_table': (0x8000d890, 4104, {0x40008e6c: (0x203c, 0), 0x40008e72: (0x2a3c, 0x804), 0x40008f7a: (0x203c, 0)})}


def build(cc, bank_words, windows):
    from elekloader.devices import syntakt
    w, pre = Path(tempfile.mkdtemp()), cc.removesuffix('.exe')[:-3]
    try:
        (w / 'bank.s').write_text('.section .first,"ax"\n' + ''.join('.short 0x%04x\n' % v for v in bank_words))
        body = ''.join('.long 0x%x,%d\n%s' % (at, len(d), ''.join('.byte %d\n' % b for b in d)) for at, d in windows)
        (w / 'win.s').write_text('.section .last,"a"\n.globl st_hot_windows\nst_hot_windows:\n' + body + '.long 0\n')
        for n in ('bank', 'win'):
            subprocess.run([pre + 'as', '-mcpu=54415', str(w / (n + '.s')), '-o', str(w / (n + '.o'))], check=True)
        subprocess.run([cc, *syntakt.DEVICE.toolchain['cflags'], '-fno-jump-tables', '-I', str(ROOT / 'elekloader/sdk/include'),
                        '-c', str(MOD / 'audio.c'), '-o', str(w / 'a.o')], check=True)
        (w / 'l.ld').write_text('SECTIONS { .image %#x : { *(.first) *(.text) *(.rodata*) *(.data*) BYTE(0) . = ALIGN(4); '
                                '*(.bss*) *(COMMON) . = ALIGN(16); *(.last) } /DISCARD/ : { *(.comment) } }\n' % BANK)
        subprocess.run([pre + 'ld', '-T', str(w / 'l.ld'), '-o', str(w / 'm.elf'), *(str(w / n) for n in ('bank.o', 'a.o', 'win.o'))], check=True)
        nm = subprocess.run([pre + 'nm', str(w / 'm.elf')], check=True, capture_output=True, text=True).stdout
        subprocess.run([pre + 'objcopy', '-O', 'binary', '-j', '.image', str(w / 'm.elf'), str(w / 'm.bin')], check=True)
        return (w / 'm.bin').read_bytes(), {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
    finally:
        shutil.rmtree(w)


def run(image, sym, tables, stock):
    u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
    u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
    for at, size in ((0x40000000, 0x100000), (0x42000000, 0x200000), (0x46f00000, 0x100000), (0x47f00000, 0x100000), (0x80000000, 0x10000)):
        u.mem_map(at, size)
    u.mem_write(0x80000000, b'\x5a' * 0x10000)
    for at, data in tables.items():
        u.mem_write(at, data)
    for at, words in stock.items():
        u.mem_write(at, words)
    u.mem_write(BANK, image)
    writes, flushed = [], set()
    u.hook_add(UC_HOOK_MEM_WRITE, lambda u, t, a, n, v, x: writes.append((a, n)))
    code = u.mem_read(BANK, len(image))
    for i in range(0, len(code) - 1, 2):                   # Unicorn has neither
        word = struct.unpack_from('>H', code, i)[0]
        if BANK + i < sym['sram_code_init'] or BANK + i >= sym['sram_code_init'] + 0x400:
            continue
        if word & 0xfff8 == 0xf4e8 or word == 0x4e7b:
            def skip(u, at, size, n):
                if n == 2:
                    reg = struct.unpack('>H', u.mem_read(at, 2))[0] & 7
                    from unicorn.m68k_const import UC_M68K_REG_A0
                    flushed.add(u.reg_read(UC_M68K_REG_A0 + reg) & ~15)
                else:
                    flushed.add('all')
                u.reg_write(UC_M68K_REG_PC, at + n)
            u.hook_add(UC_HOOK_CODE, skip, 2 if word != 0x4e7b else 4, BANK + i, BANK + i)
    u.mem_write(STACK, struct.pack('>I', STOP))
    u.mem_write(STOP, b'\x4e\x71')
    u.reg_write(UC_M68K_REG_SR, 0x2700)
    u.reg_write(UC_M68K_REG_A7, STACK)
    u.emu_start(sym['sram_code_init'], STOP, count=3000000)
    assert u.reg_read(UC_M68K_REG_PC) == STOP, 'the initializer did not return'
    return u, writes, flushed


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--cc', default=os.environ.get('M68K_GCC') or shutil.which('m68k-elf-gcc')
                   or (os.path.join(os.environ['SGDK_BIN'], 'gcc') if os.environ.get('SGDK_BIN') else None))
    a = p.parse_args()
    assert a.cc, 'an m68k GCC is needed (docs/SETUP.md)'
    rnd = random.Random(1)
    manifest = json.loads((MOD / 'mod.json').read_text())['smz_module']['audio']
    from elekloader.sdk.syntakt.smz import hot_windows
    declared = hot_windows(manifest['windows'])
    assert [(hex(w), n) for w, n in declared] == [('0x8000a080', 10248), ('0x800040b0', 2352), ('0x8000d890', 4104)]
    # the windows are the tables' own bytes and the free zone, no more
    vintage, bits = VOICES['st_vintage_table'], VOICES['st_bits_table']
    assert declared[0][0] == vintage[0] and vintage[0] + vintage[1] == TABLE and sum(declared[0]) == TABLE + 8192
    assert sum(declared[1]) == 0x800049e0 and declared[2] == bits[:2]
    high, low = TABLE >> 16, TABLE & 0xffff
    # lea table,a2 | move.l table,d2 | movea.l #table,a0 (a constant: kept) | its next word (kept) | data
    bank = [0x45f9, high, low, 0x4e71, 0x2439, high, low, 0x207c, high, low, 0x45f9, high, low + 4, 0x1234, high, low, 0x4e75, 0]
    # a window's own code may name it too, at an operand that crosses a cache line
    one = struct.pack('>7H', 0x4e71, 0x4e71, 0x4e71, 0x4e71, 0x4e71, 0x4e71, 0x4e71) + struct.pack('>HHH', 0x41f9, high, low) \
        + bytes(rnd.randrange(256) for _ in range(400))
    full = one + bytes(rnd.randrange(256) for _ in range(10248 - len(one)))
    table = bytes(rnd.randrange(256) for _ in range(8192))
    tables = {TABLE: table, **{at: bytes(rnd.randrange(256) for _ in range(size)) for at, size, _ in VOICES.values()}}
    last = bytes(rnd.randrange(1, 256) for _ in range(4104))
    stock = {at: struct.pack('>3H', op, high, low) for at, op in SITES.items()}
    for base, _, sites in VOICES.values():
        stock.update({at: struct.pack('>HI', op, base + more) for at, (op, more) in sites.items()})
    for windows in ([(0x8000a080, full), (0x800040b0, one), (0x8000d890, last)], [(0x800040b0, one)], []):
        image, sym = build(a.cc, bank, windows)
        u, writes, flushed = run(image, sym, tables, stock)
        new = sym['st_pitch_table']
        assert new % 16 == 0 and bytes(u.mem_read(new, 8192)) == table, 'the table moved with other words'
        for at, op in SITES.items():
            assert struct.unpack('>HI', u.mem_read(at, 6)) == (op, new), hex(at)
            assert {(at + 2) & ~15, (at + 4) & ~15} <= flushed, 'site %x: not flushed' % at
        for name, (base, size, sites) in VOICES.items():
            assert sym[name] % 16 == 0 and bytes(u.mem_read(sym[name], size)) == tables[base], name
            for at, (op, more) in sites.items():
                assert struct.unpack('>HI', u.mem_read(at, 6)) == (op, sym[name] + more), hex(at)
                assert {(at + 2) & ~15, (at + 4) & ~15} <= flushed, 'site %x: not flushed' % at
        assert struct.unpack('>I', u.mem_read(sym['st_voice_sites'], 4))[0] == 5
        want = list(bank)
        want[1:3] = want[5:7] = [new >> 16, new & 0xffff]
        assert list(struct.unpack('>%dH' % len(bank), u.mem_read(BANK, 2 * len(bank)))) == want
        moved = {}
        for at, data in windows:
            want = bytearray(data)
            if data is not last:
                struct.pack_into('>I', want, 16, new)
            assert bytes(u.mem_read(at, len(data))) == bytes(want), 'window %x' % at
            moved[at] = len(data)
        assert struct.unpack('>I', u.mem_read(sym['st_pitch_sites'], 4))[0] == 6 << 16 | 2 + sum(d is not last for _, d in windows)
        assert 'all' in flushed, 'the instruction cache keeps the old words'
        for at, n in writes:
            if at >= 0x80000000:
                assert any(w <= at and at + n <= w + size for w, size in moved.items()), 'wrote %x outside its windows' % at
    # another instruction at a stock site is left alone
    odd = dict(stock)
    odd[0x400026e4] = struct.pack('>3H', 0x4eb9, high, low)
    odd[0x40006748] = struct.pack('>3H', 0x41f9, high, low + 2)
    odd[0x40008392] = struct.pack('>HI', 0x203c, 0x8000a084)
    odd[0x40008e72] = struct.pack('>HI', 0x2a7c, 0x8000e094)
    u, _, _ = run(image, sym, tables, odd)
    assert all(bytes(u.mem_read(at, 6)) == odd[at] for at in (0x400026e4, 0x40006748, 0x40008392, 0x40008e72))
    assert struct.unpack('>I', u.mem_read(sym['st_pitch_sites'], 4))[0] == 4 << 16 | 2
    assert struct.unpack('>I', u.mem_read(sym['st_voice_sites'], 4))[0] == 3
    print('PASS: the three tables move with their readers and the windows take their code, nothing else')


if __name__ == '__main__':
    main()
