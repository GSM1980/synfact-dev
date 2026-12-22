# Audio Recorder for Syntakt (1.6)

Recorder **1.6.1**: TRIG, SYN, FLTR, AMP and LFO do nothing while the Recorder,
its naming editor or its track popup is shown. They reached the OS underneath,
so a double tap on SYN opened the machine selector on top of the Recorder.

Recorder **1.6.0**, core **2.18.0 / host API 30**: saves into an HZFS version 3
library (4 KiB units, [HZFS.md](../core-st/HZFS.md)). A take gets one run of
`ceil((bytes + 1024) / 4096)` units, the first that is free in both catalogue
copies, extra runs included; with ids exhausted (next id `7fff`) it takes the
lowest id neither copy uses. Version 1 and 2 libraries are saved as before.
With a core before 2.18.0 it behaves as 1.5.

Desktop OS 1.42 release: **1.4.1**, based on remote main `f48f3ab`.
Use core 2.2 or later and the matching bank (SMZ4 contract `0x53594606`).

Version 1.2 consolidates the MAIN idle callback work tested as development
1.1.1. See [the release mapping](../../docs/MAIN-OPTIMIZATION-RELEASE.md).

Recorder **1.4.2**, core **2.9 / host API 20**: SRC, RLEN, THR, MON, POST FX
and STEREO are global preferences saved through the core's redundant,
verified records. They survive restart without saving the project or
loading any other optional module. Invalid/absent preferences keep the
existing defaults. An unsaved recording/trim buffer remains a working take;
use SAVE to keep its audio file.

Recorder **1.4.3**: FX TRK source, slower knobs (both below), and the take
no longer comes from the native heap. Its
5,760,000 bytes (60 s mono, 30 s stereo) live in a fixed window of MAIN DDR,
`45850000..45dce400`, in the stock sample blob the core no longer builds
(`<syntakt/high-ram.h>`). The heap's buddy allocator rounded the take up to
a whole free 8 MiB half of its 16 MiB. With a full bank no half was free, so
the recorder showed NO MEMORY and did not record, whatever the total free
memory. It also returns those 8 MiB to the heap. Same controls, file format
and core (2.9).

Current desktop target: **Syntakt OS 1.42 / core 2.9**. Rebuild this mod in a
new bank; older hardware measurements below refer to the previous OS. See
[the port notes](../../docs/OS142-PORT.md).

Source port of Synfact's recorder, UI, trim, save job, optimized capture and
normalizer. Requires Syntakt OS 1.41 and **core 1.9.0 / host API 15** with its
AUDIO companion. The recorder is an optional MAIN module inside the same SMZ4
bank as FM TONE and the four SP machines. It does not require a donor SYX.

After STOP or a step-length stop, a closed take requests the core's reduced
MAIN mode while the sequencer is stopped. Capture, mix/FX sends, delay/reverb,
modulation/LFO bodies and render-in observers are omitted; native DMA, CPU2
control frames, sample-pool transfers and the final output stage continue.
FUNC+YES auditions the normalized selection in mono/stereo. PLAY press,
repeat and release are consumed throughout the post-take recorder session,
including naming and assignment. Closing/covering the recorder with an
unrelated view, or clearing the take, restores normal processing next block.
Naming and assignment retain reduced mode. Reopening a retained take stops
transport and requests reduced mode again, preserving PCM and trim. The UI
also stops transport after capture ends with YES or an external START arrives
while editing a completed take. The core falls back to normal audio whenever
transport is actually running, until the UI has issued STOP. FUNC+NO discards
the take and restores full processing while staying in the recorder.
STOP while capturing a take explicitly calls native transport STOP from the UI event,
independently of whether its configured length was reached, and consumes both
edges/repeats. This enters reduced audio before normalization without relying
on STOP propagating through the opaque recorder view.

This first experimental version freezes FX delay-line state while bypassed;
existing FX tails can resume after leaving. USB per-track transport and AUDIO
synthesis are retained. Only MAIN's music mix is replaced; no timer, DMA,
mailbox, or instrument connection is disabled. Physical sound, save speed and
CPU reduction need comparison on the instrument.

Recorder **1.5.0** adds **DELAY**, **REVERB** and **CHORUS** after FX TRK.
They record the effect's wet output before the return volume and routing,
with mono taking (L+R)/2 and STEREO keeping both sides. POST FX shows
`--` for these sources and keeps its prior setting for other sources.
MON is available for external inputs. CHORUS appears only when a compatible
Chorus (1.3.7 or later) is active in the same bank. If the saved source is
CHORUS and the bank has no compatible Chorus, the Recorder opens on MAIN L+R.

## Controls

Double-tap **SOUND** within 350 ms. The first press keeps its native action;
the recorder opens on the second release, after the native release processing.

| Control | Action |
|---|---|
| A before recording | Toggle STEREO |
| B before recording | Toggle POST FX |
| E / F / G / H | Recording length / threshold / source / input monitor |
| YES on an empty take | Arm threshold recording |
| FUNC+YES on an empty take | Start immediately |
| YES while recording | Stop, then normalize |
| FUNC+YES with a take | Audition |
| A / C with an editable take | Trim start / end |
| B / D with an editable take | Zoom and loupe |
| YES with a take | Confirm trim; YES again opens native naming and optional track assignment |
| NO after confirming trim | Undo trim |
| FUNC+NO before confirming trim | Discard take |
| NO outside confirmed trim | Close; the take remains in RAM |

Knobs (1.4.3) count encoder travel instead of moving a value per raw step:
16 raw steps per choice for RLEN, SRC, MON, POST FX, STEREO and the trim
zoom (B/D), as the SP machines' discrete controls; 4 per THR unit and per
trim pixel (A/C). Turning back, turning another knob or pressing any key drops
the partial travel. The raw delta has no acceleration: a fast turn moves at
most eight values per event. The distances are a first choice to be checked
on the instrument.

Capture is PCM16 at 48 kHz: mono up to 60 seconds, or STEREO up to 30 seconds
in the same buffer (interleaved L, R). Mono sources are IN L/R/L+R, MAIN
L/R/L+R, TRK 1..12 and FX TRK. STEREO offers IN LR, MAIN LR, TRK 1..12 and
FX TRK (the single
sides are hidden; switching to STEREO turns a single side into its pair). A
track in STEREO is recorded as heard: each side with the mixer's level x pan
gains of every block (so an LFO on PAN is recorded), a stereo sampler track
with its own R (L + D from the samplers' STEREO module, core 1.8), an analog
track with its ADC-bus gains; POST FX adds each side's own delay and reverb
returns. The threshold takes the louder side; normalization uses one gain for
both sides; the editor, its loupe and the trimmed overview draw L above R;
audition and the input monitor play each side on its own side. A stereo take
is saved interleaved with the HZFS stereo flag (core 1.8), so the pool and the
samplers play it in stereo. FX TRK (1.4.3, after TRK12) records the FX
track's analog output as its ADC pair returns it to MAIN (`80003c50` L,
`80003cd0` R; docs/MACHINE-REFERENCE.md): mono takes (L+R)/2, STEREO each side.
It is what the FX block puts out: the tracks routed to it, through its analog
DRIVE and filter (whether before or after its AMP VCA is not recorded; COMP's
detector reads the same pair). POST FX
adds the delay and reverb returns as for IN. Monitor affects external inputs
only (never MAIN, TRK or FX TRK). PLAY/STOP
continue through the native transport; a take that fills its set number of
steps, or ending capture with YES, stops a playing sequencer (native STOP
`4008c288`) before normalizing.
Audition and monitor use the core's preview bus `8000dfd0`, outside the FX
track (`<syntakt/mix.h>`). Saving uses a native 16-character name;
NO in track selection skips assignment and still saves the sample.

The nondestructive selection is written to HZFS with explicit PCM16 big-endian
serialization and readback verification. Project-pool placement starts at the
first free slot **65..128**; stock positions 1..64 stay intact. Optional digital
track assignment selects SP ONE (66), then its SAMP parameter `23ch` through
the native Sound setter. A full/busy pool does not delete the saved HZFS file.

## Existing events and core services

Seven subscriptions use the current collections: raw `ev_key`, raw `ev_enc`,
`ev_tick`, contextual `ev_draw`, `ev_main_mix`, `ev_fs_write`, `ev_fs_written`.
There are **no new firmware sites or event collections**. The owned native
view keeps its stock key/encoder/idle methods. The shared complete-view adapter emits into
the existing DRAW collection below naming/track modals; its stock draw method
is retained.

UI API 5 introduced a borrowed, versioned host table for the core's HZFS validator,
block IO, CRC, pool synchronization, preview stop and contextual event dispatch.
The module rejects older services before activation. Native high-zone file
descriptors now carry a completion capture, allowing the existing FS-written
event to report normal upload completion without an additional hook.

A short atomic lease serializes recording saves with native high-zone uploads.
No filesystem IO, allocation, normalization or UI operation runs inside an audio
IRQ or the lease's interrupt exclusion. An interrupted upload conservatively
keeps saving busy until a successful high-zone transfer completes (or reboot).
This avoids publishing a competing catalogue while a native transfer is unresolved.

## Speed profile and source provenance

Target compilation uses **`-O3 -mcpu=54415 -mtune=cfv4`** and the existing bounded
loop-peel policy, without relaxed math or FPU instructions. Capture retains the
optimized full 32-frame path, partial-tail behavior, 60 Hz empty-state metering
and inactive-state skips. The source normalizer retains ColdFire MULS.L/SWAP,
exact -1 dBFS fixed-point scaling and combined waveform-envelope updates.

MAIN LR stereo RECORDING now converts directly to PCM in an unrolled assembly
loop, collecting PCM/meter peaks in the same pass. Return correction uses
integer EMAC products with the original per-product rounding and saves/restores
the complete physical accumulator state it touches. Known-zero correction
banks skip redundant clears and arithmetic. ARMED, partial tails and unprimed
blocks retain the general path. No audio frames are decimated or deferred.
See [capture measurements](../../docs/RECORDER-CAPTURE-CPU.md) for the real-bank
differential, instruction counts and the limits of these measurements.

Normalization runs in 3,072-frame quotas, at most 32 per UI tick. Save writes
and verification use bounded 4 KiB steps. Each job checks the audio clock
between steps against a soft 4 ms budget; a native storage call is not a hard
real-time deadline. Dirty recording paints are capped at 15 Hz. Closing the
view cancels an unfinished save, releases scratch/lease state and retains the
take; closed views do no background normalization work.

[provenance.json](provenance.json) pins the five authored Synfact source files.
`tools/adapt_synfact_recorder.py --synfact PATH` is an explicit maintenance
import, never part of normal builds. The port retains the source UI/draw/trim
and optimized capture/normalization arithmetic. PRE/POST follows that reference:
shared delay/reverb returns can include other tracks and tails; it does not
fully model the analog chain or an active chorus path. Physical routing, sound,
CPU load and native modal behavior still need device verification.

## Build and delivery

Build the core with the existing offline builder and combine all optional mods:

```sh
python -m elekloader.sdk.syntakt --stock Syntakt_OS1.41.syx --eft /path/to/elektron-firmware-tool --system-info --out out/recorder-core
python -m elekloader.sdk.syntakt.smz mods/samplers-st mods/fm-tone-st --module mods/recorder-st --module mods/poly-st --module mods/system-info-smz-st --out out/recorder-core/synfact-machines.smz4
```

The local candidate is `out/core-st-0.12.1-ui-ratio-fixes/`. Install its
matching core SYX and combined bank; installing an SMZ alone does not upgrade
the resident core. The explicit bank transfer command is:

```sh
python -m elekloader.sdk.syntakt.mods put out/core-st-0.12.1-ui-ratio-fixes/synfact-machines.smz4 --yes-write-device
```

The CLI checks readback; restart to activate the bank. No device transfer is
performed by a build or test.

## Validation

Version 1.1.1 keeps disabled-view clock/phase maintenance in the small audio
callback, avoiding the capture worker's saved register frame. It enters the
audition worker only for a nonzero playback length; closing the view still
allows audition. Capture, input monitoring and normalization are unchanged.
The linked differential in `tests/test_st_idle_audio_paths_emu.py` checks 142
transitions against the preceding bank, including wraparound, audition while
closed and synchronous view closure. Instruction counts are not hardware CPU
percentages; see [the MAIN measurements](../../docs/IDLE-MAIN-PERFORMANCE.md).

`tests/test_st_recorder.c` executes the production C with explicit native UI/IO
doubles and the real core HZFS/CRC code on a 32-bit host. It covers double-tap
edges/wrap, focus, raw encoders, trim/zoom, 72 capture comparisons, 56 exact
normalization cases, a full 60-second take, PCM readback/CRC, slot 65 assignment,
pool/AUDIO failures, competing transfers and closing during save.

`tests/test_st_recorder.py BUILD_DIR --synfact PATH` checks source provenance,
linked event/host ABI, target flags, IRQ helper instructions and retained donor
draw/trim/fallback arithmetic. `tests/test_st_recorder_capture_cfbench.py`
executes the old/new linked callbacks and new assembly kernels in analog-emu,
comparing exact PCM, peaks, correction banks and physical EMAC state. The
complete regression runner also checks FM,
SP, project pools, Sample Manager, native hook replays, instruction legality,
unit tests and lint. Final 0.12.0 AUDIO remains byte-identical to 0.11.0. These checks
do not execute ColdFire or replace physical tests on the Syntakt.
