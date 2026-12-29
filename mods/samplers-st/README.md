# SP sample machines 1.6

Desktop OS 1.42 release: **1.6.7**.

1.6.7: less AUDIO CPU for stereo tracks, the same words. The joint L and R filter
pass skips the stock filter's second stage while its weight is 0 (LP, HP and OFF),
leaves out the coefficient ramps when nothing moves, and mixes LP with one product.
The chain test's eight stereo tracks go from 38,871 to 27,478 instructions a block, L's
filter included; eight stereo ONE SHOT tracks go from 69 to 59 % of CPU A (estimated
in the emulator). With [Chain fast](../chain-fast-st/README.md) in the bank,
R also uses its overdrive and its path for a filter that stands still.

A sampler voice's last steps (render filter, gain and output ramps) are one loop a
channel, for mono and stereo (`audio/voice-tail.s`): 1,587 -> 1,099 instructions a
block for a mono track, 3,137 with the native calls -> 2,100 for a stereo one. The
parameter row is copied by longwords, and a mono track no longer measures an R
that is silence. With all of it and Chain fast, eight ONE SHOT tracks go from 48 to an
estimated 26 % in mono and from 69 to 43 % in stereo, filters at rest.

Beside a filter module, a track that comes back to stereo starts from a whole filter
block: the module may have run other coefficients on it while it was mono.

1.6.6: the stereo engine works beside a filter module such as
[Digital Filters](../filter-st/README.md). It keeps the chain's multimode entry
it finds at its first claim: mono tracks go to it, and a stereo track with one of
its types runs it on L, then on R. The stock types keep the joint L and R pass and
give the same words as 1.6.5; with BASE/WDTH's Q above 0 the module then adds it to
each side.

1.6.5: SP SLICE's LEN stops at the number of slices of the GRID (4, 8, 16, 32
or 64; the locked GRID when one applies), as SLCE does since 1.6.4. A LEN left
higher by a smaller GRID still plays to the end of the sample and turns down
from the GRID's number. LEN now takes the same encoder travel per value as SLCE.

1.6.4: SP SLICE's SLCE stops at the last slice of the GRID (4, 8, 16, 32 or
64; the locked GRID when one applies). A SLCE left higher by a smaller GRID
plays the last slice, as before, and turns down from it.
Use core 2.5 or later and the matching bank (SMZ4 contract `0x53594606`).
On an older core (chain directory version 1) every track stays mono.

## Lighter WERP, SLICE and REPITCH loops (1.6.3)

Less AUDIO CPU in three places. The first two give the same sound, word for
word; the third takes away the native drive that control 6 switched on:

- **The zero-crossing search** (WERP at every segment, SLICE at every slice):
  `sp_point` looks up to frames / 512 frames (at most 2040) each way from a
  point for a frame where L is 0 or changes sign. A sample with no crossing
  in reach (a long, low or sustained sound) cost 1.6.2 about 70,000
  instructions for one point, and WERP asks for two at every segment. Now
  one loop walks the PCM once, two pairs an iteration with the sign test as
  a 16 x 16 multiply: 28,660 instructions at most for a point, mono or
  stereo. And each voice keeps the points it has found for its sample
  (`sp_snap`, 255 points), so a point is searched once per sample, not at
  every segment: WERP's later segments and SLICE's later slices cost nothing.
  The points are forgotten when the voice's sample is replaced or gone.
- **The loop crossfade** (REPITCH and any PLAY loop with a crossfade): the
  per-sample model did every sample inside it, with a division for the
  weight. A run now does them, the weight kept as a quotient and a remainder
  that grow by the step: a block inside a stereo crossfade costs 2,428
  instructions instead of 6,909 (mono 1,573 instead of 3,869).

- **No native drive on R** (control 6): a machine's control 6 is stored in
  Sound word `1a`, which the stock AUDIO interrupt copies into row word `28`,
  the native drive's dry/wet mix (docs/MACHINE-REFERENCE.md, control 6).
  WERP's and REPITCH's BARS (2 by default), ONE SHOT's LOOP and SLICE's GRID
  are control 6, so any value above 0 sent the sample through the native
  drive's clipper, and on a stereo track made the stereo engine run the
  native drive on all eight R buffers instead of its dry path: about 12,000
  instructions a block (analog-emu: a stereo REPITCH track, 147,214 against
  134,643 with BARS 0). The update now reads control 6 and writes the row
  word back to 0 every block, as SP GRAIN does: the drive stays dry. This
  one changes the sound where control 6 is above 0: the sample is no longer
  mixed with the native clipper's output.

What a stereo track still costs is its R pass while it sounds: a looping
REPITCH or WERP track sounds all the time, so it pays it all the time.

`tests/test_st_samplers.c` compares the search with 1.6.2's on random
signals (and `sp_snap` with it), `tests/test_st_sampler_fast.c` the crossfade
runs with the per-sample model on the host, and
`tests/test_st_stereo_natives_emu.py` both on the target in analog-emu, with
the instruction counts above.

## The playhead shows again (1.6.2)

From core 2.2.0 the line that follows playback over the waveform did not
show: AUDIO's publish call (`st_machine_cursor_publish`, `machines.h`) looked
for the core's cursor record at `42100770`, where the pool service was before
core 2.2. It now finds the record through the AUDIO ABI directory, wherever
the service is. No sampler source changed: the header did, so the bank must be
rebuilt. Any core from 1.8 works, core 2.6.1 included.

## The sample list during a p-lock (1.6.1)

Holding a trig and turning SAMP now opens the sample list, so the locked
sample's position and name are visible while choosing it. Two causes:

- **The wrong selection getters.** The list asked `400c2dd6` whether a trig
  was held and `400c3582` whether live REC was running. On OS 1.42 they are
  "a lock was edited during this hold" (selection +160h) and "a trig is held
  within the track length": holding a trig looked like live REC, which never
  opens the list. It now uses `400c3582` for a held trig and `400c3062`
  (+161h and +16Ah) for live REC. The addresses moved together from OS 1.41,
  so this was not a port error; the host fixture's doubles hid it.
- **Key repeats.** A held key repeats (key event flag 8), and every key event
  the SYN view saw, the held trig's repeats included, dismissed the list.
  Repeats no longer do; a real press or release still does, and releasing
  the trig still ends the session (its lock context).

YES, NO and the timeout behave as in 0.9. MAIN code only: the AUDIO bank is
identical to 1.6.0.

`tests/test_st_sampler_natives_emu.py` runs the three getters on OS 1.42
MAIN (held trigs inside and outside the track length, the lock-edited flag,
grid and live REC) and pins the addresses the list uses; 1.6.0 fails the
pin. `tests/test_st_sampler_browser.c` holds a trig through twenty repeats
with a lock and draws the list, checks that NO's repeat neither reverts nor
closes, and that the next real press closes and accepts. Device-checked
build 1 still had the getters swapped; the panel check is pending.

1.6.0 makes stereo tracks lighter on both CPUs. Every change gives the same
words as 1.5.2, checked in analog-emu against the native routines
(tests/test_st_stereo_natives_emu.py, tests/test_st_stereo_engine_emu.py,
tests/test_st_stereo_main_dma_emu.py). Instruction counts for one 32-frame
block, not CPU percentages:

- **R inside the chain** (core 2.5's multimode entry, docs/MACHINE-REFERENCE.md,
  "Stereo tracks"). R's drive and base-width run at track 0's multimode
  call; the base-width has its own per-track code, so only the stereo
  tracks pay for it. Each stereo track's multimode runs L and R in one pass:
  a copy of the native first part, made on the unit from its own AUDIO image
  (fingerprinted; no firmware in the bank), ends in `stereo/multimode.s`, the
  native second part with R on ACC2 and ACC3 sharing the coefficients,
  weights and ramps. The 172-word state exchange at the chain end is gone.
  R's chain work for eight stereo tracks: 19,891 instructions (a native R
  pass: 33,099); the chain end's own code 4,954 (9,671 in 1.5).
- **D packed by hand and sent by eDMA** (AUDIO channel 46, the TCD linked to
  itself as the stock's channel 47 is: the 2026-11 try lacked that link and
  moved only 16 bytes).
- **MAIN reads the window by eDMA** (channel 46 on MAIN), started at
  `ev_render_in`, descending so that SEQ = SEQ_END means one whole block;
  the CPU reads only when AUDIO wrote after that copy. The STEREO module's
  block mirrors the window (560 bytes); its second block stays in DDR.
- **PCM at whole-frame steps** (unity pitch, octaves): no interpolation, one
  longword per stereo frame. A block: mono 679 -> 344, stereo 969 -> 447;
  off unity 658 and 952 (BR and OVER skip their divisions when off).
- **The stereo voice tail by hand** (`audio/voice-stereo.c`): 2,581 -> 2,399
  a track (one loop a channel since 1.6.7: 2,100).

Version 1.5 includes all MAIN stereo optimizations below. Their 1.4.x numbers
were development iterations, consolidated into one release step from 1.4.
See [the release mapping](../../docs/MAIN-OPTIMIZATION-RELEASE.md).

1.4.7 specializes MAIN's four fixed stereo bus calls, removing generic
argument/stack/index work without an additional activity check. The exact
gain history, integer/EMAC math and AUDIO are unchanged. The current-bank
differential covers DDR, SRAM, fallback, Chorus and occupied windows; every
measured stable/dynamic case uses fewer instructions. See
[idle MAIN performance](../../docs/IDLE-MAIN-PERFORMANCE.md).

1.4.6 keeps four stereo buses' exact gain history with an inline fixed MOVEM
copy. Empty masks and active mixes avoid a helper call/frame. First stereo
ramps, SRAM ownership, AUDIO and machine behavior remain unchanged. See
[idle MAIN performance](../../docs/IDLE-MAIN-PERFORMANCE.md).

Current desktop target: **Syntakt OS 1.42 / core 2.0**. Rebuild this mod in a
new bank; older hardware measurements below refer to the previous OS. See
[the port notes](../../docs/OS142-PORT.md).

Four source-built sample machines for Syntakt and its explicit AUDIO companion.
Banks 0.9 and later require the existing UI API 7 and module API 3 for guarded native-view
encoder events and consuming pre-key events. Banks 0.6..0.8 used module API 2;
older bank/core requirements below are historical.
Their MAIN descriptors, graphics and AUDIO engines live in an SMZ4
bank. The core contains only generic dispatch/services for them.

```sh
python -m elekloader.sdk.syntakt.smz --preset samplers --out out/samplers.smz4
python -m elekloader.sdk.syntakt.mods put out/samplers.smz4 --yes-write-device
```

The second command replaces `/mods` over MIDI and verifies its readback. It
requires `python-rtmidi` and a device running the core. Restart afterwards to
load the bank. `mods_object pack` remains available for other Data RPC clients.

Run from the repository root with the ColdFire cross compiler configured as
for the SDK (`ELEKLOADER_CROSS`). **No SYX is required to compile this bank**;
there is no Digitakt firmware input, hidden precompiled motor or binary patch.
The optional `--stock` verifies Syntakt target identity only. Firmware building
still requires the official Syntakt OS, separately from machine compilation.
Outputs and compiler intermediates must remain in ignored `out/` directories.

The manifest declares several descriptors sharing a set of AUDIO sources.
To compile a custom selection, pass source directories instead of `--preset`.
The generator compiles C/assembly, links MAIN relocations and fixed-base AUDIO,
audits executable instructions, creates checksums and writes a source/hash report.
It uses the device toolchain profile, without extracting code or tables from an OS.

| Machine | Type | Controls E/F/G |
|---|---:|---|
| SP ONE SHOT | 66 | START, LENGTH, LOOP POSITION |
| SP WERP | 67 | SEGMENT SIZE, SEGMENT PLAY MODE, BARS |
| SP REPITCH | 68 | START, LENGTH, BARS |
| SP SLICE | 69 | SLICE SELECT, ADDITIONAL SLICES, GRID |

All four appear in the native sample-machine category **11**, shared with
TwinShot. Types and control slots retain their earlier values. Install core
0.8 before uploading bank 0.3: older cores reject its `machine-ui-v1` feature.
The new core still accepts older banks.

Shared controls A/B/C/D/H are TUNE, PLAY, BIT REDUCTION, PROJECT POOL SLOT
and OVERDRIVE. REPITCH leaves A empty on both SYN pages: pitch is set by tempo,
window and BARS, so there is no TUNE knob to edit. LEVEL remains the native track level. PLAY values 0..3 are
reverse, reverse loop, forward loop and forward. The SAMP control selects
one of the 128 **project pool** positions; it does not select a disk file id.

`audio/sampler.c` owns the integer PCM engine, interpolation, bounded crossfade,
bit reduction and per-track state. The four separate machine sources define
their window/tempo/slice logic. `main.c` contains descriptors, labels, ranges
and defaults; `ui.c` owns graphics, formatting and encoder policies. From 0.6,
`input.c` joins the existing guarded view KEY/ENC collections for playback-mode
stepping; it installs no application hook. Native Syntakt services
provide pitch step, filtering, overdrive, envelopes and output mixing. The generic
core API lends immutable PCM descriptors to these engines.

ONE SHOT uses absolute 0..120 Q8 start/length/loop positions. REPITCH computes
the tempo-derived step from the selected window and BARS, with a four-times
rate cap and overflow checks. SLICE uses a 256-point bounded zero-crossing
search, 4..64 slices, and note-based selection when SLCE is zero. WERP advances
a separate position and segment clock and retriggers its windows on segment
boundaries. Frame/fraction cursors support long PCM without a signed-Q12
duration limit. Actual duration is limited by the core's available PCM RAM.

This is an experimental C implementation of those behaviors. It is not a
bit-exact reproduction of another device's DSP. Native-host tests cover PCM
boundaries, forward/reverse/loop modes, fractional cursors, long scaling,
REPITCH, SLICE and WERP decisions; static audits cover target instructions.
Physical sound, CPU cost, UI and boot remain to be validated on a Syntakt.
No emulator, device transfer or flashing is part of this build workflow.

The generic Sample Manager, filesystem, project record and PCM transfer live
in [the core](../core-st/SAMPLE-POOL.md). They remain available without an SMZ.

## 1.4: lighter PCM and stereo engine (2026-11-10)

The same sound for less CPU, word for word on AUDIO (instruction counts in
docs/MACHINE-REFERENCE.md, "Stereo tracks"):

- `sp_pcm` renders the stretches of a block where the cursor needs no
  crossfade, no wrap and no end in runs: interpolation alone, one loop per
  case (channels, BR/OVER, direction). The per-sample model does every other
  sample. On the unit the plain runs (no BR, no OVER; mono, or both channels
  of a stereo sample) are hand-written loops with the same integer
  operations. A track's PCM, mono or stereo, costs about a quarter to a
  third of 1.3's. `tests/test_st_sampler_fast.c` compares the runs with the
  model on random windows, loops, steps and modes on the host (the C loops),
  and `tests/st_sampler_pcm_check.c` does the same on the target in
  analog-emu (the hand-written ones).
- A track runs its voice tail (render filter and gain ramps) in one loop, and a
  stereo one in one more for R (`audio/voice-stereo.c`, `audio/voice-tail.s`),
  with the native routines' own EMAC operations.
- The engine's chain end exchanges the control state once and copies it back
  once (1.3: three copies), four words at a time, packs D with fewer
  instructions, and with the native drive dry on every claimed track (row
  word `28` at 0, control 6; since 1.6.3 always for the SP machines) runs the
  drive's dry MAC itself instead of the native drive on all eight R buffers.
- The R multimode skips its coefficient part (R's targets are L's) and
  enters the native routine where its filter part starts.
- A track is stereo on the signal, not while its sample plays: the block a
  stereo sample is triggered in, while its output sounds, and the block its
  PCM starts after silence. In STOP a loop under a closed envelope no longer
  keeps the R pass running. A track whose D stays under -96 dBFS is mixed
  mono.
- A tail stays stereo while L or R is at or above -96 dBFS
  (`ST_STEREO_QUIET`), not while it is nonzero: the native multimode's LP
  types never reach 0 after silence, which kept a track stereo, and its R
  pass running, after it had played a stereo sample. With no stereo track
  the engine sends one empty block and then does nothing.
- MAIN's gR × D runs on EMAC, four tracks a pass, with D expanded once a
  block for the four buses: about half the instructions, and the gain's full
  32 bits instead of 16. A clipping bus saturates after each four tracks
  instead of after each track; nothing else in its output changes beyond
  the products' truncation.

`tests/test_st_stereo_natives_emu.py` runs the replacements of native calls
against the natives, MAIN's mix against a 64-bit model and the PCM loops
against the per-sample model in analog-emu; `tests/test_st_stereo_engine_emu.py` runs the
chain end in Unicorn (docs/SYNTAKT-BUILD.md).

## 1.3: stereo tracks, transport only (2026-11-10)

`stereo/` is the stereo-track engine (docs/MACHINE-REFERENCE.md, "Stereo
tracks"), written in the core's shape so that it can move into the core:
`stereo/audio.c` runs the native chain on R at the core 1.8 chain end and
sends D = R − L; `stereo/main.c` (module `STEREO`) adds gR × D to the right
buses. `sp_render` renders R for a claimed track with the same four native
calls as L.

A track is stereo while it plays a stereo sample (core 1.8: the reader takes
L and R from the interleaved PCM, zero crossings on L) and until its chain's
tail has ended on both sides; a mono sample keeps the track mono and costs
nothing. With only mono samples the engine is never installed, and the
module reads one window word a block. A transport test build adds a file `stereo-test.h`
(`#define SP_STEREO_TEST 1`) to a copy of this folder: every sampler track is
then stereo while it plays and while its chain still sounds on either side
(a silent track costs nothing),
with R read from the same sample 480 frames (10 ms) behind L. It
costs what reading a stereo sample's second channel will cost, and a working
transport sounds wider.

Needs core 1.8 for stereo; on an older core the engine stays off and every
sample plays mono.

The sample list shown while turning SAMP covers the whole page right of the
track rail, the SYN controls included, so long names fit; the right end of
each row is cleared before the scroll bar (the native text call does not clip).
On core 1.8 (UI API 8) it tags a stereo slot `ST` at the row's right end, and SYN page 2 draws a stereo sample as two
bands, L above R; a mono sample keeps the single full-height wave.

## Controls and SYN pages

TUNE spans **-60.00..+24.00**. Its visual dial uses the entire travel on each
side of zero; it no longer reaches the minimum at -24. PLAY and WERP MODE use
the native four playback graphics (reverse, reverse loop, forward loop, forward).
SAMP displays **1..128**, selecting the project pool; its label stays **SAMP**
while the popup shows **SAMP = selected sample name**, or NO SAMPLE for an empty
slot. PLAY's popup shows REVERSE, REVERSE LOOP, FORWARD LOOP or FORWARD;
WERP MODE uses the same names. Bank 0.4 needs core 0.8.1 for the corrected
popup route and separate control/popup context. BR stays the discrete
**0..127** control. OVER shapes the sampler's PCM before the native
filter/amp/mixer path.

In 1.1, BR quantizes positive and negative PCM symmetrically, preserving
silence. Its 0..127 curve removes bits faster in the lower half of the knob;
zero remains a bypass and 127 keeps the existing two-bit endpoint. This curve
is an approximation because the Digitakt mk1 DSP mapping is unpublished and
no matching device recording is available. Stock waveforms get a whole-sample
preview on the first UI visit and later refine to exact peaks.

In 1.2, OVER uses a bounded, symmetric soft clip on the sampler PCM. Zero is
an exact bypass and does not change the track level. The common AUDIO word
previously used for OVER is an output gain: at zero it silenced the sample.
It is fixed at its unity value while OVER shapes the signal before the native
filter, amp and mixer. This curve is source-built and is not claimed to match
TwinShot's internal overdrive exactly. Hardware listening and intermittent
waveform reproduction are still needed to confirm the user-facing behavior.

ONE SHOT START/LEN/LOOP and REPITCH START/LEN use **0.00..120.00**, with the
native fractional encoder policy and Q8 display (for example 101.94). WERP SEG
uses the three segment glyphs and 1/32, 1/16, 1/8; BARS displays 1/2/4/8.
SLICE SELECT displays NOTE at zero and slices 1..64 otherwise. Its LEN is an
integer number of additional slices, displayed 1..64, and GRID uses the five
4/8/16/32/64 slice graphics. These discrete controls retain integer knob behavior.

The second SYN page repeats the same controls (A stays empty for REPITCH), showing the selected
waveform with START/end/LOOP markers or segment/slice grids, plus an active
playhead. LEVEL and the native header remain in place. Wave data comes from
the core cache; drawing does no storage IO. A stationary waveform causes no
extra idle redraw. All four machines have eight parameters, so they need no
extended MAIN-to-AUDIO parameter traffic.

Every C source uses the shared MCF54415/O3 profile documented in
[SMZ4.md](../core-st/SMZ4.md). Host checks exercise formatting, dial travel,
pool bounds and the native PLAY graphic selection. Physical rendering, knob
feel and sound of this revision still require validation on the unit.

## 0.5: inactive REPITCH TUNE (2026-10-28)

The existing empty-layout ABI hides encoder A and its native page-action entry
on both REPITCH pages. The waveform page also omits its TUNE label. The eight
stored parameter positions, IDs, ranges/defaults and AUDIO sources are unchanged;
legacy TUNE data remains readable without migrating Sounds or projects. Existing
explicit parameter references are retained for compatibility; this is a SYN-page
UI change, not removal of the stored parameter or a modulation-format change.
ONE SHOT, WERP and SLICE keep their TUNE controls. No new core service or LFO3
change is required. Rebuild the sampler sources into the desired complete bank;
uploading a samplers-only bank would replace any other machines/modules in `/mods`.

## 0.6: four encoder steps per playback mode (2026-10-28)

PLAY on all four SP machines and WERP MODE now require four normalized encoder
steps per mode, on either SYN page and with the encoder pressed or released.
Small movements accumulate locally; batched movements count their steps without
acceleration. Reversing direction, changing view/track/page/control/value/lock
context, pressing/releasing the encoder or receiving a view key event clears
the partial movement. Range endpoints clamp without building movement debt.

The `SP PLAY INPUT` module uses the existing guarded ENC and post-native KEY
events and UI API `edit`, retaining native Sound, lock preview, trig/page lock
seeding and undo routing. It adds no core hook, audio callback, allocation or IO.
Stored mode values, defaults, layouts and DSP are unchanged, including 0.5's
blank REPITCH A. The host UI regression checks all five mode controls on both
pages, four-step thresholds, reversal, batches, limits, context reset and lock
seeding. ColdFire builds compare AUDIO byte for byte against 0.5. Physical knob
feel, key gestures and persistence still need confirmation on the instrument.

## 0.7: four steps for further discrete controls (2026-10-28)

The same threshold now covers WERP SEG/MODE/BARS, REPITCH BARS, and SLICE
SLCE/GRID, alongside PLAY on all four SP machines. The module is displayed as
`SP DISCRETE INPUT`; its SDK symbol and subscriptions stay the same.

Limits come from the machine's existing descriptor, without changing stored
values: SEG has three choices (1/32, 1/16, 1/8); MODE has four; BARS has four
(1, 2, 4, 8); SLCE includes NOTE and 1..64; GRID has five (4, 8, 16, 32, 64).
Each adjacent choice takes four normalized encoder steps in either direction.
Batched events can cover the complete SLCE range. Other controls, including
SLICE LEN, retain their native policy. Host regressions exercise all ten
selected machine/control pairs on both pages, pressed/released, full-range
stepping, bounds, context resets and native lock seeding. Bank 0.7 keeps the
0.6 descriptor contracts and layouts, with byte-identical AUDIO; physical validation is pending.

## 0.8: FUNC TUNE across -60..+24 (2026-10-28)

ONE SHOT, WERP and SLICE now snap across -60, -48, -36, -24, -12, 0, +12 and
+24 semitones with FUNC, on both SYN pages. Ordinary and pressed fine turning
keep the native TUNE encoder policy. REPITCH A stays empty.

In 0.8, the same sampler input module handles FUNC through native increment processing
and the core's `edit` service, preserving lock previews, trig/page lock seeding
and undo routing. It retains native floor-to-semitone behavior for off-grid Q8
values before choosing the strictly next/previous octave. Bounds remain -60..+24.

Those three TUNE descriptors borrow scalar cache alias `0x13` (without a fixed
FUNC quantizer), while encoder-only policy still borrows native `0x1f1`. This
prevents the native Sound/lock editor from reapplying its five-note -24..+24
list after our edit. Only these three cached aliases change; IDs, stored values,
ranges, defaults, page layouts and AUDIO remain unchanged. Native shared caches
and firmware hooks are untouched. The existing module symbol/subscriptions stay
the same, so no additional module or new core build is needed.

Checks include 129,030 host range vectors, both pages/pressed input/locks,
production cached-policy dispatch, linked instruction audits and byte-identical
AUDIO against 0.7. Narrow Unicorn fixtures run the stock list lookup (98 cases)
and both original Sound/lock relative-edit bodies with explicit context doubles
(48 cases, FUNC set), verifying no second fixed quantizer runs. These do not
constitute a full boot or physical encoder/undo/persistence test.

The FUNC increment processing above is superseded by the fixed travel in 0.10.

## 0.9: sample list while turning SAMP (2026-10-28)

Turning SAMP opens a seven-row list on the right, with pool position and cached
sample name, an inverted selected row and a scroll indicator for all 128 slots.
The first column of controls and native track/level rail remain visible, following
the supplied Digitakt-style reference. The header reads `Press NO to revert`.
Long names are clipped by the native bounded font renderer; unavailable positions
show `NO SAMPLE`. Both SYN pages and all four SP machines use the same browser.
On SYN2, the list temporarily replaces the waveform while keeping the native
first-column controls; the waveform returns on dismissal.

SAMP stepping itself stays native. NO restores the value at the start of that
browsing session; YES accepts it. Other keys/controls and an inactivity timeout
accept the current selection and dismiss the list. Partial sessions never cross
track, page, machine or Sound/lock edit context. Native edit/clear services restore
an existing lock or remove a newly created lock, respectively. During live
recording SAMP keeps its native edit behavior and does not open this cancellable
browser, since a single captured value cannot revert recorded event lanes.

`browser.inc` is part of the sampler UI and shares the existing
`sp_sampler_input_module`; there is no additional module or native view object.
The module now subscribes to guarded ENC, post-native KEY and pre-native KEY.
Machine idle/draw callbacks supply timeout and painting at the original view's
layer, below later native overlays. The timeout is 240 visible UI idle visits;
its real duration and key feel need physical confirmation. Names come only from
the loaded pool cache: painting allocates nothing and performs no sample IO.

The new host fixture covers four machines, two pages, every pool position,
selection/scroll bounds and name clipping, native left-area preservation, NO/YES
press/release, existing/new locks, dismissal, timeout, and the real file-owned
ENC/KEY integration. It is included in the common regression runner. Module
audits distinguish the legacy two-subscription profile from the browser's exact
three-subscription profile using pinned sources. Cross builds preserve all
descriptor contracts, stored values and layouts, with byte-identical AUDIO to
0.8. The local preview renders the production panel with a fixture background;
it is not a photo or a complete native UI/hardware validation.

## 0.10: slower discrete choices and FUNC octave jumps (2026-10-28)

Hardware feedback on 0.9 confirmed the sample list and hidden REPITCH TUNE,
but four steps per discrete choice still felt too sensitive. The octave list
was correct, but FUNC+TUNE also changed too readily.

All ten discrete machine/control pairs listed in 0.7 now require **16 raw
normalized encoder steps per adjacent choice**. FUNC+TUNE uses the same fixed
distance per octave in ONE SHOT, WERP and SLICE. Both use native event delta
extraction with multipliers 1/1; neither uses native acceleration, pressed
scaling or a one-jump-per-event rule. A batch counts its full distance, so
slow single steps and the same travel in larger events give the same result.
Ordinary/fine TUNE and sample selection keep their native behavior.

The shared accumulator resets on reversal, view/track/page/machine/parameter,
value/lock, pressed/FUNC changes and view key events. After an edit it records
the actual resulting value/lock; reaching an endpoint discards leftover travel.
Native Sound/lock/undo editing and off-grid octave rounding are retained.
No new module, core API, hook, DSP or stored-format change is required.

Stock routine `0x400f68d2` accumulates movement with parameter-dependent
thresholds and acceleration; it does not specify a fixed mechanical angle.
The new threshold is four times the 0.9 discrete threshold. **16 raw steps
must not be described as a measured quarter turn**: the mechanical distance
and preferred feel still need to be checked on the instrument. Host fixtures
cover the new thresholds, grouped/slow movement, direction/context changes,
locks and signed extremes, alongside the existing 129,030 octave range vectors.

## 0.11: native FUNC snap with an extended octave list (2026-10-28)

Further hardware feedback rejected the fixed-step FUNC snap in 0.10. TUNE now
uses the stock native increment (`0x400f68d2`) with its borrowed TUNE policy,
then the actual native FUNC-entry/repetition gate (`0x400f6ad4`, `0x400f6b02`).
The original view already owns periodic decay of that state. Entering FUNC
arms the gate just as the native SourcePageView does; every accepted snap
re-arms it, including a snap at a range endpoint. We use the native shared
FUNC-transition flag at the same point in the sequence as the original editor.
There is no custom travel threshold or repeated-octave loop for FUNC+TUNE.

The stock ordered-list lookup (`0x4007b97e`) chooses the next/previous value
from a private immutable list: -60, -48, -36, -24, -12, 0, +12, +24. Its input
uses the same floor-to-semitone Q8 conversion as native TUNE. A large accepted
increment selects one next/previous octave, as stock does; native cadence and
gate state decide when a further snap is accepted. The native five-value list
and shared parameter caches are not changed. The scalar cached alias `0x13`
still prevents a second stock -24..+24 quantizer during Sound/lock editing.

Ordinary/fine TUNE, sample selection and the 16-step discrete controls retain
their existing policies. This is an SMZ-only change, using existing guarded
events and native routines; no new core API/hook or stored-format change.

Host tests cover native-call ordering, entry/repetition gating, limits, locks
and all 129,030 octave vectors. `tests/test_st_sampler_native_snap.py` also
executes the linked target encoder and real stock increment, gate, periodic
decay and lookup in Unicorn against a separate reference state. Its UI/model,
clock, runtime policy object and edit service are explicit fixtures; this is
not a complete boot or a hardware validation. Physical knob feel remains to
be confirmed with the new bank.

## 0.12: allocate SLICE locks to placed trigs (2026-10-28)

On either SYN page of **SP SLICE**, press **YES** to open **ALLOCATE SLICE**.
Use **UP/DOWN** to select **CREATE LINEAR LOCKS** or **CREATE RANDOM LOCKS**,
then press **YES** to apply and **close the menu**. **NO** closes without
changing locks. YES reopens it, remembering the previous choice, so another
YES can generate a fresh random allocation. This close-after-apply behavior
is the user's explicit preference, overriding the supplied Digitakt excerpt.

Only placed steps in the active track's current length (up to 64) receive a
native **SLCE** p-lock. Both sound trigs and native trigless locks count as
placed steps. LINEAR starts at slice 1 on the first placed step, increments
over placed steps only, and wraps to 1 after GRID. RANDOM assigns each step
a fresh value in **1..GRID** (4/8/16/32/64); it never assigns NOTE (0).
The current base GRID value supplies the range. All other p-lock parameters,
empty steps, trig data, tracks and patterns are preserved. Existing SLCE
locks on the affected steps are replaced. The base Sound SLCE is not edited.

The menu declines machine selectors, held-trig/selected-step edit contexts,
foreign views and other machines. A track, pattern, page or machine change
dismisses it. Its YES/NO/UP/DOWN edges are consumed in the existing pre-KEY
subscription; encoders are consumed while the menu is open. A sample-browser
YES accepts the browser first and does not also open allocation. Other keys
close the menu and retain their normal native behavior.

Native per-step view/proxy get/set/clear functions operate on the original
pattern matrix; the reusable borrowed services are declared in SDK
`syntakt/pattern.h`. Every write is read back. On refusal, the affected SLCE
locks are restored to their old values or their previous absence, and a
native notification reports the failure. No custom lock persistence, undo
buffer, sequencer, firmware hook or additional module is introduced. Normal
native lock saving/copying/clearing applies; no separate allocation-undo action
is claimed. The new header adds no resident API or core rebuild requirement.

Host tests cover 5,120 linear length/grid/page/track combinations, random
range/repeated generation, existing/absent locks, write refusal and rollback,
empty patterns, key edges, context guards and menu drawing. A separate
ColdFire fixture runs the linked production menu, installed core metadata
adapters and the actual native trig predicates and lock get/set/clear paths
against synthetic native matrices. App/model ownership getters and event
queues are fixtures; this is not a complete boot or physical validation.
Source contracts/layouts and AUDIO remain unchanged; the full bank retains
SP, FM TONE, Recorder, LFO3, POLY and System info.

## 1.4.2: MAIN optimizations on the current 1.4 engine

Ports the MAIN-only work onto current main, keeping 1.4's AUDIO PCM runs,
stereo voice tail, lighter right chain and quiet-track release. Keeps the
full 32-bit fractional EMAC mix, four tracks per pass and the same saturation
order. The older integer scalar/ramp kernels are superseded by this mixer.

MAIN skips profiling in normal banks, rejects in-flight publications before
copying, walks active masks, uses MOVEM copies, and skips the fingerprint for
a current empty block. All eight native gain endpoints are retained even
when a track is mono. Without Chorus it can move its state, copies, resolver
and mix kernel into the existing conditional MAIN SRAM windows; otherwise it
uses DDR. See [the port and validation](../../docs/STEREO-MAIN-CURRENT.md).

## 1.4.3: fewer MAIN operations for sparse sends

Keeps 1.4.2 and all current-main AUDIO improvements. Partial groups use
one-, two- or three-track fractional EMAC loops; stable gains omit per-frame
increments. Parallel sample loads and a cached resolved mask reduce more
MAIN instructions. Full 32-bit gains, product order and group saturation
are unchanged. The larger 486-byte mixer still fits the same optional MAIN
SRAM window. AUDIO remains byte-identical to the deployed sampler 1.4 bank.

## 1.4.4: assembly expansion and fewer mixer branches

Keeps 1.4.3. MAIN expands active tracks' signed mantissas using a hand-written
eight-sample assembly loop with grouped stores, and the fractional EMAC
loops process two frames per iteration. The block layout is checked at
compile time. Exact results, EMAC state, inactive buffers and SRAM fallback
are checked in analog-emu. AUDIO and core remain unchanged. Both routines
fit the same conditional SRAM windows; see the port's validation notes.

## 1.4.5: fewer reloads preparing MAIN gains

Keeps 1.4.4, capturing the module-owned previous-gain pointer and primed flag
once per bus callback. No new cache or per-block comparison is added.
Complete-block instruction counts improve in the tested stable, modulated
gain and changing-mask cases. Assembly, SRAM layout, AUDIO and core remain
unchanged. See the validation notes for the measured scope and limits.

## 1.4.8: smaller MAIN callbacks when stereo is absent

Empty callbacks retain all four buses' gain history without entering the
large active EMAC workers' register/stack frames. MAIN/DIRECT share their
resolved mask. Active workers copy the eight-word gain row with two MOVEMs;
empty copies only borrow d0/d1. No extra per-track cache/check or SRAM claim.
Late/torn publications, first activation ramps, Chorus/fallback and AUDIO
stay unchanged. See [idle MAIN measurements](../../docs/IDLE-MAIN-PERFORMANCE.md).

## 1.4.9: commit MAIN gain history once per block

Delay/reverb no longer copy their gain rows separately. After MAIN/DIRECT
correction, commit all four native end-gain rows and first-block flags
together. The empty path's 104-byte assembly span fits exactly in the same
conditional SRAM window; the active worker inlines the MOVEM copy in its
existing saved frame. Bounds, Chorus/occupied-window refusal and integrity
fallback remain. No type/activity scan, extra per-track check or AUDIO change.
Exact transitions and complete-block budgets are checked against 1.4.8.
