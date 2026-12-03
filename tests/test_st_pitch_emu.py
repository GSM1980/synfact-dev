"""Verify linked MAIN pitch, Microtune and POLY in the full-bank fixture."""
import argparse
import json
from pathlib import Path
import struct

from test_st_module_startup_emu import BANK, DESCRIPTORS, Startup, elf
from test_st_safe_boot_emu import RET, SP
from test_st_microtune_module import expected, factory
from unicorn.m68k_const import (
    UC_M68K_REG_A0, UC_M68K_REG_A1, UC_M68K_REG_A2, UC_M68K_REG_A3,
    UC_M68K_REG_A4, UC_M68K_REG_A5, UC_M68K_REG_A6, UC_M68K_REG_A7,
    UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_D2, UC_M68K_REG_D3,
    UC_M68K_REG_D4, UC_M68K_REG_D5, UC_M68K_REG_D6, UC_M68K_REG_D7,
    UC_M68K_REG_PC, UC_M68K_REG_SR,
)

SITE, RESUME = 0x400a4bb8, 0x400a4bbe
PITCHES, STATUS, BIAS = 0x80004688, 0x43bdd4c8, 0x8000f000
SAVED = (UC_M68K_REG_D1, UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4,
         UC_M68K_REG_D5, UC_M68K_REG_D6, UC_M68K_REG_D7, UC_M68K_REG_A0,
         UC_M68K_REG_A1, UC_M68K_REG_A2, UC_M68K_REG_A3, UC_M68K_REG_A4,
         UC_M68K_REG_A5, UC_M68K_REG_A6)


class Pitch(Startup):
    def __init__(self, core, bank, tuning, mask=0xfff, hz=440):
        self.preferences = {4: (tuning, 0, mask), 5: (hz,)}
        self.trace = None
        super().__init__(core, bank, 'full')
        image = elf.Elf.load(bank.with_suffix('.work') / 'main.elf')
        self.bank_symbols = {sym.name: BANK + sym.value for sym in image.symbols if sym.name}
        real = {pc for pc, name in self.init_entries.items() if name in ('MICROTUNE', 'POLY')}
        assert len(real) == 2
        for pc in real:
            del self.init_entries[pc]
        self.u.mem_map(0x80000000, 0x10000)
        assert self.call('core_modules_bind', DESCRIPTORS, self.count) == 1
        self.active = self.sym['core:core_pitch_active']
        self.native = self.sym['core:core_native_interest']
        assert self.word(self.active) == bool(mask and (tuning > 1 or hz != 440))

    def code(self, u, pc, size, user):
        if self.trace is not None:
            if pc == self.stop_at:
                u.emu_stop()
                return
            self.trace.append((pc, u.reg_read(UC_M68K_REG_SR)))
        if pc == self.sym['core:core_preferences']:
            key, addr, count, write = self.args(4)
            if write:
                self.preferences[key] = struct.unpack('>%dI' % count, u.mem_read(addr, 4 * count))
            else:
                words = self.preferences[key]
                assert len(words) == count
                u.mem_write(addr, struct.pack('>%dI' % count, *words))
            self.ret(1)
            return
        super().code(u, pc, size, user)

    def block(self, values, status):
        registers = {reg: 0x12110000 + i for i, reg in enumerate(SAVED)}
        for reg, value in registers.items():
            self.u.reg_write(reg, value)
        self.u.reg_write(UC_M68K_REG_SR, 0x2700)
        self.u.reg_write(UC_M68K_REG_A7, SP)
        self.w(STATUS, status)
        self.u.mem_write(PITCHES, struct.pack('>12i', *values))
        self.trace, self.stop_at = [], RESUME
        self.u.emu_start(SITE, 0, count=200000)
        instructions = len(self.trace)
        self.trace = None
        assert self.u.reg_read(UC_M68K_REG_PC) == RESUME
        assert self.u.reg_read(UC_M68K_REG_D0) == status
        assert self.u.reg_read(UC_M68K_REG_A7) == SP
        assert {reg: self.u.reg_read(reg) for reg in SAVED} == registers
        # Verify the real stock branch consumes the replayed MOVE's flags.
        self.u.emu_start(RESUME, 0, count=1)
        assert self.u.reg_read(UC_M68K_REG_PC) == (0x400a4c3e if status == 0 else 0x400a4bc0)
        return list(struct.unpack('>12i', self.u.mem_read(PITCHES, 48))), instructions

    def toggle_a4(self, symbol, *args):
        before = bytes(self.u.mem_read(self.native, 24))
        self.u.reg_write(UC_M68K_REG_SR, 0x2000)
        self.u.reg_write(UC_M68K_REG_A7, SP)
        self.u.mem_write(SP, struct.pack('>%dI' % (2 + len(args)), RET, 0, *args))
        self.trace, self.stop_at = [], RET
        self.u.emu_start(self.bank_symbols[symbol], RET, count=200000)
        masked = sum(bool(sr & 0x700) for _, sr in self.trace)
        self.trace = None
        assert bytes(self.u.mem_read(self.native, 24)) == before
        assert self.u.reg_read(UC_M68K_REG_PC) == RET
        return masked


def verify(core, bank):
    values = [((48 + i) << 16) + (i * 193) for i in range(12)]
    off = Pitch(core, bank, 0)
    patched = off.u.mem_read(SITE, 6)
    assert patched == b'\x4e\xf9' + struct.pack('>I', off.sym['core:core_pitch_hook'])
    for status in (0, 2):
        assert off.block(values, status) == (values, 5)
    on_masked = off.toggle_a4('mt_a4_change', 0, 1)
    adjusted, a4_count = off.block(values, 0)
    assert adjusted == [expected(factory()[0], 0, p, 441) for p in values]
    off_masked = off.toggle_a4('mt_a4_select')
    assert not off.word(off.active) and off.block(values, 0) == (values, 5)
    assert max(on_masked, off_masked) <= 16, (on_masked, off_masked)

    scale = factory()[1]
    tuned = Pitch(core, bank, 2)
    adjusted, all_count = tuned.block(values, 2)
    assert adjusted == [expected(scale, 0, p) for p in values]
    group = Pitch(core, bank, 2, mask=1)
    _, one_count = group.block(values, 2)
    # The real POLY provider supplies the owners. Model a group commit at
    # its published owner map and call the real core publication entry.
    group.u.mem_write(group.bank_symbols['poly_owner_map'], bytes([0, 0, 0, *range(3, 12)]))
    bias = [-3277, 0, 3277, *[0] * 9]
    group.u.mem_write(BIAS, struct.pack('>12i', *bias))
    group.call('core_voice_groups_set', 7, BIAS)
    base = (64 << 16) + 16384
    notes = [base + d for d in bias[:3]] + values[3:]
    adjusted, poly_count = group.block(notes, 0)
    assert adjusted == [expected(scale, 0, base) + d for d in bias[:3]] + values[3:]
    group.call('core_voice_groups_set', 0, 0)
    adjusted, _ = group.block(values, 2)
    assert adjusted == [expected(scale, 0, values[0])] + values[1:]
    return dict(ok=True, extra_instructions_per_block=dict(off=4, a4=a4_count-1,
                one_track=one_count-1, all_tracks=all_count-1, poly=poly_count-1),
                irq_masked_instructions=dict(enable=on_masked, disable=off_masked))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('core', 'bank', 'out'):
        parser.add_argument('--' + arg, type=Path, required=True)
    args = parser.parse_args()
    result = verify(args.core, args.bank)
    args.out.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result))
