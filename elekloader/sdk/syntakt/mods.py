# SPDX-License-Identifier: GPL-2.0-or-later
"""Stage a safe SMZ4 bank with native Data RPC and verified readback.

python -m elekloader.sdk.syntakt.mods put out/samplers.smz4 --yes-write-device
python -m elekloader.sdk.syntakt.mods get --out out/readback.smz4
python -m elekloader.sdk.syntakt.mods erase --yes-erase-device   # before the official OS
"""
import argparse
from pathlib import Path
import struct

from .data_rpc import DataClient, MidiTransport
from .smz import CONTRACT
SLOT_CAP=8*1024*1024-1024
# Factory erase (core 2.10.0, mods/core-st/factory-erase.h): /mod-status word 27
# bit 0 says the core accepts it, word 28 says what is stored (bit 31: read failed).
ERASE_MAGIC=b'SYNFACT-ERASE-01'
ERASE_BANKS,ERASE_SAMPLES,ERASE_IO=1,2,0x80000000
ERASE_PARTS={ERASE_BANKS:'mods banks and their settings',ERASE_SAMPLES:'sample library (samples, wavetables, folders)'}


def erase_request(parts):
    """The 20-byte /mods-stage object that asks the core to blank `parts`."""
    if not parts or parts&~(ERASE_BANKS|ERASE_SAMPLES):raise ValueError('erase parts must be 1..3')
    return ERASE_MAGIC+struct.pack('>I',parts)


def erase_state(status):
    """(supported, stored parts) from a /mod-status body."""
    if len(status)!=128 or struct.unpack_from('>I',status)[0]!=0x454c5331:
        raise RuntimeError('the installed core does not report safe mods status')
    features,stored=struct.unpack_from('>2I',status,108)
    if stored&ERASE_IO:raise RuntimeError('the unit could not read its storage; nothing was erased')
    return bool(features&1),stored


def main(argv=None):
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port',default='Syntakt')
    p.add_argument('--block',type=int,default=2048)
    sub=p.add_subparsers(dest='cmd',required=True)
    put=sub.add_parser('put');put.add_argument('file')
    put.add_argument('--yes-write-device',action='store_true')
    get=sub.add_parser('get');get.add_argument('--out',required=True)
    sub.add_parser('status')
    erase=sub.add_parser('erase',help='blank the banks and/or the sample library before installing the official OS')
    erase.add_argument('--banks',action='store_true',help='only the mods banks and their settings')
    erase.add_argument('--samples',action='store_true',help='only the sample library')
    erase.add_argument('--yes-erase-device',action='store_true')
    a=p.parse_args(argv)
    if not 64<=a.block<=8192:p.error('block must be 64..8192 bytes')
    if a.cmd=='put':
        if not a.yes_write_device:p.error('this stages a new bank in eMMC; pass --yes-write-device')
        source=Path(a.file)
        if source.stat().st_size>SLOT_CAP:p.error('bank exceeds the 8 MiB slot')
        body=source.read_bytes()
        if len(body)>SLOT_CAP:p.error('bank exceeds the 8 MiB slot')
    elif a.cmd=='get':
        destination=Path(a.out)
        if destination.exists():p.error('output already exists')
    elif a.cmd=='erase' and not a.yes_erase_device:
        p.error('this erases the stored banks and sample library; pass --yes-erase-device')
    transport=MidiTransport(a.port)
    try:
        client=DataClient(transport,block=a.block)
        if a.cmd=='put':
            if len(body)<68 or body[:4]!=b'SAFE' or not (struct.unpack_from('>I',body,24)[0]&16) or struct.unpack_from('>I',body,64)[0]!=CONTRACT:
                raise RuntimeError('bank has no matching core contract')
            status=client.read('/mod-status')
            if len(status)!=128 or struct.unpack_from('>I',status)[0]!=0x454c5331 or struct.unpack_from('>I',status,88)[0]!=CONTRACT:
                raise RuntimeError('installed core cannot safely stage this bank; update the core first')
            client.write('/mods-stage',body)
            if client.read('/mods-stage')!=body:raise RuntimeError('/mods-stage readback differs')
            print(f'/mods-stage: {len(body)} bytes uploaded and readback verified. Restart to activate; a healthy startup keeps the bank automatically.')
        elif a.cmd=='erase':
            supported,stored=erase_state(client.read('/mod-status'))
            if not supported:raise RuntimeError('the installed core cannot erase; install core 2.10.0 or later first')
            wanted=(ERASE_BANKS if a.banks else 0)|(ERASE_SAMPLES if a.samples else 0) or ERASE_BANKS|ERASE_SAMPLES
            parts=wanted&stored
            if not parts:
                print('Nothing to erase: no banks, settings or sample library are stored.');return 0
            client.write('/mods-stage',erase_request(parts))
            _,left=erase_state(client.read('/mod-status'))
            if left&parts:raise RuntimeError('the unit still reports stored data after erasing')
            for bit,label in ERASE_PARTS.items():
                if parts&bit:print(f'Erased: {label}.')
            print('Now install the official Elektron OS.')
        elif a.cmd=='get':
            body=client.read('/mods')
            with destination.open('xb') as f:f.write(body)
            print(f'{destination}: {len(body)} bytes read from /mods')
        else:
            body=client.read('/mod-status')
            if len(body) not in (64,128):raise RuntimeError('invalid loader status size')
            values=struct.unpack('>'+str(len(body)//4)+'I',body)
            if values[0]!=0x454c5331 or (values[1],len(body)) not in ((1,64),(2,128)):
                raise RuntimeError('unsupported loader status')
            labels={0:'loaded',1:'no committed file',2:'bank validation rejected',3:'bank read failed',
                    4:'not enough MAIN heap',5:'machine initialization rejected',6:'AUDIO ABI missing',
                    7:'sample-pool service missing',8:'metadata/card read failed',9:'startup hook not reached',
                    10:'core/SMZ contract missing or incompatible',11:'resident hook preimage mismatch'}
            print(f'SMZ: {labels.get(values[2],"unknown")} (state {values[2]})')
            print(f'File: {values[3]} bytes; magic {values[4]:08X}; parser line {values[5]}')
            print(f'Active: {values[6]}; machines: {values[7]}; AUDIO pages: {values[8]}')
            print(f'eMMC ready: {values[9]}; sectors: {values[10]}')
            print(f'Registry mask: {values[11]:04X}; selector queries: {values[12]:04X}; track: {values[13]}')
            print(f'Selector limit: {values[14]}; loading-mods draws: {values[15]}')
            if values[1]==2:
                print(f'Available mask: {values[16]:04X}; final vector: {values[17]:04X}; rows: {values[18]}; builds: {values[19]}')
                print(f'Name queries: {values[20]:04X}; category queries: {values[21]:04X}')
                if len(values)>22:print(f'Core contract: {values[22]:08X}')
                if len(values)>25 and values[23]:print(f'Automatic startup check in progress: slot {values[24]}, generation {values[25]}')
                if len(values)>26 and values[26]:print('Previous candidate was rolled back; the previous bank or stock machines are active.')
                if len(values)>28 and values[27]&1:
                    stored=values[28]
                    print('Stored: '+('unreadable' if stored&ERASE_IO else
                          ', '.join(label for bit,label in ERASE_PARTS.items() if stored&bit) or 'nothing'))
                if len(values)>31 and values[31]:
                    # Core 2.16: the boot sample sender, in MAIN timer ticks.
                    total,busy,pages=values[29:32]
                    print(f'Boot transfer: {pages} pages in {total} ticks ({total//pages} per page); '
                          f'MAIN task {busy} ({100*busy//max(total,1)}%), waiting for AUDIO {total-busy}')
    finally:transport.close()
    return 0


if __name__=='__main__':raise SystemExit(main())
