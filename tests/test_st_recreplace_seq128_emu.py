"""recreplace-st with the 128-step tracks (seq128-st), in Unicorn over the stock OS 1.42.

Links both modules and the step service, as a bank does, and plays notes through
the UI loop's recorder call (400088c6): the REC REPLACE hook, the stock recorder,
seq128-st's site in it and its halves are the real code. The tracks' data is the
playing pattern itself. state-st's lane stores are test_st_seq128_emu.py's
doubles; the rest is doubled as test_st_recreplace_emu.py says. It does not run
the whole OS, POLY, the screen or sound.

    python tests/test_st_recreplace_seq128_emu.py --stock-main section_3_MAIN_OS.bin [--cc m68k-elf-gcc]

$SGDK_BIN as for test_st_seq128_emu.py.
"""
import argparse, os, shutil, struct, subprocess, sys, tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from unicorn.m68k_const import UC_M68K_REG_A0                # noqa: E402
import test_st_recreplace_emu as R                          # noqa: E402
import test_st_seq128_emu as Q                              # noqa: E402

P, S, SIZE = Q.P, Q.SHADOW, Q.SIZE
R.CODE, R.SEQ, R.DATA0, R.LOCKS = Q.LOAD, P, P, P + Q.LOCKS
PO = 0x472c0000                                             # the edited pattern's object


def build(cc, sgdk):
    w = Path(tempfile.mkdtemp())
    Q.build(sgdk, w)
    from elekloader.devices import syntakt
    pre = cc[:-3]
    run = lambda *a: subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True).stdout
    run(cc, *syntakt.DEVICE.toolchain['cflags'], '-Werror', '-fno-jump-tables', '-I', R.ROOT / 'elekloader/sdk/include',
        '-c', R.MOD / 'main.c', '-o', w / 'rr.o')
    run(pre + 'as', '-mcpu=54415', R.MOD / 'hook.s', '-o', w / 'rrh.o')
    objects = [w / (n + '.o') for n in ('rr', 'rrh', 'main', 'sites', 'steps', 'steps_s', 'state', 'data', 'data_s', 'events')]
    run(pre + 'ld', '--no-warn-rwx-segments', '-T', w / 'p.ld', '-o', w / 'b.elf', *objects)
    run(pre + 'objcopy', '-O', 'binary', '-j', '.image', w / 'b.elf', w / 'b.bin')
    sym = {l.split()[2]: int(l.split()[0], 16) for l in run(pre + 'nm', w / 'b.elf').splitlines() if len(l.split()) == 3}
    return (w / 'b.bin').read_bytes(), sym, R.build(cc)[2]


class Long(R.Unit):
    def __init__(self, main, mod, stored=1):
        super().__init__(main, mod, stored=stored)
        u = self.u
        self.track = 0
        for at, v in ((0x4016e9c8, R.APP), (0x40018458, R.VIEW), (0x40016056, PO), (0x40020172, 0)): self.ret(at, v)
        self.hook(0x4001ff74, lambda a: self.track)
        get = R.STUBS + 0x80
        u.mem_write(get, bytes.fromhex('203c') + (P + 0x21360).to_bytes(4, 'big') + b'\x4e\x75')   # move.l #header,d0
        self.w32(PO, PO + 0x100); self.w32(PO + 0x100 + 40, get)
        u.mem_write(P + 0x21379, b'\1')                       # lengths per track
        for k in range(128): u.mem_write(Q.REC(k), b'\0' * 64)
        for t in range(13): self.length(t, 64)
        self.call(self.sym['crc_init']); self.call(self.sym['table_clear'])
        self.call(self.sym['follow'])
        assert self.var('ui_in') == 1 and self.var('st_steps_pattern') == P
        self.tick()
        u.ctl_remove_cache(0x40000000, 0x40200000)

    def var(self, n): return self.r32(self.sym[n])
    def var8(self, n, i): return self.u.mem_read(self.sym[n] + i, 1)[0]

    def long(self, t, n):
        self.track = t
        assert self.call(self.sym['seq128_len_set'], 0, n) == 64 and self.var8('st_steps_len', t) == n
        for half in (0, 1):                                  # a half starts as a copy: make both empty
            self.load(t, half)
            for s in range(64): self.call(0x4002a06a, R.PATTERN + 0x70 * (t + 1), s, 0)
        self.load(t, 0)
        assert self.steps(t) == {}
        self.u.ctl_remove_cache(0x40000000, 0x40200000)

    def w16(self, at, v): self.u.mem_write(at, struct.pack('>H', v & 0xffff))
    def r8(self, at): return self.u.mem_read(at, 1)[0]

    def transport(self, master):
        """Playing from step 0 at 1x; master: M.LEN (1 = INF). The queues and the next-pattern source are answered here."""
        u = self.u
        self.w16(P + 0x21374, master); self.w16(P + 0x21376, 1); u.mem_write(P + 0x2137a, b'\2')
        for t in range(13): u.mem_write(P + R.TRACK * t + 972, b'\2'); self.w32(0x43bd83c8 + 4 * t, 1)
        for at, b, n in ((0x43bd83fc, 0, 13), (0x43bd8416, 0, 13), (R.NEXT, 0, 13), (0x43bd8409, 0, 13), (0x43bd8468, 2, 14),
                         (0x43bd84ac, 0, 2), (0x43bd84ae, 255, 13), (0x43bd84bb, 0, 13), (R.COUNTS, 0, 52), (0x43bd83c0, 0, 6),
                         (0x43bd8528, 0, 2), (0x43bd8476, 0, 1), (0x43bd8520, 0, 4), (0x43bd844c, 0, 4), (0x43bd8450, 255, 4),
                         (0x43bd8454, 0, 4), (0x43bd8458, 255, 4), (0x43bcc3ac, 0, 4)):
            u.mem_write(at, bytes([b]) * n)
        self.w32(0x43bd83bc, 1); self.w32(0x43bd8424, 0)
        for at in (0x40001c0e, 0x4011a686, 0x4011a80c, 0x40118cae, 0x4008ab08): self.ret(at, 0)
        for k in range(13): self.w32(0x444e3398 + 4 * k, P); self.w32(0x444e33cc + 4 * k, P); self.w32(0x444e3404 + 4 * k, P)
        get = R.STUBS + 0xa0; u.mem_write(get, b'\x4e\x75')               # the next pattern: this one
        u.hook_add(R.UC_HOOK_CODE, lambda uc, *_: uc.mem_write(uc.reg_read(UC_M68K_REG_A0), P.to_bytes(4, 'big') + b'\0' * 20), begin=get, end=get)
        self.w32(PO + 0x300, get); self.w32(PO + 0x304, get)
        for at in (0x43bd8534, 0x43bd8538): self.w32(at, PO + 0x300)

    def irq(self):
        """One sequencer tick: the step advance and the master length, 4008d082..4008d276."""
        for r, v in ((R.UC_M68K_REG_SR, 0x2000), (R.UC_M68K_REG_A7, R.STACK - 0x400), (R.UC_M68K_REG_A2, P)): self.u.reg_write(r, v)
        self.u.emu_start(0x4008d082, 0x4008d276, count=200000)
        assert self.u.reg_read(R.UC_M68K_REG_PC) == 0x4008d276

    def message(self, t):
        """The step the OS puts in a played note's message (4008dae6)."""
        self.call(0x4008dae6, self.r32(0x444e3400), t, PO + 0x400)
        return struct.unpack('b', self.u.mem_read(PO + 0x400, 1))[0]

    def load(self, t, half): self.call(self.sym['seq128_rec_step'], t, 64 * half)

    def steps(self, t):
        """Every trig of a long track: {step: note}, from wherever its halves are."""
        out, live = {}, self.var8('seq128_live_half', t)
        for h in (0, 1):
            d = self.u.mem_read((P if h == live else S) + R.TRACK * t, R.TRACK)
            for s in range(64):
                if d[2 * s + 1] & 1: out[64 * h + s] = d[0x2c0 + s]
        return out

    def lock_rows(self, t):
        out, live = [], self.var8('seq128_live_half', t)
        for h in (0, 1):
            b = self.u.mem_read((P if h == live else S) + Q.LOCKS + R.AREA * t, 64 * 144)
            out += sorted({64 * h + i // 144 for i in range(0, len(b), 2) if i % 144 < 142 and b[i:i + 2] != b'\xff\xff'})
        return out


def check(main, mod):
    unit = lambda **k: Long(main, mod, **k)

    u = unit(stored=0); u.long(0, 128)
    for p, s in ((0, 3), (0, 70), (1, 5), (1, 100)): u.at(0, p, s, 128); u.note(0, s, 40 + s % 64)
    assert sorted(u.steps(0)) == [3, 5, 70, 100]
    print('OFF: the stock overdub on 128 steps')

    for n in (65, 80, 100, 128):
        u = unit(); u.long(0, n)
        for s in (0, 17, 63, 64, n - 1): u.at(0, 0, s, n); u.note(0, s, 50)
        assert sorted(u.steps(0)) == sorted({0, 17, 63, 64, n - 1}), (n, u.steps(0))
        for p, first in ((1, 2), (2, 64), (3, n - 1)):       # the take starts in either half
            u.at(0, p, first, n); u.note(0, first, 60 + p)
            assert u.steps(0) == {first: 60 + p}, (n, p, u.steps(0))
        u.at(0, 4, 1, n); u.note(0, 1, 70); u.at(0, 4, 64, n); u.note(0, 64, 71)
        assert u.steps(0) == {1: 70, 64: 71}, (n, u.steps(0))
        before = u.steps(0); u.at(0, 6, 5, n)
        assert u.steps(0) == before
    print('lengths 65..128: the first note of a pass clears both halves, itself kept; the rest of the pass adds')

    u = unit(); u.long(0, 100)
    u.at(0, 0, 10, 100); u.note(0, 10, 50)
    u.at(0, 0, 99, 100); u.note(0, 0, 51)                    # quantized forward over the loop's end
    assert u.steps(0) == {0: 51}
    u.at(0, 1, 70, 100); u.note(0, 70, 52)
    assert u.steps(0) == {0: 51, 70: 52}
    u.at(0, 2, 0, 100); u.note(0, 99, 53)                    # late, just after the wrap: the pass before
    assert u.steps(0) == {0: 51, 70: 52, 99: 53}, u.steps(0)
    print('loop edge: an early downbeat opens the next take; a late last step stays in its own')

    u = unit(); u.long(0, 128); u.length(1, 16); u.long(12, 96)
    for t, s, n in ((0, 90, 128), (1, 4, 16), (12, 80, 96)): u.at(t, 0, s, n); u.note(t, s, 50)
    u.at(0, 1, 3, 128); u.note(0, 3, 61)
    assert u.steps(0) == {3: 61} and u.trigs(1) == {4: 50} and u.steps(12) == {80: 50}
    u.at(1, 1, 6); u.note(1, 6, 62); assert u.trigs(1) == {6: 62} and u.steps(0) == {3: 61}
    u.at(12, 1, 2, 96); u.note(12, 2, 63); assert u.steps(12) == {2: 63} and u.steps(0) == {3: 61}
    print('a long track, a short one and the FX track: each replaces its own take')

    u = unit(); u.long(0, 128)
    trk = R.PATTERN + 0x70
    for s in (5, 69):
        u.at(0, 0, s, 128); u.note(0, s, 50); u.load(0, s // 64); u.lock(0, s % 64, 3, 77)
    u.load(0, 1); u.call(0x40029faa, trk, 30, 1); u.lock(0, 30, 4, 78)     # a lock trig on step 95
    assert u.lock_rows(0) == [5, 69, 94], u.lock_rows(0)
    u.at(0, 1, 2, 128); u.note(0, 2, 60)
    assert u.steps(0) == {2: 60} and u.lock_rows(0) == [], u.lock_rows(0)
    print('locks and lock trigs of both halves go')

    u = unit(); u.long(0, 128)
    for s in (3, 20, 70, 85, 120): u.at(0, 0, s, 128); u.note(0, s, 50)
    u.u.mem_write(Q.REC((P - Q.PATTERNS) // SIZE), bytes([0x22]))         # Page Loop: pages 2 and 6
    u.call(u.sym['loop_tables'])
    assert u.var8('seq128_loop_n', 0) == 32
    u.at(0, 9, 17, 32); u.note(0, 81, 60)                                  # loop position 17: step 81
    assert u.steps(0) == {3: 50, 70: 50, 81: 60, 120: 50}, u.steps(0)
    u.at(0, 10, 2, 32); u.note(0, 18, 61)
    assert u.steps(0) == {3: 50, 70: 50, 18: 61, 120: 50}, u.steps(0)
    print('Page Loop over 8 pages: only the looped ones are replaced')

    for n in (65, 100, 128):                                # the sequencer's own step advance, with seq128's sites
        u = unit(); u.long(0, n); u.sequence(64); took, want = 0, {}
        for g in range(3 * n + 1):
            u.advance()
            now = u.var8('st_steps_ui_real', 0)
            assert now == g % n, (n, g, now)
            if g % 3: continue
            if g // n != took: took, want = g // n, {}
            want[now] = 40 + g % 40
            u.note(0, now, want[now])
            assert u.steps(0) == want, (n, g, u.steps(0), want)
    print("the sequencer's own step advance over 65, 100 and 128 steps: every note lands in its pass")

    # M.LEN sends the tracks back to step 1, also in the middle of their loop
    for n, master in ((128, 64), (128, 128), (128, 96), (80, 128), (100, 64), (128, 1), (48, 64), (64, 64), (16, 24)):
        u = unit()
        if n > 64: u.long(0, n)
        else: u.length(0, n)
        u.transport(master); before, start, want, takes = None, 0, {}, 0
        got = lambda: u.steps(0) if n > 64 else u.trigs(0)
        for i in range(6 * 400):
            u.irq()
            if i % 2: u.tick()
            if i % 6 != 2: continue                          # in the middle of a step
            s = u.message(0)
            if before is not None and s < before: want, takes = {}, takes + 1
            before = s
            if s % 5 == takes % 5:
                want[s] = 40 + takes; u.note(0, s, want[s])
                assert got() == want, (n, master, i, got(), want)
        assert takes >= 3 and u.var('rr_cleared') >= takes, (n, master, takes)
    print('M.LEN 64..128 and INF: a track sent back in the middle of its loop starts a new take')

    u = unit(); u.long(0, 128); u.transport(64)
    for i in range(6 * 200):
        u.irq(); u.tick()
        if i == 6 * 70: u.note(0, 10, 50)
        if i == 6 * 80: u.note(0, 20, 51)
        if i == 6 * 128 + 1: u.note(0, 63, 52)               # just sent back: step 63, late
        if i == 6 * 130: assert u.steps(0) == {10: 50, 20: 51, 63: 52}, u.steps(0)
        if i == 6 * 135: u.note(0, 7, 53); assert u.steps(0) == {7: 53}, u.steps(0)
    print('M.LEN: a late note after it stays in the take before')

    u = unit(); u.long(0, 128)
    for h in (0, 1):
        u.load(0, h)
        for s in range(64):
            u.call(0x40029f32, trk, s, 1)
    n = [0]; hook = u.u.hook_add(R.UC_HOOK_CODE, lambda *a: n.__setitem__(0, n[0] + 1))
    u.at(0, 1, 70, 128); u.note(0, 70, 60); u.u.hook_del(hook)
    assert u.steps(0) == {70: 60} and u.var('fake_writer') == 0
    print('128 full steps: %d instructions; the halves\' lock is given back' % n[0])


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--stock-main', default=os.environ.get('SYNTAKT_MAIN'))
    a.add_argument('--cc', default=shutil.which(os.environ.get('ELEKLOADER_CROSS', 'm68k-elf-') + 'gcc'))
    a.add_argument('--sgdk', default=os.environ.get('SGDK_BIN'))
    o = a.parse_args()
    if not o.cc or not o.stock_main or not o.sgdk:
        print('SKIPPED: needs a ColdFire compiler, $SGDK_BIN and the stock MAIN section'); return
    check(Path(o.stock_main).read_bytes(), build(o.cc, o.sgdk))
    print('ALL PASS')


if __name__ == '__main__':
    main()
