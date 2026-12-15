# Beat Repeat in Performance FX

The [Performance FX module](../README.md) includes stereo beat repeat for
Syntakt OS 1.42 with **core 2.15** and a
contract-`53594606` bank. It targets MAIN OUT, headphones and USB MAIN. The
physical effect works without a USB audio connection. The previous OS 1.41
implementation is available at commit `a35db77`.

**Its pads are no longer on the Performance FX pages (0.8.0).** The
engine stays: its history ring is what MASHUP (page 2) plays from, and its
MAIN routing and idle entries below carry MASHUP's output. Nothing starts a
Beat Repeat gesture now, so the effects in the table are not reachable on
the unit; they stay in the engine, with their host tests, as a record. Up to
0.7, a magenta pad on page 2 or 3 played them, and trigs 13–16 chose 1/4,
1/8, 1/16 or 1/32.

While transport runs, the engine uses the previous complete grid segment
and enters at the current phase of the selected division. New presets use
the same frozen take and tempo. With transport stopped or with a short
capture, the engine uses the available tail of the history. Entry, parameter
changes, loop seams and exit use a 32-frame blend. Synthesis and sequencing
keep running throughout. Brake holds silence at the end of its ramp. Replay
returns to live when its take ends.

| Effect | Playback |
|---|---|
| Stutter | Repeats one grid division. |
| Scatter | Swaps or rotates cuts and reverses selected cuts. |
| Brake | Slows the read head to zero. Presets vary speed, dust and tail. |
| Crush Gate | Bit reduction, sample holds and increasingly short gates. |
| Spinback | Accelerating playback with reverse, alternate and forward variants. |
| Roll Decay | Repeats one division and reduces its level on each pass. |
| Ramp Fill | Halves the loop length on successive repeats. |
| Ramp Down | Doubles the loop length every other pass, up to 1/4. |
| Loop Trim | Loops the previous bar. Encoder A removes one division at a time from the end. |
| Replay | Plays from the previous complete bar, with the current division phase. Encoder A selects one or two bars. |
| Shuffle | Reorders cells from the previous complete bar, one cell per division. |
| Beat Mask | Alternates open and masked slices. Every other pass replays audio in the masked slices. |
| Reverse | Reverses the selected division. |
| Reverse In | Fades up the reverse signal towards the next grid boundary. |
| Tape Start | Accelerates from a standstill to approximately normal speed over a division. |
| Half Speed | Plays at half speed and resets every division. |
| Dbl Speed | Plays at double speed, repeating to fill the division. |
| Scratch | Encoder A scrubs a short slice. The movement sets its position, rate and direction. |
| Freeze | Sustains the end of the selected division with two crossfaded grains. |
| Scrub | Moves the granular freeze across the previous bar with encoder A. |
| Tonal | Repeats a tuned grain from the division. Page 3 trigs 1–8 play C4–C5 in C major while held. |

The standalone TRK + trig 16 Spinback page it had on the main screen is gone
too (0.8.0): the ring records only while the pages are open, so there would
be nothing behind it to spin back.

## Physical routing

The effect records the native 32-frame stereo USB-main mix, after its main/ADC
and DIRECT combination/gain, using `ST_EV_USB_MAIN` at `4008fbec`. This is an
internal PCM bus even with no USB cable. The effect does not reconstruct the
Recorder's earlier-block PRE/POST approximation.

While repeating (including the release fade), its MAIN IRQ-begin subscription
sets only the native runtime copy of INT TO MAIN (`8000313d`) to OFF. Native
code then gates the analog output VCA controls and the live digital direct
output. Oscillators, filters, FX inputs, software gain targets and sequencer
processing continue. The persistent settings/model are never edited.

Core event `ST_EV_MAIN_OUT` at `400a504c` runs after native DAC mixing,
**before** the output cache flush and analog-control-frame publication. It
provides the exact codec TX bank used by this mix, and the processed USB-main
PCM. The bank restores INT TO MAIN to its entry value and scatters the repeated
PCM to MAIN L/R only: DAC slots 5/3 of each eight-word frame. It leaves all six
other slots unchanged, so analog voice layers and FX inputs continue. The
IRQ-exit subscription also restores the runtime flag if a native path skipped
the mixer. No code/IO/heap patch is installed by the bank.

When the Recorder preview or a project operation selects reduced mixing, both
output events are bypassed and the reduced mix reaches the outputs directly.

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

The stereo PCM32 history and frozen take each reserve 10 MiB of MAIN DDR
in the retired stock sample blob. The ranges are
`[0x46020000, 0x46a20000)` and `[0x46a20000, 0x47420000)`, above
the resident core and outside the native heap and Recorder window.
Each holds 1,310,720 stereo frames (27.3 s at 48 kHz), enough for two
complete 4/4 bars plus the current bar phase at 30 BPM (24 s at most).
See [MAIN DDR](../../../docs/MACHINE-REFERENCE.md#main-ddr-the-native-heap-and-the-retired-sample-blob-os-142).

Idle blocks are recorded only while `br_recording` is set, that is while
Performance FX is open. Opening it starts the ring over (Beat Repeat's window
and MASHUP's history restart from the next block); the next tick after it
closes stops it.

The module captures dry native MAIN while live and freezes the capture cursor
after the first block of a gesture. Playback reads the frozen ring and any
already copied prefix. A new gesture and the release fade request the full
native mix for that block. After a gap a new capture starts with contiguous
audio, so a fast retrigger can initially have a shorter window while capture
refills. This is the path used when core 2.15 grants output replacement.
No trigger copies a complete window. Only the audio IRQ
owns cursors. The UI publishes tempo, packed knob values and the gesture
command together under a short IRQ exclusion.

During a steady hold the core advances the final gain ramps in closed form
and skips the native sums and scatter that would feed MAIN. Beat Repeat
publishes USB MAIN and codec MAIN in one pass. The track and FX USB channels
still contain their native PCM, with a constant gain path in the track
scaler. The stereo service commits its ramp history and skips only the
DIRECT correction. The native sequencer, AUDIO CPU, voices, modulation, FX
sends, FX returns and analog control frames continue through the same IRQs.

Capture uses a fixed assembly entry and eight paired MOVEMs. Full playback and
snapshot spans reuse that copy; tails do not overread. The physical sink
unrolls eight frames per group. There is no per-sample modulo, analysis,
normalization, allocation, IO, floating point or EMAC save/restore. Entry, exit,
size changes and seams ramp over 32 frames (0.667 ms), without shortening the
period. Dry history is bit exact. The blend uses reduced precision for its
intermediate samples and reaches the exact processed or live target.

**Idle blocks.** The four per-block subscriptions (begin, USB MAIN, MAIN out,
end) are the short assembly entries in `hot.s`, in one run of code in the
order a block calls them. Each tells an idle block (no gesture, mode, active
or fade, no MASHUP key, configuration, crossfade or tail, no gap) from a few
words of `br_engine_state`, `mu_state` and the module's flags; the USB MAIN
entry then records the block itself, with a four-frame MOVEM loop. Anything
else jumps to the C entry in `module.c`, which does the whole work, so the
result is the C one in every case. Run code that is called once a block is
mostly cache misses: in the cache model (default project, PLAY, no effect,
docs/STOCK-MAIN-CPU-PROFILE.md; the same with the pages open) the idle path went from 2,787
modeled cycles a block (0.8 before `hot.s`; 2,046 in 0.7) to 1,614, and the
whole of MAIN from 72.8 % to 72.0 % (70.8 % without Performance FX). What is
left is mostly the recording's own writes: 256 new bytes of ring a block.

**MASHUP's steady blocks.** When MASHUP plays a voice steadily (its
`sready` word set, see the [MASHUP notes](../mashup/README.md)) and this
engine is idle, the same entries do the MASHUP branch of `module.c` too:
the begin entry mutes the native output (and, for a frozen voice whose
`want()` is cached, starts the replacement), the USB MAIN entry works out
the grid phase (`br_hot_grid`, `grid_phase()` in assembly) and calls
`mu_steady`, and the MAIN out entry restores the setting and copies the
output. A block `mu_steady` declines, and every other case, still goes to
the C. `br_sink32` and `br_publish32` copy two frames a turn instead of
eight, for fewer cache lines.

Legacy engine path, compiled with SGDK 13.2 and measured on analog-emu with
the repository flags:

| Per 32-frame block | Instructions |
|---|---:|
| Capture-only engine | 46 |
| Same capture through C worker | 63 |
| Stable repeat engine | 156 |
| Repeat engine while snapshotting | 213 |
| Engine block crossing seam | 907 |
| Engine new-gesture block | 973 |
| Engine release block | 793 |
| Physical stereo sink, while active | 338 |

Engine/sink counts exclude event dispatch, routing callbacks and native mixing.
They count instructions. The physical sink runs during entry, repeat and
release. The new held path avoids rolling capture and snapshot work.

### MAIN CPU measurements

The 0.6.0 default knob settings take 188/1,042 instructions for Scatter,
2,131/877 for Brake, 1,453/1,914 for Crush Gate, and 2,125/2,799 for
Spinback in the same steady/edge fixtures. The OLED builds only changed
knob graphics in the UI task. It does one bitmap blit per native redraw.
In a full-bank analog-emu run, all four pages rendered and accepted A–D
turns. A run that switched through all four effects and exited with NO
matched the reference across 259,200 rendered digital-track frames and
48,000 captured codec frames after exit.

The 0.5.0 ColdFire probe counts the complete held replay callback's engine
work for a 32-frame block. Scatter takes 157 instructions in the first
forward slice and 972 at the measured slice change. Brake takes 2,115
during the slowdown and 855 at the measured stop. Crush Gate takes 1,530
in the measured open gate and 2,016 at the loop wrap. Spinback takes 2,122
during a sweep and 2,795 at the measured wrap. These fixtures exclude the
shared hook/output overhead. Hardware CPU for the effects is pending.

On the instrument with core 2.11.2 and the complete 0.4.2 bank, the owner
observed 85% CPU M in PLAY, 86% while holding TRK, and 82% while holding
TRK + TRIG 16. Releasing Beat Repeat brought CPU M back to the original
reading with no perceptible abrupt audio change in that pattern. The
previous 0.4.1 bank showed 90% while repeating on the same core. Beat
Repeat 0.4.2 uses the unrolled smoother during the hold based on that
comparison.

For the 0.4.1 prototype on core 2.11.1, a 2,400-block run with all 20
modules loaded and active Chorus VOL went from 67,768 to 61,125 executed
MAIN instructions per 32 frames. The reduced mixer and replay path accounted
for 4,679, the Chorus return for 532 and the adaptive smoother for 1,432.
COMP used its VCA gate in all four variants. Its separate active comparison
saves a further 29–52 instructions against COMP with the full gain path.
Sequencer counters matched in every variant. These are interpreter
instruction counts for the fixture.

For core 2.11.0, analog-emu counted executed MAIN instructions over 2,400 consecutive audio
blocks per run with the same full bank, snapshot, pattern and TRACK + TRIG 16
chord. The reference
disabled only the module's call to claim output replacement. With the claim
disabled the effect uses the legacy capture path and still plays the loop.
The pattern's track step and tick counters matched throughout both runs and
continued advancing after release. The emulator fixture seeded its native
sequencer timer once before starting the pattern.

| Measurement | Instructions saved per 32 frames |
|---|---:|
| Full-bank MAIN profile, 64,882 to 60,214 | 4,667 (7.2%) |
| Linked mixer differential, active gain ramps in both codec banks | 5,648 |
| Native parameter smoother, stable and changing targets | 704 |
| Stereo service with eight sending tracks, callback fixture | 187–330 |

The rows measure separate fixtures. The mixer run checks gain history,
non-MAIN PCM and physical EMAC over 280 held blocks and 26 live releases.
The full bank includes the eight machine IDs and all compatible resident
and bank mods. A loaded optional mod can still be idle in that pattern.
The stereo differential exercises active voices and sends independently.

The full-system release run produced identical AUDIO DSP captures and
identical codec captures with the analog model disabled. With the analog
model enabled the speaker mix differed after release, and codec differences
were limited to one 16-bit capture unit in the two MAIN channels. The
instrument's analog transition still needs a listening test.

Recorder PRE/POST keeps its processing. COMP keeps the detector, SCF,
envelope and meter running and skips the final gain/CV when INT TO MAIN is
temporarily gated. Chorus keeps its ring, phase, HPF and sends to delay and
reverb. In the experimental bank it skips its final VOL return during a
complete output replacement, advancing the return gain and interpolation
history as needed. Delay and reverb keep processing.
ARP, POLY, LFO3, Playhead and modulation skip keep their scheduling, parameter
and voice work. The machine DSP runs on AUDIO. Kitload, Sample Manager, System
Info and the machine pickers have no per-block MAIN output mix to remove.
Mix Fast and I-cache Lock keep their optimizations enabled.

The USB packer also supplies native input lanes to the next block, so its
channel data remains live. The held path unrolls the native smoother by
four pairs. Core 2.11.1 also exposes the adaptive prototype used by the
experimental 0.4.1 bank. It tests
one group per audio block with the real filter, then reuses that group
only while its packed targets and full-resolution filter state match.
It falls back to the unrolled filter on any mismatch and stops checking
after two misses in a block. Dynamic groups, parameter locks and modulation
still use the original arithmetic. The 85-block ColdFire differential
matches state, outputs and EMAC, including simultaneous late changes and
the first live block. Versus the unrolled filter it saved 1,435 instructions
in steady fixture blocks and cost up to 562 more during the test's
learning and invalidation blocks. The instrument comparison with 0.4.2
above measures the combined effect on MAIN load. Detailed hardware cycle
and output-level measurements remain open.

## Standalone engine test

- `tools/bench_st_beat_repeat.py`: native host and real ColdFire engine,
  2,400 blocks / 76,800 exact stereo frames each; wraps, snapshots, dry history,
  controls, generation, full-range PCM, null buffers, canaries, partial copies,
  callee ABI and physical EMAC; disabled-capture negative control.

## Integration tests and build

- `tests/test_st_usb_main_emu.py <build>`: 200 real hook/scatter cases, real
  module task/input/audio/publication, and a MASHUP 1/4 repeat held through
  controller ticks: every frame away from a seam is a dry frame of the
  quarter before the press, in order, and the live mix returns on release.
- `tests/test_st_beat_repeat_output.py --out <new folder>`: the user's pinned
  stock USB/DIRECT pipeline on analog-emu; 64 gain cases, full-scale endpoints,
  physical sink's exact slots, ABI and physical EMAC. Needs SYNTAKT_STOCK,
  SGDK_BIN, ELEKLOADER_CROSS/GCC_EXEC_PREFIX and CFBENCH from SETUP.md.
- `tests/test_st_main_out_emu.py <build>`: linked begin/output hooks, zero/one/two
  output subscribers, native analog VCA control gate, 160 physical blocks of
  a MASHUP 1/4 repeat on both TX banks (the quarter before the press, in
  order; replacement blocks), exact USB and DAC output, the live mix back on
  release, and IRQ-exit restoration. Both adapters exercise reduced mixer
  bypass. (Up to 0.7 it drove Beat Repeat's pads, presets, 30 BPM entry and
  two-bar Replay; the engine's host tests still cover those.)
- `tests/test_st_project_idle_cfbench.py --build <build> --cfbench <path>
  --out <new folder> --beat-repeat` compares the linked mixer holding and
  releasing across 280 held blocks on both codec banks, and the equivalent
  USB stem kernel across 256 gain and EMAC vectors. It also compares 128
  native and unrolled smoother blocks with fixed and changing targets.
- `tests/test_st_stereo_main_current.py --beat-repeat` compares the stereo
  callbacks with a reference bank through hold and release, using DDR, SRAM
  and Chorus coexistence.

Use [SYNTAKT-BUILD.md](../../../docs/SYNTAKT-BUILD.md) and **core 2.15**. Add
`--module mods/perffx-st` before other global UI modules.

For the instrument check, use the jacks or headphones with a clear rhythmic
pattern and test every size and release order. Include analog tracks and FX,
check that the original live signal does not bleed over the loop, then check
fresh capture after release/retrigger and compare CPU M on the same project.
The extended physical listening test remains open.
