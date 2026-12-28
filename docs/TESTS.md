[Synfact docs](README.md) › Tests

# Tests

Run `tests/test_st_page_clipboard_emu.py --core <main.bin> --bank <bank.smz4>`
with ARP, POLY and COMP in the bank. It checks native page shortcuts,
clipboard type checks, module values and Paste Undo with a fixture for
clipboard ownership, heap allocation, model selection and popup rendering.

LFO3 2.1 (waves after RND): `python tests/test_st_lfo3_shapes.py` builds
`mods/lfo3-st/shapes.c` with the host compiler and checks that DK1..DK4 end
every cycle ducked (the fade is in the last block, 6 blocks at SLEW 0 and 30
at SLEW 127) at speeds from 128 s to 1/12 s a cycle, both ways, that no step
hides a jump, and that US1..US4 join their start; removing the fade makes it
fail. `python tests/test_st_lfo3_shapes_emu.py --stock "$SYNTAKT_STOCK"`
builds `shapes.c`/`shapes.s` with the bank's m68k compiler and flags and runs
them in Unicorn with stock MAIN: `lfo3_shapes_init` keeps the stock wave and
value tables 0..6, waves 7..14 go through `lfo3_wave_entry` with the frame
render.s gives it, and 4000 target results equal the host build's (a wrong
word 5 offset in `shapes.s` fails it). `test_st_lfo3_activity_emu.py` checks
that the kernel still installs in SRAM.

LFO3 2.2 (the shape editor): `python tests/test_st_lfo3_editor_emu.py --stock
"$SYNTAKT_STOCK"` builds `editor.c`, `shapes.c` and `shapes.s` with the bank's
compiler and runs them in Unicorn with stock MAIN, answering the OS routines
the editor calls (UI controller, value getter, drawing, encoder helpers,
popup) at their entries with a fake MainScreen and LFO view, and the core's
preferences with a dictionary. It checks the 6-bit codec, start with no,
partial, damaged and kept records, when YES opens the editor, A..H, NO and
every other way out, YES writing keys 6..8 and a refused write, and that
drawing stays inside the page. Not restoring on NO, or loading a partial
record, makes it fail.

Performance FX 0.6 / core 2.15: the [Beat Repeat notes](../mods/perffx-st/beat-repeat/README.md#integration-tests-and-build)
lists the linked USB and physical output checks, the standalone engine bench,
and the analog-emu comparisons for the linked mixer, USB stem scaling, stereo
FX sends, release PCM and physical EMAC state.

Performance FX 0.8 (page 2, MASHUP): `python tests/test_st_perffx_mashup.py
[--cc clang]` runs the engine's host test twice, rendered by runs (with
its copy fast path) and frame by frame, and requires the same output; `tools/bench_st_perffx_mashup.py
--out <new folder>` counts its ColdFire instructions a block on cfbench
(CFBENCH, SGDK_BIN); `python tests/test_st_perffx_mashup_steady.py --out
<new folder>` requires the steady block in assembly (`mashup/steady.s`) to
match the C and frame-by-frame rendering on cfbench, and `beat-repeat/hot.s`'s
grid phase the C one; `python tests/test_st_perffx_kitsets.py --cc <i686
clang>` checks the arrow sets' record in the Kit and its lifecycle. See
[MASHUP](../mods/perffx-st/mashup/README.md#tests).

A bank with Performance FX has one more native subscriber, and it comes first
(it takes the keys first). Give `test_st_common_regressions.py` a
`--previous-build` with Performance FX in the same place: against a bank
without it, `test_st_lfo3_activity_emu.py` measures each LFO dispatch 6
instructions dearer (`core_event_native` skips `pf_native`: `tst`, `beq`,
`move`, `beq`, `lsr`, `bcc`) and each route rebuild walks one more subscriber,
and its "no more instructions" checks refuse that. The test models Perf FX's
real initializer (no interest until an effect is on) and reads POLY's route
bit from the bank's order.

Core 2.7: `tests/test_st_menu_events.py [--as AS --ld LD] [--stock STOCK]`
checks the PATTERN menu events' manifest entries, SMZ event numbers 16/17,
the bank parser's bound and current host API; with binutils it runs both adapters
in Unicorn, with `--stock` it checks the stock epilogues. `kitload-st`'s
`tests/test_st_kitload.py` (handlers against OS stubs) and
`tests/test_st_kitload_restore_emu.py --core --bank` (LOAD with the real codecs
and module providers) are described in its README.

COMP 0.1 / core 2.4: `tests/test_st_comp_emu.py --core <main.bin> --bank
<bank.smz4> [--preview <png>]` executes the linked compact DSP against the
upstream fixed-point model (384 blocks), native FX VCA hook and bypass, six
control formats/dials, Source/base navigation, native Kit construction,
encode/decode/copy, 16 corrupt-record cases and the short-SysEx boundary.
Application/model selection, allocator and some UI state are explicit
boundaries. `tools/bench_st_comp.py` counts the full shared FX hook against
the original native window, per 32 stereo frames; not cycles or CPU percent.
No device access. Both require the corrected ColdFire EMAC Unicorn setup.
COMP 1.1.1 / core 2.8.1 additionally executes the real parameter setter,
KitActive mirror updates, both queued native codec jobs and a fresh bank
instance restoring only the encoded mirrors, without LFO3. Kits 0/127,
all seven controls, neighboring records and an old-path negative control
are covered. The task queue and observer fanout are explicit doubles;
this is not a full boot or physical power-cycle test.
`tests/test_st_kit_meta.c`, included in the common regressions, checks the
production capacity resolver: every array slot, individual mirrors, live
registration changes, malformed vectors, failed codecs and query 37.
`tests/test_st_comp_coexist_emu.py --core <build-folder> --bank <bank.smz4>`
also initializes the real four parameter providers (POLY/LFO3/Chorus/COMP),
round-trips both effects through native Kit codecs and LFO3's owning copy,
and checks that Kit depth returns to zero and both trailers remain present.
COMP 0.1.1 adds `tests/test_st_comp_meter_emu.py --core <main.bin> --bank
<bank.smz4> --digitakt <Digitakt-1.54.syx> [--out <preview-folder>]`: original
Digitakt GR calculation, 36 native LCD comparisons, no changed pixels outside
the two-column meter strip, preserved MUP/MIX/page dots, erasure/bypass and
real audio-driven meter rise/release/redraw. It changes no core/SYX bytes.

COMP 0.2 adds `test_st_comp_perf_emu.py --core <main.bin> --bank <bank.smz4>
--previous <0.1.1-bank> [--sram]`: 2,624 blocks per placement, exact native VCA
output/envelope/GR, random Q8 controls/Kit transitions, all integer MUP gains
and extreme ADC/CV values. `test_st_comp_sram_emu.py --core <main.bin> --bank
<bank.smz4>` checks both independent occupied windows, guards/code fallback,
320 exact transition blocks, neighbours and both real LFO3 init orders with
Chorus retaining all SRAM. The meter test accepts `--sram`, executes the
actual native view before the overlay, requires one page paint, and tests
visible-only invalidation (no IRQ root redraw; hidden/closed/opaque/DRIVE and
unchanged-height cases). `generate_config_tables.py --check` verifies the
formula-only tables. `tools/bench_st_comp.py --sram` measures audio instructions;
`tools/bench_st_comp_cache.py --core <main.bin> --bank <bank> --previous <old>
--out <json>` separately reports cached line footprint and task setter cost.
It installs read instrumentation before translation and checks all ADC reads.
Cache figures are warm/cold bounds, not a whole-system or physical CPU model.

COMP 0.3 (SCF) adds `tests/test_st_comp_scf_emu.py [--cfbench <cfbench>]`:
`tests/st_comp_scf_check.c`, built with the bank's flags and linked with the
real `mods/comp-st/dsp.s`, runs in analog-emu's cfbench (EMAC per the
Programmer's Reference Manual; Unicorn is not trusted for EMAC arithmetic).
It compares the SCF loop's low-pass state and peak, and the plain peak,
with a 64-bit model on 2,688 blocks (cutoffs across all 127 positions,
noise, squares, rails, silence), checks `scf-tables.h` against its generator
(`1 - exp(-2 pi fc / 48000)`), the 244-byte SRAM block, that one block costs
the same at every cutoff (within the peak's data-dependent stores), and seven
positions' steady sine response against the exact one-pole response. Without cfbench
or the m68k compiler it prints SKIPPED and exits 2. In Unicorn, the COMP
tests now cover seven controls (G = SCF, F empty), the SCF index in RAT's
low byte (a 0.2.0 record reads as OFF), the kernel's SCF wiring and state
reset, the 244 + 68-byte SRAM layout, and `--previous <0.2.0-bank>`: with
SCF OFF, 0.3 is bit-exact with 0.2.0. `bench_st_comp.py` adds an `scf`
mode (150 Hz) and `bench_st_comp_cache.py` its footprint. The meter test
checks the 10 Hz / 2-pixel repaint limit, and `tools/bench_st_comp_redraws.py
--core <main.bin> --bank <bank> --out <json>` counts the screen recomposes a
second the meter asks for with kick, drums and pad signals through the real
audio callback and UI tick, plus one COMP page draw's instructions.

Sample Manager 1.3 / core 2.3: native-host manager/pool tests cover the expanded
63.62 MiB budget, protected slots, mono/stereo sizes, unique page extents,
fragmentation, exact fits and capacity rejection before any AUDIO command.
The compiled UI additionally executes against OS 1.42's real list, font,
QString, bitmap and selection routines (allocation/synchronization, core
services and manager attachment are fixture boundaries):

```bash
python tests/test_st_manager_draw_emu.py --stock "$SYNTAKT_STOCK" \
    --bank out/<build>/synfact-machines.smz4 --out out/<build>/manager-preview
```

It checks the two-line header, six-row scrolling, folder labels, stereo/mono
sizes, ellipsis and the right column's pixel positions, and writes two optional
LCD PNGs plus an AUDIO FULL error capture. It does not access a device or model LCD timing.

Core 2.1.2: the registry regression (`tests/test_core_st_machines.c`) includes
module-only banks (LFO3 metadata with and without a second provider), no-bank
fallback, empty-directory/lane safety and allocation failure/recovery. It uses
production registry/page code and explicit metadata/allocator doubles. The
common regressions run it, or run it alone without firmware from Git Bash:

```bash
mkdir -p out/module-only-fix
"$LLVM_MINGW_BIN/i686-w64-mingw32-clang.exe" -O2 -Wl,--large-address-aware \
    -I elekloader/sdk/include tests/test_core_st_machines.c \
    -o out/module-only-fix/registry.exe
out/module-only-fix/registry.exe
```

`tests/test_st_module_only_emu.py` runs actual LFO3/ARP initialization and
native metadata hooks against linked OS 1.42 MAIN, with a zero-machine bank
and an optional previous-core ERR negative control. Its inputs, scope and
results are in [the module-only investigation](LFO3-MODULE-ONLY-INVESTIGATION.md).

Core 2.1.0: `test_st_project_operations.py BUILD --emulate` checks the nine
project worker routes and 324 linked lifecycle/ABI cases, with native workers
and STOP doubled. `test_st_project_idle_cfbench.py --build BUILD --cfbench
CFBENCH --out OUT` executes the real OS 1.42 reduced output/USB/EMAC path,
including no-recorder operation and a missing-clear negative control. See
[Project operations and MAIN CPU](PROJECT-OPERATIONS-CPU.md).

Current desktop builds target OS 1.42. `tests/test_st_os142.py --stock STOCK
--build BUILD --previous-build REFERENCE_141` checks 218 stock preimages and four Playhead CRC contexts, the
actual SYX, the complete bank contract and unchanged core/bank AUDIO. See
[the port notes](OS142-PORT.md) for the direct 1.42 emulator checks and the
historical 1.41/donor fixtures that are not current-release validation.

Core 2.0.2's `test_st_native_catalog_emu.py --core BUILD --bank BANK --out JSON`
retains the complete five-native-subscriber catalog, including real Playhead
initialization, and checks 39 LFO3 inactive/active/neutral cases. Chorus UI/DSP,
allocator, mutex and renderer bodies are explicit boundaries. Add
`--overflow-reference CORE_201` to require the previous four-record core to
reproduce the lost inactive LFO route. The common regressions run the fixed
full-catalog case. The route suite also checks all sixteen registration
records and safe overflow without changing its original dispatch/ABI oracles.
Neither test measures physical CPU percentages or accesses the device.

Core 2.6.1: banks of up to 32 modules. `tests/test_core_st_machines.c`
registers sixteen parameter providers (2.6.0 fails at the fifth);
`test_st_native.c` routes twelve native subscribers where only the eleventh
wants an operation, and a 33rd falling back to the full traversal;
`test_st_modules.c` binds 32 modules; `test_st_smz_extensions.c` refuses 33;
`test_st_native_routes_emu.py` and `test_st_native_service_emu.py` cover the
32-bit routes (the latter: no case costs more instructions than 2.6.0). `test_st_lfo3_provider_slots_emu.py
--core <build> --bank <bank with SY MnM, POLY, Chorus, COMP> --reference-core
<2.6.0 build> --out <json>` places the bank's four providers first, runs
LFO3's real initializer and checks its ten labels; on 2.6.0 they read ERR.
SP 1.6.1: `test_st_sampler_natives_emu.py --core <build> --out <json>` runs
the selection getters the sample list uses (held trig, live REC) on OS 1.42.
ARP 1.10.8 / LFO3 1.3.4: `test_st_arp_quicksave_emu.py --core main.bin
--bank <bank> --out <json>` covers FUNC+YES / FUNC+NO (see the ARP README).
ARP 1.10.8: `test_st_arp_view_emu.py` adds `shown_track` (FUNC + YES passed
to native; the pages drawn for the track shown while TRK is held). It runs
before the long-gate `arp_frame` case noted below.
ARP 1.10.7: `test_st_arp_native_stack_emu.py` checks edits beneath permanent
mute in both opening orders and on both pages, plus track changes before a tick,
cancelled step holds, native navigation and other-window ownership. The same
native-stack cases also run through retained/reentrant view fixtures.
Core 2.0.3: `test_st_chorus_ui_emu.py` targets OS 1.42 and checks selected-model
popup labels for every Chorus control, stock/filter labels and native fallbacks,
in addition to metadata, values, codecs, pages and dials.
Chorus 1.3.8 adds the page reload (page key + NO): through the core's native page
BEGIN/END and the FX decode notification, a reload of page 25 restores the saved
settings; REVERB page 1, other page actions and failed decodes change nothing.
Sample Manager 1.3.6: `test_st_manager.c` (regression `sample-manager`) checks that
FUNC+YES on a folder or ".." starts no audition, and still does on a sample inside.
Recorder 1.6.1: `test_st_recorder.c` (regression `recorder`) checks that the page
keys are taken over the Recorder, its naming editor and its track popup, and stay
native elsewhere, each release with its press.
SP 1.6.5: `test_st_sampler_ui.c` (regression `sampler-ui`) stops SLICE's LEN at
GRID slices for every GRID, and turns a higher LEN down from there.
SP 1.6.4: `test_st_sampler_ui.c` (regression `sampler-ui`) stops SLICE's SLCE at
GRID's last slice for every GRID, and turns a higher SLCE down from it.
ARP 1.11.4: `test_st_arp_runtime.c` checks the RANGE labels -3..-1, 1..4.
The 2.0.3 validation with Unicorn 2.1.4 also found CPU exceptions in the broad
`test_st_arp_view_emu.py` (the long-gate `arp_frame` case) and
`test_st_patchers_emu.py` (`probe_modulation`, native PC `40097b3e`). Both
failures reproduce on the unmodified remote-main build; these two suites are
not counted as passes. The focused ARP/mute/reentrant, Chorus UI, safe-boot,
native ABI/mixer and full-catalog cases run separately.

Core 2.12.2: `test_st_machine_frame_tail_emu.py <core build>` executes the
linked `core_machine_frame_tail`, which now makes the parameter sender's first
rejection (no extended machine, inactive sender, closed gate 43bdd824, no
digital type with bit 6 set) before calling C. Each rejection must restart the
sender record and count the block; an accepted block calls the snapshot with
D3; A0 is the displaced native pointer and nothing else changes. The host
`test_st_parameters.c` runs its closed-gate blocks through the same contract;
a rejected block no longer adds sender time to telemetry[1].
`test_st_fast_paths.py` follows 2.12.2's layout of `core_native_type` and
`_src_type`: the native replay falls through the first interest test, and the
track checks after it branch back to it; the same bytes and branches are
pinned.

Core 2.14.0: `test_st_native_hooks_emu.py <core build>` runs the linked
core's startup, host API 5 and bind with a native list of its own and checks
the three observe-only bridge sites (PUBLISH 0x400a4b56, TYPE 0x400a4c46 and
0x400a4d0e): the file holds the linked bridges; after startup and bind a site
holds the bridge exactly while its operation byte is nonzero and mod.json's
stock bytes otherwise; after host API 5 a site whose byte is nonzero holds the
bridge and a site whose byte is 0 keeps what it held (no unlink at run time);
no other byte around them changes; and `core_event_publish` runs only when a
site changes. It fails on 2.12.2, which never unlinks, and on 2.12.3/2.13.0,
which unlink at run time.

Core 2.15.0 / System info 1.3.1: `test_st_audio_meter_emu.py --cfbench
<cfbench>` assembles the AUDIO meter (`audio-meter.s`) alone and drives
`audio_enter`/`audio_exit` block by block with the mailbox and DTIM0: a valid
request arms the timing, blocks under the sample cursors' query are still
timed, the timing lapses after its last armed block, and every untimed block
followed by a request starts a new epoch, which the replies carry.
`test_st_system_info.py` checks that every reply adds to the window, a window
without one holds the reading, epochs, the mailbox turn (owner bit 8), and a
cursor query left behind by a closed sampler page, which it collects;
`test_st_pool.c` (the regressions' `project-pool`) checks that the cursors
leave System info its turn.

Each suite takes its input files from environment variables or arguments. A
test whose input files are not given is skipped, not passed: say which ran.
Firmware files never go in this repository.

The full LFO3/MSKIP installation regression executes native ColdFire
MAC-with-load instructions. Set `LIBUNICORN_PATH` to a Unicorn build with
that support; generic 2.1.4 raises an exception at the native MAC instruction.
The stock-stream test itself uses ordinary integer instructions.

## Syntakt

`test_st_pitch_emu.py --core BUILD --bank BANK --out REPORT` runs the
linked pitch site, the real Microtune and POLY initializers, and the real
core route and owner publication. It checks pitch edits, native register and
branch replay, callback gating, independence from native interests, and
detune across grouped voices. The owner map models a POLY group commit and
the fixture supplies preference records. It reports executed instructions
per block and during IRQ exclusion. Physical CPU percentage requires
measurement on the instrument.

`test_st_chain_fast_cfbench.py --core BUILD --cfbench CFBENCH` runs
`mods/chain-fast-st`'s overdrive and filter against the stock routines of the
build's own AUDIO image in analog-emu, block after block with random rows, types,
drives, trigs and signals: outputs and every state word equal, every shortcut taken,
its initializer refusing other bytes, and the instructions of each case. It plays SY
SWARM and SY CHORD (`tests/st_voices_check.c`) the same way, from the stock's own voice
setup and update, and fails if what it compares is mostly silence. The
regressions run it when the bank holds the module and `CFBENCH` is set.
`test_st_stereo_natives_emu.py` runs its chain check with and without that module,
and beside a filter module with tracks that go stereo, mono on another setting and back,
the voice tail of mono and stereo tracks, and the gain passes of
`<syntakt/voice-gain.h>` with the parameter row's copy, against the natives.

`test_st_sram_code.py` runs `mods/sram-code-st`'s AUDIO initializer in Unicorn with
invented tables and invented code: the three tables moved word for word, their readers
given the new addresses and look-alikes kept, the windows filled, no other SRAM
written, a changed stock instruction left alone. It needs an m68k GCC
(`SGDK_BIN`) and no firmware. The regressions run it when the bank holds the module.

`test_st_filters_cfbench.py --core BUILD --cfbench CFBENCH` builds
`mods/filter-st`'s AUDIO side and runs it in analog-emu, which models the EMAC,
after the build's own AUDIO image: every type's instructions against the stock
types', responses and effects against their formulas, COMB's tuning and decay,
what FOLD and CRSH alias, overflow, tails, silence,
the step at a change of type, the stock types word for word, BASE/WDTH's Q (cost,
both peaks, slopes, levels), and stereo tracks against two mono runs, also with `mods/chain-fast-st` beside it, which must
give the same words when a track goes from a stock type to a new one and back. `test_st_filters_emu.py` runs its MAIN module over the
stock image (`SYNTAKT_STOCK`): TYPE's range, labels and curves, stock pictures
unchanged, refusals, and the OS's Sound decoder. `test_st_filters_q_emu.py --core
BUILD --bank BANK` runs Q on the build's own core and bank: the OS's page
constructors, the knob, the native lookups, text, setter and Sound codec, and the
byte published to AUDIO, with POLY's groups in both module orders. It also draws
whole FLTR pages with the OS's routines and pictures (`st_filter_pages.py`): the
stock types' pages stay the stock's, the 15 new icons differ, RESO's icon and peaks
grow and stay in their places. And it turns TYPE through its order, with every
other parameter's step equal to the stock's. `--show FILE.png` writes the pages.
`test_st_audio_init_emu.py
--core BUILD --bank BANK` runs the core's real AUDIO installer: machines
published, initializers run once in order, and bad lists or checksums install
nothing. The regressions run all four when the bank holds the module; the
first needs `CFBENCH`.

`test_st_microtune.py` compares the factory tables and interpolation against
an independent reference. `test_st_microtune_module.py` checks SETTINGS,
preference records, whole-group selection, signed pitch excursions and the
A4 anchor with the compiled ColdFire module.

`tests/test_st_stock_stream_emu.py --core BUILD --out BUILD/stock-stream.json`
executes the actual boot replacement, native sender loop, target page/wave
code, task release hook and native CPU2 descriptor parser. It compares all
64 five-second samples byte-for-byte, split-page cases, an optional machine
batch and a disabled pool-service image. It verifies code preservation, exact
CPU2 pointer agreement and scratch release, with poisoned freed memory.
It also checks that a successful stock transfer leaves exact peaks in RAM for
the first display, with zero further disk reads and no cache when the pool
service is absent.
Core 2.1.1 also requires the bank file holding the machine batch's AUDIO section
to be freed exactly once, by the same hook, after its pages reached the
receiver. `tests/test_core_st_trial_boot.c` (the regressions' `trial-boot`)
checks the loader's side: MAIN's part in a block of its own, the AUDIO section
intact in the file until the release, and the whole file kept when that block
cannot be allocated.
Core 2.10.0: `tests/test_core_st_factory_erase.c` (the regressions'
`factory-erase`) runs the `/mods` route, the stage completion and the slot
storage on a sparse card: `/mod-status` words 27/28, malformed requests that
erase nothing, banks only, samples only, both, a failed write or readback that
fails the close, and a card without the HZFS windows. `mods-route` runs
`tests/test_core_st_files.c`, the route and staging test, with them.
`tests/test_st_mods_cli.py` covers the `erase` command.
Core 2.2: `tests/test_st_pool_service.c` (the regressions' `pool-service`) maps the
pool's new addresses and checks that the AUDIO companion installs the service at
`4404ff50`, publishes its descriptors and writes the channel table into the ABI
directory, and that a corrupt or misplaced service publishes nothing.
Samplers 1.6.2: `tests/test_st_cursor_publish.c` (the regressions'
`cursor-publish`) checks that `st_machine_cursor_publish` finds the cursor
record through that directory at both service places (`4404ff50`, and
`42100750` before core 2.2), ignores a record left at the old fixed address,
and publishes nothing without the directory, the record or a matching table.
Samplers 1.6.3: `tests/test_st_sampler_update_emu.py` (Unicorn and the m68k
compiler; without them SKIPPED, exit 2) runs the four update entry points for
three blocks each, with a fresh row and a stand-in for the stock update. The
row's word `1a` (control 6, the native drive's mix) must be 0 afterwards and no
other word changed, the track's eight controls must be the row's as found, and
the stock update must be handed the row as found. `--audio <folder>` builds
another copy of the AUDIO sources: the 1.6.2 ones fail the first check.
High RAM (Recorder 1.4.3): `tests/test_units.py`
(`test_high_ram_windows_stay_in_the_retired_blob`, no firmware) checks that
`<syntakt/high-ram.h>`'s windows stay in the retired blob and clear of the
resident core. It also checks that the core still replaces the builder's call and the
sender's blob reads, and that the Recorder takes its window rather than the heap.
`tools/study_st_main_high_ram.py --stock "$SYNTAKT_STOCK"` walks the stock
MAIN code and fails on any value in the area it cannot explain (static only).
The recorder host tests (`recorder`, `recorder-post-take`) map that window at
its own address.
MD KIT 0.3 / SY MnM 0.8.2: `tests/test_st_kit_sound.c` (the regressions'
`kit-sound`) maps the playing-Kit pointer and the 128 live Kits and checks
`<syntakt/kit.h>`: a track's machine at `+a2` and values at `+14 + 2 * slot`,
nothing without a live Kit, and the answer following the pointer to another Kit.
Core 2.8: `tests/test_st_wavetable_access.c` (the regressions'
`wavetable-access`) maps the ABI directory and checks
`st_machine_sample_wavetable` (kind `0x81`, 1 to 64 waves of 4088, every other
slot 0) and the level-major layout of wavetable.h. `test_st_pool_receiver.c`
and `test_st_pool.c` cover bit 9 of COMMIT/ALIAS, kinds that must match, both
bits refused, boot and live loads; `test_st_manager.c` the `WT ` rows (and,
from core 2.17.2, the audition's kept catalogue: one copy keeps nothing, two
are opened once, a changed or unreadable header opens again, closing frees it) and
`test_st_storage.py` fsck, the listing and the C and Python constants.
`tests/test_st_hzfs_v3.py` (the regressions' `HZFS v3 catalogue (SDK)`)
checks the draft catalogue version 3 in the SDK on an in-memory device with
`/hz4k/<unit>` paths: pack and unpack with runs and folders, refused headers
and run tables, `problems`, allocation (first hole that fits, else largest
holes, at most 64 runs, both copies, a v2 copy counted in units), `put`/`get`
of mono, stereo and split files, a refused fragmented upload that changes
nothing, id reuse after 7ffe, the v2 to v3 migration (data in place, tails
freed, backup, folders kept, idempotent) and an interrupted one completed.
Core 2.18.0 reads version 3. `test_core_st_storage.c` (`hzfs-storage`) checks
a blank zone made version 3, put with the record's room, removal, a file in
three runs read and CRC-checked, `core_hzfs_sector` and `core_hzfs_map`,
CRC-valid run tables that must not mount (an overlap, an unknown file, too
few or too many units, reserved words, next id, unit size, a first run
below the data zone), 64 runs accepted and 65 refused, id reuse when next is
`7fff`, a version 2 copy beside a version 3 one, and the `/hz4k/<unit>` route
(its guards, the card's last unit, malformed numbers). `test_st_pool.c`
(`project-pool`) boots a version 3 file split in two runs: boot pages, its
`WAV1` record at the end of its units (written once, found on the next
boot), the map's UI reads across the runs and a live load. `test_st_recorder.c`
saves into a version 3 library after an extra run, with ids exhausted (id 1
reused), and checks that with host API 29 the save is refused with nothing
written.
The core does not read version 3 yet.
`tests/test_st_wavetable.py` (the regressions' `wavetable converter and
transfer`) checks the converter against its own DFT (band limits per level,
no DC, raw steps, 64 of 100 waves, remainders, mixing, names and messages)
and `put`/`get` on an in-memory device (folder v2, `wavetables` created once,
`--wavetable`, level 0 back). `js/test/wavetable.test.ts` checks that
`js/src/wavetable.ts` gives the Python's bytes and messages
(`js/tools/wavetable_vectors.py` writes its vectors).
SP WAVETBL (`mods/wavetable-st`): `tests/test_wavetable_st.py --cc <clang>
--out <folder>` (the regressions' `SP WAVETBL engine/reference`) builds
`engine.c` for the host with `tests/wavetable_st_host.c` and requires the same
samples and state as `tests/wavetable_st_reference.py` over 12 random
scenarios of 400 blocks, plus the pitch and level tables, `tables.h` equal to
`tools/gen_tables.py`, the descriptor and ANIM timing. It also builds `audio.c`
with `tests/wavetable_st_audio_host.c`, the firmware boundaries substituted:
after four updates on fresh rows, row word `1a` (A.POS, the native drive's
mix) is 0 and every other word as found, while osc 1 and the stock update got
A.POS; it fails on 0.1.0.
`tests/test_wavetable_st_cfbench.py --cfbench <cfbench>` counts one track's
block on analog-emu's ColdFire (instructions only) and requires `osc.s` to give the C
loop's samples and state (`tests/st_wavetable_same.c`, 3,072 blocks). Core 2.8's tempo alias:
`test_st_parameters.c` (every index 8..23, publication on a tempo change
alone) and `test_st_smz_extensions.c` (accepted at 8..23 only).
SP WAVETBL's SYN pages: `tests/test_wavetable_st_page_emu.py --stock <OS 1.42>
--bank <bank> [--out <folder>]` (the regressions' `SP WAVETBL SYN pages
(Unicorn)`, with `SYNTAKT_STOCK`) runs the bank's `wt_draw`/`wt_idle` on the
stock fill/pixel routines with a real converted table; text is a boundary
(recorded; drawn by the test in the PNGs). Core 2.8's cursor records:
`test_st_pool_receiver.c` (records 8..15, query 6 with 64 words) and
`test_st_wavetable_access.c` (the record found through the directory);
UI API 9: `test_st_pool.c` (every level read back from the card, any slot's
frames read back, a stereo sample's L, the cut at the end, errors).
`tests/test_wavetable_st.py` also runs 8 plain-sample scenarios (mono and
stereo, more than 64 waves, a few, less than one), and the page test a plain
sample drawn from 64 card reads, EMPTY SLOT and SAMPLE TOO SHORT.
The page test also drives the module's input: the SLOT list, NO reverting
and clearing a new lock, FUNC + a knob's stops, and SYN + NO (each control
of either page but SLOT edited to its default, the reload message shown
again; nothing on a repeat, a release, NO alone, a trig held or a page
already at its defaults).
SP GRAIN (`mods/grain-st`): `tests/test_grain_st.py --cc <clang> --out
<folder>` (the regressions' `SP GRAIN engine`) builds `engine.c` for the host
with `tests/grain_st_host.c`: no read outside the sample (400 random
scenarios of 300 blocks between full-scale guards, mono and stereo samples,
every mode, pitch, direction, spread, pan and size), headroom with seven
full-scale grains in phase, AMNT 1..7 in every mode and at most 4 with PAN, the
5 ms fade of the grains past 4 when PAN goes up (no gain step), OSC 127
frame-exact with no gap
or overlap, SYNC 1/16 at 120 BPM every 6000 frames, RAND DENS 0 silent, PAN 0
mono (R equal to L), PAN and DIR spread, SCAN's rate and wrap, pitch and the
triangle window, the display marks and the playhead; the descriptor; and `tests/grain_st_input_host.c`, the
input module's init with the service version `core_modules_bind` grants its
subscriptions (2: view events, no PRE), and refused with 1 or UI API 6; FUNC
+ a knob's stops (TUNE octaves, SIZE's round durations, SCAN, FADE down to 1,
DIR, POS, DENS by quarters and by SYNC division), AMNT and MODE by choice
with 16 raw steps a detent, SAMP left native; and `tests/grain_st_audio_host.c`,
the AUDIO glue (audio.c) with only its firmware boundaries substituted: a
trig leaves the output ramp full and AENR (row word `0x41`) as it comes, and
PAN going up with seven grains keeps the track mono until no more
than four sound.
`tests/test_grain_st_cfbench.py --cfbench <cfbench>` first runs grains.s
against engine.c's C runs on analog-emu's ColdFire (2,000 random runs of
the eight kinds, interpolating and whole-step, every accumulator word and
the cursor equal), then counts one track's block of grains by scenario,
AMNT, mono and PAN, mean and worst block (instructions only); it also runs
grains.s's job lists against `grain_jobs_c` (1,000 random lists).
`tests/test_grain_st_natives_emu.py --core <core build folder> --cfbench
<cfbench>` runs SP GRAIN's tail (`tail.c`) against `grain_output` and the
native ramps 400045a0 / 400049f4 of that core's AUDIO image in analog-emu,
word for word (2,000 cases, mono and stereo, four MACSR modes, ACC0 set or
clear), and counts both. Like the stereo natives check it is not part of the
common regressions: run it with a core build and cfbench. `test_units.py`'s
`test_grain_added_to_a_bank_changes_nothing_else` covers the regressions'
`--grain-added`. SP GRAIN's SYN pages: `tests/test_grain_st_page_emu.py
--stock <OS 1.42> --bank <bank> [--out <folder>]` (the regressions' `SP GRAIN
SYN pages (Unicorn)`) runs the bank's `grain_draw`/`grain_idle` on the stock
fill routine with a waveform cache entry, a cursor record and display marks
as fixtures; text is a boundary (recorded; drawn by the test in the PNGs).
SAMP's list and the knobs are not covered by an emulator test.
Core 2.11's display marks: `test_st_pool_receiver.c` (tracks 0..7, a null
publish clears, query 6 answering 144 words under one checksum) and
`test_st_cursor_publish.c` (the record `{454c4d01, fn}` found through the
directory, nothing on an older core); UI API 10's `marks` in
`test_st_machine_input.c`.
Core 2.14's version 2 pool record: `test_st_pool.c` (the regressions'
`project-pool`) writes keys from the real HZFS catalogue, binds them at boot,
deletes a sample (its slot is retired and reads MISSING, its key kept across
a later write) and uploads it again (a new id; the next sync loads it), reloads
the saved record, shares one transfer between two positions, starts the
library again after an erase (a key finds no file of another body), converts
a version 1 record whose 1..64 are stock and whose file exists, keeps version 1
for a missing file, a remapped 1..64, an unreadable library or stock in
65..128, and checks the record's CRC.
Disk, heap, semaphore, notification and mailbox delivery are boundaries, not a full
RTOS boot or hardware validation. The host project-pool fixture additionally
covers empty/oversized headers, missing disk, read/allocation failures, exact
stock peaks after release, lazy HZFS CRC refusal/retry, source changes during
partial scans, HZFS mono/stereo boot/runtime behavior, and HZFS waveform-record
reuse, corrupt records, write failure, occupied padding and extent bounds.

`tests/test_st_stock_blob_emu.py --stock OS1.41.syx --stock OS1.42.syx
--out out/sample-memory/reproduction.json` reproduces native sample writes
into the resident core's RAM window. It runs the actual stock constructor and
memory copies with sample-read/heap fixtures and shared DDR alias backing.
Five cases per OS cover 16/17/64 five-second samples and the exact first
overlapping frame. This is an investigation test that expects corruption,
not evidence of a fix, full boot or hardware behavior. See
[the findings and scope](STOCK-SAMPLE-CORE-OVERLAP.md).

`tests/test_st_view_cleanup_emu.py --before old-core/main.bin
--after new-core/main.bin --bank bank.smz4 --out report.json` executes native
close and full deferred cleanup with synchronous visibility/compose/tick.
The same bank with the old core must lose a nested close request and leave
a closed ARP node blocking re-entry; a new cleanup request recovers it. The
new core must preserve the request and return screen/blue keyboard without
a modifier key. It checks digital/analog, POLY, retained owners and removal
of mute while staying on ARP, including a complete-call instruction equality.
For that equality, the negative control must differ only in the cleanup site:
restore the 18 stock bytes at `401010f0` in a copy of the current MAIN and use
it as `--before`, beside the current `verification.json`. An older complete
core can reproduce the behavior, but other code changes affect its total cost.

`tests/test_st_arp_reentrant_view_emu.py --core main.bin --bank candidate.smz4
--before old-1.10.3.smz4 --out report.json` executes native push/visibility,
synchronous compose and the actual core tick, including real base View
construction/destruction. The timed auto-popup model is idle and LCD work
after the tick is a boundary. Normal entry must select the page before the
nested tick, then pass both pages, wrap/reopen, both fallback subpages and
the existing native mute/retained-owner suites through this same flow.
Delivered 1.10.3 must reproduce its blank normal opening. No device access.

`tests/test_st_arp_retained_view_emu.py --core main.bin --bank candidate.smz4
--before old-1.10.2.smz4 --out report.json` reproduces mute/TRIG wrap with a
native shared owner retaining a closed view beyond stack removal. The new
session must paint blue through the actual LED-frame gate/walk without
releasing the old owner or pressing a modifier; delayed destruction must
preserve new settings and held keys. Native manager key traversal, shared
copy/refcounts and removal execute linked code. Model/panel IO, unrelated
LED handlers and base construction are boundaries. No device access.

TRIG/ARP focus regression: `tests/test_st_arp_mute_emu.py` checks native
page forwarding under mute, focus/step-release ownership and before/after
MAIN instruction counts. Give `--core main.bin --bank candidate.smz4
--before baseline.smz4 --out report.json`; the baseline for ARP 1.10.1 is an
unmodified bank from the same current-main revision.

`tests/test_st_arp_native_stack_emu.py --core main.bin --bank candidate.smz4
--out report.json` runs native MainScreen publication, shared ownership,
manager insertion and draw traversal with the contextual core DRAW bus.
It checks both ARP pages, blue LEDs and step taps, fallback opening and
mute-first creation beneath native mute, on digital/analog tracks with/without
POLY. It validates both list directions and native mute removal, restoring
the ARP keyboard without another allocation. `--mute-before` requires the
1.10.1 delivery to reproduce its mute-first blank screen.
Optional repeated `--before` inputs are the earlier blank 1.9.1/1.9.2
deliveries, which must reproduce the inactive ARP state. Both suites need
the linked bank `.work/main.elf`, matching core verification report and the
ColdFire-capable Unicorn library. No device access occurs.

The LFO3 activity fixture models the skipped Chorus initializer's real
PAGE_LAYOUT-only native interest. Otherwise a normal bank's uninitialized
Chorus callback defaults to every operation and fabricates an LFO subscriber;
this reproduces on unmodified main too. The original inactive-route, live
activation and missed-update negative checks remain required.

The Syntakt's suites (`tests/test_st_*`, `tests/test_core_st_*`,
`tests/test_syntakt_secondary.py`) and the regressions that run them all on a
build folder are in [SYNTAKT-BUILD.md](SYNTAKT-BUILD.md): the commands, the
toolchain they need, and the emulator checks.

```bash
python tests/test_units.py        # needs nothing; always run it
python -B tests/test_st_playhead.py --cc "$LLVM_MINGW_BIN/i686-w64-mingw32-clang.exe" # Windows x86; no firmware
python tests/test_st_fm_recipe.py --digitone Digitone_and_Digitone_Keys_OS1.44.syx   # FM TONE's recipe
python -B tests/test_st_playhead_emu.py --bank <bank with playhead-st> --stock "$SYNTAKT_STOCK"   # Unicorn
python tests/test_md_st.py        # the MD machine: $LLVM_MINGW_BIN; Unicorn step also $SGDK_BIN; EMAC step also $MD_CFBENCH (analog-emu's cfbench)
```

`python tests/test_st_fm_same.py --reference <revision>` is the same for FM DTONE's
AUDIO code: `operators.s` against the imported kernels on random and extreme
states, then both versions' engine through random scores, output and state. It
needs `mods/fm-tone-st/imported`, `$SGDK_BIN` and `$CFBENCH`.

`python tests/test_md_st_same.py --reference <revision>` is for a change to MD KIT that
must not change its sound: it builds the voices of that revision and of the tree as the
bank does, with the EMAC, plays each through the same random notes and knob turns in
analog-emu's cfbench ($SGDK_BIN and $MD_CFBENCH or $CFBENCH), and requires every
32-sample block to be equal. It also prints each voice's instructions a block, before and
now.

`test_md_st.py` also runs `tests/md_st_note.c` (MD KIT 0.5.0): the note's pitch on
every voice. C4 is the word itself, voices without PTCH do not move, a clear tone moves
by the interval from the trigger and while it sounds, PI-RC and CC end where PTCH does,
and a track's note leaves another track's voice alone.

`test_md_st.py`'s EMAC steps also run md.c's TRX output stage
(`tests/md_st_trx_out_bench.c`: linear resampling, half scale and the DC
blocker) on a 60 Hz sine: no line at the 1.5 kHz block rate or its harmonics
within 90 dB of the sine (MD 0.4.1's per-block DC blocker left them 50 dB under it). The same bench runs the
PI voices' DC blocker (`md_voice_filter_highpass`, `md_voice_filter_gain`): no line
at 6 kHz ± 60 Hz within 90 dB (0.4.1 moved it once in eight samples).

Its spectrum test (`tests/md_st_voice_spectrum.c`) holds PI-BD, MT and ML, whose
bodies run at 11,025 Hz, only one way from 5.5 kHz up: no band more than 2 dB over
mdkit's (`ONE_SIDED` in `test_md_st.py`). A negative control renders PI-ML with
MD 0.4.1's straight lines between quarter-rate words and must be refused.

`test_st_playhead_emu.py` runs the stock sequencer code at playhead-st's five
sites in Unicorn with the module's real `playhead_seq_set` and stubs: the two
trig pushes (`4008cf00`, `4008cf14`), the mid-pattern trig push (`4008c204`),
a whole tick's UI copy loop (`4008d166..d1d2`) and the accessor of the step
the trig LEDs show (`4008b734`). Forwards equal to stock,
registers, pushed arguments and memory; backwards the step mirrored to
`length - 1 - step` (a step at or past the length as it is), in both length
modes and every track; the sites in with the first backwards track, out with the last;
a changed context refused with nothing written. Then the other modes through
`playhead_step`: pendulum without an end twice, random over every step, walk
one step either way, Anchor alternating step 1 with the remaining steps,
Stutter repeating every fourth visited step twice, Fold retracing its
outside-to-centre traversal, and Walk+ with 60/20/20 forward/stay/backward
probabilities; one step per count for the UI copy, the trig and the
LEDs. Then TRK + UP / DOWN through the real key handler: the selector opens
on the current mode without editing; navigation and repeat do not apply;
YES commits to the captured track/kit and calls native `KitActive::kitChanged`
once, NO cancels, confirming the same mode makes no edit, context changes
cancel and keys/encoders cannot leak into the underlying view. Native Bitmap
construction and masked blit execute on the real OS code: all nine icons,
text regions, centered mask, selection inversion and cached draws are checked.
The real singleton getter, redraw request and compose gate also execute:
each open/navigation/confirm/cancel press must set the embedded controller's
dirty flag without modifying its root owner. Version 1.2 reproduces the
missing request as a negative control. Incremental cursor updates are compared
against full frames over 36 transitions and limited to the two affected rows;
instruction counts include the native blit and exclude underlying native
screen composition, RTOS scheduling and real kit-mirror IO.
Then the saving (`persist.c` through the Sound metadata bus): the
modes in a known kit slot's free tail on KIT_ENCODE and back on KIT_DECODE,
unknown slots never written, kit copies through a buffer, a changed buffer,
NEW, PROJECT_NEW, a damaged record, each pattern's own kit, the sites
following the modes. Then the header icon (`playhead_draw`, DRAW | VIEW, on a fake MainScreen,
the stock tempo split): each mode's pixels inverted, two columns left of
the metronome and centred on rows 56..62, for three tempos, nothing else, and nothing for FORWARD, another view's
layer or a MainScreen not on top.

`test_st_playhead.py` compiles the production step selector for the Windows
x86 host with explicit native RAM and patch-write doubles. It exercises all
nine modes over lengths 1..64, thirteen tracks and both scale modes, repeated
reads, native wraps, mode starts and length changes, including the two-step
cache ambiguity. It needs no stock file. The five original preimages are
provided and their context CRC is deliberately bypassed in this host test;
only the stock Unicorn differential verifies those firmware boundaries.

`test_st_playhead_cfbench.py` executes the real bank's register-ABI step
helpers and UI-copy hook on analog-emu's ColdFire interpreter. It compares
outputs against a bank built from the initial implementation, counts start,
advance, cached and peek instructions, and verifies C callee saves and the
entire EMAC context. The UI fixture supplies the native registers and an RTS
at its continuation; the stock differential independently checks that hook
inside the real native loop. Six tick copies per step exercise the paired
cache. Counts exclude the measured probe overhead and are not hardware cycles.

```bash
python -B tests/test_st_playhead_cfbench.py --reference-bank <reference bank> \
    --bank <optimized bank> --cfbench "$CFBENCH" --out out/<new benchmark folder>
```

This uses the same `SGDK_BIN`, `ELEKLOADER_CROSS` and `GCC_EXEC_PREFIX` as bank
builds, and needs no stock firmware. A baseline with the new modes is required
for a nine-mode comparison.

### 128 steps (seq128-st)

```bash
python -B tests/test_st_seq128_emu.py --stock "$SYNTAKT_STOCK" --sgdk "$SGDK_BIN"   # Unicorn, several minutes
```

Builds `mods/seq128-st` with the step service it shares with Playhead and
core 2.17's Data objects, and runs every code site over the stock MAIN in
Unicorn, with the firmware's UI accessors and guarded callees answered by
Python: the sites in and out, each sequencer site stock while no track is
past 64, the scale menu, the halves and their swaps, PAGE, the LEDs, the
stock image guards, the records and 158 lanes, the store (scan, working copy,
catalog, project files, a moved or swapped project, catalog version 2),
Transfer, the project manager, copy/paste/clear of patterns, LFO3/ARP lanes,
pattern mode and the event log. The list is in the mod's README. The common
regressions run it when the bank has `seq128_module` and `SYNTAKT_STOCK` is
set. POLY's chord step is in `tests/test_st_poly.c`.

### Recorder MAIN LR stereo capture

`tests/test_st_recorder_capture_cfbench.py --reference-bank BANK_1_2 --bank BANK_1_3
--cfbench CFBENCH --out OUTPUT_DIR` executes real callbacks and assembly kernels
in analog-emu. It compares PCM, meter/take peaks, state/clock and correction
banks; checks complete physical EMAC preservation, PCM-kernel ABI, PRE/POST,
zero/nonzero gain transitions, 47-frame tails, ARMED/threshold transitions,
2,048 randomized mono/stereo blocks and 512 integer-oracle kernel vectors. Negative controls
must detect corrupted PCM/correction. Callback instruction counts exclude setup
and are not physical CPU percentages. No instrument is accessed.

The common regressions include the post-take owner/UI tests: reopening a
retained take from PLAY issues STOP, retains PCM/trim and reenters reduced audio;
PLAY remains consumed and FUNC+NO restores full processing.
Recorder 1.4 adds 108 early manual STOP cases across all nine lengths,
mono/stereo, transport states and STOP/FUNC+STOP. They check reduced-mode
eligibility before the next UI tick, unchanged PCM/length, one native STOP
only, repeat/release handling and normalization/PLAY gating.
Recorder 1.4.3's host test also checks FX TRK (mono (L+R)/2 and stereo L/R
of the FX ADC pair, no monitor, after TRK12, in the capture differentials)
and the knobs' travel: 16 raw steps per choice, 4 per THR unit or trim pixel,
partial travel dropped on reversal, another knob or a key, batches capped.
See [RECORDER-CAPTURE-CPU.md](RECORDER-CAPTURE-CPU.md).

## Digi Mono

SY MnM 0.6 replaces FM+STAT/PAR/DYN with De-Pattern's algorithms. Run
`tests/test_st_fmplus.py --cc CC [--os MONOMACHINE_OS]` for the 120-case pinned
float32 DSL comparison and 12,288 split/native-wide arithmetic/resampling
blocks. Its `--arithmetic-only` mode is explicit in the common suite; the full
DSL sweep is reported separately. The original comparison bench now accepts
`--suite fmplus` (27 cases). See [the FM+ port](../mods/digimono-st/fmplus/README.md).

SY MnM 0.8 adds De-Pattern's DPRO WAVE, DDRW and DENS. They need the owner's
Monomachine OS (`mods/digimono-st/dpro/import_tables.py MONOMACHINE_OS` writes the
git-ignored tables first; `--check` compares with `tables.json`).
`tests/test_st_dpro.py --cc HOST_CC --os MONOMACHINE_OS [--os-rate 2] [--44k]`
checks the pitch words and every integer increment against upstream `exact.py`
(at 48 kHz blocks with the same 147/160 scaling), then 16-frame cases of the
port against the pinned float32 DSL at 60 dB or more (206 at 48 kHz, 215 with
`--44k`, which also covers the WPM sweep).
`tests/test_st_dpro_cfbench.py --cfbench CFBENCH --out OUTPUT [--44k]` compares the
EMAC build with the split integer build on analog-emu (PCM, voice state, EMAC
registers) and records render instruction counts, not CPU percentages. The
common suite's `test_st_digimono.py` runs the three types through the adapter.
See [the DigiPRO port](../mods/digimono-st/dpro/README.md).

SY MnM 0.9.0 (eight tracks of any TYPE) adds ColdFire assembly to the
interpolator and WAVE's decimator (`dpro/interp.s`, `dpro/decimate.s`), which
`test_st_dpro_cfbench.py` assembles beside the target build; DENS uses the
kernel by default (`--dens-fixed` checks 0.8's 256 fixed phases). FM+'s
operators (`fmplus/ramped.s`, `carrier.s`, `feedback.s`) are checked by
`test_st_fmplus_cfbench.py` at 48 kHz. ENS's voice loop (`mono2k/ens-voice.s`)
has its own check: `tests/test_st_ens_cfbench.py --cfbench CFBENCH --sgdk-bin
SGDK --out OUTPUT` runs it against the C loop it replaces (`DM_ENS_C`), 1,200
blocks of four voices with random controls, OFF voices and retriggers, PCM and
phases. The full-firmware AUDIO measurements and their harness are in
[SY MnM's work log](../mods/digimono-st/WORK-0.9.md) and
[tools/mnm-profile](../tools/mnm-profile/README.md).

The ColdFire decoder checks EXTB.L D0..D7 before LEA's overlapping mask in
both Python and TypeScript. Positive tests cover all eight registers; the
adjacent invalid LEA An remains rejected. No audit rule or compiler flag
was relaxed for the FM+ build.

The original-Monomachine calibration bench is documented in
[`tools/monomachine-reference`](../tools/monomachine-reference/README.md).
It is separate from the port's exactness tests: it needs the owner's Monomachine
OS 1.32B and a built DSP reference. Its numerical analysis tests run without
firmware using `python tests/test_monomachine_compare.py` in the research venv.
`complex_compare.py` adds 88 cases in eight complex engines: unison/subs/PWM,
ENS intervals/chorus, VO vowels/consonants, SID waves/RING/SYNC and all three
FM+ families. `python tests/test_monomachine_complex.py` checks its band-power
metrics, stereo/silence handling, gain-response calculation, transient-preserving
A/B normalization and explicit fixtures without any firmware input. Reanalysis
may reuse hash-verified captures; the linked DSP/native generator sources and
every parameter/event must match.
The ENS extension adds 149 octave/control/chorus/retrigger fixtures and 28
separate shape cuts, with per-note gain anchors. `ens_model.py` checks hashed
original captures and infers duty/blend from same-note harmonic ratios, then
validates 22 independent response cuts, excluding repeated grid settings.
Numerical tests cover width/blend
inference, invalid inputs, the five-octave grid and stereo captures. Original
DIST, the entire chain and the fixture set must also match for capture reuse.

The standalone Digi Mono port test runs all fifteen types through the real
adapter/DSP, checking PCM/state against the engine, UI labels and chord names,
TYPE transport, backend re-entry, independent tracks, pitch and AMP sleep.
Only firmware service boundaries are doubles; it does not boot a Syntakt:

```bash
python tests/test_st_digimono.py --cc "$LLVM_MINGW_BIN/i686-w64-mingw32-clang.exe"
```

Its upstream source hashes are also verified. No firmware input is needed.
SY MnM 0.9.2: the stock update must have been handed control 6 in `params[0x1a]`
before the update writes 0 there. A stored TYPE past the last must load, label and
name as SAW; `test_st_digimono_picker.c` compares `dm_clamp_type` with the
picker's own rule. The TYPE checks fail on 0.9.1.
SY MnM 0.9.2 / MD KIT 0.4.3: the subtype list's encoders take `STP_ENC_STEPS` (8)
raw steps a row. `test_st_digimono_picker.c` requires 8 single steps for one TYPE
and fewer to leave the cursor; `md_st_picker_check.c` (step 5 of
`tests/test_md_st.py`, host only) also checks that no redraw is asked before the
row, that one event counts its whole distance, that a reversal and opening the
list drop the partial row, and that an extreme event ends at the first or last
row. Both fail on the one-row-per-event list of SY MnM 0.9.1 / MD KIT 0.4.2.
`test_st_digimono_picker_emu.py` follows the same rule on the linked picker. The
host tests double the native event delta (`400f6866`); the emulation test has no
stand-in for it. Not checked on a unit: the feel of 8 steps a row.
The runner also compiles `test_st_digimono_pages.c` with the real core registry,
page resolver and Digi Mono UI. It checks all fifteen engine types, repeated TYPE
switches, two views, every dial/edit ID and page-action layout, TUNE and LEVEL.
This catches the old core's frozen SAW layout, which a descriptor-only UI test
missed: the hidden E position must reappear for every seven-parameter engine.
It also alternates destination queries for two different Sound models without
opening SYN, checks every TYPE's visibility, unchanged runtime flags/storage,
module-provider fallback and rejection of older host APIs.
Version 0.5 adds `test_st_digimono_picker.c`: the real one-page UI and shared
subtype helper, twelve names, hidden TYPE, YES/NO/encoder routing, recording
guards, late defaults, track/model changes, preserved knobs and wrapping ticks.
`test_st_digimono_picker_emu.py BUILD --out OUTPUT` runs the linked ColdFire
picker and actual native Bitmap construction/fill, writing PBM previews of all
twelve name boxes and the selector. Both check the Monomachine drawing beside the
list pixel for pixel against `mnm-icon.h`, and the cursor bar left of it.
Native UI/model/get/edit boundaries are
explicit doubles; a complete native selector/undo/modal lifecycle is not
emulated. The original MD work is imported read-only with snapshot hashes. Core 2.3.2
also runs native SYN reload through its real machine-parameter enumeration for
all twelve subtypes, with boot-created kit/snapshot and final reload-consumer
boundaries doubled: all eight synthesis IDs remain and TYPE is absent.
See [SUBTYPE-PICKER.md](SUBTYPE-PICKER.md).
Core 2.3.1's transport fixture also tests `ST_MACHINE_CONFIG_PARAMETER` for
every extended index 8..23, both packed halves, independent/shared POLY owners,
legacy modulated working values versus raw stored edits, and restoration of
ordinary modulation after clearing the marker. TYPE flags are zero in native
metadata and it is absent from LFO/Sound destination lists; other synthesis
flags and common destinations remain unchanged.

The runner also runs `test_st_mono2k.py`. It verifies pinned MONO2K hashes and
deterministic extraction; the generated tables at 44.1 kHz match upstream and
the committed ones regenerate at 48 kHz. ENS and SID compare
3,456 blocks of PCM/state against the pinned code using native 64-bit maths,
including fractional controls, low/high pitches and changing modulation.
ENS's oracle includes the measured 0.3.1 PW/WAVE laws; its width conversion uses
independent wide arithmetic. The adapter checks PW=0 remains audible at WAVE127.
Independent checks cover wide arithmetic, 440 Hz carrier tuning at 48 kHz
and all five SID waves, ENS L/R and delay/clock continuity across retriggers.
`test_st_digimono_stereo.c` checks both output channels, single ramp advancement,
TYPE/width changes, AMP tails and service fallback with stateful native doubles.
This is not original-Monomachine matching or timing.

FM+ STAT/PAR/DYN use De-Pattern in version 0.6.0. The host runner includes
12,288 split/native-wide arithmetic blocks and source/table hashes. The
separate `test_st_fmplus.py --cc HOST_CC --os MONOMACHINE_OS` sweep executes
120 cases against the pinned float32 DSL (60 dB clean-case SNR or bounded
absolute error; chaotic feedback uses a 2.5 dB level gate).
`test_st_fmplus_optim_emu.py --before OLD_BANK --after NEW_BANK --stock OS
--out OUTPUT` compares 768 linked blocks with exact PCM and full voice state,
requiring fewer aggregate render instructions in every scene.
`test_st_fmplus_emac.py --bank BANK --stock OS --out OUTPUT --sgdk-bin SGDK`
checks all four accumulators, both extension words and MACSR across 144 calls,
including triggers. `test_st_fmplus_cfbench.py --cfbench CFBENCH --sgdk-bin SGDK
--out OUTPUT` independently runs 768 target/split-integer blocks on the physical
EMAC register model, with eight voices and four incoming modes. PCM, full voice
state and every incoming accumulator/extension/MACSR word must match exactly.
The target tests need `PYTHONPATH` set to the repository and EMAC-capable
Unicorn. See [FM+ details](../mods/digimono-st/fmplus/README.md).

Version 0.7.0 ships the balanced hybrid backend. The runner's arithmetic
comparison explicitly selects `--backend balanced`; the strict source DSL
sweep remains HQ with all existing thresholds. `test_st_fmplus_quality.py`
needs numpy/scipy and compares 48 HQ/balanced tuning, level and spectral cases,
writing three shared-gain listening WAVs. `test_st_fmplus_cost_emu.py` compares
768 linked HQ/balanced blocks for callback cost (at least 15% per scene, 20%
in aggregate), without asserting intentional DSP changes are exact. The
ordinary 2,300-block linked adapter test still requires exact target/host PCM.

`test_st_digimono_destinations_emu.py BUILD_FOLDER` executes the native list
builder and sorter, actual Sound-proxy getter, linked core flags wrapper and
linked bank's destination module. Only the boot objects, empty map header and
heap are fixtures. It checks TYPE changes with the three LFO masks, unique
targets, unchanged common destinations, Sound bytes and runtime flags. It needs
a built core/bank folder and EMAC-capable Unicorn, without external fixtures.

The linked ColdFire test additionally needs Syntakt OS 1.41, a bank with its
sibling `.work/audio.elf`, 64-bit native clang, and the EMAC-capable Unicorn
from [SETUP.md](SETUP.md) (`LIBUNICORN_PATH`). It runs real native update and
gain calls, compares the oscillator PCM to the host engine, checks callee-save
registers and stack balance, and reports instruction counts (not CPU cycles).
Its 2,300 blocks include a full second of stereo ENS with fractional controls,
delay wrap and retrigger, plus 128 blocks of mono fold-down with the service
unavailable. It also checks the real native gain/mix ramp states match between
the two channel calls. A complete bank exercises the shared stereo service;
a standalone bank exercises the missing weak symbol and centered fold-down:

```bash
python tests/test_st_digimono_emu.py --bank out/digimono/synfact-machines.smz4 \
  --stock "$SYNTAKT_STOCK" --host-cc "$LLVM_MINGW_BIN/x86_64-w64-mingw32-clang.exe"
```

This is an offline fixture, without a full boot, scheduler or FLTR/AMP/FX pass.

## The engine

The engine (`elekloader/`, `js/`) comes from elekloader and still knows every
device it supported. Its own suites need other devices' stock files, which this
repository does not use; they stay so the engine can be compared with
elekloader's:

```bash
ELEKLOADER_STOCK=Digitakt_OS1.53.syx ELEKLOADER_MODS=path/to/mods python tests/test_link.py
ELEKLOADER_RELEASES=folder/of/stock/files python tests/test_releases.py   # every known release, and the cores here
ELEKLOADER_STOCK=... ELEKLOADER_BUNDLE=bundle.elemod ELEKLOADER_CTOOL_SYX=its-build.syx python tests/test_patcher.py
ELEKLOADER_STOCK=... ELEKLOADER_STOCK_154=... ELEKLOADER_OT_SYX=... ELEKLOADER_MODS=... python tests/test_gui.py   # the window, hidden (Tk)
```

A change to the engine belongs in elekloader first: propose it there, then
bring it here.

The TypeScript engine has its own tests, which need no firmware, and a
parity run that compares it with the Python on your own files
([js/README.md](../js/README.md)):

```bash
cd js && node --test "test/*.test.ts"
```

The tools that prepare the browser's SMZ catalog have theirs:

```bash
python js/test/test_smz_merge.py
python js/test/test_smz_approve.py
```


### Stereo MAIN port on current main (samplers 1.4.2)

`tests/test_st_stereo_main_current.py --bank <new.smz4> --reference-bank
<current-main.smz4> --cfbench <cfbench> --out <folder>` executes the two banks'
linked callbacks and track-D accessor, including gain ramps, sparse masks,
late/torn publications and restarts. Five 384-block scenarios cover DDR,
SRAM then forced fallback, Chorus present and either SRAM window occupied.
Both banks need their sibling `.work/main.elf` files. It compares every bus
word and checks the callee-saved ABI. It needs SGDK_BIN and analog-emu.

`tests/test_st_stereo_natives_emu.py` also links the port's exact kernel and
resolver source spans for its existing fractional EMAC/model checks, then
runs them from real emulated SRAM, checks migration/fallback and occupied
windows. These are target-instruction checks; full hardware scheduling is
not modeled.

`tools/check_st_stereo_audio.py --bank <new.smz4> --reference-bank
<owner-working.smz4> --core <new.syx> --reference-core <owner-working.syx>`
requires exact AUDIO equality and, when supplied, exact whole-SYX equality.
The rejected pre-port bank is a negative control for this delivery guard.

The 1.4.3 linked differential can use the delivered 1.4.2 bank as its
reference. It additionally counts the actual four callbacks after priming
stable gains: eight stereo tracks and 0/1/2/3/4/8 tracks feeding both FX,
with DDR and with SRAM. These counts exclude the native mixer, FX and other
modules. They are stored in `stable_block_instruction_counts` and must not
be reported as physical CPU percentages.

For 1.4.4, `tests/test_st_stereo_natives_emu.py` additionally executes the
production assembly expansion kernel against an independent C integer
oracle over 4,096 blocks, all masks and shifts 0..16. It checks untouched
inactive tracks, output canaries and EMAC preservation, then repeats cases
with the relocated SRAM kernel and after fallback. The linked differential
can use 1.4.3 as its reference and retains the stable-send count matrix.

For 1.4.5, the linked differential additionally measures first and continued
gain changes and genuinely alternating stereo masks, with 0, 2 and 8 sends.
Use `--require-no-count-regressions` to reject any increase versus the
reference in either the stable or changing complete-block count matrix.
Results include `dynamic_block_instruction_counts`. This catches gains
that hide a setup/check overhead by benchmarking only an unchanged loop.

### Stereo engine 1.6 (core 2.5)

`tests/test_st_stereo_natives_emu.py --core <core build folder> --cfbench
<cfbench>` (analog-emu, the core's real AUDIO image) adds, for samplers-st 1.6:
- `width`: the engine's per-track base-width against the native routine's
  pairs, outputs and memory, 400 random cases;
- `chain`: the whole chain block after block (40 cases of ten blocks, three
  warm-up): the stock chain on L from the block's starting state, a native R
  pass on R from the same state with R's own memory, and the engine's flow
  (the stock drive and base-width on L, the multimode entry for every track,
  the stock envelopes on L). L, the chain state, the multimode's scratch,
  MACSR, R and R's memory must match, word for word, for both paths: the
  fused multimode (`stereo/multimode.s` after the first part copied from the
  image, fingerprinted) and the per-track one. The frame word `x` is kept at
  or above zero: with a negative one the native first part reads outside its
  tables (docs/MACHINE-REFERENCE.md, "AUDIO's SRAM");
- the whole-frame PCM loops (fractions 0 a third of the time) and a count at
  a pitch off unity.

For samplers-st 1.6.3 it also runs, on the target: the zero-crossing search
(its two-pairs-an-iteration loop) against 1.6.2's per-frame tests on random
signals, one long enough for the 2040-frame radius, with the instructions of
one point with no crossing in reach; and one block inside a loop crossfade,
the runs against the per-sample model. `check_pcm` places the cursor inside
a crossfade half the time. `tests/test_st_samplers.c` checks the search and
`sp_snap`'s kept points against 1.6.2's search on the host.

`tests/test_st_stereo_engine_emu.py` (Unicorn) runs the chain end and the
multimode entry with stand-ins: the version-2 directory install (none on
version 1), mono and stereo dispatch, the drive state kept, R zeroed when a
track leaves the claim, and the window block sent by AUDIO eDMA channel 46,
emulated on the SSRT write with its TCD checked (self-linked minor loops,
35 bursts of 16 bytes).

`tests/test_st_stereo_main_dma_emu.py` (Unicorn) runs the STEREO module's
MAIN side with MAIN eDMA channel 46 emulated: the TCD (descending, linked to
itself), one transfer per new block and none for a repeated one, and the
pairing of new, repeated, late (written after the copy), torn (the copy
overlapping AUDIO's write) and untagged blocks.

### LFO3 MAIN callback, engine and task measurements

`tools/bench_st_lfo3_main.py` executes linked before/after bank functions and
real native helpers in analog-emu/cfbench. See `docs/LFO3-MAIN-PERFORMANCE.md`
for the native LFO2 oracle, continuous/boundary checks, exact default-control
bit changes with signed tempo values, pinned TRI helper, all lock
masks, ABI/EMAC comparison, negative control and complete-stage count matrix.
`--require-no-count-regressions` rejects increases in any measured block or
stage. Outputs pin core, bank, fixture and emulator hashes. Counts include
a fixed argument wrapper and exclude preparation; they are not CPU cycles.

`tools/bench_st_lfo3_tasks.py` measures publication, whole-object hashes and
lock setters with the existing explicit native boundary doubles. Those costs
occur per task/event, not necessarily every audio block. It retains the
historical regression scripts' acceptance conditions unchanged.

### ARP MAIN callback and clock measurements

`tools/bench_st_arp_main.py` compares complete linked callbacks across forty
live/sequence scenarios (270 blocks per bank), plus 414 clock-state cases.
It checks runtime/settings bytes, native note outputs, retained templates,
pool ownership, changing/invalid root locks, tempo, ABI and non-increasing
callback instruction counts. Existing native-producer/analog fixtures supply
explicit synthesis boundaries. See `docs/ARP-MAIN-PERFORMANCE.md` for the
counts, reproduction and limits; no physical MAIN percentage is inferred.
For ARP 1.11, `--changing-keys` adds five changing-held-snapshot cases for 45
scenarios / 330 blocks. `tools/bench_st_arp_keyboard.py` checks the linked
assembly entry and C worker in 193 cases, including all bitmap words, random
and 128-note sets, insertion order, invalid list heads, cycles, native-memory
immutability and unchanged selector state on rejection. Every individual
keyboard call also has a non-increasing instruction-count gate and ABI check.

For ARP 1.12, `tools/bench_st_arp_selector.py` checks 42,604 calls with exact
selector state/ABI and per-call instruction gates, including mode/range/held
changes, all bitmap boundaries, falling ranges and invalid lengths. The
unchanged native-oracle assertions in `test_st_arp_selector_emu.py` now build
and execute the authored target assembly and record its source hash. The main
callback benchmark's `--transitions` adds 24 stop/reconfiguration cases.
`tools/bench_st_arp_tracks.py` checks twelve noncontiguous-track scenarios /
60 callbacks, native event order and final balanced pool ownership.

### POLY MAIN synchronization, publication and event measurements

`tools/bench_st_poly_main.py` compares 48 sync cases and 2,068 complete
publication maps with an independent byte oracle, alignment/ABI checks and
per-call instruction gates. `tools/bench_st_poly_events.py` compares eleven
complete configuration/keyboard/sequencer scenarios and shutdown, preserving
state, native notes, pools and refcounts. Accepted-root staging and parent UI
origin are disclosed inputs; sequencer batches enter the real core ENQUEUE
dispatcher. `tools/bench_st_poly_helpers.py` checks fixed-copy canaries at
all byte alignments (the Sound record copy only in banks before POLY 1.7),
exact stack-census reads, and 120 queue admission cases.
`tools/bench_st_poly_keyboard.py` preserves already-correct stock/core analog
master-Sound routing in both banks without changing the historical test's
requirement for a broken-bank negative control. Counts are instructions,
not hardware cycles or MAIN percentages. See
[POLY MAIN performance](POLY-MAIN-PERFORMANCE.md) for commands and limits.

`test_st_poly_copy_events_emu.py` checks that POLY 1.7's UI flush publishes
the master's Sound to each slave and never writes the slaves' own records.
Its shared-lock probe asserts the pinned
LFO3 backend's exported context size and uses its 36-byte event rows, retaining
all exact native/sparse lock values and ownership assertions.

`tests/test_st_poly_voice_emu.py --core CORE/main.bin --bank BANK.smz4`
uses an OS 1.42 core and a linked bank with ARP and POLY. It executes the
native CC64 dispatcher, deferred releases, same-pitch retrigger and sequencer
gate expiry. The test enumerates all 24 release orders for four notes on two
voices, and checks that finite gates can be reused while an infinite first
  step continues. It also checks native Track Relation routing
  and release, separate P.MOD Sound Locks, Sound Browser and Velocity to Vol
  publication, the FX screen/LED getter and edits to legacy relations.
  The UNISON fixture checks 2/3/4-voice analog and digital stacks, exact
  Q16 pitch offsets, note release and native pattern encoding/decoding.
  `test_st_arp_view_emu.py` with the same bank verifies that stale ARP pages
  disappear on digital and analog POLY masters and slaves in both modes,
  and that independent tracks keep them. It also sends native encoder events
  through all 26 UNISON values (OFF and 2-cent steps, POLY 1.11) in both
  directions on digital and analog tracks, and through the seven SPREAD values
  on knob F, which return after UNISON goes OFF and on again.
  Model notifications and synthesis are fixture boundaries.

`tests/test_st_poly_spread_emu.py --bank BANK.smz4` (POLY 1.11, plain
Unicorn, no EMAC; run by the common regressions with `--unicorn-python`)
runs the bank's own `poly_native` publication on a big-endian working block
for P.MOD, M.MOD, 2/3/4-voice, analog and five-group layouts: each voice's PAN
word (row word `2Fh`) gets its SPREAD offset, clamped to `100h..7F00h`, after
the M.MOD copy of the master's row, and nothing else in the block changes.
`tests/test_st_poly.c` covers the offsets' arithmetic, the subscription, the
UI (SPREAD on F, no keyboard while UNISON is on) and the `Bh` record: every
digital topology with each analog shape, the rank's ends, random ranks, `Ah`
records loading as 2-cent steps, and every single-bit corruption.
  Add `--modulation` with the EMAC-capable Unicorn to compare M.MOD and
  P.MOD on digital, analog and mixed groups against the full native
  modulation path, including deterministic LFO and controller output.

`tests/test_st_poly_modulation_cache_emu.py --build BUILD --previous OLD`
runs the installed Modulation Skip entry on linked banks and checks the full
working rows against native controller, LFO and publication output over
mixed modes, group changes and dense fallback. `--previous` also compares
steady modulation, LFO and publication instruction counts by voice count.

### Unused-module MAIN work

`tools/bench_st_idle_main.py` compares complete integer idle callbacks, native
operation dispatch with callback-entry counters and all-stock parameter
transport across core/bank pairs, with non-increasing instruction gates.
`tools/bench_st_arp_accept.py` compares 26 Sound-setting/acceptance cases,
including otherwise-OFF ARP started by a MODE p-lock, exact state/notes/pools
and non-increasing counts. Native synthesis/publication boundaries are explicit.
The existing cfbench LFO3 and stereo drivers verify actual EMAC and whole-path
count gates separately. See [idle MAIN performance](IDLE-MAIN-PERFORMANCE.md).

The route-bitset prototype in core 1.8.1 is withdrawn. Core 1.8.1.1 uses the
original 1.8.0 native-dispatch tests. `test_st_module_startup_emu.py` now runs
the actual binder after resident copying and invalidation of appended boot
storage, checking full/empty lists, rejected initialization, allocation failure,
list order/publication and ABI. `--broken-core` reproduces the withdrawn
1.8.1 fault at 40347BC2 as a negative control. Initializers/heap are explicit
boundaries; this is not full device boot. The builder and fast-path regression
also reject nonresident runtime startup entries. Common regressions include
the new target test when Unicorn is supplied.

Core 1.8.1.2 replaces that prototype with resident assembly and routes encoded
in the existing interest bytes. `test_st_native_routes_emu.py` checks 256
encoder cases and 11,264 dispatcher cases, exact TYPE/PAGE flags, order,
consumption, duplicate/unknown/long lists, nested setter snapshots, ABI,
canaries and a corrupted-route negative control. It joins common regressions
when the linked core contains the encoder. `bench_st_native_routes.py` gates
all-interested dispatch overhead, including immediate consumption and empty
lists. `bench_st_core_poly_events.py` compares full states/pools across cores,
reports one-time configuration work separately and requires non-increasing
counts for subsequent keys/sequence events. `bench_st_arp_accept.py` accepts
an optional `--before-core` for its unchanged acceptance/count assertions.

Core 1.8.1.3 adds `test_st_native_service_emu.py --before <core-folder> --after
<core-folder> --out <json>`: 2,880 independent linked service cases per core,
checking consumption/results, original replay, zero/uninitialized results,
filtered/full/empty/long lists, all operations and invalid unsigned values,
callee registers/stack, deterministic timer wrap, legacy profiler canaries and
counter wrap. Real callbacks change the profiler registration and make a nested
service call to check entry-snapshot semantics. Every call count must not increase.

`test_st_core_mixer_emu.py` with the same arguments checks 360 linked mixer cases
per core against the stock register/stack/table/callback/EMAC-state oracle,
with zero/one/two subscribers and non-increasing complete-case counts. Only
event-list operands and table addresses are rebound to the test harness.
Its unchanged MAC arithmetic is compared on both sides, not treated as a
physical arithmetic oracle. Both tests join common regressions for the new
wrapper when a compatible previous core is supplied; otherwise self-comparison
checks behavior and the missing performance A/B is reported as skipped.

`test_st_patchers_emu.py` executes the real LFO3 and Modulation Skip
initializers after resident copying and nonresident clearing. It checks
LFO3 SRAM/hook installation, MSKIP ON and 128 zero-depth modulation blocks
(124 skipped, no errors), plus a refused-preimage negative control. Native
allocation/mutex and other module initializers are explicit boundaries;
this is not a complete boot or IRQ. Common regressions run it for banks
containing Modulation Skip. `bench_st_lfo3_events.py` measures the separate
empty-extra-lock event bookkeeping, with native event bodies as boundaries;
these counts are per call, never a claim of calls per audio block.

`test_st_lfo3_events_emu.py --core <folder> --before <previous bank> --after
<candidate bank> --out <json>` executes the old bank's thirteen-lookup
converter as an independent ownership oracle. It checks 1,512 row/owner
cases (overlaps, precedence, TRACK exclusion, legacy/null contexts, unsigned
wrap) and 188 exact event/copy cases with real shared sparse lanes, owned
patterns, PLAY-start static locks, invalid pointers and overlapping ARP
output. Every measured event must use no more instructions than the
reference. Both banks need sibling work/ELF files. Native event bodies,
allocator and mutex are boundaries. Common regressions run it when the
candidate exports the optimized row resolver and a previous LFO3 bank is
supplied. This neither changes the renderer's suspension policy nor measures
hardware CPU percentages.

`test_st_idle_bisect_emu.py --core <folder> --reference <R bank> --catalog
<S bank> --parser <host parser> --out <json>` validates the same-layout
diagnostics generated by `tools/build_st_idle_bisect.py`. It compares all
bytes except explicitly recorded module pointer/checksum words, invokes
the real C parser/mutation checks, and executes the packed directory's
resident binder with real diagnostic/LFO3/ARP/POLY/MSKIP initialization.
It requires exact native-interest masks/slot limits, ABI/list publication,
LFO3 hooks enabled only in R, and MSKIP ON with 124/128 synthetic skips and
zero errors in both. Negative controls skip zero-interest registration
(must expose fail-open dispatch) and corrupt the checksum (must be refused).
Heap/mutex and other initializers are boundary doubles. It does not measure
physical CPU, scheduler/DMA or complete boot. See
[the diagnostic example](../examples/idle-bisect-st/README.md).

`tests/test_st_usb_sram_probe.py --cc <m68k gcc>` compiles the USB SRAM
probe ([its README](../examples/usb-sram-probe-st/README.md)) and runs it in
Unicorn with a fake MAIN SRAM: it never writes SRAM, marks the 64-byte cells
that changed and those that held data, draws them on its two map pages and
handles YES/NO/page keys. It does not run USB or the OS.

`tests/test_st_audio_sram_probe.py --cc <m68k gcc>` compiles both sides of the
AUDIO SRAM probe ([its README](../examples/audio-sram-probe-st/README.md)) and
runs them in Unicorn: the boot measurements in every mode, a caught fault, an
occupied and a changed zone, the live run in front of the AMP stage, the
mailbox and the page. RAMBAR, CACR and the timer are played; times mean
nothing there.

`tests/test_st_usb_sram_lender.py --cc <m68k gcc> [--build <core-st out folder>]`
compiles the core's USB SRAM lender (`mods/core-st/usb-sram.c`/`.s`) with a
small fake plan (two pieces, fixups of the three kinds, stubs, two stock call
sites), a smaller one for USB AUDIO/MIDI (one piece above that driver's
rings) and fake core operands, and runs it in Unicorn: nothing lent before
the settle/quiet ticks or while USB driver 5/6 is current; a lend copies the
pieces, writes the stubs, applies the fixups whose DDR instruction is stock
(a module's bytes stay) and points every listed stock site and core operand
at the copy (an unlisted one stays); the core's native-site writes are
mirrored; a changed original gives the window back and copies again; the two
reclaim stubs give it back before the stock clear, and so does the tick when
driver 5/6 appears; a mirrored long that also holds part of a fixup's field
keeps the copy's field, and a change inside the field gives the window back;
with driver 5 the AUDIO plan is lent to its own window and nothing below it
is written, a change of driver gives the window back and the next lend uses
the new driver's plan, and that driver's start gives it back too; an operand changed by someone else is left alone; a
reclaim during the copy stops it; a patch across a piece's end makes it lend
nothing; the interrupt mask is restored. With `--build` it checks both real
plans against the built `main.bin` (the AUDIO plan's window starting at
`80009700`): pieces and stubs fit the window without
overlap, every fixup names the stock instruction or one under a core site,
every root is a stock `jsr/jmp abs.l` into a piece, and it lists the core's
absolute operands into pieces that are not in `core_usb_refs_*`. It does not
run USB, the OS or the audio code (the emulator checks in the core README).

The same test accepts repeated `--variant <T/U bank>` for the complementary
groups made by `split_st_idle_bisect.py`. It independently checks every
packed initializer/subscription pointer and event against R, exact disabled
groups, unchanged bytes outside those fields/checksums, real enabled LFO3/
ARP/POLY initialization, native-mask slot limits/routes and MSKIP counters.
Both variants reuse the original hardware-tested R executable/relocations;
the generator first verifies its recorded source/object hashes. They are
not rebuilt banks or normal functional/performance releases.

`split_st_idle_bisect.py --set lfo` adds V (only LFO3 services) and W
(V with only its native subscription disabled, preserving initialization).
The same `--variant` check requires both real LFO3 hook/SRAM installations,
two native-mask slots, no ARP/POLY initialization, the LFO native route only
in V and zero native routes in W. It independently verifies the selected
subscription pointer and that the initializer/tick/draw/data/code remain
unchanged, plus the MSKIP counters and all earlier variants' checks. This
isolates the callback/route, including page operations, not only the renderer.

`test_st_lfo3_activity_emu.py --core <folder> --before <bank> --after <bank>
--out <json>` checks LFO3 1.7's published activity/core interest against its
effective parameters. It runs the real module initializers and 855 public
publication/lock transitions with task/IRQ ABI checks, exact IRQ-masked
bitmap/route writes, fine DEP/FX/static locks, editor/republish, nested busy,
CRC fallback and POLY's retained interest. A suppressed update is a negative
control. It gates inactive/active entry counts and charges both route changes
to a sixteen-idle-block amortization check. Native DSP/event bodies, metadata,
heap/mutex are explicit boundaries; real renderer/EMAC verification remains
in analog-emu. Common regressions include it when the bank exports activity
rows and a previous LFO3 bank is supplied.

The event-copy differential keeps strict non-increase when no activity update
occurs. For explicit DEP/DEST updates it reports the cold operation separately
and limits its added cost to 128 instructions with the host/router absent
(measured max 92); the integration test measures actual route publication.
All byte/state/native-callback/ABI assertions remain exact. The ARP persistence
fixture identifies LFO3's local `host` using its ELF file/unique `ddr_bank`,
preserving the real codec checks when GCC reorders local symbols.

`test_st_idle_audio_cuts_emu.py` validates the X/Y and Z1/Z2 variants generated by
`build_st_idle_audio_cuts.py` from the hardware-tested production build. It
independently checks every initializer/directory/subscription field and the
exact authored RTS target (only known void audio signatures), unchanged bytes
outside selected pointers/checksums, unmodified parser/mutation checks, real
LFO3/ARP/POLY/stereo/recorder/MSKIP init, stereo SRAM placement, identical
native masks and bus bytes, a warmed stock POLY cache and untagged/tagged-empty
callback blocks. MSKIP must retain 124/128 skips with zero errors. Native
metadata/heap/mutex and DSP/event bodies are explicit boundaries; this is not
hardware CPU timing or full boot. These diagnostics preserve UI/tick and
native operations and are not normal functional/performance releases.
The generator's `--set split` produces Z1 (only stereo audio callbacks cut)
and Z2 (only Recorder main-mix cut) from the same source-verified production
bank. The test's independently declared expected cuts check each one; its
original byte/directory/parser/init/mask/SRAM/MSKIP assertions are retained.

`test_st_idle_audio_paths_emu.py --core <folder> --before <bank> --after <bank>
--out <json>` checks the functional samplers 1.4.8 / Recorder 1.1.1 bank
against its predecessor. It runs actual initialization, stereo SRAM placement
and the complete idle audio subscriber set (untagged/tagged-empty). It also
compares 142 Recorder transitions, including all capture states, clock wrap,
MAIN source/mode, mono/stereo audition while closed, invalid source and view
closure; worker state, PCM and preview buses must agree exactly. Empty entry
counts must improve. Native metadata/heap/mutex and original LFO DSP are
boundaries. Stereo DSP is separately compared on analog-emu with the existing
`test_st_stereo_main_current.py --require-no-count-regressions`: exact output,
EMAC/ABI, DDR/SRAM/fallback/Chorus/occupied windows and complete stable/dynamic
block budgets. No hardware CPU percentage is inferred from these counts.

Samplers 1.4.9 commits all four gain rows after MAIN/DIRECT. The linked
stereo differential installs each native gain target immediately before its
own event, retaining all original bus, D, EMAC and ABI comparisons. Its new
negative control suppresses only the empty gain-history commit and must
produce a bus mismatch when stereo activates later. The native model test's
standalone arbitrary-bus add adapter retains its original immediate row
postcondition; production events use the combined commit. SRAM placement
case 4 corrupts the new commit span and requires fallback of its pointer and
all prior code/state. The added 104 bytes must fit the existing bounds; those
bounds and all previous placement/occupied/Chorus checks are unchanged.

The Recorder/idle fixture requires identical closed-entry counts when its
recorded object hash is identical. It retains strict improvement when that
object changes, plus every exact transition/state/PCM/preview comparison.

`tools/bench_st_modulation_skip.py --before <bank> --after <bank> --out <json>
--require-no-regressions` compares full linked 1.2.3/1.3 calls over fourteen
128-block matrix/source/publication/error cases, checking exact SRAM, decisions,
counters and ABI plus sixteen periodic/wrap/mode/pointer dispatch edges. The
native fixtures require `SYNTAKT_WORK`; no physical CPU percentage is inferred.
`tests/test_st_modulation_skip_cfbench.py --bank <bank> --cfbench <executable>
--out <new-folder>` exhausts all 65,536 zero-projection inputs against an
independent model on analog-emu, preserving neighbors, ABI and physical EMAC;
an RTS mutation must fail. The host decision check exhausts 8,192 dirty masks.
The full stock comparison retains all SRAM/heap/mode/error assertions and now
models code-cache invalidation when patching the previously executed writer.
Actual publication must set one dirty row/count two writes; its refresh must
read that row's exact 24 matrix addresses in order, with fresh instrumentation.

MSKIP 1.4's linked comparison uses 1.3 as its baseline with the same complete-call
budgets. The native stock oracle adds 72 mixed-row blocks: dirty captures, clean
active replay, zero-only saturation, all six source groups, overlap fallback,
matrix deactivation/reactivation and the 64-block audit boundary. SRAM and LFO
heap must remain identical to native stock; each selected group and transition
must actually reach partial execution. The same test also runs against 1.3.

Core 2.9 independent persistence checks:

- `test_st_preferences.c` runs in the common regressions. It checks separate
  keys, redundant CRC records, interrupted/corrupt writes, unchanged values
  avoiding writes and preservation of overlapping legacy banks.
- `test_st_independent_persistence_emu.py --core <folder> --bank <bank>`
  accepts repeated banks. Run ARP, LFO3 and Playhead separately and together
  with COMP/Chorus. Actual initializers, native mirror queues and codecs
  restore values in a fresh core/bank instance from encoded mirrors only.
  ARP/Playhead-only cases require no LFO pages, feature flag or renderer SRAM;
  short exports must preserve bytes beyond their native capacity.
- `test_st_module_preferences_emu.py --core <folder> --bank <bank>` checks
  Recorder options and KIT BANK (including OFF) through real core preference
  transactions and fresh module initialization. Sector IO and native
  boundaries are doubled; no physical power cycle is claimed.

SDK units cover service dependency order, deduplication, invalid service IDs,
foreign modules and cycles. SMZ parser checks still apply to every bank,
including the optional LFO3 module's init-only descriptor.

livemute-st: `tests/test_st_livemute.py [--cc m68k-elf-gcc]` compiles the
module with the device's flags and runs its NOTE_ACCEPT handler in Unicorn
against the OS's mute words (80003048, 8000304c, 43bdd828): a live note-on on
a muted track is consumed; unmuted tracks, sequencer trigs, releases, the FX
track and other operations pass; solo and the pattern/song mute count; init
refuses host API < 10 and registers NOTE_ACCEPT only; SETTINGS > LIVE MUTE
starts OFF, YES toggles, LEFT/RIGHT set it, each redraws, and OFF passes every
note. With host API 20 or later, the setting is read from the core preferences
(key 3) at startup and written on each change. An absent or invalid preference
leaves LIVE MUTE OFF, and a saved ON or OFF is restored. Older hosts leave the
preferences alone. Without a ColdFire compiler it is skipped.
