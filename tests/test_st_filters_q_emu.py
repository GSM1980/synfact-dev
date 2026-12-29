"""BASE/WDTH's RESO, the icons and TYPE's order (filter-st) on a real core and
bank, MAIN side, in Unicorn.

The OS's own constructors lay out the FLTR pages; the module's real initializer
puts the RESO (Q here) on the free knob; then the native routines run as the UI and the audio
interrupt call them: the parameter's lookups, names, text and dial, the page's
label, the Sound setter and the encoder, the Sound codec, and the row's byte in
the block published to AUDIO, alone and under POLY's voice groups. The pictures
are whole FLTR pages by the OS's own routines (st_filter_pages.py), each
compared with the stock's; --show FILE.png writes them.

  python tests/test_st_filters_q_emu.py --core BUILD --bank BUILD/synfact-machines.smz4
"""
import argparse, struct
from pathlib import Path

from unicorn.m68k_const import UC_M68K_REG_A7, UC_M68K_REG_D2, UC_M68K_REG_D5, UC_M68K_REG_PC
from st_filter_pages import Screen, png
from test_st_chorus_ui_emu import CALLEE, Machine, SP, W

Q, Q_UI, RESO, WDTH = 0x413, 0x4fa, 60, 71
LAYOUT, CONSTRUCTOR = 0x41ba0580, (0x401944a2, 0x40194f82)      # the pages' part of the OS's static constructors
KNOB, LABEL_CALL, STOCK_LABEL = LAYOUT + 32, 0x40042364, 0x400f8bd0
TYPE, OFF, LAST, RELATIVE, SOUND_RELATIVE = 62, 7, 22, 0x40012316, 0x40014c48
MIRROR, STRIDE, SLOT_TYPE = 0x800021cc, 0x8e, 0x1b
PUBLISH = 3
PROXY, MODEL, SOUND, BLOCK, LIST = W + 0x100, W + 0x200, W + 0x400, W + 0x10000, W + 0x1e00


class Unit(Machine):
    def __init__(self, core, bank):
        super().__init__(core, bank)
        self.labels = []
        self.w(W, 3); self.w(W + 4, self.cs['core:core_machine_ui_api'])
        self.u.reg_write(UC_M68K_REG_A7, SP - 0x100)
        self.u.emu_start(*CONSTRUCTOR, count=100000)
        assert self.u.reg_read(UC_M68K_REG_PC) == CONSTRUCTOR[1]
        self.u.mem_write(0x41ba1e9c, struct.pack('>I', 0x40078248))      # TYPE's text and icon, a later constructor
        self.w(0x41ba1eac, 0x40070b3a)

    def code(self, u, pc, n, ctx):
        if pc == STOCK_LABEL:
            sp = u.reg_read(UC_M68K_REG_A7)
            self.labels.append(self.word(sp + 28)); self.ret(0); return
        super().code(u, pc, n, ctx)

    def start(self):
        return self.call(self.word(self.sym['filter_module'] + 4), W)

    def listen(self, *names):
        for i, name in enumerate(names): self.w(LIST + 4 * i, self.sym[name])
        self.w(LIST + 4 * len(names), 0)
        self.w(self.cs['core:events'] + 11 * 8, LIST)
        self.call(self.cs['core:core_native_initialize'])


def refusals(core, bank):
    for at, value in ((KNOB, 5), (KNOB - 4, 70), (LABEL_CALL + 2, 0x400f8bd4), (0x400423a0, 0x4003a978),
                      (0x400424d8, 0x008967e8), (0x4001231e, 0x246f0034), (0x41ba1eac, 0x40070b3e)):
        m = Unit(core, bank)
        m.w(at, value)
        image = lambda: (m.read(LAYOUT, 44), m.read(0x40042300, 0x500), m.read(0x4022e4d8, 16), m.read(0x41ba1e7c, 84),
                         m.read(0x40012316, 32))
        was = image()
        assert m.start() != 0 and image() == was, 'a changed site %#x' % at


def parameter(m, stock):
    assert m.call(0x400a5cc2, Q) == 0, 'slot'
    assert m.call(0x400a5ce4, Q) == stock.call(0x400a5ce4, RESO), 'owner'
    assert m.call(0x400a63e2, Q) == Q_UI and m.call(0x400a63c6, Q_UI) == Q
    assert m.call(0x4007ba2a, Q) == m.call(0x4007ba2a, RESO), 'encoder policy'
    names = m.string(m.call(0x40012b24, 0, Q)), m.string(m.call(0x40013730, W, Q))
    assert names == ('RESO', 'Base/Width Reso'), names
    # its text is RESO's
    for value in (0, 0x100, 0x4080, 0x7f00):
        got = []
        for id in (Q, RESO):
            m.log.clear(); m.call(0x4007bbe2, id, value); got.append([(n, a[:3]) for n, a in m.log])
        assert got[0] == got[1] and got[0], 'text of %#x' % value
    for id in (RESO, WDTH, 62, 5, 72): assert m.call(0x400a5cc2, id) == stock.call(0x400a5cc2, id)


def store(m):
    """The page's own setter and encoder step, on a Sound model."""
    m.w(PROXY, 0x401c3d4c); m.w(PROXY + 0x10, MODEL)
    m.w(MODEL, 0x401c6494); m.w(MODEL + 0x10, SOUND)
    m.u.mem_write(SOUND, bytes(0x200)); m.u.mem_write(MIRROR, bytes(13 * STRIDE))
    for track in (0, 5, 7):
        m.u.mem_write(MIRROR, bytes(13 * STRIDE)); m.u.mem_write(SOUND, bytes(0x200))
        m.call(0x40013304, PROXY, Q, 0x4500, track, 0, 0)
        assert m.half(SOUND + 20) == 0x4500 and m.half(MIRROR + track * STRIDE) == 0x4500, 'track %d' % track
        rest = m.read(SOUND, 20) + m.read(SOUND + 22, 0x1ea)
        assert not any(rest), 'only word 0'
    # RESO, same call: its own word
    m.call(0x40013304, PROXY, RESO, 0x1200, 2, 0, 0)
    assert m.half(SOUND + 20) == 0x4500 and m.half(SOUND + 20 + 2 * m.call(0x400a5cc2, RESO)) == 0x1200


def codec(m):
    encoded, sound, back = W + 0x12000, W + 0x13000, W + 0x14000
    source = bytearray(0x123)
    m.u.mem_write(sound, bytes(source))
    for value in (0, 0x100, 0x5a00, 0x7f00):
        m.u.mem_write(sound + 20, struct.pack('>H', value))
        assert m.call(0x400a73de, encoded, sound, 0) & 255
        m.u.mem_write(back, b'\xa5' * 0x123)
        assert m.call(0x400a6ff6, back, encoded) & 255
        assert m.half(back + 20) == value, 'Sound word 0: %#x became %#x' % (value, m.half(back + 20))


def publish(m):
    """The last look at the block: Q in TYPE's low byte of the eight digital rows."""
    row = lambda t: BLOCK + 28 + 2 * SLOT_TYPE + t * STRIDE
    args = W + 0x1d00
    m.w(args, BLOCK)
    def run():
        m.u.mem_write(BLOCK, b'\x5a' * (13 * STRIDE + 64))
        before = m.read(BLOCK, 13 * STRIDE + 64)
        m.call(m.cs['core:core_native'], PUBLISH, args)
        after = m.read(BLOCK, 13 * STRIDE + 64)
        changed = {BLOCK + i for i in range(len(after)) if after[i] != before[i]}
        return [after[row(t) + 1 - BLOCK] for t in range(8)], changed
    for t in range(12): m.u.mem_write(MIRROR + t * STRIDE, bytes([10 + t, 0xff]))
    got, changed = run()
    assert got == list(range(10, 18)) and changed == {row(t) + 1 for t in range(8)}, got
    return run


def label(m):
    """FLTR 2's label call, with the page's loop state: the ID, made 0 past the OS's, and the knob."""
    target, text = m.word(LABEL_CALL + 2), W + 0x1f80
    m.u.mem_write(text, b'ERR\0')
    for id, knob, want in ((0, 6, 'RESO'), (0, 4, 'ERR'), (71 * 52, 6, 'ERR'), (71 * 52, 5, 'ERR')):
        m.labels.clear()
        m.call(target, 0, 0, 1, 2, 2, 0, text, regs={UC_M68K_REG_D2: id, UC_M68K_REG_D5: knob})
        assert [m.string(a) for a in m.labels] == [want], (id, knob)


def type_order(m, stock):
    """TYPE's knob: LP HP EQ1..5, the new types, OFF. Every other parameter as the stock's."""
    for s in (m, stock): s.w(PROXY, 0x401c3d4c); s.w(PROXY + 0x10, MODEL)
    def step(s, at, id, value, delta):
        s.u.reg_write(UC_M68K_REG_A7, 0x4b080000)
        marks = {r: 0x1230000 + i for i, r in enumerate(CALLEE)}
        for r, v in marks.items(): s.u.reg_write(r, v)
        got = s.run(at, PROXY, id, value, delta)
        assert all(s.u.reg_read(r) == v for r, v in marks.items()), 'registers'
        return got if got < 1 << 31 else got - (1 << 32)
    turn = [*range(OFF), *range(OFF + 1, LAST + 1), OFF]
    for at in (RELATIVE, SOUND_RELATIVE):
        for sign, way in ((1, turn), (-1, turn[::-1])):
            seen = [way[0]]
            for _ in range(LAST + 3): seen.append(step(m, at, TYPE, seen[-1] << 8, sign << 8) >> 8)
            assert seen == way + [way[-1]] * 3, seen
        for i, t in enumerate(turn):                        # fast turns
            for n in (-30, -8, -3, 3, 8, 30):
                assert step(m, at, TYPE, t << 8, n << 8) == turn[max(0, min(LAST, i + n))] << 8
        for t in range(6): assert step(m, at, TYPE, t << 8, 0x100) == step(stock, at, TYPE, t << 8, 0x100)
        assert step(m, at, TYPE, 99 << 8, 0) == OFF << 8 and step(m, at, TYPE, -256, 0) == 0
        for id in (58, 60, 61, 63, 69, 70, 71, 1, 5, 504):
            for value in (0, 0x100, 0x4000, 0x7f00):
                for n in (-0x7000, -0x100, -1, 0, 1, 0x100, 0x7000):
                    assert step(m, at, id, value, n) == step(stock, at, id, value, n), (id, value, n)


def pictures(core, bank, show):
    stock, m = Screen(core, bank), Screen(core, bank)
    assert m.run(m.word(m.sym['filter_module'] + 4), W) == 0
    base = {65: 0x2000, 64: 0x1000, 66: 0x4000, 67: 0x3000, 58: 0x4000, 60: 0x2800, 68: 0x5000}
    fltr1 = lambda s, t, **k: s.page(10, {**base, TYPE: t << 8}, **k)
    fltr2 = lambda s, b, w, q, locked=True: s.page(11, {63: 0x100, 69: 0x4000, 70: b << 8, 71: w << 8, Q: q << 8}, locked)
    def differ(a, b): return {(x, y) for y in range(64) for x in range(128) if a[y][x] != b[y][x]}
    icon = {(x, y) for x in range(72, 99) for y in range(39, 58)}               # the cell of knob G
    value = {(x, y) for x in range(72, 99) for y in range(58, 64)}              # its value under it
    graph = {(x, y) for x in range(21, 72) for y in range(40, 57)}              # inside the two cells' frame
    shot = lambda rows, area: ''.join(rows[y][x] for x, y in sorted(area))

    # TYPE: the stock's page for its eight, an icon of its own for each new one
    for t in range(OFF + 1):
        for locked in (True, False): assert fltr1(m, t, locked=locked) == fltr1(stock, t, locked=locked), t
    off, icons, shown = fltr1(stock, OFF), {shot(fltr1(stock, t), icon) for t in range(OFF + 1)}, []
    for t in range(OFF + 1, LAST + 1):
        shown.append(fltr1(m, t)); icons.add(shot(shown[-1], icon))
        assert differ(shown[-1], off) <= icon | value | graph, 'type %d draws elsewhere' % t
    assert len(icons) == LAST + 1, 'an icon twice'

    # RESO's icon and the graph's peaks
    for b, w in ((30, 60), (0, 60), (40, 127), (0, 127), (50, 8), (120, 7), (127, 0), (0, 0)):
        was = fltr2(stock, b, w, 0)
        assert not differ(fltr2(m, b, w, 0), was) - icon - value, 'with RESO 0 the stock\'s graph'
        high = 0
        for q in range(0, 128, 9 if (b, w) != (30, 60) else 1):
            now = fltr2(m, b, w, q)
            assert differ(now, was) <= icon | value | graph, (b, w, q)
            change = differ(now, was) & graph
            top = max([0] + [57 - y for x, y in change if now[y][x] == '#'])
            assert top >= high, 'the peaks grow'
            high = top
            if (b, w) == (0, 127): assert not change, 'no cutoff in use, no peak'
        assert (b, w) == (0, 127) or high, (b, w)
    dial = [shot(fltr2(m, 30, 60, q), icon) for q in range(128)]
    frames = [dial[0]] + [b for a, b in zip(dial, dial[1:]) if a != b]
    assert len(frames) == len(set(frames)) == 9, '%d frames' % len(frames)
    # a held trig without locks: the stock's graph, and RESO's cross and name
    held, was = fltr2(m, 30, 60, 127, False), fltr2(stock, 30, 60, 0, False)
    change = differ(held, was)
    assert change and all(76 <= x < 95 and y >= 44 for x, y in change), 'only its cross and name'
    if show:
        png(show, [fltr2(m, 30, 60, q) for q in (0, 16, 40, 64, 96, 127)] + [fltr2(m, 0, 60, 127), fltr2(m, 40, 127, 127), held] + shown)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--core', type=Path, required=True); p.add_argument('--bank', type=Path, required=True)
    p.add_argument('--show', type=Path, help='write the pages to this PNG')
    a = p.parse_args()
    core = a.core / 'main.bin' if a.core.is_dir() else a.core
    stock = Machine(core)
    refusals(core, a.bank)
    m = Unit(core, a.bank)
    before = m.read(0x41ba039c - 88, 44 * 44)
    assert struct.unpack('>9I', m.read(LAYOUT + 8, 36))[5:8] == (WDTH, 0, 0), 'the free knob'
    assert m.start() == 0
    after = m.read(0x41ba039c - 88, 44 * 44)
    at = KNOB - (0x41ba039c - 88)
    assert after[:at] == before[:at] and after[at + 4:] == before[at + 4:] and m.word(KNOB) == Q, 'one cell'
    m.listen('filter_native')
    parameter(m, stock); store(m); codec(m); run = publish(m); label(m)
    before = Screen(core, a.bank)
    after = Screen(core, a.bank); assert after.run(after.word(after.sym['filter_module'] + 4), W) == 0
    type_order(after, before); pictures(core, a.bank, a.show)
    if 'poly_native' in m.sym:
        groups = (0, 0, 0, 3, 3, 5, 6, 6)
        for order in (('filter_native', 'poly_native'), ('poly_native', 'filter_native')):
            m.listen(*order)
            m.u.mem_write(m.sym['poly_post_map'], bytes(groups) + bytes(range(8, 13)))
            m.w(m.sym['poly_shared_mask'], 0b11010110)
            got, _ = run()
            assert got == [10 + o for o in groups], (order, got)
            m.w(m.sym['poly_shared_mask'], 0)
        print('  a voice group plays its owner\'s Q, whatever the order of the modules')
    print('PASS: BASE/WDTH RESO on MAIN: knob, lookups, names, text, label, setter, codec, published byte, refusals;'
          ' 15 icons, RESO\'s icon and peaks, TYPE\'s order')


if __name__ == '__main__':
    main()
