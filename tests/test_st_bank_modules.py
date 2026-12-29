"""Composition and callback checks reject unrelated or malformed modules."""
import copy
import json
from pathlib import Path
import struct
import unittest
from st_bank_modules import check_bank_modules

ROOT=Path(__file__).resolve().parents[1]
ALLOWED=(['fm_tone_module','recorder_module','poly_module','system_info_module'],
         ['fm_tone_module','recorder_module','lfo3_module','poly_module','system_info_module'])


def fixture(modules,browser=False):
    raw=bytearray(80+1024)
    struct.pack_into('>II',raw,32,0,len(modules))
    struct.pack_into('>I',raw,56,0)
    struct.pack_into('>4I',raw,80,256,128,320,3 if browser else 2)
    raw[80+256:80+256+18]=b'SP DISCRETE INPUT\0'
    struct.pack_into('>4I',raw,80+320,0x103,160,0x102,192)
    if browser:struct.pack_into('>2I',raw,80+336,0x302,224)
    report={'modules':modules,'main_bytes':1024,'source_sha256':{str(ROOT/'mods/samplers-st/input.c'):'fixture'}}
    if browser:report['source_sha256'][str(ROOT/'mods/samplers-st/browser.inc')]='fixture'
    return report,raw


class BankModules(unittest.TestCase):
    def test_known_legacy_and_sampler_compositions(self):
        for names in ALLOWED:
            for prefix in ([],['sp_sampler_input_module'],['sp_sampler_input_module','st_stereo_module']):
                for browser in (False,True):
                    report,raw=fixture(prefix+names,browser)
                    check_bank_modules(report,raw,ALLOWED)

    def test_icache_lock_goes_just_before_modulation_skip(self):
        names=['sp_sampler_input_module',*ALLOWED[0]]
        for good in [names+['icache_lock_module','modulation_skip_module'],names+['icache_lock_module']]:
            report,raw=fixture(good)
            check_bank_modules(report,raw,ALLOWED)
        for bad in [names+['modulation_skip_module','icache_lock_module'],
                    ['sp_sampler_input_module','icache_lock_module',*ALLOWED[0]],
                    names+['icache_lock_module','icache_lock_module']]:
            report,raw=fixture(bad)
            with self.assertRaises(AssertionError):check_bank_modules(report,raw,ALLOWED)

    def test_mix_fast_and_icache_lock_before_modulation_skip(self):
        names=['sp_sampler_input_module',*ALLOWED[0]]
        for good in [names+['mix_fast_module','modulation_skip_module'],
                     names+['mix_fast_module'],
                     names+['mix_fast_module','icache_lock_module','modulation_skip_module']]:
            report,raw=fixture(good)
            check_bank_modules(report,raw,ALLOWED)
        for bad in [names+['modulation_skip_module','mix_fast_module'],
                    names+['icache_lock_module','mix_fast_module']]:
            report,raw=fixture(bad)
            with self.assertRaises(AssertionError):check_bank_modules(report,raw,ALLOWED)

    def test_digital_filters_have_one_native_event_and_an_audio_initializer(self):
        names=['sp_sampler_input_module',*ALLOWED[0]]
        def bank(modules,name=b'DIGITAL FILTERS\0',events=1,subs=672,event=11,init=1):
            report,raw=fixture(modules);i=modules.index('filter_module')
            raw[80+640:80+640+len(name)]=name
            struct.pack_into('>4I',raw,80+16*i,640,128,subs,events)
            struct.pack_into('>2I',raw,80+672,event,0)          # its subscription: ST_EV_NATIVE
            struct.pack_into('>2I',raw,72,1056-48,512)          # the AUDIO section, no machines
            raw+=bytes(1056+512-len(raw));struct.pack_into('>I',raw,1056+16,init)
            return report,raw
        for good in [names+['filter_module'],names+['filter_module','mix_fast_module','modulation_skip_module']]:
            check_bank_modules(*bank(good),ALLOWED)
        for bad in [bank(['filter_module',*names]),bank(names+['mix_fast_module','filter_module']),
                    bank(names+['filter_module','filter_module']),bank(names+['filter_module'],b'OTHER\0'),
                    bank(names+['filter_module'],events=0,subs=0xffffffff),bank(names+['filter_module'],events=2),
                    bank(names+['filter_module'],event=7),
                    bank(names+['filter_module'],init=0)]:
            with self.assertRaises(AssertionError):check_bank_modules(*bad,ALLOWED)

    def test_chain_fast_has_no_event_and_an_audio_initializer(self):
        names=['sp_sampler_input_module',*ALLOWED[0]]
        def bank(modules,name=b'CHAIN FAST\0',events=0,subs=0xffffffff,init=0x4204f750+64,inits=(2,)):
            report,raw=fixture(modules);i=modules.index('chain_fast_module')
            raw[80+640:80+640+len(name)]=name
            struct.pack_into('>4I',raw,80+16*i,640,128,subs,events)
            struct.pack_into('>2I',raw,72,1056-48,512)          # the AUDIO section, no machines
            raw+=bytes(1056+512-len(raw));struct.pack_into('>I',raw,1056+16,init)
            struct.pack_into('>%dI'%len(inits),raw,1056+64,*inits)
            return report,raw
        for good in [names+['chain_fast_module'],names+['chain_fast_module','mix_fast_module','modulation_skip_module']]:
            check_bank_modules(*bank(good),ALLOWED)
        for bad in [bank(['chain_fast_module',*names]),bank(names+['mix_fast_module','chain_fast_module']),
                    bank(names+['chain_fast_module','chain_fast_module']),bank(names+['chain_fast_module'],b'OTHER\0'),
                    bank(names+['chain_fast_module'],events=1,subs=672),bank(names+['chain_fast_module'],init=0),
                    bank(names+['chain_fast_module'],inits=()),bank(names+['chain_fast_module'],inits=(2,4))]:
            with self.assertRaises(AssertionError):check_bank_modules(*bad,ALLOWED)

    def test_sram_code_follows_chain_fast_with_its_own_initializer(self):
        names=['sp_sampler_input_module',*ALLOWED[0]]
        def bank(modules,inits=(2,),label=b'SRAM CODE\0'):
            report,raw=fixture(modules)
            for module,at,name in (('chain_fast_module',640,b'CHAIN FAST\0'),('sram_code_module',656,label)):
                if module not in modules:continue
                raw[80+at:80+at+len(name)]=name
                struct.pack_into('>4I',raw,80+16*modules.index(module),at,128,0xffffffff,0)
            struct.pack_into('>2I',raw,72,1056-48,512)
            raw+=bytes(1056+512-len(raw));struct.pack_into('>I',raw,1056+16,0x4204f750+64)
            struct.pack_into('>%dI'%len(inits),raw,1056+64,*inits)
            return report,raw
        check_bank_modules(*bank(names+['sram_code_module']),ALLOWED)
        check_bank_modules(*bank(names+['chain_fast_module','sram_code_module','mix_fast_module'],(2,4)),ALLOWED)
        for bad in [bank(names+['sram_code_module','chain_fast_module'],(2,4)),bank(names+['chain_fast_module','sram_code_module']),
                    bank(names+['sram_code_module'],(2,4)),bank(names+['sram_code_module'],()),
                    bank(names+['sram_code_module'],label=b'OTHER\0')]:
            with self.assertRaises(AssertionError):check_bank_modules(*bad,ALLOWED)

    def test_unknown_duplicate_or_reordered_modules_are_rejected(self):
        names=['sp_sampler_input_module',*ALLOWED[0]]
        for bad in [names+['unknown'],names+['sp_sampler_input_module'],
                    [names[1],names[0],*names[2:]],names[:-1],
                    ['st_stereo_module',*names],[names[0],*names[1:2],'st_stereo_module',*names[2:]]]:
            report,raw=fixture(bad)
            with self.assertRaises(AssertionError):check_bank_modules(report,raw,ALLOWED)

    def test_malformed_sampler_registration_is_rejected(self):
        report,raw=fixture(['sp_sampler_input_module',*ALLOWED[0]])
        for at,value in [(36,9),(80+4,129),(80+12,1),(80+320,3),(80+328,0x202),(80+324,1024)]:
            bad=bytearray(raw);struct.pack_into('>I',bad,at,value)
            with self.assertRaises(AssertionError):check_bank_modules(report,bad,ALLOWED)
        bad=copy.deepcopy(report);bad['source_sha256']={}
        with self.assertRaises(AssertionError):check_bank_modules(bad,raw,ALLOWED)
        report,raw=fixture(['sp_sampler_input_module',*ALLOWED[0]],True)
        struct.pack_into('>I',raw,80+12,2)
        with self.assertRaises(AssertionError):check_bank_modules(report,raw,ALLOWED)

    def test_real_sampler_bank(self):
        bank=ROOT/'out/discrete-encoder-steps-20261028/samplers-0.7-discrete-four-steps.smz4'
        if not bank.exists():self.skipTest('local validation bank not supplied')
        report=json.loads(bank.with_suffix('.smz4.json').read_text())
        check_bank_modules(report,bank.read_bytes(),([],))


if __name__=='__main__':unittest.main()
