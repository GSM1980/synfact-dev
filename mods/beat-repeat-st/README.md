# Beat Repeat 0.2: MAIN OUT, headphones and USB MAIN

This branch keeps the experimental stereo buffer, controls and standalone tests
on top of Syntakt OS 1.42. Using Beat Repeat in a 1.42 bank requires porting and
validating the native capture and output hooks. The complete OS 1.41 module,
core hooks and integration tests are available at commit `a35db77`. The routing,
build and instrument details below describe that 1.41 implementation.

Momentary stereo beat repeat for Syntakt OS 1.41, **core 1.10** and a matching
contract-`53594605` bank. This version targets the physical MAIN OUT jacks and
headphones, alongside USB MAIN. A computer/USB audio connection is not required
for the physical effect. The 0.1/0.1.1 versions were USB-only.

| Hold TRACK and press | Window | At 120 BPM |
|---|---|---:|
| TRIG 13 | quarter note | 500 ms |
| TRIG 14 | eighth note | 250 ms |
| TRIG 15 | sixteenth note | 125 ms |
| TRIG 16 | thirty-second note | 62.5 ms |

Release TRACK or the last repeat trig to return to live sound. With several
trigs held, the last pressed wins; release it to return to the previous held
window. Size changes restart that window at the same captured endpoint. A new
gesture captures new audio. Tempo is latched per gesture; lengths are exact
frames, including lengths not divisible by 32. Synthesis/sequencing keep running.

The gesture works on the main screen/parameter pages, with FUNC up. Modal
cancellation and release ownership are retained. The 0.1.1 fix is retained:
TICK receives the controller directly, whereas KEY receives its app owner.
The held-repeat test traverses the real resident tick bridge for 36 ticks.

## Physical routing

The effect records the native 32-frame stereo USB-main mix, after its main/ADC
and DIRECT combination/gain, using `ST_EV_USB_MAIN` at `4008fb74`. This is an
internal PCM bus even with no USB cable. The effect does not reconstruct the
Recorder's earlier-block PRE/POST approximation.

While repeating (including the release fade), its MAIN IRQ-begin subscription
sets only the native runtime copy of INT TO MAIN (`8000313d`) to OFF. Native
code then gates the analog output VCA controls and the live digital direct
output. Oscillators, filters, FX inputs, software gain targets and sequencer
processing continue. The persistent settings/model are never edited.

The new core `ST_EV_MAIN_OUT` at `400a4fd4` runs after native DAC mixing,
**before** the output cache flush and analog-control-frame publication. It
provides the exact codec TX bank used by this mix, and the processed USB-main
PCM. The bank restores INT TO MAIN to its entry value and scatters the repeated
PCM to MAIN L/R only: DAC slots 5/3 of each eight-word frame. It leaves all six
other slots unchanged, so analog voice layers and FX inputs continue. The
IRQ-exit subscription also restores the runtime flag if a native path skipped
the mixer. No code/IO/heap patch is installed by the bank.

The physical format is signed 24-bit in a 32-bit word. USB-main PCM has inverted
polarity: the sink performs saturating negation followed by arithmetic >>8.
This gain/polarity was compared with the actual stock USB/main and physical
DIRECT EMAC routines. INT_MIN is saturated before conversion. No EMAC register
is touched by the sink, engine, or output bridges.

Native analog *control-word gating* and the current ADC-buffer contents are
checked offline. The physical ADC/VCA tap topology, settling/transport latency,
continued analog-FX capture under the gate and subjective click/level behavior
still require confirmation on the instrument. This is an experimental physical
output build, not a claim of a completed hardware listening/timing test.

## Buffer and CPU work

Two private native-heap PCM32 buffers use **2 MiB total**. History is 131,072
stereo frames (2.731 s); a quarter note at 30 BPM is 96,000 frames. Task-side
allocation does no clear and runs outside IRQ exclusion. Until history fills,
windows are bounded by recorded audio. Allocation failure disables the effect
without rejecting other modules (`br_status`: 0 waiting, 1 capturing, 2 failed).

Dry native-main PCM is captured before substitution on every block, including
during repeat. Snapshot evacuation copies at most 32 frames per block, oldest
first. Playback reads its saved prefix or still-valid history. The writer cannot
overtake evacuation. No trigger copies a complete window. Only the audio IRQ
owns cursors; the UI atomically publishes two words with gesture-generation bits.

Capture uses a fixed assembly entry and eight paired MOVEMs. Full playback and
snapshot spans reuse that copy; tails do not overread. The new physical sink
unrolls eight frames per group. There is no per-sample modulo, analysis,
normalization, allocation, IO, floating point or EMAC save/restore. Entry, exit,
size changes and seams ramp over 32 frames (0.667 ms), without shortening the
period. Only fades discard up to seven low PCM32 bits; steady history is exact.

Actual SGDK 13.2 code on analog-emu, unchanged repository flags:

| Per 32-frame block | Instructions |
|---|---:|
| Capture-only engine | 46 |
| Same capture through C worker | 66 |
| Stable repeat engine | 150 |
| Repeat engine while snapshotting | 209 |
| Engine block crossing seam | 900 |
| Engine new-gesture block | 969 |
| Engine release block | 795 |
| Physical stereo sink, while active | 338 |

Engine/sink counts exclude event dispatch, routing callbacks and native mixing.
They are instructions, not cycles or hardware CPU percentages. The sink runs
only during repeat/release. Capture and steady-engine counts are unchanged
from 0.1.1. There is no additional AUDIO-CPU render or analog DSP emulation.

## Standalone engine test

- `tools/bench_st_beat_repeat.py`: native host and real ColdFire engine,
  2,400 blocks / 76,800 exact stereo frames each; wraps, snapshots, dry history,
  controls, generation, full-range PCM, null buffers, canaries, partial copies,
  callee ABI and physical EMAC; disabled-capture negative control.

## OS 1.41 integration tests and build (`a35db77`)

- `tests/test_st_usb_main_emu.py <build>`: 120 real hook/scatter cases, real
  module task/input/audio/publication and held repeat through compose ticks.
- `tests/test_st_beat_repeat_output.py --out <new folder>`: the user's pinned
  stock USB/DIRECT pipeline on analog-emu; 64 gain cases, full-scale endpoints,
  physical sink's exact slots, ABI and physical EMAC. Needs SYNTAKT_STOCK,
  SGDK_BIN, ELEKLOADER_CROSS/GCC_EXEC_PREFIX and CFBENCH from SETUP.md.
- `tests/test_st_main_out_emu.py <build>`: linked begin/output hooks, zero/one/two
  output subscribers, native mode replay, native analog VCA control gate,
  164 physical blocks on both TX banks, exact PCM/untouched slots, release and
  IRQ-exit restoration. Also 177 compact-reader alignment/tail/zero cases.

Use SETUP.md/SYNTAKT-BUILD.md. Add `--module mods/beat-repeat-st` after the
chorus and before Modulation Skip in the complete bank. **Install core 1.10
and its matching bank together**; contract-04 USB banks/core 1.9 do not provide
the physical service. Agents do not transfer/install firmware or access the
instrument. The website catalog is not published by this development build.

For the instrument check, use the jacks or headphones with a clear rhythmic
pattern and test every size and release order. Include analog tracks and FX,
check that the original live signal does not bleed over the loop, then check
fresh capture after release/retrigger and compare CPU M on the same project.
The first physical listening and CPU measurements remain the user's step.
