# MAIN beat repeat: feasibility study

The later [Beat Repeat 0.2](../mods/perffx-st/beat-repeat/README.md) targets MAIN OUT
and headphones as requested, using a native temporary output gate and a codec
sink. See that implementation's tests and explicit hardware-validation limits.

Implementation follow-up: the user selected **USB MAIN first** after the native
analog/DAC route was inspected. See [Beat Repeat USB 0.1](../mods/perffx-st/beat-repeat/README.md)
for the implemented scope, verified USB tap and engine measurements. The budgets
and physical-output questions below describe the original study.

Study against fetched `origin/main` at `fcbc288269caa0794a0ae4ade449095707a1a239`
(2026-11-14). This is a design and cost model, not an installed effect or a
hardware benchmark. No firmware, instrument access or new hook address is used.

## Conclusion

A stereo beat repeat is plausible with small, constant work per MAIN audio
block. The first implementation should use integer PCM32, a private DDR history
ring and a separate frozen window, without resampling, peak detection, waveform
generation, normalization or storage. Recording continues during playback.

The main unresolved integration issue is the **complete output interception**.
The existing MAIN-mix event is before final output mixing; replacing its FX bus
would not replace the whole instrument output. A verified final-output event
is needed before promising complete digital + analog + FX coverage.

The estimated work is memory copying and a few bounded integer loops, rather
than another synth/filter chain. Its likely cost is modest, but **there is no
measured CPU M percentage yet**. Memory traffic alone cannot establish one.

## Existing facilities and their limits

| Source | What it establishes |
|---|---|
| `mods/core-st/sample-ui.s`, `mods/core-st/README.md`, MAIN sample audition event | `ev_main_mix`, `void f(void)`, executes in MAIN audio IRQ at `4008fb04`, **before** native output gain/mix. |
| `elekloader/sdk/include/syntakt/mix.h` | Blocks contain 32 stereo frames. `ST_FX_TRACK_BUS` precedes the FX track's analog block; `ST_PREVIEW_BUS` is a different, digital injection path. Neither is documented as the complete final output. |
| `mods/recorder-st/capture.c` | MAIN capture reads the USB MAIN slots at `80004760`, with a 20-word frame stride. Its PRE/POST reconstruction uses the preceding block's delay/reverb corrections. |
| `mods/recorder-st/README.md`, PRE/POST note | That reconstruction does not fully model the analog chain or an active chorus path. Copying it would inherit this limitation and unnecessary work. |
| `mods/recorder-st/recorder.c`, `native.h` | Existing capture is 48 kHz; native tempo is BPM multiplied by 120, with a 30..300 BPM guard. Heap allocation is done outside the IRQ. |
| `elekloader/sdk/include/syntakt/modules.h`, core README event table | Ordinary `ST_EV_KEY` returns nonzero to consume an input. No private keyboard hook is required. |
| `mods/arp-st/view.c`, `arp_step_key` | The sixteen trig keys have native IDs 24..39, so physical TRIG 13..16 correspond to 36..39. Native held-key queries already exist. |
| `elekloader/sdk/include/syntakt/sram.h` | Existing hot SRAM windows have owners. A new effect cannot assume those windows are free. |

The TRACK modifier's physical/native mapping and native handling order must be
verified before implementation. Do not infer its identity from the unnamed
key-2/key-12h guards in other modules. Numeric key ID 13 is NO, not TRIG 13.

## Proposed playing behavior

These are defaults for a first version, not additional user requirements:

| Chord | Musical window | At 120 BPM | Stereo frames at 120 BPM |
|---|---|---:|---:|
| TRACK + TRIG 13 | 1/4 note (one beat) | 500 ms | 24,000 |
| TRACK + TRIG 14 | 1/8 note | 250 ms | 12,000 |
| TRACK + TRIG 15 | 1/16 note | 125 ms | 6,000 |
| TRACK + TRIG 16 | 1/32 note | 62.5 ms | 3,000 |

Pressing the first chord snapshots the recent audio, ending at the last complete
dry block. Playback starts on the next block that observes the command. This
adds at most one 32-frame block (0.667 ms) **after command publication**, excluding
key scanning, task scheduling, codecs and the instrument's existing latency.
Keep repeats at the original sample rate and latch tempo at the first press.
Use sample-accurate lengths, including lengths not divisible by 32; block-rounding
would give a substantial timing error on the shorter windows.

Hold to repeat, release TRACK or the last selected trig to return to live sound.
When several repeat trigs are held, the last pressed wins; releasing it falls
back to the previous held trig. Switching window uses the same snapshot endpoint,
restarting at the beginning of the selected window. A new gesture captures a
new snapshot. No latch, bar quantization, pitch change or persistent settings
are needed initially. These can be added after the basic cost is measured.

Consume matching press, auto-repeat and release events as a pair, even if TRACK
is released first. Do not consume unrelated keys. Verify modal views, native
track selection/modifier side effects, ARP/POLY, REC and release order. Publish
commands atomically; only the audio IRQ owns the playback/capture cursors.

## Continuous capture without destroying the loop

One ring alone cannot both record indefinitely and preserve a fixed loop: the
writer eventually overwrites the loop. Merely wrapping the read cursor behind
the writer gives a moving delay, rather than the requested frozen repeat.

Use a power-of-two history of 131,072 stereo frames (2.731 s) and a separate
snapshot buffer of the same capacity. The largest proposed window at 30 BPM is
96,000 frames (2 s), so both fit. Each PCM32 buffer occupies 1 MiB; total PCM
storage is **2 MiB**, plus bounded state, alignment and short transition scratch.
Allocate privately from the native heap in task context, outside the resident
64 KiB core image; check allocation failure and actual runtime heap headroom.
Do not put megabytes of zero-filled data into the bank file. A PCM16 alternative
uses 1 MiB total but quantizes the recorded signal and adds conversions.

On the first chord, fix the endpoint and the maximum selectable window for that
latched tempo. Evacuate that maximum window into the snapshot **oldest first,
at most 32 frames per block**, before writing the new dry block into history.
Record how many frames have been copied. Playback reads copied positions from
the snapshot and the remaining positions from history. Once evacuation finishes,
all repeat reads come from the snapshot. All four lengths remain available.

This is safe with history capacity >= maximum window: the writer advances no
faster than evacuation, which saves old samples before they can be overwritten.
Clamp the window to valid history during startup. No press copies an entire
window inside the IRQ, so there is no multi-megabyte keypress spike. When the
gesture ends, the snapshot can be reused; recording has continued throughout.

The block order must preserve the live input: evacuate endangered history,
read/stage any required playback, capture the **dry input before substitution**,
then write the chosen output. Never record the substituted repeat into history,
unless a deliberate feedback mode is added. A snapshot is immutable after its
copy completes. Handle partial evacuation tails and arbitrary loop wraps.

Use short fixed-point fades on entry/exit and loop boundaries, initially around
1 ms and bounded by the shortest loop. Their exact seam/crossfade construction
must preserve the requested period and be checked on impulses and stereo audio;
do not silently shorten every loop by the crossfade length. No fade arithmetic
is required in the capture-only path. A fade removes a discontinuity; its
subjective sound still requires listening on the instrument.

## MAIN cost model

48,000 frames/s / 32 = **1,500 callbacks/s**, with **666.667 microseconds**
between blocks. The simple PCM32 design has one history writer, one stereo
reader and, temporarily, one bounded snapshot copier. Once snapshot copying
finishes, a smaller musical window does not increase samples processed per
second; it increases wrap/fade frequency. Live synthesis continues while the
repeat plays, so no synth CPU saving is assumed.

Logical PCM traffic, assuming a directly accessible PCM32 output block:

| Path | Bytes per block | Bytes/s (decimal) |
|---|---:|---:|
| Capture only: read output + write history | 512 | 768,000 |
| Capture + replay: also read snapshot/history + replace output | 1,024 | 1,536,000 |
| Capture + replay + snapshot evacuation | 1,536 | 2,304,000 |

These figures exclude instruction fetch, state, fades, staging, cache-line
allocation/writeback and native mixing. They are **not measured DDR bandwidth**.
If the actual tap needs gather/scatter or another conversion, its cost must be
added. Copying to PCM16 instead gives 576,000 / 1,152,000 / 1,536,000 logical
bytes/s for the same three paths, with the conversion and fidelity tradeoff.

Avoid modulo/division inside sample loops: mask the power-of-two history cursor,
split contiguous spans at the loop end and compute tempo/window lengths only
on a command. Do not enable EMAC or floating point for copies. Keep the existing
MACSR/accumulator and ABI contract at the verified hook. No DMA channel is
documented as available; CPU copy is the baseline, with DMA a separate study.

CPU budgeting can be stated without assuming a processor clock:

| Added CPU M load (percentage points of a full CPU) | Average added time per 32-frame block |
|---|---:|
| 0.25 | 1.667 microseconds |
| 0.50 | 3.333 microseconds |
| 1.00 | 6.667 microseconds |
| 2.00 | 13.333 microseconds |

Suggested **acceptance targets, not predictions**: capture-only <= 0.5 points;
capture + steady replay <= 1 point; temporary evacuation/transitions <= 2
points. Reject unbounded trigger work and inspect the worst block as well as
the average. A measured 10 microseconds/block would mean 1.5 points, regardless
of how few bytes the loop appears to copy. When MAIN is already near saturation,
even that small increase can matter. No additional AUDIO-CPU render is proposed.

## Integration and validation before shipping

1. Verify the native post-FX/analog-return output path with the configured stock
   OS. Locate the latest suitable **writable logical main mix**, preferably
   before final safety limiting/output formatting, and document its exact
   sample format, strides, gain, frame age and physical/USB destinations. Verify
   external-input routing too. Reading USB slots establishes a capture source;
   writing them alone does not establish replacement of the physical output.
2. Add a reusable final-output service/event in its own core-shaped source,
   as `CORE-CONTRIBUTING.md` requires. Tentative name: `ev_main_out`; its ABI,
   event ID, site and address remain unassigned until verified. The effect is
   a separate bank module. Check resident core space, table/parser versioning
   and Python/TypeScript parity if the bank contract changes. With no subscriber,
   preserve stock behavior and measure the empty path.
3. Implement capture-only first. Compare MAIN with/without the feature on
   silence, dense native digital/analog patterns, samplers/stereo and
   chorus/delay/reverb. Reuse MAIN's existing free-running timer approach
   (`mods/samplers-st/stereo/main.c`), measuring callback plus dispatch and
   accounting for timer-read overhead. Keep profiling optional. Measure actual
   period ticks; do not assume an undocumented timer frequency.
4. Check repeat output against an independent PCM oracle: wrap, startup,
   non-block-aligned lengths, continuous dry history, evacuation, retrigger,
   simultaneous buttons, tempo changes, fades, allocation failure and command
   publication. Verify linked hook ABI/registers/EMAC and native replay.
5. Run documented core/bank/lint/regressions for actual code changes. Use the
   emulator for deterministic output and instruction counts; it cannot certify
   hardware cache/DDR/DMA timing. The user performs physical audio/CPU tests;
   agents do not install firmware or access the instrument.

## Study validation and remaining limits

Memory, traffic, duration and timing-budget arithmetic were recomputed with
Python. A standalone model checked 200 gestures, 12,000 blocks and 384,000 exact
stereo playback frames against an immutable snapshot, and verified that history
kept the dry stream during window switches (including a loop equal to history
capacity). This validates the buffer algorithm, not a compiled firmware
implementation. `python tests/test_units.py`: 39 passed, 0 failed.

`SGDK_BIN`, `SYNTAKT_STOCK`, `SYNTAKT_EFT` and `CFBENCH` are unset in this
session. No stock OS was searched for. Consequently no native output site,
compiled capture-loop timing, firmware build or hardware CPU percentage has
been verified. The next implementation step needs the documented tool/input
configuration, rather than an assumed hook address or a claimed CPU result.
