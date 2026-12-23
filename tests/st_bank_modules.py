"""Exact known bank compositions, including the sampler-owned input module."""
import struct
import hashlib
from pathlib import Path


def check_bank_machines(report, raw, baseline=(66,67,68,69,65)):
    """Require the normal machines and explicitly supported optional additions.

    Verify the binary directory too: adding a synth must not allow a missing
    sampler, duplicate type, reordered baseline or invented report-only machine.
    """
    expected=list(baseline)
    digimono=[Path(p) for p in report['source_sha256']
              if Path(p).as_posix().endswith('/mods/digimono-st/mod.json')]
    if digimono:
        assert len(digimono)==1
        path=digimono[0]
        assert hashlib.sha256(path.read_bytes()).hexdigest()==report['source_sha256'][str(path)]
        expected.append(71)
    md=[Path(p) for p in report['source_sha256'] if Path(p).as_posix().endswith('/mods/md-st/mod.json')]
    if md:
        assert len(md)==1
        assert hashlib.sha256(md[0].read_bytes()).hexdigest()==report['source_sha256'][str(md[0])]
        expected.append(70)
    # SP WAVETBL (core 2.8), after the other optional machines.
    wt=[Path(p) for p in report['source_sha256'] if Path(p).as_posix().endswith('/mods/wavetable-st/mod.json')]
    if wt:
        assert len(wt)==1
        assert hashlib.sha256(wt[0].read_bytes()).hexdigest()==report['source_sha256'][str(wt[0])]
        expected.append(72)
    # SP GRAIN (core 2.8), after SP WAVETBL.
    grain=[Path(p) for p in report['source_sha256'] if Path(p).as_posix().endswith('/mods/grain-st/mod.json')]
    if grain:
        assert len(grain)==1
        assert hashlib.sha256(grain[0].read_bytes()).hexdigest()==report['source_sha256'][str(grain[0])]
        expected.append(73)
    assert report['machines']==expected, ('unexpected machine composition/order',report['machines'],expected)
    image=80+4*struct.unpack_from('>I',raw,56)[0]
    directory,count=struct.unpack_from('>II',raw,40)
    assert count==len(expected)
    assert [struct.unpack_from('>I',raw,image+directory+40*i)[0] for i in range(count)]==expected


def object_for_symbol(report, symbol):
    """Resolve a pinned input object by its definition, independent of folder order."""
    from elekloader.sdk import elf
    found=[]
    for name,digest in report['object_sha256'].items():
        path=Path(name)
        if not path.name.startswith('main') or path.suffix!='.o':continue
        obj=elf.Elf.load(path)
        if any(s.name==symbol and s.shndx for s in obj.symbols):
            assert hashlib.sha256(path.read_bytes()).hexdigest()==digest
            found.append(obj)
    assert len(found)==1,(symbol,len(found))
    return found[0]


def check_subtype_module(report,raw,entry,image):
    """The bank's one SUBTYPE SELECTOR (<syntakt/subtype-picker.h>), shared by
    every machine with a picker (SY MnM, MD KIT): its six events, and the source
    of each machine that registers a picker pinned."""
    name,init,subs,n=struct.unpack_from('>4I',raw,entry)
    assert raw[image+name:raw.index(0,image+name)]==b'SUBTYPE SELECTOR'
    assert init<report['main_bytes'] and not init&1
    assert n==6 and subs+8*n<=report['main_bytes'] and not subs&3
    events=[struct.unpack_from('>II',raw,image+subs+8*i) for i in range(n)]
    assert [event for event,fn in events]==[0x103,0,2,3,0x101,1]
    assert all(fn<report['main_bytes'] and not fn&1 for event,fn in events)
    owners={71:'/mods/digimono-st/picker.c',70:'/mods/md-st/main.c'}
    pickers=[owners[t] for t in report.get('machines',owners) if t in owners]
    assert pickers
    for suffix in pickers:
        source=[(Path(p),h) for p,h in report['source_sha256'].items() if Path(p).as_posix().endswith(suffix)]
        assert len(source)==1
        assert hashlib.sha256(source[0][0].read_bytes()).hexdigest()==source[0][1]


def check_bank_modules(report, raw, allowed):
    """Keep order/count checks; accept the new sampler prefix and legacy banks.

    A present sampler module must carry its real init and guarded ENC/KEY
    subscriptions in the file. Other module contents retain their own audits.
    """
    modules=report['modules']
    # The internal storage service is a real, separately validated module,
    # inserted before its first consumer by the native builder.
    has_state='state_service_module' in modules
    if has_state:
        assert modules.count('state_service_module')==1
        assert any(Path(p).as_posix().endswith('/mods/state-st/mod.json') for p in report['source_sha256'])
        for consumer in ('lfo3_module','arp_module','playhead_module','seq128_module'):
            if consumer in modules:assert modules.index('state_service_module')<modules.index(consumer)
        modules=[m for m in modules if m!='state_service_module']
    # seqstep-st (Playhead 1.4): the sequencer's step sites, once, before its
    # first client (Playhead, the 128-step tracks).
    if 'seqstep_service_module' in modules:
        assert modules.count('seqstep_service_module')==1
        assert any(Path(p).as_posix().endswith('/mods/seqstep-st/mod.json') for p in report['source_sha256'])
        if 'playhead_module' in modules:assert modules.index('seqstep_service_module')<modules.index('playhead_module')
        if 'seq128_module' in modules:assert modules.index('seqstep_service_module')<modules.index('seq128_module')
        modules=[m for m in modules if m!='seqstep_service_module']
    expected=[list(names) for names in allowed]
    expected += [['sp_sampler_input_module',*names] for names in allowed]
    # samplers-st 1.3: its stereo-track module follows the input module
    expected += [['sp_sampler_input_module','st_stereo_module',*names] for names in allowed]
    # SY MnM and MD KIT: the one SUBTYPE SELECTOR follows FM's module.
    expected += [names[:names.index('fm_tone_module')+1]+['st_subtype_module']+
                 names[names.index('fm_tone_module')+1:] for names in list(expected) if 'fm_tone_module' in names]
    # SP WAVETBL (core 2.8): its SLOT list module follows the machines' own
    # modules (FM's, or the SUBTYPE SELECTOR when MnM or MD KIT is there).
    def after_machines(names):
        at=max(names.index(n) for n in ('fm_tone_module','st_subtype_module') if n in names)+1
        return names[:at]+['wt_slot_module']+names[at:]
    expected += [after_machines(names) for names in list(expected) if 'fm_tone_module' in names]
    # SP GRAIN (core 2.8): its input module follows the machines' own modules
    # (SP WAVETBL's list when it is there).
    def after_grain(names):
        own=[n for n in ('sp_sampler_input_module','st_stereo_module','fm_tone_module','st_subtype_module','wt_slot_module')
             if n in names]
        at=max(names.index(n) for n in own)+1 if own else 0
        return names[:at]+['grain_input_module']+names[at:]
    expected += [after_grain(names) for names in list(expected)]
    # Only the lists that hold exactly the bank's own optional modules can match it:
    # both forms of every module would double the lists at each one.
    def optional(name):
        return [names+[name] for names in expected] if name in modules else expected
    expected=optional('sample_manager_module')
    # Optional modules in bank order: Chorus, COMP, KITLOAD, Playhead, then Modulation Skip.
    # (docs/SYNTAKT-BUILD.md puts modulation skip last in every bank)
    expected=optional('chorus_module')
    expected=optional('comp_module')
    # kitload-st (core 2.7): after COMP, before Playhead.
    expected=optional('kitload_module')
    # livemute-st (host API 10): after KIT BANK (after COMP without it), before Playhead.
    expected=optional('livemute_module')
    expected=optional('playhead_module')
    expected=optional('microtune_module')
    # filter-st (core 2.19): after Microtune.
    expected=optional('filter_module')
    # seq128-st (core 2.17): after Microtune, before the MAIN optimization modules.
    expected=optional('seq128_module')
    expected=optional('br_module')
    # chain-fast-st (core 2.19, AUDIO): before the MAIN optimization modules.
    expected=optional('chain_fast_module')
    # sram-code-st (AUDIO, after Chain fast): the busiest AUDIO code in its SRAM.
    expected=optional('sram_code_module')
    # mix-fast-st and icache-lock-st (experimental, no UI): before modulation skip.
    expected=optional('mix_fast_module')
    expected=optional('icache_lock_module')
    expected=optional('modulation_skip_module')
    # Playhead 1.2's modal must receive global KEY/ENC before the other UI
    # modules. Machine-owned view callbacks retain their original prefix.
    prefix={'sp_sampler_input_module','st_stereo_module','fm_tone_module','st_subtype_module','wt_slot_module',
            'grain_input_module'}
    for names in list(expected):
        if 'playhead_module' not in names:continue
        reordered=[name for name in names if name!='playhead_module']
        at=next((i for i,name in enumerate(reordered) if name not in prefix),len(reordered))
        reordered.insert(at,'playhead_module')
        expected.append(reordered)
    # Performance FX combines both engines and takes its shared input first.
    for names in list(expected):
        if 'br_module' in names:continue
        at=next((i for i,name in enumerate(names) if name not in prefix),len(names))
        expected.append(names[:at]+['perffx_module']+names[at:])
    # Beat Repeat's latched page owns A-D and NO ahead of the other global
    # UI modules. Keep the exact legacy orders for older sourced banks.
    if any(Path(path).as_posix().endswith('/mods/beat-repeat-st/ui.c')
           for path in report['source_sha256']):
        latched=[]
        for names in expected:
            if 'br_module' not in names:continue
            reordered=[name for name in names if name!='br_module']
            at=next((i for i,name in enumerate(reordered) if name not in prefix),len(reordered))
            reordered.insert(at,'br_module')
            latched.append(reordered)
        expected=latched
    assert modules in expected, ('unexpected module composition/order',modules)
    directory,count=struct.unpack_from('>II',raw,32)
    assert count==len(report['modules']), 'module directory/report count differs'
    if has_state:
        image=80+4*struct.unpack_from('>I',raw,56)[0]
        entry=image+directory+16*report['modules'].index('state_service_module')
        name,init,subs,n=struct.unpack_from('>4I',raw,entry)
        assert raw[image+name:raw.index(0,image+name)]==b'STATE'
        assert init<report['main_bytes'] and not init&1
        assert n==3 and subs+8*n<=report['main_bytes'] and not subs&3
        rows=[struct.unpack_from('>II',raw,image+subs+8*i) for i in range(n)]
        assert [event for event,fn in rows]==[11,0,1]
        assert all(fn<report['main_bytes'] and not fn&1 for event,fn in rows)
    if 'st_subtype_module' in modules:
        image=80+4*struct.unpack_from('>I',raw,56)[0]
        check_subtype_module(report,raw,image+directory+16*report['modules'].index('st_subtype_module'),image)
    if 'grain_input_module' in modules:
        # SP GRAIN INPUT: ENC|VIEW and KEY|VIEW, no PRE (the core then hands
        # its init service version 2; tests/test_grain_st.py runs the init).
        assert any(Path(p).as_posix().endswith('/mods/grain-st/input.c') for p in report['source_sha256'])
        image=80+4*struct.unpack_from('>I',raw,56)[0]
        name,init,subs,n=struct.unpack_from('>4I',raw,image+directory+16*report['modules'].index('grain_input_module'))
        assert raw[image+name:raw.index(0,image+name)]==b'SP GRAIN INPUT'
        assert init<report['main_bytes'] and not init&1
        assert n==2 and subs+8*n<=report['main_bytes'] and not subs&3
        rows=[struct.unpack_from('>II',raw,image+subs+8*i) for i in range(n)]
        assert [event for event,fn in rows]==[0x103,0x102]
        assert all(fn<report['main_bytes'] and not fn&1 for event,fn in rows)
    if 'microtune_module' in modules:
        image=80+4*struct.unpack_from('>I',raw,56)[0]
        at=image+directory+16*report['modules'].index('microtune_module')
        name,init,subs,n=struct.unpack_from('>4I',raw,at)
        assert raw[image+name:raw.index(0,image+name)]==b'MICROTUNE'
        assert init<report['main_bytes'] and not init&1
        assert n==1 and subs+8<=report['main_bytes'] and not subs&3
        event,fn=struct.unpack_from('>II',raw,image+subs)
        assert event==4 and fn<report['main_bytes'] and not fn&1
    if 'filter_module' in modules:
        # One event, NATIVE (11): Q in each published block. The AUDIO list runs its own initializer.
        image=80+4*struct.unpack_from('>I',raw,56)[0]
        at=image+directory+16*report['modules'].index('filter_module')
        name,init,subs,n=struct.unpack_from('>4I',raw,at)
        assert raw[image+name:raw.index(0,image+name)]==b'DIGITAL FILTERS'
        assert init<report['main_bytes'] and not init&1
        assert n==1 and subs+8<=report['main_bytes'] and not subs&3
        event,fn=struct.unpack_from('>II',raw,image+subs)
        assert event==11 and fn<report['main_bytes'] and not fn&1
        audio=48+struct.unpack_from('>I',raw,72)[0];machines=struct.unpack_from('>I',raw,44)[0]
        assert struct.unpack_from('>I',raw,audio+16+16*machines)[0], 'filter-st without its AUDIO initializer'
    for module,label in (('chain_fast_module',b'CHAIN FAST'),('sram_code_module',b'SRAM CODE')):
        if module not in modules:continue
        # No event: its work is on AUDIO, started by its initializer (after filter-st's, when that is there).
        image=80+4*struct.unpack_from('>I',raw,56)[0]
        at=image+directory+16*report['modules'].index(module)
        name,init,subs,n=struct.unpack_from('>4I',raw,at)
        assert raw[image+name:raw.index(0,image+name)]==label
        assert init<report['main_bytes'] and not init&1 and not n and subs==0xffffffff
        audio=48+struct.unpack_from('>I',raw,72)[0];machines=struct.unpack_from('>I',raw,44)[0]
        first=struct.unpack_from('>I',raw,audio+16+16*machines)[0];inits=[]
        assert first, module+' without its AUDIO initializer'
        at=audio+first-0x4204f750                          # the list, zero-terminated
        while struct.unpack_from('>I',raw,at)[0]:inits.append(struct.unpack_from('>I',raw,at)[0]);at+=4
        assert len(set(inits))==len(inits)==len({'filter_module','chain_fast_module','sram_code_module'}&set(modules)), 'AUDIO initializers and modules differ'
    if 'sp_sampler_input_module' not in modules:return
    assert any(Path(name).as_posix().endswith('/mods/samplers-st/input.c')
               for name in report['source_sha256']), 'sampler input source not pinned'
    image=80+4*struct.unpack_from('>I',raw,56)[0]
    name,init,subs,n=struct.unpack_from('>4I',raw,image+directory)
    assert name<report['main_bytes'] and init<report['main_bytes'] and not init&1
    assert raw[image+name:raw.index(0,image+name)] in (b'SP PLAY INPUT',b'SP DISCRETE INPUT')
    browser=any(Path(path).as_posix().endswith('/mods/samplers-st/browser.inc')
                for path in report['source_sha256'])
    expected_events=[0x103,0x102,0x302] if browser else [0x103,0x102]
    assert n==len(expected_events) and subs+8*n<=report['main_bytes']
    rows=[struct.unpack_from('>II',raw,image+subs+8*i) for i in range(n)]
    assert [event for event,fn in rows]==expected_events, 'sampler view ENC/KEY registrations differ from its source profile'
    assert all(not fn&1 and fn<report['main_bytes'] for event,fn in rows)
