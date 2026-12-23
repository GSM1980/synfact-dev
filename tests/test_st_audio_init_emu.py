"""The core's AUDIO bank installer and the modules' initializers (core 2.19), in Unicorn.

Runs audio_machine_install from a core build's AUDIO image on real banks'
AUDIO sections: every machine is published, each initializer runs once and in
order, a bank with none still installs, a bank of modules alone runs its own,
and a bad list (or checksum) publishes nothing. Integer code only.

  python tests/test_st_audio_init_emu.py --core <core build folder> --bank <smz4 with filter-st> [--bank ...]
"""
import argparse, json, struct, sys, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from elekloader.sdk.elf import Elf                                       # noqa: E402
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE   # noqa: E402
from unicorn.m68k_const import UC_CPU_M68K_CFV4E, UC_M68K_REG_A7, UC_M68K_REG_PC, UC_M68K_REG_SR  # noqa: E402

LOAD, BANK, STACK, STOP, DIRECTORY = 0x40000400, 0x4204f750, 0x80007f00, 0x4f000000, 0x40040f30

# AUDIO SRAM that a module of the bank frees and fills with the bank's own code (SMZ4.md)
WINDOWS = [(int(at, 16), size) for at, size in
           json.loads((ROOT / 'mods/sram-code-st/mod.json').read_text())['smz_module']['audio']['windows']]


def in_window(at, code, section):
    """at is inside a window, and what the initializer left there is the bank's."""
    return any(w <= at and at + len(code) <= w + size for w, size in WINDOWS) and any(code) and code in section


def install(core, sym, section, inits):
    u = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
    u.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
    for at, size in ((0x40000000, 0x8000000), (0x80000000, 0x10000), (STOP, 0x1000)): u.mem_map(at, size)
    u.mem_write(LOAD, core)
    u.mem_write(BANK, bytes(section))
    ran = []
    word = lambda at: struct.unpack('>I', u.mem_read(at, 4))[0]
    n, size = struct.unpack_from('>2I', section, 4)

    for at in inits: u.hook_add(UC_HOOK_CODE, lambda u, pc, length, _: ran.append(pc), begin=at, end=at)
    # The cache flush is privileged and has no memory effect here.
    u.hook_add(UC_HOOK_CODE, lambda *_: back(), begin=sym['audio_machine_flush'], end=sym['audio_machine_flush'])

    def back():
        sp = u.reg_read(UC_M68K_REG_A7)
        u.reg_write(UC_M68K_REG_PC, word(sp))
        u.reg_write(UC_M68K_REG_A7, sp + 4)
    u.reg_write(UC_M68K_REG_SR, 0x2700)
    u.mem_write(STACK, struct.pack('>I', STOP))
    u.reg_write(UC_M68K_REG_A7, STACK)
    u.emu_start(sym['audio_machine_install'], STOP, count=200000000)
    assert u.reg_read(UC_M68K_REG_PC) == STOP
    entry, state = [struct.unpack_from('>4I', section, 16 + 16 * i) for i in range(n)], u.mem_read(BANK + 16 + 16 * n, 384)
    published = [t for t, update, render, _ in entry
                 if word(sym['audio_machine_updates'] + 4 * (t - 52)) == update
                 and word(sym['audio_machine_renders'] + 4 * (t - 52)) == render
                 and u.mem_read(sym['audio_machine_types'] + t, 1)[0] == t - 52]
    return dict(types=[e[0] for e in entry], published=published, cleared=not any(state), ran=ran,
                multimode=word(DIRECTORY + 12), code=bytes(u.mem_read(word(DIRECTORY + 12), 32)))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--core', type=Path, required=True)
    p.add_argument('--bank', type=Path, action='append', required=True)
    a = p.parse_args()
    core = (a.core / 'audio.bin').read_bytes()
    sym = {s.name: s.value for s in Elf.load(a.core / 'audio/audio.elf').symbols if s.name}
    for path in a.bank:
        raw = path.read_bytes()
        at, size = struct.unpack_from('>2I', raw, 72)
        section = raw[48 + at:48 + at + size]
        n = struct.unpack_from('>I', section, 4)[0]
        state = 16 + 16 * n
        first = struct.unpack_from('>I', section, state)[0]
        inits, q = [], first - BANK
        while first and struct.unpack_from('>I', section, q)[0]:
            inits.append(struct.unpack_from('>I', section, q)[0]); q += 4

        def variant(*words, seal=True):
            b = bytearray(section)
            for where, value in words: struct.pack_into('>I', b, where, value & 0xffffffff)
            if seal: struct.pack_into('>I', b, 12, zlib.adler32(b[16:]))
            return b
        r = install(core, sym, section, inits)
        assert r['published'] == r['types'] and r['cleared'] and r['ran'] == inits, (path.name, r, inits)
        assert (r['multimode'] == 0x400019d6) == (not inits), hex(r['multimode'])
        if inits:
            assert r['multimode'] in range(BANK + state + 384, BANK + size) or in_window(r['multimode'], r['code'], section), hex(r['multimode'])
            assert not in_window(r['multimode'], bytes(32), section) and not in_window(0x8000c890, r['code'], section)
            r = install(core, sym, variant((state, 0)), inits)
            assert r['published'] == r['types'] and not r['ran'] and r['multimode'] == 0x400019d6
            # Each bad list needs the whole checksum again: the small banks are enough.
            low, end = BANK + state + 380, BANK + size
            bad = [[(state, low)], [(state, first + 1)], [(state, end)], [(first - BANK, low)], [(first - BANK, inits[0] + 1)],
                   [(first - BANK, end)], [(first - BANK + 4 * len(inits), end)]]
            for words in bad if size < 0x40000 else ():
                r = install(core, sym, variant(*words), inits)
                assert not r['published'] and not r['ran'] and r['multimode'] == 0x400019d6, (words, r)
        r = install(core, sym, variant((size - 4, 0x4e714e71), seal=False), inits)
        assert not r['published'] and not r['ran'], 'checksum'
        print('%s: %d machines, %d initializers' % (path.name, n, len(inits)))
    print('PASS: AUDIO bank install and module initializers')


if __name__ == '__main__': main()
