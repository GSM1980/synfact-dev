"""filter-st's MAIN module in Unicorn, over the stock MAIN image.

Installs the built module, then checks TYPE's range, its label and its graph
(the icons, TYPE's order and BASE/WDTH's RESO: test_st_filters_q_emu.py, on a
core and bank),
that the stock types keep the stock's text and picture, that a changed site or
an older core installs nothing, and that the OS's Sound decoder keeps the new
TYPE values. Integer code only (the AUDIO side: test_st_filters_cfbench.py).

  python tests/test_st_filters_emu.py --stock <Syntakt OS 1.42 .syx> [--show]
"""
import argparse, os, shutil, struct, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / 'mods/filter-st'
sys.path.insert(0, str(ROOT))
from elekloader import syx                                               # noqa: E402
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE   # noqa: E402
from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A7, UC_M68K_REG_D0, UC_M68K_REG_PC, UC_M68K_REG_SR  # noqa: E402

BASE, CODE, STACK, DATA, STOP = 0x40000400, 0x46100000, 0x48030000, 0x48040000, 0x4f000000
FORMAT_SLOT, STOCK_FORMAT, STOCK_GRAPH, CALL, TYPE_MAX, ANALOG_MAX = (
    0x41ba1e9c, 0x40078248, 0x4003a674, 0x400426fe, 0x4022e4e0, 0x4022e4ac)
SOUND_DECODE = 0x400a6ff6
LABEL_CALL, STOCK_LABEL, KNOB, Q = 0x40042364, 0x400f8bd0, 0x41ba05a0, 0x413
WIDTH_CALL, CELL_KIND, RELATIVE, TYPE_DIAL, STOCK_DIAL = 0x4004239e, 0x400424d4, 0x4001231e, 0x41ba1eac, 0x40070b3a
HOST = STOP + 0x400                                         # the host's services, one address each
NAMES = 'BP NO LP1 HP1 HP4 OB4 OB2 COMB VOWL BANK FOLD CRSH RING PHAS FLNG'.split()
STOCK_NAMES = ['LP', 'HP', 'EQ 1', 'EQ 2', 'EQ 3', 'EQ 4', 'EQ 5', 'OFF']


def build(cc):
    from elekloader.devices import syntakt
    tools = syntakt.DEVICE.toolchain
    cc = str(cc)
    pre = cc[:cc.lower().rindex('gcc')]                      # gcc.EXE on Windows
    with tempfile.TemporaryDirectory() as work:
        w = Path(work)
        subprocess.run([cc, *tools['cflags'], '-fno-jump-tables', '-I', str(ROOT / 'elekloader/sdk/include'), '-I', str(MOD),
                        '-c', str(MOD / 'main.c'), '-o', str(w / 'm.o')], check=True)
        subprocess.run([cc, *tools['cflags'], '-fno-jump-tables', '-I', str(ROOT / 'elekloader/sdk/include'), '-I', str(MOD),
                        '-c', str(MOD / 'q.c'), '-o', str(w / 'q.o')], check=True)
        subprocess.run([cc, *tools['cflags'], '-fno-jump-tables', '-I', str(ROOT / 'elekloader/sdk/include'), '-I', str(MOD),
                        '-c', str(MOD / 'pictures.c'), '-o', str(w / 'p.o')], check=True)
        subprocess.run([pre + 'as', *tools['asflags'], '-o', str(w / 's.o'), str(MOD / 'sites.s')], check=True)
        subprocess.run([pre + 'ld', '-o', str(w / 'm.elf'), '-Ttext=%#x' % CODE, '-e', 'filter_module', str(w / 'm.o'),
                        str(w / 'q.o'), str(w / 'p.o'), str(w / 's.o')], check=True)
        nm = subprocess.run([pre + 'nm', str(w / 'm.elf')], check=True, capture_output=True, text=True).stdout
        sym = {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
        subprocess.run([pre + 'objcopy', '-O', 'binary', str(w / 'm.elf'), str(w / 'm.bin')], check=True)
        return (w / 'm.bin').read_bytes(), sym


class Unit:
    def __init__(self, main, module, sym):
        self.sym, self.heap = sym, DATA + 0x1000
        u = self.u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        for at, size in ((0x40000000, 0x2000000), (0x46000000, 0x200000), (0x48000000, 0x400000), (STOP, 0x1000)):
            u.mem_map(at, size)
        u.mem_write(BASE, main)
        u.mem_write(CODE, module)
        self.put(TYPE_DIAL, STOCK_DIAL)
        self.put(FORMAT_SLOT, STOCK_FORMAT)                 # the OS's constructors have run
        self.put(KNOB - 8, 70, 71, 0, 0, 10)
        self.services = []
        def service(*_):
            self.services.append(u.reg_read(UC_M68K_REG_PC) - HOST); self._back(0)
        u.hook_add(UC_HOOK_CODE, service, begin=HOST, end=HOST + 0x3ff)
        for at in (0x4010394c, 0x40103952):                 # new, new[]
            u.hook_add(UC_HOOK_CODE, self._new, begin=at, end=at)
        for at in (0x40103958, 0x40103964, 0x4017e380):     # delete, bitmap release
            u.hook_add(UC_HOOK_CODE, lambda *_: self._back(0), begin=at, end=at)

    def put(self, at, *words): self.u.mem_write(at, struct.pack('>%dI' % len(words), *words))
    def word(self, at): return struct.unpack('>I', self.u.mem_read(at, 4))[0]

    def _back(self, value):
        sp = self.u.reg_read(UC_M68K_REG_A7)
        self.u.reg_write(UC_M68K_REG_PC, self.word(sp))
        self.u.reg_write(UC_M68K_REG_A7, sp + 4)
        self.u.reg_write(UC_M68K_REG_D0, value)

    def _new(self, u, at, size, _):
        n = self.word(u.reg_read(UC_M68K_REG_A7) + 4)
        p, self.heap = self.heap, self.heap + (n + 15 & ~15)
        assert self.heap < 0x48400000
        u.mem_write(p, bytes(n))
        self._back(p)

    def call(self, at, *args):
        at = self.sym.get(at, at)
        self.put(STACK, STOP, *(a & 0xffffffff for a in args))
        self.u.reg_write(UC_M68K_REG_SR, 0x2700)
        self.u.reg_write(UC_M68K_REG_A7, STACK)
        self.u.emu_start(at, STOP, count=4000000)
        assert self.u.reg_read(UC_M68K_REG_PC) == STOP, 'did not return'
        return self.u.reg_read(UC_M68K_REG_D0)

    def initialize(self, version=31):
        api, ui, host = DATA, DATA + 0x100, DATA + 0x200
        self.u.mem_write(DATA, bytes(0x400))
        # st_smz_api {version, ui}; st_machine_ui_api.host is found by the module's own offset.
        self.put(api, 1, ui)
        for i in range(0, 0x100, 4): self.put(ui + i, host)
        for i in range(0, 0x100, 4): self.put(host + i, HOST + i)
        self.put(host, version)
        return self.call(self.word(self.sym['filter_module'] + 4), api)

    def text(self, value):
        self.u.mem_write(DATA + 0x800, b'\xaa' * 16)
        self.call(self.word(FORMAT_SLOT), 0, value, DATA + 0x800)
        return bytes(self.u.mem_read(DATA + 0x800, 16)).split(b'\0')[0].decode()

    def graph(self, freq, reso, type_, entry=None, cell=(0, 1)):
        """The picture as 64 rows of 128, top first."""
        self.heap = DATA + 0x1000
        bitmap = DATA + 0xc00
        self.call(0x400f7242, bitmap, 128, 64)
        self.call(entry or self.word(CALL + 2), 0, bitmap, *cell, freq, reso, type_)
        bits = self.u.mem_read(self.word(bitmap + 16), 1024)
        columns = [int.from_bytes(bits[8 * x:8 * x + 8], 'big') for x in range(128)]
        return [''.join('#' if columns[x] >> 63 - y & 1 else '.' for x in range(128)) for y in range(64)][::-1]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stock', default=os.environ.get('SYNTAKT_STOCK'))
    p.add_argument('--cc', default=shutil.which('m68k-elf-gcc') or shutil.which('gcc', path=os.environ.get('SGDK_BIN')))
    p.add_argument('--show', action='store_true', help='print the graphs')
    a = p.parse_args()
    if not a.stock or not a.cc: raise SystemExit('SKIPPED: needs --stock and the m68k compiler')
    stock = bytes(syx.Syx.load(a.stock).section(3))
    module, sym = build(a.cc)

    u = Unit(stock, module, sym)
    before = bytes(u.u.mem_read(BASE, len(stock)))
    assert u.initialize(30) != 0 and bytes(u.u.mem_read(BASE, len(stock))) == before, 'an older core'
    for at, value in ((TYPE_MAX, 0x600), (FORMAT_SLOT, 0x40078208), (CALL + 2, 0x400394ea),
                      (LABEL_CALL + 2, 0x400f8bd4), (KNOB, 5), (KNOB - 4, 70), (WIDTH_CALL + 2, 0x4003a978),
                      (TYPE_DIAL, 0x40070b3e), (CELL_KIND, 0x0c810000), (CELL_KIND + 4, 0x008967e8),
                      (RELATIVE, 0x246f0034), (RELATIVE + 4, 0x282f0038)):
        v = Unit(stock, module, sym)
        v.put(at, value)
        was = bytes(v.u.mem_read(BASE, len(stock)))
        assert v.initialize() != 0 and bytes(v.u.mem_read(BASE, len(stock))) == was, 'a changed site'

    assert u.initialize() == 0
    after = bytes(u.u.mem_read(BASE, len(stock)))
    changed = {BASE + i for i in range(len(stock)) if after[i] != before[i]}
    sites = [(TYPE_MAX + 2, 1), (CALL + 2, 4), (LABEL_CALL + 2, 4), (WIDTH_CALL + 2, 4), (CELL_KIND, 6), (RELATIVE, 6)]
    assert changed <= {at + i for at, n in sites for i in range(n)}, 'only its sites'
    assert all(u.word(at + 2) in sym.values() for at in (CALL, LABEL_CALL, WIDTH_CALL, CELL_KIND, RELATIVE))
    assert u.word(TYPE_DIAL) == sym['filter_type_dial']
    assert u.word(KNOB) == Q and len(u.services) == 2, 'the knob, its provider and its interest'
    assert u.word(TYPE_MAX) == 22 << 8 and u.word(ANALOG_MAX) == 7 << 8
    assert u.initialize() != 0, 'twice'

    assert [u.text(t << 8) for t in range(23)] == STOCK_NAMES + NAMES
    assert u.text((22 << 8) + 255) == 'FLNG' and u.text(23 << 8) == 'OFF' and u.text(-256) == 'LP'

    # The stock's pictures for the stock types; for the new ones a curve inside the stock's frame.
    flat = u.graph(0x4000, 0x3000, 7, STOCK_GRAPH)
    inside = lambda rows: ''.join(row[21:71] for row in rows[64 - 23:64 - 8])
    assert sum(x == '#' for x in inside(flat)) == 50
    for t in range(8):
        for f, r in ((0, 0), (0x4000, 0x3000), (0x7f00, 0x7f00)):
            assert u.graph(f, r, t) == u.graph(f, r, t, STOCK_GRAPH), 'stock type %d' % t
    for t in range(8, 23):
        seen = set()
        for f in range(0, 0x8000, 0xaaa):
            for r in (0, 0x3000, 0x7f00):
                g = u.graph(f, r, t)
                blank = [row[:21] + ' ' * 50 + row[71:] if 64 - 23 <= i < 64 - 8 else row for i, row in enumerate(g)]
                assert blank == [row[:21] + ' ' * 50 + row[71:] if 64 - 23 <= i < 64 - 8 else row
                                 for i, row in enumerate(flat)], 'outside the frame'
                assert all(any(g[y][x] == '#' for y in range(64 - 23, 64 - 8)) for x in range(21, 71)), 'a gap'
                seen.add(inside(g))
        assert len(seen) > (2 if t in (10, 11) else 6), 'type %d does not follow its knobs' % t
        if a.show:
            pair = [u.graph(f, r, t) for f, r in ((0x1800, 0), (0x4000, 0x4000), (0x6800, 0x7f00))]
            print(NAMES[t - 8])
            for y in range(64 - 24, 64 - 7): print(' '.join(g[y][20:72] for g in pair))
    assert u.graph(0x4000, 0, 8, cell=(2, 0)) != u.graph(0x4000, 0, 7, cell=(2, 0))

    # The OS's own Sound decoder: TYPE (slot 1bh) is one raw word, not limited by the table.
    source, target = DATA + 0x100000, DATA + 0x110000
    table = [u.word(0x4023441c + 4 * i) for i in range(54)]
    at = table.index(0x1b) if 0x1b in table else None
    assert at is not None
    for t in (3, 8, 15, 22):
        u.u.mem_write(source, bytes(0x400))
        u.put(source + 4, 7)
        u.u.mem_write(source + 28 + 2 * at, struct.pack('>H', t << 8))
        u.call(SOUND_DECODE, target, source)
        assert struct.unpack('>H', u.u.mem_read(target + 20 + 2 * 0x1b, 2))[0] == t << 8, 'Sound TYPE %d' % t
    print('PASS: filter-st on MAIN: range, labels, graphs (15 types), stock pictures, refusals, Sound decode')


if __name__ == '__main__':
    main()
