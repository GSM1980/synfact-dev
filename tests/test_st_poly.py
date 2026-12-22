"""Source/SMZ/linked native POLY and telemetry migration audit; no target IO."""
import argparse,hashlib,json,re,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT))
from elekloader.sdk import elf
from elekloader.sdk.syntakt.audio import audit
from st_bank_modules import check_bank_modules,check_bank_machines,object_for_symbol

def kernel_layout(s):
    """Raw native relative branches require their original instruction offsets."""
    for start,labels in [
        ('poly_native_shared',{'poly_native_continue':34,'poly_native_next':0x304,'poly_random_bridge':0x326}),
        ('poly_mod_shared',{'poly_mod_first':0x28,'poly_mod_first_continue':0x32,'poly_mod_after_first':0x4e,
                            'poly_mod_second':0x62,'poly_mod_second_continue':0x6c,'poly_mod_return':0x114,
                            'poly_mod_helper_bridge':0x11e})]:
        for name,offset in labels.items():assert s[name]-s[start]==offset,(name,hex(s[name]-s[start]),hex(offset))

def verify(folder,synfact=None):
    folder=folder.resolve();mod=ROOT/'mods/poly-st'
    provenance=json.loads((mod/'provenance.json').read_text())
    for name,digest in provenance['local_sha256'].items():
        data=(mod/name).read_bytes()
        if provenance.get('local_sha256_eol')=='lf':data=data.replace(b'\r\n',b'\n')
        assert hashlib.sha256(data).hexdigest()==digest,name
    report=json.loads((folder/'synfact-machines.smz4.json').read_text())
    check_bank_modules(report,(folder/'synfact-machines.smz4').read_bytes(),(
        ['fm_tone_module','recorder_module','poly_module','system_info_module'],
        ['fm_tone_module','recorder_module','lfo3_module','poly_module','system_info_module'],
        ['fm_tone_module','recorder_module','lfo3_module','arp_module','poly_module','system_info_module']))
    check_bank_machines(report,(folder/'synfact-machines.smz4').read_bytes())
    assert report['optimization']=='-O3'
    for name,digest in report['source_sha256'].items():
        assert Path(name).is_relative_to(ROOT) and hashlib.sha256(Path(name).read_bytes()).hexdigest()==digest,name
    for name in ['poly_core.c','poly_ui.c','poly_sequence.c','poly_pattern.c','poly_event.c','publication.s','imported/kernels.s']:
        assert str((mod/name).resolve()) in report['source_sha256']
    assert not any('poly_fm_transport' in name for name in report['source_sha256'])
    for directory in [mod,ROOT/'mods/system-info-smz-st']:
        manifest=json.loads((directory/'mod.json').read_text())
        assert not any(manifest.get(x) for x in ['sites','subscribe','contribute','fixed','collections'])
    raw=(folder/'synfact-machines.smz4').read_bytes();image=80+4*struct.unpack_from('>I',raw,56)[0]
    at,n=struct.unpack_from('>II',raw,32);assert n==len(report['modules'])
    for module,expected in [('poly_module',[5,0x101,0x103,0x302,0,11]),('system_info_module',[4,0,1,2,3])]:   # core 1.1: KEY, ENC for the mod list
        index=report['modules'].index(module)
        name,init,subs,count=struct.unpack_from('>4I',raw,image+at+16*index)
        assert count==len(expected) and not init&1 and init<report['main_bytes']
        entries=[struct.unpack_from('>II',raw,image+subs+8*j) for j in range(count)]
        assert [e for e,fn in entries]==expected
        assert all(not fn&1 and fn<report['main_bytes'] for e,fn in entries)
    r=json.loads((folder/'verification.json').read_text());symbols=r['symbols'];layout=r['link']
    main=(folder/'main.bin').read_bytes()
    def address(n):return symbols['core:'+n]
    def read(at,n):
        if layout['ddr'][0]<=at<layout['ddr'][1]:at=layout['run_load']+at-layout['ddr'][0]
        return main[at-0x40000400:at-0x40000400+n]
    assert struct.unpack('>I',read(address('core_machine_ui_api'),4))[0]==10  # UI API 10 (core 2.11: display marks)
    names=['core_hzfs_native_io','core_hzfs_open_windows','core_hzfs_close','core_crc_update',
           'core_pool_read','core_pool_write','core_pool_ready','st_pool_live_sync',
           'st_pool_preview_stop','core_event_view','core_clock_snapshot','core_additem',
           'core_pool_busy','core_pool_query_owner','core_native_original','core_machine_telemetry',
           'core_native_profile','core_native_interest_set','core_native_page_view_set']
    names+=['core_parameter_provider_set','core_native','core_sample_pool_api']
    assert read(address('core_machine_host_api'),92)==struct.pack('>23I',31,*[address(n) for n in names])
    assert read(address('core_machine_host_api')+108,24)==struct.pack('>6I',*[address(n) for n in (
        'core_native_relation_scope','core_voice_groups','core_voice_groups_set','core_modulation_cache',
        'core_clock_peak','core_pitch_api')])
    output_api=struct.unpack('>I',read(address('core_machine_host_api')+132,4))[0]
    assert read(output_api,12)==struct.pack('>3I',*[address(n) for n in (
        'core_main_output_replace','core_main_output_replacing','core_main_output_replace_cached')])
    assert not any(n.startswith('system-info-st:') for n in symbols)
    for name in ['native.c','native.s','view-draw.s']:
        assert r['instructions'][name]['instructions']>0
    assert r['instructions']['machine-host.c']=={'bytes':0,'instructions':0} # read-only pointer table
    manifest=json.loads((ROOT/'mods/core-st/mod.json').read_text())
    native_sites=[s for s in manifest['sites'] if s.get('target','').startswith('core_native_')]
    assert len(native_sites)==14 and len(manifest['sites'])==157 and len(manifest['collections'])==21
    cleanup=next(s for s in manifest['sites'] if s['addr']=='0x401010f0')
    assert cleanup['op']=='bytes' and read(0x401010f0,18)==bytes.fromhex('4200174000224a0367082f0b4ebafba4588f')
    assert any(s['addr']=='0x400a5046' and s['target']=='core_audio_idle_mix' for s in manifest['sites'])
    assert any(s['addr']=='0x400a42b6' and s['target']=='core_native_note_accept' for s in native_sites)
    for site in native_sites:
        assert read(int(site['addr'],16),6)==struct.pack('>HI',0x4eb9 if site['op']=='jsr' else 0x4ef9,address(site['target']))
    # Complete stock entry prefixes/replays retain the native register masks.
    for name,head,target in [
        ('trig','4fefffc848d77cfc',0x4008b902),
        ('header_load','4feffff448d70c04',0x400a7a4c),
        ('header_reset','206f00044a88',0x400b374c)]:
        assert read(address('core_stock_'+name),len(bytes.fromhex(head))+6)==bytes.fromhex(head)+struct.pack('>HI',0x4ef9,target)
    for name,prefix,target in [
        ('sound_set','4e56ffd848d704fc',0x4001330c),
        ('machine_select','4fefffd848d77c7c',0x4002559c)]:
        at=address('core_native_'+name);body=read(at,110)   # 0.12.15 LFO3 store check precedes
        assert bytes.fromhex(prefix)+struct.pack('>HI',0x4ef9,target) in body
    # Both shared native kernels use the exact imported guard logic, while
    # their external PC-relative dependencies are assembled as local bridges.
    imported=json.loads((mod/'imported/provenance.json').read_text())
    assert imported['stock_sha256']=='ded3c59fdb909eb9e2c3307b30a486452c8fa6947b12c14e0ce35a187b7f37c1'
    assert hashlib.sha256((mod/'imported/kernels.s').read_bytes()).hexdigest()==imported['kernel_sha256']
    work=folder/'synfact-machines.work';e=elf.Elf.load(work/'main.elf');section=e.section('.image')
    sy={s.name:s for s in e.symbols if s.name}
    linked={n:s.value for n,s in sy.items()}
    kernel_layout(linked)
    # Negative witnesses: GAS's former 4-byte local JMP shortened these
    # replacement blocks by 2 bytes. Every such layout must be rejected.
    for label in ['poly_native_continue','poly_mod_first_continue','poly_mod_second_continue']:
        broken=dict(linked);broken[label]-=2
        try:kernel_layout(broken)
        except AssertionError:pass
        else:raise AssertionError('accepted relaxed native kernel: '+label)
    def bank_read(name,size):return section.data[sy[name].value:sy[name].value+size]
    # Pure POLY replays stock directly; shared groups retain the audited guards.
    for name,prefix,target in [('poly_mod_all','4fefffc448d77cfc',0x40097b7c),
                               ('poly_native_all','4fefffc048d77cfc',0x40119432)]:
        assert bank_read(name,14)==bytes.fromhex(prefix)+struct.pack('>HI',0x4ef9,target)
    # Compare every imported instruction byte against stock's preserved body,
    # replacing only the three guards and external PC-relative dependencies.
    native=bytearray(read(0x4011942a,0x326));native[:8]=bytes.fromhex('4fefffc048d77cfc')
    native[26:34]=struct.pack('>HIH',0x4ef9,linked['poly_native_lfo_guard'],0x4e71)
    native[0x240:0x244]=struct.pack('>Hh',0x4eba,linked['poly_random_bridge']-(linked['poly_native_shared']+0x242))
    assert bank_read('poly_native_shared',len(native))==native
    modulation=bytearray(read(0x40097b74,0x11e));modulation[:8]=bytes.fromhex('4fefffc448d77cfc')
    for off,target in [(0x28,'poly_mod_first_guard'),(0x62,'poly_mod_second_guard')]:
        modulation[off:off+10]=struct.pack('>HIHH',0x4ef9,linked[target],0x4e71,0x4e71)
    for off in [0x24,0x32]:
        modulation[off+2:off+4]=struct.pack('>h',linked['poly_mod_helper_bridge']-(linked['poly_mod_shared']+off+2))
    assert bank_read('poly_mod_shared',len(modulation))==modulation
    for name in ['poly_native_shared','poly_mod_shared','poly_native_lfo_guard','poly_fast_publish','poly_fast_publish_span','si_tick','si_draw']:
        assert sy[name].shndx==section.idx and sy[name].value<report['main_bytes']
    for name in ['poly_mod_all','poly_fast_publish']:
        obj=object_for_symbol(report,name);assert audit(obj.section('.text').data)>0
    if synfact:
        p=json.loads((mod/'provenance.json').read_text())
        for name,digest in p['source_sha256'].items():
            # The historical provenance used a basename for this one source.
            path=synfact/('src/features/lfo3/poly/guards.s' if name=='guards.s' else name)
            assert hashlib.sha256(path.read_bytes()).hexdigest()==digest,name
        # Publication is now authored compact code; the donor remains pinned
        # above. test_st_poly_publication_emu compares the linked implementation
        # with the donor bank and a separate field/padding oracle for all maps.
        guard=(synfact/'src/features/lfo3/poly/guards.s').read_text(encoding='utf-8')
        fragment=guard[guard.index('poly_mod_first_guard:'):guard.index('poly_native_dispatch:')]+guard[guard.index('poly_native_lfo_guard:'):]
        fragment=fragment.replace('cmpi.l #8,%d0','cmpi.l #12,%d0')
        fragment=fragment.replace(' lea poly_fast_owners,%a0\n moveq #0,%d1\n move.b (%a0,%d0.l),%d1\n cmp.l %d0,%d1\n bhs.s ',
                                  ' move.l poly_slave_mask,%d1\n btst %d0,%d1\n beq.s ')
        fragment=fragment.replace(' lea 124(%a2),%a2\n',' lea 124(%a2),%a2\n lea 4(%a4),%a4\n')
        assert fragment in (mod/'imported/kernels.s').read_text(encoding='utf-8')
    print('PASS: POLY source provenance; 6 existing/new shared subscriptions; 12 core-owned native bridges; exact replay ABI; host API 2; telemetry moved to SMZ; imported native guards; compact publication; -O3')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('folder',type=Path);p.add_argument('--synfact',type=Path)
    a=p.parse_args();verify(a.folder,a.synfact)
