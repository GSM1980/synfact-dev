#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The core's USB SRAM lender (mods/core-st/usb-sram.c), compiled and run in Unicorn.

With a small fake plan (two pieces, fixups of the three kinds, stubs and
stock call sites), a smaller one for USB AUDIO/MIDI (one piece, above that
driver's rings), fake core operands and the USB driver index faked:
- nothing is lent before the settle and quiet ticks, or while driver 5 or 6
  is current;
- a lend copies the pieces, writes the stubs, applies every fixup whose DDR
  instruction is the stock one and leaves a module's bytes where it is not,
  and points every listed stock site and core operand at the copy; an operand
  nobody listed stays as it was;
- a change in the DDR original found by the copy check gives the window back
  (operands restored) and copies again, keeping the module's bytes;
- core_event_publish's writes are mirrored into a lent copy at once, only
  the bytes that change: an aligned long that also holds a fixup's field
  keeps the copy's field; a change inside a field gives the window back;
- the reclaim stubs (the two USB clears) give the window back, then run the
  stock clear; nothing is lent while the driver stays 5 or 6; a driver index
  of 5 or 6 seen by the tick while lent gives the window back too;
- an operand changed by someone else while lent is left alone at give-back;
- a reclaim that lands during a lend (between copy steps) stops it: no more
  window writes after the step in progress, no operand changed;
- with driver 5 the USB AUDIO/MIDI plan is lent to its own window and nothing
  below it is written; a change of driver while lent gives the window back
  and the next lend, after a quiet spell, uses the new driver's plan; that
  driver's start (its clear) gives it back too;
- the cymbal table entry and the four live voice slots move with the USB MIDI
  copy. The native clears see the original callbacks, even for a ringing voice;
- the interrupt mask is back to its entry value after every call.

With --build (a core-st out folder: main.bin and verification.json) it also
checks the real plan against the built image: every fixup names the stock
instruction (or one the core's own sites replaced), the pieces and stubs fit
the window, every root is a stock jsr/jmp abs.l into a piece, and it reports
the core operands into pieces that are not listed.

    python tests/test_st_usb_sram_lender.py [--cc m68k-elf-gcc] [--build out/core-st-X.Y.Z-name]
"""
import argparse, json, random, re, struct, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CORE = ROOT / 'mods/core-st'
sys.path.insert(0, str(ROOT))

CODE, DATA, STOP, SRAM = 0x46100000, 0x48000000, 0x46fffff0, 0x80000000
WIN, WIN_END = 0x80008000, 0x8000c100
DRIVER, CLEAR_OB, CLEAR_AUDIO = 0x405d44a4, 0x4000398c, 0x400039a0
CYMBAL_SLOT, CYMBAL_DDR = 0x402a1f04, 0x4009b73c
RENDER_CACHE = tuple(range(0x43bdd7f8, 0x43bdd808, 4))
SETTLE, QUIET = 200, 50

# The fake plan. Piece A: 0x700 bytes, so its copy takes two 512-byte steps.
A, B = 0x4009b700, 0x400a0000
PIECES = ((A, 0x700, WIN), (B, 0x200, WIN + 0x740))
STUBS = ((WIN + 0x700, 0x40011234), (WIN + 0x706, WIN + 0x740 + 0x10), (WIN + 0x940, 0x40021000))
# (DDR opcode address, stock field, copy field, opcode, kind)
FIXES = (
    (A + 0x010, 0x10, 0x7e, 0x6610, 1),                 # bne.s -> stub
    (A + 0x040, 0x2000, 0x06be, 0x6100, 2),             # bsr.w -> stub
    (A + 0x080, 0x00020010, WIN + 0x750, 0x4eb9, 4),    # jsr abs.l -> piece B
    (A + 0x0c0, 0x08, 0x3e, 0x6708, 1),                 # a module replaced it
    (B + 0x020, 0x0110, 0x08fe, 0x6100, 2),             # bsr.w -> stub
)
PATCHED = A + 0x0c0                                    # the module's jmp abs.l
ROOT_SITES = (0x40030002, 0x40030008)                  # jsr abs.l operands
ROOT_WAS = (A + 0x100, B + 0x40)
# The USB AUDIO/MIDI plan: piece B alone, above that driver's rings.
WIN_A = 0x80009700
PIECES_A = ((B, 0x200, WIN_A),)
STUBS_A = ((WIN_A + 0x208, 0x40021000),)
FIXES_A = ((B + 0x020, 0x0110, 0x01e6, 0x6100, 2),)   # bsr.w -> stub
ROOT_SITES_A = (ROOT_SITES[1],)
MIDI = dict(n=1, pieces=PIECES, fixes=FIXES, stubs=STUBS, roots=ROOT_SITES)
AUDIO = dict(n=2, pieces=PIECES_A, fixes=FIXES_A, stubs=STUBS_A, roots=ROOT_SITES_A)


def ddr_writes():
    """The fake stock code: random pieces with the fixups' instructions."""
    rng, out = random.Random(7), []
    for s, n, d in PIECES:
        out.append((s, bytes(rng.randrange(256) for _ in range(n))))
    for at, was, now, op, kind in FIXES:
        field = b'' if kind == 1 else was.to_bytes(kind, 'big')
        out.append((at, op.to_bytes(2, 'big') + field))
    # a module replaced the fourth fixup's instruction (and more) with a jump
    out.append((PATCHED, b'\x4e\xf9\x46\x00\x12\x34'))
    return out


DDR = ddr_writes()


def fnv(data):
    h = 0x811c9dc5
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xffffffff
    return h


def edge_hashes():
    mem = {}
    for at, data in DDR:
        for i, b in enumerate(data):
            mem[at + i] = b
    out = {}
    for s, n, d in PIECES + PIECES_A:
        for b in (s, s + n):
            out[b] = fnv(bytes(mem.get(a, 0) for a in range(b - 6, b + 6)))
    return out


EDGES = edge_hashes()


def plan_header(plan, name, window):
    n, N = ('_' + name, '_' + name.upper()) if name else ('', '')
    L = ['#define USB_PLAN%s_EDGE 6' % N, '#define USB_PLAN%s_WINDOW 0x%08xu' % (N, window),
         '#define USB_PLAN%s_PIECES %d' % (N, len(plan['pieces'])),
         '#define USB_PLAN%s_FIXES %d' % (N, len(plan['fixes'])),
         '#define USB_PLAN%s_STUBS %d' % (N, len(plan['stubs'])),
         '#define USB_PLAN%s_ROOTS %d' % (N, len(plan['roots'])),
         'static const struct usb_sram_piece plan%s_pieces[USB_PLAN%s_PIECES] = {' % (n, N)]
    L += ['    {0x%08xu, %d, 0x%08xu, 0x%08xu, 0x%08xu, 6, 6, 6, 6},' % (s, k, d, EDGES[s], EDGES[s + k])
          for s, k, d in plan['pieces']]
    L += ['};', 'static const struct usb_sram_fix plan%s_fixes[USB_PLAN%s_FIXES] = {' % (n, N)]
    L += ['    {0x%08xu, 0x%08xu, 0x%08xu, 0x%04x, %d},' % f for f in plan['fixes']]
    L += ['};', 'static const struct usb_sram_stub plan%s_stubs[USB_PLAN%s_STUBS] = {' % (n, N)]
    L += ['    {0x%08xu, 0x%08xu},' % x for x in plan['stubs']]
    L += ['};', 'static const u32 plan%s_roots[USB_PLAN%s_ROOTS] = {' % (n, N)]
    L += ['    0x%08xu,' % r for r in plan['roots']]
    L += ['};']
    return '\n'.join(L) + '\n'


def sram_of(a, plan=MIDI):
    for s, n, d in plan['pieces']:
        if s <= a < s + n:
            return d + a - s
    return 0


# Fake core operands: per table, operand values. One decoy not listed.
CORE_REFS = {
    'sample_ui': [A + 0x200],
    'fx_send': [A + 0x300, B + 0x80],
    'audio_idle': [A + 0x204],
    'usb_main': [B + 0x100],
    'output_replace': [A + 0x6f0, 0x40050000],          # the last is in no piece
    'native': [A + 0x404],
    'sample_hooks': [B + 0x104],
    'main_out': [A + 0x30],
    'accounting': [B + 0x1c0],
    'note_events': [A + 0x500],
    'pitch_hook': [A + 0x510],
    'track_relations': [0x40060000],                   # in no piece
}
DECOY = A + 0x208


def fake_refs_source():
    lines = ['        .section .text', '        .globl fake_ops,decoy_op', 'fake_ops:']
    n = 0
    for tag, values in CORE_REFS.items():
        for v in values:
            lines.append('.Lr%d:   jmp 0x%08x' % (n, v))
            n += 1
    lines.append('decoy_op: jmp 0x%08x' % DECOY)
    n = 0
    for tag, values in CORE_REFS.items():
        lines += ['        .globl core_usb_refs_' + tag, '        .align 2', 'core_usb_refs_%s:' % tag]
        for v in values:
            lines.append('        .long .Lr%d+2' % n)
            n += 1
        lines.append('        .long 0')
    return '\n'.join(lines) + '\n'


def build(cc):
    from elekloader.devices import syntakt
    flags = syntakt.DEVICE.toolchain['cflags']
    w = Path(tempfile.mkdtemp())
    pre = cc[:-3]
    (w / 'refs.s').write_text(fake_refs_source())
    (w / 'plan.h').write_text(plan_header(MIDI, '', WIN))
    (w / 'plan_audio.h').write_text(plan_header(AUDIO, 'audio', WIN_A))
    objects = []
    for i, source in enumerate((CORE / 'usb-sram.c', CORE / 'usb-sram.s', w / 'refs.s')):
        obj = w / f'm{i}.o'
        if source.suffix == '.s':
            text = source.read_text().replace(".section .run,\"ax\"", ".section .text")
            (w / f's{i}.s').write_text(text)
            command = [pre + 'as', '-mcpu=54415', str(w / f's{i}.s'), '-o', str(obj)]
        else:
            command = [cc, *flags, '-I', str(ROOT / 'elekloader/sdk/include'), '-I', str(w),
                       '-DUSB_SRAM_PLAN="plan.h"', '-DUSB_SRAM_PLAN_AUDIO="plan_audio.h"', '-c', str(source), '-o', str(obj)]
        subprocess.run(command, check=True)
        objects.append(str(obj))
    subprocess.run([pre + 'ld', '-o', str(w / 'm.elf'), '-Ttext=%#x' % CODE, '-e', 'core_usb_sram_tick',
                    *objects], check=True)
    nm = subprocess.run([pre + 'nm', str(w / 'm.elf')], check=True, capture_output=True, text=True).stdout
    sym = {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
    subprocess.run([pre + 'objcopy', '-O', 'binary', '--set-section-flags', '.bss=alloc,load,contents',
                    str(w / 'm.elf'), str(w / 'm.bin')], check=True)
    return (w / 'm.bin').read_bytes(), sym


class Unit:
    def __init__(self, image, sym):
        from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE, UC_HOOK_MEM_WRITE
        from unicorn.m68k_const import UC_CPU_M68K_CFV4E
        self.sym, self.u = sym, Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u = self.u
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        for at, n in ((0x40000000, 0x700000), (0x43bdd000, 0x1000),
                      (0x46000000, 0x1000000), (DATA, 0x10000), (SRAM, 0x10000)):
            u.mem_map(at, n)
        u.mem_write(CODE, image)
        for at, data in DDR:
            u.mem_write(at, data)
        self.site_was = {}
        for at, v in zip(ROOT_SITES, ROOT_WAS):
            u.mem_write(at - 2, b'\x4e\xb9')
            self.w32(at, v)
            self.site_was[at] = v
        for at in (CLEAR_OB, CLEAR_AUDIO):
            u.mem_write(at, b'\x4e\x75')
        self.cleared = []
        u.hook_add(UC_HOOK_CODE, self._code)
        self.trigger, self.after = None, []
        u.hook_add(UC_HOOK_MEM_WRITE, self._sram_write, begin=WIN, end=WIN_END - 1)
        self.driver(2)

    def _code(self, u, pc, size, user):
        if pc in (CLEAR_OB, CLEAR_AUDIO):
            copy = sram_of(CYMBAL_DDR)
            assert all(self.r32(at) != copy for at in (CYMBAL_SLOT, *RENDER_CACHE)), 'SRAM callback at USB clear'
            self.cleared.append(pc)

    def _sram_write(self, u, access, address, size, value, user):
        if self.trigger is not None and address == self.trigger:
            # What a USB start's reclaim does when it lands here: claim and go.
            u.mem_write(self.sym['claimed'], struct.pack('>I', 1))
            self.w32(DRIVER, 6)
            self.trigger = 'fired'
        elif self.trigger == 'fired':
            self.after.append(address)

    def w16(self, at, v):
        self.u.mem_write(at, struct.pack('>H', v & 0xffff))

    def w32(self, at, v):
        self.u.mem_write(at, struct.pack('>I', v))

    def r16(self, at):
        return struct.unpack('>H', bytes(self.u.mem_read(at, 2)))[0]

    def r32(self, at):
        return struct.unpack('>I', bytes(self.u.mem_read(at, 4)))[0]

    def driver(self, n):
        self.w32(DRIVER, n)

    def call(self, name, *args):
        from unicorn.m68k_const import UC_M68K_REG_A7, UC_M68K_REG_PC, UC_M68K_REG_SR
        u = self.u
        sp = DATA + 0xff00
        u.mem_write(sp, struct.pack('>I', STOP) + b''.join(struct.pack('>I', a) for a in args))
        u.reg_write(UC_M68K_REG_SR, 0x2000)       # supervisor, all interrupts open
        u.reg_write(UC_M68K_REG_A7, sp)
        u.emu_start(self.sym[name], STOP, count=20_000_000)
        assert u.reg_read(UC_M68K_REG_PC) == STOP
        assert u.reg_read(UC_M68K_REG_SR) & 0x0700 == 0, 'interrupt mask not restored'

    def tick(self, n=1):
        for _ in range(n):
            self.call('core_usb_sram_tick', DATA)

    def status(self):
        names = ('lent', 'lends', 'reclaims', 'rechecks', 'sites', 'bytes', 'raw', 'refused')
        return dict(zip(names, struct.unpack('>8I', bytes(self.u.mem_read(self.sym['core_usb_sram_status'], 32)))))

    def core_ops(self):
        at, out = self.sym['fake_ops'], []
        for values in CORE_REFS.values():
            for _ in values:
                out.append(at + 2)
                at += 6
        return out

    def publish(self, pairs):
        """core_usb_sram_mirror on a zero-ended (address, value) list."""
        at = DATA + 0x8000
        self.u.mem_write(at, b''.join(struct.pack('>II', a, v) for a, v in pairs) + bytes(8))
        self.call('core_usb_sram_mirror', at)


def expected_copy(t, s, n, d, raw=(), plan=MIDI):
    """The window bytes a correct lend writes for piece (s, n, d)."""
    out = bytearray(t.u.mem_read(s, n))
    for at, was, now, op, kind in plan['fixes']:
        if not s <= at < s + n or at in raw:
            continue
        o = at - s
        if kind == 1:
            out[o:o + 2] = struct.pack('>H', (op & 0xff00) | now)
        elif kind == 2:
            out[o + 2:o + 4] = struct.pack('>H', now)
        else:
            out[o + 2:o + 6] = struct.pack('>I', now)
    return bytes(out)


def check_lent(t, where, raw=(PATCHED,), plan=MIDI):
    st = t.status()
    assert st['lent'] == plan['n'], (where, st)
    assert st['raw'] == len(raw), (where, st)
    for s, n, d in plan['pieces']:
        assert bytes(t.u.mem_read(d, n)) == expected_copy(t, s, n, d, raw, plan), (where, 'copy', hex(s))
    for at, target in plan['stubs']:
        assert t.r16(at) == 0x4ef9 and t.r32(at + 2) == target, (where, 'stub', hex(at))
    for at, v in t.site_was.items():
        want = sram_of(v, plan) if at in plan['roots'] else v
        assert t.r32(at) == want, (where, hex(at))
    for at, v in zip(t.core_ops(), [v for vs in CORE_REFS.values() for v in vs]):
        assert t.r32(at) == (sram_of(v, plan) or v), (where, hex(at))
    assert t.r32(t.sym['decoy_op'] + 2) == DECOY, where


def check_back(t, where, skip=()):
    assert t.status()['lent'] == 0, where
    for at, v in t.site_was.items():
        if at not in skip:
            assert t.r32(at) == v, (where, hex(at))
    for at, v in zip(t.core_ops(), [v for vs in CORE_REFS.values() for v in vs]):
        assert t.r32(at) == v, (where, hex(at))


def unit(cc):
    image, sym = build(cc)
    t = Unit(image, sym)
    t.tick(SETTLE + QUIET)
    assert t.status()['lent'] == 0 and bytes(t.u.mem_read(WIN, 64)) == bytes(64)
    t.tick()
    check_lent(t, 'first lend')
    st = t.status()
    listed = sum(1 for vs in CORE_REFS.values() for v in vs if sram_of(v))
    assert st['lends'] == 1 and st['sites'] == len(ROOT_SITES) + listed, st
    assert st['bytes'] == sum(n for s, n, d in PIECES), st
    t.tick(200)                                   # several full copy checks pass
    check_lent(t, 'checked')
    assert t.status()['rechecks'] == 0

    # The core rewrites a native hook site inside piece A: the copy follows.
    site = A + 0x400
    t.publish([(site, 0x4ef94600), (site + 4, 0x56784e71), (0x48001000, 0x1234)])
    assert bytes(t.u.mem_read(sram_of(site), 8)) == bytes.fromhex('4ef94600 56784e71'.replace(' ', ''))
    t.w32(site, 0x4ef94600)
    t.w32(site + 4, 0x56784e71)                  # what the publish itself writes
    t.tick(200)
    assert t.status()['rechecks'] == 0, t.status()

    # A module patches a fixup's instruction while lent: give back, copy again
    # with the module's bytes left in place.
    t.u.mem_write(A + 0x040, b'\x4e\xf9\x46\x00\x99\x99')
    t.tick(80)
    st = t.status()
    assert st['rechecks'] == 1, st
    check_lent(t, 'copied again', raw=(PATCHED, A + 0x040))
    assert t.status()['lends'] == 2
    t.tick(200)
    assert t.status()['rechecks'] == 1

    # A plain byte changes in DDR: found and copied again.
    t.u.mem_write(B + 0x1f0, b'\x12\x34')
    t.tick(80)
    assert t.status()['rechecks'] == 2 and t.status()['lends'] == 3, t.status()
    check_lent(t, 'third lend', raw=(PATCHED, A + 0x040))

    # OVERBRIDGE starts: its clear gives the window back first.
    t.driver(6)
    t.call('core_usb_reclaim_ob')
    assert t.cleared == [CLEAR_OB], t.cleared
    check_back(t, 'reclaimed')
    assert t.status()['reclaims'] == 1
    t.publish([(site, 0x11111111)])              # not lent: the window is the USB's
    assert t.r32(sram_of(site)) != 0x11111111
    t.tick(SETTLE + QUIET)
    assert t.status()['lent'] == 0
    t.driver(2)
    t.tick(QUIET)
    assert t.status()['lent'] == 0
    t.tick(1)
    check_lent(t, 'after OVERBRIDGE', raw=(PATCHED, A + 0x040))

    # Someone else rewrote a site while lent: left alone at give-back.
    other = ROOT_SITES[1]
    t.w32(other, 0x40001234)
    t.driver(5)
    t.call('core_usb_reclaim_audio')
    assert t.cleared == [CLEAR_OB, CLEAR_AUDIO], t.cleared
    check_back(t, 'reclaimed by AUDIO/MIDI', skip=(other,))
    assert t.r32(other) == 0x40001234
    # A reclaim with nothing lent only clears.
    t.call('core_usb_reclaim_ob')
    assert t.status()['reclaims'] == 2, t.status()

    # A driver start the clears did not see: the tick gives the window back.
    t = Unit(image, sym)
    t.tick(SETTLE + QUIET + 1)
    check_lent(t, 'fresh')
    t.driver(6)
    t.tick()
    check_back(t, 'busy while lent')

    # A reclaim during a lend: the copy stops at the end of the 512-byte step.
    t = Unit(image, sym)
    t.tick(SETTLE + QUIET)
    t.trigger = WIN + 0x100
    t.tick(1)
    assert t.trigger == 'fired' and t.status()['lent'] == 0, t.status()
    assert t.after and max(t.after) < WIN + 0x200, hex(max(t.after))
    for at, v in t.site_was.items():
        assert t.r32(at) == v, hex(at)
    t.trigger, t.after = None, []
    t.tick(SETTLE)
    assert t.status()['lent'] == 0
    # ... and one on the last copied halfword: no stub or fixup is written.
    t2 = Unit(image, sym)
    t2.tick(SETTLE + QUIET)
    s, n, d = PIECES[-1]
    t2.trigger = d + n - 2
    t2.tick(1)
    assert t2.trigger == 'fired' and t2.after == [] and t2.status()['lent'] == 0, list(map(hex, t2.after))
    t.driver(2)
    t.tick(QUIET + 1)
    check_lent(t, 'after the interrupted lend')

    # A patch across a piece's end: nothing is lent, nothing is written.
    t = Unit(image, sym)
    s, n, d = PIECES[0]
    t.u.mem_write(s + n - 2, b'\x4e\xf9\x46\x00\x00\x10')
    t.tick(SETTLE + QUIET + 1)
    st = t.status()
    assert st['lent'] == 0 and st['refused'] == 1 and st['lends'] == 0, st
    assert bytes(t.u.mem_read(WIN, 0x40)) == bytes(0x40)
    t.tick(QUIET + 1)
    assert t.status()['refused'] == 2
    # An aligned long holding part of a fixup's field (on the unit: the
    # PUBLISH hook's long at 400a4b54 holds the low half of the jsr at
    # 400a4b50). Only its changed bytes reach the copy.
    t = Unit(image, sym)
    t.tick(SETTLE + QUIET + 1)
    check_lent(t, 'fresh for the field test')
    f_at = A + 0x080                              # jsr abs.l: field f_at+2..f_at+5
    long_at = f_at + 4                            # the field's low half, then the next halfword
    cur = t.r32(long_at)
    new = (cur & 0xffff0000) | 0x4e71
    t.publish([(long_at, new)])
    assert t.status()['lent'] == 1, t.status()
    assert t.r32(sram_of(f_at) + 2) == WIN + 0x750, hex(t.r32(sram_of(f_at) + 2))
    assert t.r16(sram_of(long_at) + 2) == 0x4e71
    t.w32(long_at, new)                           # what the publish itself writes
    t.tick(200)
    assert t.status()['rechecks'] == 0, t.status()
    # A change inside the field: the window goes back, then it is copied again
    # with the new bytes left as they are.
    t.publish([(long_at, new ^ 0x00010000)])
    st = t.status()
    assert st['lent'] == 0 and st['rechecks'] == 1, st
    check_back(t, 'a fixup field written')
    t.w32(long_at, new ^ 0x00010000)
    t.tick(1)
    check_lent(t, 'copied again after a field write', raw=(PATCHED, f_at))
    # USB AUDIO/MIDI: its own plan above the driver's rings, nothing below.
    t = Unit(image, sym)
    t.driver(5)
    t.tick(SETTLE + QUIET + 1)
    check_lent(t, 'USB AUDIO/MIDI', raw=(), plan=AUDIO)
    assert bytes(t.u.mem_read(WIN, WIN_A - WIN)) == bytes(WIN_A - WIN), 'written below the AUDIO window'
    assert t.status()['bytes'] == 0x200 and t.status()['sites'] == 1 + sum(1 for vs in CORE_REFS.values() for v in vs if sram_of(v, AUDIO)), t.status()
    t.tick(100)
    check_lent(t, 'AUDIO checked', raw=(), plan=AUDIO)
    # Its start (the clear) gives the window back; a quiet spell, then again.
    t.call('core_usb_reclaim_audio')
    assert t.cleared == [CLEAR_AUDIO], t.cleared
    check_back(t, 'AUDIO start')
    t.tick(QUIET)
    assert t.status()['lent'] == 0
    t.tick(1)
    check_lent(t, 'AUDIO after its start', raw=(), plan=AUDIO)
    # USB MIDI chosen: the AUDIO plan goes back, then the whole window's.
    t.driver(2)
    t.tick(1)
    check_back(t, 'AUDIO to MIDI')
    assert t.status()['rechecks'] == 0, t.status()
    t.tick(QUIET)
    assert t.status()['lent'] == 0
    t.tick(1)
    check_lent(t, 'MIDI after AUDIO')
    # And back to USB AUDIO/MIDI before its start runs: the AUDIO plan.
    t.driver(5)
    t.tick(1)
    check_back(t, 'MIDI to AUDIO')
    t.tick(QUIET + 1)
    check_lent(t, 'AUDIO after MIDI', raw=(), plan=AUDIO)
    # OVERBRIDGE chosen: given back, nothing lent while it stays.
    t.driver(6)
    t.tick(1)
    check_back(t, 'AUDIO to OVERBRIDGE')
    t.tick(SETTLE)
    assert t.status()['lent'] == 0
    cymbal_routes(image, sym)
    print('unit: lend, fixups, mirror, field-sharing mirror, copy check, reclaim, interrupted lend, '
          're-lend, cymbal callbacks, refused boundary and the USB AUDIO/MIDI plan PASS')


def cymbal_routes(image, sym):
    t = Unit(image, sym)
    t.w32(CYMBAL_SLOT, CYMBAL_DDR)
    t.w32(RENDER_CACHE[0], CYMBAL_DDR)
    t.w32(RENDER_CACHE[1], B)
    t.tick(SETTLE + QUIET + 1)
    copy = sram_of(CYMBAL_DDR)
    assert t.r32(CYMBAL_SLOT) == copy
    assert [t.r32(at) for at in RENDER_CACHE] == [copy, B, 0, 0]
    # A new trigger picks up the lent table entry while an older voice is held.
    t.w32(RENDER_CACHE[3], t.r32(CYMBAL_SLOT))
    t.driver(5)
    t.call('core_usb_reclaim_audio')
    assert t.r32(CYMBAL_SLOT) == CYMBAL_DDR
    assert [t.r32(at) for at in RENDER_CACHE] == [CYMBAL_DDR, B, 0, CYMBAL_DDR]
    t.tick(QUIET + 1)
    assert t.status()['lent'] == 2 and t.r32(CYMBAL_SLOT) == CYMBAL_DDR
    t.driver(2)
    t.tick(QUIET + 2)
    assert t.r32(CYMBAL_SLOT) == copy and t.r32(RENDER_CACHE[3]) == copy
    t.driver(6)
    t.call('core_usb_reclaim_ob')
    assert t.r32(CYMBAL_SLOT) == CYMBAL_DDR
    assert [t.r32(at) for at in RENDER_CACHE] == [CYMBAL_DDR, B, 0, CYMBAL_DDR]
    t.driver(2)
    t.tick(QUIET + 2)
    assert t.r32(CYMBAL_SLOT) == copy and t.r32(RENDER_CACHE[3]) == copy
    # A later writer owns its new table value. Give-back still restores the
    # already cached callbacks, including on the tick's driver-change path.
    t.w32(CYMBAL_SLOT, B)
    t.driver(6)
    t.tick()
    assert t.status()['lent'] == 0 and t.r32(CYMBAL_SLOT) == B
    assert [t.r32(at) for at in RENDER_CACHE] == [CYMBAL_DDR, B, 0, CYMBAL_DDR]
    t.driver(2)
    t.tick(QUIET + 1)
    assert t.status()['lent'] == 1 and t.r32(CYMBAL_SLOT) == B
    assert t.r32(RENDER_CACHE[3]) == CYMBAL_DDR


ABS_OPS = (0x4ef9, 0x4eb9, 0x4879, 0x2ebc, 0x2f3c)


def abs_op(w):
    return w in ABS_OPS or (w & 0xf1ff) in (0x41f9, 0x203c)


def read_plan(file, name):
    text = (CORE / file).read_text()
    n = '_' + name if name else ''

    def table(t):
        body = re.search(r'plan%s_%s\[[A-Z_]+\] = \{(.*?)\n\};' % (n, t), text, re.S).group(1)
        return [tuple(int(x, 0) for x in re.findall(r'0x[0-9a-f]+|\b\d+\b', row))
                for row in re.findall(r'\{([^{}]*)\}', body)]
    roots = [int(x, 16) for x in re.findall(r'0x([0-9a-f]+)u',
             re.search(r'plan%s_roots\[[A-Z_]+\] = \{(.*?)\};' % n, text, re.S).group(1))]
    window = int(re.search(r'USB_PLAN%s_WINDOW (0x[0-9a-f]+)u' % n.upper(), text).group(1), 16)
    return table('pieces'), table('fixes'), table('stubs'), roots, window


def scan(build_dir):
    for file, name in (('usb-sram-plan.h', ''), ('usb-sram-plan-audio.h', 'audio')):
        scan_plan(build_dir, file, name)


def scan_plan(build_dir, file, name):
    pieces, fixes, stubs, roots, win = read_plan(file, name)
    # USB AUDIO/MIDI's rings end at 0x800096ff (mods/core-st/usb-sram.c)
    assert win == (WIN_A if name == 'audio' else WIN), hex(win)
    pieces = [p[:3] for p in pieces]
    v = json.loads((build_dir / 'verification.json').read_text())
    link = v['link']
    syms = {}

    def walk(d):
        if isinstance(d, dict):
            for k, x in d.items():
                if isinstance(x, int) and k.startswith('core:'):
                    syms[k[5:]] = x
                elif isinstance(x, (dict, list)):
                    walk(x)
        elif isinstance(d, list):
            for x in d:
                walk(x)
    walk(v)
    main = (build_dir / 'main.bin').read_bytes()
    base, run_load, run = 0x40000400, link['run_load'], 0x46000000
    blob = main[run_load - base:run_load - base + link['blob_len']]
    sites = []
    for folder in ('core-st',):
        mod = json.loads((ROOT / 'mods' / folder / 'mod.json').read_text())
        for s in mod.get('sites', []):
            sites.append((int(s['addr'], 16), len(s.get('stock', '')) // 2))

    def u16(b, o):
        return int.from_bytes(b[o:o + 2], 'big')

    def u32(b, o):
        return int.from_bytes(b[o:o + 4], 'big')

    def sram_of(a):
        for s, n, d in pieces:
            if s <= a < s + n:
                return d + a - s
        return 0
    # The cymbal entry is a dispatch table word, not an absolute-call operand.
    assert u32(main, CYMBAL_SLOT - base) == CYMBAL_DDR
    assert bool(sram_of(CYMBAL_DDR)) == (name == '')
    if name == '':
        branches = {at: (now, kind) for at, was, now, op, kind in fixes}
        stub_targets = dict(stubs)

        def branch_target(at):
            disp, kind = branches[at]
            assert kind == 2
            if disp >= 0x8000:
                disp -= 0x10000
            return sram_of(at) + 2 + disp

        # Both continuations lead back into the lent MAIN renderer.
        for branch, resume in ((0x400a3be6, 0x400a47c6), (0x400a3bf0, 0x400a47aa)):
            assert stub_targets[branch_target(branch)] == sram_of(resume) != 0
        for branch, resume in ((0x400a47c2, 0x400a3bcc), (0x400a47ce, 0x400a3bea),
                               (0x400a47d2, 0x400a3bd0)):
            assert branch_target(branch) == sram_of(resume) != 0
    # the window
    end = max(d + n for s, n, d in pieces)
    assert all(win <= d and d + n <= WIN_END for s, n, d in pieces)
    assert all(win <= at and at + 6 <= WIN_END for at, t in stubs)
    spans = sorted([(d, d + n) for s, n, d in pieces] + [(at, at + 6) for at, t in stubs])
    assert all(a[1] <= b[0] for a, b in zip(spans, spans[1:])), 'window spans overlap'
    assert [s for s, n, d in pieces] == sorted(s for s, n, d in pieces)
    assert [f[0] for f in fixes] == sorted(f[0] for f in fixes)
    # every fixup names the stock instruction, or one a core site replaced
    by_core = 0
    for at, was, now, op, kind in fixes:
        o = at - base
        stock = u16(main, o) == op and (kind == 1 or (u16(main, o + 2) if kind == 2 else u32(main, o + 2)) == was)
        if not stock:
            assert any(a <= at < a + n or at <= a < at + 2 + kind for a, n in sites), ('fixup', hex(at))
            by_core += 1
        assert sram_of(at), ('fixup outside its pieces', hex(at))
    # roots: stock jsr/jmp abs.l outside the pieces into a piece (or a core site)
    for r in roots:
        o = r - base
        assert not sram_of(r), hex(r)
        if u16(main, o - 2) in (0x4eb9, 0x4ef9) and sram_of(u32(main, o)):
            continue
        assert any(a <= r < a + n for a, n in sites), ('root', hex(r))
    listed = set()
    for tag in CORE_REFS:
        at = syms['core_usb_refs_' + tag] - run
        while u32(blob, at):
            listed.add(u32(blob, at))
            at += 4
    core_hits = {run + o + 2 for o in range(0, len(blob) - 6, 2)
                 if abs_op(u16(blob, o)) and sram_of(u32(blob, o + 2))}
    redirected = {a for a in listed if sram_of(u32(blob, a - run))}
    for h in sorted(core_hits - listed):
        print('  core operand at %08x -> %08x not listed' % (h, u32(blob, h - run)))
    print('scan %s: %d pieces, %d fixups (%d over core sites), %d stubs, %d roots, %d window bytes; '
          'core operands into pieces: %d listed, %d not listed PASS'
          % (name or 'midi', len(pieces), len(fixes), by_core, len(stubs), len(roots), end - win,
             len(redirected), len(core_hits - listed)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cc', default='m68k-elf-gcc')
    ap.add_argument('--build', type=Path)
    a = ap.parse_args()
    unit(a.cc)
    if a.build:
        scan(a.build)
    else:
        print('scan: skipped (no --build)')


if __name__ == '__main__':
    main()
