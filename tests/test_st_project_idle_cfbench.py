"""OS 1.42 project silence vs full native mixer; real output/USB/EMAC/ABI."""
import argparse
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from elekloader.devices.syntakt import DEVICE
from elekloader.sdk.elf import Elf
from elekloader.sdk.syntakt.audio import audit

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('build','cfbench','out'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--beat-repeat',action='store_true',help='also compare linked final-MAIN replacement and release')
    a=p.parse_args();a.out.mkdir(parents=True,exist_ok=False)
    sgdk=Path(os.environ['SGDK_BIN'])
    prefix=os.environ.get('ELEKLOADER_CROSS',DEVICE.toolchain['prefix'])
    def tool(n):return sgdk/(prefix+n+('.exe' if os.name=='nt' else ''))
    def run(args):
        r=subprocess.run([str(x) for x in args],cwd=ROOT,text=True,capture_output=True)
        if r.returncode:raise RuntimeError(r.stdout+r.stderr)
        return r.stdout
    c,abi=a.out/'driver.o',a.out/'abi.o'
    run([tool('gcc'),*DEVICE.toolchain['cflags'],'-I','elekloader/sdk/include',
         '-c','tests/st_project_idle_cfbench.c','-o',c])
    run([tool('as'),'-mcpu=54415','tests/st_stereo_cfbench.s','-o',abi])
    script=a.out/'driver.ld';executable=a.out/'driver.elf';binary=a.out/'driver.bin'
    script.write_text('SECTIONS { .image 0x40500000 : { *(.text*) *(.rodata*) *(.data*) *(.bss*) } }\n')
    run([tool('ld'),'--emit-relocs','-T',script,'-o',executable,c,abi])
    run([tool('objcopy'),'-O','binary','-j','.image',executable,binary])
    h={s.name:s.value for s in Elf.load(executable).symbols if s.name}
    r=json.loads((a.build/'verification.json').read_text());sym=r['symbols'];layout=r['link']
    data=bytearray((a.build/'main.bin').read_bytes())
    data.extend(bytes(0x40500000-0x40000400-len(data)));data.extend(binary.read_bytes())
    data.extend(bytes(0x405f0000-0x40000400-len(data)))
    config=[layout['run_load'],layout['ddr'][0],layout['ddr'][1]-layout['ddr'][0],
            layout['bss'][1]-layout['ddr'][0],*[sym['core:'+n] for n in
            ('core_audio_idle_begin','core_audio_idle_owner','core_audio_idle_active',
             'core_audio_idle_mix','core_native_lfo','core_native_modulation','core_main_mix_table','core_project_depth')]]
    if a.beat_repeat:
        config.extend(sym['core:'+n] for n in ('core_main_output_replacing','core_usb_main_table',
                                                'core_output_stem_constant','core_main_output_replace',
                                                'core_main_output_replace_cached'))
    data.extend(struct.pack('>%dI'%len(config),*config));path=a.out/'fixture.bin';path.write_bytes(data)
    def execute_all(*calls,fixture=path):
        result=run([a.cfbench,fixture,'40000400',f'{h["project_load"]:x}',*calls])
        rows=re.findall(r'-> d0 ([0-9a-fA-F]+): (\d+) instructions',result)
        assert rows,result
        return [(int(value,16),int(count)) for value,count in rows[1:]]
    def execute(*calls,fixture=path):
        return execute_all(*calls,fixture=fixture)[-1]
    cases=[]
    negative=bytearray(data)
    start=layout['run_load']-0x40000400+sym['core:core_project_idle_mix']-layout['ddr'][0]
    clear=start+negative[start:start+80].index(bytes.fromhex('42985380'))
    # Advance over each dirty word without clearing it. The production image
    # remains unchanged; the differential must detect the resulting leak.
    negative[clear:clear+2]=bytes.fromhex('5888')
    negative_path=a.out/'negative-no-clear.bin';negative_path.write_bytes(negative)
    for mode,name in ((0,'no_recorder'),(1,'completed_after_render_in'),(9,'negative_control_missing_clear')):
        result,count=execute(f'{h["project_check"]:x}:{mode:x}',fixture=negative_path if mode==9 else path)
        assert (result!=0 if mode==9 else result==0),(name,hex(result))
        cases.append(dict(name=name,result=hex(result),instructions=count))
    costs={}
    for active,name in ((0,'normal'),(1,'project')):
        result,count=execute(f'{h["project_prepare"]:x}:{active:x}',f'{config[7]:x}:0,0,40620000')
        assert result==0x8000dbd0,hex(result)
        costs[name]=count
    assert costs['project']<costs['normal'],costs
    # Include the new IRQ code in the instruction audit, independently of
    # the builder's historical fixed source inventory.
    obj=Elf.load(ROOT/'mods/core-st/out/core.work/audio-idle.s.o')
    instructions=audit(obj.section('.run').data)
    report=dict(cases=cases,mixer_call_instructions=costs,irq_instructions_audited=instructions,
                backend='analog-emu physical EMAC model',hardware_tested=False,
                limits='Native mixer call in a silent fixture; not whole IRQ, hardware CPU percent or storage speed.')
    if a.beat_repeat:
        def call(name,*args):
            return ':'.join((f'{h[name]:x}',','.join(f'{v:x}' for v in args))) if args else f'{h[name]:x}'
        result,_=execute(call('repeat_check_stems',0x54415))
        assert result==0,hex(result)
        def smooth(replacing):
            steps=[]
            for b in range(128):
                steps += [call('repeat_smooth_input',0x41426+b*311,b,int(replacing and b!=127)),
                          f"{sym['core:core_output_smooth']:x}:800021b0",call('repeat_digest',0)]
            rows=execute_all(*steps)
            return rows[1::3],rows[2::3]
        old_smooth,old_digest=smooth(False)
        new_smooth,new_digest=smooth(True)
        assert [v for v,_ in old_digest]==[v for v,_ in new_digest]
        assert all(v==0x80006348 for v,_ in old_smooth+new_smooth)
        assert old_smooth[-1]==new_smooth[-1]
        smooth_savings=[old-new for (_,old),(_,new) in zip(old_smooth[:-1],new_smooth[:-1])]
        assert min(smooth_savings)>0
        def adaptive(mode):
            steps=[]
            for block in range(85):
                steps.extend([call('repeat_smooth_cached',block,mode if block<84 else 0),
                              f"{sym['core:core_output_smooth']:x}:800021b0",call('repeat_digest',0)])
            rows=execute_all(*steps)
            return [n for _,n in rows[1::3]],[value for value,_ in rows[2::3]]
        plain,plain_state=adaptive(1)
        cached,cached_state=adaptive(2)
        assert plain_state==cached_state,[(i,hex(a),hex(b)) for i,(a,b) in
                                         enumerate(zip(plain_state,cached_state)) if a!=b][:8]
        adaptive_delta=[a-b for a,b in zip(plain,cached)]
        assert min(adaptive_delta[29:32])>500 and min(adaptive_delta)>=-800,adaptive_delta
        assert adaptive_delta[-1]==0
        saved=[]
        cases=[(bank,level,seed,1) for bank in range(2) for level in range(4) for seed in (1,17,194)]
        cases.extend([(0,0,3,128),(1,3,19,128)])
        for bank,level,seed,blocks in cases:
            def run_repeat(replacing):
                steps=[call('repeat_prepare',bank,level,seed)]
                for b in range(blocks+1):
                    phase=0 if b==blocks else 2 if replacing else 1
                    steps += [call('repeat_input',bank^(b&1),seed+b+1,phase),
                              '4008f242:0,0,40620000',call('repeat_digest',phase)]
                steps.append(call('repeat_check_abi'))
                result=execute_all(*steps)
                assert result[-1][0]==0
                return result[2:-1:3],result[3:-1:3]
            old,old_digest=run_repeat(False)
            new,new_digest=run_repeat(True)
            assert [x for x,_ in old_digest]==[x for x,_ in new_digest],(bank,level,seed,blocks)
            assert all(value==0x8000dbd0 for value,_ in [*old,*new])
            assert old[-1]==new[-1],(old[-1],new[-1])
            saved.extend(a-b for (_,a),(_,b) in zip(old[:-1],new[:-1]))
        assert min(saved)>0
        report['beat_repeat']={'cases':len(cases),'held_blocks':len(saved),'stem_vectors':256,
                               'mixer_instructions_saved':[min(saved),max(saved)],
                               'smoother_blocks':len(old_smooth),
                               'smoother_instructions_saved':[min(smooth_savings),max(smooth_savings)],
                               'adaptive_smoother':{'blocks':len(cached),
                                                    'steady_saved':min(adaptive_delta[29:32]),
                                                    'min_max_saved':[min(adaptive_delta),max(adaptive_delta)],
                                                    'late_multi_miss_saved':adaptive_delta[40],
                                                    'first_release_identical':True}}
        print('PASS: linked MAIN-only replacement, both banks, 4 gain levels, 280 held and 26 live release blocks;',
              report['beat_repeat'])
    (a.out/'results.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS: no-recorder project mixer, six silent buses, USB, 256 native codec words, physical EMAC, callee saves, block completion and negative control;',costs)

if __name__=='__main__':main()
