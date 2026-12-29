"""Compare the linked analog control fragments with OS 1.42 in Unicorn.

Usage: test_st_analog_control_emu.py STOCK_SYX CORE_BUILD
"""
import random
import struct
import sys
from pathlib import Path

from unicorn.m68k_const import (
    UC_M68K_REG_A0, UC_M68K_REG_A1, UC_M68K_REG_A2, UC_M68K_REG_A3,
    UC_M68K_REG_A4, UC_M68K_REG_A5, UC_M68K_REG_A6, UC_M68K_REG_A7,
    UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_D2, UC_M68K_REG_D3,
    UC_M68K_REG_D4, UC_M68K_REG_D5, UC_M68K_REG_D6, UC_M68K_REG_D7,
    UC_M68K_REG_PC, UC_M68K_REG_SR,
)

from test_st_safe_boot_emu import BASE, Core, SP

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from elekloader import formats

FRAME, ROW, THRESHOLDS = 0x80003160, 0x80003000, 0x80002000
DRUM_MAP = (0x401E6008, 0x401E5FE0, 0x401E5FB8)
SRAM = 0x80000000
REGISTERS = (
    UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_D2, UC_M68K_REG_D3,
    UC_M68K_REG_D4, UC_M68K_REG_D5, UC_M68K_REG_D6, UC_M68K_REG_D7,
    UC_M68K_REG_A0, UC_M68K_REG_A1, UC_M68K_REG_A2, UC_M68K_REG_A3,
    UC_M68K_REG_A4, UC_M68K_REG_A5, UC_M68K_REG_A6,
)
SWITCH_LIVE = (
    UC_M68K_REG_D1, UC_M68K_REG_D4, UC_M68K_REG_D5, UC_M68K_REG_D6,
    UC_M68K_REG_D7, UC_M68K_REG_A2, UC_M68K_REG_A3, UC_M68K_REG_A4,
    UC_M68K_REG_A5, UC_M68K_REG_A6, UC_M68K_REG_A7,
)
CALIBRATION_LIVE = (
    UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_A0, UC_M68K_REG_A1,
    UC_M68K_REG_A2, UC_M68K_REG_A7,
)
RAMP_LIVE = (
    UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_D2, UC_M68K_REG_D3,
    UC_M68K_REG_D4, UC_M68K_REG_A0, UC_M68K_REG_A1, UC_M68K_REG_A4,
    UC_M68K_REG_A7,
)


def compare(pair, start, end, live, regs, writes, seed, label):
    results = []
    for version, core in zip(('stock', 'compact'), pair):
        u = core.u
        u.reg_write(UC_M68K_REG_SR, 0x2500)
        u.reg_write(UC_M68K_REG_A7, SP)
        for reg, value in zip(REGISTERS, seed):
            u.reg_write(reg, value)
        for reg, value in regs.items():
            u.reg_write(reg, value)
        for address, data in writes:
            u.mem_write(address, data)
        u.emu_start(start, end, count=1000)
        assert u.reg_read(UC_M68K_REG_PC) == end, (version, label, hex(u.reg_read(UC_M68K_REG_PC)))
        results.append((
            tuple(u.reg_read(reg) for reg in live),
            bytes(u.mem_read(SRAM, 0x10000)),
            bytes(u.mem_read(SP, 96)),
        ))
    assert results[0][0] == results[1][0], (label, 'live registers', results[0][0], results[1][0])
    for left, right, base in zip(results[0][1:], results[1][1:], (SRAM, SP)):
        if left != right:
            delta = [(hex(base + i), a, b) for i, (a, b) in enumerate(zip(left, right)) if a != b]
            raise AssertionError((label, 'memory', delta[:12]))


def verify(stock_file, build):
    stock, device, release = formats.load(stock_file)
    assert (device.key, release.version) == ('syntakt', '1.42')
    pair = Core(build), Core(build)
    begin, end = 0x4009F150, 0x4009F98E
    pair[0].u.mem_write(begin, stock.section(3)[begin - BASE:end - BASE])
    for site in (0x4009F19A, 0x4009F240, 0x4009F93E):
        assert pair[0].u.mem_read(site, 8) != pair[1].u.mem_read(site, 8), (hex(site), 'missing compact path')
    for core in pair:
        core.u.mem_map(SRAM, 0x10000)
    rng = random.Random(142)
    extremes = (0, 1, -1, 0x7fffffff, -0x80000000, 0x10000, -0x10000)
    for voice, table in enumerate((*DRUM_MAP, DRUM_MAP[0])):
        for mode in range(256):
            seed = [rng.getrandbits(32) for _ in REGISTERS]
            frame = rng.randbytes(1000)
            regs = {UC_M68K_REG_A2: FRAME, UC_M68K_REG_A3: table,
                    UC_M68K_REG_A6: ROW, UC_M68K_REG_D4: voice}
            writes = [(FRAME, frame), (ROW + 14, bytes([mode])), (SP, rng.randbytes(96))]
            compare(pair, 0x4009F240, 0x4009F4FA, SWITCH_LIVE, regs, writes,
                    seed, ('waveform', voice, mode))

    for case in range(1024):
        seed = [rng.getrandbits(32) for _ in REGISTERS]
        # Include unordered, repeated, negative and equal boundary values.
        values = [rng.choice(extremes) if case % 2 else rng.randrange(-128, 128)
                  for _ in range(10)]
        target = rng.choice(values + list(extremes))
        regs = {UC_M68K_REG_D1: 0, UC_M68K_REG_A0: THRESHOLDS, UC_M68K_REG_A1: THRESHOLDS + 40}
        writes = [(THRESHOLDS, struct.pack('>10i', *values)),
                  (SP, rng.randbytes(28) + struct.pack('>i', target) + rng.randbytes(64))]
        compare(pair, 0x4009F19A, 0x4009F1AE, CALIBRATION_LIVE, regs, writes,
                seed, ('calibration', values, target))

    for voice in range(3):
        for case in range(256):
            seed = [rng.getrandbits(32) for _ in REGISTERS]
            step, initial = (rng.choice(extremes) & 0xffffffff, rng.choice(extremes) & 0xffffffff)
            if case % 2:
                step, initial = rng.getrandbits(32), rng.getrandbits(32)
            regs = {UC_M68K_REG_D0: step, UC_M68K_REG_D2: initial,
                    UC_M68K_REG_D4: 128 * voice}
            writes = [(0x80004240, rng.randbytes(416)), (SP, rng.randbytes(96))]
            compare(pair, 0x4009F93E, 0x4009F958, RAMP_LIVE, regs, writes,
                    seed, ('ramp', voice, step, initial))
    print('PASS: 1024 waveform, 1024 calibration and 768 ramp cases against OS 1.42')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    verify(*sys.argv[1:])
