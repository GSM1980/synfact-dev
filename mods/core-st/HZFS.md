# Long samples in the core (0.5)

HZFS v1 stores named long samples in the high eMMC zone. It is implemented
in `hzfs.c`, `high-storage.c` and `high-storage.s`, built with the ordinary
core manifest. It works without a machine bank. No filesystem code, catalogue
or sample bytes are added to SMZ4; that optional file carries code and metadata.

The code occupies the core's existing 64 KiB reserve. Temporary catalogue and
IO buffers use the native MAIN heap and are freed after each operation.
There is no AUDIO change for this storage feature. Core 0.6 supplies playback/pool assignment as a separate generic consumer;
see [SAMPLE-POOL.md](SAMPLE-POOL.md).

## Regions and bounds

| eMMC bytes, exclusive end | Owner |
|---|---|
| `00400000..02400000` | 64 native sample slots, 512 KiB each |
| `02400000..03400200` | `/mods` payload and its length record |
| `0f400000..10000000` | Native saved/temporary state |
| `10000000..30000000` | Native projects |
| `30000000..30080000` | HZFS catalogue A |
| `30080000..30100000` | HZFS catalogue B |
| `30100000..card end` | Contiguous long-sample extents |

All HZFS IO checks the actual card sector count. Only complete 512 KiB
windows are allocatable, and byte addressing is limited to the first 4 GiB.
A 1,864 MiB card has 1,095 MiB for sample extents after the two catalogues.
There is no partition table or FAT formatting operation.

At the application startup hook, before machine-bank and native project/sample
loading, the core opens the catalogues. If neither is valid, it scans both
**entire** catalogue windows. Only a zone consisting entirely of `00`/`FF`
is initialized. Unknown data, corruption, allocation failure and read failure
never authorize formatting. A single valid copy is enough to mount; conflicting
valid copies with the same sequence, or CRC-valid inconsistent extents, are errors.
Boot continues normally if storage initialization fails; `core_hzfs_status`
reports the result to other mods. It does not show a new boot dialog.
Core 2.10.0's factory erase blanks both entire catalogue windows on request,
leaving exactly the state a later core initializes as an empty library
([STORAGE.md](STORAGE.md), "Factory erase").

## Stock sample protection

The stock upload command converts audio to 48 kHz mono PCM16BE, then crops to
**240,000 frames / 5 seconds / 480,000 PCM bytes**. It rebuilds the 64-byte
SAMP header, native Data length and CRC **after** cropping. Longer samples
must use `put` instead of a stock slot.

An independent `ev_fs_write` guard rejects native stock-slot writes whose
body exceeds 480,064 bytes, or whose destination is not a slot boundary,
**before the native stream is created or sample sectors are written**.
The check covers every stock slot, including slot 64 at `02380000`.
Even a raw 512 KiB object is rejected there. No script option disables the
limit. This prevents a stock upload from spilling into `/mods` at `02400000`.

## Disk format

All integers are big endian. A block is a 512 KiB window; A/B use blocks
`600`/`601` and extents begin at block `602`. Each catalogue begins with:

| Offset | Field |
|---|---|
| `00` | `HZFS` |
| `04` | version 1 |
| `08` | sequence, starts at 1 |
| `0c` | number of entries |
| `10` | block bytes `80000` |
| `14` | first data block `602` |
| `18` | complete card windows |
| `1c` | next monotonically increasing file id |
| `20` | CRC32 with the CRC field zeroed |
| `24` | logical catalogue bytes, `140 + count*40` |
| `40..140` | 64 reserved association ids; retained on updates, cleared on deletion |
| `140..` | 64-byte entries |

An entry contains eight u32 words (`id`, first block, block count, logical
bytes, frames, body CRC32, creation time, flags), then a 32-byte UTF-8 name.
CRC uses `zlib.crc32(bytes, 0xffffffff) & 0xffffffff`, including sample bodies.
The catalogue supports up to 8,187 entries. Each file is a stock-layout
64-byte `SAMP` header followed by PCM16BE mono at 48 kHz; it has no stock
five-second duration limit. The native transport envelope is not stored.

A put allocates extents free in **both valid catalogues**, writes the sample,
reads it back, then writes and verifies the older/invalid catalogue with the
next sequence. Until publication the selected catalogue remains intact.
Deletion removes the entry and its reserved associations, then commits the
catalogue. PCM is left in place. An extent still referenced by the other
valid copy remains reserved until that copy is replaced by a later commit.

### Optional waveform records

When a loaded sample leaves at least two unused sectors at the end of its
allocated extent, the boot sender can keep a `WAV1` record there. It contains
the original SAMP CRC, file code, frame and channel counts, and the 96 min/max
pairs per channel. A record CRC guards the cache data. MAIN checks the whole
SAMP against the catalogue CRC before publishing the descriptor and peaks.

The record occupies only the last 1024 bytes of the extent, beyond the last
SAMP sector. It is written after a successful PCM load when the two sectors
are blank (`00`/`FF`) or already hold the `WAV1` marker. On a miss, an IO error,
or an extent with too little padding, MAIN can calculate the peaks from the
PCM it is already sending. File sizes, catalogue CRCs, extent allocation and
legacy readers are unaffected. File exports or compaction may drop the record,
which the boot sender can regenerate. Native stock sample slots only cache
peaks in RAM.

## Native Data transport and SDK

Raw high-zone windows use `/samples/(8185+k)`, for `600 <= k < 2000`.
The core computes and checks the address directly; it does not extend the
stock slot table or depend on integer overflow. A read returns at most one
window; a write may cover multiple windows but cannot leave the high zone
or pass the card boundary. Only native read/write permissions are enabled.
The extension does not add files to Elektron Transfer's native directory list.

The PC tools are in `elekloader/sdk/syntakt/`, alongside the machine and firmware
builders. Live commands require `python-rtmidi`; importing the tools opens no
ports. Close another application using the MIDI port before explicit transfers.

```sh
python -m elekloader.sdk.syntakt.long_samples ls
python -m elekloader.sdk.syntakt.long_samples put pad.wav --yes-write-device
python -m elekloader.sdk.syntakt.long_samples get pad --out pad-back.wav
python -m elekloader.sdk.syntakt.long_samples rm pad --yes-write-device
python -m elekloader.sdk.syntakt.long_samples fsck --deep
python -m elekloader.sdk.syntakt.long_samples stock hit.wav --slot 64 --yes-write-device
python -m elekloader.sdk.syntakt.long_samples put lead_wt1024.wav --yes-write-device   # a wavetable
python -m elekloader.sdk.syntakt.long_samples put serum.wav --wavetable --yes-write-device
```

`init --yes-write-device` is idempotent and has the same blank-zone restriction
as the core; it cannot force-format damaged or occupied metadata. `put` also
ensures an empty filesystem exists. Names must be 1..32 UTF-8 bytes; duplicate
names are rejected. `get` checks SAMP metadata and CRC before creating the WAV.
WAV conversion accepts PCM8/16/24/32, float32 and extensible WAV, and resamples
with Hermite interpolation. A two-channel WAV is stored stereo (below) unless
its channels are identical after conversion or `put --mono` is given; other
channel counts, and stock slots, are mixed to mono. Sources above 48 kHz should
be prepared with a proper anti-aliasing resampler before transfer.

The Data client checks destinations before DataWriteOpen, sends the native
12-byte footer in its own partial, checks acknowledgments and requires successful
DataWriteClose. It does not retry writes or publish a catalogue after a failed
transfer. Commands use only Data RPC `54..59`, including deletion via catalogue
updates. No firmware-upgrade or native project operations are exposed here.

## API and verification

`elekloader/sdk/include/syntakt/storage.h` exports open/close, enumeration,
ensure, streamed put/get and remove. Pass `&core_hzfs_native_io` on MAIN.
From core 2.18.0, put, remove and `core_hzfs_ensure_version` are built only
for the host tests (`CORE_HZFS_WRITER`); on the unit, Transfer, the SDK and
the Recorder write the library. Modules get `host->hz_open`, which refuses a
library with a version 3 copy (`ST_HZ_VERSION`), and from host API 30
`host->hz_open_units`, which opens every version.
Operations are task-only and must be serialized with Data RPC transfers.
The API stores bodies in bounded 4 KiB chunks; catalogues can temporarily take
about 1 MiB of heap plus validation/transaction scratch space.

Offline checks use the actual C on a native 32-bit host with explicit block-IO
doubles, and Python protocol fixtures. They cover CRC compatibility, long
file readback, first-use initialization, corruption, failure before publication,
two-copy allocation, deletion and stock slot/card bounds. These fixtures do
not execute ColdFire instructions or the native firmware stream. The builder
audits the generated instructions and verifies protected firmware sections.
Hardware transfer/boot behavior of this port remains to be confirmed.

## Recorder coordination (core 0.11.0)

The SMZ recorder borrows the existing validator, IO and CRC through UI API 5's
host table. It reserves extents against both validated catalogues, writes and
verifies PCM in bounded chunks, then publishes the older catalogue. Pool
application uses the core's existing AUDIO synchronization/rollback service.

Native high-zone descriptors now have a completion capture. Its callback is
a no-op, but its presence makes stock DataWriteClose enter the existing
FS-written event path. There is no additional close hook. Raw IDs use the shared
`ST_HZ_RAW_FIRST=8185` base, with the first high-zone ID at `8185+600h`.

The recorder's existing FS-write/FS-written subscriptions coordinate an atomic
save lease with native high-zone uploads. A save rejects a competing upload;
an active upload defers a save. An aborted upload remains conservatively busy
until a successful high-zone transfer completes or the device reboots. Lease
publication alone excludes interrupts; block IO, allocation and normalization
run with interrupts restored. Physical transfer/concurrency testing is pending.


## Folder catalogue v2 (core 0.13.0)

Core 0.13 reads both v1 and v2. Existing sample entries remain 64 bytes at
`140h`; audio extents, body CRCs, flags, file IDs and the reserved association
map retain their meanings. The project POOL record is unchanged. (Core 2.14's
version 2 record names files by the body CRC an entry keeps; the catalogue
format does not change. See [SAMPLE-POOL.md](SAMPLE-POOL.md#project-record).)

For v2 the version word is 2, header `28h` is folder count (0..1024) and
`2ch` is next monotonic folder ID. After the n sample entries come n big-endian
u32 folder memberships, then f 48-byte folder records: u32 id, u32 parent,
32 UTF-8 name bytes, eight zero reserved bytes. Root is 0; folder IDs are
1..32766. Logical length is `140h + 68*n + 48*f`, never beyond 512 KiB.
Maximum depth is 16. File names must be unique within their folder; folder
names within their parent. Cycles and missing memberships/parents are corrupt.
The maximum sample count now also depends on metadata size; conversion refuses
an overfull catalogue before the first write. Folder rows are never PCM files.

Transfer/SDK enable folders explicitly after the user confirms folder-capable
firmware is installed. Both validated metadata copies are saved to a new local
backup directory, then v2 is published/read back in both A/B windows. No PCM,
file ID or project is rewritten. On interruption the new firmware reads the
newest complete copy; repeat the explicit migration with a new backup path to
finish mirroring. Keep the new firmware installed throughout recovery. Old
firmware/tools cannot use the completed v2 library. This is not a formatting
operation and migration is never triggered by boot or a normal upload.

Recorder saves new takes at root and preserves all memberships/folders while
inserting a sample. Metadata mutations use the existing A/B commit protocol.
Compaction and full sample backups retain the folder tree and memberships.
Migration backups contain METADATA ONLY; retain full sample backups separately.

Core owns all parsers, checks, block IO and playback infrastructure. The optional
[Sample Manager SMZ](../sample-manager-st) owns the native browser UI and uses
host API 9 services; no new native code site is introduced. It shows folders
in the HZFS library; the project pool and machine SAMP values remain flat.


## Stereo samples (core 1.8)

Entry flag bit 0 (`ST_HZ_STEREO`, `long_samples.STEREO`) marks a two-channel
sample. Its body is the same 64-byte `SAMP` header, then PCM16BE interleaved
L, R. The `frames` field (entry `+16` and header `+8`) still counts 16-bit
samples, so it is even, and every size check (`bytes == 64 + 2 * frames`) is
unchanged; a stereo sample of n frames has `frames = 2n`. A reader that does
not know the flag sees a mono sample twice as long, and never reads past it.
A stereo flag on an odd count is read as mono; `fsck` reports it. Other flag
bits keep no meaning and are preserved.

## Wavetables (core 2.8)

Entry flag bit 1 (`ST_HZ_WAVETABLE`, `wavetable.WAVETABLE`) marks a mono
wavetable in the canonical layout of `elekloader/sdk/include/syntakt/wavetable.h`
([docs/SP-WAVETBL.md](../../docs/SP-WAVETBL.md), section 4): W waves
(1 to 64) at nine band-limited levels, level k holding waves of 2048 >> k
samples, the levels one after the other. A wave uses 4088 samples over all
levels, so `frames = W * 4088`; the body and every size check are a mono
sample's. The flag on any other count is read as plain mono, and `fsck`
reports it. Bits 0 and 1 together read as stereo, as before core 2.8. The
import tools create the folder `wavetables` for them; the core does not
depend on the folder. `ls` marks them `wt`.

`put` stores a wavetable when the file name ends in `_wt<size>` (`r` after
it: no interpolation) or with `--wavetable`, converting it as
`elekloader/sdk/syntakt/wavetable.py` says (the Tonverk's file rules), into
the root folder `wavetables` (created; folders must be enabled) unless
`--folder` names another. `get` of a wavetable writes its level 0 waves, 2048
samples each.

## Catalogue version 3: 4 KiB units and runs

Status: specification agreed 2026-12-21; the SDK and core 2.18.0 (with
Recorder 1.6.0 and Sample Manager 1.3.4) read and write it. Transfer does not
yet. Reasons and
estimates: [docs/HZFS-V3-STUDY.md](../../docs/HZFS-V3-STUDY.md). Version 1
and 2 give every file whole 512 KiB windows, so a 40 KB one-shot takes
512 KiB and a card holds at most 2,190 files. Version 3 allocates in 4 KiB
units, and a file may lie in up to 64 runs of contiguous units.

### Units

A unit is 4 KiB (8 sectors). Units are numbered from the start of the card:
unit `u` is LBA `8u`, byte address `u << 12`. The catalogue windows stay at
blocks `600`/`601` (units `30000..300ff`); data units are `30100` up to the
card's last complete unit (byte addressing stays limited to the first 4 GiB,
so at most `100000` units). A window of version 1/2 is exactly 128 units.

### Header

As version 2, with these differences:

| Offset | Field |
|---|---|
| `04` | version 3 |
| `10` | unit bytes `1000` |
| `14` | first data unit `30100` |
| `18` | card units (complete 4 KiB units, capped at `100000`) |
| `1c` | next file id, `1..7fff` (below) |
| `24` | logical bytes, `140 + 68*n + 48*f + 12*r` |
| `28` | folder count f (as version 2) |
| `2c` | next folder id (as version 2) |
| `30` | extra-run count r |
| `34..40` | zero |

### Entries, runs and space

Entries keep the version 2 layout (64 bytes at `140h`, then n folder
memberships, then f folder records). In an entry, `first` is the first unit
of the file's **first run** and `blocks` its length in units. After the
folder records come r 12-byte **extra runs**: u32 file id, u32 first unit,
u32 units, grouped by file in the order of the entries, each file's runs in
the order its data uses them; a file has at most 63 (64 runs in all).

A file's units, in run order, hold its body (SAMP header and PCM, as
version 2) from its first byte. Its unit total U must satisfy
`ceil(bytes / 4096) <= U <= ceil((bytes + 1024) / 4096)`. A writer always
allocates the upper value, so a new file keeps 1024 bytes for its waveform
record: the `WAV1` record lies in the **last 1024 bytes of the file's
units** (logical offset `4096*U - 1024`), only when `4096*U - bytes >= 1024`.
The record's rules are otherwise unchanged; it is a cache.

Checks, in addition to version 2's: every run has at least one unit and lies
in `[30100, card units)`; no two runs of any files overlap; extra runs name
existing files, each file at most 63, in the order above; U is within the
bounds above.

### File ids

Ids are `1..7ffe`; `7fff` is the pool's MISSING code and is never assigned.
While `next id < 7fff` a new file takes `next id` and the field grows. Once
it reaches `7fff` it stays there and a new file takes the lowest id used by
no file in **either** valid copy. Every id in use is below `next id` except
in that exhausted state. Pool records version 2 name files by body CRC and
do not depend on ids; a version 1 record may name a reused id, as after a
factory erase today.

### Writing

Unchanged in principle: the host (Transfer, the SDK) chooses units free in
**both** valid copies, writes the body and the zeroed record area, reads them
back, then commits the older copy with the next sequence. Allocation takes,
in order: the first hole that holds the whole file, else the largest holes
until the file fits; a file that would need more than 64 runs is refused
("compact high memory"). Raw access to units needs a new Data path family on
the core next to `/samples/(8185+k)`. The SDK uses `/hz4k/<unit>` (decimal,
no leading zero, `30100h <= unit < 100000h`, object id = the unit): a read
returns up to one window (512 KiB) from the unit's first byte, short at the
card end; a write starts at the unit and must end inside the card. Core
2.18.0 offers it (`mods/core-st/high-storage.c`). Recorder 1.6.0 takes one
run, the first free in both copies, extra runs included; with ids exhausted it
takes the lowest id neither copy uses.

The core reads a file through a map of its runs (`core_hzfs_map`: sector and
count pairs, ending in zero): the boot sender, live loads, the `WAV1` record
(the last two sectors of the units), the wavetable displays and the audition.

The SDK (`elekloader/sdk/syntakt/sample_catalog.py`, `long_samples.py`)
reads, checks, writes and migrates version 3; `tests/test_st_hzfs_v3.py`
covers it on an in-memory device. A blank zone is still created as
version 1, by the SDK and by the core, until Transfer writes version 3.

### Migration from version 1/2

Explicit, from Transfer or the SDK, after the user confirms a core that reads
version 3 is installed; never on boot or upload. No sample data moves:

1. Validate both copies (`fsck`) and save them, with their metadata, to a new
   local backup (a full sample backup is recommended). In the SDK:
   `long_samples units-enable --backup <absolute new folder> --confirm-firmware
   --yes-write-device` (`sample_catalog.enable_units`).
2. Build version 3: each entry's run becomes `first*128` with
   `U = min(blocks*128, ceil((bytes+1024)/4096))`; ids, CRCs, names, folders,
   memberships and the association map are kept; `next id` is kept (capped at
   `7fff`); sequence = the newer copy's + 1.
3. Publish into the older copy and read it back, then into the other.

The rest of every old window becomes free at once. A migrated file's old
`WAV1` record lies in that freed space: the boot sender rebuilds it in the
new place when those sectors are blank, or computes the peaks from the PCM.
An older core reads version 3 as corrupt, keeps the high zone unmounted and
never formats it (`core_hzfs_ensure`). Going back to version 2 needs a full
backup and restore.
