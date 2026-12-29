"""Offline Syntakt common-event regressions; native host and static checks only.

Requires an already built core/SYX, matching SMZ, lint.json, and i686 clang.
No target instruction execution, MIDI, device access or firmware installation.
"""
import argparse,json,os,subprocess,sys
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))

def check_digimono_audio_change(current,baseline):
    """Normal bank: change only Digi Mono's adapter, adding its MONO2K object."""
    assert current['machines']==baseline['machines']==[66,67,68,69,65,71]
    assert current['modules']==baseline['modules']
    def objects(report):
        return {Path(name).name:digest for name,digest in report['object_sha256'].items()
                if Path(name).name.startswith('audio') and Path(name).suffix=='.o'}
    new,old=objects(current),objects(baseline)
    assert new.keys()-old.keys()=={'audio2-3.o'} and not old.keys()-new.keys()
    assert {name for name in old if new[name]!=old[name]}=={'audio2-0.o'}
    assert any(Path(name).as_posix().endswith('/mods/digimono-st/mono2k.c')
               for name in current['source_sha256'])

def check_digimono_ens_change(current,baseline):
    """ENS 0.3: exactly the existing Digi Mono adapter and MONO2K DSP change."""
    assert current['machines']==baseline['machines']==[66,67,68,69,65,71]
    assert current['modules']==baseline['modules']
    def objects(report):
        return {Path(name).name:digest for name,digest in report['object_sha256'].items()
                if Path(name).name.startswith('audio') and Path(name).suffix=='.o'}
    new,old=objects(current),objects(baseline)
    assert new.keys()==old.keys() and {'audio2-0.o','audio2-3.o'}<=old.keys()
    assert {name for name in old if new[name]!=old[name]}=={'audio2-0.o','audio2-3.o'}
    assert any(Path(name).as_posix().endswith('/mods/digimono-st/mono2k/ens.inc')
               for name in current['source_sha256'])


def check_digimono_fm_change(current,baseline):
    """FM+ replacement: one new FM object, existing adapter/dispatch only."""
    assert current['machines']==baseline['machines']==[66,67,68,69,65,71]
    assert current['modules']==baseline['modules']
    def objects(report):
        return {Path(n).name:h for n,h in report['object_sha256'].items()
                if Path(n).name.startswith('audio') and Path(n).suffix=='.o'}
    new,old=objects(current),objects(baseline)
    assert new.keys()-old.keys()=={'audio2-4.o'} and not old.keys()-new.keys()
    assert {n for n in old if new[n]!=old[n]}=={'audio2-0.o','audio2-3.o'}
    assert any(Path(n).as_posix().endswith('/mods/digimono-st/fmplus.c') for n in current['source_sha256'])


def check_digimono_dpro_change(current,baseline):
    """DigiPRO: one new DigiPRO object, the existing adapter/dispatch only; FM+ unchanged."""
    assert current['machines']==baseline['machines']==[66,67,68,69,65,71]
    assert current['modules']==baseline['modules']
    def objects(report):
        return {Path(n).name:h for n,h in report['object_sha256'].items()
                if Path(n).name.startswith('audio') and Path(n).suffix=='.o'}
    new,old=objects(current),objects(baseline)
    assert new.keys()-old.keys()=={'audio2-5.o'} and not old.keys()-new.keys()
    assert {n for n in old if new[n]!=old[n]}=={'audio2-0.o','audio2-3.o'}
    assert any(Path(n).as_posix().endswith('/mods/digimono-st/dpro.c') for n in current['source_sha256'])


def check_digimono_added(current,baseline):
    """SY MnM added to a bank without it: machine 71 last, its module right
    after FM TONE's, its own AUDIO folder only; every other object identical."""
    assert 71 not in baseline['machines'] and current['machines']==baseline['machines']+[71]
    modules=list(baseline['modules'])
    if 'st_subtype_module' not in modules:
        modules.insert(modules.index('fm_tone_module')+1,'st_subtype_module')
    assert current['modules']==modules
    def objects(report):
        return {Path(n).name:h for n,h in report['object_sha256'].items()
                if Path(n).name.startswith('audio') and Path(n).suffix=='.o'}
    new,old=objects(current),objects(baseline)
    # one folder a machine mod, in bank order: SY MnM's is the next one
    folder='audio%d-'%(max(int(n[5:n.index('-')]) for n in old)+1)
    added=new.keys()-old.keys()
    assert added and all(n.startswith(folder) for n in added) and not old.keys()-new.keys()
    assert not any(n.startswith(folder) for n in old)
    assert all(new[n]==old[n] for n in old)
    assert any(Path(n).as_posix().endswith('/mods/digimono-st/dpro.c') for n in current['source_sha256'])


def check_digimono_engines_change(current,baseline):
    """SY MnM 0.9.0: its engines change in place (FM+ at 48 kHz, ENS mono, the
    EMAC kernels in .s files). Same machines and modules; only SY MnM's own
    AUDIO folder changes or grows (one folder), every other AUDIO object (the
    samplers, FM DTONE, MD KIT) is identical."""
    assert current['machines']==baseline['machines'] and 71 in current['machines']
    assert current['modules']==baseline['modules']
    def objects(report):
        return {Path(n).name:h for n,h in report['object_sha256'].items()
                if Path(n).name.startswith('audio') and Path(n).suffix=='.o'}
    new,old=objects(current),objects(baseline)
    assert not old.keys()-new.keys()
    touched={n for n in old if new[n]!=old[n]}|(new.keys()-old.keys())
    folders={n[:n.index('-')+1] for n in touched}
    assert len(folders)==1,folders
    folder=folders.pop()
    assert all(new[n]==old[n] for n in old if not n.startswith(folder))
    assert any(Path(n).as_posix().endswith('/mods/digimono-st/fmplus/ramped.s') for n in current['source_sha256'])


def check_wavetable_added(current,baseline,samplers_changed=False):
    """SP WAVETBL (core 2.8) added to a bank without it: machine 72 last, no
    module change, its own AUDIO folder only; every other object identical,
    except, with samplers_changed, the samplers' own objects (audio0-*: core
    samplers 1.6.2's machines.h moves their playhead call)."""
    assert 72 not in baseline['machines'] and current['machines']==baseline['machines']+[72]
    # its SLOT list module, right after the machines' own modules
    modules=list(baseline['modules'])
    at=max(modules.index(n) for n in ('fm_tone_module','st_subtype_module') if n in modules)+1
    modules.insert(at,'wt_slot_module')
    assert current['modules']==modules
    def objects(report):
        return {Path(n).name:h for n,h in report['object_sha256'].items()
                if Path(n).name.startswith('audio') and Path(n).suffix=='.o'}
    new,old=objects(current),objects(baseline)
    folder='audio%d-'%(max(int(n[5:n.index('-')]) for n in old)+1)
    added=new.keys()-old.keys()
    assert added and all(n.startswith(folder) for n in added) and not old.keys()-new.keys()
    assert all(new[n]==old[n] for n in old if not (samplers_changed and n.startswith('audio0-')))
    if samplers_changed:assert any(new[n]!=old[n] for n in old if n.startswith('audio0-'))
    assert any(Path(n).as_posix().endswith('/mods/wavetable-st/engine.c') for n in current['source_sha256'])


def check_grain_added(current,baseline):
    """SP GRAIN added to a bank without it: machine 73 last, its input module
    right after the machines' own modules, its own AUDIO folder only; every
    other object identical."""
    assert 73 not in baseline['machines'] and current['machines']==baseline['machines']+[73]
    modules=list(baseline['modules'])
    own=[n for n in ('sp_sampler_input_module','st_stereo_module','fm_tone_module','st_subtype_module',
                     'dm_destination_module','wt_slot_module') if n in modules]
    modules.insert(max(modules.index(n) for n in own)+1 if own else 0,'grain_input_module')
    assert current['modules']==modules,(current['modules'],modules)
    def objects(report):
        return {Path(n).name:h for n,h in report['object_sha256'].items()
                if Path(n).name.startswith('audio') and Path(n).suffix=='.o'}
    new,old=objects(current),objects(baseline)
    folder='audio%d-'%(max(int(n[5:n.index('-')]) for n in old)+1)
    added=new.keys()-old.keys()
    assert added and all(n.startswith(folder) for n in added) and not old.keys()-new.keys()
    assert all(new[n]==old[n] for n in old)
    assert any(Path(n).as_posix().endswith('/mods/grain-st/engine.c') for n in current['source_sha256'])


def verify(folder,cc,synfact=None,previous=None,audio_window=None,sampler_audio_changed=False,unicorn_python=None,digimono_audio_changed=False,digimono_ens_changed=False,digimono_fm_changed=False,digimono_dpro_changed=False,digimono_added=False,wavetable_added=False,digimono_engines_changed=False,grain_added=False):
    # SP WAVETBL's addition may come with the samplers' change (samplers 1.6.2's playhead fix).
    assert sum((sampler_audio_changed and not wavetable_added,digimono_audio_changed,digimono_ens_changed,digimono_fm_changed,digimono_dpro_changed,digimono_added,wavetable_added,digimono_engines_changed,grain_added))<=1
    out=folder.resolve();checks=[];log=out/'regressions.log'
    log.write_text('Syntakt common-event native/static regressions.\n')
    def run(name,args):
        r=subprocess.run([str(a) for a in args],cwd=ROOT,text=True,
                         stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
        with log.open('a') as f:f.write(name+'\n'+r.stdout+'\n')
        print(name+': '+('PASS' if not r.returncode else 'FAIL'),flush=True)
        if r.returncode:raise RuntimeError(name+'\n'+r.stdout)
        checks.append({'name':name,'ok':True})
    cases={
        'common-events':['tests/test_st_common_events.c'],
        'native-events':['tests/test_st_native.c'],
        'native-resident':['tests/test_st_native_resident.c'],
        'machine-services':['tests/test_st_machine_input.c'],
        'module-merge':['tests/test_st_modules.c'],
        'registry':['tests/test_core_st_machines.c'],
        'syn-pages':['tests/test_st_syn_pages.c','mods/fm-tone-st/main.c','mods/fm-tone-st/ui.c',
                     'mods/samplers-st/main.c','mods/samplers-st/ui.c'],
        'source-view':['tests/test_st_source_view.c','mods/fm-tone-st/main.c','mods/fm-tone-st/ui.c',
                       'mods/samplers-st/main.c','mods/samplers-st/ui.c'],
        'destination-labels':['tests/test_st_destination_labels.c','mods/samplers-st/main.c','mods/fm-tone-st/main.c'],
        'sampler-format':['tests/test_st_sampler_format.c','mods/core-st/machine-ui.c',
                          'mods/samplers-st/main.c','mods/samplers-st/ui.c'],
        'sampler-ui':['tests/test_st_sampler_ui.c'],
        'sampler-browser':['tests/test_st_sampler_browser.c'],
        'slice-allocate':['tests/test_st_sampler_allocate.c'],
        'project-pool':['tests/test_st_pool.c','mods/core-st/crc.c','mods/core-st/hzfs.c'],
        'sample-manager':['tests/test_st_manager.c','mods/core-st/crc.c'],
        'audio-pool':['tests/test_st_pool_receiver.c'],
        'pool-service':['tests/test_st_pool_service.c'],   # not "install": Windows asks to elevate such names
        'wavetable-access':['tests/test_st_wavetable_access.c'],
        'parameter-transport':['tests/test_st_parameters.c'],
        'sampler-audio':['tests/test_st_samplers.c',*[str(p.relative_to(ROOT)) for p in
                         sorted((ROOT/'mods/samplers-st/audio').glob('*.c'))]],
        'smz-parser':['tests/test_st_smz_extensions.c','mods/core-st/smz.c'],
        'stereo-transport':['tests/test_st_stereo.c'],
        'sampler-fast':['tests/test_st_sampler_fast.c'],
        'cursor-publish':['tests/test_st_cursor_publish.c'],
        'kit-sound':['tests/test_st_kit_sound.c'],
        'kit-meta':['tests/test_st_kit_meta.c','mods/core-st/kit-meta.c'],
        'preferences':['tests/test_st_preferences.c','mods/core-st/preferences.c','mods/core-st/crc.c']}
    cases['hzfs-storage']=['tests/test_core_st_storage.c','mods/core-st/high-storage.c','mods/core-st/crc.c']
    # Safe boot (core 1.7.1): slot storage alone, the boot orchestration, and the
    # production loader with the production storage end to end (both on the bank).
    cases['safe-storage']=['tests/test_core_st_safe_storage.c','mods/core-st/storage.c']
    cases['smz-boot']=['tests/test_core_st_smz.c','mods/core-st/smz.c']
    cases['trial-boot']=['tests/test_core_st_trial_boot.c','mods/core-st/smz.c','mods/core-st/storage.c']
    # Factory erase (core 2.10.0): /mod-status words 27/28 and the /mods-stage request,
    # through the production route, completion and storage; also the /mods route test.
    cases['factory-erase']=['tests/test_core_st_factory_erase.c','mods/core-st/storage.c','mods/core-st/factory-erase.c']
    cases['mods-route']=['tests/test_core_st_files.c','mods/core-st/storage.c','mods/core-st/factory-erase.c']
    cases['trig-pages']=['tests/test_st_trig_pages.c']
    has_recorder='recorder_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']
    if 'poly_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:cases['poly']=['tests/test_st_poly.c']
    if has_recorder:
        cases['recorder']=['tests/test_st_recorder.c','mods/core-st/hzfs.c','mods/core-st/crc.c']
        cases['recorder-post-take']=['tests/test_st_recorder_post_take.c','mods/core-st/hzfs.c','mods/core-st/crc.c']
    if 'arp_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
        cases['arp-clock']=['tests/test_st_arp_clock.c','mods/arp-st/clock.c']
        cases['arp-runtime']=['tests/test_st_arp_runtime.c','mods/arp-st/runtime.c','mods/arp-st/selector.c','mods/arp-st/clock.c','mods/arp-st/length.c']
        cases['arp-ui']=['tests/test_st_arp_ui.c','mods/arp-st/ui.c']
    for name,sources in cases.items():
        exe=out/(name+'.exe')
        run('compile '+name,[cc,'-O2','-DCORE_HZFS_WRITER','-Wl,--large-address-aware','-I','elekloader/sdk/include',*sources,'-o',exe])
        args=[out/'synfact-machines.smz4'] if name in ('smz-parser','smz-boot','trial-boot') else []
        # Core 2.0 refuses old/untagged banks. The parser's checksummed negative
        # controls cover both; only current-contract banks belong in its argv.
        run(name,[exe,*args])
    run('boot preimage source',[sys.executable,'tools/generate_boot_preimages.py','--check'])
    boot_exe=out/'boot-preimages.exe'
    run('compile boot preimages',[cc,'-O2','-DCORE_ST_NATIVE_TEST',
        'tests/test_core_st_boot_preimages.c','mods/core-st/boot-preimages.c','-o',boot_exe])
    run('stock hook preimages',[boot_exe,out/'main.bin'])
    for name in ('common_hooks','destination_hooks','syn_page_hook','new_project_hook'):
        run(name,[sys.executable,'tests/test_st_'+name+'.py',out])
    run('stock/native fast paths',[sys.executable,'tests/test_st_fast_paths.py',out])
    run('project operation scopes',[sys.executable,'tests/test_st_project_operations.py',out])
    skipped=[]
    if synfact:
        run('FM source/cache/UI/ratio',[sys.executable,'tests/test_st_fm.py','--bank',
            out/'synfact-machines.smz4','--synfact',synfact,'--cc',cc])
    else:skipped.append('FM reference comparison: supply --synfact')
    if has_recorder:
        run('recorder source/ABI',[sys.executable,'tests/test_st_recorder.py',out,
            *(['--synfact',synfact] if synfact else [])])
    if 'poly_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
        run('POLY source/ABI',[sys.executable,'tests/test_st_poly.py',out,*(['--synfact',synfact] if synfact else [])])
    if 'system_info_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
        run('System info redraw/cadence',[sys.executable,'tests/test_st_system_info.py','--cc',cc])
    if 'modulation_skip_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
        run('modulation skip host logic',[sys.executable,'tests/test_st_modulation_skip.py','--cc',cc,'--work',out/'modulation-skip-tests'])
    if 71 in json.loads((out/'synfact-machines.smz4.json').read_text())['machines']:
        run('Digi Mono adapter/DSP',[sys.executable,'tests/test_st_digimono.py','--cc',cc,'--out',out/'digimono-tests'])
    run('SP WAVETBL engine/reference',[sys.executable,'tests/test_wavetable_st.py','--cc',cc,'--out',out/'wavetable-st-tests'])
    run('SP GRAIN engine',[sys.executable,'tests/test_grain_st.py','--cc',cc,'--out',out/'grain-st-tests'])
    run('folder catalogue',[sys.executable,'tests/test_st_sample_folders.py'])
    run('wavetable converter and transfer',[sys.executable,'tests/test_st_wavetable.py'])
    run('HZFS v3 catalogue (SDK)',[sys.executable,'tests/test_st_hzfs_v3.py'])
    run('folder C/Python round trip',[sys.executable,'tests/test_st_sample_folders.py','--cc',cc,'--out',out/'folder-tests'])
    run('units',[sys.executable,'tests/test_units.py'])
    run('instruction audit',[sys.executable,'tests/test_st_instruction_audit.py'])
    if previous:
        new,old=(out/'audio.bin').read_bytes(),(previous/'audio.bin').read_bytes()
        if audio_window:
            # Explicit: the core's AUDIO companion changed (machine-parameter
            # transport). Only its declared runtime window may differ; every
            # scheduler/boot patch and native byte stays identical, and the
            # parameter-transport fixture above exercises the new receiver.
            # Outside it, only the absolute targets of the three existing
            # companion calls (meter entry, block exit, boot) may move.
            base=0x40000400;lo,hi=(a-base for a in audio_window)
            assert len(new)==len(old) and new!=old
            operands=set()
            for site in (0x4000094a,0x40000b04,0x40001016):
                i=site-base;assert new[i:i+2]==old[i:i+2]==b'\x4e\xb9'
                operands.update(range(i+2,i+6))
            # The chain end (core 1.8) calls the companion; a previous build
            # has it stock (move.l 4004f6e0,d0) or as a call.
            i=0x40000ac6-base;assert new[i:i+2]==b'\x4e\xb9'
            if old[i:i+6]==bytes.fromhex('20394004f758'):operands.update(range(i,i+6))
            else:
                assert old[i:i+2]==b'\x4e\xb9'
                operands.update(range(i+2,i+6))
            # The chain multimode (core 2.5) loads its routine from the chain
            # directory: movea.l 40040f3c,a4; a previous build has the stock lea.
            i=0x40000a72-base;assert new[i:i+6]==bytes.fromhex('287940040f3c')
            if old[i:i+6]==bytes.fromhex('49f9400019d6'):operands.update(range(i,i+6))
            else:assert old[i:i+6]==new[i:i+6]
            # The base-width filter's two low-pass lookups (core 1.7.2) call the
            # companion: jsr + nop now; a previous build has them stock or as a call.
            for site in (0x40002364,0x400023e8):
                i=site-base;assert new[i:i+2]==b'\x4e\xb9' and new[i+6:i+8]==b'\x4e\x71'
                if old[i:i+8]==bytes.fromhex('d081ec8041f00c00'):operands.update(range(i,i+8))
                else:
                    assert old[i:i+2]==b'\x4e\xb9' and old[i+6:i+8]==b'\x4e\x71'
                    operands.update(range(i+2,i+6))
            assert all(new[i]==old[i] or lo<=i<hi or i in operands for i in range(len(new)))
            checks.append({'name':'AUDIO identical to previous build outside companion window %#x..%#x '
                           '(except the companion jsr sites and targets)'%audio_window,'ok':True})
        else:
            assert new==old
            checks.append({'name':'AUDIO identical to previous build','ok':True})
        oldbank=previous/'synfact-machines.smz4'
        if oldbank.exists():
            import struct
            def audio_section(path):
                raw=path.read_bytes();at,n=struct.unpack_from('>II',raw,72);return raw[48+at:48+at+n]
            new_section=audio_section(out/'synfact-machines.smz4')
            old_section=audio_section(oldbank)
            if grain_added:
                assert new_section!=old_section
                check_grain_added(json.loads((out/'synfact-machines.smz4.json').read_text()),
                                  json.loads((previous/'synfact-machines.smz4.json').read_text()))
                checks.append({'name':'SP GRAIN added; every other AUDIO object identical to the previous build','ok':True})
            elif wavetable_added:
                assert new_section!=old_section
                check_wavetable_added(json.loads((out/'synfact-machines.smz4.json').read_text()),
                                      json.loads((previous/'synfact-machines.smz4.json').read_text()),sampler_audio_changed)
                checks.append({'name':'SP WAVETBL added'+(' and sampler AUDIO changed' if sampler_audio_changed else '')+
                               '; every other AUDIO object identical to the previous build','ok':True})
            elif digimono_engines_changed:
                assert new_section!=old_section
                check_digimono_engines_change(json.loads((out/'synfact-machines.smz4.json').read_text()),
                                              json.loads((previous/'synfact-machines.smz4.json').read_text()))
                checks.append({'name':'SY MnM 0.9.0 engines changed; every other AUDIO object identical','ok':True})
            elif digimono_added:
                assert new_section!=old_section
                check_digimono_added(json.loads((out/'synfact-machines.smz4.json').read_text()),
                                     json.loads((previous/'synfact-machines.smz4.json').read_text()))
                checks.append({'name':'SY MnM added; every other AUDIO object identical to the previous build','ok':True})
            elif digimono_dpro_changed:
                assert new_section!=old_section
                check_digimono_dpro_change(json.loads((out/'synfact-machines.smz4.json').read_text()),
                                           json.loads((previous/'synfact-machines.smz4.json').read_text()))
                checks.append({'name':'Digi Mono DigiPRO added; FM+ and all other AUDIO engine objects identical','ok':True})
            elif digimono_fm_changed:
                assert new_section!=old_section
                check_digimono_fm_change(json.loads((out/'synfact-machines.smz4.json').read_text()),
                                        json.loads((previous/'synfact-machines.smz4.json').read_text()))
                checks.append({'name':'Digi Mono FM+ replacement; all other AUDIO engine objects identical','ok':True})
            elif digimono_ens_changed:
                assert new_section!=old_section
                check_digimono_ens_change(json.loads((out/'synfact-machines.smz4.json').read_text()),
                                         json.loads((previous/'synfact-machines.smz4.json').read_text()))
                checks.append({'name':'Digi Mono ENS adapter/DSP changed; every other AUDIO object identical','ok':True})
            elif digimono_audio_changed:
                assert new_section!=old_section
                check_digimono_audio_change(json.loads((out/'synfact-machines.smz4.json').read_text()),
                                            json.loads((previous/'synfact-machines.smz4.json').read_text()))
                checks.append({'name':'Digi Mono adapter/MONO2K added; every other AUDIO object identical','ok':True})
            elif sampler_audio_changed:
                current=json.loads((out/'synfact-machines.smz4.json').read_text())
                baseline=json.loads((previous/'synfact-machines.smz4.json').read_text())
                def audio_objects(report):
                    return {Path(name).name:digest for name,digest in report['object_sha256'].items()
                            if Path(name).name.startswith('audio') and Path(name).suffix=='.o'}
                new_objects,old_objects=audio_objects(current),audio_objects(baseline)
                assert current['machines']==baseline['machines']
                # samplers-st 1.3 adds its stereo engine: the STEREO module right
                # after the input module, and one more sampler AUDIO object (the
                # sixth, stereo/audio.c); 1.4 adds the seventh, audio/voice-stereo.c.
                # New objects may appear only in the samplers' folder (audio0-*),
                # after the old ones. Nothing else may appear.
                modules=list(baseline['modules'])
                if 'st_stereo_module' in current['modules'] and 'st_stereo_module' not in modules:
                    modules.insert(modules.index('sp_sampler_input_module')+1,'st_stereo_module')
                    assert 'audio0-5.o' in new_objects and 'audio0-5.o' not in old_objects
                # Playhead has MAIN code only; its addition must not change any
                # other module's order or introduce a non-sampler AUDIO object.
                if 'playhead_module' in current['modules'] and 'playhead_module' not in modules:
                    at=modules.index('modulation_skip_module') if 'modulation_skip_module' in modules else len(modules)
                    modules.insert(at,'playhead_module')
                def index(name):return int(Path(name).stem.split('-')[1])
                added={name for name in new_objects if name not in old_objects}
                assert all(name.startswith('audio0-') for name in added),added
                assert not added or min(map(index,added))>max(index(n) for n in old_objects if n.startswith('audio0-'))
                for name in added:new_objects.pop(name)
                assert current['modules']==modules
                assert new_section!=old_section and new_objects.keys()==old_objects.keys()
                assert new_objects['audio0-0.o']!=old_objects['audio0-0.o']
                # The samplers (the first bank folder, audio0-*) share sampler.h: a
                # change to its state (core 1.8: the sample's channel count) moves
                # every sampler object. Every other mod's AUDIO object is identical.
                assert all(new_objects[name]==old_objects[name] for name in new_objects if not name.startswith('audio0-'))
                checks.append({'name':'sampler AUDIO changed; other AUDIO objects identical','ok':True})
            else:
                assert new_section==old_section
                checks.append({'name':'FM/SP AUDIO bank identical to previous build','ok':True})
    else:skipped.append('AUDIO comparison: supply --previous-build')
    # The linked core's own safe-boot record writes, executed (core 1.7.1): the
    # path core 1.7 crashed on at its first trial boot. Needs Unicorn.
    if unicorn_python:
        if 'perffx_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
            run('Beat Repeat USB output (Unicorn)',[
                unicorn_python,'-B','tests/test_st_usb_main_emu.py',out])
            run('Beat Repeat physical output (Unicorn)',[
                unicorn_python,'-B','tests/test_st_main_out_emu.py',out])
        run('project operation lifecycle (Unicorn)',[
            unicorn_python,'-B','tests/test_st_project_operations.py',out,'--emulate'])
        run('64-slot stock streaming and release (Unicorn)',[
            unicorn_python,'-B','tests/test_st_stock_stream_emu.py',
            '--core',out,'--out',out/'stock-stream.json'])
        run('safe-boot record writes (Unicorn)',[unicorn_python,'-B','tests/test_st_safe_boot_emu.py',out])
        # Core 2.12.2: the sender's first rejection is the frame tail's assembly.
        run('machine frame tail (Unicorn)',[unicorn_python,'-B','tests/test_st_machine_frame_tail_emu.py',out])
        # Core 2.12.3: idle native bridges unlinked and linked again at run time.
        run('idle native bridges (Unicorn)',[unicorn_python,'-B','tests/test_st_native_hooks_emu.py',out])
        if 'core:core_analog_switches' in json.loads((out/'verification.json').read_text())['symbols']:
            if os.environ.get('SYNTAKT_STOCK'):
                run('analog voice control vs. stock (Unicorn)',[unicorn_python,'-B',
                    'tests/test_st_analog_control_emu.py',os.environ['SYNTAKT_STOCK'],out])
            else:skipped.append('analog voice control comparison: set SYNTAKT_STOCK')
        if 72 in json.loads((out/'synfact-machines.smz4.json').read_text())['machines']:
            if os.environ.get('SYNTAKT_STOCK'):
                run('SP WAVETBL SYN pages (Unicorn)',[unicorn_python,'-B','tests/test_wavetable_st_page_emu.py',
                    '--stock',os.environ['SYNTAKT_STOCK'],'--bank',out/'synfact-machines.smz4','--out',out/'wavetable-pages'])
            else:skipped.append('SP WAVETBL SYN pages: set SYNTAKT_STOCK')
        if 73 in json.loads((out/'synfact-machines.smz4.json').read_text())['machines']:
            if os.environ.get('SYNTAKT_STOCK'):
                run('SP GRAIN SYN pages (Unicorn)',[unicorn_python,'-B','tests/test_grain_st_page_emu.py',
                    '--stock',os.environ['SYNTAKT_STOCK'],'--bank',out/'synfact-machines.smz4','--out',out/'grain-pages'])
            else:skipped.append('SP GRAIN SYN pages: set SYNTAKT_STOCK')
        if 'seq128_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
            if os.environ.get('SYNTAKT_STOCK') and os.environ.get('SGDK_BIN'):
                run('128 steps (Unicorn)',[unicorn_python,'-B','tests/test_st_seq128_emu.py',
                    '--stock',os.environ['SYNTAKT_STOCK'],'--sgdk',os.environ['SGDK_BIN']])
            else:skipped.append('128 steps: set SYNTAKT_STOCK and SGDK_BIN')
        if 'poly_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
            run('POLY UNISON SPREAD publication (Unicorn)',[unicorn_python,'-B','tests/test_st_poly_spread_emu.py',
                '--bank',out/'synfact-machines.smz4'])
            if 'microtune_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
                run('MAIN pitch hook, Microtune and POLY (Unicorn)',[unicorn_python,'-B','tests/test_st_pitch_emu.py',
                    '--core',out,'--bank',out/'synfact-machines.smz4','--out',out/'pitch.json'])
        if {'filter_module','chain_fast_module','sram_code_module'}&set(json.loads((out/'synfact-machines.smz4.json').read_text())['modules']):
            run('AUDIO bank install and module initializers (Unicorn)',[unicorn_python,'-B','tests/test_st_audio_init_emu.py',
                '--core',out,'--bank',out/'synfact-machines.smz4'])
        if 'chain_fast_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
            if os.environ.get('CFBENCH'):
                run('stock drive and filter shortcuts on AUDIO (cfbench)',[unicorn_python,'-B','tests/test_st_chain_fast_cfbench.py','--core',out])
            else:skipped.append('stock drive and filter shortcuts on AUDIO: set CFBENCH')
        if 'sram_code_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
            if os.environ.get('SGDK_BIN') or os.environ.get('M68K_GCC'):
                run('audio code in the SRAM (Unicorn)',[unicorn_python,'-B','tests/test_st_sram_code.py'])
            else:skipped.append('audio code in the SRAM: set SGDK_BIN')
        if 'filter_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
            run('BASE/WDTH Q on MAIN (Unicorn)',[unicorn_python,'-B','tests/test_st_filters_q_emu.py',
                '--core',out,'--bank',out/'synfact-machines.smz4'])
            if os.environ.get('SYNTAKT_STOCK'):
                run('digital filters on MAIN (Unicorn)',[unicorn_python,'-B','tests/test_st_filters_emu.py'])
            else:skipped.append('digital filters on MAIN: set SYNTAKT_STOCK')
            if os.environ.get('CFBENCH'):
                run('digital filters on AUDIO (cfbench)',[unicorn_python,'-B','tests/test_st_filters_cfbench.py','--core',out])
            else:skipped.append('digital filters on AUDIO: set CFBENCH')
        run('module startup after native clearing (Unicorn)',[unicorn_python,'-B','tests/test_st_module_startup_emu.py',
            '--core',out,'--bank',out/'synfact-machines.smz4','--out',out/'module-startup.json'])
        if 'core:core_native_route_fill' in json.loads((out/'verification.json').read_text())['symbols']:
            run('resident native routes and ABI (Unicorn)',[unicorn_python,'-B','tests/test_st_native_routes_emu.py',
                '--core',out,'--out',out/'native-routes.json'])
        if 'core:core_native_profile_buffer' in json.loads((out/'verification.json').read_text())['symbols']:
            baseline=previous if previous and 'core:core_native_list' in json.loads(
                (previous/'verification.json').read_text())['symbols'] else out
            if baseline==out:skipped.append('native service/mixer performance A/B: supply compatible --previous-build')
            for script,label,output in (
                    ('test_st_native_service_emu.py','native service results/profiling/ABI','native-service.json'),
                    ('test_st_core_mixer_emu.py','linked mixer stock state/cost','core-mixer.json')):
                run(label+' (Unicorn)',[unicorn_python,'-B','tests/'+script,
                    '--before',baseline,'--after',out,'--out',out/output])
        if 'modulation_skip_module' in json.loads((out/'synfact-machines.smz4.json').read_text())['modules']:
            run('real LFO3/MSKIP installation and modulation (Unicorn)',[unicorn_python,'-B','tests/test_st_patchers_emu.py',
                '--core',out,'--bank',out/'synfact-machines.smz4','--out',out/'patchers.json'])
        from elekloader.sdk import elf
        bank_elf=out/'synfact-machines.work/main.elf'
        bank_symbols={s.name for s in elf.Elf.load(bank_elf).symbols}
        if {'poly_module','modulation_skip_module'}<=bank_symbols and 'core:core_modulation_cache' in json.loads(
                (out/'verification.json').read_text())['symbols']:
            run('POLY shared modulation with MSKIP (Unicorn)',[unicorn_python,'-B',
                'tests/test_st_poly_modulation_cache_emu.py','--build',out])
        if 'lfo3_owned_row_lookup' in bank_symbols:
            if 'playhead_native' in bank_symbols:
                run('full native catalog interest capacity (Unicorn)',[
                    unicorn_python,'-B','tests/test_st_native_catalog_emu.py','--core',out,
                    '--bank',out/'synfact-machines.smz4','--out',out/'native-catalog.json'])
            reference=previous/'synfact-machines.smz4' if previous else None
            if reference and reference.exists() and 'lfo3_module' in json.loads(
                    Path(str(reference)+'.json').read_text())['modules']:
                run('LFO3/ARP event ownership and exact copies (Unicorn)',[
                    unicorn_python,'-B','tests/test_st_lfo3_events_emu.py','--core',out,
                    '--before',reference,'--after',out/'synfact-machines.smz4',
                    '--out',out/'lfo3-events.json'])
                if 'lfo3_output_rows' in bank_symbols:
                    run('LFO3 output activity and native route transitions (Unicorn)',[
                        unicorn_python,'-B','tests/test_st_lfo3_activity_emu.py','--core',out,
                        '--before',reference,'--after',out/'synfact-machines.smz4',
                        '--out',out/'lfo3-activity.json'])
            else:skipped.append('LFO3 event differential: supply --previous-build with LFO3 bank/work')
    else:skipped.append('safe-boot emulation: supply --unicorn-python (and LIBUNICORN_PATH)')
    if 71 in json.loads((out/'synfact-machines.smz4.json').read_text())['machines']:
        if unicorn_python:run('Digi Mono native destination lists (Unicorn)',[unicorn_python,'-B','tests/test_st_digimono_destinations_emu.py',out])
        else:skipped.append('Digi Mono native destination lists: supply --unicorn-python')
        if any(Path(p).as_posix().endswith('/mods/digimono-st/picker.c') for p in
               json.loads((out/'synfact-machines.smz4.json').read_text())['source_sha256']):
            if unicorn_python:run('Digi Mono linked subtype selector (Unicorn)',[
                unicorn_python,'-B','tests/test_st_digimono_picker_emu.py',out,'--out',out/'picker-emu'])
            else:skipped.append('Digi Mono subtype selector: supply --unicorn-python')
    assert json.loads((out/'lint.json').read_text())['ok']
    checks.append({'name':'lint','ok':True})
    (out/'validation.json').write_text(json.dumps({'ok':True,'checks':checks,'skipped':skipped,
        'target_execution':False,'device_transfer':False},indent=2)+'\n')
    print('ALL PASS; '+str(len(skipped))+' optional comparisons skipped; no device access',flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('folder',type=Path)
    p.add_argument('--cc',required=True,type=Path);p.add_argument('--synfact',type=Path)
    p.add_argument('--previous-build',type=Path)
    p.add_argument('--unicorn-python',type=Path,help='a Python with unicorn: runs tests/test_st_safe_boot_emu.py')
    p.add_argument('--audio-companion-changed',action='store_true',
        help='the core AUDIO companion intentionally changed: compare outside its declared window only')
    p.add_argument('--sampler-audio-changed',action='store_true',
        help='sampler DSP changed: compare all other AUDIO objects byte for byte')
    p.add_argument('--digimono-audio-changed',action='store_true',
        help='Digi Mono 0.2 adds MONO2K: only its adapter and new DSP object may change')
    p.add_argument('--digimono-ens-changed',action='store_true',
        help='Digi Mono 0.3 updates ENS: only its adapter and existing MONO2K DSP object may change')
    p.add_argument('--digimono-fm-changed',action='store_true',
        help='Digi Mono 0.6 replaces FM+: only its adapter/dispatch change and one FM+ object is added')
    p.add_argument('--wavetable-added',action='store_true',
                   help='the bank adds SP WAVETBL (type 72) to the previous build; nothing else may change')
    p.add_argument('--grain-added',action='store_true',
                   help='the bank adds SP GRAIN (type 73) to the previous build; nothing else may change')
    p.add_argument('--digimono-engines-changed',action='store_true',
                   help='SY MnM 0.9.0: only its own AUDIO folder changes or grows; machines, modules and every other AUDIO object identical')
    p.add_argument('--digimono-added',action='store_true',
        help='the bank adds SY MnM to a previous bank without it: only its machine, module and AUDIO folder are new')
    p.add_argument('--digimono-dpro-changed',action='store_true',
        help='SY MnM 0.8 adds DigiPRO: only its adapter/dispatch change and one DigiPRO object is added')
    a=p.parse_args()
    window=None
    if a.audio_companion_changed:
        sys.path.insert(0,str(ROOT))
        from elekloader.devices.syntakt import DEVICE
        window=DEVICE.secondary[7][3][-1]
        assert window==(0x40040860,0x40041050)
    verify(a.folder,a.cc,a.synfact,a.previous_build,window,a.sampler_audio_changed,a.unicorn_python,a.digimono_audio_changed,a.digimono_ens_changed,a.digimono_fm_changed,a.digimono_dpro_changed,a.digimono_added,a.wavetable_added,a.digimono_engines_changed,a.grain_added)
