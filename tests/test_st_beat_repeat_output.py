"""Physical sink vs actual stock USB/DIRECT pipeline on analog-emu.

Private stock-derived fixtures stay in --out. No device I/O.
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from elekloader import formats
from elekloader.devices.syntakt import DEVICE
from elekloader.sdk.elf import Elf
from elekloader.sdk.syntakt.audio import audit_functions

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--out',type=Path,required=True)
    p.add_argument('--stock',default=os.environ.get('SYNTAKT_STOCK'))
    p.add_argument('--cfbench',default=os.environ.get('CFBENCH'))
    a=p.parse_args();a.out.mkdir(exist_ok=False,parents=True)
    tools=Path(os.environ['SGDK_BIN']);prefix=os.environ.get('ELEKLOADER_CROSS',DEVICE.toolchain['prefix'])
    def tool(n):return tools/(prefix+n+('.exe' if os.name=='nt' else ''))
    def run(cmd):
        r=subprocess.run([str(x) for x in cmd],cwd=ROOT,capture_output=True,text=True)
        if r.returncode:raise RuntimeError(r.stdout+r.stderr)
        return r.stdout
    objects=[]
    sources=['tests/st_beat_repeat_output.c','tests/st_beat_repeat_output.s',
             'tests/st_stereo_cfbench.s','mods/perffx-st/beat-repeat/kernels.s','mods/perffx-st/beat-repeat/engine.c']
    for n,source in enumerate(sources):
        obj=a.out/f'{n}.o'
        if source.endswith('.c'):run([tool('gcc'),*DEVICE.toolchain['cflags'],'-fno-jump-tables','-c',source,'-o',obj])
        else:run([tool('as'),'-mcpu=54415',source,'-o',obj])
        objects.append(obj)
    script=a.out/'probe.ld'
    script.write_text('SECTIONS { .image 0x40400000 : { *(.text*) *(.rodata*) *(.data*) BYTE(0) . = ALIGN(4); *(.bss*) *(COMMON) } }\n')
    executable,binary=a.out/'probe.elf',a.out/'probe.bin'
    run([tool('ld'),'-T',script,'-o',executable,*objects])
    run([tool('objcopy'),'-O','binary','-j','.image',executable,binary])
    e=Elf.load(executable);symbols={s.name:s.value for s in e.symbols if s.name}
    functions=audit_functions(e,'.image',0x40400000)
    stock,device,release=formats.load(a.stock)
    assert device.key=='syntakt' and release.version=='1.42'
    data=bytearray(stock.section(3));off=0x4008fde2-0x40000400
    assert data[off:off+6]==bytes.fromhex('41f980002f50')
    data[off:off+2]=bytes.fromhex('4e75')
    data+=bytes(0x40400000-0x40000400-len(data));data+=binary.read_bytes()
    fixture=a.out/'fixture.bin';fixture.write_bytes(data)
    steps=[f"{symbols['br_test_native_output']:x}"]
    steps += [f"{symbols['br_output_debug_value']:x}:{i:x}" for i in range(8)]
    output=run([a.cfbench,fixture,'40000400',*steps])
    values=[(int(x,16),int(n)) for x,n in re.findall(r'-> d0 ([0-9a-f]+): (\d+) instructions',output)]
    assert values and values[0][0]==0,values
    sink=run([a.cfbench,fixture,'40000400',f"{symbols['br_sink32']:x}:80000800,{symbols['br_probe_zeros']:x}"])
    sink_count=int(re.search(r': (\d+) instructions',sink).group(1))
    (a.out/'results.json').write_text(json.dumps(dict(ok=True,native_cases=64,sink_instructions=sink_count,
        instructions_with_oracle=values[0][1],audit=functions,device_access=False),indent=2)+'\n')
    print('PASS: 64 real native gain cases + full-scale edges; codec slots, callee ABI and physical EMAC; sink',sink_count,'instructions')
if __name__=='__main__':main()
