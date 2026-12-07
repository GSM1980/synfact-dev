"""The idle native bridges, linked and unlinked at run time, in Unicorn (core 2.12.3).

The bridges of PUBLISH (0x400a4b56) and of both TYPE cursors (0x400a4c46,
0x400a4d0e) only replay their stock bytes while their operation byte of
core_native_interest is 0. Since core 2.12.3 the core writes the stock bytes
back at those sites while the byte is 0, and links the bridge again (jmp to
the bridge, nop) when it is nonzero, from every path that rewrites the bytes:
startup (core_native_initialize), host API 5 (core_native_interest_set) and
bind (core_modules_bind). The test runs the linked core's own code and checks:
- the file still holds the linked bridges, as the linker installs them;
- after each call, each site holds the bridge if its byte is nonzero, and
  mod.json's stock bytes if it is 0, and no other byte around it changed;
- core_event_publish runs only when a site changes (it invalidates the I-cache).
Usage: test_st_native_hooks_emu.py <core build folder>   (needs Unicorn)
"""
import json,struct,sys
from pathlib import Path
from unicorn import UC_HOOK_CODE
sys.path.insert(0,str(Path(__file__).resolve().parent))
from test_st_safe_boot_emu import Core
ROOT=Path(__file__).resolve().parent.parent
SITES={0x400a4b56:('core_native_publish',3),0x400a4c46:('core_native_type',4),0x400a4d0e:('core_native_src_type',4)}
LO,HI=0x400a4b40,0x400a4d40                     # every byte around the three sites
LIST=0x45f00000                                  # a native list of the test's own
F1,F2=0x45f01000,0x45f01100                      # subscribers (never called here)


def verify(folder):
    m=Core(folder);u=m.u;s=lambda name:m.sym['core:'+name]
    stock={int(p['addr'],16):bytes.fromhex(p['stock']) for p in json.loads((ROOT/'mods/core-st/mod.json').read_text())['sites']
           if p.get('addr') and int(p['addr'],16) in SITES}
    assert set(stock)==set(SITES),stock
    linked={a:b'\x4e\xf9'+struct.pack('>I',s(name))+b'\x4e\x71' for a,(name,_) in SITES.items()}
    image=bytearray(u.mem_read(LO,HI-LO))
    for a in SITES:assert image[a-LO:a-LO+8]==linked[a],('the file must hold the linked bridge',hex(a))
    publishes=[]
    u.hook_add(UC_HOOK_CODE,lambda uc,pc,n,_:publishes.append(pc),begin=s('core_event_publish'),end=s('core_event_publish'))
    interest=s('core_native_interest')

    def check(what,changes):
        b=bytes(u.mem_read(interest,24))
        now=bytes(u.mem_read(LO,HI-LO));want=bytearray(image)
        for a,(name,op) in SITES.items():want[a-LO:a-LO+8]=linked[a] if b[op] else stock[a]
        assert now==bytes(want),(what,b.hex(),{hex(a):now[a-LO:a-LO+8].hex() for a in SITES})
        assert len(publishes)==changes,(what,'core_event_publish calls',len(publishes),'expected',changes)
        del publishes[:]
        return tuple(bool(b[op]) for name,op in SITES.values())

    def use(*fns):
        u.mem_write(LIST,struct.pack('>%dI'%(len(fns)+1),*fns,0));m.w(s('core_native_list'),LIST)

    cases=0
    # Startup with the core's own (empty) native list: nobody wants an operation.
    assert m.word(m.word(s('core_native_list')))==0,'the core subscribes no native operation itself'
    m.call('core_native_initialize');assert check('startup',1)==(False,False,False);cases+=1
    m.call('core_native_initialize');assert check('startup again',0)==(False,False,False);cases+=1
    # One subscriber narrowing itself (host API 5), every combination of the two bytes.
    use(F1)
    for mask,state,changes in (((1<<3),(True,False,False),1),
                               ((1<<3)|1,(True,False,False),0),          # bytes change, sites do not
                               ((1<<4),(False,True,True),1),
                               ((1<<4)|(1<<24),(False,True,True),0),    # TYPE narrowed to track 0
                               ((1<<3)|(1<<4),(True,True,True),1),
                               (1,(False,False,False),1),
                               (0,(False,False,False),0),
                               (0xffffffff,(True,True,True),1)):
        m.call('core_native_interest_set',F1,mask);assert check(f'mask {mask:#x}',changes)==state,mask;cases+=1
    m.call('core_native_interest_set',F1,0);assert check('mask 0',1)==(False,False,False);cases+=1
    # Bind: an unregistered subscriber wants every operation; the sites follow
    # the bytes bind publishes, in the same core_event_publish.
    use(F1,F2)
    assert m.call('core_modules_bind',0,0)==1;assert check('bind',1)==(True,True,True);cases+=1
    use(F1)
    assert m.call('core_modules_bind',0,0)==1;assert check('bind narrowed',1)==(False,False,False);cases+=1
    assert m.call('core_modules_bind',0,0)==1;assert check('bind again',1)==(False,False,False);cases+=1
    print(f'PASS: idle native bridges, {cases} cases: the file holds the linked bridges; startup, host API 5 and bind '
          'leave each site linked exactly while its byte is nonzero and stock otherwise, touch no other byte, '
          'and publish only when a site changes')


if __name__=='__main__':
    if len(sys.argv)!=2:raise SystemExit(__doc__)
    verify(Path(sys.argv[1]))
