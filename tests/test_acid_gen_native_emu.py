# SPDX-License-Identifier: GPL-2.0-or-later
"""ACID GEN (mods/acid-gen-st), the acid line generator's TRIG page, against
OS 1.42's own pattern code, in Unicorn's ColdFire V4e.

The bank's linked module, the core's module initialization (host API) and
machine binding run; the native track model setters (note trig on 40029f32(t,s,1), trig
off 40029f32, NOTE 4002817a, velocity 40028362), the trig reset they call,
the length reader and the per-step lock getter, setter and clearer with the
core's ID translation, and the stock page descriptor, all run as OS 1.42 code
on fixture pattern memory. The UI controller, app, pattern manager, view
state, held keys, notifications and drawing primitives are fixtures. Checked:

  * PAGE_SYNC adds its page last on an audio track's TRIG view (after POLY's
    and ARP's when they are there), none on MIDI's; PAGE_LAYOUT names it;
    encoders A..F edit its settings, LEV stays native;
  * the menu opens only on its page, not on the TRIG pages before it, not
    while trigs are held; TRIG + YES generates at once; TRIG + REC/PLAY/STOP
    are taken there; FUNC + YES stays native;
  * GENERATE writes trigs and notes on steps within the track length only,
    in the pattern's scale (read from the firmware's own degree table);
    accents as ACNT locks and slides as SLDE locks on SY ACID, as velocity
    on another machine (no slides there); it leaves trigless-lock steps,
    other tracks and other parameters' locks on kept trigs alone;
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
REC, PLAY, STOP, YES, NO, UP, DOWN, TRIG, FUNC = 9, 10, 11, 12, 13, 14, 15, 0x13, 1
TRIG_VIEW, MAIN_SCREEN = 0x401c9a9c, 0x401c849c
PAGE_SYNC, PAGE_LAYOUT = 9, 11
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
    ui, node, main_screen, bitmap = 0x4500b000, 0x4500b200, 0x4500b300, 0x4500c000
    stop, get_data, notify, nop, tail = 0x403b0000, 0x403b0100, 0x403b0200, 0x403b0300, 0x403b0400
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

    state = dict(track=4, type=74, selected=0, keys=set(), notifications=[], invalidations=0,
                 refuse_after=None, sets=0, drawn=[], tails=0, dots=[], delta=0)
    native = {a: 0 for a in (0x40029f32, 0x4002787c, 0x4002817a, 0x40028362, 0x40037942, 0x400387b4,
                             0x400379a8, 0x40027f3a, 0x4002868a)}
    heap = [0x47000000]

    def hook(uc, pc, size, user):
        sp = uc.reg_read(UC_M68K_REG_A7)
        if pc in native:
            native[pc] += 1
        if pc == 0x400387b4:
            state['sets'] += 1
            if state['refuse_after'] is not None and state['sets'] > state['refuse_after']:
                ret()                                   # a full lock pool: the write does nothing
        elif pc in (0x4010350c, 0x401036d0, 0x4010394c):
            result = heap[0]
            heap[0] += (word(sp + 4) + 15) & ~15
            ret(result)
        elif pc == 0x40103958:
            ret()
        elif pc == get_data:
            ret(word(word(sp + 4) + 16))
        elif pc in (notify, nop):
            ret()
        elif pc == tail:
            state['tails'] += 1
            ret()
        elif pc == 0x400c347c:
            state['notifications'].append(bytes(uc.mem_read(word(sp + 12), 24)).split(b'\0')[0].decode())
            ret()
        elif pc in (0x4016e804, 0x4016e9c8):
            ret(app)
        elif pc == 0x4016e044:
            ret(ui)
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
        elif pc in (0x400c3340, 0x400c3062):
            ret(0)
        elif pc == 0x400c3582:
            ret(state['selected'])
        elif pc == 0x40102f40:
            ret(1 if word(sp + 4) in state['keys'] else 0)
        elif pc == 0x400c2d56:
            ret(4711)
        elif pc == 0x400ffe22:
            state['invalidations'] += 1
            ret()
        elif pc == 0x400f6866:
            ret(state['delta'])
        elif pc == 0x400f6884:
            ret(0)
        elif pc == 0x400f6a96:
            ret(word(sp + 12) * 256)                    # one whole value per tick
        elif pc == 0x4003a1c2:
            state['dots'].append((word(sp + 12), word(sp + 16)))
            ret()
        elif pc == 0x400f9478:
            ret(0x45009800)
        elif pc in (0x400f7fb6, 0x400f7d9a):
            state['drawn'].append(('box', [word(sp + 8 + 4 * i) for i in range(4)]))
            ret()
        elif pc == state.get('prefs_at'):
            key, values, count, write = (word(sp + 4 + 4 * i) for i in range(4))
            state['pref_calls'].append((key, count, write))
            if write:
                state['store'][key] = [word(values + 4 * i) for i in range(count)]
                ret(1)
            elif key in state['store'] and len(state['store'][key]) == count:
                put(values, *state['store'][key])
                ret(1)
            else:
                ret(0)
        elif pc == 0x400f8b68:
            text = bytes(uc.mem_read(word(sp + 24), 32)).split(b'\0')[0].decode()
            state['drawn'].append(('text', [word(sp + 12), word(sp + 16)], text))
            ret()
        elif pc == 0x400f8bd0:
            fmt = bytes(uc.mem_read(word(sp + 24), 16)).split(b'\0')[0].decode()
            arg = word(sp + 28)
            text = bytes(uc.mem_read(arg, 16)).split(b'\0')[0].decode() if fmt == '%s' else \
                fmt.replace('%d', str(arg if arg < 0x80000000 else arg - 0x100000000))
            state['drawn'].append(('text', [word(sp + 12), word(sp + 16)], text))
            ret()

    boundaries = set(native) | {0x4010350c, 0x401036d0, 0x4010394c, 0x40103958, get_data, notify, nop, tail,
        0x400c347c, 0x4016e804, 0x4016e9c8, 0x4016e044, 0x40018458, 0x4001ff74, 0x40019000, 0x4001c422,
        0x40030622, 0x400c3340, 0x400c3062, 0x400c3582, 0x40102f40, 0x400c2d56, 0x400ffe22, 0x400f6866,
        0x400f6884, 0x400f6a96, 0x4003a1c2, 0x400f9478, 0x400f7fb6, 0x400f7d9a, 0x400f8b68, 0x400f8bd0}
    for address in boundaries:
        uc.hook_add(UC_HOOK_CODE, hook, begin=address, end=address)
    # The core's preferences (key 1..8): a store in the fixture.
    state.update(prefs_at=symbols['core:core_preferences'], store={}, pref_calls=[])
    uc.hook_add(UC_HOOK_CODE, hook, begin=state['prefs_at'], end=state['prefs_at'])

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

    # the pattern: track models (vtable: +10h notify, +28h data, +3Ch edit), lock matrix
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
    put(manager + 0x2c, settings_vtable)               # PatternSettings: +1Eh scale, +20h root
    put(settings_vtable + 0x28, get_data)
    put(manager + 0x2c + 16, pattern_settings)
    # The TRIG view the MainScreen shows (syntakt/trig-pages.h). Its native
    # tail (vtable +B8h) is redirected to a fixture for the drawing checks.
    put(view, TRIG_VIEW)
    put(view + 0x68, app, selection, 0, settings)
    put(view + 0x88, 0x13)
    put(proxy, 0x401c3d4c)                             # the Sound parameter proxy (lock set/get at +68)
    put(ui + 0x40 + 0x1c, node)
    put(node + 8, main_screen)
    put(main_screen, MAIN_SCREEN)
    put(main_screen + 0xc0, view)
    native_tail = word(TRIG_VIEW + 0xb8)
    uc.hook_add(UC_HOOK_CODE, lambda uc, pc, size, user: (state.__setitem__('tails', state['tails'] + 1), ret()),
                begin=native_tail, end=native_tail)
    put(symbols['core:core_machine_ui_definitions'], base + local['acid_ui'])
    check(call(symbols['core:core_machine_bind'], base + local['acid_machine'], 1) == 1, 'the core binds SY ACID')
    module = base + local['acid_gen_module']
    init, subs, count = word(module + 4), word(module + 8), word(module + 12)
    handlers = {word(subs + 8 * i): word(subs + 8 * i + 4) for i in range(count)}
    key_handler, encoder, draw, native_op = handlers[2], handlers[3], handlers[0x101], handlers[11]
    api = event + 0x100
    put(api, 3, symbols['core:core_machine_ui_api'])
    check(call(init, api) == 0, 'the module initializes with the core host API')
    check(word(base + local['st_trig_gen_bank']) == 1, 'and announces its page (st_trig_gen_bank)')

    def vector(first, extra=0):
        """The native vector {first, 3}, capacity 8, then PAGE_SYNC. With extra
        POLY/ARP pages it is laid out as their st_trig_set does in a bank
        with GEN: their pages, then GEN's (tests/test_st_trig_pages.c covers
        those transitions)."""
        added = extra + (1 if extra else 0)
        put(pages, first, 3, *([3] * added))
        put(view + 0x7c, pages, pages + 4 * (2 + added), pages + 32)
        put(view + 0x90, 0)
        put(event + 0x200, view, 0)
        call(native_op, PAGE_SYNC, event + 0x200, event + 0x210)
        return (word(view + 0x80) - word(view + 0x7c)) // 4

    def page(i):
        put(view + 0x90, i)

    def key(code, flags=1):
        put(event + 12, code, flags)
        return call(key_handler, app, event)

    def tap(code):
        a = key(code, 1)
        b = key(code, 0)
        return a or b

    def turn(knob, delta):
        state['delta'] = delta
        put(event + 12, knob)
        return call(encoder, app, event)

    def lock_get(step, id_):
        return call(0x40037942, view, step, id_)

    def degrees(scale):
        at = 0x40248b38 + 64 * (scale + 1) - 0x40000400
        return {struct.unpack_from('>i', main, at + 4 * i)[0] % 12 for i in range(8, 16)}

    def texts():
        return [d[2] for d in state['drawn'] if d[0] == 'text']

    record = lambda t: tracks + t * 0x499

    # the page: last on audio tracks, none on MIDI
    check(vector(2) == 3, 'a digital track without POLY/ARP: TRIG, page 3, the generator')
    check(vector(1) == 3, 'an analog track: the same')
    check(vector(26) == 2, 'a MIDI track: no generator page')
    check(vector(2, 2) == 5, "with ARP's two pages: the generator after them (5 pages)")
    check(vector(2, 3) == 6, "with POLY's and ARP's: 6 pages")
    vector(2, 2)
    put(event + 0x220, 3)
    page(4)
    desc = call(native_op, PAGE_LAYOUT, event + 0x220, event + 0x230)
    d = word(event + 0x230)
    check(desc == 1 and bytes(uc.mem_read(word(d + 4), 14)) == b'Acid generator' and
          all(word(d + 8 + 4 * i) == 0 for i in range(8)), 'PAGE_LAYOUT: "Acid generator", no native controls')
    page(3)
    check(call(native_op, PAGE_LAYOUT, event + 0x220, event + 0x230) == 0, "ARP's page keeps its own layout")

    # drawing and encoders
    page(4)
    state['drawn'], state['dots'], state['tails'] = [], [], 0
    call(draw, view, bitmap, 0)
    check(texts()[:2] == ['DENS', '90'] and 'MUT' in texts() and '32' in texts(),
          f'the page draws its settings: {texts()}')
    check(state['tails'] == 1 and state['dots'] == [(5, 4)], 'then the native tail and the page dots (5/5)')
    check(turn(1, 5) == 1, 'encoder A is taken')
    check(turn(9, 5) == 0, 'LEV stays native')
    state['drawn'] = []
    call(draw, view, bitmap, 0)
    check(texts()[1] == '95', 'DENS 90 + 5 = 95')
    turn(1, 100)
    state['drawn'] = []
    call(draw, view, bitmap, 0)
    check(texts()[1] == '127', 'DENS stops at 127')
    turn(1, -27)
    page(3)
    check(turn(1, 5) == 0, "on ARP's page the encoders are not the generator's")
    state['drawn'] = []
    call(draw, view, bitmap, 0)
    check(not state['drawn'], "nothing drawn on ARP's page")

    def setup(t, n, scale=-1, root=0, machine=74):
        uc.mem_write(matrix, bytes([255]) * 13 * 0x2447)
        uc.mem_write(tracks, bytes(13 * 0x499))
        for tt in range(13):
            uc.mem_write(record(tt) + 0x80, bytes([255]) * 64)
            uc.mem_write(record(tt) + 0x2c0, bytes([255]) * 64)
            uc.mem_write(record(tt) + 0x3c5, bytes([36]))
            uc.mem_write(record(tt) + 0x3c2, struct.pack('>H', 0x0080))   # the track's default trig types: SYN on
            uc.mem_write(record(tt) + 0x3c9, struct.pack('>H', n))
        uc.mem_write(pattern_settings + 0x1e, struct.pack('>bxb', scale, root))
        state['track'], state['type'] = t, machine
        r = record(t)
        for s in (0, 3, 6, 9):
            if s < n:
                uc.mem_write(r + 2 * s, struct.pack('>H', 0x0001))   # note trigs (40029f32(t,s,1))
        if n > 5:
            uc.mem_write(r + 10, struct.pack('>H', 0x7801))   # step 6: a trigless lock (40029faa(t,s,1))
        uc.mem_write(record(1), struct.pack('>H', 0x0001))
        call(0x400387b4, view, 0, ACID_BASE, 0x3300)         # another lock on step 1
        vector(2, 2)
        page(4)

    def snapshot(t, n, acid=True):
        data = bytes(uc.mem_read(record(t), 0x499))
        steps = []
        for s in range(64):
            flags = struct.unpack_from('>H', data, 2 * s)[0]
            plays = call(0x4002787c, manager + (t + 1) * 0x70, s) & 0xff   # the OS: a note trig
            steps.append((plays, data[0x2c0 + s], data[0x80 + s],
                          lock_get(s, ACNT) if s < n and acid else None,
                          lock_get(s, SLDE) if s < n and acid else None, flags))
        return steps

    for t, n, scale, root, machine in ((4, 16, -1, 0, 74), (2, 64, 5, 2, 74), (11, 7, 0, 9, 74), (7, 32, 12, 4, 74),
                                       (0, 16, -1, 0, 66), (9, 32, 5, 2, 70)):
        acid = machine == 74
        setup(t, n, scale, root, machine)
        before = snapshot(t, n, acid)
        other = bytes(uc.mem_read(record(1), 0x499))
        state['notifications'] = []
        name = f'track {t + 1}, {n} steps, machine {machine}'
        check(tap(YES), name + ': YES opens the menu')
        check(turn(2, 3) == 1, 'the open menu takes the encoders')
        for _ in range(3):
            tap(UP)
        tap(YES)
        check(state['notifications'] == ['NEW LINE'], f'GENERATE: {state["notifications"]}')
        after = snapshot(t, n, acid)
        allowed = degrees(scale) if scale >= 0 else {0, 2, 3, 5, 7, 8, 10}
        key_root = root if scale >= 0 else 0
        played = [s for s in range(n) if after[s][0]]
        check(len(played) >= n // 3, f'{len(played)} trigs on {n} steps')
        check(all((after[s][1] - key_root) % 12 in allowed for s in played), 'every note is in the scale')
        if acid:
            check(all(after[s][3] in (-1, 0x100) and after[s][4] in (-1, 0x100) for s in played),
                  'SY ACID: ACNT/SLDE locks of ON, or none')
            check(any(after[s][3] == 0x100 for s in played), 'some accents')
            check(all(after[s][4] < 0 or after[(s - 1) % n][0] for s in played), 'a slide only follows a trig')
            check(all(after[s][2] == before[s][2] or not after[s][0] for s in range(n)), 'velocity untouched')
        else:
            check(all(after[s][2] in (255, 127) for s in played) and any(after[s][2] == 127 for s in played),
                  'another machine: accents as velocity 127, the rest the track default')
            check(all(lock_get(s, ACNT) < 0 and lock_get(s, SLDE) < 0 for s in range(n)), 'and no ACNT/SLDE locks')
        check(all(after[s] == before[s] for s in range(n, 64)), 'steps past the track length untouched')
        if n > 6:
            check(after[5] == before[5], 'the trigless lock step untouched')
        check(bytes(uc.mem_read(record(1), 0x499)) == other, 'another track untouched')
        if after[0][0]:
            check(lock_get(0, ACID_BASE) == 0x3300, 'a kept trig keeps its other locks')
        state['notifications'] = []
        tap(YES)
        tap(DOWN)
        tap(YES)
        mutated = snapshot(t, n, acid)
        changed = sum(mutated[s][:5] != after[s][:5] for s in range(n))
        check(state['notifications'] == ['LINE MUTATED'] and changed < n * 0.6,
              f'MUTATE: {state["notifications"]}, {changed} of {n} steps changed')
        check(all((mutated[s][1] - key_root) % 12 in allowed for s in range(n) if mutated[s][0] and s != 5),
              'the mutated line stays in the scale')
        state['notifications'] = []
        tap(YES)
        tap(DOWN)
        tap(YES)
        check(state['notifications'] == ['LINE RESTORED'] and
              [u[:5] for u in snapshot(t, n, acid)] == [a[:5] for a in after], 'UNDO restores the line before MUTATE')
        state['notifications'] = []
        tap(YES)
        tap(YES)
        check(state['notifications'] == ['NOTHING TO UNDO'], 'a second UNDO: nothing to undo')
        tap(YES)
        tap(NO)
        check(turn(1, 0) == 1 and not tap(NO), 'NO closes the menu; NO alone stays native')

    # the menu as the page draws it
    setup(4, 16)
    tap(YES)
    state['drawn'] = []
    call(draw, view, bitmap, 0)
    check(texts()[:4] == ['ACID GENERATOR', 'GENERATE NEW LINE', 'MUTATE LINE', 'UNDO LAST'], f'menu text: {texts()}')
    check(all(0 <= v <= 127 for d in state['drawn'] for v in d[1]), 'everything drawn inside the screen')
    tap(NO)

    # TRIG + YES generates at once; TRIG + REC/PLAY/STOP are taken; FUNC + YES is native
    setup(4, 16)
    state['notifications'] = []
    state['keys'] = {TRIG}
    check(tap(YES) and state['notifications'] == ['NEW LINE'], 'TRIG + YES: a new line at once')
    check(all(tap(k) for k in (REC, PLAY, STOP)), 'TRIG + REC/PLAY/STOP: taken on this page')
    state['keys'] = {FUNC}
    check(not tap(YES), 'FUNC + YES: native (save)')
    state['keys'] = set()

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
    check([r[:5] for r in snapshot(4, 16)] == [b[:5] for b in before], 'refused lock: the pattern is as it was')

    # UNDO after GENERATE, on another machine too
    for machine in (74, 66):
        setup(4, 16, machine=machine)
        before = snapshot(4, 16, machine == 74)
        tap(YES)
        tap(UP)
        tap(UP)
        tap(YES)
        tap(YES)
        tap(DOWN)
        tap(DOWN)
        tap(YES)
        check([r[:5] for r in snapshot(4, 16, machine == 74)] == [b[:5] for b in before],
              f'machine {machine}: UNDO after GENERATE brings trigs, notes, velocity, ACNT, SLDE back')

    # where the menu must not open
    setup(4, 16)
    for p in (0, 1, 2, 3):
        page(p)
        check(not tap(YES), f'TRIG page {p + 1}: YES stays native')
    page(4)
    state['selected'] = 1
    check(not tap(YES), 'trigs held: YES stays native')
    state['selected'] = 0
    put(main_screen, 0)
    check(not tap(YES) and turn(1, 1) == 0, 'another screen on top: nothing taken')
    put(main_screen, MAIN_SCREEN)
    # UNDO only over the line the generator wrote (0.2.0): an edit, or another
    # project loaded at the same address, leaves the pattern alone.
    setup(4, 16)
    state['notifications'] = []
    tap(YES)
    tap(UP)
    tap(UP)
    tap(YES)
    check(state['notifications'] == ['NEW LINE'], 'a new line to undo')
    written = snapshot(4, 16)
    step = next(s for s in range(16) if written[s][0])
    uc.mem_write(record(4) + 0x2c0 + step, bytes([(written[step][1] + 1) % 128]))
    changed = snapshot(4, 16)
    state['notifications'] = []
    tap(YES)
    tap(DOWN)
    tap(DOWN)
    tap(YES)
    check(state['notifications'] == ['PATTERN CHANGED, NO UNDO'] and snapshot(4, 16) == changed,
          f'UNDO after the pattern changed: refused, nothing written ({state["notifications"]})')

    # The shared settings on the unit: written once the page is left, read at start.
    tick = handlers[0]
    setup(9, 16)
    state['pref_calls'] = []
    turn(3, 7)
    turn(5, -4)
    call(tick, ui)
    check(not any(w for _, _, w in state['pref_calls']), 'no write while the page is shown')
    page(0)
    call(tick, ui)
    call(tick, ui)
    writes = [c for c in state['pref_calls'] if c[2]]
    want = [0x41470001, (90 << 24) | (40 << 16) | (37 << 8) | 64, (16 << 8) | 32]
    check(writes == [(5, 3, 1)] and state['store'].get(5) == want,
          f'leaving the page writes key 5 once: {writes} {[hex(v) for v in state["store"].get(5, [])]}')
    check(call(init, api) == 0, 'the module starts again (power-on)')
    setup(9, 16)
    state['drawn'] = []
    call(draw, view, bitmap, 0)
    check(texts()[:6] == ['DENS', '90', 'ACCP', '40', 'SLDP', '37'], f'every track starts from the saved set: {texts()[:6]}')
    state['store'][5] = [0x41470001, 0xff000000, 0]
    check(call(init, api) == 0, 'a record out of range')
    setup(9, 16)
    state['drawn'] = []
    call(draw, view, bitmap, 0)
    check(texts()[:2] == ['DENS', '90'] and texts()[4:6] == ['SLDP', '30'], f'is ignored: the defaults ({texts()[:6]})')

    check(all(native.values()), 'every native ran: ' + str({hex(k): v for k, v in native.items()}))
    print(f'{len(failures)} failed')
    return 1 if failures else 0


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bank', type=Path, required=True)
    parser.add_argument('--core', type=Path, required=True)
    args = parser.parse_args()
    sys.exit(run(args.bank.resolve(), args.core.resolve()))
