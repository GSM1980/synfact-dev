"""Bank-page Copy, Paste and Paste Undo through native OS 1.42 view actions.

The heap, shared clipboard ownership, popup rendering and model selection
are fixtures. The native vectors, compatibility checks, adapter ABI and
module model writes execute on the linked core and bank.
"""
import argparse
from pathlib import Path
import struct

from test_st_arp_view_emu import (
    APP, EV, LIST, PARAM, PATTERN, PROXY, RET, SVT, TRACKDATA, W, ChordViewMachine,
)
from unicorn.m68k_const import UC_M68K_REG_A0


class Clipboard(ChordViewMachine):
    def __init__(self, core, bank):
        self.clip = None
        self.undo = None
        self.messages = []
        self.heap = 0x4a000000
        super().__init__(core, bank)
        self.u.mem_map(self.heap, 0x10000)
        self.w(LIST+4, self.sym['poly_native'])
        self.w(LIST+8, self.sym['comp_native'])
        self.w(LIST+12, 0)
        self.call(self.cs['core:core_native_initialize'])
        self.call('poly_initialize', W)
        self.call('comp_params_init')
        self.call('comp_ui_init', W)
        self.w(PARAM+0x68, APP)
        self.w(APP, W+0x1a00)
        self.w(W+0x1a00+0x28, RET+0x230)
        self.w(SVT+0x10, RET+0x234)
        # state-st validates and installs these same entries at startup.
        for at, name in (
            (0x4003792c, 'lfo3_actions_page_entry'),
            (0x4001f16c, 'lfo3_actions_capture_entry'),
            (0x4001f656, 'lfo3_actions_paste_compat'),
            (0x4001f6d4, 'lfo3_actions_paste_translate'),
            (0x4001f6f8, 'st_page_clipboard_paste'),
            (0x4001c57e, 'st_page_clipboard_undo'),
        ):
            self.u.mem_write(at, struct.pack('>HI', 0x4ef9, self.sym[name]))

    def code(self, u, pc, n, ctx):
        if self.ready:
            if pc == 0x4010394c:
                ptr = self.heap
                self.heap += (self.args(1)[0]+15)&~15
                self.ret(ptr)
                return
            if pc == 0x401bf31e:
                string, text, _ = self.args(3)
                self.w(string, text)
                self.ret()
                return
            if pc == 0x4001ff74 and self.args(1)[0] == APP+0x30:
                self.ret(self.track)
                return
            if pc == 0x4001c422 and self.args(1)[0] == APP:
                self.ret(PROXY)
                return
            if pc == 0x40019000 and self.args(1)[0] == APP:
                self.ret(PATTERN)
                return
            if pc == RET+0x230:
                self.ret(APP)
                return
            if pc == 0x4017603c:
                self.clip = self.word(self.args(1)[0])
                self.undo = None
                self.ret()
                return
            if pc == 0x40175fbc:
                self.undo = self.word(self.args(1)[0])
                self.ret()
                return
            if pc in (0x4017650e, 0x401765ae, 0x4017e57a, 0x4017e632):
                out = u.reg_read(UC_M68K_REG_A0)
                self.w(out, (self.clip if pc == 0x4017650e else self.undo if pc == 0x401765ae else 0) or 0)
                self.w(out+4, 0)
                self.ret(out)
                return
            if pc == 0x40000e82:
                _, fmt, title = self.args(3)
                self.messages.append(self.string(fmt) % self.string(title))
                self.ret()
                return
            if pc in (0x40103958, 0x4016dfac, 0x4016f1f6, 0x400fff26, RET+0x234):
                self.ret()
                return
        return super().code(u, pc, n, ctx)

    def shortcut(self, key, title):
        """Native TRIG ParameterView consumes held TRIG + REC/STOP."""
        active = self.index()
        self.held = {19}
        owned = self.key(19, 1, 0)
        if not owned:
            self.call(0x4003bc74, PARAM, EV)
        assert self.index() == active
        assert self.key(key, 1, 1) == 0
        self.call(0x4003bc74, PARAM, EV)
        self.held.clear()
        assert self.key(19, 0, 2) == owned
        if not owned:
            self.call(0x4003bc74, PARAM, EV)
        assert self.index() == active
        assert self.messages[-1].endswith(title), self.messages


def verify(core, bank):
    m = Clipboard(core, bank)
    m.pages([2, 3, 3, 3, 3])
    m.w(PARAM+0x90, 2)
    m.shortcut(9, 'POLY')
    assert m.word(m.clip+4) == 40
    assert m.call('poly_ui_record_write', PARAM, 0, 1, 2) == 1
    m.shortcut(11, 'POLY')
    assert m.call('poly_ui_control', PARAM, 4) == 0
    assert m.call(0x4001c4e2, APP, 40, 2)&255
    assert m.call('poly_ui_control', PARAM, 4) == 0x15
    command = W+0x1b00
    for op, a, b in ((0x43464732, 1, 0), (0x554e4953, 10, 4)):
        m.u.mem_write(command, struct.pack('>6I', 0x504f4c59, op, 0, a, b, 0))
        assert m.call('poly_preview_locked', command) and m.word(command+20)
    m.shortcut(9, 'POLY')
    chord = m.read(TRACKDATA+0x3c5, 4)
    m.track = 4
    m.u.mem_write(TRACKDATA+0x3c5, bytes([72, 65, 75, 69]))
    m.shortcut(11, 'POLY')
    dst = W+0x1b40
    assert m.call('poly_clip_capture', APP, dst)
    assert struct.unpack('>8I', m.read(dst, 32)) == (1, 2, 1, 33, *chord)
    assert m.call(0x4001c4e2, APP, 40, 2)&255
    assert m.call('poly_ui_control', PARAM, 4) == 0
    before = m.read(TRACKDATA+0x3c5, 4)
    m.track = 7  # a two-voice digital group cannot start on the last digital track
    assert not m.call(0x4001f55e, APP, 40, 1)&255
    assert m.read(TRACKDATA+0x3c5, 4) == before
    m.track = 4
    m.call('arp_trig_sync', PARAM)

    assert m.key(19, 1, 10) and m.key(19, 16, 11)
    assert m.index() == 3
    assert m.encoder(1, 1) and m.encoder(2, 1)
    arp = m.track_address('arp_parameters', m.track)
    first = m.read(arp, 24)
    m.shortcut(9, 'ARP1')
    assert m.word(m.clip+4) == 41
    assert m.encoder(2, 1) and m.read(arp, 24) != first
    m.shortcut(11, 'ARP1')
    assert m.read(arp, 24) == first
    assert m.call(0x4001c4e2, APP, 41, 2)&255 and m.read(arp, 24) != first

    assert m.key(19, 1, 12) and m.key(19, 16, 13)
    assert m.index() == 4 and m.encoder(5, 1)
    old_chord = m.read(TRACKDATA+0x3c5, 4)
    assert not m.call(0x4001f55e, APP, 42, 1)&255  # ARP1 cannot paste into ARP2
    m.shortcut(9, 'ARP2')
    assert m.word(m.clip+4) == 42
    assert m.encoder(2, 2) and m.encoder(5, -1)
    m.shortcut(11, 'ARP2')
    assert m.read(TRACKDATA+0x3c5, 4) == old_chord and m.read(arp+5, 1) == b'\x01'

    m.w(PARAM, 0x40240294)
    m.w(PARAM+0x88, 20)
    m.pages([32, 39])
    m.w(PARAM+0x90, 1)
    kit = 0x41ad6134
    m.w(0x800030b8, kit)
    values = [0x1234, 0x2345, 0x3456, 0x4567, 0xa00, 0x5678, 0x7d00]
    for i, value in enumerate(values):
        assert m.call('comp_param_set', 0x40a+i, value) == 0
    assert m.call(0x4003b1f0, PARAM, 0xffffffff)&255
    assert m.word(m.clip+4) == 39 and m.messages[-1].endswith('COMP')
    m.w(0x800030b8, kit+0x1618)
    target = [m.call('comp_param_get', 0x40a+i) for i in range(7)]
    assert m.call(0x4003b29e, PARAM, 0xffffffff)&255
    assert [m.call('comp_param_get', 0x40a+i) for i in range(7)] == values
    assert m.call(0x4001c4e2, APP, 39, 2)&255
    assert [m.call('comp_param_get', 0x40a+i) for i in range(7)] == target
    print('PASS native page actions: POLY, ARP1, ARP2 and all seven COMP values; paste undo; incompatible page')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--core', type=Path, required=True)
    parser.add_argument('--bank', type=Path, required=True)
    args = parser.parse_args()
    verify(args.core, args.bank)
