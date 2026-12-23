# SPDX-License-Identifier: GPL-3.0-only
"""SY MnM 0.9.0: ENS's voice loop (mono2k/ens-voice.s) equals the C loop
(DM_ENS_C) in PCM and phases on analog-emu's ColdFire (cfbench). No device access."""
import argparse,os,re,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from elekloader.devices.syntakt import DEVICE  # noqa: E402
from elekloader.sdk.elf import Elf  # noqa: E402


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cfbench',type=Path,required=True)
    p.add_argument('--sgdk-bin',type=Path,default=os.environ.get('SGDK_BIN'))
    p.add_argument('--out',type=Path,required=True)
    a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True);assert a.sgdk_bin
    flags=DEVICE.toolchain['cflags']+['-fno-jump-tables','-I','mods/digimono-st','-I','elekloader/sdk/include']
    def run(args):return subprocess.run([str(x) for x in args],check=True,capture_output=True,text=True,cwd=ROOT)
    names=('dm_m2k_init','dm_m2k_trig','dm_m2k_render','dm_ens_init','dm_ens_trig','dm_ens_render','dm_ens_chorus','dm_ens_mono','dm_ens_init_mono')
    objects=[]
    for name,src,extra in (('target','mods/digimono-st/mono2k.c',[]),
                           ('portable','mods/digimono-st/mono2k.c',['-DDM_ENS_C']+[f'-D{n}=portable_{n[3:]}' for n in names]),
                           ('fmplus','mods/digimono-st/fmplus.c',[]),('dpro','mods/digimono-st/dpro.c',[]),
                           ('driver','tests/st_ens_cfbench.c',[])):
        obj=(a.out/(name+'.o')).resolve();run([a.sgdk_bin/'gcc.exe',*flags,*extra,'-c',src,'-o',obj]);objects.append(obj)
    for s in ('mono2k/ens-voice.s','fmplus/ramped.s','fmplus/carrier.s','fmplus/feedback.s','dpro/decimate.s','dpro/interp.s'):
        obj=(a.out/(Path(s).stem+'.o')).resolve();run([a.sgdk_bin/'as.exe','-mcpu=54415','mods/digimono-st/'+s,'-o',obj]);objects.append(obj)
    script=a.out/'image.ld'
    script.write_text('SECTIONS { .image 0x40001000 : { *(.text* .hot*) *(.rodata*) *(.data*) BYTE(0) . = ALIGN(4); *(.bss*) *(COMMON) . = ALIGN(4); } /DISCARD/ : { *(.comment) *(.note*) *(.gnu.attributes) } }\n')
    exe,binary=(a.out/'image.elf').resolve(),(a.out/'image.bin').resolve()
    run([a.sgdk_bin/'ld.exe','-T',script.resolve(),*objects,'-o',exe])
    run([a.sgdk_bin/'objcopy.exe','-O','binary','-j','.image',exe,binary])
    syms={s.name:s.value for s in Elf.load(exe).symbols if s.name}
    r=run([a.cfbench,binary,'40001000',f'{syms["check_ens"]:x}:300,9e3779b9'])
    v=re.findall(r'-> d0 ([0-9a-f]{8}): (\d+) instructions',r.stdout)
    assert len(v)==1 and int(v[0][0],16)==0,r.stdout
    print('PASS: 1200 ENS blocks (4 voices, random controls, OFF voices, retriggers): assembly equals C in PCM and phases; no device access')


if __name__=='__main__':main()
