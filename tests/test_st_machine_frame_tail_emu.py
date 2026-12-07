"""The linked core's machine frame tail, executed in Unicorn (core 2.12.2).

core_machine_frame_tail (machine-boot.s) runs at the end of every MAIN audio
block. Since core 2.12.2 it makes the sender's first rejection itself, before
the call into C: no extended machine; sender inactive; parameter gate
(43bdd824) closed; or no digital track type with bit 6 set. A rejection must
leave what core_machine_snapshot's own rejection used to leave: the sender
record restarted (both stale masks set; published, active, routed and cadence
cleared; the generation kept), the tail byte 0 and the block counted in
telemetry[0]. An accepted block calls core_machine_snapshot with D3, the
block's trig mask. Every path returns the displaced native pointer in A0 and
preserves every other register and the stack.

core_machine_snapshot is replaced by a double that records its argument; the
rest is the linked core's own code. Usage: test_st_machine_frame_tail_emu.py
<core build folder>   (needs Unicorn)
"""
import json,struct,sys
from pathlib import Path
from unicorn import UcError,UC_HOOK_CODE
from unicorn.m68k_const import (UC_M68K_REG_A7,UC_M68K_REG_D0,UC_M68K_REG_PC,UC_M68K_REG_SR,
    UC_M68K_REG_D1,UC_M68K_REG_D2,UC_M68K_REG_D3,UC_M68K_REG_D4,UC_M68K_REG_D5,UC_M68K_REG_D6,
    UC_M68K_REG_D7,UC_M68K_REG_A0,UC_M68K_REG_A1,UC_M68K_REG_A2,UC_M68K_REG_A3,UC_M68K_REG_A4,
    UC_M68K_REG_A5,UC_M68K_REG_A6)
sys.path.insert(0,str(Path(__file__).resolve().parent))
from test_st_safe_boot_emu import Core,SP,RET
GATE,TYPES,TAIL,NATIVE_TAIL=0x43bdd824,0x80002f50,0x800021a9,0x402d7360
REGS=[UC_M68K_REG_D0,UC_M68K_REG_D1,UC_M68K_REG_D2,UC_M68K_REG_D3,UC_M68K_REG_D4,UC_M68K_REG_D5,
      UC_M68K_REG_D6,UC_M68K_REG_D7,UC_M68K_REG_A1,UC_M68K_REG_A2,UC_M68K_REG_A3,UC_M68K_REG_A4,
      UC_M68K_REG_A5,UC_M68K_REG_A6]


def verify(folder):
    m=Core(folder);u=m.u;u.mem_map(0x80000000,0x10000)
    s=lambda name:m.sym['core:'+name]
    sender,telemetry,snapshot=s('core_machine_sender'),s('core_machine_telemetry'),s('core_machine_snapshot')
    calls=[]
    def double(uc,pc,n,_):
        if pc==snapshot:calls.append(m.args(1)[0]);m.ret(0x5a5a5a5a)
    u.hook_add(UC_HOOK_CODE,double,begin=snapshot,end=snapshot)
    def tail(extended,active,gate,types,trigs=0x0000a5c3):
        m.w(s('core_machine_extended'),extended);m.w(s('core_machine_active'),active)
        m.w(GATE,gate);u.mem_write(TYPES,bytes(types))
        record=[0x11,0x22,0x33,0x44,0x55,0x66,0x77]           # stale[2], published, active, routed, cadence, generation
        u.mem_write(sender,struct.pack('>7I',*record));m.w(telemetry,1000);u.mem_write(TAIL,b'\x99')
        values=[0x10000001*(i+1)&0xffffffff for i in range(len(REGS))]
        values[3]=trigs
        for r,v in zip(REGS,values):u.reg_write(r,v)
        u.reg_write(UC_M68K_REG_A0,0x12345678);u.reg_write(UC_M68K_REG_SR,0x2700)
        u.reg_write(UC_M68K_REG_A7,SP);m.w(SP,RET);u.mem_write(SP-64,bytes(range(64)))
        del calls[:]
        try:u.emu_start(s('core_machine_frame_tail'),RET,count=10000)
        except UcError as e:raise AssertionError(f'frame tail faulted at {u.reg_read(UC_M68K_REG_PC):#010x}: {e}') from None
        assert u.reg_read(UC_M68K_REG_PC)==RET and u.reg_read(UC_M68K_REG_A7)==SP+4
        assert [u.reg_read(r) for r in REGS]==values,'a register other than A0 changed'
        assert u.reg_read(UC_M68K_REG_A0)==NATIVE_TAIL
        return dict(calls=list(calls),record=list(struct.unpack('>7I',bytes(u.mem_read(sender,28)))),
                    blocks=m.word(telemetry)-1000,tail=u.mem_read(TAIL,1)[0],untouched=record)
    restarted=[0xffffffff,0xffffffff,0,0,0,0,0x77]
    present=[64,0,0,0,0,0,0,0]
    cases=0
    # No extended machine: the tail byte only, as before 2.12.2.
    r=tail(0,1,1,present);assert r['calls']==[] and r['record']==r['untouched'] and r['blocks']==0 and r['tail']==0;cases+=1
    # The rejections: the sender restarts, the block counts, no call.
    for active,gate,types in ((0,1,present),(1,0,present),(1,1,[0]*8),(1,1,[63,0x3f,0x80,0xbf,1,2,3,0x2a]),
                              (1,1,[0xff-0x40]*8),(0,0,[0]*8)):
        r=tail(1,active,gate,types)
        assert r['calls']==[] and r['record']==restarted and r['blocks']==1 and r['tail']==0,(active,gate,types,r)
        cases+=1
    # Accepted: one call with D3; the record, the counter and the tail byte are the snapshot's.
    for track in range(8):
        for kind in (64,79,0x40,0x7f,0xc0,0xff):
            types=[0x80]*8;types[track]=kind
            r=tail(1,1,1,types,trigs=0x100|track)
            assert r['calls']==[0x100|track] and r['record']==r['untouched'] and r['blocks']==0 and r['tail']==0x99,(track,kind,r)
            cases+=1
    # Negative control: with the gate open and a present type, a closed gate must differ.
    assert tail(1,1,0,present)['calls']==[] and tail(1,1,1,present)['calls']==[0x0000a5c3]
    print(f'PASS: core_machine_frame_tail, {cases} cases: extended/active/gate/type-bit-6 rejections restart the '
          'sender and count the block; accepted blocks call the snapshot with D3; A0 = 402d7360, other registers and stack kept')


if __name__=='__main__':
    if len(sys.argv)!=2:raise SystemExit(__doc__)
    verify(Path(sys.argv[1]))
