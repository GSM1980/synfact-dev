"""Performance FX: key handling and the two engines in Unicorn.

Compiles Performance FX with the configured ColdFire compiler and calls its
event handlers. It checks that the module needs API 26 and subscribes once
with the pitch callback initially disabled; a double-tap of TRK inside 12 ticks opens the
effects (the first tap and a late or interrupted second tap stay native, the
second tap's release is taken once); while open the trig keys are taken,
pressed and released, and other keys pass; each pitch effect (jumps and
ramps), their sum and the clamps move the 12 pitches as the table says, and
the callback runs only while a pitch effect is active; the gate drops note-ons of
the tracks it names (the sequencer's and live ones) and passes note-offs; NO
keys are momentary, and FUNC while some are held latches them (a press of a latched key unlatches it); PAGE switches page 1 (pitch, ramps, mutes) and page 2 (MASHUP); TRK held + a trig
key includes or excludes a track for the pitch effects and the mutes; NO closes,
frees every key and every latch and takes its own release; nothing is drawn
while closed. Page 2 (MASHUP) packs its keys for the audio engine (lengths,
REV, HALF and effects), latches with FUNC, unlatches on a press, lights its
keys by kind, shows its knob page (a full-screen blit, not the bar) and takes
encoders A-G as its knobs only while a key is on, on any page, reports
its keys in pf_state.mashup, puts the knobs back to neutral when the last
key goes off, and clears the keys on NO. It also checks the LED view: opening makes one view (the OS's constructor,
not opaque, a copied vtable with the module's type and destructor, a LedHandler at
+50h) and pushes it on the stack, only over the MainScreen; the trig key LEDs it sets
for each state (blue jumps, orange ramps, red mutes, unlit gaps, white held, yellow
latched, tracks green/dim red with TRK held); nothing is set when another view is on
top; NO and the destructor end it.

It does not run the real OS or the core's dispatcher.

    python tests/test_st_perffx_module.py [--cc m68k-elf-gcc]
"""
import argparse, json, os, shutil, struct, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / 'mods/perffx-st'
sys.path.insert(0, str(ROOT))

from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE   # noqa: E402
from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A7, UC_M68K_REG_D0, UC_M68K_REG_SR  # noqa: E402

CODE, DATA, STOP = 0x46100000, 0x48000000, 0x46fffff0
EVENT, ARGS, RESULT, HOST, UI, API, INTEREST = (DATA + o for o in (0, 0x100, 0x200, 0x300, 0x400, 0x500, 0x600))
PITCH_API, SUBSCRIBE, ENABLE, OWNERS, DETUNE = (DATA + o for o in (0x700, 0x800, 0x900, 0xa00, 0xb00))
PITCHES, BMP = DATA + 0xc00, DATA + 0xe00
APP, N0, N1, NP, MAIN, OTHER = (DATA + o for o in (0x2000, 0x2100, 0x2110, 0x2120, 0x2200, 0x2600))
STORAGE, LEDMGR, ALLOC, ALLOC_AT = DATA + 0x2700, DATA + 0x2800, DATA + 0x3000, DATA + 0x2900
OUTPUT_API, REPLACE = DATA + 0x2a00, DATA + 0x2b00
NATIVE_ALLOC, NATIVE_HELD = 0x401036d0, 0x40102f40
PCM_HEAP = 0x444e48c0
MAIN_VT = 0x401c849c
BITMAP_CTOR, BLIT = 0x400f72be, 0x400f8f70
MUTEX_ENTER, MUTEX_LEAVE = 0x40001980, 0x40001aa2
OS_ARGS = {0x400ffd6a: 2, 0x400ffcb8: 2, 0x4016dfac: 1, 0x400ffe22: 1, 0x400ffec6: 1, 0x400fffc0: 1,
           BITMAP_CTOR: 5, BLIT: 5,
           0x4016efa4: 0, 0x40008220: 4, 0x40100d86: 3, MUTEX_ENTER: 1, MUTEX_LEAVE: 1}
PERSIST, KIT_SLOT_FN, KIT_CHANGED_FN = DATA + 0x2c00, DATA + 0x2d00, DATA + 0x2d10
KIT_PLAYING, KIT_BASE, KIT_BYTES = 0x43bd843c, 0x41ad6134, 0x1618
SOUND_META, SOUND_NEW = 21, 2
META = 1 << SOUND_META                              # always declared: the arrow sets follow the Kit codec
FILLRECT = 0x400f7fb6
NOTE_ACCEPT = 20
PITCH_TOKEN = 4
KEY_FUNC, KEY_TRK, KEY_NO, KEY_PAGE, KEY_PLAY, TRIG0 = 1, 2, 13, 18, 10, 24
KEY_ARROW = {'UP': 14, 'DOWN': 15, 'LEFT': 16, 'RIGHT': 17}
ARROW_LEDS = {29: (2, 20), 30: (2, 20), 31: (2, 20), 32: (2, 20)}   # UP, LEFT, DOWN, RIGHT: white on page 2
DOWN, REPEAT, UP = 1, 9, 0x10
SEMI = 1 << 16


def build(cc):
    from elekloader.devices import syntakt
    flags = syntakt.DEVICE.toolchain['cflags']
    w = Path(tempfile.mkdtemp())
    pre = cc[:-3]
    objects = []
    sources = json.loads((MOD / 'mod.json').read_text())['sources']
    for i, name in enumerate(sources):
        source, obj = MOD / name, w / f'm{i}.o'
        if source.suffix == '.s':
            command = [pre + 'as', '-mcpu=54415', str(source), '-o', str(obj)]
        else:
            command = [cc, *flags, '-fno-jump-tables', '-I', str(ROOT / 'elekloader/sdk/include'),
                       '-c', str(source), '-o', str(obj)]
        subprocess.run(command, check=True)
        objects.append(str(obj))
    subprocess.run([pre + 'ld', '-o', str(w / 'm.elf'), '-Ttext=%#x' % CODE, '-e', 'perffx_module', *objects],
                   check=True)
    nm = subprocess.run([pre + 'nm', str(w / 'm.elf')], check=True, capture_output=True, text=True).stdout
    sym = {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
    subprocess.run([pre + 'objcopy', '-O', 'binary', str(w / 'm.elf'), str(w / 'm.bin')], check=True)
    return (w / 'm.bin').read_bytes(), sym


def offsets(cc):
    w = Path(tempfile.mkdtemp())
    src = w / 'o.c'
    src.write_text('#include <syntakt/modules.h>\n#include <syntakt/host.h>\n'
                   'const unsigned int o[7]={__builtin_offsetof(struct st_machine_ui_api,host),'
                   '__builtin_offsetof(struct st_machine_host_api,native_interest),'
                   '__builtin_offsetof(struct st_machine_host_api,storage),'
                   '__builtin_offsetof(struct st_machine_host_api,pitch),'
                   '__builtin_offsetof(struct st_storage_io,alloc),'
                   '__builtin_offsetof(struct st_machine_host_api,main_output),'
                   '__builtin_offsetof(struct st_machine_host_api,persistence)};\n')
    subprocess.run([cc, '-mcpu=5475', '-I', str(ROOT / 'elekloader/sdk/include'), '-c', str(src), '-o', str(w / 'o.o')],
                   check=True)
    subprocess.run([cc[:-3] + 'objcopy', '-O', 'binary', '-j', '.rodata', str(w / 'o.o'), str(w / 'o.bin')], check=True)
    return struct.unpack('>7I', (w / 'o.bin').read_bytes()[:28])


class Unit:
    def __init__(self, image, sym, pitch_token):
        self.sym, self.u = sym, Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u = self.u
        u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
        for at, n in ((0x40000000, 0x300000), (0x46000000, 0x1000000), (DATA, 0x10000), (KIT_PLAYING & ~0xfff, 0x1000)):
            u.mem_map(at, n)
        u.mem_write(CODE, image)
        self.interest, self.fills, self.os, self.leds = [], 0, [], {}
        self.pitch_token = pitch_token
        self.pitch_subscriptions, self.pitch_transitions = [], []
        self.pitch_enabled = False
        self.held = set()
        self.changed = []
        self.pcm_allocations = 0
        for at, fn in ((INTEREST, self._interest), (SUBSCRIBE, self._subscribe), (ENABLE, self._enable),
                       (FILLRECT, self._fill), (ALLOC_AT, self._alloc),
                       (NATIVE_ALLOC, self._native_alloc), (NATIVE_HELD, self._native_held),
                       (KIT_SLOT_FN, self._kit_slot), (KIT_CHANGED_FN, self._kit_changed)):
            u.mem_write(at, b'\x4e\x75')
            u.hook_add(UC_HOOK_CODE, fn, begin=at, end=at)
        for at in OS_ARGS:
            u.mem_write(at, b'\x4e\x75')
            u.hook_add(UC_HOOK_CODE, self._os, begin=at, end=at)

    def _interest(self, u, at, size, _):
        self.interest.append(struct.unpack('>2I', u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 8)))

    def _subscribe(self, u, at, size, _):
        self.pitch_subscriptions.append(struct.unpack('>I', u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 4))[0])
        u.reg_write(UC_M68K_REG_D0, self.pitch_token)

    def _enable(self, u, at, size, _):
        token, enabled = struct.unpack('>2I', u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 8))
        assert token == self.pitch_token and enabled in (0, 1)
        self.pitch_enabled = bool(enabled)
        self.pitch_transitions.append(enabled)

    def _kit_slot(self, u, at, size, _):
        u.reg_write(UC_M68K_REG_D0, 0)

    def _kit_changed(self, u, at, size, _):
        self.changed.append(struct.unpack('>I', u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 4))[0])
        u.reg_write(UC_M68K_REG_D0, 1)

    def meta(self, *args):
        self.u.mem_write(ARGS, struct.pack('>4I', *args))
        return self.call(self.sym['pf_native'], [SOUND_META, ARGS, RESULT]) & 0xff

    def _fill(self, u, at, size, _):
        self.fills += 1

    def _alloc(self, u, at, size, _):
        u.reg_write(UC_M68K_REG_D0, ALLOC)

    def _native_alloc(self, u, at, size, _):
        assert struct.unpack('>I', u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 4))[0] == 0x200000
        u.reg_write(UC_M68K_REG_D0, PCM_HEAP + 0x200000 * self.pcm_allocations)
        self.pcm_allocations += 1

    def _native_held(self, u, at, size, _):
        key = struct.unpack('>I', u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 4))[0]
        u.reg_write(UC_M68K_REG_D0, int(key in self.held))

    def _os(self, u, at, size, _):                 # the OS routines the view code calls
        sp = u.reg_read(UC_M68K_REG_A7)
        n = OS_ARGS[at]
        args = struct.unpack('>%dI' % n, u.mem_read(sp + 4, 4 * n)) if n else ()
        self.os.append((at, args))
        if at == 0x40100d86:                       # push: the view becomes the stack's top
            view = struct.unpack('>I', u.mem_read(args[1], 4))[0]
            u.mem_write(args[0] + 0x18, struct.pack('>I', NP))
            u.mem_write(NP + 8, struct.pack('>I', view))
        elif at == 0x400ffec6:                     # close: the MainScreen is the top again
            u.mem_write(APP + 0x40 + 0x18, struct.pack('>I', N1))
            u.mem_write(N1 + 8, struct.pack('>I', MAIN))
        elif at == 0x4016efa4:
            u.reg_write(UC_M68K_REG_D0, LEDMGR)
        elif at == 0x40008220:
            self.leds[args[1]] = (args[2], args[3])

    def call(self, fn, args):
        u = self.u
        sp = 0x46f00000 - 4 * len(args) - 4
        u.mem_write(sp, struct.pack('>%dI' % (len(args) + 1), STOP, *args))
        u.reg_write(UC_M68K_REG_SR, 0x2000)
        u.reg_write(UC_M68K_REG_A7, sp)
        u.emu_start(fn, STOP, count=400000)
        return u.reg_read(UC_M68K_REG_D0)

    def key(self, key, flags):
        if flags & DOWN:
            self.held.add(key)
        else:
            self.held.discard(key)
        self.u.mem_write(EVENT, b'\0' * 12 + struct.pack('>2I', key, flags))
        return self.call(self.events[2], [APP, EVENT]) & 0xff

    def tick(self, n=1):
        for _ in range(n):
            self.call(self.events[0], [APP + 0x40])

    def pitch(self, values, owners=range(12), detune=None):
        self.u.mem_write(PITCHES, struct.pack('>12i', *values))
        self.u.mem_write(OWNERS, bytes(owners))
        if detune is not None:
            self.u.mem_write(DETUNE, struct.pack('>12i', *detune))
        if self.pitch_enabled:
            self.call(self.pitch_subscriptions[0], [PITCHES, OWNERS, DETUNE if detune is not None else 0])
        return list(struct.unpack('>12i', self.u.mem_read(PITCHES, 48)))

    def note(self, track, action=1, kind=1):
        ev = DATA + 0x1000
        self.u.mem_write(ev, struct.pack('>4I', 0, action, track, kind))
        self.u.mem_write(ARGS, struct.pack('>4I', ev, 0, 0, 0))
        self.u.mem_write(RESULT, struct.pack('>I', 0))
        r = self.call(self.sym['pf_native'], [NOTE_ACCEPT, ARGS, RESULT]) & 0xff
        return r, struct.unpack('>I', self.u.mem_read(RESULT, 4))[0]

    def draw(self):
        before = self.fills
        self.call(self.events[1], [BMP, APP + 0x40])
        return self.fills - before


def start(image, sym, offs, version=26, *, pitch_api=True, pitch_token=PITCH_TOKEN, output_api=True):
    u = Unit(image, sym, pitch_token)
    u.u.mem_write(HOST, struct.pack('>I', version) + b'\0' * 0x100)
    u.u.mem_write(HOST + offs[1], struct.pack('>I', INTEREST))
    u.u.mem_write(HOST + offs[2], struct.pack('>I', STORAGE))
    if pitch_api:
        u.u.mem_write(HOST + offs[3], struct.pack('>I', PITCH_API))
        u.u.mem_write(PITCH_API, struct.pack('>3I', SUBSCRIBE, ENABLE, OWNERS))
    u.u.mem_write(STORAGE + offs[4], struct.pack('>I', ALLOC_AT))
    u.u.mem_write(HOST + offs[6], struct.pack('>I', PERSIST))
    u.u.mem_write(PERSIST, struct.pack('>6I', 20, KIT_SLOT_FN, 0, 0, KIT_CHANGED_FN, 0))
    if output_api:
        u.u.mem_write(HOST + offs[5], struct.pack('>I', OUTPUT_API))
        u.u.mem_write(OUTPUT_API, struct.pack('>3I', REPLACE, 0, 0))
    m = APP + 0x40                                  # the view manager: the highest opaque view and the top are the MainScreen
    u.u.mem_write(m + 0x1c, struct.pack('>I', N0))
    u.u.mem_write(m + 0x18, struct.pack('>I', N1))
    u.u.mem_write(N0 + 8, struct.pack('>I', MAIN))
    u.u.mem_write(N1 + 8, struct.pack('>I', MAIN))
    u.u.mem_write(MAIN, struct.pack('>I', MAIN_VT))
    u.u.mem_write(0x40241ef4, struct.pack('>19I', *(0xc0de0000 + i for i in range(19))))   # the View vtable the module copies
    u.u.mem_write(UI, b'\0' * 0x40)
    u.u.mem_write(UI, struct.pack('>I', 10))
    u.u.mem_write(UI + offs[0], struct.pack('>I', HOST))
    u.u.mem_write(API, struct.pack('>2I', 3, UI))
    name, init, subs, count = struct.unpack('>4I', u.u.mem_read(sym['perffx_module'], 16))
    assert bytes(u.u.mem_read(name, 15)) == b'Performance FX\0'
    u.events = dict(struct.iter_unpack('>2I', u.u.mem_read(subs, 8 * count)))
    assert len(u.events) == count and set(u.events) == {0, 1, 2, 3, 5, 6, 11, 18, 19}
    u.rc = u.call(init, [API])
    return u


def opened(image, sym, offs):
    u = start(image, sym, offs)
    assert u.key(KEY_TRK, DOWN) == 0
    u.key(KEY_TRK, UP)
    u.tick(3)
    assert u.key(KEY_TRK, DOWN) == 1
    assert u.key(KEY_TRK, UP) == 1
    return u


def trig(k):
    return TRIG0 + k


def check_init(image, sym, offs):
    u = start(image, sym, offs)
    assert u.rc == 0 and u.interest == [(sym['pf_native'], META)], (u.rc, u.interest)
    assert u.pitch_subscriptions == [sym['pf_pitch']] and not u.pitch_transitions
    old = start(image, sym, offs, 25)
    assert old.rc != 0 and not old.pitch_subscriptions and not old.interest
    assert start(image, sym, offs, pitch_api=False).rc != 0
    no_output = start(image, sym, offs, output_api=False)
    assert no_output.rc != 0 and not no_output.pitch_subscriptions and not no_output.interest
    refused = start(image, sym, offs, pitch_token=0)
    assert refused.rc != 0 and refused.pitch_subscriptions == [sym['pf_pitch']] and not refused.interest
    print('init: one Performance FX descriptor, needs API 26, MAIN output and an accepted pitch subscription')


def check_open(image, sym, offs):
    u = start(image, sym, offs)
    assert u.key(KEY_TRK, DOWN) == 0 and u.key(KEY_TRK, UP) == 0                    # one tap: native
    u.tick(12)
    assert u.key(KEY_TRK, DOWN) == 1 and u.key(KEY_TRK, UP) == 1 and u.key(KEY_TRK, UP) == 0   # taken once
    assert u.draw() > 0
    c = start(image, sym, offs)
    assert c.key(KEY_TRK, DOWN) == 0 and c.key(KEY_TRK, UP) == 0
    c.tick(13)
    assert c.key(KEY_TRK, DOWN) == 0 and c.key(KEY_TRK, UP) == 0 and c.draw() == 0   # too late: a new first tap
    assert c.key(trig(0), DOWN) == 0
    d = start(image, sym, offs)
    assert d.key(KEY_TRK, DOWN) == 0 and d.key(KEY_TRK, UP) == 0
    assert d.key(KEY_PLAY, DOWN) == 0 and d.key(KEY_PLAY, UP) == 0                  # another key in between
    assert d.key(KEY_TRK, DOWN) == 0 and d.draw() == 0
    e = start(image, sym, offs)
    e.key(KEY_TRK, DOWN); e.key(KEY_TRK, UP)
    assert e.key(KEY_TRK, REPEAT) == 0 and e.key(KEY_TRK, DOWN) == 1                # a repeat is not a tap
    print('open: a second TRK tap within 12 ticks opens and is taken once; late, interrupted and repeat taps stay native')


def hold(u, k, flags=DOWN):
    r = u.key(trig(k), flags)
    u.tick(10)                          # longer than a tap: the effect is momentary
    return r


def rel(u, k, flags=UP):
    return u.key(trig(k), flags)


def switch_page(u, target=None):
    bank = rd(u, u.sym['pf_bank'])[0]
    if target is None:
        target = 1 if bank == 0 else 0
    for _ in range((target - bank) % 2):
        assert u.key(KEY_PAGE, DOWN) == 1 and u.key(KEY_PAGE, UP) == 1


def on(u):
    assert u.interest[-1][1] & META
    return u.pitch_enabled, u.interest[-1][1] & ~META


def check_keys(image, sym, offs):
    u = opened(image, sym, offs)
    assert u.key(KEY_PLAY, DOWN) == 0 and u.key(KEY_PLAY, UP) == 0 and u.key(20, DOWN) == 0   # other keys pass
    assert u.key(KEY_PAGE, DOWN) == 1 and u.key(KEY_PAGE, UP) == 1 and u.key(KEY_PAGE, UP) == 0   # PAGE: taken, release once
    assert on(u) == (False, 0)
    hold(u, 0)
    assert u.key(trig(0), REPEAT) == 1 and rel(u, 0) == 1 and rel(u, 0) == 0
    print('keys: trig keys taken pressed, repeated and released; PAGE taken with its release; PLAY and others pass')


def check_pitch(image, sym, offs):
    u = opened(image, sym, offs)
    base = [(60 + t) << 16 for t in range(12)]
    assert u.pitch(base) == base                                                  # nothing down: unchanged
    jumps = (12, -12, 7, -7, 24, -24, 1, -1)
    for k, off in enumerate(jumps):
        hold(u, k)
        assert on(u) == (True, 0)
        got = u.pitch(base)
        assert got == [p + off * SEMI for p in base], (k, got)
        rel(u, k)
        assert on(u) == (False, 0) and u.pitch(base) == base
    hold(u, 0); hold(u, 3)                                                           # +12 and -7
    assert u.pitch(base) == [p + 5 * SEMI for p in base]
    rel(u, 3)
    assert on(u) == (True, 0)
    rel(u, 0)
    assert u.pitch_transitions == [1, 0] * (len(jumps) + 1)
    low = [1 << 16, 0, 5 << 16] + [60 << 16] * 9
    hold(u, 1)
    assert u.pitch(low)[:3] == [0, 0, 0] and u.pitch(low)[3] == 48 << 16     # clamped at 0
    assert u.pitch([-SEMI] + base[1:])[0] == -SEMI                           # keep an existing low excursion
    rel(u, 1); hold(u, 0)
    assert u.pitch([126 << 16] + [60 << 16] * 11)[0] == 127 << 16                 # clamped at 127
    assert u.pitch([128 * SEMI] + base[1:])[0] == 128 * SEMI                  # keep an existing high excursion
    rel(u, 0)
    print('pitch: jumps, their sum, nominal clamps, signed excursions and callback enable/disable')
    ramps = ((-12, 2621), (-36, 393), (24, 262), (-96, 350), (24, 105))          # trigs 9 to 13
    for k, (semis, step) in enumerate(ramps, start=8):
        target = semis * SEMI
        hold(u, k)
        cur = 0
        blocks = (abs(target) + step - 1) // step
        for n in range(1, blocks + 1):
            cur = max(cur - step, target) if target < 0 else min(cur + step, target)
            got = u.pitch([(64 << 16)] * 12)[0]
            want = min(max((64 << 16) + cur, 0), 127 << 16)
            assert got == want, (k, n, got, want)
        assert cur == target, k
        assert u.pitch([64 << 16] * 12)[0] == min(max((64 << 16) + target, 0), 127 << 16)   # holds at the target
        rel(u, k)
        hold(u, k)                                                                   # pressed again: from zero
        first = u.pitch([64 << 16] * 12)[0]
        assert first == (64 << 16) + (-step if target < 0 else step), (k, first)
        rel(u, k)
    print('ramps: five ramps step as the table says, hold at the target, restart from zero')


def check_gate(image, sym, offs):
    u = opened(image, sym, offs)
    assert u.note(0) == (0, 0)                                                       # nothing down: passes
    hold(u, 13)                                                                      # trig 14: MUTE ALL
    assert on(u) == (False, 1 << NOTE_ACCEPT)
    for tr in range(12):
        assert u.note(tr, 1, 1) == (1, 1) and u.note(tr, 1, 2) == (1, 1), tr         # sequencer and live
    assert u.note(0, 2, 1) == (0, 0) and u.note(3, 2, 2) == (0, 0)                   # note-offs pass
    assert u.note(12, 1, 1) == (0, 0)                                                # the FX track is not a track
    rel(u, 13)
    assert on(u) == (False, 0) and u.note(0) == (0, 0)
    hold(u, 14)                                                                      # MUTE ODD: tracks 1, 3, 5...
    assert [u.note(t)[0] for t in range(12)] == [1, 0] * 6
    rel(u, 14); hold(u, 15)                                                          # MUTE EVEN
    assert [u.note(t)[0] for t in range(12)] == [0, 1] * 6
    hold(u, 14)                                                                      # both: everything
    assert [u.note(t)[0] for t in range(12)] == [1] * 12
    rel(u, 14); rel(u, 15)
    hold(u, 13); hold(u, 4)                                                          # gate and pitch together
    assert on(u) == (True, 1 << NOTE_ACCEPT)
    rel(u, 4)
    assert on(u) == (False, 1 << NOTE_ACCEPT) and u.note(0) == (1, 1)
    hold(u, 4); rel(u, 13)
    assert on(u) == (True, 0) and u.note(0) == (0, 0)
    rel(u, 4)
    assert on(u) == (False, 0)
    print('gate: note-ons of the named tracks are skipped (sequencer and live), note-offs pass, nothing outside 12 tracks, masks combine')


def check_latch(image, sym, offs):
    u = opened(image, sym, offs)
    base = [(60 + t) << 16 for t in range(12)]
    assert u.key(KEY_FUNC, DOWN) == 0 and u.key(KEY_FUNC, UP) == 0                   # FUNC with nothing held stays native
    hold(u, 0)
    assert u.key(KEY_FUNC, DOWN) == 1                                                # FUNC while one is held: it latches
    assert u.key(KEY_FUNC, REPEAT) == 1                                              # taken, with its repeats
    assert rel(u, 0) == 1                                                            # the key can go
    assert u.key(KEY_FUNC, UP) == 1 and u.key(KEY_FUNC, UP) == 0                     # FUNC's release taken once
    assert on(u) == (True, 0) and u.pitch(base) == [p + 12 * SEMI for p in base]
    assert u.draw() > 0
    hold(u, 1)                                                                       # a held effect adds on top, then leaves
    assert u.pitch(base) == base
    rel(u, 1)
    assert u.pitch(base) == [p + 12 * SEMI for p in base]
    assert u.key(trig(0), DOWN) == 1                                                 # a press of the latched key: off at once
    assert on(u) == (False, 0) and u.pitch(base) == base
    assert u.key(trig(0), UP) == 1 and u.key(trig(0), UP) == 0                       # its release is ours, once
    hold(u, 0); rel(u, 0)                                                            # and a plain hold is momentary again
    assert on(u) == (False, 0)
    hold(u, 2); hold(u, 11); hold(u, 13)                                             # three held: +7, long stop, mute all
    u.key(KEY_FUNC, DOWN)                                                            # one FUNC latches all three
    rel(u, 2); rel(u, 11); rel(u, 13); u.key(KEY_FUNC, UP)
    assert on(u) == (True, 1 << NOTE_ACCEPT) and u.note(4)[0] == 1
    first = u.pitch(base)[0]
    assert first == base[0] + 7 * SEMI - 350 * 1                                     # the latched ramp runs from its start
    for _ in range(2):
        u.pitch(base)
    assert u.pitch(base)[0] == base[0] + 7 * SEMI - 4 * 350                       # and keeps going with no key down
    switch_page(u)
    hold(u, 14); rel(u, 14)                                                          # a MASHUP key on page 2 leaves the latches
    assert on(u) == (True, 1 << NOTE_ACCEPT)
    switch_page(u)
    hold(u, 13); rel(u, 13)                                                          # press the latched mute: only it turns off
    assert on(u) == (True, 0) and u.note(4)[0] == 0
    assert u.pitch(base)[0] < base[0] + 7 * SEMI - 4 * 350                        # the pitch latches go on
    assert u.key(KEY_NO, DOWN) == 1                                                  # NO turns every latch off
    assert on(u) == (False, 0)
    u.key(KEY_NO, UP)
    u.tick(3); u.key(KEY_TRK, DOWN); u.key(KEY_TRK, UP); u.tick(3); u.key(KEY_TRK, DOWN); u.key(KEY_TRK, UP)   # reopen
    hold(u, 0); rel(u, 0)
    assert on(u) == (False, 0)                                            # reopened: momentary, nothing latched
    print('latch: FUNC while keys are held latches them and the keys can go; pressing a latched key turns it off; NO clears')


def check_shown(image, sym, offs):
    u = opened(image, sym, offs)
    shown = lambda: u.call(sym['pf_shown'], [])
    assert shown() == 0
    hold(u, 0)
    assert shown() == 1                                                              # id 0 + 1
    u.key(KEY_FUNC, DOWN); rel(u, 0); u.key(KEY_FUNC, UP)                            # latched: still named
    assert shown() == 1
    hold(u, 8)                                                                       # something else held: it is named, over the latch
    assert shown() == 9
    hold(u, 2)                                                                       # the last pressed of the held ones
    assert shown() == 3
    rel(u, 2)
    assert shown() == 9                                                              # the other held one
    rel(u, 8)
    assert shown() == 1                                                              # back to the latched one
    assert u.draw() > 0
    print('shown: the bar names a held effect over a latched one, the last pressed first, and the latch again when none is held')


def check_state(image, sym, offs):
    u = opened(image, sym, offs)
    st = lambda: dict(zip('version generation open active held latched include shown mashup'.split(), rd(u, sym['pf_state'], 9)))
    s0 = st()
    assert s0['version'] == 4 and s0['generation'] % 2 == 0 and s0['open'] == 1           # the version, even (no write under way), open
    assert s0['active'] == s0['held'] == s0['latched'] == s0['shown'] == s0['mashup'] == 0 and s0['include'] == 0xfff
    hold(u, 0)
    s1 = st()
    assert s1['active'] == s1['held'] == 1 and s1['latched'] == 0 and s1['shown'] == 1 and s1['generation'] > s0['generation']
    u.key(KEY_FUNC, DOWN); rel(u, 0); u.key(KEY_FUNC, UP)
    s2 = st()
    assert s2['active'] == s2['latched'] == 1 and s2['held'] == 0 and s2['generation'] % 2 == 0
    u.key(KEY_TRK, DOWN); u.key(trig(2), DOWN); u.key(trig(2), UP); u.key(KEY_TRK, UP)
    assert st()['include'] == 0xfff & ~(1 << 2)                                            # a track pick is published
    switch_page(u); hold(u, 14)                                                          # page 2, trig 15: MASHUP's 1/16
    s3 = st()
    assert s3['active'] == s3['latched'] == 1 and s3['held'] == 0 and s3['mashup'] == 1 << 14, s3
    u.key(KEY_NO, DOWN); u.key(KEY_NO, UP)
    s4 = st()
    assert s4['open'] == 0 and s4['active'] == 0 and s4['latched'] == 0 and s4['include'] == 0xfff and s4['generation'] % 2 == 0
    assert s4['mashup'] == 0 and rel(u, 14) == 1
    print('state: pf_state (perffx.h) follows the keys, latches, track picks and closing, with an even generation after each write')


def check_pages(image, sym, offs):
    u = opened(image, sym, offs)
    base = [(60 + t) << 16 for t in range(12)]
    bank = lambda: rd(u, sym['pf_bank'])[0]
    mode = lambda: rd(u, sym['br_engine_state'] + 12)[0] & 31
    assert bank() == 0
    switch_page(u)
    assert bank() == 1
    assert u.key(KEY_PAGE, DOWN) == 1 and u.key(KEY_PAGE, UP) == 1 and bank() == 0  # two pages: PAGE goes back to page 1
    hold(u, 13)                                                                      # MUTE ALL held across PAGE
    switch_page(u)
    assert u.note(0) == (1, 1)                                                       # still on
    assert rel(u, 13) == 1 and u.note(0) == (0, 0)                                   # its release ends it
    hold(u, 0)                                                                       # page 2's trig 1 is SCRAMBLE, not OCT UP
    assert u.pitch(base) == base and rd(u, sym['mu_state'])[0] == 1 and mode() == 0
    rel(u, 0)
    switch_page(u); hold(u, 0)                                                       # page 1's trig 1: OCT UP
    assert u.pitch(base) == [p + 12 * SEMI for p in base] and mode() == 0
    rel(u, 0)
    assert enc(u, 1, 64) == 0                                                        # A stays native: no Beat Repeat pad turns it
    print("pages: two, PAGE toggles them; a held key keeps its effect across PAGE; no Beat Repeat pad starts; A stays native")


def enc(u, index, delta):
    u.u.mem_write(EVENT, b'\0' * 12 + struct.pack('>Ii', index, delta))
    return u.call(u.events[3], [APP, EVENT]) & 0xff


def check_mashup(image, sym, offs):
    u = opened(image, sym, offs)
    keys = lambda: rd(u, sym['mu_state'])[0]
    knobs = lambda: rd(u, sym['mu_state'] + 4, 2)
    mashup = lambda: rd(u, sym['pf_state'], 9)[8]
    pack = lambda fx, held, length, other: fx | held << 8 | (length + 1) << 16 | (other + 1) << 20
    UNLIT, BLUE, ORANGE, WHITE, YELLOW, MAGENTA = (1, 2), (2, 14), (2, 31), (2, 20), (2, 23), (2, 26)
    blits = lambda: sum(1 for a, _ in u.os if a == BLIT)
    def page():                                                                          # the knob page is drawn, not the bar
        b, f = blits(), u.fills
        u.draw()
        return blits() > b and u.fills == f
    assert enc(u, 2, 64) == 0 and knobs()[0] & 0xffff == 96 | 100 << 8                  # page 1: B is not MASHUP's
    assert not page()
    switch_page(u, 1)
    assert rd(u, sym['pf_bank'])[0] == 1
    assert leds(u) == {**dict(enumerate([MAGENTA] * 8 + [BLUE] + [ORANGE] * 6 + [BLUE], 1)), **ARROW_LEDS}
    assert enc(u, 1, 64) == 0 and knobs()[0] & 255 == 96 and not page()                  # no key on: the knobs stay native
    hold(u, 13)                                                                          # trig 14: 1/16
    assert keys() == pack(0, 1 << 3, 3, -1) and on(u) == (False, 0) and mashup() == 1 << 13 and page()
    hold(u, 10)                                                                          # trig 11: 1/4 counts, 1/16 is the other
    assert keys() == pack(0, 1 << 1 | 1 << 3, 1, 3)
    rel(u, 10)
    hold(u, 0); hold(u, 8)                                                               # SCRAMBLE, REV (trig 9)
    assert keys() == pack(1, 1 << 3 | 1 << 6, 3, -1) and leds(u)[1] == WHITE and leds(u)[9] == WHITE
    filt = lambda: knobs()[0] >> 8 & 255
    assert enc(u, 1, 16) == 1 and enc(u, 1, 16) == 1 and filt() == 108                    # A: FILTER, 4 a detent slowly
    assert enc(u, 1, 32) == 1 and filt() == 140                                          # two detents at once: 4 times faster
    enc(u, 1, -2); enc(u, 1, 3)                                                          # turning back drops the partial travel
    assert filt() == 140 and knobs()[0] & 255 == 96                                      # no BEND: the engine's bend stays 0
    assert enc(u, 4, 64) == 1 and knobs()[0] >> 24 == 1                                  # D: STEP, not with SCRAMBLE: taken, nothing turns
    assert enc(u, 3, -16) == 1 and knobs()[1] & 0xffff == 96                             # C: GATE 100 -> 96
    assert enc(u, 3, 16) == 1 and knobs()[1] & 0xffff == 100
    assert enc(u, 6, -32) == 1 and knobs()[1] >> 16 & 255 == 68                          # F: MIX 100 -> 68
    assert enc(u, 7, 64) == 0 and enc(u, 8, 64) == 0                                     # G and H stay native
    u.key(KEY_FUNC, DOWN); rel(u, 13); rel(u, 0); rel(u, 8); u.key(KEY_FUNC, UP)        # FUNC latches them
    assert keys() == pack(1, 1 << 3 | 1 << 6, 3, -1) and mashup() == (0x2101 << 16 | 0x2101)
    assert leds(u)[14] == YELLOW and leds(u)[1] == YELLOW and leds(u)[2] == MAGENTA
    assert u.key(trig(0), DOWN) == 1 and u.key(trig(0), UP) == 1                         # a latched key's press: off
    assert keys() == pack(0, 1 << 3 | 1 << 6, 3, -1) and leds(u)[1] == MAGENTA
    assert filt() == 140                                                                 # keys still on: the knobs stay
    switch_page(u, 0)                                                                    # other pages leave it on, page and knobs
    assert keys() == pack(0, 1 << 3 | 1 << 6, 3, -1) and page() and enc(u, 2, 16) == 1
    assert knobs()[0] >> 16 & 255 == 4                                                   # B: CRUSH 4
    u.key(KEY_TRK, DOWN); u.key(trig(15), DOWN); u.key(trig(15), UP); u.key(KEY_TRK, UP)   # bar hidden: no page either
    assert not page() and enc(u, 2, 16) == 0
    u.key(KEY_TRK, DOWN); u.key(trig(15), DOWN); u.key(trig(15), UP); u.key(KEY_TRK, UP)
    turned = (96 | 140 << 8 | 4 << 16 | 1 << 24, 100 | 68 << 16)                        # knobs1's top byte counts resets
    gen = lambda: knobs()[1] >> 24
    assert knobs() == turned and gen() == 0
    switch_page(u, 1)
    u.key(trig(13), DOWN); u.key(trig(13), UP); u.key(trig(8), DOWN); u.key(trig(8), UP)     # the last latches off
    assert keys() == 0 and knobs() == turned and not page()                              # the tail ends with the knobs it had
    hold(u, 13)                                                                          # the next effect starts from neutral
    assert keys() == pack(0, 1 << 3, 3, -1) and knobs() == (96 | 100 << 8 | 1 << 24, 100 | 100 << 16 | 1 << 24) and page()
    assert enc(u, 2, 16) == 1 and knobs()[0] >> 16 & 255 == 4                            # B: CRUSH 4
    hold(u, 4)                                                                           # PITCH DOWN on the 1/16: STEP shows
    assert enc(u, 4, 16) == 1 and enc(u, 4, 32) == 1 and knobs()[0] >> 24 == 4           # D: STEP, one a detent, never faster
    rel(u, 4)
    assert enc(u, 4, 16) == 1 and knobs()[0] >> 24 == 4                                  # no PITCH: hidden again, the value kept
    rel(u, 13)                                                                           # the last key lets go: the same
    assert keys() == 0 and knobs()[0] >> 16 & 255 == 4
    hold(u, 13)
    assert knobs()[0] >> 16 & 255 == 0 and gen() == 2 and enc(u, 2, 16) == 1
    u.key(KEY_NO, DOWN); u.key(KEY_NO, UP)                                               # NO: keys cleared, knobs neutral next time
    assert keys() == 0 and knobs()[0] >> 16 & 255 == 4 and mashup() == 0 and not page()
    print('mashup: page 2 keys pack lengths, REV, HALF and effects; FUNC latches; its knob page and A-F while a key is on, on either page,')
    print('        not with the bar hidden; knobs back to neutral when the last key goes; STEP only with PITCH; NO clears')


def check_arrows(image, sym, offs):
    u = opened(image, sym, offs)
    keys = lambda: rd(u, sym['mu_state'])[0]
    knobs = lambda: rd(u, sym['mu_state'] + 4, 2)
    gen = lambda: knobs()[1] >> 24
    kit = lambda k: KIT_BASE + k * KIT_BYTES
    sets = lambda a, k=3: tuple(b - 256 if b > 127 else b for b in u.u.mem_read(sym['live'] + 24 * k + 6 * a, 6))
    blits = lambda: sum(1 for a, _ in u.os if a == BLIT)
    def page():
        b, f = blits(), u.fills
        u.draw()
        return blits() > b and u.fills == f
    arrow = lambda name, flags: u.key(KEY_ARROW[name], flags)
    tap = lambda name: (arrow(name, DOWN), arrow(name, UP))
    WHITE, RED = (2, 20), (2, 3)
    ARROW_LEDS = (29, 31, 30, 32)                                                        # UP DOWN LEFT RIGHT
    lit = lambda: tuple(leds(u)[l] for l in ARROW_LEDS)
    NEUTRAL = (0, 0, 1, 100, 0, 100)                                                     # FILTER CRUSH STEP GATE REV MIX
    pack = lambda fx, held, length, other: fx | held << 8 | (length + 1) << 16 | (other + 1) << 20
    u.u.mem_write(KIT_PLAYING, struct.pack('>I', kit(3)))                               # pattern 4 plays Kit 4
    assert arrow('UP', DOWN) == 0 and arrow('UP', UP) == 0                               # page 1: the arrows stay native
    assert all(sets(a, k) == NEUTRAL for a in range(4) for k in range(129))
    switch_page(u, 1)
    assert lit() == (WHITE,) * 4                                                         # page 2: the four arrows white
    assert arrow('UP', DOWN) == 1 and page() and lit() == (WHITE,) * 4                   # UP alone: its set, on the knob page
    assert arrow('UP', REPEAT) == 1
    assert enc(u, 1, 16) == 1 and enc(u, 1, 16) == 1 and enc(u, 4, 16) == 1              # FILTER +8, STEP 2 on D (shown: the whole set)
    assert sets(0) == (8, 0, 2, 100, 0, 100) and knobs()[0] == 96 | 100 << 8 | 1 << 24 and keys() == 0   # nothing plays
    u.tick(1)
    assert u.changed == []                                                               # still held: not saved yet
    assert arrow('UP', UP) == 1 and arrow('UP', UP) == 0 and not page()                  # released: its release once, page gone
    assert enc(u, 1, 16) == 0 and sets(0)[0] == 8                                        # nothing shown: A native
    u.tick(1)
    assert u.changed == [3]                                                              # the Kit's mirrors re-encoded, once
    u.tick(1)
    assert u.changed == [3]
    arrow('LEFT', DOWN); enc(u, 2, 16); arrow('LEFT', UP)                                # LEFT: CRUSH 4
    assert sets(2) == (0, 4, 1, 100, 0, 100)
    g = gen()
    arrow('UP', DOWN); hold(u, 13)                                                       # UP held, then 1/16: it starts with UP's set
    assert keys() == pack(0, 1 << 3, 3, -1) and knobs()[0] == 96 | 108 << 8 | 2 << 24 and gen() == g + 1
    assert lit() == (RED, WHITE, WHITE, WHITE)                                           # the set that plays: red
    arrow('UP', UP)
    assert knobs()[0] >> 8 & 255 == 108 and page() and lit()[0] == RED                   # the set stays while the effect does
    assert enc(u, 2, 16) == 1 and sets(0)[1] == 4 and knobs()[0] >> 16 & 255 == 4         # CRUSH turned now: kept in UP's set
    arrow('LEFT', DOWN)                                                                  # LEFT during the effect: its set, blended
    assert knobs()[0] == 96 | 100 << 8 | 4 << 16 | 1 << 24 and gen() == g + 2 and keys() == pack(0, 1 << 3, 3, -1)
    arrow('LEFT', UP)
    assert lit() == (WHITE, WHITE, RED, WHITE)                                           # LEFT red, UP back to white
    tap('LEFT')                                                                          # LEFT again: its set let go,
    assert knobs()[0] == 96 | 100 << 8 | 1 << 24 and gen() == g + 3 and lit() == (WHITE,) * 4   # the knobs neutral, blended
    assert enc(u, 2, 16) == 1 and sets(2)[1] == 4                                        # a free knob: no set takes it
    tap('LEFT')                                                                          # and again: back on
    assert knobs()[0] == 96 | 100 << 8 | 4 << 16 | 1 << 24 and gen() == g + 4 and lit()[2] == RED
    rel(u, 13)
    assert keys() == 0 and knobs()[0] == 96 | 100 << 8 | 4 << 16 | 1 << 24               # the tail ends with the set it had
    assert lit() == (WHITE,) * 4                                                         # no effect: all white again
    hold(u, 13)                                                                          # no arrow: the free knobs, from neutral
    assert knobs()[0] == 96 | 100 << 8 | 1 << 24 and knobs()[1] & 0xffffff == 100 | 100 << 16
    hold(u, 4); arrow('DOWN', DOWN)                                                      # PITCH DOWN on, then DOWN: its (neutral) set
    assert enc(u, 4, 16) == 1 and sets(1)[2] == 2                                        # STEP shows with PITCH: kept in DOWN's set
    arrow('DOWN', UP)
    u.key(KEY_FUNC, DOWN); rel(u, 13); rel(u, 4); u.key(KEY_FUNC, UP)                    # latched with DOWN's set: it stays
    assert knobs()[0] >> 24 == 2 and keys() != 0
    u.key(trig(13), DOWN); u.key(trig(13), UP); u.key(trig(4), DOWN); u.key(trig(4), UP)   # the latches off
    assert keys() == 0
    assert sets(0) == (8, 4, 2, 100, 0, 100) and sets(1)[2] == 2 and sets(2)[1] == 4 and sets(3) == NEUTRAL   # the sets stay
    u.tick(1)
    assert set(u.changed) == {3}
    u.u.mem_write(KIT_PLAYING, struct.pack('>I', kit(4)))                               # another pattern: its Kit's own sets
    arrow('UP', DOWN)
    assert enc(u, 1, 16) == 1 and sets(0, 4) == (4, 0, 1, 100, 0, 100) and sets(0) == (8, 4, 2, 100, 0, 100)
    arrow('UP', UP); u.tick(1)
    assert u.changed[-1] == 4
    u.key(KEY_TRK, DOWN)
    assert arrow('RIGHT', DOWN) == 1 and not page() and arrow('RIGHT', UP) == 1          # TRK held: taken, nothing shown
    u.key(KEY_TRK, UP)
    arrow('RIGHT', DOWN)
    u.key(KEY_NO, DOWN); u.key(KEY_NO, UP)                                               # NO closes with RIGHT held
    assert arrow('RIGHT', UP) == 1 and arrow('RIGHT', UP) == 0 and leds(u) == {}         # its release still ours, once
    assert sets(0) == (8, 4, 2, 100, 0, 100)                                             # closing keeps the sets
    before = len(u.os)
    assert u.meta(SOUND_NEW, kit(3), 0, KIT_BYTES) == 0 and sets(0) == NEUTRAL           # the Kit codec's events reach the sets
    assert [a for a, _ in u.os[before:]] == [MUTEX_ENTER, MUTEX_LEAVE]                   # under the native mutex
    print('arrows: page 2 only; held alone they show and edit their set; held with an effect it plays with that set to the end,')
    print('        a press during one switches set (blended) and lights it red, the same arrow again lets the set go (white);')
    print('        knobs turned then are kept; the free knobs still reset; NO keeps')
    print("        the sets; each pattern's Kit has its own, re-encoded once an edit ends; SOUND_META reaches them")


def check_include(image, sym, offs):
    u = opened(image, sym, offs)
    base = [(60 + t) << 16 for t in range(12)]
    inc = lambda k: (u.key(KEY_TRK, DOWN), u.key(trig(k), DOWN), u.key(trig(k), UP), u.key(KEY_TRK, UP))
    assert u.key(KEY_TRK, DOWN) == 1 and u.key(trig(1), DOWN) == 1 and u.key(trig(1), UP) == 1   # TRK held + trig 2: track 2 out
    assert u.key(KEY_TRK, UP) == 1 and u.key(KEY_TRK, UP) == 0                        # TRK's release is ours, once
    assert on(u) == (False, 0)                                            # not an effect
    hold(u, 0)
    got = u.pitch(base)
    assert got[1] == base[1] and all(got[i] == base[i] + 12 * SEMI for i in range(12) if i != 1)
    detune = [-500, 500] + [0] * 10
    detuned = [p + d for p, d in zip(base, detune)]
    owners = [0, 0, *range(2, 12)]
    assert u.pitch(detuned, owners, detune) == [p + (0 if i == 1 else 12 * SEMI) for i, p in enumerate(detuned)]
    rel(u, 0)
    inc(1)                                                                           # back in
    hold(u, 0)
    assert u.pitch(base) == [p + 12 * SEMI for p in base]
    rel(u, 0)
    for k in (0, 2, 4):
        inc(k)                                                                       # tracks 1, 3, 5 out
    hold(u, 13)                                                                      # MUTE ALL skips them
    assert [u.note(t)[0] for t in range(12)] == [0, 1, 0, 1, 0] + [1] * 7
    rel(u, 13)
    assert u.key(KEY_PAGE, DOWN | 2) == 0 and u.key(KEY_PAGE, UP | 2) == 0           # FUNC + PAGE stays the OS's
    switch_page(u)
    u.key(KEY_NO, DOWN); u.key(KEY_NO, UP)                                           # closing puts every track back
    u.tick(3); u.key(KEY_TRK, DOWN); u.key(KEY_TRK, UP); u.tick(3); u.key(KEY_TRK, DOWN); u.key(KEY_TRK, UP)
    assert rd(u, sym['pf_bank'])[0] == 1                                             # reopening keeps page 2 selected
    switch_page(u)
    hold(u, 13)
    assert [u.note(t)[0] for t in range(12)] == [1] * 12
    rel(u, 13)
    u.key(KEY_TRK, DOWN)
    assert u.key(trig(14), DOWN) == 1 and u.key(trig(14), UP) == 1 and on(u) == (False, 0)   # TRK + 15: nothing
    u.key(KEY_TRK, UP)
    assert u.draw() > 0
    u.key(KEY_TRK, DOWN)                                                             # TRK + trig 16: the bar hides, effects go on
    assert u.key(trig(15), DOWN) == 1 and u.key(trig(15), UP) == 1
    u.key(KEY_TRK, UP)
    assert u.draw() == 0
    hold(u, 0)
    assert u.pitch(base) == [p + 12 * SEMI for p in base]
    rel(u, 0)
    u.key(KEY_TRK, DOWN); u.key(trig(15), DOWN); u.key(trig(15), UP); u.key(KEY_TRK, UP)
    assert u.draw() > 0                                                              # and shows again
    u.key(KEY_TRK, DOWN); u.key(trig(15), DOWN); u.key(trig(15), UP); u.key(KEY_TRK, UP)
    u.key(KEY_NO, DOWN); u.key(KEY_NO, UP)                                           # closing shows it the next time
    u.tick(3); u.key(KEY_TRK, DOWN); u.key(KEY_TRK, UP); u.tick(3); u.key(KEY_TRK, DOWN); u.key(KEY_TRK, UP)
    assert u.draw() > 0
    print('include: TRK held + trig 1..12 toggles a track for pitch and mutes, closing brings all back, FUNC + PAGE stays native, no effect starts; TRK + trig 16 hides the bar')


def check_close(image, sym, offs):
    u = opened(image, sym, offs)
    hold(u, 0); hold(u, 14)
    assert u.key(KEY_NO, DOWN) == 1                                                  # NO closes and frees every key
    assert on(u) == (False, 0)
    assert u.pitch([60 << 16] * 12) == [60 << 16] * 12 and u.note(0) == (0, 0)
    assert u.key(KEY_NO, UP) == 1 and u.key(KEY_NO, UP) == 0                         # its release is taken once
    assert rel(u, 0) == 1 and rel(u, 0) == 0                                         # a key held when NO closed: its release is ours, once
    assert u.key(trig(0), DOWN) == 0 and u.key(trig(0), UP) == 0                     # closed: the keys are native again
    assert u.draw() == 0
    u.tick(3)
    assert u.key(KEY_TRK, DOWN) == 0 and u.key(KEY_TRK, UP) == 0
    u.tick(3)
    assert u.key(KEY_TRK, DOWN) == 1                                                 # and it opens again
    print('close: NO frees every key, takes its release once, trig keys are native again, draws nothing, reopens')


def check_ready(image, sym, offs):
    u = start(image, sym, offs)
    recording = lambda: u.u.mem_read(sym['br_recording'], 1)[0]
    gap = lambda: u.u.mem_read(sym['br_history_gap'], 1)[0]
    ready = lambda: u.call(sym['br_ready'], [70]) & 0xffffffff
    valid = lambda v: u.u.mem_write(sym['mu_state'] + 32, struct.pack('>I', v))     # MASHUP's count of frames recorded
    u.u.mem_write(0x402d7360, struct.pack('>I', 14400))                             # 120 BPM: a bar is 96,000 frames
    u.tick(2)
    assert recording() == 0 and gap() == 0                                          # closed: the ring does not record
    valid(300000)
    assert ready() == 0
    valid(5000)
    u.key(KEY_TRK, DOWN); u.key(KEY_TRK, UP); u.tick(3)
    assert u.key(KEY_TRK, DOWN) == 1 and u.key(KEY_TRK, UP) == 1
    u.tick()
    assert recording() == 1 and gap() == 1                                          # open: it starts over
    assert rd(u, sym['mu_state'] + 32)[0] == 0                                      # MASHUP's history forgotten too
    valid(0); assert ready() == 0
    valid(48000); assert ready() == 35                                              # half a bar
    valid(96000); assert ready() == 70
    valid(48000)
    bar = u.draw()
    u.key(KEY_TRK, DOWN)
    blocks = u.draw()                                                               # TRK held: the twelve track blocks instead
    u.key(KEY_TRK, UP)
    assert blocks - bar == 10 and u.draw() == bar
    u.key(KEY_NO, DOWN); u.key(KEY_NO, UP); u.tick()
    assert recording() == 0 and ready() == 0                                        # closed again: it stops
    print('ready: the ring records only while open, starts over on opening; the header bar fills over a bar (as far as MASHUP reaches); TRK shows the tracks')


def rd(u, at, n=1):
    return struct.unpack('>%dI' % n, u.u.mem_read(at, 4 * n))


def leds(u, handler=None):
    u.leds = {}
    u.call(u.sym['pf_view_leds'], [(ALLOC + 16 + 0x50) if handler is None else handler, 0, 0])
    return u.leds


def check_view(image, sym, offs):
    u = opened(image, sym, offs)
    ops = {a: args for a, args in u.os}
    view, root = ALLOC + 16, ALLOC
    assert [a for a, _ in u.os] == [0x400ffd6a, 0x400ffcb8, 0x40100d86, 0x4016dfac, 0x400ffe22]   # ctor, not opaque, push, release, dirty
    assert ops[0x400ffcb8] == (view, 0) and ops[0x40100d86][0] == APP + 0x40 and ops[0x40100d86][2] == 0 and ops[0x400ffe22] == (view,)
    assert bytes(u.u.mem_read(ops[0x400ffd6a][1], 8)) == b'PERF FX\0'
    assert rd(u, root, 4) == (0x401c9910, 1, 1, view)                                 # the shared control block, owning the view
    vt = sym['pf_vtable'] + 8
    assert rd(u, view)[0] == vt
    words = rd(u, sym['pf_vtable'], 19)
    assert words[0] == 0xc0de0000 and words[3:] == tuple(0xc0de0000 + i for i in range(3, 19))   # copied from the View vtable
    assert words[1] == sym['pf_type'] and words[2] == sym['pf_dispose']              # the module's type and destructor
    assert rd(u, view + 0x50, 3) == (sym['pf_led_vtable'] + 8, 0, 0)                 # the LedHandler: its vptr and a clear claim mask
    ledvt = rd(u, sym['pf_led_vtable'], 5)
    assert ledvt == ((-0x50) & 0xffffffff, sym['pf_type'], sym['pf_led_nothing'], sym['pf_led_nothing'], sym['pf_view_leds'])
    t = rd(u, sym['pf_type'], 8)
    assert t[0] == 0x4024979c and t[2:] == (0, 2, 0x40241ebc, 2, 0x401c73a4, 0x5002)
    assert bytes(u.u.mem_read(t[1], 13)) == b'10PerfFxView\0'
    assert rd(u, APP + 0x40 + 0x18)[0] == NP and rd(u, NP + 8)[0] == view            # on top of the stack
    print('view: one invisible view pushed over the MainScreen (OS constructor, not opaque, copied vtable, LedHandler at +50h)')

    UNLIT, BLUE, ORANGE, RED, WHITE, YELLOW, GREEN, DIMRED, CYAN = (1, 2), (2, 14), (2, 31), (2, 3), (2, 20), (2, 23), (2, 9), (2, 4), (2, 25)
    MAGENTA = (2, 26)
    want = [BLUE] * 8 + [ORANGE] * 5 + [RED] * 3
    got = leds(u)
    assert got == dict(enumerate(want, 1)), got                                     # page 1, idle: by category
    hold(u, 0); hold(u, 8)
    got = leds(u)
    assert got[1] == WHITE and got[9] == WHITE and got[2] == BLUE and got[16] == RED     # held: white
    u.key(KEY_FUNC, DOWN); rel(u, 0); rel(u, 8); u.key(KEY_FUNC, UP)                 # latched: yellow
    got = leds(u)
    assert got[1] == YELLOW and got[9] == YELLOW and got[3] == BLUE
    switch_page(u)
    want = [MAGENTA] * 8 + [BLUE] + [ORANGE] * 6 + [BLUE]
    got = leds(u)
    assert got == {**dict(enumerate(want, 1)), **ARROW_LEDS}, got                   # page 2 (MASHUP), idle: by kind, arrows white
    hold(u, 7)
    assert leds(u)[8] == WHITE and leds(u)[13] == ORANGE
    rel(u, 7)
    assert leds(u) == got
    switch_page(u)
    assert u.key(KEY_TRK, DOWN) == 1                                                 # TRK held: the keys show the tracks
    got = leds(u)
    assert all(got[k] == GREEN for k in range(1, 13)) and got[13] == UNLIT and got[14] == UNLIT and got[16] == UNLIT
    assert not set(ARROW_LEDS) & set(got)                                            # page 1: the arrows are not ours
    u.key(trig(1), DOWN); u.key(trig(1), UP)                                         # track 2 out
    got = leds(u)
    assert got[2] == DIMRED and got[1] == GREEN
    u.key(trig(15), DOWN); u.key(trig(15), UP)                                       # TRK + trig 16: the bar hides
    assert leds(u)[16] == CYAN
    u.key(trig(15), DOWN); u.key(trig(15), UP)                                       # and shows again
    assert leds(u)[16] == UNLIT
    u.key(KEY_TRK, UP)
    assert leds(u)[1] == YELLOW                                                      # TRK up: effects again
    print('leds: page 1 blue, orange and red, page 2 by MASHUP kind, white held, yellow latched, tracks with TRK held')

    assert leds(u, handler=ALLOC + 16) == {}                                         # another handler: not ours
    other = bytes(u.u.mem_read(NP + 8, 4))
    u.u.mem_write(NP + 8, struct.pack('>I', OTHER))                                  # a menu is on top
    assert leds(u) == {}
    assert u.key(trig(5), DOWN) == 0 and u.key(KEY_NO, DOWN) == 0 and u.key(KEY_PLAY, DOWN) == 0
    assert u.draw() > 0                                                              # the bar stays; only the keys pass
    u.u.mem_write(NP + 8, other)                                                     # back on top
    assert u.key(trig(5), DOWN) == 1 and rd(u, NP + 8)[0] == ALLOC + 16
    u.key(trig(5), UP)
    print('foreground: with another view on top no LED is set and the keys pass')

    u.key(KEY_NO, DOWN)
    assert u.os[-1] == (0x400ffec6, (ALLOC + 16,)) and leds(u) == {}                 # NO closes the view through the OS
    u.key(KEY_NO, UP)

    r = start(image, sym, offs)                                                      # the stack is not the MainScreen's: no view
    r.u.mem_write(N1 + 8, struct.pack('>I', OTHER))
    assert r.key(KEY_TRK, DOWN) == 0 and r.key(KEY_TRK, UP) == 0
    r.tick(3)
    assert r.key(KEY_TRK, DOWN) == 0 and r.key(KEY_TRK, UP) == 0 and r.draw() == 0
    assert 0x40100d86 not in [a for a, _ in r.os]                                    # nothing pushed, nothing taken
    r.u.mem_write(N1 + 8, struct.pack('>I', MAIN))
    r.tick(1)
    assert r.key(KEY_TRK, DOWN) == 0 and r.key(KEY_TRK, UP) == 0
    r.tick(3)
    assert r.key(KEY_TRK, DOWN) == 1                                                 # over the MainScreen: opens
    print('open: only over the MainScreen; with another view on top the taps stay native and nothing is pushed')

    d = opened(image, sym, offs)
    hold(d, 0); hold(d, 13)
    d.call(sym['pf_dispose'], [ALLOC + 16 + 4])                                      # another view's destructor: not ours
    assert on(d) == (True, 1 << NOTE_ACCEPT) and d.key(trig(2), DOWN) == 1
    d.call(sym['pf_dispose'], [ALLOC + 16])                                          # ours: the OS let go of the view
    assert d.os[-1] == (0x400fffc0, (ALLOC + 16,))                                   # the base destructor runs
    assert on(d) == (False, 0) and d.pitch([60 << 16] * 12) == [60 << 16] * 12
    assert d.key(trig(3), DOWN) == 0 and d.draw() == 0 and leds(d) == {}             # closed: everything native again
    assert d.key(trig(0), UP) == 1 and d.key(trig(0), UP) == 0                       # keys held then: their releases are ours, once
    print('dispose: the OS letting go of the view ends the effects and the mode; the base destructor still runs')


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--cc', default=shutil.which(os.environ.get('ELEKLOADER_CROSS', 'm68k-elf-') + 'gcc'))
    args = a.parse_args()
    if not args.cc:
        print('SKIP: no ColdFire compiler'); return
    image, sym = build(args.cc)
    offs = offsets(args.cc)
    for check in (check_init, check_open, check_keys, check_pitch, check_gate, check_latch, check_shown, check_state, check_pages,
                  check_mashup, check_arrows, check_include, check_close, check_ready, check_view):
        check(image, sym, offs)


if __name__ == '__main__':
    main()
