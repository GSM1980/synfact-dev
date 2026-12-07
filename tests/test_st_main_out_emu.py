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
from test_st_usb_main_emu import Output,APP,BANK,PCM,SP,USB,pack,spinback_oracle
from elekloader.sdk.elf import Elf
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
    raw=(folder/'synfact-machines.smz4').read_bytes();n,nrel=struct.unpack_from('>2I',raw,52)
    data=bytearray(raw[80+4*nrel:80+4*nrel+n])
    for off in struct.unpack_from('>%dI'%nrel,raw,80):
        struct.pack_into('>I',data,off,struct.unpack_from('>I',data,off)[0]+BANK)
    m.u.mem_write(BANK,bytes(data))
    symbols={s.name:BANK+s.value for s in Elf.load(folder/'synfact-machines.work/main.elf').symbols if s.name}
    _,init,subs,count=struct.unpack('>4I',bytes(m.u.mem_read(symbols['br_module'],16)))
    events=dict(struct.unpack('>2I',bytes(m.u.mem_read(subs+8*i,8))) for i in range(count))
    assert set(events)=={0,1,2,3,5,6,18,19}
    m.w(APP+0x1000,1);m.w(APP+0x1004,APP+0x1100);m.w(APP+0x1100,8)
    m.w(APP+0x1100+40,m.sym['core:core_machine_host_api'])
    assert m.call_at(init,APP+0x1000)==0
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
        return processed
    run_block(8192,2,False,0)
    m.held={2};assert key(39,1)==1
    run_block(8224,2,True,0)
    spinback=spinback_oracle(lambda frame:pcm(frame)[:2],8224,3000)
    write=m.word(symbols['engine']+24)
    valid=m.word(symbols['engine']+28)
    for b in range(1,160):
        frame=8224+32*b
        result=run_block(frame,2,True,b&1,replace=True)
        for i in range(32):
            phase=(b*32+i)%3000
            if phase>=32:assert result[2*i:2*i+2]==spinback[phase]
    assert (m.word(symbols['engine']+24),m.word(symbols['engine']+28))==(write,valid)
    # Setting AUTO is restored too, never committed to OFF.
    base=m.word(symbols['engine']+32)
    assert key(36,1)==1
    result=run_block(13344,1,True,0,replace=True)
    assert m.word(symbols['engine']+32)==base and m.word(symbols['engine']+44)==valid-32
    assert result[-2:]==pcm(base)[-2:]
    assert key(37,1)==1
    brake=run_block(13376,2,True,1,replace=True)
    assert brake!=result and m.word(symbols['engine']+16)&7==2
    assert key(38,1)==1
    crush=run_block(13408,2,True,0,replace=True)
    assert crush[-2:]==[(v>>20)<<20 for v in pcm(8224-6000+28)[:2]]
    assert key(38,16)==1
    m.held=set();assert key(2,16)==0 and key(39,16)==1
    assert key(36,16)==1 and key(37,16)==1
    # Draw into a real native bitmap, then edit each knob after releasing the
    # chord. The other columns and the frozen take must remain untouched.
    bitmap,pixels,mask=APP+0x7000,APP+0x7100,APP+0x7500
    m.u.mem_write(mask,bytes([255])*1024)
    m.call_at(0x400f72be,bitmap,128,64,pixels,mask)
    def screen():
        m.u.mem_write(pixels,bytes(1024))
        m.call_at(events[1],bitmap,APP+0x40)
        return bytes(m.u.mem_read(pixels,1024))
    previous=screen()
    assert any(previous) and not turn(5,1)
    assert turn(1,8)==1 and screen()==previous
    for index,delta in enumerate((24,-16,16,16),1):
        assert turn(index,delta)==1
        current=screen()
        left,right=256*(index-1),256*index
        assert current[:left]==previous[:left] and current[right:]==previous[right:]
        assert current[left:right]!=previous[left:right]
        previous=current
    latched=run_block(13440,2,True,1,replace=True)
    assert m.word(symbols['engine']+16)&7==3
    # BITS rose from 12 to 16, HOLD fell to two frames, and the updated
    # settings went into this IRQ on the same capture and playhead.
    assert latched[-2:]==[(v>>16)<<16 for v in pcm(8224-6000+62)[:2]]
    assert m.word(symbols['engine']+32)==base and m.word(symbols['engine']+48)==64
    assert key(13,1)==1 and key(13,16)==1
    assert not any(screen()) and not turn(1,1)
    result=run_block(13472,2,True,0)      # release blend has live PCM this IRQ
    assert result[:2]==[2*(31*(x>>6)+(y>>6)) for x,y in zip(latched[-2:],pcm(13472)[:2])]
    assert result[-2:]==pcm(13472)[-2:]
    assert m.word(symbols['engine']+28)==32
    assert run_block(13504,2,False,1)==pcm(13504)
    # Native paths that omit MAIN output still restore at the IRQ-exit event.
    m.held={2};assert key(36,1)==1
    m.u.mem_write(0x8000313d,b'\2');m.begin(events[5])
    assert m.u.mem_read(0x8000313d,1)==b'\0'
    m.call_at(events[6]);assert m.u.mem_read(0x8000313d,1)==b'\2'
    assert m.allocated==[2097152]
    print('PASS: reduced mixer bypass; real native FX VCA gate; '
          'four punch-ins and 167 blocks on both codec banks; replay and live release PCM, untouched non-MAIN slots, '
          'four native bitmap/encoder edits and early-path mute restoration')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('folder',type=Path)
    verify(p.parse_args().folder)
