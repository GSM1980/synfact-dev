# Changelog: core

Generated from git history by `tools/changelog.py`. Latest version: 2.19.0.

## 2.19.0 (2026-12-22)

- Bank builder: AUDIO SRAM windows for a bank's busiest code (`ecaaf58`, 2026-12-23)
- Core 2.19.0: a module can bring AUDIO code, started by an initializer (`513250c`, 2026-12-22)
- Changelogs: core 2.19.0, SP 1.6.6, Digital Filters 0.1.0 (`e7e0043`, 2026-12-22)

## 2.18.0 (2026-12-21)

- Changelogs: SP 1.6.5, Audio Recorder 1.6.1, Sample Manager 1.3.6, MD KIT 0.5.0 (`857253c`, 2026-12-22)
- Core 2.18.0: HZFS catalogue version 3 (4 KiB units, runs) (`a07c62a`, 2026-12-21)
- Changelogs: core 2.18.0, Audio Recorder 1.6.0, Sample Manager 1.3.4 (HZFS v3) (`4f28775`, 2026-12-21)
- Changelogs: SP 1.6.4, Chorus 1.3.8, ARP 1.11.4, Sample Manager 1.3.5 (`4af7bee`, 2026-12-21)
- Changelogs: core 2.18.0 under its own version (`1c9c294`, 2026-12-21)

## 2.17.2 (2026-12-21)

- Core 2.17.2: Sample Manager auditions reuse the validated catalogue (`6d0f08c`, 2026-12-21)
- HZFS catalogue version 3 draft: 4 KiB units, runs, id reuse, migration (`b71f166`, 2026-12-21)
- Changelogs: core 2.17.2, MD 0.4.2/0.4.3, SY MnM 0.9.2 and the 2.17.1 work (`49338dc`, 2026-12-21)

## 2.17.1 (2026-12-18)

- Optimize Syntakt MAIN analog rendering and I-cache locks (`e1dd058`, 2026-12-18)

## 2.17.0 (2026-12-16)

- Changelogs: seq128-st 1.0.0, POLY 1.11.3, core 2.17-2.19, state-st 1.1 (`1854cf0`, 2026-12-18)
- Changelogs: POLY 1.11.3, seq128-st 1.0.0 (`c472bf0`, 2026-12-18)
- Changelogs: core 2.17.0 (the branch's test builds folded), seq128-st 1.0.0, POLY 1.11.3 (`d2426e3`, 2026-12-18)
- Core 2.19.0 project manager notification; 128-step prototype 0.22 copies and drops project files (`7188227`, 2026-12-17)
- Core 2.17.0 project save/load notifications; 128-step prototype 0.10 project file (`d965114`, 2026-12-16)
- Core 2.18.0 module Data objects; 128-step prototype 0.13 Transfer paths (`0109630`, 2026-12-16)

## 2.16.2 (2026-12-16)

- Retry native sample header reads at boot (`992688b`, 2026-12-16)
- Record the core 2.16.2 changelog (`b2c1144`, 2026-12-16)

## 2.16.1 (2026-12-15)

- Route external input and FX track to Chorus (`66891eb`, 2026-12-15)
- Changelogs: Chorus 1.3.0 and core 2.16.1 (`e26cafa`, 2026-12-15)

## 2.16.0 (2026-12-15)

- Core 2.16.0: faster sample loading at boot (64 KiB read-ahead, next page prepared after each kick) (`13e1e9d`, 2026-12-15)
- Changelogs: core 2.16.0 (`803da05`, 2026-12-15)
- Core 2.16.0: the SMZ4 bank is validated once, in RAM (`821cd4a`, 2026-12-15)
- Changelogs: core 2.16.0 bank load (`b91844d`, 2026-12-15)
- Core 2.16.0: boot sender timing in /mod-status words 29..31 (`db82d2e`, 2026-12-15)
- Changelogs: core 2.16.0 (`b23d870`, 2026-12-15)

## 2.15.1 (2026-12-15)

- Fix module page clipboard and native panel input (`d6085fa`, 2026-12-15)

## 2.15.0 (2026-12-15)

- Core 2.15.0: MAIN output replacement, the USB SRAM lent to hot audio code in USB MIDI and USB AUDIO/MIDI, the AUDIO meter always measures (`78efca1`, 2026-12-15)
- Changelogs: core 2.15.0, Performance FX 0.8.0, Samplers 1.6.3, System info 1.3.1, ICACHE LOCK 0.2.0, Chorus 1.2.4, MD 0.4.1, SY MnM 0.9.1, SP WAVETBL 0.1.1 (`16a5f6f`, 2026-12-15)
- Changelogs: Performance FX 0.8.1 (`c7a79a3`, 2026-12-15)

## 2.14.0 (2026-12-09)

- Core 2.14.0: pool samples named by content (`137b74f`, 2026-12-09)
- Core 2.14.0, Modulation Skip 1.2.8, POLY 1.11.1: no click on a POLY mode switch, stock LFO in M.MOD (`d4798d2`, 2026-12-09)
- Changelogs: core 2.14.0, Modulation Skip 1.2.8, POLY 1.11.1 (`e030722`, 2026-12-09)
- Changelogs: ARP 1.11.2 (`fce9487`, 2026-12-09)

## 2.13.0 (2026-12-03)

- Document the core 2.13.0 and Microtune 0.4.1 upgrade (`7e793de`, 2026-12-03)
- Regenerate core and Microtune changelogs (`1b499d3`, 2026-12-03)

## 2.12.3 (2026-12-06)

- Core 2.12.3: unlink the idle native bridges (`bfeea9f`, 2026-12-06)
- Changelogs: core 2.12.3 (`37f969e`, 2026-12-06)

## 2.12.2 (2026-12-06)

- Core 2.12.2, modulation-skip 1.2.7: exact MAIN CPU cuts per audio block (`4b2869e`, 2026-12-06)
- Changelogs: core 2.12.2, modulation-skip 1.2.7 (`99911cf`, 2026-12-06)

## 2.12.1 (2026-12-05)

- Core 2.12.1: prepare sample waveforms during AUDIO loads (`44b9120`, 2026-12-05)
- Changelogs: core 2.12.1 sample waveform cache (`fab2ff4`, 2026-12-05)

## 2.12.0 (2026-12-03)

- Core 2.12.0 and System info 1.3.0: one line with MAIN and AUDIO peaks (`1ee1a92`, 2026-12-03)
- Changelogs: core 2.12.0, System info 1.3.0 (`f32d5f7`, 2026-12-03)
- Add isolated MAIN pitch service and POLY-aware Microtune (`8c9a17d`, 2026-12-03)
- Record Microtune 0.4.0 and core 2.12.0 changelogs (`406250c`, 2026-12-03)

## 2.11.2 (2026-12-07)

- Snapshot Beat Repeat worktree for integration (`ae9f021`, 2026-12-07)

## 2.11.1 (2026-12-03)

- Initialize Chorus after other bank modules accept (`3d6c0ac`, 2026-12-03)

## 2.11.0 (2026-12-03)

- SP GRAIN 0.1.0, core 2.11.0 display marks, System info 1.2.0 (`2926bea`, 2026-12-03)
- Changelogs: SP GRAIN 0.1.0, core 2.11.0, System info 1.2.0 (`cddaf24`, 2026-12-03)

## 2.10.1 (2026-12-01)

- Changelogs: SY MnM 0.9.0 (`3865c4b`, 2026-12-02)
- Core 2.10.1: a missing library sample no longer blocks the pool (`727f607`, 2026-12-01)
- Changelogs: core 2.10.1 (`19d807f`, 2026-12-01)

## 2.10.0 (2026-11-26)

- Changelogs: POLY 1.11.0 (`b15dd37`, 2026-12-01)
- Core 2.10.0: factory erase of the banks and the sample library (`ffaa122`, 2026-11-30)
- Changelogs: core 2.10.0 (`86d99b6`, 2026-11-30)
- Port Beat Repeat to Syntakt OS 1.42 (`462e695`, 2026-11-26)

## 2.9.3 (2026-11-28)

- Recorder 1.4.3: take in fixed high RAM, FX TRK source, slower knobs (`f72a95c`, 2026-11-30)
- Changelogs: Recorder 1.4.3, and the pending entries for core 2.9.x, ARP 1.11, kitload 0.3.1, POLY and state-st (`0ff0c6e`, 2026-11-30)
- Keep Modulation Skip active in POLY M.MOD (`68bac0d`, 2026-11-28)

## 2.9.2 (2026-11-28)

- Fix Syntakt POLY voice routing and add unison (`75d6b9f`, 2026-11-28)

## 2.9.0 (2026-11-25)

- Make Syntakt module settings persist independently (`9abee6e`, 2026-11-25)

## 2.8.0 (2026-11-25)

- SY WAVETABLE 0.1.0 and core 2.8.0: wavetables, tempo, displays (`9692d6f`, 2026-11-25)
- SP WAVETBL: the machine's name and menu place (`dda3415`, 2026-11-25)
- Changelogs: core 2.8.0, SP WAVETBL 0.1.0, Sample Manager 1.3.1 (`782b676`, 2026-11-25)

## 2.7.0 (2026-11-23)

- Core 2.7.0: PATTERN menu build events (SMZ events 16/17, host API 18) (`ad362c1`, 2026-11-23)

## 2.6.1 (2026-11-23)

- SP playhead, Playhead keys, MD/MnM limits, MD voice knobs, COMP 1.1.0 (`70f4868`, 2026-11-24)
- Changelogs: SP 1.6.2, Playhead 1.3.0, MD KIT 0.3, SY MnM 0.8.2, COMP 1.1.0 (`debf769`, 2026-11-24)
- Core 2.6.1: 32 modules; LFO3 provider, quick save, SP p-lock list, ARP fixes (`a7a19a5`, 2026-11-23)
- Changelogs: core 2.6.1, ARP 1.10.8, LFO3 1.3.4, SP 1.6.1, MD KIT 0.2, SY MnM 0.8.1, System info 1.1.3 (`ebab6b4`, 2026-11-23)

## 2.6.0 (2026-11-22)

- Changelogs: core 2.6.0 and SY MnM 0.8.0 (`43276e6`, 2026-11-22)

## 2.5.0 (2026-11-22)

- Lighter stereo tracks on both CPUs (core 2.5.0, samplers 1.6.0) (`b6d39b8`, 2026-11-22)
- Changelogs: core 2.5.0 and samplers 1.6.0 (`2eed3fc`, 2026-11-22)
- Changelogs: COMP 1.0.0 (`c148d93`, 2026-11-22)
- Changelogs: COMP 1.0.0 ATK/REL in ms (`3ddf7da`, 2026-11-22)

## 2.4.0 (2026-11-20)

- Changelogs: COMP 0.3.0 (`a81bb0b`, 2026-11-21)
- Add FX-bus COMP with shared core services and SRAM optimization (`e1e51bf`, 2026-11-20)
- Changelogs: COMP 0.2.0 and core 2.4.0 FX services (`307482a`, 2026-11-20)

## 2.3.2 (2026-11-19)

- Rename Digi Mono to SY MnM and preserve TYPE on SYN reload (`e9a6dd4`, 2026-11-19)
- Update core 2.3.2 and SY MnM 0.5.1 changelogs (`a171405`, 2026-11-19)

## 2.3.1 (2026-11-19)

- Add Digi Mono subtype picker and keep TYPE outside modulation (`b570b0e`, 2026-11-19)
- Update core 2.3.1 and Digi Mono 0.5.0 changelogs (`1e78098`, 2026-11-19)

## 2.3.0 (2026-11-19)

- Improve Sample Manager sizes, project memory and atomic capacity checks (`ce91a3b`, 2026-11-19)
- Document Digi Mono 0.4.0 OS 1.42 and API 16 integration (`ca7e95d`, 2026-11-19)
- Refresh merged core and Digi Mono release histories (`f7b1014`, 2026-11-19)

## 2.2.0 (2026-11-19)

- Core 2.2.0: 4 MiB bank window, pool above AUDIO's page (contract 06) (`53ac728`, 2026-11-19)
- Changelogs: core 2.2.0 and samplers 1.5.2 (`121e965`, 2026-11-19)

## 2.1.2 (2026-11-19)

- Core 2.1.2: initialize parameter services for module-only banks (`e39f627`, 2026-11-19)
- Changelogs: core 2.1.2 (`84d9065`, 2026-11-19)

## 2.1.1 (2026-11-19)

- Core 2.1.1: free the bank's AUDIO copy in MAIN, cold code at -Os (`523dcc2`, 2026-11-19)
- Changelogs: core 2.1.1 (`2b37c65`, 2026-11-19)

## 2.1.0 (2026-11-18)

- Core 2.1: reduce MAIN audio during project operations (`e222ce8`, 2026-11-18)
- Changelogs: core 2.1 project operation CPU headroom (`4402653`, 2026-11-18)

## 2.0.3 (2026-11-18)

- Fix ARP encoder edits beneath mute and Chorus popup labels (`6bcf23b`, 2026-11-18)

## 2.0.2 (2026-11-18)

- Core 2.0.2: retain native interest filters with the full Playhead bank (`e07cef9`, 2026-11-18)
- Changelogs: core 2.0.2 native interest capacity (`53ad639`, 2026-11-18)
- Record hardware validation of core 2.0.2 MAIN CPU recovery (`dff9f54`, 2026-11-18)
- Clarify core 2.0.2 validation with the latest ARP and POLY releases (`c5bbe1a`, 2026-11-18)
- Update core 2.0.2 changelog with hardware validation (`9c235f3`, 2026-11-18)

## 2.0.1 (2026-11-17)

- Changelogs: POLY 1.7 (`c0e44f9`, 2026-11-18)
- Core 2.0.1: stream stock PCM safely and defer waveforms (`b6406a5`, 2026-11-17)
- Changelogs: core 2.0.1 (`eae3159`, 2026-11-17)
- Changelogs: ARP 1.10.6 (`3d50e09`, 2026-11-17)

## 2.0.0 (2026-11-17)

- move to OS 1.42 (`276667a`, 2026-11-17)
- Changelogs: move to OS 1.42 (`3c0cdcb`, 2026-11-17)

## 1.9.0 (2026-11-16)

- Recorder 1.4 and core 1.9: reduced post-take audio and faster MAIN capture (`085868a`, 2026-11-16)
- Changelogs: core 1.9.0 and Recorder 1.4 (`f48f3ab`, 2026-11-16)

## 1.8.2 (2026-11-11)

- Fix TRIG/ARP mute navigation and reentrant native view cleanup (`5ff821a`, 2026-11-16)
- Generate ARP 1.10.4 and core 1.8.2 changelogs (`84ec2db`, 2026-11-16)
- Filter Digi Mono destinations by Sound TYPE (`7fe932b`, 2026-11-11)
- Document destination filtering releases (`1094bde`, 2026-11-11)

## 1.8.1 (2026-11-11)

- Playhead 1.0: step order per track (reverse, pendulum, random, walk) (`9dd0e4d`, 2026-11-16)
- Changelogs: Playhead 1.0 (`c60f324`, 2026-11-16)
- Changelogs: Chorus 1.2 (`d322360`, 2026-11-15)
- Optimize MAIN paths across core and optional mods (`b747754`, 2026-11-14)
- Changelogs: consolidated MAIN optimization releases (`fcbc288`, 2026-11-14)
- Refresh SYN layouts when Digi Mono TYPE changes (`fe671aa`, 2026-11-11)
- Document live SYN layout fix releases (`83ff21d`, 2026-11-11)

## 1.8.0 (2026-11-10)

- Changelogs: samplers 1.4 (`9c5ba25`, 2026-11-11)
- Changelogs: ARP 1.9, POLY 1.5 (`ccd74b7`, 2026-11-11)
- Stereo tracks, stereo samples and the stereo Recorder (core 1.8.0) (`222a29d`, 2026-11-10)
- Changelogs: core 1.8.0 (`40e397f`, 2026-11-10)
- Sample Manager 1.2: FUNC+UP/DOWN steps one row after an audition (`a4bd154`, 2026-11-10)
- Changelogs: Sample Manager 1.2 (`6bc6bb7`, 2026-11-10)

## 1.7.2 (2026-11-09)

- Core 1.7.2: the base-width filter reads stock poles (`1378804`, 2026-11-09)
- Changelogs: core 1.7.2 (`f9192b9`, 2026-11-09)

## 1.7.1 (2026-11-09)

- Core 1.7.1: write the trial record at boot; safe-boot guards (`8529889`, 2026-11-09)
- Syntakt docs: setup guide, machine guides, and environment variables (`c8071dd`, 2026-11-09)
- Changelogs for the Syntakt core and mods, generated from git history (`5382765`, 2026-11-09)

## 1.7 (2026-11-07)

- Automatically keep staged bank after healthy startup (`42c9d25`, 2026-11-07)

## 1.6 (2026-11-07)

- Gate stock hook preimages before safe bank startup (`6032516`, 2026-11-07)

## 1.5 (2026-11-07)

- Stage SMZ4 banks with core contract and rollback trial (`677b598`, 2026-11-07)

## 1.4 (2026-11-06)

- Core 1.4: page randomize on the new pages (list item 22) (`d4ad3ae`, 2026-11-06)

## 1.3 (2026-11-06)

- Bump integrated sampler core to 1.3 (`23420f9`, 2026-11-06)

## 1.2 (2026-11-06)

- Chorus 1.0 and core 1.2: mixer FX-send events, chained providers (`30b08c6`, 2026-11-06)
- Fix sampler waveform cache, OVER routing and BR response (`60985cb`, 2026-11-06)

## 1.1 (2026-11-03)

- Core: FX track SYN keeps its encoder (DRIVE) (`7e80835`, 2026-11-04)
- Core 1.1: mod list in System info, bank mod-info directory (`1827c4b`, 2026-11-03)

## 0.13.1 (2026-11-01)

- Keep only the Syntakt: remove other devices' mods, examples and apps (`804b4bb`, 2026-11-01)

## 0.13.0 (2026-10-29)

- Add persistent sample folders and move Sample Manager UI to SMZ (`56ba161`, 2026-10-29)

## 0.12.22 (2026-10-30)

- Add Sound-owned Digitone-style arpeggiator on all Syntakt audio tracks (`b69c039`, 2026-10-30)
- Preserve POLY host ABI and compact Sound codecs for ARP integration (`8bae41d`, 2026-10-30)

## 0.12.19 (2026-10-29)

- Add analog POLY with bounded publication and cached guards (`ee0e455`, 2026-10-29)
- Add per-voice POLY LFO modes and native mono controls (`4cd9c23`, 2026-10-29)

## 0.12.18 (2026-10-29)

- Syntakt OS 1.41: core-st, SMZ banks, machines, modules and the modulation skip (`2c41add`, 2026-10-29)
