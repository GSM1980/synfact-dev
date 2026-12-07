"""Build Microtune with the device's ColdFire flags and run it in Unicorn.

Checks host API 25 registration, SETTINGS, preferences, scale interpolation,
absolute A4, POLY ownership and detune. The host API is a test double.
"""
import argparse, math, os, shutil, struct, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / 'mods/microtune-st'
sys.path.insert(0, str(ROOT))

from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE   # noqa: E402
from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A7, UC_M68K_REG_D0, UC_M68K_REG_SR  # noqa: E402

CODE, DATA, STOP = 0x46100000, 0x48000000, 0x46fffff0
ITEM = 0x44123456          # the OS passes the MenuItem pointer between the storage and the amount
PITCH_API, HOST, UI, API, ENABLE = (DATA + o for o in (0x100, 0x300, 0x400, 0x500, 0x600))
ADDITEM, VIEW, PREFS, PERSIST = DATA + 0x700, DATA + 0x800, DATA + 0xa00, DATA + 0xb00
PITCHES, OWNERS, DETUNE, SUBSCRIBE = (DATA + o for o in (0xc00, 0xd00, 0xe00, 0xf00))
MENU, MANAGER, ALLOCATION = DATA + 0x1000, DATA + 0x1300, DATA + 0x1600
LIST_VTABLE = DATA + 0x1900
TOKEN = 4
IDENTITY = bytes(range(12))
MID_A = 69 << 16
HIGH = 127 << 16


def build(cc):
    from elekloader.devices import syntakt
    flags = syntakt.DEVICE.toolchain['cflags']
    w = Path(tempfile.mkdtemp())
    subprocess.run([cc, *flags, '-fno-jump-tables', '-I', str(ROOT / 'elekloader/sdk/include'), '-I', str(MOD),
                    '-c', str(MOD / 'main.c'), '-o', str(w / 'm.o')], check=True)
    pre = cc.removesuffix('.exe')[:-3]
    subprocess.run([pre + 'ld', '-o', str(w / 'm.elf'), '-Ttext=%#x' % CODE, '-e', 'microtune_module', str(w / 'm.o')],
                   check=True)
    nm = subprocess.run([pre + 'nm', str(w / 'm.elf')], check=True, capture_output=True, text=True).stdout
    sym = {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
    subprocess.run([pre + 'objcopy', '-O', 'binary', str(w / 'm.elf'), str(w / 'm.bin')], check=True)
    return (w / 'm.bin').read_bytes(), sym


class Unit:
    def __init__(self, image, sym):
        self.sym, self.u = sym, Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u = self.u
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        for at, n in ((0x40000000, 0x200000), (0x43b00000, 0x100000), (0x46000000, 0x1000000), (DATA, 0x10000), (0x80000000, 0x10000)):
            u.mem_map(at, n)
        u.mem_write(CODE, image)
        self.interest, self.subscriptions, self.invalidated, self.rows = [], [], [], []
        self.prefs, self.pref_calls = {}, []
        self.menu_calls = []
        self.menu_allocation = ALLOCATION
        u.mem_write(OWNERS, IDENTITY)
        for at, fn in ((SUBSCRIBE, self._subscribe), (ENABLE, self._enable),
                       (0x400ffe22, self._invalidate), (ADDITEM, self._additem),
                       (PREFS, self._prefs), (0x4010394c, self._new_menu),
                       (0x400f53e0, self._list_init), (0x400ffcb8, self._opaque),
                       (0x400f9d4c, self._select), (0x40100d86, self._push),
                       (0x4016dfac, self._drop)):
            u.mem_write(at, b'\x4e\x75')
            u.hook_add(UC_HOOK_CODE, fn, begin=at, end=at)

    def _invalidate(self, u, at, size, _):
        self.invalidated.append(struct.unpack('>I', u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 4))[0])

    def _prefs(self, u, at, size, _):           # preferences(key, words, count, write): 1 found/ok, 0 absent
        key, v, n, write = struct.unpack('>4I', u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 16))
        self.pref_calls.append((key, n, write))
        if write:
            self.prefs[key] = list(struct.unpack('>%dI' % n, u.mem_read(v, 4 * n)))
            r = 1
        elif key in self.prefs and len(self.prefs[key]) == n:      # the core: another length reads as absent
            u.mem_write(v, struct.pack('>%dI' % n, *self.prefs[key]))
            r = 1
        else:
            r = 0
        u.reg_write(UC_M68K_REG_D0, r)

    def _additem(self, u, at, size, _):
        menu, row = struct.unpack('>2I', u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 8))
        self.rows.append((menu, struct.unpack('>4I', u.mem_read(row, 16))))

    def _args(self, n):
        return struct.unpack('>%dI' % n, self.u.mem_read(self.u.reg_read(UC_M68K_REG_A7) + 4, n * 4))

    def _new_menu(self, u, at, size, _):
        self.menu_calls.append(('new', *self._args(1)))
        u.reg_write(UC_M68K_REG_D0, self.menu_allocation)

    def _list_init(self, u, at, size, _):
        view, title, *geometry = self._args(9)
        assert bytes(u.mem_read(title, 11)) == b'MICRO TUNE\0'
        u.mem_write(view + 0x38, struct.pack('>I', LIST_VTABLE + 8))
        u.mem_write(LIST_VTABLE, struct.pack('>19I', *range(19)))
        self.menu_calls.append(('list', view, *geometry))

    def _opaque(self, u, at, size, _):
        self.menu_calls.append(('opaque', *self._args(2)))

    def _select(self, u, at, size, _):
        self.menu_calls.append(('select', *self._args(3)))

    def _push(self, u, at, size, _):
        manager, pair, flags = self._args(3)
        shared = struct.unpack('>2I', u.mem_read(pair, 8))
        assert struct.unpack('>4I', u.mem_read(shared[1], 16)) == (0x401c9910, 1, 1, ALLOCATION + 16)
        self.menu_calls.append(('push', manager, *shared, flags))

    def _drop(self, u, at, size, _):
        pointer, = self._args(1)
        assert struct.unpack('>I', u.mem_read(pointer, 4))[0] == ALLOCATION
        self.menu_calls.append(('drop',))

    def text(self, fn):
        return bytes(self.u.mem_read(self.call(self.sym[fn], []), 24)).split(b'\0')[0].decode()

    def _subscribe(self, u, at, size, _):
        sp = u.reg_read(UC_M68K_REG_A7)
        self.subscriptions.append(struct.unpack('>I', u.mem_read(sp + 4, 4))[0])
        u.reg_write(UC_M68K_REG_D0, TOKEN)

    def _enable(self, u, at, size, _):
        sp = u.reg_read(UC_M68K_REG_A7)
        self.interest.append(struct.unpack('>2I', u.mem_read(sp + 4, 8)))

    def call(self, fn, args):
        u = self.u
        sp = 0x46f00000 - 4 * len(args) - 4
        u.mem_write(sp, struct.pack('>%dI' % (len(args) + 1), STOP, *args))
        u.reg_write(UC_M68K_REG_SR, 0x2000)          # supervisor, as the OS (the module masks IRQs around native_interest);
        u.reg_write(UC_M68K_REG_A7, sp)              # set first: it swaps the stack pointers
        u.emu_start(fn, STOP, count=200000)
        return u.reg_read(UC_M68K_REG_D0)

    def pitch(self, values, detune=None):
        assert len(values) == 12
        self.u.mem_write(PITCHES, struct.pack('>12i', *values))
        if detune is not None:
            self.u.mem_write(DETUNE, struct.pack('>12i', *detune))
        if self.interest and self.interest[-1][1]:
            self.call(self.subscriptions[0], [PITCHES, OWNERS, DETUNE if detune is not None else 0])
        return list(struct.unpack('>12i', self.u.mem_read(PITCHES, 48)))


def offsets(cc):
    """Target-compiled offsets for the UI, pitch and persistence services."""
    w = Path(tempfile.mkdtemp())
    src = w / 'o.c'
    src.write_text('#include <syntakt/modules.h>\n#include <syntakt/host.h>\n'
                   'const unsigned int o[4]={__builtin_offsetof(struct st_machine_ui_api,host),'
                   '__builtin_offsetof(struct st_machine_host_api,pitch),'
                   '__builtin_offsetof(struct st_machine_host_api,additem),'
                   '__builtin_offsetof(struct st_machine_host_api,persistence)};\n')
    subprocess.run([cc, '-mcpu=5475', '-I', str(ROOT / 'elekloader/sdk/include'), '-c', str(src), '-o', str(w / 'o.o')],
                   check=True)
    subprocess.run([cc.removesuffix('.exe')[:-3] + 'objcopy', '-O', 'binary', '-j', '.rodata',
                    str(w / 'o.o'), str(w / 'o.bin')], check=True)
    return struct.unpack('>4I', (w / 'o.bin').read_bytes()[:16])



NAMES = ['OFF', '12-TET', 'JUST MAJOR', 'JUST MINOR', 'PYTHAGOREAN', 'MEANTONE 1/4', 'WERCKM. III', 'KIRNB. III',
         'VALLOTTI', 'ARABIC RAST', 'POOLE ROD12']
NOTES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B']


def factory():
    import re
    t = (MOD / 'tunings.h').read_text()
    rows = re.findall(r'\{([-0-9, ]+)\}, /\*', t)
    return [[int(x) for x in r.split(',')] for r in rows]


def q16(t):
    a = abs(t)
    q = (a * 8389 + 64) >> 7
    return -q if t < 0 else q


def ref(off, root, p):
    """tune.h's mt_map, in Python integers (C's truncating % fixed up as there)."""
    if not any(off):
        return p
    q = [q16(max(-1000, min(1000, o))) for o in off]
    q.append(q[0])
    semi, frac = p >> 16, p & 0xffff
    k = (semi - root) % 12
    a, d = q[k], q[k + 1] - q[k]
    prod = d * (frac >> 4)
    return p + a + (prod >> 12)


SWEEP = [(48 + t) << 16 for t in range(12)]
SWEEP2 = [(60 << 16) + 0x8000, (61 << 16) + 0x1234, (35 << 16) + 0xffff, -(3 << 16) + 7, 0, 127 << 16,
          (72 << 16) + 0x4000, (59 << 16) + 0xc000, (64 << 16) + 1, (71 << 16) + 0xfff0, (55 << 16), (66 << 16) + 0x8001]


def start(image, sym, offs, version=25, stored=None, stored_a4=None, pitch_api=True):
    u = Unit(image, sym)
    if stored is not None:
        u.prefs[4] = list(stored)
    if stored_a4 is not None:
        u.prefs[5] = [stored_a4]
    desc = struct.unpack('>4I', image[sym['microtune_module'] - CODE:sym['microtune_module'] - CODE + 16])
    u.u.mem_write(HOST, struct.pack('>I', version) + b'\0' * 0x100)
    if pitch_api:
        u.u.mem_write(HOST + offs[1], struct.pack('>I', PITCH_API))
        u.u.mem_write(PITCH_API, struct.pack('>3I', SUBSCRIBE, ENABLE, OWNERS))
    u.u.mem_write(HOST + offs[2], struct.pack('>I', ADDITEM))
    if version >= 20:
        u.u.mem_write(HOST + offs[3], struct.pack('>I', PERSIST))
        u.u.mem_write(PERSIST, struct.pack('>6I', 1, 0, 0, 0, 0, PREFS))
    u.u.mem_write(UI, b'\0' * 0x40)
    u.u.mem_write(UI + offs[0], struct.pack('>I', HOST))
    u.u.mem_write(API, struct.pack('>2I', 1, UI))
    u.rc = u.call(desc[1], [API])
    u.desc = desc
    return u


def expected(offsets, root, pitch, hz=440):
    a4 = round(12 * math.log2(hz / 440) * 65536)
    return ref(offsets, root, pitch) + a4 - (ref(offsets, root, MID_A) - MID_A)


def press(u, name, *args):
    u.call(u.sym[name], [DATA + 0x900, *args])


def check_init(image, sym, offs):
    for version in (10, 21, 23, 24):
        u = start(image, sym, offs, version)
        assert u.rc == 1 and not u.subscriptions and not u.interest, version
    assert start(image, sym, offs, pitch_api=False).rc == 1
    u = start(image, sym, offs)
    assert u.rc == 0 and u.subscriptions == [sym['mt_pitch']] and not u.interest
    assert u.desc[3] == 1
    u.call(sym['mt_settings'], [MENU])
    assert u.rows == [(MENU, tuple(sym[s] for s in ('mt_menu_label', 'mt_open_menu',
                                                    'mt_menu_icon', 'mt_menu_change')))]
    assert u.text('mt_menu_text') == 'MICRO TUNE'
    assert not u.menu_calls
    u.u.mem_write(DATA + 0x900, struct.pack('>I', MENU))
    u.u.mem_write(MENU + 0x64, struct.pack('>I', MANAGER))
    u.menu_allocation = 0
    press(u, 'mt_open_menu', ITEM)
    assert u.menu_calls == [('new', 16 + 0x1c0)] and len(u.rows) == 1
    u.menu_calls.clear()
    u.menu_allocation = ALLOCATION
    press(u, 'mt_open_menu', ITEM)
    view = ALLOCATION + 16
    names = ('tuning', 'root', 'tracks', 'a4')
    assert u.rows[1:] == [
        (view, tuple(sym[s] for s in (f'mt_{key}_label', f'mt_{key}_select',
                                           'mt_draw', f'mt_{key}_change')))
        for key in names
    ]
    assert u.menu_calls == [('new', 16 + 0x1c0), ('list', view, 128, 0, 0, 127, 53, 10, 1),
                            ('opaque', view + 0x38, 1), ('select', view, 0, 0),
                            ('push', MANAGER, view + 0x38, ALLOCATION, 0), ('drop',)]
    assert struct.unpack('>I', u.u.mem_read(view + 0x84, 4))[0] == 17
    expected_vtable = list(range(19))
    expected_vtable[6] = sym['mt_draw_menu']
    assert struct.unpack('>19I', u.u.mem_read(sym['mt_list_vtable'], 76)) == tuple(expected_vtable)
    print('init: API 25, pitch disabled, one SETTINGS row opens a native list with four controls')


def check_map(image, sym, offs):
    u = start(image, sym, offs)
    u.u.mem_write(DATA + 0x900, struct.pack('>I', VIEW))
    assert u.text('mt_tuning_text') == 'TUNING: OFF' and u.pitch(SWEEP2) == SWEEP2
    for name, offsets in zip(NAMES[1:], factory()):
        press(u, 'mt_tuning_select')
        assert u.text('mt_tuning_text') == 'TUNING: ' + name
        for root, note in enumerate(NOTES):
            assert u.text('mt_root_text') == 'TUNE ROOT: ' + note
            for values in (SWEEP, SWEEP2):
                out = u.pitch(values)
                want = values if name == '12-TET' else [expected(offsets, root, p) for p in values]
                assert out == want, (name, root, out, want)
            assert u.pitch([MID_A] * 12) == [MID_A] * 12
            press(u, 'mt_root_select')
    assert len(u.invalidated) == 10 * 13 and set(u.invalidated) == {VIEW + 0x38}
    press(u, 'mt_tuning_select')
    assert u.text('mt_tuning_text') == 'TUNING: OFF' and u.pitch(SWEEP) == SWEEP
    press(u, 'mt_tuning_change', ITEM, 0xffffffff)
    assert u.text('mt_tuning_text') == 'TUNING: POOLE ROD12'
    press(u, 'mt_tuning_change', ITEM, 1)
    assert u.text('mt_tuning_text') == 'TUNING: OFF'
    press(u, 'mt_root_change', ITEM, 0xffffffff)
    assert u.text('mt_root_text') == 'TUNE ROOT: B'
    press(u, 'mt_root_change', ITEM, 1)
    assert u.text('mt_root_text') == 'TUNE ROOT: C'
    assert u.interest == [(TOKEN, 1), (TOKEN, 0), (TOKEN, 1), (TOKEN, 0)]
    print('map: 10 tunings x 12 roots, fractional pitches, absolute A4, OFF and 12-TET identity')


def check_tracks(image, sym, offs):
    offsets = factory()[1]
    u = start(image, sym, offs, stored=[2, 0, 0xfff])
    u.u.mem_write(DATA + 0x900, struct.pack('>I', VIEW))
    assert u.text('mt_tracks_text') == 'TRACKS: ALL ON'
    u.u.mem_write(OWNERS, bytes([0, 0, 0, *range(3, 12)]))
    press(u, 'mt_tracks_change', ITEM, 1)  # ALL -> master T1
    assert u.text('mt_tracks_text') == 'TRACKS: T1 ON'
    press(u, 'mt_tracks_select')
    assert u.text('mt_tracks_text') == 'TRACKS: T1 OFF'
    assert u.pitch(SWEEP) == SWEEP[:3] + [expected(offsets, 0, p) for p in SWEEP[3:]]
    before = len(u.pref_calls)
    press(u, 'mt_tracks_change', ITEM, 1)  # T2 follows T1
    assert u.text('mt_tracks_text') == 'TRACKS: T2 T1 OFF'
    assert len(u.pref_calls) == before and u.invalidated[-1] == VIEW + 0x38
    press(u, 'mt_tracks_select')
    assert u.text('mt_tracks_text') == 'TRACKS: T2 T1 ON' and u.prefs[4] == [2, 0, 0xfff]
    bias = [-3277, 0, 3277, *[0] * 9]
    base = [(64 << 16) + 16384] * 12
    values = [p + d for p, d in zip(base, bias)]
    got = u.pitch(values, bias)
    assert got[:3] == [expected(offsets, 0, base[0]) + d for d in bias[:3]]
    assert got[3:] == [expected(offsets, 0, p) for p in values[3:]]
    # Grouping changes take effect with the same stored selection and no registration change.
    press(u, 'mt_tracks_select')
    assert u.pitch(values, bias)[:3] == values[:3]
    u.u.mem_write(OWNERS, IDENTITY)
    assert u.pitch(base)[1:3] == [expected(offsets, 0, p) for p in base[1:3]]
    for _ in range(11):
        press(u, 'mt_tracks_change', ITEM, 1)
    assert u.text('mt_tracks_text') == 'TRACKS: ALL SOME'
    press(u, 'mt_tracks_select')
    assert u.text('mt_tracks_text') == 'TRACKS: ALL ON'
    press(u, 'mt_tracks_select')
    assert u.text('mt_tracks_text') == 'TRACKS: ALL OFF' and u.pitch(SWEEP) == SWEEP
    assert u.interest == [(TOKEN, 1), (TOKEN, 0)]
    print('tracks: owners select whole groups, slaves follow the master, UNISON intervals kept, ALL turns off')


def check_a4(image, sym, offs):
    u = start(image, sym, offs)
    assert u.text('mt_a4_text') == 'A4: 440 HZ' and not u.interest
    press(u, 'mt_a4_change', ITEM, 0xffffffff)
    assert u.text('mt_a4_text') == 'A4: 439 HZ'
    assert u.pitch(SWEEP) == [expected(factory()[0], 0, p, 439) for p in SWEEP]
    assert u.prefs[5] == [439] and u.pref_calls[-1] == (5, 1, 1) and 4 not in u.prefs
    anchored = start(image, sym, offs, stored=[2, 0, 0xfff], stored_a4=432)
    bias = [-2000, 2000, *[0] * 10]
    center = MID_A + round(12 * math.log2(432 / 440) * 65536)
    assert anchored.pitch([MID_A + d for d in bias], bias) == [center + d for d in bias]
    assert anchored.pitch([0, HIGH] * 6) == [expected(factory()[1], 0, p, 432) for p in [0, HIGH] * 6]
    for _ in range(50):
        press(u, 'mt_a4_change', ITEM, 1)
    assert u.text('mt_a4_text') == 'A4: 480 HZ' and u.pitch([HIGH] * 12)[0] > HIGH
    for _ in range(90):
        press(u, 'mt_a4_change', ITEM, 0xffffffff)
    assert u.text('mt_a4_text') == 'A4: 400 HZ' and u.pitch([0] * 12)[0] < 0
    press(u, 'mt_a4_select')
    assert u.text('mt_a4_text') == 'A4: 440 HZ' and u.prefs[5] == [440]
    assert u.interest == [(TOKEN, 1), (TOKEN, 0)] * 3
    print('A4: 400-480 Hz, anchored with unequal scale and detune, signed excursions and reset')


def check_prefs(image, sym, offs):
    u = start(image, sym, offs)
    assert u.pref_calls == [(4, 3, 0), (5, 1, 0)]
    press(u, 'mt_tuning_change', ITEM, 0xffffffff)
    press(u, 'mt_root_change', ITEM, 1)
    press(u, 'mt_tracks_change', ITEM, 1)
    press(u, 'mt_tracks_select')
    press(u, 'mt_a4_change', ITEM, 1)
    assert u.prefs == {4: [10, 1, 0xffe], 5: [441]}
    v = start(image, sym, offs, stored=u.prefs[4], stored_a4=u.prefs[5][0])
    assert v.text('mt_tuning_text') == 'TUNING: POOLE ROD12' and v.text('mt_root_text') == 'TUNE ROOT: C#'
    assert v.pitch(SWEEP) == SWEEP[:1] + [expected(factory()[9], 1, p, 441) for p in SWEEP[1:]]
    assert v.interest == [(TOKEN, 1)]
    for bad in ([11, 0, 0xfff], [3, 12, 0xfff], [3, 0, 0x1000], [5, 3]):
        w = start(image, sym, offs, stored=bad, stored_a4=481)
        assert w.pitch(SWEEP) == SWEEP and not w.interest
    print('prefs: prototype record formats, independent writes, restore and invalid record handling')


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--cc', default=shutil.which(os.environ.get('ELEKLOADER_CROSS', 'm68k-elf-') + 'gcc'))
    args = a.parse_args()
    if not args.cc:
        print('SKIP: no ColdFire compiler'); return
    image, sym = build(args.cc)
    offs = offsets(args.cc)
    check_init(image, sym, offs)
    check_map(image, sym, offs)
    check_tracks(image, sym, offs)
    check_a4(image, sym, offs)
    check_prefs(image, sym, offs)


if __name__ == '__main__':
    main()
