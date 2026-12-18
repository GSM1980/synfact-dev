# POLY for Syntakt (1.11.2)

Desktop OS 1.42 version **1.11.2**. On the POLY page, **TRIG + REC**
copies the group settings and chord defaults. **TRIG + STOP** pastes them
on a compatible track. The destination must be able to host the copied group.
The bank builder includes the internal state service for the page clipboard.

1.11.1: M.MOD runs the stock LFOs on every track instead of POLY's copy of
the stock LFO engine that skipped the slaves. The stock LFO stays in the
I-cache (ICACHE LOCK holds it), and a slave's own LFO result is overwritten by
the publication, as its whole row is. In the emulator M.MOD costs about one
point less with three voices. Slave LFOs now advance while shared, and the
random LFO waveforms draw as with POLY off. With core 2.14.0 and Modulation
Skip 1.2.8, switching between M.MOD and P.MOD no longer rewrites code nor
rebuilds the whole modulation cache: POLY has the core link its PUBLISH bridge
when groups are set up, and that link stays.
POLY 1.11 adds SPREAD to UNISON: the stacked voices spread across the
stereo field, and UNISON moves in 2-cent steps (below). Core 2.9.2 or later.
Core 2.9.3 and Modulation Skip 1.2.6 let M.MOD skip controller modulation when
the inputs are unchanged. M.MOD still shares the master's effective values.
The native fallback advances the pitch cursor past skipped voices, preserving
the key tracking source of later tracks. Core 2.9.2 provides UNISON, ARP
exclusion, Track Relation and track options (SMZ4 contract `0x53594606`).

Older hardware measurements below refer to the previous OS. See
[the port notes](../../docs/OS142-PORT.md).

Source port of Synfact POLY for digital and compatible analog tracks, with compact scalar
publication. Playback uses native per-track modulation/LFO engines. The original port required
**UI API 7 / module API 3 / host API 2+**, and the matching AUDIO
companion (the full bank with LFO3 needs host API 7). Code and state live in the optional SMZ, alongside the other mods.
LFO3 remains a separate optional module; chorus is not included. With host API 5 (core 0.12.11+) POLY narrows
its native subscription: without a group only TRIG, IMMEDIATE, the pattern
header and the POLY page operations reach its handler; the voice-routing
operations (TYPE, ENQUEUE, PUBLISH, OWNERS, MODULATION...; LFO until 1.11) are added while
a group exists; from core 0.12.12 TYPE is dispatched only for slave
digital tracks. With host API 6 (core 0.12.13+) its page notifications are
limited to the TRIG ParameterView.

## Operation

1.7: digital slaves keep their own Sounds, as analog slaves always did.
Joining a group no longer overwrites a slave's saved Sound with the master's:
its voice takes the master's Sound by publication only, and every note routed
to it binds the master's kit Sound. Shrinking, disabling or suspending the group
publishes each removed slave's own Sound again, so turning POLY off gives the
tracks back their sounds, also after saving, reloading or changing patterns.
Projects saved by earlier versions with POLY on already hold the master's copy
in their slaves; there is nothing older to restore for them. No work is added
per audio block: master edits now publish instead of copying 291 bytes twice
per slave, and a slave note stores one Sound pointer.

1.6: MAIN sync, shared publication, setup Sound copies, prepared statics and
keyboard-origin scanning use bounded integer fast paths. Voice allocation,
PLAY behavior, native queue, synthesis, AUDIO and core remain unchanged.
See [MAIN measurements](../../docs/POLY-MAIN-PERFORMANCE.md) for the retained
changes, rejected queue experiments, regression coverage and hardware limits.

1.5: the page popup on POLY's page reads "Polyphonic mode (3/n)", and the
first TRIG page's "TRIG (1/n)". `st_trig_current` read the view manager of
the application (`4016e804`); the manager is the UI controller's
(`4016de80`, `+40h`), so outside page actions (the TRIG key's page change
and its popup) POLY never found its page and the popup read page 3's
"Euclidean (3/n)". The first page's stock title "Trig Parameters" becomes
"TRIG" while POLY's page is there (`st_trig_name_first`).

1.4: the header reads "Polyphonic mode (3/n)": page 3's descriptor is POLY's
(title and IDs) also outside page actions, while the MainScreen's TRIG view
shows POLY's page (`syntakt/trig-pages.h`, `st_trig_current`); before, it read
page 3's "Euclidean".

The third TRIG page belongs to POLY. With POLY off, an eligible audio track
can display ARP's two pages as well. An active POLY group's master and every
slave omit both ARP pages in either modulation mode.

On an eligible track, open the third TRIG page. It preserves Synfact's layout:
**A: POLY, B: VOICES, C: MOD, D: UNISON, E: NOTE, F/G/H: NOT2/NOT3/NOT4**, with its keyboard graphic.
OFF hides/disables the remaining controls. VOICES selects 2, 3 or 4 contiguous
digital tracks. The first track is the master; remaining tracks are slaves.
Groups cannot overlap or cross the digital/analog boundary between tracks 8/9.
Track 9 also has the third TRIG page (2 or 3 voices: 9–10 or 9–10–11);
track 10 has 2 voices (10–11). Tracks 11/12 cannot be masters. Track 12 is
never a voice (its machine class is CY/HH only). Either track-9 group conflicts
with track 10 ON. Analog NOTE uses native ID `14h` and range 0..84; chord
notes outside this range are omitted. Digital NOTE stays `15h`. Analog slaves
have the same TRACK IN / SLAVE MODE display and edit/Sound/machine guards.

MOD selects how modulation is applied within a digital or analog group.

| MOD | Behavior |
|---|---|
| P.MOD | LFO1/2, optional LFO3, velocity modulation and key tracking are independent per voice. |
| M.MOD | Voices follow the master's effective modulation, including key tracking and velocity modulation. |

Both choices work with polyphonic allocation and UNISON. Existing analog patterns load as M.MOD.
POLY 0.3 removes the experimental MONO/LEG and PRIO controls and all their
runtime overrides. MOD edits preserve the native Sound's
LEGATO or NOTE PRIORITY settings; those remain in the stock Sound menu.
LFO FREE/TRG/HLD/ONE/HLF keep their native behavior. Independent FREE oscillators
can have equal phase. Stereo position follows the Sound and its modulation.
Use staggered note-ons and TRG to hear independent PAN trajectories.

UNISON starts at OFF. Values `2c` through `50c`, in 2-cent steps, stack the
selected VOICES on one note using the Sound's native note priority. The value
is the distance in cents between the lowest and highest voices. Voices are
evenly spaced around NOTE, so `50c` places the two outer voices 25 cents below
and above it. Pitch offsets are calculated on configuration changes and
applied only at the native note pitch write. The UNISON encoder accumulates
raw travel for one step at a time across the whole range, including the steps
from OFF to `2c` and back.

While UNISON is on, the bottom row shows NOTE (E) and **SPREAD** (F); the
keyboard and the chord intervals return at OFF. SPREAD places the voices
across the stereo field around the Sound's PAN: `OFF`, then `17`, `33`, `50`,
`67`, `83` and `100`, the outer voices' distance from PAN in percent of a full
side (`100` puts them hard left and right of a centred Sound).

| VOICES | Positions, from the lowest-pitched voice |
|---|---|
| 2 | left, right |
| 3 | left, centre (the Sound's PAN), right |
| 4 | left, right third, left third, right: each side gets one outer and one inner detune |

PAN, its LFO and other modulation keep working on top of SPREAD; a voice
pushed past a side stays at that side. SPREAD works in M.MOD and P.MOD, on
digital and analog groups. It is applied on MAIN after modulation, to each
voice's PAN before the mixer reads it (no AUDIO work). Turning UNISON OFF
keeps the last SPREAD for when it is turned on again in the same session.
UNISON and SPREAD are saved per POLY group with the pattern.

Core 2.9.1 republishes the master's Sound to the group's voices after Load
Sound to Track and Sound Setup edits. Each voice retains its own saved Sound
for when it leaves the group. The FX routing page shows the master's route
for every active voice, on both the display and the track LEDs. Pressing a
voice key in that page edits the group's route.

Track Relation Trigger sends each note from a group using the master's
relation. Incoming notes allocate a free voice first, reserve held keyboard
voices and reuse the oldest sequenced voice when needed. Select the master as
the destination. Existing relations saved against a voice slot resolve to its
master once per note. The native release follows the allocated physical voice
and related notes do not trigger a second relation.

Keyboard and MIDI note input allocate one voice per held note, rotate free
voices, steal the oldest occupied voice and absorb releases of stolen notes.
Another press of a sounding pitch retriggers the same voice. Mono priority
fallback during release never brings a stolen pitch back. When stock omits
an individual note-off, the UI tick checks its native held-note bitmap and
releases any voice whose pitch has disappeared, under the native queue lock.
Track trigs and held-step preview play the chord. Sequencer chords retain
native condition/probability decisions, event ownership, cancellation and
first-step preparation. Live recording writes NOTE and relative note lanes,
on the step the stock recorder writes: the track's Page Loop as the stock
answers it, and on a track longer than 64 steps (the 128-step tracks) its real
step, in the half the recorder loaded (1.11.3). On a track longer than 64
steps the sequencer plays the half the UI does not show from another image
of the pattern (the module's shadow); a chord takes its NOT2..NOT4 lanes
from that image, and the defaults from the pattern (1.11.3). POLY asks the
128-step module through a weak reference (`seq128_half_image`): without the
module in the bank it is 0 and POLY plays as before.

The sequencer allocates the root, then NOT2..NOT4, to distinct voices. It
starts with free voices, then steals the oldest sequenced voice if needed.
Live notes reserve their voices, so sequencer chords use the remaining
voices in root-first order. Each allocation checks the native held gates and
queued notes, and updates the ages after the batch is submitted. The first
step after STOP plays the chord natively on voices 0..; its queued notes and
held gates are visible to the allocator. A trigless lock trig retains its
previous routing. These checks run on note events and the UI tick. The audio
block callback keeps its existing work.

Slaves show TRACK IN / SLAVE MODE and block parameter edits, page mutations,
machine selection and Sound writes according to the reference. Of the keys,
a slave blocks only the other parameter pages (TRIG, SYN, FLTR, AMP, LFO):
FUNC, TRK, the trigs and the rest pass, so TRK + trig selects another track
with the keyboard open. Slaves, digital (since 1.7) and analog, retain their
saved Sounds: their voices play the master's Sound while grouped, and leaving
or shrinking a group releases pending voices and restores each removed slave's
own Sound. Suspension and disabling restore them too. Sequences remain separate.
A group containing a MIDI-mode track is
suspended while its saved topology remains available for audio mode.

Topology uses the seven-byte POLY record in PatternSettings `21h..27h`,
with CRC16 and validation. PQ reads as M.LFO. PR ranks the valid groups,
OFF voice-count preferences and PLAY choices into the same 24-bit payload;
the experimental four-choice rank geometry remains readable, with retired
MONO/LEG codes mapped to M.LFO. New edits only write POLY/M.LFO. There is no
header migration or topology loss when loading an experimental mono pattern;
no native header byte outside this record is used. Disabling a group resets its
PLAY preference to M.LFO when re-enabled. Older banks reject PR and disable POLY
for that pattern. Version 0.8 also reads the verified analog PQ flag records
(`58h/59h/5ch/5eh`) and stores combined independent-digital + analog groups as
PS (`53h`). POLY 1.9 uses PT (`54h`) to store analog P.MOD, with the same
payload and checksum as PS. Older banks reject PT and disable POLY for the
pattern. POLY 1.10 stored UNISON in an `Ah` record. POLY 1.11 writes a `Bh`
record whenever a group has UNISON on: each group's UNISON step and SPREAD, and
no OFF voice-count preferences, so a track whose POLY is OFF shows VOICES 2
when it is turned on again in such a pattern. Patterns without UNISON keep the
older records and their preferences. `Ah` records still load, each detune
rounded up to the next 2-cent step with SPREAD OFF. POLY 1.10 and older reject
`Bh` and disable POLY for that pattern. See [FORMAT](../../docs/FORMAT.md).
Pattern copy, reset, undo and save use the native backing and notifications.
This record does not overlap the project's sample-pool record.

## Integration and performance

Six subscriptions use `ev_render_in`, contextual `ev_draw` / `ev_enc`, consuming
pre-native `ev_key`, `ev_tick`, and the shared `ev_native` transaction collection.
The module manifest contains no firmware sites or runtime patch installer.
Core owns native replay, site validation and ABI. See
[the hook audit](../core-st/HOOK-AUDIT.md) for the new operations.

Existing page/action adapters support TRIG. Encoder context comes once after
the actual native editor virtual resolver, covering Source/TRIG/base views.
Selector and native page/slave guards run before any module encoder, so FM's
consuming ratio handler cannot bypass slave ownership. The module does not
repeat that guard. Metadata/base navigation no longer dispatch encoders.
Contextual DRAW runs after each complete
native view, below later overlays. It replaces base-view emission and the
recorder's private draw bridge. KEY pre/post subscribers share the same list.
All lists and assembly operands publish in one existing IRQ exclusion, so a
render callback cannot observe an unbound native transaction list.

POLY 0.6 installed a copy of the master's complete native Sound (291 bytes and
LFO3's shadow record) in each joining voice. Since 1.7 the voice publishes the
master's Sound instead; LFO3 takes that source's shadow record, and the slave's
own record and shadow stay as saved. Increasing VOICES only sets up new slaves;
decreasing/disabling publishes the removed slaves' own Sounds. Master Sound
edits mark a pending bit in the existing native setter gate; the UI task
publishes the completed edit to the slaves once, outside the audio IRQ.
Reload/paste keys also queue that propagation. The task flush has a null fast
path with no record comparisons. Configuration changes prepare sequencer Sounds
immediately; the UI copy completes their live KIT/shadow metadata.

P.MOD uses the native per-track modulation and LFO1/2 engines. LFO3 uses its
original SRAM parameter bank. An independent-only configuration leaves MODULATION,
LFO, PUBLISH and OWNERS out of POLY's subscriptions.
Native note copies retain the master's reference-counted lock object, so each
voice receives its own native p-lock application, including captured LFO3 locks.
Controller inputs, phases and velocity follow the native per-track behavior.

M.MOD uses the guarded native engines to skip modulation and LFO1/2 for the
voices that follow their master. The late copy publishes the master's effective
parameters and the same bitmap bounds both paths. Independent groups in a mixed
configuration still advance their per-track engines. Skipping unused oscillators
can change the sequence drawn from the native shared random generator.

The current generic machine transport supplies effective type and 28-parameter
snapshots for FM TONE and SP machines. The obsolete FM-only mailbox is excluded.
Target flags remain **`-O3 -mcpu=54415 -mtune=cfv4`** with the bounded loop-peel
policy. No filesystem IO or general heap allocation is introduced in render;
note expansion uses the bounded native event pools and rollback on exhaustion.
Physical CPU cost and timing remain to be measured. See the instruction
comparison and physical procedure below.

`tests/test_st_poly_play_emu.py --bank BANK --stock STOCK --core MAIN --out JSON`
runs the compiled modulation, native LFO1/2, LFO3 renderer and publication on
stock/core MAIN against stock independent tracks: 120 cases, 9,600 blocks and
late-copy negative controls. Host tests verify migration of retired modes,
polyphonic live/chord/sequencer paths, unchanged master LEGATO/PRIO and destructive
Sound copies only for setup/edits.
This checks parameter and event outputs; it does not certify final audio or
device timing. The JSON's sample pipeline instruction counts
exclude the owner queries, full scheduler, cache timing and LFO3 rendering; they
are not CPU percentages.

POLY 0.6 is an SMZ-only update and uses the same delivered core/SYX. Its
independent mode no longer needs the API 8 owner-state query: slave Sounds
already contain their own base values. The full bank still uses LFO3's API 7
parameter service. No new core hook or firmware update is introduced here.

`test_st_poly_copy_events_emu.py` executes production UI Sound copies with the
real LFO3 shadow-copy backend and checks repeated task calls make no idle copy.
It also applies one native lock object to three tracks with native and sparse
LFO3 locks, retaining the reference count. `test_st_poly_main_cost_emu.py`
includes actual native bus dispatch, LFO3, type queries and extended transport,
and distinguishes one-FM-plus-two-stock from three-FM baselines. It deliberately
excludes conversion, scheduling and cache timing; it cannot predict the MAIN
percentage on hardware. The user reported MAIN 91–92% OFF, 96% M.LFO, 97% POLY
with three voices and different original slave machines on the previous bank.
That physical comparison must be repeated with this implementation.

The neutral three-voice fixture measures 11,778 instructions both with three
independent FM tracks and with POLY active; M.LFO measures 12,335. A one-FM plus
two-stock OFF baseline measures 11,625: creating two more FM voices costs extra
extended transport even when the native modulation work is identical. The
test rejects any additional steady block work in POLY against three FM tracks.

## M.LFO publication (0.7)

Hardware feedback on 0.6: three voices playing a pattern measure MAIN 91% in
POLY and 94% in M.LFO. Version 0.7 keeps the same native engines, full effective
parameter projection and installed SYX. It compacts the publication's opcode
stream with post-increment accesses, uses longs only when both ends are aligned,
and caches first/end shared track bounds during configuration. It still copies
all fields including aux controls; padding and every unrelated track survive.

For a master on track 1 and three voices, the linked copy goes from 305 to 254
instructions and from 1,558 to 598 executed opcode bytes. The full measured
M.LFO path goes from 12,335 to 12,285 instructions; its increment over POLY drops
from 557 to 507. POLY remains exactly 11,778, identical to three independent FM
tracks. These are emulator counts; opcode byte reduction does not predict cache
misses or hardware CPU percentage. The user subsequently confirmed 93% M.LFO and accepted this bank.

`test_st_poly_publication_emu.py --bank BANK --previous-bank BANK_0_6 --main MAIN
--out JSON` compares the linked assembly with both the previous donor-compatible
bank and an independent field/padding oracle: 517 topology/PLAY combinations,
three random inputs each (1,551 cases). The old full-range entry remains for
reference probes; production uses the bounded entry. Host tests verify cached
bounds for every valid topology and all 256 mode masks. The MAIN cost test's
`--previous-bank` option rejects a cost regression and changes to native engines
or extended sender. The standard 120-case LFO differential remains required.

Bank: `out/mlfo-publication-0.7-final/synfact-machines.smz4`.
Branch: `perf/mlfo-publication`. This is an SMZ-only update.

## Integrated digital/analog bank (0.8)

The user validated 0.7 at MAIN 91% POLY / 93% M.LFO with three voices and PLAY.
Version 0.8 integrates that work with main's physically verified analog POLY
and keyboard Sound fix. Digital setup/edit copying remained destructive until 1.7; analog
setup/restore and note Sound ownership retain their original semantics. Analog
masters expose A/B only. Digital PLAY never indexes an analog track.

When any analog group is active, retain its audited native skip kernels and
native MOD/LFO subscriptions. Their cached skip bitmap contains analog slaves
only, so independent digital voices keep advancing in mixed groups. With no
analog group, the digital 0.7 ROM paths and subscription policy stay in place.
Publication uses cached shared bounds up to track 11; it also retains main's
scaled header addressing optimization. Single-slave groups choose a compact
loop-free publisher during configuration. No core/SYX source code changes.

PQ and the analog flag tags keep their on-disk bytes. PR without analog groups
also stays identical. Combined independent digital + analog configurations use
PS = PR rank * 4 + analog code in the existing 24-bit payload and CRC. The new
record is rejected safely by old banks. No adjacent header byte is used.

Merged verification includes both branches' C tests, exhaustive mixed record
round trips, 2,068 publication topology/PLAY combinations, the analog native
keyboard constructor/Sound-selection regression, and native LFO differentials
with a simultaneous independent digital group and shared analog group. The
combined bank has not itself been checked on hardware.

Three-FM instruction fixture: OFF = POLY = 11,781; M.LFO = 12,282 (0.7:
12,285). The analog-aware native dispatcher adds three fixed instructions to
OFF/POLY; activating digital POLY still adds none. These are instruction counts,
not MAIN percentages. Analog native/guard counts match the verified 0.2.1 bank
exactly; publication is 141 -> 130 for 9x2/10x2 and 258 -> 246 for 9x3.

Bank: `out/poly-integrated-0.8-delivery/synfact-machines.smz4`.

## Source and build

[provenance.json](provenance.json) pins the authored source files and their hashes.
`guards.s` in this folder is the authored guard code the kernel importer reads.
Native optimized kernels are prepared explicitly by
`tools/import_poly_kernels.py --stock Syntakt_OS1.41.syx`, using the pinned
official Syntakt image and `guards.s`. Generated private
assembler/provenance remain ignored in `imported/`. Normal bank compilation
uses local C/assembler and does not read donor firmware or old SMZ files.

```sh
python -m elekloader.sdk.syntakt --stock Syntakt_OS1.41.syx --eft /path/to/elektron-firmware-tool --system-info --out out/poly-core
python -m elekloader.sdk.syntakt.smz mods/samplers-st mods/fm-tone-st --module mods/recorder-st --module mods/poly-st --module mods/system-info-smz-st --out out/poly-core/synfact-machines.smz4
```

System info's UI/collectors move to an SMZ module, freeing resident space. The
core keeps its generic clock accounting; `--system-info` retains the AUDIO
meter. The full candidate includes that module automatically in its bank.
Older machine banks and ordinary subscriptions remain readable. The recorder
must be rebuilt for the new complete-view DRAW/host API; the older strict
host-version initializer declines cleanly. New native/pre-KEY subscriptions are
rejected by older cores before execution. Use the matching SYX and SMZ together.

## Validation

`tests/test_st_poly.c` runs production C with explicit native doubles on a
32-bit host: 108 digital topologies plus analog 9×2/9×3/10×2, 2/3/4 voices, key/chord/sequencer paths,
the sequencer's voice rotation (single notes, chords, first-step statics, lock trigs),
stealing/note-off, event rollback, MIDI suspension, CRC, UI controls, slave
guards, live recording and scalar publication. `test_st_parameters.c` checks
effective owner/type/count transport and invalid-owner fallback.

`tests/test_st_native.c` checks actual core list merging, native fallback and
pre/post KEY isolation. `tests/test_st_poly.py` checks source hashes, subscriptions,
host pointers, native entry masks/replays and imported optimized guards. The
common regression runner includes FM/SP, recorder, pool/storage, units, linked
instruction audits and lint. These are host/static checks, not a full firmware
execution. Physical audio, UI, persistence and CPU tests remain pending.

The 0.12.2 bank fixes three guard jumps whose sizes GAS had relaxed inside
the imported native kernels. Explicit six-byte encodings retain every original
relative branch offset. The linked audit compares the complete kernel bytes
with the preserved stock bodies, accounting only for the guards/external
bridges, and rejects shortened layouts. It also rejects the prior delivered
0.12.1 bank, providing a regression witness for the activation exception
reported in `IMG_5182.jpeg`. Physical confirmation of this fix is pending.

The 2026-10-27 performance investigation adds an OFF fast path: native TRIG
still synchronizes a newly loaded topology first, then declines directly to
the core's original replay when no groups exist. ENQUEUE also declines, and
PUBLISH skips the projection entirely. The stable frame cache remains necessary
to recognize saved group changes; it creates no queue command when unchanged.
Host tests check 1,500 OFF frames without event allocation, immediate commands,
commits or projections, plus first-trig recognition of a newly loaded PQ record.
This removes unnecessary work but does not establish the cause of the reported
persistent 100% MAIN load.

## Analog parameter layout evidence (OS 1.41)

Checked before changing publication against the official OS SHA-256
`8e2488f462c4a5656396a895f113bcd415e9900fa8709340dccf45d4cb9ed19e`:

- `400a31a2`: `400a31e6..400a3206` copies 142 bytes from Sound+`14h` to
  `800021cch + t*8eh`, with no digital-only branch. `400a31dc..400a31e2`
  updates `800030c0h + 4*t`, the Sound pointer cache. The shared publisher
  calls `400a30c4`, whose explicit bound at `400a30da` permits t=0..11;
  `400a30e2..400a30ec` publishes the machine byte to `80002f50h[t]`.
  `400a30f0..400a3108` forms `124*t`, and the later copies fill the auxiliary
  fields, preserving the gaps at offsets 101..103 and byte 123.
- `40097952`: conversion covers the unified working table. `400979b2..400979c0`
  copies `64ch = 13*7ch` auxiliary bytes from working+`754h` to `80006a9c`.
  `400979f6..40097a04` advances by `8eh` to `80006a14`; the explicit analog
  correction loop at `40097a06..40097a34` starts at type cursor `80002f58`
  and uses the same `8eh` stride for tracks 9..11.
- `40097afc`: `40097b04..40097b1a` initializes working+`1ch`, auxiliary+`754h`,
  and level cursor `80004670`. The first loop advances `8eh`/`7ch` and ends
  at `80004688` (12 entries); the second advances the same strides through
  index 12 inclusive (26 level bytes), hence the guards must retain `<12`.
- At publication site `400a4ade`, the following native voice loop advances
  auxiliary by `7ch` (`400a4b08`) and terminates at 12 (`400a4b3a`). The later
  effective-type loop `400a4bce..400a4c00` stops at `80002f58`: analog tracks
  read the original type table directly. The event Sound at +`28h` reaches
  `400a4638 -> 400a31a2`. No analog TYPE interception is needed.

This establishes the same scalar field layout and alternating two-byte working
alignment for analog voices. It does not emulate the analog synth hardware.
On commit, each analog slave receives its master's kit Sound. A machine-byte
change is checked only in `ev_tick`; a private IMMEDIATE command rechecks current
owners/states and publishes under the existing native IRQ exclusion. Inactive
analog polling is one byte test. No machine scan runs in `poly_sync`/PUBLISH.

## Historical analog 0.2 instruction budget against `dbf6e12`

`tests/test_st_poly_cost_emu.py` executes the linked banks with the documented
ColdFire flags, EMAC mode `20h`, explicit zero-depth modulation/LFO parameters,
reset LFO state, tempo 14400, and no trig flags. Native kernels/helpers execute
from the SHA-pinned stock image. Queue/native TRIG replay is a boundary double;
we count POLY routing, not the stock event builder. Counts are instructions,
not cycles, percentages, cache misses, contention or device measurements.

The block column includes unchanged frame sync (78 instructions), POLY native
PUBLISH/OWNERS/MODULATION/LFO callbacks, filtered TYPE callbacks twice per digital
slave, and both complete native kernels. It excludes the core's dispatcher and
unrelated modules; physical measurements must include those. OFF is subscription
gated: no publication or guard kernel executes. The stock kernels still run.
Analog rows compare with main's identical digital subset, because main has no
analog topology. The measured analog rows include the inherent parameter copy.

| Topology | Publication main → new | Modulation main → new | LFO main → new | Block subtotal main → new | TRIG t1 main → new |
|---|---:|---:|---:|---:|---:|
| None | 0 → 0 | 6614 → 6614 | 4819 → 4819 | 11511 → 11511 | 119 → 116 |
| 1×2 | 193 → 141 | 6410 → 6402 | 4586 → 4582 | 11464 → 11394 | 278 → 178 |
| 7×2 | 193 → 141 | 6410 → 6402 | 4586 → 4582 | 11475 → 11394 | 267 → 169 |
| 1×4 + 5×4 | 760 → 742 | 3860 → 3852 | 2766 → 2762 | 8031 → 7995 | 278 → 178 |
| 9×2 | 0 → 141 | 6614 → 6402 | 4819 → 4582 | 11511 → 11320 | 119 → 169 |
| 9×3 | 0 → 258 | 6614 → 5892 | 4819 → 4218 | 11511 → 10563 | 119 → 169 |
| 10×2 | 0 → 141 | 6614 → 6402 | 4819 → 4582 | 11511 → 11320 | 119 → 169 |
| 1×4 + 9×3 | 417 → 661 | 5390 → 4362 | 3858 → 3126 | 10088 → 8566 | 278 → 178 |

TRIG costs with analog groups newly active include the necessary grouped route;
main previously declined every analog event. Digital behavior is unchanged.
The duplicate synchronization in the grouped TRIG adapter is removed; direct
`poly_trig` callers still synchronize. The byte `poly_has_groups` replaces the
two owner-word comparisons, and covers all 12 tracks.

All 108 digital layouts are checked for non-increasing publication instructions;
all 432 digital/analog combinations are checked for exact copied bytes, untouched
gaps, callee-saved registers and SP. A single slave costs 141 instructions at
any position (including 9–11); a second same-master slave adds 117. The copy
body is identical for digital/analog voices and uses word accesses for the
142-byte block. The end bound is loaded once into a saved register. First/last slave bounds
and a slave bitmap are computed only
at commit, alongside owners, under the native exclusion. Starting at the first
slave removes the otherwise-added scan over independent preceding tracks.

Each extended guard retains `cmpi.l #12`; index 12 goes straight to stock.
An IRQ-published slave bitmap replaces the owner lookup, saving two instructions
for each digital entry and avoiding an aggregate analog-identity overhead.
For the 1×2 case the isolated guard totals (first / second / LFO) are
149/146/154 → 145/142/150; with 9×3 they are 148/144/157 → 146/144/147.
Unchanged native bodies remain covered by the linked byte-for-byte audit.

Reproduce using the Unicorn interpreter/environment in `docs/SYNTAKT-BUILD.md`:

```bash
"$PY" -B tests/test_st_poly_cost_emu.py \
  --before out/poly-analog-20261029-evidence/baseline.smz4 \
  --after out/core-st-0.12.19-poly-analog-ready/synfact-machines.smz4 \
  --stock "$SYNTAKT_STOCK" \
  --out out/core-st-0.12.19-poly-analog-ready/poly-cost.json
```

The baseline was built with the same builder/flags before editing, from main
`dbf6e12`. Both `.work/main.elf` files are required. Their bank hashes and the
complete counts are recorded in the output JSON. The baseline bank is a build
folder of your own: build the same commit with the same flags first.

## Physical validation — still required

Use a matching SYX plus the normal bank, built with the bank command in
`docs/SYNTAKT-BUILD.md`.

On main and this branch, use the same pattern, machines, note rate, modulation,
locks, outputs and tempo. Record two settled windows at boot, PLAY and STOP for
(1) no groups, (2) digital-only groups, (3) 9×2, 9×3 and 10×2 (compare equivalent
voice workloads; main cannot load these topologies). Capture MAIN/AUDIO and
I/S/P/D/C/E, then repeat with the normal bank to disclose profiler overhead.
Check activation, slave editing guards, master machine changes while stopped
and during PLAY, MIDI suspension/resumption, chord notes at 84/85, saved-pattern
reload and slave Sound restoration. Never transfer/install from an agent.
Until these physical readings exist, the zero-CPU requirement is **not closed**.


Delivery validation uses `out/core-st-0.12.19-poly-analog-ready/`: core/SYX
verification and lint, normal and profiler SMZ banks, host suites and the linked
POLY instruction counter. The common regression's previous-build input is
`out/fm-feedback-fix-20261029`, whose core and FM/SP AUDIO match both the current
build and the main bank built before this task. The older LFO3-publication
folder predates main's FM feedback changes and is not an AUDIO baseline for
this task. No comparison check was relaxed.


## 0.2.1: analog keyboard/MIDI slave Sound fallback

Physical report after 0.2: track 9 with 2/3 voices alternates one different
sounding note as voice allocation rotates. Track 10 with 2 voices and digital
groups were reported unaffected. Confirmed native defect: the live constructor
`40119684` clears event Sound+`28h` at `401196e2`. POLY previously retargeted
only track/note identity. In the consumer, `400a4610` sees the null Sound and
`400a464c..400a466a` chooses the destination track's saved kit Sound, invoking
`400a31a2/400a30c4` and replacing its machine byte. The preceding commit-time
publication cannot prevent a later note from undoing it. Digital effective TYPE
resolution can mask that mismatch. The audible outcome depends on the saved
slave Sounds; a group that sounds correct does not rule out the fallback.

`poly_voice_target` now binds the master's borrowed kit Sound only for analog
slave events with neither an explicit nor a pooled/locked Sound. It is shared
by keyboard/MIDI, chord, preview/release and first-step preparation. It retains
existing explicit Sound references and leaves master/digital events unchanged.
This runs on events, with no added per-block work. The instruction counter
reproduces the previous block/guard/publication counts exactly (432 topologies).

The earlier host test's sink stopped before native Sound selection; therefore
it verified routing while missing this failure. `tests/test_st_poly_keyboard_emu.py`
now executes the real live constructor, compiled POLY immediate handler and
native Sound selection/publication up to its smoothing tail, against stock MAIN
and the loaded 0.12.19 resident core. All 12 keyboard/MIDI cases (9×2, 9×3,
10×2) fail with the previous bank and select the master Sound with 0.2.1.
This checks firmware data/control flow, not analog audio electronics. Host tests
also cover chord/preview/sequencer/statics and retaining explicit/pooled Sounds.

The corrected full normal bank is
`out/poly-analog-keyboard-20261029/synfact-machines.smz4`, with the same SP,
FM TONE, Recorder, LFO3, POLY and System info combination. Keep the already
installed core 0.12.19 SYX; only replace the bank. The folder's core images and
SYX are identical copies of the preceding verified delivery, not a changed core.
The user confirmed the alternating-note correction works on the Syntakt on
2026-10-29. Physical CPU/timing measurements remain pending.

```bash
"$PY" -B tests/test_st_poly_keyboard_emu.py \
  --before out/core-st-0.12.19-poly-analog-ready/synfact-machines.smz4 \
  --after out/poly-analog-keyboard-20261029/synfact-machines.smz4 \
  --stock "$SYNTAKT_STOCK" \
  --core out/poly-analog-keyboard-20261029/main.bin \
  --out out/poly-analog-keyboard-20261029/keyboard.json
```

The 0.2.1 delivery passes the common regression (58 checks; 0 optional
comparisons skipped), a separate profiler-order/timer test, fresh core lint,
the 12 native keyboard/MIDI cases and the 432-topology instruction/copy test.
The recorded block/guard/publication counts equal 0.2 exactly. AUDIO and the
core SYX remain byte-identical. The user physically verified this corrected
bank on 2026-10-29 and approved merging it into main. This functional
confirmation does not supply the still-pending CPU/timing readings.
