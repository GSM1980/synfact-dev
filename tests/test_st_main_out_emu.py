"""Linked physical output hook, native output gates and real repeat bank.

Executes the genuine begin bridge and MAIN output call site before its cache/
DMA handoff. Heap and held-key queries are explicit boundaries.
Analog *control words* execute native stock code; this does not model the
physical ADC/VCA transfer, settling time or listening result on the instrument.
"""
import argparse
from pathlib import Path
import struct
import sys
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT),str(ROOT/'tests')]
from test_st_usb_main_emu import Output,APP,PCM,SP,USB,pack
from unicorn.m68k_const import *

class Physical(Output):
    def __init__(self,folder):
        self.queries=0
        super().__init__(folder)
        self.u.mem_map(0xfc070000,0x1000)  # read-only timer boundary, value zero
        self.w(0x405d44a4,5)                # real native mode getter's value
    def code(self,u,pc,n,user):
        if pc==0x40006f36:self.queries+=1;return  # execute the real getter/RTS
        if pc in (APP+0x3200,APP+0x3300):
            codec,pcm=self.args(2);assert pcm==PCM
            self.seen.append(pc);self.w(codec+20,self.word(codec+20)^(1 if pc==APP+0x3200 else 7))
            self.ret(0);return
        super().code(u,pc,n,user)
    def begin(self,fn):
        self.u.mem_write(APP+0xa00,pack([fn,0]))
        self.w(self.sym['core:core_render_in_table']+2,APP+0xa00)
        at=self.sym['core:core_render_in']
        self.u.ctl_remove_cache(at,at+128)
        self.u.reg_write(UC_M68K_REG_SR,0x2700);self.u.reg_write(UC_M68K_REG_A7,SP)
        self.u.emu_start(at,0x400a38d6,count=20000)
        assert self.u.reg_read(UC_M68K_REG_PC)==0x400a38d6
    def output(self,fn,codec):
        callbacks=fn if isinstance(fn,list) else [fn]
        self.u.mem_write(APP+0xb00,pack([*callbacks,0]))
        self.w(self.sym['core:core_main_out_table']+2,APP+0xb00)
        at=self.sym['core:core_main_out']
        self.u.ctl_remove_cache(at,at+96)
        self.u.reg_write(UC_M68K_REG_SR,0x2700);self.u.reg_write(UC_M68K_REG_A7,SP)
        self.u.mem_write(SP,pack([codec,0x1234,0x5678,0x87654321]))
        before=self.queries
        self.u.emu_start(0x400a504c,0x400a5052,count=20000)
        assert self.u.reg_read(UC_M68K_REG_A7)==SP
        assert self.queries==before+1 and self.u.reg_read(UC_M68K_REG_D0)==5
        assert bytes(self.u.mem_read(SP,16))==pack([codec,0x1234,0x5678,0x87654321])

def verify(folder):
    m=Physical(folder)
    assert bytes(m.u.mem_read(0x400a504c,6))==struct.pack('>HI',0x4eb9,m.sym['core:core_main_out'])
    for idle,callbacks in ((0,[]),(0,[APP+0x3200]),(0,[APP+0x3200,APP+0x3300]),
                           (1,[APP+0x3200]),(2,[APP+0x3200])):
        m.w(m.sym['core:core_audio_idle_active'],idle)
        called=[] if idle else callbacks
        m.u.mem_write(0x80000000,pack([0x12345678]*256));m.seen=[]
        m.output(callbacks,0x80000000);assert m.seen==called
        delta=0
        for fn in called:delta^=1 if fn==APP+0x3200 else 7
        expected=[0x12345678]*256;expected[5]^=delta
        assert bytes(m.u.mem_read(0x80000000,1024))==pack(expected)
    m.w(m.sym['core:core_audio_idle_active'],0)
    symbols,events=m.load_performance_fx(folder)
    m.call_at(events[0],APP+0x40)
    m.u.mem_write(APP+0x800,pack([events[18],0]))
    m.w(m.sym['core:core_usb_main_table']+2,APP+0x800)
    replacing=m.sym['core:core_main_output_replacing']
    m.w(0x402d7360,14400)
    def key(k,flags):
        m.u.mem_write(APP+0x1200,pack([0,0,0,k,flags]))
        return m.call_at(events[2],APP,APP+0x1200)
    def turn(index,delta):
        m.u.mem_write(APP+0x1200,pack([0,0,0,index,delta]))
        return m.call_at(events[3],APP,APP+0x1200)
    def pcm(frame):return [v for i in range(frame,frame+32) for v in (i*1024+17,-i*512-19)]
    for b in range(256):
        m.u.mem_write(PCM,pack(pcm(b*32)));m.call_at(events[18],PCM)
    def run_block(frame,setting,active,bank,replace=False):
        codec=0x80000000+1024*bank;other=0x80000000+1024*(1-bank)
        initial=[0x23232323]*256
        m.u.mem_write(codec,pack(initial));m.u.mem_write(other,pack([0x34343434]*256))
        m.u.mem_write(0x8000313d,bytes([setting]));m.begin(events[5])
        if replace is None:replace=bool(m.word(replacing))         # as MASHUP decides
        if active is None:active=m.u.mem_read(0x8000313d,1)==b'\0'  # setting != 0: the gate shows it
        assert m.word(replacing)==replace
        assert m.u.mem_read(0x8000313d,1)==bytes([0 if active else setting])
        # Native analog-FX output VCA gate: on preserves, off clears words
        # 35/36. The sampled input buffer/current software PCM remains intact.
        ctrl=APP+0x6000;m.u.mem_write(ctrl,bytes([0x12])*256)
        m.u.reg_write(UC_M68K_REG_A3,ctrl);m.u.mem_write(0x80003148,b'\0\0')
        adc=bytes((j*29)&255 for j in range(128));m.u.mem_write(0x80003950,adc)
        m.u.emu_start(0x400908b4,0x400908ea,count=1000)
        expected_gain=bytes(4) if active or setting==0 else bytes([0x12])*4
        assert bytes(m.u.mem_read(ctrl+70,4))==expected_gain
        assert bytes(m.u.mem_read(0x80003950,128))==adc
        slots=[0x68686868]*640
        m.u.mem_write(USB,pack(slots))
        m.u.mem_write(PCM,pack(pcm(frame) if not replace else [0x45454545]*64))
        m.scatter()
        processed=list(struct.unpack('>64i',bytes(m.u.mem_read(PCM,256))))
        if replace:
            assert bytes(m.u.mem_read(USB,2560))==pack(slots)
        m.output(events[19],codec)
        for i in range(32):
            slots[20*i:20*i+2]=processed[2*i:2*i+2]
        assert bytes(m.u.mem_read(USB,2560))==pack(slots)
        assert m.u.mem_read(0x8000313d,1)==bytes([setting]), 'runtime setting was not restored'
        result=list(struct.unpack('>256I',bytes(m.u.mem_read(codec,1024))))
        expected=initial[:]
        if active:
            for i in range(32):
                for ch,slot in ((0,5),(1,3)):
                    x=processed[2*i+ch];x=0x7fffffff if x==-0x80000000 else -x
                    expected[8*i+slot]=(x>>8)&0xffffffff
        assert result==expected
        assert bytes(m.u.mem_read(other,1024))==pack([0x34343434]*256)
        run_block.last=(active,replace)
        return processed
    run_block(8192,2,False,0)
    # Closed, Performance FX records nothing. Opening it (double TRK) starts
    # the ring; on page 2 (MASHUP) trig 11 alone repeats the last 1/4.
    assert m.word(symbols['br_engine_state']+28)==0
    assert key(2,1)==0 and key(2,16)==0
    assert key(2,1)==1 and key(2,16)==1
    assert m.u.mem_read(symbols['br_recording'],1)==b'\1'
    assert key(18,1)==1 and key(18,16)==1
    end=8224+32*760
    for at in range(8224,end,32):
        m.u.mem_write(PCM,pack(pcm(at)));m.call_at(events[18],PCM)
    def source(pair):                       # the dry frame a pair is (pcm() makes each unique), or None
        f,rest=divmod(pair[0]-17,1024)
        return f if not rest and pair[1]==-f*512-19 else None
    assert key(34,1)==1
    run_block(end,2,True,0)                 # entry: the live mix is still needed (blend)
    assert run_block.last==(True,False)
    sources=[];replaced=0
    for b in range(1,160):                  # steady: MASHUP replaces the native mix
        frame=end+32*b
        result=run_block(frame,2,True,b&1,replace=None)
        replaced+=run_block.last[1]
        if b>=2:                            # past the 64-frame entry blend (a blend can look dry)
            sources+=[source(result[2*i:2*i+2]) for i in range(32)]
    assert replaced>=150,replaced
    assert all(end+32-24000-64<=f<end+32 for f in sources),(min(sources),max(sources),end)
    assert sources==list(range(end-24000+64,end-24000+64+158*32)),(sources[:2],end)   # in order: the quarter before the press
    frame=end+32*160
    run_block(frame,1,True,0,replace=None)  # INT TO MAIN's other setting
    frame+=32
    assert key(34,16)==1                    # released: back to the live mix
    for b in range(12):
        result=run_block(frame,2,None,b&1,replace=None)
        frame+=32
        if not run_block.last[0]:break
    else:raise AssertionError('still repeating after release')
    assert result==pcm(frame-32)
    assert run_block(frame,2,False,0)==pcm(frame)
    # Native paths that omit MAIN output still restore at the IRQ-exit event.
    assert key(34,1)==1
    m.u.mem_write(0x8000313d,b'\2');m.begin(events[5])
    assert m.u.mem_read(0x8000313d,1)==b'\0'
    m.call_at(events[6]);assert m.u.mem_read(0x8000313d,1)==b'\2'
    assert not m.allocated and not m.freed
    assert key(34,16)==1
    print('PASS: MAIN and USB on both codec banks, a MASHUP 1/4 repeat (recording only while open, '
          'the quarter before the press, replacement blocks), native FX VCA and release restoration')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('folder',type=Path)
    verify(p.parse_args().folder)
