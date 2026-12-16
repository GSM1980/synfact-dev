# SPDX-License-Identifier: GPL-2.0-or-later
"""SY ACID's GEN menu (mods/acid-st/generate.c) against OS 1.42's own pattern
code, in Unicorn's ColdFire V4e.

The bank's linked module and the core's machine binding run; the native track
model setters (trig on 40029faa, trig off 40029f32, NOTE 4002817a), the trig
reset they call, the length reader and the per-step lock getter, setter and
clearer with the core's ID translation all run as OS 1.42 code on fixture
pattern memory. The app, pattern manager, view state, notifications and the
Sound's values are fixtures. Checked:

  * the menu opens only on SY ACID's GEN page, not on its other pages, not
    for another machine, not while trigs are held;
  * GENERATE writes trigs, notes, ACNT and SLDE locks on steps within the
    track length only, in the pattern's scale (read from the firmware's own
    degree table), leaves trigless-lock steps, other tracks and other
    parameters' locks on kept trigs alone;
  * MUTATE keeps most of the line; UNDO puts the last line back;
  * a refused lock write rolls every written step back.

No full boot, device, filesystem or MIDI.

    python tests/test_acid_gen_native_emu.py --bank <bank>.smz4 --core <core build folder>
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader.sdk.elf import Elf
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE
from unicorn.m68k_const import (UC_CPU_M68K_CFV4E, UC_M68K_REG_A7,
    UC_M68K_REG_SR, UC_M68K_REG_D0, UC_M68K_REG_PC)

ACID_BASE = 0x1f9 + (74 - 64) * 32
ACNT, SLDE = ACID_BASE + 6, ACID_BASE + 7
GEN = [ACID_BASE + 12 + i for i in range(6)]
YES, NO, UP, DOWN = 12, 13, 14, 15
failures = []


def check(ok, what):
    print(('ok      ' if ok else 'FAIL    ') + what)
    if not ok:
        failures.append(what)


def run(bank, core):
    raw = bank.read_bytes()
    report = json.loads(bank.with_suffix('.smz4.json').read_text())
    assert hashlib.sha256(raw).hexdigest() == report['sha256']
    verification = json.loads((core / 'verification.json').read_text())
    main = (core / 'main.bin').read_bytes()
    assert hashlib.sha256(main).hexdigest() == verification['output']['main']['sha256']
    layout = verification['link']
    symbols = verification['symbols']
    elf = Elf.load(bank.with_suffix('.work') / 'main.elf')
    local = {s.name: s.value for s in elf.symbols if s.name}
    base, view, app, settings, selection = 0x44000000, 0x45000000, 0x45001000, 0x45002000, 0x45003000
    manager, proxy, matrix_model, matrix = 0x45004000, 0x45005000, 0x45006000, 0x45100000
    tracks, pages, event, fake_vtable = 0x45200000, 0x45008000, 0x45008100, 0x45009000
    pattern_settings, settings_vtable = 0x4500a000, 0x4500a100
    stop, get_data, notify, nop = 0x403b0000, 0x403b0100, 0x403b0200, 0x403b0300
    stack = 0x47fff000
    uc = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
    uc.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
    for address, size in ((0x40000000, 0x400000), (0x41b90000, 0x20000),
                          (base, 0x1000000), (view, 0x300000), (layout['ddr'][0], layout['ddr_size']),
                          (0x45400000, 0x200000), (0x47000000, 0x100000), (0x47ff0000, 0x10000)):
        uc.mem_map(address, size)
    uc.mem_write(0x40000400, main)
    lo, hi = layout['ddr']
    uc.mem_write(lo, main[layout['run_load'] - 0x40000400:layout['run_load'] - 0x40000400 + hi - lo])
    uc.mem_write(0x454e49a8, struct.pack('>I', 0x455f0000))   # the RTOS's current task, for the heap's mutex
    length, rels = struct.unpack_from('>II', raw, 52)
    image = bytearray(raw[80 + 4 * rels:80 + 4 * rels + length])
    for at in struct.unpack_from('>' + str(rels) + 'I', raw, 80):
        value = struct.unpack_from('>I', image, at)[0]
        struct.pack_into('>I', image, at, value + base)
    uc.mem_write(base, bytes(image))

    def put(address, *values):
        uc.mem_write(address, struct.pack('>' + str(len(values)) + 'I', *[v & 0xffffffff for v in values]))

    def word(address):
        return struct.unpack('>I', uc.mem_read(address, 4))[0]

    def ret(value=0):
        sp = uc.reg_read(UC_M68K_REG_A7)
        uc.reg_write(UC_M68K_REG_D0, value & 0xffffffff)
        uc.reg_write(UC_M68K_REG_PC, word(sp))
        uc.reg_write(UC_M68K_REG_A7, sp + 4)

    state = dict(drawn=[], track=4, type=74, held=0, notifications=[], invalidations=0, refuse_after=None, sets=0,
                 sound={ACNT: 0, SLDE: 0, GEN[0]: 100, GEN[1]: 50, GEN[2]: 40, GEN[3]: 80, GEN[4]: 20, GEN[5]: 40})
    native = {a: 0 for a in (0x40029faa, 0x40029f32, 0x4002817a, 0x40037942, 0x400387b4, 0x400379a8,
                             0x40027f3a, 0x4002868a)}
    heap = [0x47000000]

    def hook(uc, pc, size, user):
        sp = uc.reg_read(UC_M68K_REG_A7)
        if pc in native:
            native[pc] += 1
        if pc == 0x400387b4:
            state['sets'] += 1
            if state['refuse_after'] is not None and state['sets'] > state['refuse_after']:
                ret()                                   # a full lock pool: the write does nothing
        elif pc in (0x4010350c, 0x401036d0):
            result = heap[0]
            heap[0] += (word(sp + 4) + 15) & ~15
            ret(result)
        elif pc == get_data:
            ret(word(word(sp + 4) + 16))
        elif pc == notify or pc == nop:
            ret()
        elif pc == 0x400c347c:
            state['notifications'].append(bytes(uc.mem_read(word(sp + 12), 24)).split(b'\0')[0].decode())
            ret()
        elif pc in (0x4016e804, 0x4016e9c8):
            ret(app)
        elif pc == 0x40018458:
            ret(settings)
        elif pc == 0x4001ff74:
            ret(state['track'])
        elif pc == 0x40019000:
            ret(manager)
        elif pc == 0x4001c422:
            ret(proxy)
        elif pc == 0x40030622:
            ret(state['type'])
        elif pc == 0x40039160:
            uc.mem_write(word(sp + 12), b'\0')
            ret(state['sound'].get(word(sp + 8), 0) << 8)
        elif pc in (0x400c3340, 0x400c3062):
            ret(0)
        elif pc == 0x400c3582:
            ret(state['held'])
        elif pc == 0x400c2d56:
            ret(4711)
        elif pc == 0x400ffe22:
            state['invalidations'] += 1
            ret()
        elif pc == 0x400f9478:
            ret(0x45009800)
        elif pc in (0x400f7fb6, 0x400f7d9a):
            state['drawn'].append(('box', [word(sp + 8 + 4 * i) for i in range(4)]))
            ret()
        elif pc == 0x400f8b68:
            text = bytes(uc.mem_read(word(sp + 24), 32)).split(b'\0')[0].decode()
            state['drawn'].append(('text', [word(sp + 12), word(sp + 16)], text))
            ret()

    boundaries = set(native) | {0x4010350c, 0x401036d0, get_data, notify, nop, 0x400c347c, 0x4016e804,
        0x4016e9c8, 0x40018458, 0x4001ff74, 0x40019000, 0x4001c422, 0x40030622, 0x40039160,
        0x400c3340, 0x400c3062, 0x400c3582, 0x400c2d56, 0x400ffe22, 0x400f9478, 0x400f7fb6,
        0x400f7d9a, 0x400f8b68}
    for address in boundaries:
        uc.hook_add(UC_HOOK_CODE, hook, begin=address, end=address)

    def call(address, *args):
        uc.reg_write(UC_M68K_REG_SR, 0x2700)
        uc.reg_write(UC_M68K_REG_A7, stack)
        put(stack, stop, *args)
        try:
            uc.emu_start(address, stop, count=20000000)
        except Exception as error:
            raise RuntimeError('PC ' + hex(uc.reg_read(UC_M68K_REG_PC))) from error
        assert uc.reg_read(UC_M68K_REG_PC) == stop, hex(uc.reg_read(UC_M68K_REG_PC))
        value = uc.reg_read(UC_M68K_REG_D0)
        return value if value < 0x80000000 else value - 0x100000000

    put(fake_vtable + 0x28, get_data)
    put(fake_vtable + 0x10, notify)
    put(fake_vtable + 0x3c, nop)
    put(matrix_model, fake_vtable)
    put(matrix_model + 16, matrix)
    for t in range(13):
        model = manager + (t + 1) * 0x70
        put(model, fake_vtable)
        put(model + 16, tracks + t * 0x499)
        put(model + 0x2c, matrix_model)
        put(model + 0x38, t)
    # the pattern's settings record, as ARP reads it: +1Eh scale, +20h root
    put(manager + 0x2c, settings_vtable)
    put(settings_vtable + 0x28, get_data)
    put(manager + 0x2c + 16, pattern_settings)
    put(view, 0x401c9a9c)
    put(view + 0x68, app, selection, 0, settings)
    put(view + 0x7c, pages)
    put(pages, 6)
    put(view + 0x88, 0x14)
    put(proxy, 0x401c3d4c)                 # the Sound parameter proxy (lock set/get at +68)
    put(symbols['core:core_machine_ui_definitions'], base + local['acid_ui'])
    check(call(symbols['core:core_machine_bind'], base + local['acid_machine'], 1) == 1, 'the core binds SY ACID')
    module = base + local['acid_generator_module']
    init, subs, count = word(module + 4), word(module + 8), word(module + 12)
    handlers = {word(subs + 8 * i): word(subs + 8 * i + 4) for i in range(count)}
    pre_key, encoder = handlers[0x302], handlers[0x103]
    api = event + 0x100
    put(api, 3, symbols['core:core_machine_ui_api'])
    check(call(init, api) == 0, 'the module initializes')

    def tap(key, taken=True):
        results = []
        for flags in (1, 0):
            put(event + 12, key, flags)
            results.append(call(pre_key, view, event, 1))
        return results[0] != 0

    def lock_get(step, id_):
        return call(0x40037942, view, step, id_)

    def degrees(scale):
        row = scale + 1
        at = 0x40248b38 + 64 * row - 0x40000400
        return {struct.unpack_from('>i', main, at + 4 * i)[0] % 12 for i in range(8, 16)}

    record = lambda t: tracks + t * 0x499

    def snapshot(t, n):
        r = record(t)
        data = bytes(uc.mem_read(r, 0x499))
        steps = []
        for s in range(64):
            flags = struct.unpack_from('>H', data, 2 * s)[0]
            steps.append((flags & 1, data[0x2c0 + s], lock_get(s, ACNT) if s < n else None,
                          lock_get(s, SLDE) if s < n else None, flags))
        return steps

    def setup(t, n, scale=-1, root=0):
        uc.mem_write(matrix, bytes([255]) * 13 * 0x2447)
        uc.mem_write(tracks, bytes(13 * 0x499))
        for tt in range(13):
            uc.mem_write(record(tt) + 0x2c0, bytes([255]) * 64)
            uc.mem_write(record(tt) + 0x3c5, bytes([36]))
            uc.mem_write(record(tt) + 0x3c9, struct.pack('>H', n))
        uc.mem_write(pattern_settings + 0x1e, struct.pack('>bxb', scale, root))
        state['track'] = t
        r = record(t)
        for s in (0, 3, 6, 9):                     # some trigs of the user's, one with a filter lock
            if s < n:
                uc.mem_write(r + 2 * s, struct.pack('>H', 0x7801))
        if n > 5:
            uc.mem_write(r + 10, struct.pack('>H', 0x0004))   # step 6: a trigless lock
        uc.mem_write(record(1), struct.pack('>H', 0x7801))   # another track's trig
        call(0x400387b4, view, 0, ACID_BASE, 0x3300)         # a CUT lock on step 1

    put(view + 0x90, 2)
    for t, n, scale, root in ((4, 16, -1, 0), (2, 64, 5, 2), (11, 7, 0, 9), (7, 32, 12, 4)):
        setup(t, n, scale, root)
        before = snapshot(t, n)
        other = bytes(uc.mem_read(record(1), 0x499))
        put(view + 0x90, 2)
        state['notifications'] = []
        check(tap(YES) and call(base + local['acid_menu_idle'], view) == 0, f'track {t + 1}, {n} steps: YES opens the menu')
        check(call(encoder, view, event, ACID_BASE) == 1, 'the menu takes the encoders')
        for _ in range(3):
            tap(UP)
        tap(YES)
        check(state['notifications'] == ['NEW LINE'], f'GENERATE: {state["notifications"]}')
        after = snapshot(t, n)
        allowed = degrees(scale) if scale >= 0 else {0, 2, 3, 5, 7, 8, 10}
        key_root = root if scale >= 0 else 0
        played = [s for s in range(n) if after[s][0]]
        check(len(played) >= n // 3, f'{len(played)} trigs on {n} steps')
        check(all(after[s][1] <= 127 and (after[s][1] - key_root) % 12 in allowed for s in played),
              'every note is in the scale' + (f' (scale {scale}, root {root})' if scale >= 0 else ' (none: minor)'))
        check(all(after[s][2] in (-1, 0x100) and after[s][3] in (-1, 0x100) for s in played),
              'ACNT/SLDE: a lock of ON, or none')
        check(any(after[s][2] == 0x100 for s in played), 'some accents')
        check(all(after[s][3] < 0 or after[(s - 1) % n][0] for s in played), 'a slide only follows a trig')
        check(all(after[s] == before[s] for s in range(n, 64)), 'steps past the track length untouched')
        if n > 6:
            check(after[5] == before[5], 'the trigless lock step untouched')
        check(bytes(uc.mem_read(record(1), 0x499)) == other, 'another track untouched')
        if after[0][0]:
            check(lock_get(0, ACID_BASE) == 0x3300, "a kept trig keeps its other locks")
        # MUTATE
        state['notifications'] = []
        tap(YES)
        tap(DOWN)
        tap(YES)
        mutated = snapshot(t, n)
        changed = sum(mutated[s][:4] != after[s][:4] for s in range(n))
        check(state['notifications'] == ['LINE MUTATED'] and changed < n * 0.6,
              f'MUTATE: {state["notifications"]}, {changed} of {n} steps changed')
        check(all((mutated[s][1] - key_root) % 12 in allowed for s in range(n) if mutated[s][0] and s != 5),
              'the mutated line stays in the scale')
        # UNDO the mutation
        state['notifications'] = []
        tap(YES)
        tap(DOWN)
        tap(YES)
        undone = snapshot(t, n)
        check(state['notifications'] == ['LINE RESTORED'] and
              [u[:4] for u in undone] == [a[:4] for a in after], 'UNDO restores the line before MUTATE')
        state['notifications'] = []
        tap(YES)
        tap(YES)
        check(state['notifications'] == ['NOTHING TO UNDO'], 'a second UNDO: nothing to undo')
        tap(YES)
        tap(NO)
        check(call(base + local['acid_menu_idle'], view) == 0 and call(encoder, view, event, ACID_BASE) == 0,
              'NO closes the menu')

    # the menu as the SYN page draws it
    put(view + 0x90, 2)
    tap(YES)
    state['drawn'] = []
    check(call(base + local['acid_menu_draw'], view, 0x45009900) == 1, 'the open menu draws')
    texts = [d[2] for d in state['drawn'] if d[0] == 'text']
    check(texts[:4] == ['ACID GENERATOR', 'GENERATE NEW LINE', 'MUTATE LINE', 'UNDO LAST'], f'menu text: {texts}')
    check(all(0 <= v <= 127 for d in state['drawn'] for v in d[1]), 'everything drawn inside the screen')
    tap(NO)
    state['drawn'] = []
    check(call(base + local['acid_menu_draw'], view, 0x45009900) == 0 and not state['drawn'], 'a closed menu draws nothing')

    # a refused lock write: every written step goes back
    setup(4, 16)
    before = snapshot(4, 16)
    state['refuse_after'] = state['sets'] + 3
    state['notifications'] = []
    tap(YES)
    tap(UP)
    tap(UP)
    tap(YES)
    state['refuse_after'] = None
    check(state['notifications'] == ['COULD NOT APPLY'], f'refused lock: {state["notifications"]}')
    restored = snapshot(4, 16)
    check([r[:4] for r in restored] == [b[:4] for b in before], 'refused lock: the pattern is as it was')

    # UNDO after GENERATE brings back the user's trigs and notes
    setup(4, 16)
    before = snapshot(4, 16)
    tap(YES)
    tap(UP)
    tap(UP)
    tap(YES)
    tap(YES)
    tap(DOWN)
    tap(DOWN)
    tap(YES)
    check([r[:4] for r in snapshot(4, 16)] == [b[:4] for b in before], 'UNDO after GENERATE: trigs, notes, ACNT, SLDE back')

    # where the menu must not open
    for page in (0, 1):
        put(view + 0x90, page)
        check(not tap(YES), f'SYN page {page + 1}: YES stays native')
    put(view + 0x90, 2)
    state['type'] = 70
    check(not tap(YES), 'another machine: YES stays native')
    state['type'] = 74
    state['held'] = 1
    check(not tap(YES), 'trigs held: YES stays native')
    state['held'] = 0
    check(all(native.values()), 'every native ran: ' + str({hex(k): v for k, v in native.items()}))
    print(f'{len(failures)} failed')
    return 1 if failures else 0


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bank', type=Path, required=True)
    parser.add_argument('--core', type=Path, required=True)
    args = parser.parse_args()
    sys.exit(run(args.bank.resolve(), args.core.resolve()))
