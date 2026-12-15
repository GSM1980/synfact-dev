# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile the generic core AUDIO pool service from C; no machine or donor input."""
from pathlib import Path
import os
import struct
import zlib
from .. import build as sdk,elf
from .audio import audit,audit_functions
from ...devices.syntakt import DEVICE

BASE=0x4404ff50   # core 2.2: sample store page 8001 (docs/AUDIO-MEMORY-MAP.md)
END=0x47feff50    # the end of page ff40: the PCM ends here, 64 KiB below the AUDIO stack
TABLE=BASE+0xc00
# Core 1.8: one channel-count byte per slot, below the descriptor table, and
# its header record {454c4801, address} at +40 (machines.h).
CHANNELS=BASE+0xb80

def build(out):
    out=Path(out);out.mkdir(parents=True,exist_ok=True)
    source=Path(__file__).resolve().parents[3]/'mods/core-st/audio-pool.c'
    prefix=os.environ.get('ELEKLOADER_CROSS',DEVICE.toolchain['prefix'])
    obj=out/'pool.o'
    sdk.run([prefix+'gcc',*DEVICE.toolchain['cflags'],'-fno-jump-tables','-c',str(source),'-o',str(obj)])
    e=elf.Elf.load(obj);audit(e.section('.text').data)
    script=out/'pool.ld'
    script.write_text('SECTIONS { .image 0x%x : { *(.text*) *(.rodata*) *(.data*) '
        'BYTE(0) . = ALIGN(4); *(.bss*) *(COMMON) . = ALIGN(4); } '
        '/DISCARD/ : { *(.comment) *(.note*) *(.gnu.attributes) } }\n'%(BASE+64))
    exe=out/'pool.elf';binary=out/'pool.bin'
    sdk.run([prefix+'ld','-T',str(script),'-e','audio_pool_receive','-o',str(exe),str(obj)])
    sdk.run([prefix+'objcopy','-O','binary','-j','.image',str(exe),str(binary)])
    e=elf.Elf.load(exe);symbols={s.name:s.value for s in e.symbols if s.name}
    linked_audits=audit_functions(e,'.image',BASE+64)
    code=binary.read_bytes()
    if len(code)>CHANNELS-BASE-64:raise ValueError('generic AUDIO pool core exceeds its owned code page')
    image=bytearray(4096)
    struct.pack_into('>8I',image,0,0x454c5031,4096,0,symbols['audio_pool_receive'],
                     0x454c5001,128,BASE+4096,END)
    struct.pack_into('>2I',image,32,0x454c4301,symbols['audio_pool_cursor'])
    struct.pack_into('>2I',image,40,0x454c4801,CHANNELS)
    # Core 2.11: the display marks record (machines.h st_machine_marks_publish).
    struct.pack_into('>2I',image,48,0x454c4d01,symbols['audio_pool_marks'])
    image[CHANNELS-BASE:CHANNELS-BASE+128]=bytes([1])*128
    image[64:64+len(code)]=code
    struct.pack_into('>I',image,8,zlib.adler32(image[12:])&0xffffffff)
    raw=out/'core-pool.bin';raw.write_bytes(image)
    # Core 2.1.1: MAIN keeps only the header and the code resident. Its boot copy
    # starts zeroed, and before the service pages are sent MAIN rewrites every
    # channel byte and descriptor and the checksum (sample-pool.c), so the rest
    # of the 4096 bytes is not needed in the 64 KiB reserve.
    # Core 2.16: nor the zeros the code ends with (the service's .bss, about
    # 600 bytes). The resident core comes last in the packed MAIN, where each
    # byte of zeros the image loses widens the in-place decompression margin.
    used=len(code)
    while used and not code[used-1]:used-=1
    kept=(64+used+3)&~3
    rest=bytearray(image[kept:]);rest[CHANNELS-BASE-kept:CHANNELS-BASE-kept+128]=bytes(128)
    if any(rest):raise ValueError('pool image has data past its code that MAIN does not rebuild')
    resident=out/'core-pool-resident.bin';resident.write_bytes(image[:kept])
    assembly=out/'core-pool.s'
    assembly.write_text('.section .run,"a"\n.balign 16\n.globl core_pool_image,core_pool_image_bytes\n'
                        'core_pool_image:\n.incbin "'+resident.resolve().as_posix()+'"\n'
                        '.balign 4\ncore_pool_image_bytes:\n.long %d\n'%kept)
    return assembly,dict(bytes=len(code),resident_bytes=kept+4,image_bytes=len(image),symbols=symbols,
                        linked_instructions=linked_audits,
                        source=str(source),source_sha256=__import__('hashlib').sha256(source.read_bytes()).hexdigest())
