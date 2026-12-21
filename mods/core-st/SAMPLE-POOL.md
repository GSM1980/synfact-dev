# Project sample pool and Sample Manager (core 2.3)

The core owns the 128-position pool, its project record, storage, preview and
MAIN/AUDIO transport. From core 0.13.0 the optional sample-manager-st SMZ module
supplies the on-device browser UI through core services. Machine controls,
graphics and engines also live in the optional bank. The core still supplies
storage and pool playback when no machine file is installed.

The explicit Syntakt firmware builder compiles `audio-pool.c` into a 4 KiB
core service image and includes it through the existing AUDIO companion
capability module. Its bytes count toward the same 64 KiB resident reserve.
It is compiled from C during every build; no precompiled input is supplied.
The MAIN-only generic SDK build lacks the AUDIO service image and leaves
the pool transport disabled. Use the explicit builder for this feature:

```sh
python -m elekloader.sdk.syntakt --stock Syntakt_OS1.41.syx --eft /path/to/elektron-firmware-tool --system-info
```

Machine banks are compiled independently, without a firmware file:

```sh
python -m elekloader.sdk.syntakt.smz --preset samplers --out out/samplers.smz4
```

## Project record

The native project header's `f0..200` interval contains a 272-byte record.
It does not change the project size or the geometry of native sample slots.

| Offset relative to record | Field, big endian |
|---|---|
| `00` | `POOL` |
| `04` | u16 version 1 |
| `06` | u16 position count 128 |
| `08` | CRC32 of the 256 position bytes, seed `ffffffff` |
| `0c` | reserved, zero |
| `10..110` | 128 u16 references |

Reference 0 is empty; 1..64 identifies a native stock sample; `8000 | id`
identifies an HZFS file. HZFS ids 1..32767 are representable in this record.
The filesystem can contain larger ids, but those cannot be assigned here.

### Version 2: samples named by content (core 2.14)

An id says when a file was added, not what it holds: a sample deleted and
uploaded again gets a new id, and after a factory erase the ids start at 1
again, so an old project named whichever new sample took its id. Version 2
names library samples by content, in the same place and size:

| Offset relative to record | Field, big endian |
|---|---|
| `00` | `POOL` |
| `04` | u16 version 2, u16 count 64 |
| `08` | CRC32 of the 256 key bytes, seed `ffffffff` |
| `0c` | reserved, zero |
| `10..110` | 64 u32 keys for positions 65..128; 0 is empty |

Positions 1..64 are stock 1..64 and are not stored. A key is the body CRC32
(SAMP header and PCM) that the catalogue keeps for every file and checks at
every load. The header holds 16 bytes of the name, so a sample uploaded again
matches when it has the same name and the same conversion (a 48 kHz 16-bit
WAV always converts the same; resampling may differ between tools). Renaming
in the library does not change the key. Files with the same body are the same
sample.

- **Binding.** Whenever the core opens the library for the pool (boot, and every
  sync that names a file: project load, Sample Manager, Recorder), it binds each
  key to a file with that CRC. A position keeps the file it is bound to while
  that file still has the key; otherwise it takes the first. A key no file has
  is missing: the position stays empty and keeps its key, and a later sync
  finds the sample once it is uploaded again. A different file with the same
  CRC32 would be taken for it: about n / 2^32 for n files.
- **Modules see u16 codes**, as before (`core_pool_read`/`core_pool_write`,
  host API 11). A bound key reads as `8000 | id`; a missing one as
  `CORE_POOL_MISSING` (`ffff`), which Sample Manager shows as MISSING.
  Writing it back keeps the key; writing 0 empties the position. File id
  `7fff` is never assigned to a position.
- **Writing.** The core writes version 2 when the record can say everything:
  stock 1..64 in place and a key for every file in 65..128 (a position that
  keeps its file keeps its key; a new file's key is read from the library).
  Otherwise it writes version 1, as before: a stock sample in 65..128, a
  remapped 1..64, a library that cannot be read, a body CRC of 0.
- **Version 1** records still load by id. At boot and at every sync, one whose
  1..64 are stock and whose every file the library holds becomes version 2 in
  working RAM; saving the project keeps it. One with a missing file or a
  remapped 1..64 stays version 1. A version 1 project that already names the
  wrong sample after a factory erase cannot be told apart, and is converted
  with that sample.
- **Older cores** do not read version 2: they see stock 1..64 and an empty
  65..128, and their next save writes that. Going back to a core before 2.14
  loses the assignments of projects saved since.
- Project load copies a valid saved record as it is; the sync after it binds
  the keys. Snapshot, validation and save copy the 272 bytes unchanged.
An old project without a valid record maps positions 1..64 to stock samples
1..64 and leaves 65..128 empty. From core 0.8.3 the live NEW PROJECT command
also installs these defaults, replacing any valid record left by the previous
working project, then synchronizes AUDIO. The command calls `4001d16a`, whose
native body runs first with its original arguments and return value preserved.
The separate `40018ab0` cached-project constructor initializes only its own
record. Version 0.8.2 covered that constructor but missed live NEW PROJECT.
Successful native validation/conversion of a project without
a pool materializes this record; project load and boot also create it in working
RAM when absent. The user saves normally to retain it on disk.

Existing valid pool records retain their previous assignments, including empty
or remapped positions in 1..64; there is no relocation. (Core 2.14 converts a
version 1 record whose 1..64 are stock to version 2, above.)
Future additions always use 65..128 and removal never edits 1..64. Thus old
projects are preserved while newly initialized pools keep the stock identity map.
Native TwinShot keeps its original 64 stock sources independently of this pool:
sample +1 uses stock sample/slot 1 forward and -1 the same sample in reverse,
through +64/-64. Both native selectors use raw bytes 64..127 for forward
samples 1..64 and bytes 63..0 for reverse samples 1..64. Its update/render code
and stock descriptor table accesses are unchanged; long PCM never replaces them.

The core preserves the record across native snapshot, validation/conversion,
project load and project save. Before save it copies the current record into
the native cache through the pure cache lookup; it does not clear/reinitialize
the cache. A failed validation does not restore a record into a failed project.
After a successful project load the pool is read from that project's first
sector and synchronized to AUDIO. The user saves the project normally after
editing the pool. No autosave or backup is added.

## Boot and the native progress bar

1. The optional SMZ bank is validated and loaded silently before project loading.
2. Native project/state loading runs. From core 2.0.1 the core reads the 64
   stock SAMP headers and plans their native AUDIO offsets, without building
   the old aggregate PCM blob in MAIN. If a stock header read fails, the core
   retries it up to twice before leaving that slot empty for the session.
3. The core reads the project pool and HZFS catalogue, plans unique long-sample
   extents that fit in PCM RAM, and maps stock references to native AUDIO PCM.
4. The **same native sample sender and progress bar** cover stock PCM, the
   optional machine batch, long PCM and the core service pages. Both stock
   and long files stream from eMMC as the native sender requests each page.
5. Every long file's complete SAMP header/body CRC is verified. Its descriptor
   is published in the service's final pages only after successful readback.
   A missing, corrupt, unreadable or oversized sample has an empty descriptor.
6. AUDIO parses its native stock descriptors, verifies and installs the core
   service, then installs any valid machine bank before voice initialization.
   After the final sender memcpy into the FPGA mailbox, the task frees the
   shared 5120-byte MAIN page/read allocation, and from core 2.1.1 the bank
   file whose AUDIO section the machine pages came from. Pool metadata and
   waveform envelopes remain in MAIN without retaining a complete PCM copy.

Core 2.16: stock and long pages are served from a read-ahead window of up to
64 KiB of the same sample (one eMMC command per window, not per page; a failed
window read falls back to the page's own read, and the rest of the boot reads
page by page). The sender task prepares each page right after the kick for the
page before (`4008302e`), while AUDIO copies that one; its map call then takes
the prepared page. See [SAMPLE-BOOT-TRANSFER.md](../../docs/SAMPLE-BOOT-TRANSFER.md).

There is no separate boot progress dialog for long samples. The native page
count includes the additional pages, so the original bar measures the whole
transfer. An invalid/absent SMZ is skipped; stock and pool loading continue.
Samples do not need an SMZ to be loaded into the core pool.

Core 2.0.1 removes the native MAIN aggregate that overlapped the resident core
after about 84 seconds. All 64 five-second stock samples keep their original
AUDIO byte layout. Native AUDIO receives them at `4004f750`, unchanged between
1.41 and 1.42; the pool descriptors use this same CPU2 base. There is no
resident relocation, larger core reserve or native heap expansion. See
[the investigation, fix and emulator checks](../../docs/STOCK-SAMPLE-CORE-OVERLAP.md).

From core 2.2 the PCM region is **`44050f50..47feff50` on AUDIO**, 63.62 MiB
(66,711,552 bytes; 31.30 MiB at `42101750..4404f750` before). The 4 KiB below
it, at `4404ff50`, hold the generic service code and 128 PCM descriptors. Both
are above AUDIO's own page (`4404f750..4404ff50`: its variables and stock sample
table, which no page may overwrite) and end 64 KiB below the AUDIO stack's top
(`48000000`). [docs/AUDIO-MEMORY-MAP.md](../../docs/AUDIO-MEMORY-MAP.md) has
the whole map. Native stock PCM/descriptor regions remain independent. Files are deduplicated by
id within a loaded pool and are not silently cropped. A file must fit in
available contiguous PCM RAM; the disk filesystem itself has a larger capacity.

Pages use the native sample-store mapping (`4004f750 + index * 2048`, a 16-bit
index the native receiver does not bound). The service begins at wire index
`8001`, with PCM from `8003` to `ff40`. These map exactly to `4404ff50`,
`44050f50` and the end `47feff50`.
The service's metadata/code pages are sent last, after sample CRC validation.
No bootloader, bootstrap, updater, vector or native copy/clear routine changes.

## Sample Manager

`SAMPLE MANAGER`, with a waveform icon, appears in SOUND and SETTINGS.
Core 0.7 constructs an independently owned native three-pane list view, using
native focus, scrolling, fonts, checkbox rendering, encoder handling and close.
Its callback captures and complete vtables are owned by the core; borrowed
firmware function/string objects are not copied or modified.

- It opens on the eMMC library. The left pane switches `VIEW POOL` / `VIEW eMMC`.
- YES toggles rows for multiple selection. Left/right moves between the list
  and the side panes. UP/DOWN moves one row; FUNC+UP/DOWN moves eight.
- The right pane applies `ADD TO POOL` or `REMOVE FROM POOL` to the selection.
  Adding chooses the first free project position in **65..128** and avoids
  duplicates. If those 64 positions are full, it reports POOL FULL even when
  an existing legacy pool has empty positions in 1..64.
  Removing positions **1..64** is refused with STOCK SLOT(S) PROTECTED. Batch
  removal skips these positions and removes only selected positions 65..128.
- Hold FUNC+YES to audition the current sample; releasing YES stops audition.
  After a FUNC+YES audition of a sample, FUNC+UP/DOWN moves one row instead
  of eight while FUNC stays held, so DOWN, YES, DOWN, YES auditions one
  sample after another; pressing or releasing FUNC again restores eight
  (Sample Manager 1.2).
  A two-window ring streams PCM from the UI `ev_tick` subscription; the MAIN
  mix event consumes it. The manager's native idle method remains untouched.
  Preview has its own RAM and never replaces project/AUDIO sample descriptors.
  Core 2.17.2: the audition keeps the newer catalogue copy, validated, with the
  preview buffers until the manager closes, and uses it again while the first
  48 bytes of both copies (sequence, count, CRC, length) read as when they were
  validated: two 512-byte reads a press instead of opening the catalogue. Any
  commit changes them; nothing is kept unless both copies were valid.
  Core 2.18.0: the audition reads the sample through a map of its runs
  (`core_hzfs_map`), built when it starts and freed with the preview buffers,
  so a version 3 file in several runs plays like one in a single window.
- A library without usable entries contains an owned `NO SAMPLES` row, with
  logical sample count zero. Native list maintenance never sees an empty vector.
- NO uses native back/close. Save the project normally to retain assignments.
  Removing from the pool does not delete files; disk deletion remains in the SDK.

The manager and audition work without SMZ. It lists valid HZFS files in eMMC;
existing stock references remain visible and playable in the project pool.

Runtime loads show byte progress while the task streams PCM; no disk IO or
allocation happens in the audio interrupt. Insufficient space and transfer
failures are reported. The previous project record is restored on failure;
an uncertain receiver timeout quarantines further reuse until reboot.

Core 2.10.1: a runtime load treats a library sample the project names but
the library no longer holds, or no library at all, as boot does: that slot
stays empty, keeps its reference in the project and is tried again on the
next load. Before, such a slot failed every later load with `AUDIO ERROR`,
whatever was being added or removed; a factory erase of the library followed
by new uploads left projects in that state. A library that cannot be read
(an IO or catalogue error) still fails the load.

Core 2.3 dry-runs all requested allocations before sending any retire/load
command. Page padding, shared sample aliases and fragmentation use the same
first-fit rules as the transfer. Capacity rejection therefore transfers no
samples, including when a batch would fit its first file but fail later.
Sample-pool API 2's `memory` snapshot supplies actual loaded PCM spans and a
project budget for slots 65..128 only; shared extents count once, rounded to
2 KiB. Stock 1..64 never contributes to that budget. The total is the core
2.2 high-zone capacity, 66,711,552 bytes (63.62 MiB).

## Runtime protocol and public machine API

The fixed AUDIO directory at `40040f50` is `{454c5001, getter, 128, 0}`.
`st_machine_sample(slot)` from `syntakt/machines.h` returns a borrowed
`{frames, pcm16be_pointer}` descriptor, or null before installation. A zero
length denotes unavailable PCM. Engines check a latched descriptor on update
and before render, and stop if it is retired/replaced.

The task uses the existing `800..bff` FPGA window when it owns the pool-busy
flag. System info defers its read-only query during that time; extended control
banks at `c00..fff` remain separate. Messages have a sequence, command, checked
destination/length, payload sum and explicit status ACK. DATA is at most 992
bytes, sequential and validated before copying. BEGIN permits only unpublished
extents in pool PCM RAM; COMMIT publishes the descriptor only after the entire
extent arrives. RETIRE removes references before their memory can be reused.
Replayed sequences return the same ACK without replaying writes. Runtime
requests cannot write machine/core code, scheduler tables or native descriptors.

MAIN uses heap memory for the retained pool metadata, catalogues and UI state.
Boot PCM page/read scratch is a separate 5120-byte allocation, and from core
2.16 a 64 KiB read-ahead window, both freed by the
sender's task-only completion hook at `40083026`. Complete stock or long
samples are never retained in MAIN RAM. Allocation failure sends an empty
stock table without entering the old builder. A stock PCM read failure sends
silence for the failed span, increments the error counter and leaves its
waveform unavailable; no uninitialized read buffer is sent.
The 64 KiB reserve contains code/data, including the source-built service image.
The explicit builder prints resident bytes used and **bytes/KiB remaining**
and writes the layout into `verification.json` for every iteration.

## Verification scope

Native-host C fixtures exercise real source algorithms with explicit RAM/sector
buffers: project codec/migration, snapshot and validation retention, preservation
of stock PCM, boot page mapping and CRC failures, staged runtime publication,
duplicate ACKs, retirement, live-extent guards and PCM frame bounds. They do
not execute target instructions or firmware routines. Generated ColdFire code
is statically audited, SDK linking/lint run normally, and each packaged image
is re-read with protected sections/destinations verified. Emulator execution
and physical verification of the new three-pane UI remains pending. The previous
0.6.1 build's stock audio and SMZ upload/readback were confirmed on a device;
core 0.7 reports all four machines registered on a device, and the corrected
sample category was confirmed visible. Core 0.8 machine UI and playheads still
need physical validation.


From core 0.7.1 the core also queues the native sample bar's start and final
page. The unchanged stock sender reports every 128 pages, so a short batch
otherwise need not produce any intermediate update. These notifications use
the existing boot UI message queue; the App's interactive UI starts afterwards.

From 0.7.2 the same native queue also receives percentage changes for short
batches, not just start/end. Physical startup-screen responsiveness remains
unconfirmed: native sample preparation is still synchronous.

## Cached waveforms and AUDIO playheads (0.8)

The generic `st_machine_ui_api` lends a 96-bin min/max envelope for each selected
sample. The boot sender fills the envelope from each referenced stock sample's
existing PCM reads. HZFS files can reuse a saved envelope after the same PCM
CRC check used for playback. On a miss, the sender accumulates the HZFS peaks
from its existing PCM reads and saves them when the extent has room. Runtime
HZFS imports also populate the in-memory cache as they stream.

A visible waveform that has no cached envelope can request bounded UI-idle reads from eMMC.
Samplers and SP GRAIN request `ST_MACHINE_WAVE_IDLE_FRAMES` (16,384 frames).
The core reads at most 32 KiB of PCM per call and frees the sector-aligned
buffer before returning. At 48 kHz a five-second mono sample takes 15 calls
and a five-second stereo sample takes 30. Draw never reads storage. Until the
complete envelope is ready, the page shows LOADING WAVE. Cached envelopes require no
further IO. Stock and stereo HZFS samples use their published frame/channel
metadata; HZFS lazy scans also check the saved full SAMP CRC. Stock writes
mark the affected source unavailable for further lazy reads until reboot,
so a new disk file cannot be mistaken for PCM already in AUDIO. A previously
completed cache still describes that original AUDIO sample.
The stereo-capable cache is an owned native-heap allocation, approximately 98 KiB for 128
entries, outside the 64 KiB code reserve, allocated when first needed. Allocation failure leaves no waveform;
it does not prevent audio playback.

Machines can publish a bounded playhead snapshot through the core AUDIO API:
the record `{454c4301, function}` at the pool service's +32 (`4404ff70` from
core 2.2). `st_machine_cursor_publish` (machines.h) finds it through the ABI
directory's channel table (service + `b80`, checked against `{454c4801, table}`
at +40). Until samplers 1.6.2 it looked at `42100770`, the service's place
before core 2.2, so from core 2.2.0 to 2.6.x no playhead reached MAIN. EPS command 6 reads sixteen
`{PCM pointer, frames, position, active}` records (eight before core 2.8;
record 8 + t is track t's second), with sequence/checksum and ACK. Core 2.11:
the same answer carries, after the 64 cursor words, each digital track's
display marks, `{PCM pointer, frames, 16 marks of 16 bits}` (80 words in
`WIN[72..151]`; one checksum over all 144), published on AUDIO through the
record `{454c4d01, function}` at the pool service's +48
(`st_machine_marks_publish`, machines.h) and lent by UI API 10's
`marks(track, slot)` under the same PCM identity check as a cursor.
UI polling never waits. A core ownership flag arbitrates the shared window with
System info and sample transfers. The core lends a cursor only if its PCM
identity and frame count match the selected project slot. No machine-specific
graphics or storage reads occur in this service.


## UI ownership from core 0.13.0

The project record, playback, HZFS, CRC, IO, rollback and preview audio remain
core services. The Sample Manager's native views/menu/navigation have moved to
`mods/sample-manager-st`, an optional SMZ module using host API 11. Include it
in complete banks to expose the menu. A missing/failed optional bank leaves
pool playback available; it does not install the browser. No callback from a
rejected module survives `core_machine_input_reset`.

Folder navigation changes the displayed HZFS library subset only. It never
renumbers POOL positions or references. Choose a [folder] with YES and `..` to
return; select samples and ADD TO POOL as before. FUNC+YES calls the core-owned
preview service. Stock 1–64 remains separate/protected.


## Stereo samples (core 1.8)

An HZFS entry with `ST_HZ_STEREO` (HZFS.md) loads like any long sample: its
whole body is planned, streamed, CRC-checked and copied to AUDIO as before.
What changes is the descriptor:

- On AUDIO a slot's `{frames, pcm}` counts frame **pairs** for a stereo
  sample, and the channel table (one byte per slot, 1 or 2) says 2. The
  table is at service + `0xb80` (`44050ad0` from core 2.2); the core writes its
  address into the AUDIO ABI directory's fourth word (`40040f5c`) once the
  service is installed, and machines read it with
  `st_machine_sample_channels(slot)` (machines.h), never at a fixed address.
  The service header still has `{454c4801, table}` at +40. A machine that
  ignores the count plays the first half of the data as mono.
- COMMIT (3) and ALIAS (5) carry the channel count in bit 8 of the slot.
  COMMIT checks the extent against `2 * channels * frames`; ALIAS of a stereo
  extent must name stereo, and stock PCM is mono only. Overlap checks use each
  slot's real span. RETIRE (4) resets the slot to mono.
- At boot the channel table is in the service image MAIN builds, next to the
  descriptor table.
- The waveform cache counts frame pairs, so a sampler's playhead still
  matches it; `lo`/`hi` hold L's peaks and, from UI API 8, `lo_r`/`hi_r` R's,
  with `channels` 2. UI API 8 also adds `sample_channels(slot)` for lists.
- FUNC+YES audition plays a stereo sample in stereo on the preview bus.

## Wavetables (core 2.8)

An HZFS entry with `ST_HZ_WAVETABLE` and a canonical count (HZFS.md,
"Wavetables") loads like a mono long sample: the same plan, stream, CRC and
budget. Its slot's kind byte in the channel table is `0x81`
(`ST_POOL_KIND_WAVETABLE`, wavetable.h) instead of 1, on MAIN and in the boot
image and AUDIO table, so every reader that tests `== 2` still sees mono.

- COMMIT (3) and ALIAS (5) carry the kind in bit 9 of the slot; bits 8 and 9
  together are refused. ALIAS must name the kind of the slot it shares, so a
  wavetable's PCM is never published as a plain sample or the reverse.
  RETIRE (4) resets the slot to 1.
- Machines read the waves with `st_machine_sample_wavetable(slot)`
  (machines.h): 1 to 64, or 0 for any other slot or an older core. MAIN has
  `core_pool_sample_wavetable(slot)`.
- The waveform cache and FUNC+YES audition treat it as a mono sample (all
  levels, one after the other).

Fixed in core 1.8 (present since the cache was added in 0.8): when the cache
needed an entry it took one whose sample no slot had published yet. At boot no
long sample is published until the whole load ends, so each long sample
loaded at boot took the previous one's entry, and only the last kept a
waveform; the others showed NO SAMPLE on the samplers' page 2 until reloaded.
The cache now takes a free entry first, then one whose code no pool slot
names (`core_pool_code_used`), loaded or not.
