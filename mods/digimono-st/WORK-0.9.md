# SY MnM 0.9.0: eight tracks of any TYPE (work log)

Goal (owner, 2026-12-01): eight SY MnM tracks of any TYPE playing together in
PLAY, without underruns and under 95 % AUDIO, priority to the costliest mixed
kit and to eight of each heavy TYPE (ENS, FM+STAT/PAR/DYN, DPRO WAVE/DDRW/
DENS); combinations with MD KIT and FM DTONE checked; eight FM DTONE and the
validated MD kits unchanged. Every voice always sounds and is always computed
(no one-track rule, no sleep, nothing struck through). ENS's chorus hidden and
off. Exact savings first; cadence only where it pays.

## Method

The whole firmware (core 2.10.1, the normal bank with samplers, FM DTONE, SY
MnM and MD KIT and the twelve modules of the validated MD bank) runs in
analog-emu with eight tracks set through the playing kit, factory pattern A01,
trigs every second step or every step (dense), note locks on every step, STOP,
and TYPE changes while playing. Every AUDIO block is traced and replayed in
the cache model of `tools/stock-profile` ([tools/mnm-profile](../../tools/mnm-profile/README.md)).
The figure compared is instruction words + 30 x (I + D misses) + 15 x
writebacks, mean and worst block over 92 blocks. The calibration point is the
MD bank the owner confirmed on the unit (V32-A, eight EFM): **mean 167.8 k,
peak 179.1 k** in the same harness. V31-C, the one before (99 % with
underruns), was about 10 % above it. These are emulator figures: the AUDIO
percentage and underruns are the unit's to confirm.

"Before" is main's SY MnM 0.8.2 DSP with the 0.9.0 admission rules (no
one-track rule, no sleep): main itself would have held seven of the eight
heavy tracks silent.

## What changed (and what stays exact)

| Step | Effect | PCM |
|---|---|---|
| No one-track rule, no AMP-idle sleep, no strike-through | eight of any TYPE play; the load does not depend on what played | unchanged while a voice is live |
| ENS mono, chorus hidden and off; no stereo service | 8 x ENS demanding: 267 k to 125 k | identical to ENS with CHRL 0 |
| FM+ at 48 kHz, no converter (rate48.h) | removes the converter and its 10 KB of taps | changed (see below) |
| FM+ sine: every 16th word (513 words, 2 KB) | data misses 2,300 to ~200 a block (8 x PAR) | changed, at most 159 Q23 units (-94.5 dB) from the original table |
| FM+ operators in assembly (ramped, carrier, feedback) | 8 x PAR demanding 189 k to 158 k | exact (cfbench: EMAC = split C) |
| Native gain steps fused (as MD KIT) | about 5 k a block for eight tracks | exact (full-firmware WAVs equal) |
| ENS voice loop (C rewrite, then assembly) | 8 x ENS 125 k to 102 k | exact (cfbench ENS test) |
| DENS: the kernel interpolator, not 256 fixed phases | removes the 8 KB phase table's misses | changed, -70.9 dB, level and bands equal; closer to the DSL (109 dB) |
| DPRO decimator and interpolator in assembly | WAVE 169 k to 158 k (demanding) | exact (cfbench) |
| Word-wise voice clearing, ENS mono init | TYPE change spike 273 k to 263 k (eight at once) | exact |

DSP comparison against 0.8.2's sources on the host (2,000 blocks a TYPE,
random controls, notes and retriggers): **identical PCM** for SIN, NOISE, SAW,
PULSE, VO, POLY SIN, CHORDS, SID-6581, DPRO WAVE, DPRO DDRW and ENS (CHRL 0);
**changed**: FM+STAT, FM+PAR, FM+DYN and DPRO DENS.

| Changed TYPE | level | bands 0-250 / -1k / -4k / -8k / -12k / -16k / -24k Hz (dB) |
|---|---:|---|
| FM+STAT | +0.09 dB | -1.0, -0.3, +0.8, -0.3, -0.2, +0.3, +2.5 |
| FM+PAR | -0.08 dB | +1.0, -0.2, +0.7, -1.4, +1.3, -, - |
| FM+DYN | +0.31 dB | -2.2, +1.0, -0.1, +0.1, -0.5, -0.8, +1.0 |
| DPRO DENS | 0.00 dB | all 0.0 (difference -70.9 dB) |

FM+ keeps pitch (increments x 147/160), TONE's cutoff and the envelope
times (rate48.h); its sample-level difference is large because free-running
phases drift apart at the new rate, not a level or tuning change. Above 20 kHz
it now has content the 44.1 kHz converter cut (+2.5 dB in STAT's top band).

## Results (emulator model, dense unless noted)

| Eight tracks | settings | before: instr / model mean / peak | after: instr / model mean / peak |
|---|---|---:|---:|
| 8 x ENS | starting patch | 107.8 k / 116.9 k / 118.9 k | 77.1 k / 80.3 k / 82.3 k |
| 8 x ENS | demanding, dense | 241.5 k / 267.4 k / 274.8 k | 98.7 k / 102.1 k / 104.9 k |
| 8 x ENS | varied, dense | 239.5 k / 266.6 k / 271.9 k | 96.5 k / 100.1 k / 102.7 k |
| 8 x FM+STAT | starting patch | 164.7 k / 247.0 k / 259.4 k | 126.5 k / 134.0 k / 138.2 k |
| 8 x FM+STAT | demanding, dense | 174.1 k / 263.6 k / 276.4 k | 133.3 k / 141.1 k / 143.1 k |
| 8 x FM+STAT | varied, dense | 168.5 k / 262.6 k / 276.2 k | 129.4 k / 138.3 k / 140.8 k |
| 8 x FM+PAR | starting patch | 177.4 k / 264.3 k / 277.3 k | 129.0 k / 138.2 k / 141.5 k |
| 8 x FM+PAR | demanding, dense | 196.9 k / 273.4 k / 287.6 k | 142.4 k / 151.1 k / 153.8 k |
| 8 x FM+PAR | varied, dense | 179.6 k / 272.1 k / 285.5 k | 130.4 k / 140.0 k / 142.7 k |
| 8 x FM+DYN | starting patch | 163.6 k / 246.8 k / 260.4 k | 128.0 k / 138.0 k / 141.7 k |
| 8 x FM+DYN | demanding, dense | 169.4 k / 258.4 k / 271.9 k | 134.1 k / 143.6 k / 147.3 k |
| 8 x FM+DYN | varied, dense | 167.5 k / 261.2 k / 276.8 k | 131.6 k / 142.2 k / 146.7 k |
| 8 x DPRO WAVE | starting patch | 166.3 k / 173.7 k / 175.8 k | 150.7 k / 155.3 k / 157.7 k |
| 8 x DPRO WAVE | demanding, dense | 167.2 k / 176.4 k / 178.5 k | 151.5 k / 157.6 k / 160.1 k |
| 8 x DPRO WAVE | varied, dense | 168.0 k / 184.9 k / 188.3 k | 151.9 k / 166.2 k / 169.4 k |
| 8 x DPRO DDRW | starting patch | 146.3 k / 158.6 k / 161.7 k | 133.3 k / 143.8 k / 145.8 k |
| 8 x DPRO DDRW | demanding, dense | 153.8 k / 172.4 k / 175.5 k | 140.5 k / 158.5 k / 162.4 k |
| 8 x DPRO DDRW | varied, dense | 154.2 k / 183.2 k / 187.0 k | 140.8 k / 167.4 k / 170.4 k |
| 8 x DPRO DENS | starting patch | 98.9 k / 123.2 k / 126.0 k | 97.6 k / 107.1 k / 109.6 k |
| 8 x DPRO DENS | demanding, dense | 151.9 k / 205.5 k / 211.7 k | 158.6 k / 169.6 k / 173.0 k |
| 8 x DPRO DENS | varied, dense | 143.5 k / 204.2 k / 209.5 k | 148.3 k / 174.5 k / 179.0 k |
| Heavy mix (PAR ENS STAT DYN WAVE DDRW DENS PAR) | starting patch | 150.3 k / 245.0 k / 253.5 k | 121.8 k / 154.1 k / 156.4 k |
| Heavy mix (PAR ENS STAT DYN WAVE DDRW DENS PAR) | starting patch, dense | n/a | 121.8 k / 155.4 k / 159.0 k |
| Heavy mix (PAR ENS STAT DYN WAVE DDRW DENS PAR) | demanding, dense | 194.3 k / 313.9 k / 322.9 k | 138.5 k / 177.5 k / 179.9 k |
| Heavy mix (PAR ENS STAT DYN WAVE DDRW DENS PAR) | varied, dense | 189.0 k / 313.3 k / 322.9 k | 134.3 k / 173.9 k / 177.2 k |
| Heavy mix, other order | starting patch, dense | 150.9 k / 244.9 k / 253.9 k | 120.4 k / 151.4 k / 154.0 k |
| Heavy mix, other order | demanding, dense | 192.6 k / 308.0 k / 317.2 k | 136.8 k / 173.2 k / 176.9 k |
| Heavy mix, other order | varied, dense | 188.3 k / 305.9 k / 315.8 k | 133.7 k / 172.7 k / 176.3 k |

| Other kits (dense) | before: model mean / peak | after: model mean / peak |
|---|---:|---:|
| MnM + MD (PAR, TRX/EFM/PI, ENS, DYN, WAVE) | 228.7 k / 238.5 k | 181.6 k / 189.6 k |
| MnM + MD, demanding MnM | 271.2 k / 282.1 k | 187.1 k / 195.1 k |
| MnM + MD + 2 FM DTONE | 227.2 k / 235.1 k | 177.1 k / 181.9 k |
| MnM + MD + 2 FM DTONE, demanding MnM | 282.4 k / 290.6 k | 193.1 k / 198.4 k |
| 8 x MD EFM (V32-A, validated on the unit) | 168.6 k / 179.2 k | 167.8 k / 179.1 k |
| 8 x FM DTONE | 152.2 k / 156.3 k | 152.3 k / 155.9 k |
| 8 stock (factory A01) | 161.6 k / 165.4 k | 161.5 k / 165.0 k |
| Heavy mix after STOP, demanding | 314.1 k / 322.8 k | 177.2 k / 180.1 k |
| Heavy mix, note locks every step | n/a | 172.3 k / 174.9 k |
| Eight TYPE changes while playing | n/a | 175.1 k / 262.7 k |
| One TYPE change while playing | n/a | 179.7 k / 204.6 k |

Reading against the calibration point (mean 167.8 k, peak 179.1 k):

- **Fit with margin**: eight ENS, FM+STAT, FM+PAR, FM+DYN, DPRO WAVE and DPRO
  DDRW, at every setting measured, and every mixed kit with starting patches.
- **At the limit**: eight DENS with demanding or varied settings (peak 173 to
  179 k, mean 170 to 175 k) and the heavy mixed kit with demanding or varied
  settings (peak 176 to 180 k, mean 172 to 178 k). Their peaks equal the
  validated kit's; their means are 2 to 10 k higher. The unit decides.
- **Above**: SY MnM together with MD voices (182 to 198 k peak), because the two
  machines' code does not fit the 8 KB instruction cache together (about 1,700
  instruction misses a block). Before 0.9.0 these mixes were 235 to 291 k.
- **Unchanged**: eight FM DTONE (156 k), eight stock tracks (165 k) and the
  validated eight-EFM kit (179 k): none of their objects changed.
- **STOP**: the load is the same as in PLAY (continuous render, by request).
- **TYPE changes while playing**: one block costs more while the new TYPE's
  code and tables load: 205 k for one track, 263 k for all eight at once (a
  kit change). Note locks on every step cost nothing extra (172 k / 175 k).

## Not done, and options

- Cadence reductions were not applied beyond FM+'s 48 kHz rate and table:
  DPRO WAVE's 4:1 decimator at 2:1 cuts the passband to about 7 kHz (measured
  on the register program), so WAVE stays at 4x. If the unit shows the heavy
  mix or eight DENS too close to 100 %, the next candidates are DENS's four
  oscillators (the fixed 5-tap interpolator with a compact table) and FM+'s
  modulators at half rate; both change the sound and need listening.
- MD + MnM mixes need less code per block (MD's voices and SY MnM's engines
  together exceed the instruction cache); a change to MD is out of scope here.

## Reproduce

Build per [docs/SYNTAKT-BUILD.md](../../docs/SYNTAKT-BUILD.md) with the validated
MD bank's module list: `mods/samplers-st mods/fm-tone-st mods/digimono-st
mods/md-st` and `--module` playhead, recorder, lfo3, arp, poly,
system-info-smz, sample-manager, chorus, kitload, mix-fast, icache-lock,
modulation-skip. Checks: `tests/test_st_digimono.py`,
`test_st_fmplus_cfbench.py`, `test_st_dpro_cfbench.py`, `test_st_ens_cfbench.py`,
`test_st_dpro.py`, and the common regressions with `--digimono-engines-changed`.
