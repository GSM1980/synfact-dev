"""The sequencer probe's code in Unicorn, over the stock OS 1.42 MAIN.

Builds main.c and trace.s at a fixed address (with a shorter RAM hash and gap
scan, so that it runs in seconds) and checks: the trace sites go in and out
over stock bytes; two stubs log their call and run the instructions they cover
(registers and stack as stock); a snapshot pair reports a real change and not
a change that happened between A and its second copy; the scan lists a
non-blank window; the hold-up stub writes its chunks after the stock image and
READ counts what landed.

    python tools/probes/seq-probe-st/test_probe_emu.py --stock <Syntakt OS 1.42 .syx>

$SGDK_BIN must hold SGDK 2.11's m68k toolchain (docs/SYNTAKT-BUILD.md).
"""
import argparse
import os
import pathlib
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[3]
HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT))
from elekloader import syx  # noqa: E402
from elekloader.devices.syntakt import DEVICE  # noqa: E402
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE  # noqa: E402
from unicorn.m68k_const import *  # noqa: E402,F403

LOAD = 0x47700000
RETURN = 0x47f00000
STACK = 0x47e00000
API = 0x47d00000
TEST_RAM_LAST = 0x40400000
TEST_GAP_END = 0x03600000


def build(sgdk, work):
    tool = lambda n: str(pathlib.Path(sgdk) / (n + ('.exe' if os.name == 'nt' else '')))
    env = dict(os.environ, GCC_EXEC_PREFIX=str(sgdk).rstrip('/\\') + '/', PATH=str(sgdk) + os.pathsep + os.environ['PATH'])
    run = lambda a: subprocess.run([str(x) for x in a], check=True, env=env, capture_output=True, text=True).stdout
    flags = DEVICE.toolchain['cflags'] + ['-fno-jump-tables', '-fkeep-static-functions', '-I', ROOT / 'elekloader/sdk/include',
                                         '-DRAM_LAST=0x%xu' % TEST_RAM_LAST, '-DGAP_END=0x%xu' % TEST_GAP_END]
    run([tool('gcc')] + flags + ['-c', HERE / 'main.c', '-o', work / 'main.o'])
    run([tool('gcc')] + DEVICE.toolchain['asflags'] + ['-c', HERE / 'trace.s', '-o', work / 'trace.o'])
    (work / 'probe.ld').write_text('SECTIONS { .image 0x%x : { *(.text*) *(.rodata*) *(.data*) . = ALIGN(4); '
                                   '*(.bss*) *(COMMON) . = ALIGN(16); } /DISCARD/ : { *(.comment) } }\n' % LOAD)
    run([tool('ld'), '--no-warn-rwx-segments', '-T', work / 'probe.ld', '-o', work / 'probe.elf', work / 'main.o', work / 'trace.o'])
    run([tool('objcopy'), '-O', 'binary', '-j', '.image', work / 'probe.elf', work / 'probe.bin'])
    undefined = [s for s in run([tool('nm'), '-u', work / 'probe.elf']).split() if s != 'U']
    assert undefined == [], undefined
    symbols = {}
    for line in run([tool('nm'), work / 'probe.elf']).splitlines():
        parts = line.split()
        if len(parts) == 3:
            symbols[parts[2]] = int(parts[0], 16)
    return (work / 'probe.bin').read_bytes(), symbols


class Probe:
    def __init__(self, main, image, symbols):
        self.s = symbols
        self.u = u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        u.reg_write(UC_M68K_REG_SR, 0x2000)          # supervisor, as MAIN runs
        u.mem_map(0x40000000, 0x08000000)
        u.mem_map(0xfc070000, 0x1000)
        u.mem_write(0x40000400, main)
        u.mem_write(LOAD, image)
        self.main = main
        self.disk = {}
        self.reads = 0
        self.chunks = []
        self.timer = 1000
        # The cache instructions (cpushl, movec CACR) are not modelled: the code
        # writer is done here, the sync is a no-op.
        self.hooks = {API + 0x100: self.card_read, API + 0x104: self.card_sectors, 0x400bce58: self.chunk,
                      symbols['seq_probe_code16']: self.code16, symbols['seq_probe_sync']: lambda: self.ret(0)}
        u.hook_add(UC_HOOK_CODE, self.code, begin=API, end=API + 0x200)
        for at in (0x400bce58, symbols['seq_probe_code16'], symbols['seq_probe_sync']):
            u.hook_add(UC_HOOK_CODE, self.code, begin=at, end=at)
        self.code_writes = 0
        self.api()

    def w32(self, at, v): self.u.mem_write(at, struct.pack('>I', v & 0xffffffff))
    def r32(self, at): return struct.unpack('>I', bytes(self.u.mem_read(at, 4)))[0]
    def r16(self, at): return struct.unpack('>H', bytes(self.u.mem_read(at, 2)))[0]
    def var(self, name, index=0): return self.r32(self.s[name] + 4 * index)

    def api(self):
        offset = 40                          # st_machine_ui_api.host (machines.h), API 6
        smz, ui, host, io = API, API + 0x10, API + 0x80, API + 0xc0
        self.w32(smz, 1); self.w32(smz + 4, ui)
        self.w32(ui, 6); self.w32(ui + offset, host)
        self.w32(host, 12); self.w32(host + 4, io)
        self.w32(io, API + 0x100); self.w32(io + 4, 0); self.w32(io + 8, API + 0x104)
        self.u.mem_write(API + 0x100, b'\x4e\x75\x4e\x75\x4e\x75')
        assert self.call('probe_initialize', smz) == 0

    def ret(self, value):
        sp = self.u.reg_read(UC_M68K_REG_A7)
        self.u.reg_write(UC_M68K_REG_D0, value)
        self.u.reg_write(UC_M68K_REG_A7, sp + 4)
        self.u.reg_write(UC_M68K_REG_PC, self.r32(sp))

    def code(self, u, at, size, user):
        if at in self.hooks:
            self.hooks[at]()

    def code16(self):
        sp = self.u.reg_read(UC_M68K_REG_A7)
        self.u.mem_write(self.r32(sp + 4), struct.pack('>H', self.r32(sp + 8) & 0xffff))
        self.code_writes += 1
        self.ret(0)

    def card_sectors(self):
        self.ret(0x100000)

    def card_read(self, *_):
        sp = self.u.reg_read(UC_M68K_REG_A7)
        lba, n, to = self.r32(sp + 4), self.r32(sp + 8), self.r32(sp + 12)
        data = bytearray(n)
        for off in range(0, n, 512):
            data[off:off + 512] = self.disk.get(lba + off // 512, bytes(512))
        self.u.mem_write(to, bytes(data))
        self.reads += 1
        self.ret(0)

    def chunk(self):
        sp = self.u.reg_read(UC_M68K_REG_A7)
        lba, src = self.r32(sp + 4), self.r32(sp + 8)
        self.chunks.append((lba, bytes(self.u.mem_read(src, 0x8000))))
        self.ret(0)

    def tick_timer(self):
        self.timer += 777
        self.w32(0xfc07000c, self.timer)

    def call(self, name, *args):
        sp = STACK - 4 * len(args) - 4
        for i, a in enumerate(args):
            self.w32(sp + 4 + 4 * i, a)
        self.w32(sp, RETURN)
        self.u.reg_write(UC_M68K_REG_A7, sp)
        self.u.emu_start(self.s[name] if isinstance(name, str) else name, RETURN)
        return self.u.reg_read(UC_M68K_REG_D0)

    def tick(self):
        self.tick_timer()
        self.call('probe_tick', API + 0x180)

    def press(self, row_cursor):
        self.w32(self.s['cursor'], row_cursor)
        self.call('yes')


def site_test(p, at, back, frame_args, expect_sp_delta, check):
    """Enter the stock function at `at` through its trace stub; stop at `back`."""
    sp = STACK - 0x100
    p.w32(sp, 0x40123456)
    for i, a in enumerate(frame_args):
        p.w32(sp + 4 + 4 * i, a)
    regs = {UC_M68K_REG_D1: 0x11111111, UC_M68K_REG_D2: 0x22222222, UC_M68K_REG_D3: 0x33333333,
            UC_M68K_REG_D4: 0x44444444, UC_M68K_REG_D5: 0x55555555, UC_M68K_REG_D6: 0x66666666,
            UC_M68K_REG_A2: 0x4a2a2a2a, UC_M68K_REG_A3: 0x4a3a3a3a, UC_M68K_REG_A6: 0x4a6a6a6a}
    for r, v in regs.items():
        p.u.reg_write(r, v)
    p.u.reg_write(UC_M68K_REG_A7, sp)
    p.u.emu_start(at, back)
    assert p.u.reg_read(UC_M68K_REG_PC) == back
    new_sp = p.u.reg_read(UC_M68K_REG_A7)
    assert new_sp == sp - expect_sp_delta, (hex(new_sp), hex(sp))
    for r in (UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_A2, UC_M68K_REG_A3):
        assert p.u.reg_read(r) == regs[r]
    check(new_sp, regs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--stock', default=os.environ.get('SYNTAKT_STOCK'))
    ap.add_argument('--sgdk', default=os.environ.get('SGDK_BIN'))
    a = ap.parse_args()
    if not a.stock or not a.sgdk:
        print('SKIP: needs --stock and --sgdk (or $SYNTAKT_STOCK, $SGDK_BIN)')
        return 0
    # MAIN runs from 40000400 with its 8-byte section header in place.
    main_image = syx.Syx(pathlib.Path(a.stock).read_bytes()).section(3)
    assert syx.classify(main_image) == 'raw-header'
    with tempfile.TemporaryDirectory() as t:
        image, symbols = build(a.sgdk, pathlib.Path(t))
    p = Probe(main_image, image, symbols)
    stock = lambda at, n: main_image[at - 0x40000400:at - 0x40000400 + n]

    # trace sites: in over stock bytes, out back to stock bytes
    sites = [(0x40008220, 't0'), (0x400a7e1a, 't1'), (0x400171a0, 't2'), (0x400170ee, 't3'), (0x400bdc48, 't4')]
    p.call('trace_set', 1)
    assert p.var('trace_on') == 1 and p.var('trace_refused') == 0 and p.var('trace_installed') == 31
    for at, stub in sites:
        assert bytes(p.u.mem_read(at, 6)) == b'\x4e\xf9' + struct.pack('>I', symbols['seq_probe_' + stub]), hex(at)

    # LED setter: (manager, led 41, mode 2, palette 20); stops after lea/movem
    def led(sp, regs):
        assert [p.r32(sp + 4 * i) for i in range(4)] == [regs[UC_M68K_REG_D2], regs[UC_M68K_REG_D3],
                                                          regs[UC_M68K_REG_D4], regs[UC_M68K_REG_A2]]
        base = symbols['led_calls']
        assert p.r32(base + 41 * 4) == 1
        assert p.r32(symbols['led_mode'] + 41 * 4) == 2 and p.r32(symbols['led_pal'] + 41 * 4) == 20
        assert p.r32(symbols['led_from'] + 41 * 4) == 0x40123456
    site_test(p, 0x40008220, 0x40008228, [0x41000000, 41, 2, 20], 16, led)

    # job queue: clr.b d1; link a6,#-116
    def job(sp, regs):
        assert p.u.reg_read(UC_M68K_REG_D1) & 0xff == 0
        assert p.u.reg_read(UC_M68K_REG_A6) == sp + 116
        assert p.r32(sp + 116) == regs[UC_M68K_REG_A6]
        assert p.var('calls', 4) == 1 and p.r32(symbols['caller_at'] + 4 * 8 * 4) == 0x40123456
    site_test(p, 0x400bdc48, 0x400bdc4e, [0x41000000, 7], 4 + 116, job)
    # the mirror (no frame check beyond the stock prologue)
    def mirror(sp, regs):
        assert [p.r32(sp + 4 * i) for i in range(5)] == [regs[UC_M68K_REG_D2], regs[UC_M68K_REG_D3],
                                                          regs[UC_M68K_REG_D4], regs[UC_M68K_REG_D5],
                                                          regs[UC_M68K_REG_D6]]
        assert p.var('calls', 1) == 1 and p.var('ring_n') == 2
    site_test(p, 0x400a7e1a, 0x400a7e22, [0x41000000, 0x40a39b34, 0, 1, 0], 44, mirror)
    site_test(p, 0x400171a0, 0x400171a8, [0x41000000], 24, lambda sp, r: None)
    site_test(p, 0x400170ee, 0x400170f6, [0x41000000], 12, lambda sp, r: None)
    assert [p.var('calls', i) for i in range(5)] == [1, 1, 1, 1, 1]
    assert p.var('ring_n') == 4
    p.call('trace_set', 0)
    assert p.var('trace_on') == 0
    for at, _ in sites:
        assert bytes(p.u.mem_read(at, 8)) == stock(at, 8), hex(at)

    # a site another mod took (LFO3's jmp over the lane total) is skipped, not refused
    foreign = b'\x4e\xf9\x46\x01\x23\x40\x48\xd7'
    p.u.mem_write(0x400171a0, foreign)
    p.call('trace_set', 1)
    assert p.var('trace_on') == 1 and p.var('trace_refused') == 1 << 2
    assert bytes(p.u.mem_read(0x400171a0, 8)) == foreign
    for at, stub in sites:
        if at != 0x400171a0:
            assert bytes(p.u.mem_read(at, 2)) == b'\x4e\xf9', hex(at)
    p.call('trace_set', 0)
    assert bytes(p.u.mem_read(0x400171a0, 8)) == foreign
    for at, _ in sites:
        if at != 0x400171a0:
            assert bytes(p.u.mem_read(at, 8)) == stock(at, 8), hex(at)
    p.u.mem_write(0x400171a0, stock(0x400171a0, 8))

    # snapshots
    pattern = 0x40a39b34 + 3 * 0x2138c
    p.w32(0x43bd8430, pattern)
    p.press(0)
    assert p.var('snap_state') == 1 and p.var('regions') == 3
    while p.var('snap_state') == 1:
        p.tick()
    assert p.var('snap_state') == 2
    p.w32(0x43bd8100, 0x12345678)            # changes by itself: between A and A2
    p.w32(0x40300000, 0x12345678)
    for _ in range(200):
        if p.var('snap_state') == 4:
            break
        p.tick()
    assert p.var('snap_state') == 4
    p.w32(0x43bd8100, 0x87654321)            # still changing: hidden
    p.w32(0x40300000, 0x87654321)
    p.w32(pattern + 0x21376, 0x00000700)     # a real change in the pattern
    p.w32(0x444d9000, 0xdeadbeef)            # and in the UI globals
    p.w32(0x40310000, 0xcafef00d)            # and in a hashed block
    rows_before = p.var('runs')
    p.press(1)
    while p.var('snap_state') == 5:
        p.tick()
    assert p.var('snap_state') == 6
    runs = [(p.var('run_at', i), p.var('run_len', i), p.var('run_old', i), p.var('run_new', i))
            for i in range(p.var('runs'))]
    at = [r[0] for r in runs]
    assert pattern + 0x21378 in at or pattern + 0x21377 in at, [hex(x) for x in at]
    assert 0x444d9000 in at and not any(0x43bd8100 <= x < 0x43bd8104 for x in at), [hex(x) for x in at]
    blocks = [p.var('coarse_at', i) for i in range(p.var('coarses'))]
    assert 0x40310000 in blocks and 0x40300000 not in blocks, [hex(x) for x in blocks]
    del rows_before

    # gap scan (shortened): one non-blank chunk at 03500010
    sector = bytearray(512)
    sector[0x10:0x14] = b'ABCD'
    p.disk[0x03500000 >> 9] = bytes(sector)
    rows = p.call('rows')
    scan_row = None
    for r in range(rows):
        kind = p.call('row_kind', r, STACK - 0x400)
        if kind == 14:                       # R_SCAN
            scan_row = r
    assert scan_row is not None
    p.press(scan_row)
    for _ in range(100):
        if not p.var('scan_on'):
            break
        p.tick()
    assert p.var('scan_done') == 1 and p.var('used_count') == 1
    assert p.var('used_at') == 0x03500010 and p.var('used_word') == 0x41424344

    # hold-up: arm over a blank area, run the stub, land 50 chunks and a header
    p.call('hold_arm', 1)
    assert p.var('hold_armed') == 1, p.var('hold_refused')
    assert bytes(p.u.mem_read(0x400bd3fa, 6)) == b'\x4e\xf9' + struct.pack('>I', symbols['seq_probe_holdup_stub'])
    sp = STACK - 0x100
    p.u.reg_write(UC_M68K_REG_A7, sp)
    p.u.reg_write(UC_M68K_REG_D2, 0x22222222)
    p.u.emu_start(0x400bd3fa, 0x400bd400)
    assert p.u.reg_read(UC_M68K_REG_D1) == 0xf0f0f0f0 and p.u.reg_read(UC_M68K_REG_A7) == sp
    assert p.u.reg_read(UC_M68K_REG_D2) == 0x22222222
    assert len(p.chunks) == 128
    for i, (lba, data) in enumerate(p.chunks):
        assert lba == (0x0f000000 >> 9) + 64 * i
        assert struct.unpack('>III', data[:12]) == (0x53514855, p.var('hold_run'), i)
    for i, (lba, data) in enumerate(p.chunks[:50]):
        for s in range(64):
            p.disk[lba + s] = data[512 * s:512 * s + 512]
    lba, data = p.chunks[50]
    p.disk[lba] = data[:512]
    p.call('hold_check')
    assert p.var('hold_read') == 1 and p.var('hold_n') == 51 and p.var('hold_last_ok') == 0
    p.disk[lba + 1] = data[512:1024]
    for s in range(64):
        p.disk[lba + s] = data[512 * s:512 * s + 512]
    p.call('hold_check')
    assert p.var('hold_n') == 51 and p.var('hold_last_ok') == 1
    p.call('hold_arm', 0)
    assert bytes(p.u.mem_read(0x400bd3fa, 6)) == stock(0x400bd3fa, 6)
    # a non-blank foreign sector refuses arming
    p.disk[(0x0f000000 >> 9) + 64 * 3] = b'\x01' * 512
    p.call('hold_arm', 1)
    assert p.var('hold_armed') == 0 and p.var('hold_refused') == 2
    print('PASS: seq probe trace sites, stubs, snapshots, gap scan, hold-up writer and reader')
    return 0


if __name__ == '__main__':
    sys.exit(main())
