"""The chorus's controls on the real OS 1.42 core MAIN image, in Unicorn.

Loads a core build's main.bin with its resident and a bank with chorus-st,
runs the module's real controls init (provider registration, the five site
installs, AMP layouts, page-25 interest) and then the native routines as the
UI calls them: labels, formats and cached records through the core's hooks
(the seven settings and the CHO send, parameter 72), the global value
provider (kit/get/set) on a Kit's FX record, page 25's layout, REVERB's page
vector and draw, AMP's send drawing branch, the dials, and the FX record
codec through the core's notifications. Stock IDs keep the stock answers.
Routing also runs the native bitmap renderer and the Kit mirror jobs.
Unrelated views, the task scheduler and full device startup are outside the fixture.

  "$PY" -B tests/test_st_chorus_ui_emu.py \\
      --core out/core-st-X.Y.Z-name/main.bin --bank <bank with chorus-st>
"""
import argparse
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader.sdk import elf                                           # noqa: E402
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE   # noqa: E402
from unicorn.m68k_const import *                                         # noqa: E402

BASE, BANK, SP, RET = 0x40000400, 0x47000000, 0x48010000, 0x4f000000
W, KIT, VIEW, FRAME, HEAP = 0x49000000, 0x49002000, 0x49006000, 0x49007000, 0x49008000
CHORUS_ID, CHORUS_UI, SEND = 0x403, 0x4ea, 72
INPUT_SEND, FX_SEND = 0x411, 0x412
NAMES = ['DPTH', 'SPD', 'HPF', 'WDTH', 'DEL', 'REV', 'VOL']
LONG_NAMES = ['Depth', 'Speed', 'High-pass', 'Width', 'Delay Send', 'Reverb Send', 'Mix Volume']
SLOTS = [0x1a, 0x24, 0x27, 0x29, 0x2a, 0x37, 0x46]
STUBS = {0x401bf31e: 'string', 0x4010394c: 'new', 0x40103958: 'free', 0x4003a244: 'page_draw',
         0x401036d0: 'new', 0x401038d6: 'free',
         0x4018837a: 'stock_format',  # needs the native text runtime beyond this call
         0x400f72be: 'bitmap', 0x400f8f70: 'blit', 0x40011e7c: 'stock_dial', 0x40042ce8: 'stock_reverb_draw'}
CALLEE = [UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_D5, UC_M68K_REG_D6, UC_M68K_REG_D7,
          UC_M68K_REG_A2, UC_M68K_REG_A3, UC_M68K_REG_A4, UC_M68K_REG_A5, UC_M68K_REG_A6]


class Machine:
    def __init__(self, core, bank=None):
        r = json.loads((core.parent / 'verification.json').read_text())
        self.cs = r['symbols']
        layout = r['link']
        lo, hi = layout['ddr']
        u = self.u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        for a, n in [(0x40000000, 0x6000000), (lo, layout['ddr_size']), (BANK, 0x200000),
                     (SP - 0x10000, 0x20000), (W, 0x20000), (RET, 0x10000), (0x80000000, 0x10000)]:
            u.mem_map(a, n)
        raw = core.read_bytes()
        u.mem_write(BASE, raw)
        at = layout['run_load'] - BASE
        u.mem_write(lo, raw[at:at + hi - lo])
        u.mem_write(RET, b'\x4e\x71')
        self.sym = {}
        if bank:
            e = elf.Elf.load(bank.parent / (bank.stem + '.work') / 'main.elf')
            idx = e.section('.image').idx
            self.sym = {s.name: BANK + s.value for s in e.symbols if s.name and s.shndx == idx}
            data = bank.read_bytes()
            size, n = struct.unpack_from('>2I', data, 52)
            image = bytearray(data[80 + 4 * n:80 + 4 * n + size])
            for off in struct.unpack_from('>%dI' % n, data, 80):
                struct.pack_into('>I', image, off, (struct.unpack_from('>I', image, off)[0] + BANK) & 0xffffffff)
            u.mem_write(BANK, bytes(image))
        self.log = []
        self.heap = HEAP
        u.hook_add(UC_HOOK_CODE, self.code)
        # A bank's machines make the core's lookups active (core_machine_bind);
        # here an empty directory: no machine claims any ID.
        self.w(self.cs['core:directory'], W + 0x1f00)
        self.w(self.cs['core:core_machine_active'], 1)

    def read(self, a, n): return bytes(self.u.mem_read(a, n))
    def word(self, a): return int.from_bytes(self.read(a, 4), 'big')
    def half(self, a): return int.from_bytes(self.read(a, 2), 'big')
    def w(self, a, v): self.u.mem_write(a, struct.pack('>I', v & 0xffffffff))
    def string(self, a): return self.read(a, 32).split(b'\0')[0].decode()

    def ret(self, v=0):
        sp = self.u.reg_read(UC_M68K_REG_A7)
        self.u.reg_write(UC_M68K_REG_D0, v & 0xffffffff)
        self.u.reg_write(UC_M68K_REG_A7, sp + 4)
        self.u.reg_write(UC_M68K_REG_PC, self.word(sp))

    def code(self, u, pc, n, _):
        if hasattr(self, 'routing_key') and pc in (0x400f978c, 0x400f9830, 0x400ffe22):
            self.ret({0x400f978c: 36, 0x400f9830: self.routing_key, 0x400ffe22: 0}[pc])
            return
        if pc == 0x400148f2:  # FF1 D0, unsupported by stock Unicorn 2.1.4.
            assert self.read(pc, 2) == bytes.fromhex('04c0')
            u.reg_write(UC_M68K_REG_D0, 32 - u.reg_read(UC_M68K_REG_D0).bit_length())
            u.reg_write(UC_M68K_REG_PC, pc + 2)  # next SUB overwrites the flags
            return
        if pc in (0x4016e9c8, 0x40018458, 0x4001fdfe):
            self.ret(0); return  # application/model selection boundary
        if pc == 0x4000c7e2:
            self.ret(1); return  # selected model uses the global Kit
        if pc == 0x4000d94a and hasattr(self, 'label_filter'):
            if self.word(self.u.reg_read(UC_M68K_REG_A7)+8) in (90, 100):
                self.ret(self.label_filter); return  # special filter-label value
        name = STUBS.get(pc)
        if name == 'string' and getattr(self, 'native_strings', False):
            return
        if getattr(self, 'native_routing_draw', False):
            if pc in (0x400f8bd0, 0x40018464, 0x4000f5ae):
                self.ret(0)
                return
            if pc == 0x4004bf86 and self.word(u.reg_read(UC_M68K_REG_A7) + 8) != 12:
                self.ret(0)
                return
            if name in ('bitmap', 'blit'):
                return
        if not name:
            return
        sp = u.reg_read(UC_M68K_REG_A7)
        args = struct.unpack('>8I', self.read(sp + 4, 32))
        self.log.append((name, args))
        if name == 'new':
            pointer = self.heap
            self.heap += (args[0] + 15) & ~15
            assert self.heap <= W + 0x20000
            self.ret(pointer)
            return
        # continuations after a replayed stock prologue: undo its frame, return
        frame = {'stock_reverb_draw': (96, [UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_D5,
                                           UC_M68K_REG_D6, UC_M68K_REG_D7, UC_M68K_REG_A2, UC_M68K_REG_A3, UC_M68K_REG_A4,
                                           UC_M68K_REG_A5, UC_M68K_REG_A6]),
                 'stock_dial': (20, [UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_D5,
                                     UC_M68K_REG_D6])}.get(name)
        if frame:
            size, regs = frame
            for i, r in enumerate(regs):
                u.reg_write(r, self.word(sp + 4 * i))
            u.reg_write(UC_M68K_REG_A7, sp + size)
            self.log[-1] = (name, struct.unpack('>8I', self.read(sp + size + 4, 32)))
        self.ret(0)

    def call(self, fn, *args, regs=None, sr=0x2700):
        u = self.u
        for i, r in enumerate(CALLEE):
            u.reg_write(r, 0x12340000 + i * 256)
        for r, v in (regs or {}).items():
            u.reg_write(r, v)
        before = [u.reg_read(r) for r in CALLEE]
        u.reg_write(UC_M68K_REG_SR, sr)
        u.reg_write(UC_M68K_REG_A7, SP)
        u.mem_write(SP, struct.pack('>%dI' % (1 + len(args)), RET, *[a & 0xffffffff for a in args]))
        u.emu_start(self.sym.get(fn, fn), RET, count=2000000)
        assert u.reg_read(UC_M68K_REG_PC) == RET, hex(u.reg_read(UC_M68K_REG_PC))
        if not regs:
            assert [u.reg_read(r) for r in CALLEE] == before, 'callee-saved registers changed'
        return u.reg_read(UC_M68K_REG_D0)


def init(m):
    # the core's native list holds the module's subscription, as the bind does
    m.w(W + 0x1e00, m.sym['chorus_native']); m.w(W + 0x1e04, 0)
    m.w(m.cs['core:events'] + 11 * 8, W + 0x1e00)
    m.w(W, 3); m.w(W + 4, m.cs['core:core_machine_ui_api'])
    assert m.call('chorus_ui_init', W) == 0
    m.call(m.cs['core:core_native_initialize'])
    assert m.word(m.sym['chorus_refused']) == 0, 'site bytes not stock on this core'


def test_sites(m, stock):
    shared = m.cs.get('core:core_global_has')
    for at, entry in ((0x4000d870, 'chorus_kit_entry'), (0x4000d94a, 'chorus_get_entry'),
                      (0x4000da32, 'chorus_set_entry'), (0x40042ce0, 'chorus_reverb_draw_entry'),
                      (0x40041e5c, 'chorus_amp_entry')):
        target = ({0x4000d870: 'core:core_global_has', 0x4000d94a: 'core:core_global_get',
                   0x4000da32: 'core:core_global_set'}.get(at)) if shared else None
        assert m.read(at, 6) == struct.pack('>HI', 0x4ef9, m.cs[target] if target else m.sym[entry]), hex(at)
        if not target:
            assert stock.read(at, 6) != m.read(at, 6)
    # AMP: E-H of both layouts are CHO, DEL, REV, PAN; VOL on the second page's E
    for at in (0x41ba061c, 0x41ba0648):
        assert struct.unpack('>4I', m.read(at, 16)) == (SEND, 78, 79, 80)
    assert m.word(0x41ba0674) == 81 and m.word(0x41ba06a0) == 81
    strings = [args[1] for name, args in m.log if name == 'string']
    assert [m.string(a) for a in strings] == ['CHO', 'Chorus']
    print('PASS: five sites, AMP layouts and page strings installed')


def test_install_refusal(core, bank):
    m = Machine(core, bank)
    stock = Machine(core)
    m.w(m.sym['chorus_shared_globals'], int('core:core_global_has' in m.cs))
    record = 0x4022d83c + 52 * SEND
    # An unexpected native descriptor must refuse before changing either the
    # descriptor or any Chorus hook site.
    m.w(record + 0x24, 0x200)
    descriptor = m.read(record, 52)
    sites = ((0x4000d870, 8), (0x4000d94a, 10), (0x4000da32, 8),
             (0x40042ce0, 8), (0x40041e5c, 8))
    before = [(at, m.read(at, size)) for at, size in sites]
    m.w(W, 3); m.w(W + 4, m.cs['core:core_machine_ui_api'])
    assert m.call('chorus_ui_init', W) == 0
    assert m.word(m.sym['chorus_refused']) == 2
    assert m.read(record, 52) == descriptor
    assert [(at, m.read(at, len(raw))) for at, raw in before] == before
    for fn, args in ((0x40012b24, (0, SEND)), (0x40011a82, (W, SEND)), (0x4007ba2a, (SEND,))):
        assert m.call(fn, *args) == stock.call(fn, *args), hex(fn)
    formats = []
    for c in (m, stock):
        c.log.clear()
        assert c.call(0x4007bbe2, SEND, 0x4080) == 0x41b9fbcc
        assert len(c.log) == 1 and c.log[0][0] == 'stock_format'
        formats.append(c.log[0][1][:3])
    assert formats[0] == formats[1] and formats[0][1] == 0x4080
    dial_logs = []
    for c in (m, stock):
        c.log.clear()
        c.call(0x40011e74, W, SEND, 0x4080, 1, 2, FRAME, 10, 20)
        dial_logs.append(c.log[:])
    assert dial_logs[0] == dial_logs[1]
    print('PASS: unexpected CHO descriptor refuses atomically before all five hook sites')


def test_bank_activation(core, bank):
    modules, name, lfo_init = W + 0x1000, W + 0x1080, W + 0x1100
    record = 0x4022d83c + 52 * SEND
    for accepted in (False, True):
        m = Machine(core, bank)
        m.u.mem_write(name, b'LFO3\0')
        m.u.mem_write(lfo_init, struct.pack('>HH', 0x7000 if accepted else 0x7001, 0x4e75))
        # Chorus comes first in file order. Substitute a controlled return
        # value for the late LFO3 initializer and run the real Chorus init.
        row = m.read(m.sym['chorus_module'], 16)
        m.u.mem_write(modules, row + struct.pack('>4I', name, lfo_init, 0xffffffff, 0))
        descriptor = m.read(record, 52)
        send_list = m.cs['core:events'] + 12 * 8
        old_list = m.word(send_list)
        assert m.call(m.cs['core:core_modules_bind'], modules, 2) == int(accepted)
        if accepted:
            assert m.word(record + 0x24) == 0xe00
            assert m.string(m.word(record + 0x30)) == 'CHO'
            assert m.word(m.word(send_list)) == m.sym['chorus_sends']
        else:
            assert m.read(record, 52) == descriptor
            assert m.word(send_list) == old_list
    print('PASS: failed bank bind preserves the native CHO descriptor and mixer list')


def test_metadata(m, stock):
    for i, name in enumerate(NAMES):
        assert m.string(m.call(0x40012b24, 0, CHORUS_ID + i)) == name
        assert m.string(m.call(0x40011a82, W, CHORUS_ID + i)) == LONG_NAMES[i]
        actual = m.string(m.call(0x40013730, W, CHORUS_ID + i))
        assert actual == LONG_NAMES[i], (name, actual)
        assert m.string(m.call(0x4007bbe2, CHORUS_ID + i, 0x4080)) == ('64.50' if i in (0, 1, 4, 5) else '64')
        assert m.call(0x4007ba2a, CHORUS_ID + i) == stock.call(0x4007ba2a, 0x13)          # cached record
        assert m.call(0x400a63e2, CHORUS_ID + i) == CHORUS_UI + i                          # engine -> UI
        assert m.call(0x400a63c6, CHORUS_UI + i) == CHORUS_ID + i                          # UI -> engine
        # native range check 400123e6 (the relative edit's bound): module IDs pass
        # the core's 1.2 bound (0x478) and use the provider's range
        assert m.call(0x400123e6, W, CHORUS_ID + i, 0x7f00) & 0xff and m.call(0x400123e6, W, CHORUS_ID + i, 0) & 0xff
        assert not m.call(0x400123e6, W, CHORUS_ID + i, 0x7f01) & 0xff
        assert not m.call(0x400123e6, W, 0x479, 0) & 0xff                                    # past the module range
    assert m.string(m.call(0x40012b24, 0, SEND)) == 'CHO'
    assert m.string(m.call(0x4007bbe2, SEND, 0x4080)) == '64'
    assert m.call(0x4007ba2a, SEND) == stock.call(0x4007ba2a, 78)
    # every other stock ID answers as on the core without the chorus
    for pid in [i for i in range(0, 0x1f9) if i != SEND]:
        for fn, args in ((0x40012b24, (0, pid)), (0x4007ba2a, (pid,))):
            assert m.call(fn, *args) == stock.call(fn, *args), (hex(fn), pid)
    print('PASS: labels, formats, cached records and UI IDs of the seven settings and CHO; %d stock IDs unchanged' % 0x1f8)


def test_destinations(m, stock):
    proxy, model, sound, output = W + 0x3000, W + 0x3100, W + 0x3200, W + 0x3400
    for c in (stock, m):
        c.call(0x400a5ec4)  # stock engine/slot lookup table initializer
        c.w(proxy, 0x401c3d4c); c.w(proxy + 16, model)
        c.w(model, 0x401c6494); c.w(model + 16, sound)
        c.w(0x405fe33c, 0x405fe334); c.w(0x405fe340, 0x405fe334)
        c.u.mem_write(0x405fe348, b'\x01')  # initialized destination ordering map guard
        assert c.call(0x400a5cc2, SEND) == 39
    record = 0x4022d83c + 52 * SEND
    assert stock.word(record) == m.word(record) == 0x2d
    assert stock.word(record + 4) == m.word(record + 4) == 0x27
    assert stock.word(record + 0x2c) == m.word(record + 0x2c) == 0x40253d07
    assert m.string(m.word(record + 0x30)) == 'CHO'
    assert m.string(m.word(record + 0x28)) == 'Chorus Send'
    assert m.call(0x400a66e2, SEND) == stock.call(0x400a66e2, 78) == 0xe00
    for kind in (44, 1):
        for mask in (0x600, 0xe00, 0x200):  # LFO 1, 2, 3
            lists = []
            for c in (stock, m):
                c.u.mem_write(sound + 0xa2, bytes([kind]))
                assert c.call(0x400a6464, 39, kind) == SEND
                c.call(0x4001471c, proxy, mask, regs={UC_M68K_REG_A0: output})
                vector = c.word(output)
                lists.append([c.word(p) for p in range(c.word(vector), c.word(vector + 4), 4)])
            old, new = lists
            assert SEND not in old and new.count(SEND) == 1
            assert sorted(i for i in new if i != SEND) == sorted(old)
    print('PASS: native LFO 1/2/3 selectors gain only CHO; stored Sound slot stays 39')


def test_popup_labels(m, stock):
    # The selected-track model's vtable overrides the base lookup. Restore its
    # exact stock prologue in the comparison machine to test the new hook.
    assert m.word(0x401c3e28) == 0x40013730
    stock.u.mem_write(0x40013730, bytes.fromhex('4feffff448d7040c'))
    assert m.string(m.call(0x40013730, W, SEND)) == 'Chorus Send'
    for mode in (0, 0x600):
        m.label_filter = stock.label_filter = mode
        for pid in range(0x1f9):
            if pid == SEND:
                continue
            assert m.call(0x40013730, W, pid) == stock.call(0x40013730, W, pid), pid
    # No provider claims these extended IDs: retain the native fallback.
    for pid in (0x402, CHORUS_ID+7, 0xffffffff):
        assert m.call(0x40013730, W, pid) == stock.call(0x40013730, W, pid)
    # Disabling the core's active machine lookup is not equivalent to
    # removing the installed Chorus provider. Its own labels remain available;
    # an image without the Chorus bank keeps the native fallback.
    m.w(m.cs['core:core_machine_active'], 0)
    assert m.string(m.call(0x40013730, W, SEND)) == 'Chorus Send'
    for pid in (CHORUS_ID, CHORUS_ID+6):
        assert stock.call(0x40013730, W, pid) == m.call(0x40013730, W, pid)
    m.w(m.cs['core:core_machine_active'], 1)
    print('PASS: selected-model popup labels; edited CHO descriptor survives inactive-core toggle, global IDs fall back')


def kit(m, words=None):
    m.u.mem_write(KIT, bytes(0x1000))
    if words:
        m.u.mem_write(KIT + 0xdce, struct.pack('>71H', *words))
    m.w(0x800030b8, KIT); m.w(0x800030bc, KIT + 0xdce)


def test_values(m):
    kit(m)
    assert [m.call(0x4000d94a, W, CHORUS_ID + i) for i in range(7)] == [0x7f00, 0x2000, 0, 0x7f00, 0, 0, 0x6400]
    for i, v in enumerate((0x100, 0x2000, 0x7f00, 0, 0x3000, 0x4000, 0)):
        assert m.call(0x4000da32, W, CHORUS_ID + i, v, 0, 0) == 0
    fx = KIT + 0xdce
    assert m.half(fx) == 0xc000
    assert [m.half(fx + 2 * s) for s in SLOTS] == [0x8100, 0xa000, 0xff00, 0x8000, 0xb000, 0xc000, 0x8000]
    assert [m.call(0x4000d94a, W, CHORUS_ID + i) for i in range(7)] == [0x100, 0x2000, 0x7f00, 0, 0x3000, 0x4000, 0]
    assert m.call(0x4000da32, W, CHORUS_ID, 0x9000, 0, 0) == 0 and m.call(0x4000d94a, W, CHORUS_ID) == 0x7f00
    assert m.call(0x4000d870, W, CHORUS_ID) == 1
    # a stock ID leaves the entries for the stock code, registers and stack as given
    for at, cont in ((0x4000d94a, 0x4000d954), (0x4000da32, 0x4000da3a), (0x4000d870, 0x4000d878)):
        m.u.mem_write(SP, struct.pack('>4I', RET, W, 0x20, 0))
        m.u.reg_write(UC_M68K_REG_A7, SP)
        m.u.emu_start(at, cont, count=2000)
        assert m.u.reg_read(UC_M68K_REG_PC) == cont
    print('PASS: global value provider: defaults, set/get on the Kit\'s FX record, clamp, stock IDs pass through')


def test_codec(m):
    raw = W + 0x3000
    m.u.mem_write(raw, bytes(0x9c))
    m.call(m.cs['core:core_fx_codec_notify'], 28, raw, KIT + 0xdce, 1)
    kit(m)
    m.call(m.cs['core:core_fx_codec_notify'], 29, KIT + 0xdce, raw, 1)
    assert [m.call(0x4000d94a, W, CHORUS_ID + i) for i in range(7)] == [0x7f00, 0x2000, 0x7f00, 0, 0x3000, 0x4000, 0]
    m.call(m.cs['core:core_fx_codec_notify'], 29, KIT + 0xdce, W + 0x4000, 0)              # failed decode: no change
    assert m.call(0x4000d94a, W, CHORUS_ID + 4) == 0x3000
    print('PASS: settings saved and loaded through the core\'s FX record codec notifications')


def test_routing(m):
    if m.word(m.cs['core:core_machine_host_api']) < 28:
        return
    for at in (0x41ba06cc, 0x41ba06f8):
        assert struct.unpack('>4I', m.read(at, 16)) == (FX_SEND, 151, 152, 153)
    assert m.word(0x41ba0724) == 154 and m.word(0x41ba07f4) == INPUT_SEND
    assert m.half(0x4004c480) == 0x6712
    kit(m)
    assert m.call(0x4004bf86, VIEW, 12) == 0  # an unmarked Kit defaults to POST
    # Supply the selected track and FX envelope mode at the view boundary.
    # The stock AMP selector resolves slots 4..7 using the native layouts.
    amp_view=VIEW+0x400
    m.w(amp_view,0x401c9c3c)
    m.w(amp_view+0x7c,W+0x5600)
    m.w(amp_view+0x90,0)
    m.w(W+0x5600,17)
    def layout_sends(expected):
        for mode in (0,0x200):
            def view_inputs(u,pc,size,user):
                if pc==0x4001ff74:
                    m.ret(12)
                if pc==0x40039160:
                    assert m.word(u.reg_read(UC_M68K_REG_A7)+8)==156
                    m.ret(mode)
            hook=m.u.hook_add(UC_HOOK_CODE,view_inputs)
            try:
                assert [m.call(0x40041ae6,amp_view,knob) for knob in range(4,8)] == [expected,151,152,153]
                draw_return = 0x40041e20
                m.u.mem_write(SP,struct.pack('>3I',draw_return,amp_view,4))
                m.u.reg_write(UC_M68K_REG_A7,SP)
                m.u.emu_start(0x40041ae6,draw_return,count=1000)
                drawn = m.u.reg_read(UC_M68K_REG_D0)
                assert drawn == FX_SEND
                assert m.string(m.call(0x40012b24,0,drawn)) == 'CHO'
            finally:
                m.u.hook_del(hook)
        assert m.word(m.call(0x4007ba48,19)+24) == 154
    for pressed, pre in ((0,0), (1,1), (0,1), (1,0), (0,0)):
        m.routing_key = pressed
        m.call(0x4004c594, VIEW, W)
        assert m.call(0x4004bf86, VIEW, 12) == pre
        layout_sends(0 if pre else FX_SEND)
        if pre:
            assert m.call(0x4000da32,W,FX_SEND,0x5000,0,0) == 0xffffffff
            assert m.call(0x4000d94a,W,FX_SEND) == 0
    del m.routing_key
    for i, pid in enumerate((INPUT_SEND, FX_SEND)):
        assert m.string(m.call(0x40012b24, 0, pid)) == 'CHO'
        assert m.call(0x400a63e2, pid) == 0x4f8 + i
        assert m.call(0x400a63c6, 0x4f8 + i) == pid
        assert m.call(0x400a5ce4, pid) == (52, 54)[i]
        assert m.call(0x4007ba2a, pid) == m.call(0x4007ba2a, (129, 151)[i])
        # Native view callers should show the editable control without lock inversion.
        for return_pc in (0x4003a3c4, 0x40041f0a):
            m.u.mem_write(SP, struct.pack('>3I', return_pc, W, pid))
            m.u.reg_write(UC_M68K_REG_A7, SP)
            m.u.emu_start(0x4000d870, return_pc, count=2000)
            assert m.u.reg_read(UC_M68K_REG_D0) == 0
        assert m.call(0x4000da32, W, pid, 0x407f + 0x100 * i, 0, 0) == 0
    m.call('chorus_toggle_route')
    layout_sends(0)
    assert m.call(0x4000da32,W,FX_SEND,0x7f00,0,0) == 0xffffffff
    m.call('chorus_toggle_route')
    layout_sends(FX_SEND)
    assert m.call(0x4000d94a,W,FX_SEND) == 0x4100
    raw = W + 0x3000
    m.u.mem_write(raw, bytes(0x9c))
    native_values = {35:0x7100, 38:0x5400, 40:0x6700, 63:0x5a00, 64:0x6e00, 66:0x5800}
    for slot,raw_value in native_values.items():
        m.u.mem_write(KIT+0xdce+2*slot,struct.pack('>H',raw_value))
    m.call(0x400a6e0e, raw, KIT + 0xdce)
    kit(m)
    m.call(0x400a6da6, KIT + 0xdce, raw)
    assert m.call(0x4004bf86, VIEW, 12) == 0
    assert [m.call(0x4000d94a, W, p) for p in (INPUT_SEND, FX_SEND)] == [0x4000, 0x4100]
    assert {slot:m.half(KIT+0xdce+2*slot) for slot in native_values} == native_values
    m.u.mem_write(raw + 0x92, b'\x00\x00')
    kit(m)
    m.call(0x400a6da6, KIT + 0xdce, raw)
    assert m.call(0x4004bf86, VIEW, 12) == 0  # missing/invalid routing extension
    assert [m.call(0x4000d94a, W, p) for p in (INPUT_SEND, FX_SEND)] == [0,0]
    m.call('chorus_toggle_route')
    assert m.half(KIT+0xdce) == 0x8000  # explicit PRE with both sends at zero
    m.call(0x400a6e0e,raw,KIT+0xdce)
    assert struct.unpack('>3H',m.read(raw+0x8e,6)) == (0x4352,0,0xffff)
    kit(m)
    m.call(0x400a6da6,KIT+0xdce,raw)
    assert m.call(0x4004bf86,VIEW,12) == 1
    layout_sends(0)
    print('PASS: TRIG 13 press/release, routing LED, FX and input layouts, native FX codec round trip')


def test_routing_draw(m):
    if m.word(m.cs['core:core_machine_host_api']) < 28:
        return
    kit(m)
    m.native_routing_draw = True
    pixels, arrow_data = W + 0x10000, W + 0x10400
    # The boot UI normally constructs this stock up-arrow object.
    m.u.mem_write(arrow_data, struct.pack('>5I', 0x80000000, 0xc0000000,
                                          0xe0000000, 0xc0000000, 0x80000000))
    m.call(0x400f72be, 0x444df958, 5, 3, arrow_data, arrow_data)
    m.call(0x400f72be, FRAME, 128, 64, pixels, 0)
    frame = (
        '.###########.',
        '#...........#',
        '#.....#.....#',
        '#.....#.....#',
        '#....#.#....#',
        '#....#.#....#',
        '#...#...#...#',
        '#...#...#...#',
        '#..#.....#..#',
        '#..#.....#..#',
        '#..#######..#',
        '#...........#',
        '.###########.',
    )
    blank = '.' * 13
    arrow = ('......#......', '.....###.....', '....#####....')
    invert = str.maketrans('.#', '#.')
    negative = tuple(row[0] + row[1:-1].translate(invert) + row[-1] for row in frame[1:-1])
    for mode, expected in ((0, (blank,)*3 + frame), (1, arrow + (frame[0],) + negative + (frame[-1],))):
        assert m.call(0x4004bf86, VIEW, 12) == mode
        m.u.mem_write(pixels, bytes(1024))
        m.call(0x4004c0da, VIEW, FRAME)
        columns = struct.unpack('>256I', m.read(pixels, 1024))
        actual = tuple(''.join('#' if columns[2*x] & (1 << (31-y)) else '.'
                               for x in range(65, 78)) for y in range(26, 10, -1))
        assert actual == expected, '\n' + '\n'.join(actual)
        m.call('chorus_toggle_route')
    del m.native_routing_draw
    print('PASS: real routing renderer, hollow triangle, stock border, inversion and joined stock arrow')


def test_routing_power_cycle(core, bank):
    m = Machine(core, bank)
    m.native_strings = True
    init(m)
    if m.word(m.cs['core:core_machine_host_api']) < 28:
        return
    kit_number = 7
    live = 0x41ad6134 + 0x1618 * kit_number
    fx = live + 0xdce
    app, vectors = 0x45500000, 0x45000000
    active = app + 0x130
    array, single = 0x45001000, 0x45100000
    mirrors = (array + 0x1600 * kit_number, single)
    job_buffer = W + 0x10800
    m.w(0x444e23f4, app)
    m.w(app, 0x401c5708)
    m.w(active, 0x401c3694)
    m.w(active + 0x10, 0x41ad6134)
    m.w(active + 0x44, kit_number)
    for offset, entry, destination in ((0x20, vectors, array), (0x2c, vectors+4, single)):
        m.w(active + offset, entry)
        m.w(active + offset + 4, entry + 4)
        m.w(entry, destination)
    jobs = []

    def task_queue(u, pc, size, _):
        if pc == 0x4016ec18:
            m.ret(W + 0x10700)
        elif pc == 0x400bdc48:
            closure = m.word(u.reg_read(UC_M68K_REG_A7) + 12)
            jobs.append((m.word(closure + 12), m.read(m.word(closure), 12)))
            m.ret()
        elif pc in (0x4016dc10, 0x40171eda):
            m.ret()

    m.u.hook_add(UC_HOOK_CODE, task_queue)
    m.call(0x400b3384, live, sr=0x2000)
    m.w(0x800030b8, live)
    playing = W + 0x11000
    m.w(0x800030bc, playing)
    assert m.call(0x4004bf86, VIEW, 12) == 0  # fresh Kit
    m.u.mem_write(fx, b'\x43\x32')
    m.u.mem_write(fx + 2*SLOTS[0], b'\x91\x00')
    assert m.call(0x4004bf86, VIEW, 12) == 0  # legacy parameters with no explicit route
    assert m.call('chorus_param_get', W, CHORUS_ID) == 0x1100
    m.routing_key = 1
    for pre in (1, 0):
        m.call(0x4004c594, VIEW, W, sr=0x2000)
        assert m.half(fx) == m.half(playing) == (0x8000 if pre else 0xc000)
        assert len(jobs) == 2, 'TRIG 13 must queue both native Kit mirrors'
        for callback, job in jobs:
            assert callback in (0x4000ea98, 0x4000eac8)
            m.u.mem_write(job_buffer, job)
            m.w(job_buffer + 16, job_buffer)
            assert m.call(callback, job_buffer + 16, sr=0x2000) == 1
        jobs.clear()
        boot = Machine(core, bank)
        boot.native_strings = True
        init(boot)
        boot.w(0x800030b8, live)
        for slot in mirrors:
            serialized = m.read(slot, 0x1600)
            route = 0 if pre else 0x4000
            assert struct.unpack_from('>3H', serialized, 0xd10) == (0x4352, route, route ^ 0xffff)
            boot.u.mem_write(slot, serialized)
            assert boot.call(0x400a78a0, live, slot, sr=0x2000) & 255
            assert boot.call(0x4004bf86, VIEW, 12) == pre
            assert boot.call('chorus_param_get', W, CHORUS_ID) == 0x1100
    print('PASS: TRIG 13 through native KitActive, both mirror jobs, and a fresh Kit decoder in PRE and POST')


def test_pages(m):
    layout = m.call(0x4007ba48, 25)
    assert struct.unpack('>8I', m.read(layout + 8, 32)) == (CHORUS_ID, CHORUS_ID + 1, CHORUS_ID + 2, CHORUS_ID + 3,
                                                            0, CHORUS_ID + 4, CHORUS_ID + 5, CHORUS_ID + 6)
    for cap in (8, 4):                                     # room for page 25, or a new vector
        pages = W + 0x5000
        m.u.mem_write(VIEW, bytes(0x100))
        m.write_pages = None
        m.w(pages, 21); m.w(VIEW + 0x7c, pages); m.w(VIEW + 0x80, pages + 4); m.w(VIEW + 0x84, pages + cap)
        m.log.clear()
        m.call(0x40042ce0, VIEW, FRAME)
        assert [n for n, a in m.log] == (['stock_reverb_draw'] if cap == 8 else ['new', 'free', 'stock_reverb_draw'])
        p = m.word(VIEW + 0x7c)
        assert (m.word(p), m.word(p + 4)) == (21, 25) and m.word(VIEW + 0x80) == p + 8
        m.w(VIEW + 0x90, 1); m.log.clear()
        m.call(0x40042ce0, VIEW, FRAME)
        assert m.log == [('page_draw', (VIEW, FRAME) + m.log[0][1][2:])]
        m.w(VIEW + 0x90, 0)
    m.w(VIEW + 0x7c, W + 0x5000); m.w(W + 0x5000, 22); m.log.clear()
    m.call(0x40042ce0, VIEW, FRAME)                         # another FX page vector: untouched
    assert [n for n, a in m.log] == ['stock_reverb_draw'] and m.word(W + 0x5000) == 22
    print('PASS: page 25 layout; REVERB gains page 25 (in place and reallocated) and draws it')


def test_amp(m, stock):
    stops = (0x40041ec8, 0x40041ede, 0x40041ee2)
    for pid, patched, original in ((74, 0x40041ec8, 0x40041ec8),
                                   (SEND, 0x40041ede, 0x40041ee2),
                                   (FX_SEND, 0x40041ede, 0x40041ee2),
                                   (151, 0x40041ede, 0x40041ede),
                                   (154, 0x40041ede, 0x40041ede)):
        reached = []
        for c in (m, stock):
            hook = c.u.hook_add(UC_HOOK_CODE, lambda u, pc, n, _: pc in stops and (reached.append(pc), u.emu_stop()))
            c.u.reg_write(UC_M68K_REG_A6, pid)
            c.u.reg_write(UC_M68K_REG_D0, 0x6100)
            c.u.emu_start(0x40041e5c, RET, count=40)
            c.u.hook_del(hook)
            assert c.u.reg_read(UC_M68K_REG_D4) == 0x6100
        assert reached == [patched, original], (pid, [hex(x) for x in reached])
    print("PASS: native AMP classifies track and FX TRK CHO as sends before drawing")

def test_dials(m):
    # The disabled FX send still draws its own silhouette instead of the
    # empty-slot rectangle, independent of the retained send level.
    kit(m)
    m.call('chorus_toggle_route')  # PRE
    dotted = m.sym['chorus_cone_disabled_bits']
    empty = m.sym['chorus_cone_bits']
    masked = struct.unpack('>19I',m.read(dotted,76))
    outline = struct.unpack('>19I',m.read(empty,76))
    for x,(actual,original) in enumerate(zip(masked,outline)):
        keep = sum(1<<(31-y) for y in range(1,16,2) if y!=1 or x%2==0)
        assert actual == original & keep
    for level in (0,0x7f00):
        m.log.clear()
        m.call(0x40011e74,W,FX_SEND,level,1,2,FRAME,10,20)
        assert [x[0] for x in m.log] == ['bitmap','blit']
        assert m.log[0][1][1:4] == (19,17,dotted)
        assert m.log[1][1][2:4] == (10,20)
    m.call('chorus_toggle_route')
    for pid, kind, last in ((CHORUS_ID + 2, 'chorus_hpf_bits', 10), (CHORUS_ID + 3, 'chorus_width_bits', 4),
                            (SEND, 'chorus_cone_bits', 14), (INPUT_SEND, 'chorus_cone_bits', 14),
                            (FX_SEND, 'chorus_cone_bits', 14)):
        m.log.clear()
        m.call(0x40011e74, W, pid, 0x7f00, 1, 2, FRAME, 10, 20)
        (b, bargs), (c, cargs) = m.log
        assert b == 'bitmap' and c == 'blit' and cargs[0] == FRAME and cargs[2:4] == (10, 20)
        assert bargs[3] == m.sym[kind] + last * 19 * 4 and bargs[1:3] == (19, 17), kind   # full scale: last frame
    for pid, native in ((CHORUS_ID + 4, 0x4e), (CHORUS_ID + 5, 0x4f)):
        m.log.clear()
        m.call(0x40011e74, W, pid, 0x2000, 1, 2, FRAME, 10, 20)
        assert m.log[0][0] == 'stock_dial'
    m.log.clear()
    m.call(0x40011e74, W, 0x20, 0x2000, 1, 2, FRAME, 10, 20)                               # a stock ID
    assert [n for n, a in m.log] == ['stock_dial']
    print('PASS: dials: HPF, WDTH and CHO bitmaps; DEL/REV and stock IDs on the native dial')


def test_page_reload(m):
    """1.3.8: the native page reload (page key + NO, 4001e412) decodes the saved Kit into a temporary record and
    copies one native slot word per control, none of them the Chorus's. While page 25 reloads, the values decoded
    into a record other than the live one reach the live Kit when the page action ends."""
    BEGIN, END = 12, 13                                     # ST_NATIVE_PAGE_BEGIN/END (syntakt/native.h)
    native = m.cs['core:core_native_view']
    saved, edited = (0x100, 0x2000, 0x7f00, 0, 0x3000, 0x4000, 0x1000), (0x7f00, 0x500, 0x600, 0x700, 0, 0, 0x6400)
    raw, temp, pages = W + 0x3000, W + 0x18000, W + 0x5000          # temp: above the heap
    def setup(page):
        kit(m)
        for i, v in enumerate(saved): assert m.call(0x4000da32, W, CHORUS_ID + i, v, 0, 0) == 0
        m.u.mem_write(raw, bytes(0x9c))
        m.call(m.cs['core:core_fx_codec_notify'], 28, raw, KIT + 0xdce, 1)
        for i, v in enumerate(edited): assert m.call(0x4000da32, W, CHORUS_ID + i, v, 0, 0) == 0
        route = m.half(KIT + 0xdce)
        m.u.mem_write(VIEW, bytes(0x100)); m.w(pages, 21); m.w(pages + 4, 25)
        m.w(VIEW + 0x7c, pages); m.w(VIEW + 0x80, pages + 8); m.w(VIEW + 0x84, pages + 8); m.w(VIEW + 0x90, page)
        m.call(0x40042ce0, VIEW, FRAME)                     # REVERB's draw: the view that can show page 25
        m.u.mem_write(temp, bytes(0x1000))
        return route
    def reload():
        m.call(native, BEGIN, VIEW, 0)
        m.call(m.cs['core:core_fx_codec_notify'], 29, temp + 0xdce, raw, 1)   # the saved Kit, decoded aside
        m.call(native, END, 0, 0)
    values = lambda: [m.call(0x4000d94a, W, CHORUS_ID + i) for i in range(7)]
    route = setup(1); reload()
    assert values() == list(saved) and m.half(KIT + 0xdce) == route
    setup(0); reload()                                      # REVERB page 1 reloads: Chorus keeps its values
    assert values() == list(edited)
    setup(1)
    m.call(native, BEGIN, VIEW, 0); m.call(native, END, 0, 0)   # randomize, copy, paste: no decode, no change
    assert values() == list(edited)
    m.call(native, BEGIN, VIEW, 0)
    m.call(m.cs['core:core_fx_codec_notify'], 29, temp + 0xdce, raw, 0)        # failed decode: no change
    m.call(native, END, 0, 0)
    assert values() == list(edited)
    print('PASS: page reload of page 25 restores the saved settings; page 1, other page actions and failed decodes change nothing')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--core', type=Path, required=True)
    p.add_argument('--bank', type=Path, required=True)
    a = p.parse_args()
    m, stock = Machine(a.core, a.bank), Machine(a.core)
    test_bank_activation(a.core, a.bank)
    test_install_refusal(a.core, a.bank)
    init(m)
    test_sites(m, stock)
    test_metadata(m, stock)
    test_popup_labels(m, stock)
    test_values(m)
    test_codec(m)
    test_routing(m)
    test_routing_draw(m)
    test_routing_power_cycle(a.core, a.bank)
    test_pages(m)
    test_page_reload(m)
    test_amp(m, stock)
    test_dials(m)
    test_destinations(m, stock)
    print('ALL PASS; no device access')


if __name__ == '__main__':
    main()
