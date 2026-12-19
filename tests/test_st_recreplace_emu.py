"""recreplace-st on the stock OS 1.42 code, in Unicorn.

Links mods/recreplace-st alone, puts it beside the stock MAIN image and runs
the UI loop's own recorder call (400088c6) with the module's hook in it. The
recorder (4001ecb6), the trig flags, the live erase's trig removal (4002a06a),
the lock matrix and the step advance's pass counter (4011861a) are the OS's.
The tracks are the OS's class over test data; their copy to the sequencer, the
views, the lock model's object, the singletons, the MIDI-track test, the live-record setting and the open-note list are
answered here. It does not run the whole OS, the sequencer IRQ, the screen or sound.

    python tests/test_st_recreplace_emu.py --stock-main section_3_MAIN_OS.bin [--cc m68k-elf-gcc]
"""
import argparse, os, shutil, struct, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / 'mods/recreplace-st'
sys.path.insert(0, str(ROOT))
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE, UcError   # noqa: E402
from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A2, UC_M68K_REG_A7, UC_M68K_REG_D0, UC_M68K_REG_PC, UC_M68K_REG_SR  # noqa: E402

CODE, STOP, STACK = 0x46100000, 0x46fffff0, 0x46f00000
TRACK_VT = 0x401c6e94                        # the OS's track model class
APP, OBJ, VT, STUBS, SEQ = 0x47000000, 0x47200000, 0x47201000, 0x47202000, 0x47300000
DATA0, LOCKS = 0x47210000, 0x47230000
HOST, UI, API, VIEW, FN, PERSIST = (0x47280000 + 0x400 * i for i in range(6))
PATTERN = APP + 13204                        # pattern 0 of the application
TRACK, AREA = 0x499, 0x2447
COUNTS, NEXT, PLAYING = 0x444db318, 0x43bd853c, 0x43bd8430


def build(cc):
    from elekloader.devices import syntakt
    flags, pre, w = syntakt.DEVICE.toolchain['cflags'], cc[:-3], Path(tempfile.mkdtemp())
    inc = ['-I', str(ROOT / 'elekloader/sdk/include'), '-I', str(MOD)]
    subprocess.run([cc, *flags, '-Werror', '-fno-jump-tables', *inc, '-c', str(MOD / 'main.c'), '-o', str(w / 'm.o')], check=True)
    subprocess.run([pre + 'as', '-mcpu=54415', str(MOD / 'hook.s'), '-o', str(w / 'h.o')], check=True)
    subprocess.run([pre + 'ld', '-o', str(w / 'm.elf'), '-Ttext=%#x' % CODE, '-e', 'recreplace_module',
                    str(w / 'm.o'), str(w / 'h.o')], check=True)
    nm = subprocess.run([pre + 'nm', str(w / 'm.elf')], check=True, capture_output=True, text=True).stdout
    sym = {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
    subprocess.run([pre + 'objcopy', '-O', 'binary', str(w / 'm.elf'), str(w / 'm.bin')], check=True)
    src = w / 'o.c'
    src.write_text('#include <syntakt/modules.h>\n#include <syntakt/host.h>\n#define O(t,f) __builtin_offsetof(struct t,f)\n'
                   'const unsigned int o[]={O(st_machine_ui_api,host),O(st_machine_host_api,additem),'
                   'O(st_machine_host_api,persistence)};\n')
    subprocess.run([cc, *flags, *inc, '-c', str(src), '-o', str(w / 'o.o')], check=True)
    subprocess.run([pre + 'objcopy', '-O', 'binary', '-j', '.rodata', str(w / 'o.o'), str(w / 'o.bin')], check=True)
    return (w / 'm.bin').read_bytes(), sym, struct.unpack('>3I', (w / 'o.bin').read_bytes()[:12])


class Unit:
    def __init__(self, main, mod, stored=None, version=29):
        image, self.sym, offs = mod
        u = self.u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        u.mem_map(0x40000000, 0x8000000)
        u.mem_map(0x80000000, 0x10000)
        u.mem_write(0x40000400, main)
        u.mem_write(CODE, image)
        self.prefs, self.rows, self.redraws, self.notices = {6: stored} if stored is not None else {}, [], [], 0
        self.overdub = 0
        # the recorder's surroundings
        self.ret(0x4016eb0a, 0); self.ret(0x400c2154, 0)       # the selected pattern: 0
        self.ret(0x4002191e, 1)                                # keep micro timing: the model's flag
        self.ret(0x4000f5ae, 0)                                # no MIDI track
        self.mirrors = 0
        self.hook(0x4002a6f4, self._mirror)                    # the track's copy for the sequencer
        self.ret(0x40170f34, 0)                                # the views watching a model
        self.ret(0x401773e0, 0)                                # the open-note list's growth
        self.hook(0x4006f4d4, lambda a: self.overdub)          # SETTINGS > LIVE REC OVERDUB
        self.hook(0x4008b838, lambda a: 1)
        # models: vtable +10h notify, +28h data, +3ch begin/end of a change
        getter = STUBS + 0x40
        u.mem_write(getter, bytes.fromhex('206f000420280064') + b'\x4e\x75')      # movea.l 4(sp),a0; move.l 100(a0),d0
        u.mem_write(VT, struct.pack('>I', STUBS) * 64)
        u.mem_write(VT + 0x28, struct.pack('>I', getter))
        u.mem_write(STUBS, b'\x4e\x75')
        u.hook_add(UC_HOOK_CODE, self._notice, begin=STUBS, end=STUBS)
        self.w32(OBJ, VT); self.w32(OBJ + 100, LOCKS)          # the lock model
        u.mem_write(LOCKS, b'\xff' * (13 * AREA))
        for t in range(13):
            u.mem_write(LOCKS + AREA * t + 0x2400, b'\0' * 71)
            trk = PATTERN + 0x70 * (t + 1)
            self.w32(trk, TRACK_VT); self.w32(trk + 32, 1); self.w32(trk + 44, OBJ); self.w32(trk + 56, t); self.w32(trk + 60, 0)
            self.w32(trk + 16, DATA0 + TRACK * t)
            u.mem_write(DATA0 + TRACK * t + 969 - 1, struct.pack('>bh', 0, 16))
        for t in range(13):                                    # the open-note lists (a 512-byte deque node each)
            q = APP + 350880 + 40 * t
            for o, v in ((8, 0), (12, 0), (16, 512), (24, 0), (28, 0), (32, 512)):
                self.w32(q + o, 0x47250000 + 0x200 * t + v)
        self.w32(PLAYING, SEQ)
        self.w32(0x43bd8424, 1); self.w32(0x444e23ec, APP + 0x100000 + 0x80000)
        self.recording(1)
        # the host
        u.mem_write(HOST, struct.pack('>I', version) + b'\0' * 0x200)
        self.w32(HOST + offs[1], STUBS + 0x10); self.w32(HOST + offs[2], PERSIST)
        u.mem_write(PERSIST, struct.pack('>6I', 1, 0, 0, 0, 0, STUBS + 0x20))
        self.hook(STUBS + 0x10, lambda a: self.rows.append(a[:2]) or 0)
        self.hook(STUBS + 0x20, self._prefs)
        self.hook(0x400ffe22, lambda a: self.redraws.append(a[0]) or 0)
        self.w32(UI + offs[0], HOST); u.mem_write(API, struct.pack('>2I', 3, UI)); self.w32(FN, VIEW)
        self.desc = struct.unpack('>4I', u.mem_read(self.sym['recreplace_module'], 16))
        self.init = self.call(self.desc[1], API)

    def w32(self, at, v): self.u.mem_write(at, struct.pack('>I', v & 0xffffffff))
    def r32(self, at): return struct.unpack('>I', self.u.mem_read(at, 4))[0]
    def _notice(self, u, at, size, _): self.notices += 1

    def hook(self, at, fn):
        self.u.mem_write(at, b'\x4e\x75')
        def cb(u, pc, size, _):
            a = struct.unpack('>5I', u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 20))
            u.reg_write(UC_M68K_REG_D0, fn(a) & 0xffffffff)
        self.u.hook_add(UC_HOOK_CODE, cb, begin=at, end=at)

    def _mirror(self, a): self.mirrors += 1; return 0

    def ret(self, at, v): self.hook(at, lambda a: v)

    def _prefs(self, a):
        key, v, n, write = a[:4]
        assert n == 1
        if write: self.prefs[key] = self.r32(v); return 1
        if key not in self.prefs: return 0
        self.w32(v, self.prefs[key]); return 1

    def run(self, at, args, until, count=20000000):
        sp = STACK - 4 * len(args)
        self.u.mem_write(sp, struct.pack('>%dI' % len(args), *[a & 0xffffffff for a in args]))
        self.u.reg_write(UC_M68K_REG_SR, 0x2000)                           # supervisor first: it selects A7
        self.u.reg_write(UC_M68K_REG_A7, sp)
        self.u.emu_start(at, until, count=count)
        assert self.u.reg_read(UC_M68K_REG_PC) == until, hex(self.u.reg_read(UC_M68K_REG_PC))
        return sp

    def call(self, fn, *args):
        self.run(fn, [STOP, *args], STOP)
        return self.u.reg_read(UC_M68K_REG_D0)

    def recording(self, on): self.u.mem_write(self.r32(0x444e23ec) + 0x169, bytes([on]))
    def tick(self): self.call(self.sym['rr_tick'])
    def length(self, t, n): self.u.mem_write(DATA0 + TRACK * t + 969, struct.pack('>h', n))

    def at(self, t, count, pos, n=16):
        """The sequencer's counters while position pos of pass `count` plays."""
        nxt = (pos + 1) % n
        self.w32(COUNTS + 4 * t, count + (nxt == 0)); self.u.mem_write(NEXT + t, bytes([nxt]))

    def sequence(self, n):
        """Track 0 of the playing pattern: length n, one step at a time, about to start step 0."""
        self.u.mem_write(SEQ + 0x21379, b'\1')                             # lengths per track
        for t in range(13): self.u.mem_write(SEQ + TRACK * t + 969, struct.pack('>h', n))
        for at in (0x43bd83fc, 0x43bd8416, NEXT): self.u.mem_write(at, b'\0' * 13)
        self.u.mem_write(0x43bd83c8, b'\0' * 52); self.w32(0x43bd83c8, 1)   # track 0's clock
        self.u.mem_write(0x43bd84ac, b'\0\0'); self.u.mem_write(COUNTS, b'\0' * 52)

    def advance(self):
        """4008d082..4008d24a, the sequencer IRQ's step advance and its copy for the UI."""
        ticks = struct.unpack('>I', self.u.mem_read(0x401dac58, 4))[0]
        self.u.mem_write(0x43bd8469, b'\0' * 13)
        self.u.mem_write(0x43bd8409, bytes([ticks - 1]))                   # the step's last tick
        self.u.reg_write(UC_M68K_REG_SR, 0x2000)
        self.u.reg_write(UC_M68K_REG_A7, STACK - 0x200); self.u.reg_write(UC_M68K_REG_A2, SEQ)
        self.u.emu_start(0x4008d082, 0x4008d24a, count=100000)
        assert self.u.reg_read(UC_M68K_REG_PC) == 0x4008d24a

    def note(self, t, step, note=60, micro=0, vel=100):
        """The UI loop's own call site, with the arguments it pushes."""
        sp = self.run(0x400088c6, [APP, t, note, vel, 0, step, micro, 0, -1, -1], 0x400088cc)
        assert self.u.reg_read(UC_M68K_REG_A7) == sp                        # the stack is balanced

    def lock(self, t, step, slot, v):
        """A lock on a step, through the OS's own setter (40017602: model, track, step, parameter, value)."""
        at = LOCKS + AREA * t + step * 144 + slot * 2
        self.u.mem_write(at, struct.pack('>H', v)); self.u.mem_write(LOCKS + AREA * t + 0x2400 + slot, b'\1')

    def locks(self, t):
        b = bytes(self.u.mem_read(LOCKS + AREA * t, 64 * 144))
        # each row's 72nd word is the OS's count of its locks (40017328)
        return sorted({(i // 144, i % 144 // 2) for i in range(0, len(b), 2) if i % 144 < 142 and b[i:i + 2] != b'\xff\xff'})

    def count(self, t, step):
        return struct.unpack('>H', self.u.mem_read(LOCKS + AREA * t + step * 144 + 142, 2))[0]

    def data(self, t): return bytes(self.u.mem_read(DATA0 + TRACK * t, TRACK))
    def trigs(self, t):
        d = self.data(t)
        return {i: d[0x2c0 + i] for i in range(64) if struct.unpack('>H', d[2 * i:2 * i + 2])[0] & 1}


def check(main, mod):
    def unit(on=1, **k):
        u = Unit(main, mod, stored=on, **k)
        assert u.init == 0
        u.tick()
        return u
    site = slice(0x400088c6 - 0x40000400, 0x400088cc - 0x40000400)
    u = unit(0)
    assert bytes(u.u.mem_read(0x400088c6, 6)) == main[site]                  # OFF: stock code
    for p, s in ((0, 0), (0, 8), (1, 4)): u.at(0, p, s); u.note(0, s)
    assert sorted(u.trigs(0)) == [0, 4, 8]
    print('OFF: the code site is stock and passes add up (the stock overdub)')

    u = unit()
    assert bytes(u.u.mem_read(0x400088c6, 6)) == b'\x4e\xb9' + struct.pack('>I', u.sym['rr_recorder'])
    for s in (0, 4, 8, 12): u.at(0, 0, s); u.note(0, s, 60 + s)
    assert u.trigs(0) == {0: 60, 4: 64, 8: 68, 12: 72}
    for s in (2, 6): u.at(0, 1, s); u.note(0, s, 40 + s)
    assert u.trigs(0) == {2: 42, 6: 46}, u.trigs(0)
    print('ON: the first note of the next pass clears the take, itself kept; the rest of the pass adds')
    before = u.data(0)
    for p in range(2, 9): u.at(0, p, 5); u.tick()
    assert u.data(0) == before
    print('passes with no notes change nothing: the last take stays')
    u.recording(0); u.tick(); u.recording(1); u.at(0, 8, 9); u.tick(); u.note(0, 9)
    assert sorted(u.trigs(0)) == [9]
    print('recording again: its first note starts a new take')

    u = unit()
    for t in (0, 1, 11, 12): u.at(t, 0, 3); u.note(t, 3)
    u.at(1, 1, 7); u.note(1, 7)
    assert [sorted(u.trigs(t)) for t in (0, 1, 11, 12)] == [[3], [7], [3], [3]]
    print('only the played track is replaced, the FX track included')

    u = unit()                                                             # the loop's edge
    u.at(0, 0, 4); u.note(0, 4)
    u.at(0, 0, 15); u.note(0, 0, 70)                                      # early: quantized to the next downbeat
    assert u.trigs(0) == {0: 70}
    u.at(0, 1, 0); u.note(0, 2, 71); u.at(0, 1, 8); u.note(0, 8, 72)
    assert u.trigs(0) == {0: 70, 2: 71, 8: 72}
    u.at(0, 1, 15); u.note(0, 15, 73)
    assert sorted(u.trigs(0)) == [0, 2, 8, 15]
    u.at(0, 2, 0); u.note(0, 15, 74)                                      # processed just after the wrap
    assert sorted(u.trigs(0)) == [0, 2, 8, 15]
    u.note(0, 0, 75)
    assert u.trigs(0) == {0: 75}
    print("loop edge: an early downbeat opens the next take and is kept; a late last-step note stays in its own")

    u = unit()                                                             # chords: several keys on one step
    u.at(0, 0, 4)
    for n in (60, 64, 67): u.note(0, 4, n)
    assert u.r32(u.sym['rr_cleared']) == 1 and sorted(u.trigs(0)) == [4]
    print('keys held together on one step clear once')

    u = unit()                                                             # everything on the steps goes
    clean = u.data(0); u.call(0x40029f32, PATTERN + 0x70, 10, 1); u.call(0x4002a06a, PATTERN + 0x70, 10, 0)
    erased = u.data(0)                                                     # what the OS's live erase leaves
    for s in (1, 10): u.at(0, 0, s); u.note(0, s, 50, micro=7, vel=33)
    u.call(0x40029faa, PATTERN + 0x70, 13, 1)                             # a lock trig
    for s in (1, 10, 13): u.lock(0, s, 5, 0x1234)
    u.lock(1, 1, 5, 0x4321)
    assert len(u.locks(0)) == 3
    u.at(0, 1, 3); u.note(0, 3)
    assert u.locks(0) == [] and u.locks(1) == [(1, 5)], (u.locks(0), u.locks(1)[:20])
    assert [u.count(0, s) for s in (1, 10, 13)] == [0, 0, 0]
    flags = struct.unpack('>64H', u.data(0)[:128])
    assert [i for i in range(64) if flags[i] & 1] == [3]
    left = struct.unpack('>64H', erased[:128])[10]                         # no trig, no lock trig; the same bits
    assert left & 0x881 == 0 and flags[1] == flags[10] == left and flags[13] & 0x881 == 0, [hex(f) for f in flags[:16]]
    assert u.data(0)[0x3c0:0x3d8] == clean[0x3c0:0x3d8] and u.data(0)[0x418:] == clean[0x418:]
    print('note trigs, lock trigs and their locks go; another track\'s locks and the track\'s settings stay')

    for n in (2, 3, 7, 16, 32, 48, 64):                                   # lengths; steps past the length stay
        u = unit(); u.length(0, n)
        u.at(0, 0, n - 1, n); u.note(0, n - 1)
        u.at(0, 1, 0, n); u.note(0, 0)
        assert sorted(u.trigs(0)) == [0], (n, u.trigs(0))
    u = unit(); u.length(0, 32); u.at(0, 0, 20, 32); u.note(0, 20); u.length(0, 16)
    u.at(0, 5, 2); u.note(0, 2)
    assert sorted(u.trigs(0)) == [2, 20]
    print('lengths 2..64; steps past the track length are left')

    u = unit(); u.length(0, 32)                                           # Page Loop on page 2
    u.at(0, 0, 3, 32); u.note(0, 3)
    u.u.mem_write(DATA0 + 0x458, bytes([16, *range(16, 32)]))
    u.at(0, 1, 5, 16); u.note(0, 5); assert sorted(u.trigs(0)) == [3, 21]
    u.at(0, 2, 6, 16); u.note(0, 6); assert sorted(u.trigs(0)) == [3, 22]
    print('Page Loop: only the looped page is replaced')

    u = unit()                                                             # another pattern plays
    u.at(0, 4, 3); u.note(0, 3); u.w32(PLAYING, SEQ + 0x1000); u.note(0, 5)
    assert sorted(u.trigs(0)) == [5]
    print('a new playing pattern starts a new take')

    u = unit()                                                             # 400c3016 says no: untouched
    u.at(0, 0, 3); u.note(0, 3); u.recording(0); u.at(0, 1, 5); u.note(0, 5)
    assert sorted(u.trigs(0)) == [3, 5]
    print('outside live recording nothing is cleared')

    u = unit(); u.length(0, 64)                                           # cost of the fullest clear
    for s in range(64): u.at(0, 0, s, 64); u.note(0, s); [u.lock(0, s, k, k) for k in range(8)]
    n = [0]; h = u.u.hook_add(UC_HOOK_CODE, lambda *a: n.__setitem__(0, n[0] + 1)); u.mirrors = 0
    u.at(0, 1, 0, 64); u.note(0, 0); u.u.hook_del(h)
    assert sorted(u.trigs(0)) == [0] and u.locks(0) == []
    print('64 full steps with 8 locks each: %d instructions, %d track copies (their own cost not counted)' % (n[0], u.mirrors))

    u = unit()                                                             # as the OS's live erase leaves the steps
    v = unit()
    for x in (u, v):
        x.at(0, 0, 5); x.note(0, 5, 50, micro=9, vel=33); x.call(0x40029faa, PATTERN + 0x70, 9, 1)
        x.lock(0, 5, 3, 77); x.lock(0, 9, 4, 78)
    for s in (5, 9): v.call(0x4002a06a, PATTERN + 0x70, s, 0)
    v.recording(0); v.at(0, 1, 2); v.note(0, 2); u.at(0, 1, 2); u.note(0, 2)
    assert u.data(0) == v.data(0) and u.locks(0) == v.locks(0) == []
    print("the cleared steps are byte for byte what the OS's live erase leaves")

    u = unit(); v = unit()                                                 # a key held past the pass, then let go
    u.ret(0x400c216c, 0)                                                   # the UI's current step
    u.length(0, 16); v.length(0, 16)
    u.at(0, 0, 12); u.note(0, 12, 50)
    for x in (u, v): x.at(0, 1, 0); x.note(0, 0, 60)
    u.call(0x4001d782, APP, 0, 50, 0x300)                                  # the stock release writes the note's length
    assert u.trigs(0) == {0: 60}, u.trigs(0)
    for x in (u, v): x.at(0, 1, 12); x.note(0, 12, 55)
    assert u.trigs(0) == {0: 60, 12: 55} and u.data(0) == v.data(0)
    print("a key held past the clear: its release brings no trig back, and the step records as new")

    for n in (4, 16, 23, 64):                                             # the OS's step advance moves the counters
        for early in (0, 1):
            u = unit(); u.length(0, n); u.sequence(n)
            took, want = 0, {}
            for g in range(3 * n + 1):
                u.advance()
                now, nxt = u.u.mem_read(0x444e3370, 1)[0], u.u.mem_read(0x444e337d, 1)[0]
                assert (now, nxt) == (g % n, (g + 1) % n), (n, g, now, nxt)
                if g % 3: continue
                at = g + early                                              # a note for this step, or pushed to the next
                if at // n != took: took, want = at // n, {}
                want[at % n] = 40 + at % 40
                u.note(0, nxt if early else now, want[at % n])
                assert u.trigs(0) == want, (n, early, g, u.trigs(0), want)
    print("the OS's own step advance: every note lands in its pass, on time or quantized forward")

    u = Unit(main, mod)                                                    # settings
    text = lambda: bytes(u.u.mem_read(u.call(u.sym['rr_text']), 24)).split(b'\0')[0].decode()
    u.call(u.sym['rr_settings'], 0x1234)
    assert u.rows[0][0] == 0x1234 and text() == 'REC REPLACE: OFF'
    u.call(u.sym['rr_select'], FN); assert text() == 'REC REPLACE: ON' and u.prefs == {6: 1} and u.redraws == [VIEW + 0x38]
    u.call(u.sym['rr_change'], FN, 0, -1); assert text() == 'REC REPLACE: OFF' and u.prefs == {6: 0}
    u.call(u.sym['rr_change'], FN, 0, 1); assert text() == 'REC REPLACE: ON'
    u = Unit(main, mod, stored=7); assert text() == 'REC REPLACE: OFF'
    assert Unit(main, mod, version=9).init == 1
    u = Unit(main, mod, stored=1); u.u.mem_write(0x400088ca, b'\x12\x34'); u.tick()
    assert text() == 'REC REPLACE: N/A' and bytes(u.u.mem_read(0x400088ca, 2)) == b'\x12\x34'
    print('SETTINGS row, saved choice, bad value ignored, old host refused, changed code refused')


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--stock-main', default=os.environ.get('SYNTAKT_MAIN'))
    a.add_argument('--cc', default=shutil.which(os.environ.get('ELEKLOADER_CROSS', 'm68k-elf-') + 'gcc'))
    o = a.parse_args()
    if not o.cc or not o.stock_main:
        print('SKIPPED: needs a ColdFire compiler and the stock MAIN section'); return
    check(Path(o.stock_main).read_bytes(), build(o.cc))
    print('ALL PASS')


if __name__ == '__main__':
    main()
