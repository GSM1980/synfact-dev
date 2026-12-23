# System info for Syntakt OS 1.41

Desktop OS 1.42 release: **1.3.1** (core 2.15 for all of it): A and APK
always measure ([below](#131-a-always-measures)). 1.3.0 (core 2.12): one line,
MAIN's worst interrupt, no RAM. Previous: 1.1.2, based on remote main `f48f3ab`.
Use core 2.2 or later and the matching bank (SMZ4 contract `0x53594606`).

Current desktop target: **Syntakt OS 1.42 / core 2.0**. Rebuild this mod in a
new bank; older hardware measurements below refer to the previous OS. See
[the port notes](../../docs/OS142-PORT.md).

Adds an info icon and `SYSTEM INFO: OFF/ON` to SETTINGS. Press YES on the
row to toggle. OFF is the power-on default; the setting is temporary.
The header shows one line, always the same (1.3.0; it no longer alternates
with a RAM page):

```
Mxx% MPKxx% / Axx% APKxx%
```

M and A are the MAIN and AUDIO load, MPK and APK the worst interrupt of each
since the last reading. It fits in the title area in a 3x5 font, with
2-pixel spaces: the widest line, `M100% MPK999% / A100% APK999%`, ends at the
screen's last column. Values update about once per second; `--%` means
unavailable, warming up, or rejected by the collector's checks (MPK reads
`--%` on a core before 2.12). A and APK hold their last reading for six
windows without a new AUDIO reply before they read `--%`. The left
track/level area is retained.

## 1.3.1: A always measures

Until 1.3.0, A and APK read `--%` for at least two windows whenever one
window got no AUDIO reply, and they read low while the SP and SP GRAIN
waveform pages were open. The causes:

- The sample cursors of those pages (query 6) and System info share one
  mailbox. While the cursors' query was there, System info waited, and its
  reading window could pass with no reply.
- A reading was the difference between the last reply of a window and the
  last reply of the window before. One window without a reply invalidated
  the next one too.
- AUDIO timed a block only while System info's query was in the mailbox:
  blocks under the cursors' query were not counted, but their time was.

What changed:

- **AUDIO meter (core 2.15):** a valid query arms the timing for 16,384 blocks
  (about 11 s), so every block is timed while a cursor query or a PCM write
  holds the mailbox. Reply word 46, which was always 1, is now the arming
  epoch: it changes when timing starts again after a lapse.
- **The mailbox's turn (core 2.15):** when System info finds the cursors'
  query there, it sets bit 8 of the owner word (`CORE_POOL_QUERY_WAITING`,
  sample-pool.h); the cursors then post no new query until System info has
  posted its own. Both turns alternate.
- **System info 1.3.1:** every reply adds its blocks, busy and elapsed ticks
  and its longest block to the window, so one reply per window is enough,
  and APK is the longest of all of them. Replies are differenced only within
  one epoch. A window without a reply keeps the last reading (six windows at
  most).

**1.3.2.** Only a sampler page in view collects its own cursor query. Leaving
the page between the query and its reply left the mailbox taken, and A and
APK read `--%` until a sampler page opened again. System info now calls the
core's cursor tick after waiting 12 ticks. With bit 8 set, that tick takes the
reply (or gives the query up after 8 ticks) and posts no new one. The core
does not change.

With an older core System info 1.3.1 still works: its replies all carry
epoch 1, the cursors ignore bit 8, and the readings hold as above.

## Current placement (core 0.12)

The standard combined build now uses [system-info-smz-st](../system-info-smz-st)
for this same UI/collector implementation. The core retains clock accounting;
`--system-info` builds the AUDIO meter. Include the SMZ module with the bank.
This frees resident space for generic POLY services. The resident variant below
is retained for older/smaller configurations and must still fit the linker's
64 KiB budget. The current full POLY core uses its SMZ placement; do not enable
both variants together.

## Legacy resident build

The MAIN mod uses the normal SDK, subscriptions and linker. Requires
`core-st`. The complete SDK build composes the AUDIO meter in
`mods/core-st/audio-meter.s` with the machine services, then requests that exact image
from the profile-bounded secondary section API. This explicit step is
needed because the ordinary patch CLI still changes MAIN alone.

From the repository root, with the profile's ColdFire toolchain on PATH:

```sh
python -m elekloader.sdk.syntakt --system-info --mod mods/system-info-st --stock Syntakt_OS1.41.syx --eft /path/to/elektron-firmware-tool
```

`ELEKLOADER_CROSS` selects the compiler prefix, as for the normal SDK.
The compact compressor is an explicit local dependency; the build downloads
nothing and sends nothing to a device. Outputs are ignored:

- `mods/core-st/out/core-0.4.elemod`
- `mods/system-info-st/out/system-info-st-0.1.elemod`
- `out/core-st-machines/Syntakt_OS1.41_Elekloader_Core0.4_SystemInfo_EXPERIMENTAL.syx`
- `out/core-st-machines/verification.json` and `packaging.log`

Building the MAIN `.elemod` alone is supported, but AUDIO readings stay
unavailable without its companion. The generic GUI/CLI does not install it.

## Measurement contract

MAIN accounting identifies the two parked idle tasks and attributes the audio
interrupt separately. The telemetry layer adds no machines or project fields.

| Reading | Meaning |
|---|---|
| M | 100% minus parked idle time; time in the MAIN audio interrupt during idle counts as busy. Other interrupts are not separately attributed. |
| A | Time in AUDIO's instrumented block interrupt divided by elapsed AUDIO timer ticks; work outside that path is excluded. |
| APK | 1.2.0 (core 2.11): the longest AUDIO block interrupt since the last reading, as a share of one block period (the elapsed AUDIO timer ticks over the blocks in between). A is a mean over hundreds of blocks; a single block above 100 here was late, which is heard as a break even when A reads well under 100. Shown up to 999. |
| MPK | 1.3.0 (core 2.12, host API 24 `clock_peak`): the same for MAIN. The core times every MAIN audio interrupt (`core_render_in` to the end of `core_render_out`, the `ev_render_in`/`ev_render_out` handlers and the stock interrupt between them, with any higher interrupt that cuts in) and keeps the longest and the count; MPK is the longest over one interrupt period (elapsed MAIN timer ticks over the interrupts in between). MAIN's audio interrupt is most of MAIN's load, so above 100 MAIN was late for a block even if M reads lower. Shown up to 999. |

1.3.0 removes the RAM readings (and the buddy-heap walk behind RAM M): they
showed committed reservations, high and nearly constant, not what a project
uses.

MAIN sends only read-only CMD4 queries via the post-boot FPGA page window
(`MAIN 10000800`, `AUDIO 00000800`). Each query clears the extension, commits
the sequence last and has a bounded timeout. AUDIO validates the magic,
command, zero destination/length and checksum, publishes a generation-tagged
snapshot and acknowledges it. It implements no DATA, POKE or RETIRE command.
There is no wait loop in the UI thread. OFF stops queries/publication.

Core 2.15: each valid query arms the timing for 16,384 blocks; the reply's
word 46 is the arming epoch (see 1.3.1 above).

On the first enabled query, AUDIO enables only the DTIM0 counter clock:
native mode `00c1` becomes `00c3`; capture/IRQ settings, timer period and
vectors are preserved. Unexpected modes invalidate the reading. OFF does
not rewrite the timer configuration.

## Placement and integrity

MAIN core and mod share the linker's 64 KiB reserve at `46000000`.
AUDIO code and state use the bounded application reserve
`40040860..40041050`. The SDK composes meter and machine services into one
image; they never overwrite each other. MAIN and AUDIO are separate CPUs.
Stock hashes, preimages, lengths and the exact permitted ranges are checked.
Runtime timing, mailbox behavior and physical ownership need hardware QA.

The final reader checks MAIN decompression, a minimum 4096-byte in-place
margin, the conservative stock-size container budget, both expected images,
framing/checksums, unchanged header/version, and every untouched stored section.
Bootstrap (2), updater (4), boot stub (6), sections 1/5/8 and their destinations
remain byte-identical. No startup copy/clear routine is patched.

Validation here is build/link, static instruction decoding and container
verification. No emulator or device run is performed; timing, physical mailbox
operation and interaction with the native UI require hardware confirmation.

## Credits and licences

GPL-2.0-or-later (repository LICENSE). Source-level provenance and notices are
retained in the implementation files.
The accounting was inspired by irpina/digihealth, reference commit
`b2c3cf16eaaf0ed638214858a487c955b5efd5cc`.

The 9x9 info icon is a hand-rasterized adaptation of Google
Material Symbols “info” (outlined), Apache-2.0; see `LICENSE-icon.txt`.
This port removes the additional FM/version pages, replaces the native
text renderer with a compact font, uses elekloader subscriptions, and reduces
the AUDIO bridge to a read-only meter. Firmware-derived outputs are not source
files and must never be committed.
