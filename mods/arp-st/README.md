# Digitone ARP → Syntakt: experimental source port

Desktop OS 1.42 version **1.11.5**.

**RANGE starts at 1** (1.11.4): -3, -2, -1, 1, 2, 3, 4. 1 plays the notes
as entered, in their own octave; 2, 3 and 4 count the octaves played going
up. Going down, -1, -2 and -3 add one, two or three octaves below. Only the
label changed: the stored values, the sound, and earlier Sounds and locks
are the same.

Tap **TRIG** to navigate on release. Hold **TRIG** and press **REC** to
copy the visible page or **STOP** to paste it on a compatible track. ARP1
copies the arpeggiator settings and all sixteen steps. ARP2 copies the
track's NOTE and chord defaults with SCALE. Both pages use the native LEV
encoder. Page paste keeps the destination track's sequencer steps and locks.

Core **2.9.2 / host API 22** supplies the active POLY track mask in both
`M.MOD` and `P.MOD`. ARP's two TRIG pages are unavailable to a group's master
and slaves. Independent audio tracks retain their ARP pages.
The native builder automatically includes the internal `state-st` service.
ARP can be loaded without the third LFO: its Sound settings, shared
parameter locks, copies, quick save/reload and project metadata remain
available. The browser catalog no longer requires selecting LFO3.
Full live-project mirrors retain the existing APC1 pattern carrier;
individual live-Kit mirrors resolve their registered full-project owner
and validate native Sound bindings before restoring those rows. No project
save is needed for the normal power-cycle mirror path.

Current desktop target: **OS 1.42 / core 2.0**, including the latest remote main.
See [the port notes](../../docs/OS142-PORT.md).

## The generator's page (1.11.4, 1.11.5)

In a bank with ACID GEN (`mods/acid-gen-st`), its page comes after ARP's two
(`ST_TRIG_GEN` in `syntakt/trig-pages.h`). TRIG on ARP's second page steps to
it instead of wrapping to the native TRIG page; without it, nothing changes.
1.11.5: on the generator's page ARP no longer opens a blank page of its own
or draws over it (it checks the page owner).

## Steady blocks (1.11.2)

In a block in which every running arp keeps its pattern, Kit, transport or
held keys, settings and clock, and none is due, the full pass changes
nothing. It still touched about forty lines of code in each such block, and
the stock DSP evicts them all before the next one: about 1.4 points of MAIN
while ARP plays, almost all of it instruction-cache misses. Now each full pass
leaves a summary (the running tracks, their pattern and Kit, the earliest
clock and gate end, whether the transport or held keys matter), and a block
compares only the native values with it. ARP's own state changes only in the
full pass and in `arp_native`, which advances the summary's epoch first.
MODE or SPEED locks on the root keep the full pass. Outputs are unchanged.
In the emulator, with ARP playing on several tracks: ARP's share of MAIN
from 2,288 to 961 cycles per block (about 0.8 point); idle, one cache line.
On the unit, a heavy pattern with many arps: MAIN 95 % -> 93 %.
`tools/bench_st_arp_steady.py` compares every block with the previous build
under random changes (docs/ARP-MAIN-PERFORMANCE.md).

## FUNC + YES and the track held with TRK (1.10.8)

- **FUNC + YES** reaches the native save on both ARP pages. Until 1.10.8 the
  view took every YES: with FUNC held it toggled the selected step and the
  save never ran. YES alone still toggles the step; TRIG + YES still
  randomizes. The press, its repeats and its release all go to native.
- **TRK held**: switching track while the ARP view is open, the pages now
  draw the newly shown track's settings at once. NOTE..NOT4 already read the
  active pattern track, but SCALE and the arp page read the session's
  settings, which re-bind to the new track only when the selection ends, so
  SCALE looked as if it switched every track on or off. The drawing reads the
  shown track's Kit Sound; the session, its locks and its held steps keep
  their track until then, as before.

- **FUNC + NO reloads with the page open, and the page shows it.** NO with
  FUNC held goes to native (it closed the view before), and the view re-reads
  its settings whenever `arp_settings_generation` (persist.h) has moved since
  it last read: every store and lifecycle event advances it, so a reload, a
  project load or any other change beneath the view appears on the next tick.
- **FUNC + YES and FUNC + NO keep the ARP settings.** The native quick save
  (`4001a8d2`) encodes pattern k into its save buffer (`40607754`) and
  writes it to the project's Temp Area, then does the same with Kit k
  (`40600554`); FUNC + NO reads the pattern into `40601b54`, then the Kit
  into a different buffer, `405fe354`, and decodes it. None of these has a
  project container, so the settings stayed in RAM, keyed by the save
  buffer: the reload found nothing and set all twelve tracks OFF, and the
  Temp Area held no ARP data at all. Now Kit k's rows go in the tail of the
  saved pattern record (`[5ac0h, 5c00h)`, an APT1 carrier, bound to the Kit
  index), through LFO3 1.3.4's pattern-encode event, and the Kit decode from
  the reload buffer reads them back from the reloaded pattern record. A
  reload from the project reads the APC1 carrier there the same way. All
  defaults leave the tail empty. Needs LFO3 1.3.4 in the bank.

`tests/test_st_arp_quicksave_emu.py` runs LFO3's real pattern-encode
wrapper and the native pattern codec: save, edit, reload; a restart between
save and reload; another Kit or a damaged carrier (defaults); all defaults
(empty tail); a container encode left to APC1; a reload from the project.
1.10.7 fails it at the first check. The eMMC round trip is a buffer copy.

`tests/test_st_arp_view_emu.py` (`shown_track`) checks both pages with
another track shown and its Sound's settings, the session unchanged, FUNC +
YES press/repeat/release passed to native on both pages and YES alone still
toggling, FUNC + NO passed without closing and a store beneath the view shown
on the next tick (once); 1.10.7 fails it. The native save itself and the TRK hold on the
panel are not emulated: both need a physical check.

## Editing beneath permanent mute (1.10.7)

Encoders keep editing the displayed ARP or chord page while permanent mute is
open, in either opening order. Mute retains the trig keys and LEDs. Other
windows still block ARP editing. A turn adopts native page navigation and the
selected track before editing, including a track change before the next tick;
held ARP steps are cancelled so they cannot redirect the first turn to OFS.

`tests/test_st_arp_native_stack_emu.py` checks both opening orders, both pages,
all active knobs, digital/analog tracks with/without POLY, navigation, track
changes, cancelled holds and unrelated-window ownership. The native-stack cases
also run in the retained/reentrant view suites. Encoder travel and model IO
remain explicit emulator boundaries; physical panel validation is pending.

## Publish the selected page before native composition (1.10.4)

Normal opening now selects its target TRIG/ARP page before publishing the
new view. The fallback path passes its current subpage into the same opening
routine, so both paths publish a coherent page and view together.

Native manager push calls visibility recomputation, which synchronously calls
UI compose (`4000a0e6`) and the real core tick before attaching the view.
Previously the key path still selected the preceding native page then:
the nested tick closed the new ARP session. 1.10.3's immediate logical close
therefore left both screen and keyboard absent. Under mute the fallback was
already on an ARP page, explaining the different behavior on hardware.

`tests/test_st_arp_reentrant_view_emu.py` executes that native compose/core
tick path and real base View constructor/destructor. It reproduces the blank
normal opening in 1.10.3, and checks cold entry, both pages, wrap/reopen,
fallback subpages, both mute orders and retained old owners on digital/analog
tracks with/without POLY. Only the LCD work after the tick is omitted from
composition. No new core hooks or periodic work are added.

## Re-entering ARP after mute/TRIG wrap (1.10.3)

Closing an ARP session now clears its logical UI binding immediately, while
native shared ownership continues to manage the view's lifetime. Previously
only its destructor cleared `arp_view`. A native callback retaining the old
view could therefore block a new session after removal: MODE still drew from
the old binding, but its closed view could not own the blue keyboard. Releasing
that owner made the keyboard work again.

`tests/test_st_arp_retained_view_emu.py` follows mute → ARP → chord → first
TRIG → close mute → ARP using native manager key traversal and a real native
shared-owner copy. It checks blue LEDs through the native LED frame/walk
before releasing that owner. The later old destructor must preserve the new
view, settings and a held step; old LED callbacks cannot claim the new keys.
It rejects 1.10.2 and covers digital/analog tracks with/without POLY. The extra
reference models a valid callback lifetime; the specific hardware holder is
not identified. Native cleanup/refcounts are executed, not forced by a mock.

This only changes close/destruction transitions. Core, AUDIO, foreground,
render and steady UI paths retain the previous behavior and cost gates.

## Mute first, then ARP (1.10.2)

ARP content stays visible whenever its native TRIG page is selected. Mute
always remains above ARP and owns the trig keyboard while present; closing
mute exposes the ARP keyboard without another navigation step.

1.10.1 prevented ARP creation if mute was already open, so native navigation
onto either ARP page left it empty. The tick now creates the transparent ARP
view below the native PermanentMuteMenuView. Native TRIG still takes both
key edges. The new view's retained list node is moved beneath mute using
native unlink/insert under the manager mutex, without changing ownership or
the highest opaque view. Unrelated windows still block creation.

Foreground, LED, drawing and render callbacks are unchanged. Additional
work happens only when opening beneath mute. The native-stack regression
checks both orders, both pages, mute removal, restored step taps, list links
and native publication/removal on digital/analog tracks with/without POLY;
`--mute-before` reproduces the blank page on the delivered 1.10.1 bank.

## TRIG pages and mute focus (1.10.1)

This fixes TRIG/ARP page duplication and keyboard ownership on top of the
current optimized 1.10 sources, preserving the clock, selector, event and
render optimizations. It adopts the native page index, relinquishes step
LEDs under mute, cancels held edits while retaining their releases, and
closes on native parameter-page changes even while covered.

Opening accepts MainScreen and its six normal published children, including
the transparent layers above TRIG; unrelated windows such as mute still
block it. The earlier 1.9.1/1.9.2 test deliveries incorrectly rejected those
normal layers and left ARP inactive. The native stack regression executes
the original MainScreen publication, manager insertion and drawing, and the
core contextual DRAW bus, checking both pages and blue step-key response.

The bank uses the current normal configuration, including Chorus 1.2, with
core 1.8.1 rebuilt from main. Only ARP UI source changes; render instruction
counts are compared with an unmodified bank from the same main revision.
See [the investigation](../../docs/TRIG-ARP-MUTE-INVESTIGATION.md),
`tests/test_st_arp_mute_emu.py` and `tests/test_st_arp_native_stack_emu.py`.

The consolidated MAIN optimization release is **ARP 1.10**. Sections labelled
1.10 through 1.13 below record local development iterations, all included in
this single release step from 1.9. See [the mapping](../../docs/MAIN-OPTIMIZATION-RELEASE.md).

## Lower idle Sound/event cost (1.13)

Sound settings use six aligned word comparisons and direct published settings
without supported root locks. MODE p-lock activation precedes the OFF exit.
Clock, selector, lock and persistence behavior stay unchanged. The core 1.8.1
callback-routing prototype is withdrawn; 1.8.1.1 keeps the original dispatcher.
See
[idle MAIN performance](../../docs/IDLE-MAIN-PERFORMANCE.md).

## Authored selector assembly and track scan (1.12)

The target `arp_next` selector now uses authored integer assembly, while the
portable C implementation remains for host builds. TRUE/UP/DOWN/CYCL,
ascending/falling ranges, rests, offsets and complete selector state retain
the previous behavior. Four fixed UP/DOWN bitmap stages avoid loop overhead
with sparse chords. ColdFire ISA_C `BITREV` plus `FF1` finds the lowest set
bit directly, both in the selector and in the running-track scan; track
processing order is preserved. No EMAC, SRAM or persistent cache is added.

The selector shrinks from 1,808 to 562 bytes. Against 1.11, the eight-track
callback goes from 1,047 to 1,023 instructions without emission and from
4,054 to 3,926 in the shown emission block. Full state and ABI match over
42,604 linked selector calls with no count increases, and the original
Digitone oracle retains its 11,520 output comparisons. Whole callbacks cover
changing held notes/locks/tempo, noncontiguous tracks and stop/reconfiguration
transitions. Hardware MAIN/cache effects remain unmeasured. See
[ARP MAIN performance](../../docs/ARP-MAIN-PERFORMANCE.md) for evidence.

## MAIN keyboard assembly and folded clock poll (1.11)

`hot.s` returns unchanged held-note sets with sixteen instructions and no
stack frame (previously 48 instructions and a 248-byte C work frame). Changed
sets still use the checked C traversal; it reads the old bitmap directly from
the selector until committing the new one, avoiding a redundant stack copy.
The runtime folds its clock poll into the caller and uses eight constant-offset
event-reuse checks. Native clocks, notes, gates, pool ownership and state match.

Against 1.10, the eight-track live callback goes from 1,415 to 1,047 instructions
without emissions and from 4,582 to 4,054 in the shown emission block. Forty-five
callback scenarios (330 blocks), 414 clock cases and 193 direct keyboard cases
have no instruction increases. Code grows moderately; cache timing and physical
MAIN savings remain to be measured. No EMAC or additional SRAM is used; existing
sampler/LFO3 placement, core and AUDIO stay intact. See the performance document
below for evidence and the SRAM/EMAC review.

## MAIN clock and settings cost (1.10)

The per-block callback reads an exact eighteen-entry musical-period table
instead of dividing `86400000` by the selected denominator and arming a
temporary clock just to read its period. Clock starts use the same table;
speed limits, generation validation and phase-preserving speed changes remain.

With no supported root p-locks, the callback reads the published settings
directly under native exclusion. With locks it builds the same private copy
and applies the same value validation. There is no persistent parameter cache,
new synchronization or SRAM allocation. The no-running-ARP exit is unchanged.

In the linked eight-track live fixture, a no-emission callback falls from
1,798 to 1,415 instructions; an emission callback from 4,965 to 4,582.
These are instruction counts with explicit native synthesis boundaries,
not cycles or total MAIN percentages. Core/AUDIO, samplers 1.4.5 and LFO3
1.4 are unchanged. Hardware validation is pending. See
[ARP MAIN performance](../../docs/ARP-MAIN-PERFORMANCE.md) for scope,
whole-state/event comparisons, changing locks/tempo and reproduction.

## Page popups and blue steps (1.9)

**The TRIG presses ARP takes show the page popup.** The native page key
moves the page and shows "<title> (n/m)" in a popup (`4003c50a`: the view's
title `40037dd0` into its UI-state object `+6Ch`). ARP moves the page itself
on three presses: onto the arp page, onto the chord page and, on the release
of the next one, back to the first TRIG page. Each now shows the same popup
(`st_trig_popup`, the printf form `400c33d0`): "Arpeggiator (4/5)",
"Arpeggiator (5/5)", "TRIG (1/5)" with POLY (3/4, 4/4, 1/4 without). NO and
the parameter page keys close without one, as before. The first page's stock
title "Trig Parameters" becomes "TRIG" (`st_trig_name_first`, from PAGE_SYNC),
also when the native page key reaches it.

**ARP's descriptor is found outside page actions.** `st_trig_current` read
the view manager of the application (`4016e804`, the project); the manager is
the UI controller's (`4016de80`, `+40h`). Until 1.9 page 3's descriptor was
ARP's only inside page actions; the popups above read it from the key
handler.

**Active steps are blue** (palette 14, the user's choice; green, palette 9,
until 1.8). The palette numbers index the stock RGB table (see the arp steps
below).

## Native TRIG pages and SCALE (1.8)

**The two ARP pages look like the other TRIG pages.** They draw inside the
native TRIG view, as POLY's page does, so the header (pattern, name, tempo),
the track/LEV rail on the left and the page indicator on the right are the
native ones on both pages. A page fills x 20..123, rows 0..53 (`ui.h`):

| page | top row (A..D) | bottom row |
|---|---|---|
| arp | MODE, SPEED, RANGE, LEN | the sixteen steps (smaller), OFS (E), LEN (F) |
| chord | NOTE, NOT2, NOT3, NOT4 | SCALE (E), the keyboard over the chord |

The controls take the native positions (x 24, 50, 76, 102) and label font
(`443da230`); a p-locked value is inverted. The native fonts are about five
pixels a character, so TRUE, DOWN, CYCL or 1/12 crossed their 17-pixel boxes
on the unit: MODE, SPEED, NOTE and NOT2..NOT4 take ARP's own 3x5 font
(`arp_small_text`, four pixels a character, at most 15), RANGE the native
value font (`443da210`). LEN is always the native knob; while it turns (and
1500 telemetry blocks after) its value ("1/16", "1.5", "128") takes the place
of its label, as the native controls show a value, then "LEN" again. On the chord page,
NOTE..NOT4 moved from E..H to A..D (their pushes clear held steps' NOT2..NOT4
from B..D), and F..H do nothing. On the arp page G and H do nothing.

The ARP view stays on the view stack, but no longer opaque (`+16h` = 0,
`400ffaf4`): the manager (`40100ade`) hides only the views below the highest
opaque one, so the MainScreen and its TRIG view draw beneath. The ARP view
draws nothing; it keeps the step LEDs (a LedHandler) and the key handling.
The pages are drawn by the contextual DRAW after the TRIG view, which then
runs the view's tail (`+b8h`) and the indicator (`4003a1c2`). The Digitone
fonts, rail artwork and framed labels of 1.0..1.7 are gone, and with them
`test_st_arp_ui_emu.py`'s drawing differential against the Digitone page
(it had failed on main since the speed/length fields changed).
`tests/test_st_arp_ui.c` checks 18,640 frames of both pages: everything inside
the page area, controls at the native positions, locks, LEN, SCALE, keyboard.

**Header titles and the native editor.** Added TRIG pages are page 3 (the
second TRIG page, Euclidean), so the header read "Euclidean (4/5)" and the
native editor took Euclidean's controls: on the unit, the arp page's
encoders changed Euclidean settings. Page 3's descriptor (PAGE_LAYOUT,
`4007b9d0`) is now ARP's while the MainScreen's TRIG view shows an ARP page:
the title "Arpeggiator" (header "Arpeggiator (4/5)") and no control IDs.
Encoders and their pushes on an ARP page are ARP's even without the ARP view
on top. The ARP view's "on top" test reads the stack's top (the sentinel's
previous node, manager `+14h`/`+4`), not `+1Ch`: that is the highest opaque
view, which stays the MainScreen since the ARP view is transparent. Reading
`+1Ch`, TRIG on the arp page went to the native page index without the chord
page (page 5 showed page 4). `test_st_arp_view_emu.py` models both
references and fails with the old test.

**SCALE** (list item 28, user's choice: snap to the nearest note). With SCALE
ON, every arp output snaps to the nearest note of the pattern's keyboard
scale (the lower one on a tie); notes already in the scale, and every note
with no scale (CHROMATIC), are unchanged. The scale and root are the active
pattern's, as the keyboard setup shows them: its PatternSettings record
(pattern `+2Ch`, data through vtable `+28h`, as `40015c00`/`40015b74` read it)
holds the scale at `+1Eh` (signed, -1 none) and the root key at `+20h`. The
native degree table `40248818` gives each scale's notes (row scale+1, words
8..15). The UI tick reads them while some Sound has SCALE on and publishes a
12-bit mask with the root (`arp_scale_key`); the generator snaps each output
with it (`arp_scale_snap`). SCALE is the Sound's byte 5 (the former padding,
always 0 before): earlier Sounds read SCALE OFF; an earlier ARP refuses a
Sound with SCALE ON and restores OFF. SCALE has no p-lock.
Its test and the falling RANGE branch add six instructions per emitted
note, SCALE off, against core 1.7's bank (analog
fixture: 685 → 691 for one track, 5,274 → 5,322 for eight; the fixture's
cost-equality check against that bank fails by these six).
`test_st_arp_runtime.c` checks every note against two scales and twelve
roots and the generator's outputs; the view fixture checks the toggle, the
Sound byte and the mask read from a pattern record.

## TRIG pages and falling RANGE (1.7)

**The ARP is in the TRIG pages** (list item 37). The double tap on TRIG is
gone. The arp page and the chord page are the last two TRIG pages, after
the two native ones and POLY's when the track has it: four pages without
POLY, five with it. TRIG on the last page before them opens the arp page;
TRIG there shows the chord page; TRIG on the chord page goes back to the
first TRIG page, on its release. The native page indicator counts every
page. The pages are shared with POLY through `syntakt/trig-pages.h`
([ADAPTING.md](../../docs/ADAPTING.md), "pages added to TRIG"): ARP adds its
two from PAGE_SYNC on an eligible audio track (not MIDI, FX or POLY
groups), and the TRIG view's page index follows the page the ARP view
shows. If the TRIG view reaches an arp page some other way, the tick opens
it. NO closes the view on the first TRIG page; SYN, FLTR, AMP and LFO close
it and reach their page as before. FUNC + TRIG and repeats stay native.

TRIG + YES (item 22) still randomizes the page shown before the TRIG press:
on the chord page, the chord (the view stays); just after TRIG went to the
chord page, the arp page; just after TRIG opened the arp page, the native
page before it (the view closes and the native randomizes it).

Until 1.8 the ARP view drew no page indicator (its Digitone layout used that
column); 1.8 draws the pages inside the TRIG view, indicator included.

**RANGE goes down too** (list item 27). From 1.10.6 to 1.11.3 RANGE showed
how many octaves the arpeggio moves from the root (-3..3, 0 the root octave
only); before 1.10.6 it counted the octaves played, as the Digitone does
(1..4 up, -2..-4 down); 1.11.4 shows 1..4 up and -1..-3 down. Only the label
changed, not the sound. Stored
values 0..3 climb 0..3 octaves; 4, 5, 6 fall 1, 2, 3 octaves, in the Sound
metadata and in RANGE p-locks alike,
so earlier Sounds and locks play as before. An older ARP reading a falling
RANGE refuses that Sound's metadata and restores OFF. A note below 0 is
skipped (a rest), as one above 127 was.
The selector's falling branch costs three instructions per emitted note
(analog fixture: 685 → 688 for one track, 5,274 → 5,298 for eight).

FUNC + encoder (item 26) stays as it is on the ARP pages.

## Chord page (1.2)

With the ARP view open, TRIG switches between the arp page and a chord page
(since 1.7 the last two TRIG pages, above). The chord page has **E: NOTE,
F/G/H: NOT2/NOT3/NOT4** and POLY's keyboard over the chord. They are the
pattern's own trig NOTE and chord lanes, the ones POLY plays (`chord.h`), so
they need no new storage and are saved with the pattern. Without held trigs,
E..H edit the track defaults; with REC and held trigs, each held step within
the track length, starting from its own value or the default, shown inverted
while the first held step has its own. F..H's push makes the held steps
inherit again. A..D, YES and the arrows do nothing on this page; the trig keys
and their LEDs stay the sequencer's. NOTE reads 60 as C4; NOT2..NOT4 read as
semitones, OFF at 0 and at raw 0 (see `chord.h`).

Edits go through the track model's native setters (`40027552..400276de` for
the defaults, `4002817a..400282e8` for a step), the TRIG page's own, which
notify the model as its edits do and refuse steps past the track length.
In 1.5, accepted NOT2..NOT4 edits are also mirrored to the playing
sequencer copy, including per-step edits, inherited clears and defaults.
The screen model could otherwise show the new p-lock while a following trig
still read the previous chord. The mirror uses the value read back after the
native setter and follows POLY's live recorder precedent. `test_st_arp_view_emu.py`
checks the model and sequencer copy separately for F/G/H edits and clears.

A sequence root plays its step's NOT2..NOT4 too: the arp holds the root and
those notes, in that order. ARP observes TRIG without consuming it and keeps
each trig's intervals by its prepared event, which ENQUEUE and NOTE_ACCEPT
see again; the first step after STOP (a static event the native start copies)
is kept apart for the next root without a record, and a root with neither
takes the track defaults. Held keyboard chords are unchanged. A track that
has NOT2..NOT4 left from earlier POLY use now arpeggiates them.

The knobs use native ticks ×1, ×8 with the knob pressed
(`400f66a2(event,1,8)`). The ARP page and NOTE on the chord page pass them
through the stock increment with choices table `443da178`; only whole values
move, and partial travel adds up until the knob turns back. NOT2..NOT4 apply
the signed ticks directly (1.4), because their native choices travel could
select a step without changing the value on the instrument. The MIDI TRIG page's table
`443da124`, first used for LEN, OFS and the chord page, gave them no travel
at all on the unit. 1.1 used control 13h's multipliers, those of a 0..127 Sound parameter,
and rounded any travel up to a whole value, so a slight turn moved them.

`tests/test_st_arp_view_emu.py` runs the page on the real setters with the
track model's data and notify as doubles; `tests/test_st_arp_generator_emu.py`
runs lanes by event, defaults, the first-step static and zeroed lanes through
the core's dispatch and pools. The instrument has not run either.

## Live chord recording (1.4)

The stock live recorder keeps the last key pressed on a step as NOTE and leaves
NOT2..NOT4 inherited. With ARP active, each fresh physical note press on that
step is captured. Once the stock recorder has written its last key, the ARP
restores the first key as NOTE and stores the remaining keys as relative
intervals in NOT2..NOT4, in both the UI pattern and the sequencer copy. A
single recorded note is left alone. Releasing a key or the native priority
resend does not add another chord note. A new step or REC off resets capture.

`tests/test_st_arp_record_emu.py` executes native UI note production, the
linked ARP fixup and sequence playback for C4–E4–G4 in TRUE/RANGE 2. The
stock recorder's step write and model lookup are explicit doubles. Physical
recording and the F/G/H encoder feel still need a Syntakt check.

## Pattern locks (2026-11-01)

ARP uses the shared pattern-lock service hosted by internal `state-st`,
automatically included before ARP. Selecting LFO3 is optional. Keep the
matching service and ARP objects together when building a bank; do not mix
ARP 1.11 with the older backend from an LFO3 1.x bank.

In the ARP view, enable **REC**, hold a sequencer trig and turn encoders A..D
to lock MODE, SPEED, RANGE and note LEN. OFS, the arp sequence length (F) and
YES are not locked: with trigs held they do nothing. Multiple held trigs
receive relative edits from their respective values. The edit context is the
native lock editor's: the app's 64-step selection of held trigs within the
track length (400c34d6, the test of 40038e42 and the lock preview), including
later sequencer pages; an edit marks the selection as the native editor does
(400c2d34), so that releasing the trigs does not toggle them. The view shows no
step label: p-locked values are inverted on their encoder bars. Releasing the trigs restores the
Sound's base values in the display; turning knobs without held trigs edits
those base values. Empty pattern steps acquire a native lock trig; writes
outside the track length are refused. Native step/track/pattern clear
operations also clear these locks.

Until 2026-11-02 the view also required live REC (400c2fb6, `+16Ah`, set by
REC+PLAY) and the edit mark (`+160h`) before the first edit, so REC alone never
entered lock editing on the instrument. The next bank entered it but wrote
nothing: it took the pattern model from the parameter view's `+68h`, which is
not the application, so LFO3's store lookup failed. The pattern and track
models now come from the application (4016e804), as the native editor's do;
the view fixture's model doubles reject any other argument.

An encoder push (A..D) with trigs held clears that lock on every held step.
The arp started by a trig keeps that trig's ARP locks for as long as it
plays (the root is consumed before the native effects, so the track's
published locks never carry them); a trigless lock trig passing a running
arp adds its ARP locks to it without restarting or stopping it. A new rate
keeps the phase of the last emitted beat.

A sequence root's outputs are native kind 1 (sequencer), live input's kind 2:
the native stale test (400a4236) drops an event whose kind is below the
track's last started note (45510fc8), so kind 2 outputs hid every following
trig and its locks until the arp ended. The runtime remembers its queued
outputs (pointer and note) so the root adapter neither recaptures them nor
plays one a newer root has superseded.

Slots 0x60..0x63 hold the four locks; 0x64..0x67 stay reserved in the shared
service and are not read. They are distinct from LFO3's 0x58..0x5f. The
existing shared maximum of 79 created lanes still applies; the native stored
block has 80 lanes. The compact private bank occupies 11,072 bytes (16,384
after allocator rounding), including both families' index.

### The arp steps on the trig keys

Outside REC, with the ARP view open, the sixteen trig keys are the arp's
sixteen steps on every track: steps up to LEN are lit, active ones in blue
(palette 14; green, palette 9, until 1.8) and muted ones in red (palette 3,
the stock note-trig colour); keys past LEN are dark. A press selects the step (as LEFT/RIGHT do);
turning any of A..F while steps are held edits each held step's note (OFS);
releasing a key without an encoder edit toggles that step. With REC (grid or
live), or with FUNC, key 2 or key 12h held, the keys and their LEDs stay the
sequencer's, and a release goes where its press went.

The LEDs use the stock LED frame (400094f4): the view stack (40100856) offers
the key LEDs from the top down to each view that is a `LedHandler`, found by
`dynamic_cast`, and the first setter of an LED wins (40008220). The view is
therefore a View followed by a LedHandler at `+50h`, described by its own
`__vmi_class_type_info` as TrackSelect's (401d42ec) describes its own. The
palette numbers index the stock RGB table that `40113c4a` uploads to the
panel (41 entries of r, g, b from `4024321c`, 6-bit channels): 3 is red
(`0f 00 00`), 9 green (`00 0f 00`), 14 blue (`00 00 0f`), 20 white.
`ARP_LED_ACTIVE` in `view.c` is 14.

Checks: `tests/test_st_arp_locks_emu.py` executes compiled storage, LFO3/ARP
isolation, clone/codec, capacity/reuse, event capture and ARP LEN acceptance.
The view fixture executes the native selection test and 64-bit step membership,
checks held-trig edits with explicit pattern-model doubles, runs the firmware's
`__dynamic_cast` on the view, and checks the step keys and their LEDs with the
LED setter as a double.
No physical instrument or full scheduler test is implied by these fixtures.

This is an **experimental SMZ module**, OFF at startup, for twelve independent
audio tracks (eight digital, four analog), fed by sequence roots or held keyboard notes. The last two TRIG pages (1.7, above) open a native
IView with the Sound settings; a new Sound keeps MODE OFF. The selector,
native event generator, clock and view are connected. This is an experimental hardware-test candidate; since 1.2 sequence roots
play their native chord lanes (the chord page above). Sound persistence uses the shared lifecycle
adapter and needs a physical save/reload/reboot check. The ARP is monophonic and works without POLY;
it never reserves other tracks. Each audio track has one ARP.

## Controls and view

Until 1.6 two TRIG presses (key 0x13) within 350 ms opened the view; since
1.7 TRIG on the last TRIG page before ARP's does (above). FUNC, repeats and
modal views do not open it. Failed opening on an unsupported track preserves
the native action and release. The adapter qualifies MainScreenView before
borrowing its selected-track model.

TEST02 corrects TEST01's key binding: the original MainScreen key switch
`40033ee0` routes key 19/0x13 to parameter page 0 (TRIG), and key 20/0x14 to
page 1 (SYN). TEST01 wrongly used key 18/0x12, so physical TRIG never armed the
gesture. The new view regression executes that native switch/getters/flags,
then the real global core KEY dispatcher to the ARP handler. It rejects TEST01
as a negative control and opens on TEST02. Parameter-page selection and the
manager's view dispatch remain explicit test boundaries. The core firmware is
unchanged; updating the SMZ bank and rebooting is sufficient.

Current eligibility is tracks 1..12 outside MIDI/POLY groups. A..F edit
MODE/SPEED/RANGE/LEN/OFS/sequence length. Left/right, or a trig key outside REC,
select a step, up/down edit its offset, YES toggles it, NO closes without disabling, STOP passes to native
transport. The page stays bound to its opening track. Opening another track
selects that track's settings while the others keep playing. MODE OFF stops only
the displayed track's generator.
Encoder D/LEN changes following output gates without dropping a held root.
Its temporary value label uses the original length spelling and fractions.
Settings follow the Sound through native copies, Kit/project and pool codecs,
Kit save/reload buffers and +Drive Sound records. Missing metadata restores OFF.

Until 1.7 `ui.c` reproduced the Digitone 1.44 ARP page (`40051390..40051928`)
with its fonts and rail artwork; since 1.8 it draws the native TRIG page
layout (above), keeping the Digitone step marks. `view.c` connects the native
stack lifetime using the same plain IView ownership as Recorder.

The canvas consumes strings synchronously. `length_bitmap` is adapter-owned.
Native framebuffer equality and physical UI operation remain unverified.

## Selector, native generation and clock

`selector.c` is authored integer C matching Digitone `40097e46..40098130`.
The caller owns held notes, insertion order and traversal state (180 bytes per
instance). `arp_next` returns a raw note, rest (-1) or no chord/stale generation
(-2). Settings occupy 24 bytes: MODE 0..4, SPEED 0..17, RANGE 0..3, note length
0..127, sequence length 0..15, 16-bit enabled mask and sixteen signed offsets.
Native transpose/scale policy remains separate.

Core 0.12.20 introduced `ST_NATIVE_NOTE_ACCEPT=20`, after mute/stale filtering
and Sound resolution, before effects. Its borrowed arguments are event, Sound,
effective musical time and frame end. Consumption still reaches the original
native cleanup, which frees the intercepted event exactly once. Core 0.12.21 /
host API 9 appends `native_dispatch` to query the existing OWNERS operation
if POLY is present; no provider means independent tracks. The old host prefix and 36-word profiler ABI remain intact.
No private code patches or additional dispatcher exist in ARP.

`runtime.c` retains one native template with balanced lock references and copies
one output when due. Outputs use native live-note kind 2 and strip retrigger
state. The first output can append to the original bucket. Only ordinary full
pitch/gate sequence/live trigs are supported; temporary pooled Sounds, other flags
and initial pool exhaustion fall through to native behavior. A superseded
infinite template is released before processing its replacement.

TEST03 also accepts the full factory flags (10781h), including bit 7 for the
native FX/velocity handling. The old mask incorrectly excluded bit 7. Partial
and legato predicates remain constrained; output flags retain source behavior
apart from the existing retrigger removal.

The queue adapter checks for a free bucket or matching timestamp before calling
the native allocator (which otherwise spins on exhaustion). Later allocation or
queue failures roll back references and recover at the next division without a
burst. IRQ uses bounded native pools; it does not allocate from the general heap,
wait, perform IO or draw. The module supplies a root, its step's NOT2..NOT4
(1.2) and octave/step offsets for sequence roots. Held keyboard chords are
connected independently.
Output gates use `length.c` arithmetic matching the original Digitone producer,
clipped to a finite parent's remaining duration. A native-zero infinite parent
keeps the sequence active; each output has its own LEN gate. Zero/-1 parent
sentinels are accepted. Stopped/held-step previews keep their native route.
Changing LEN/steps/range retains the root; mode/speed/track/context changes
retain the current stop/rearm policy. Complete Digitone input/scheduler lifecycle
equivalence is not established by the gate differential alone.

## Standalone monophonic keyboard input

Holding a chord feeds the selector; notes play successively on the configured
track. POLY is neither required nor modified. Eligibility still refuses its
groups so another voice allocator cannot expand or retarget these notes.

OS 1.41 `40119684` maintains a 128-note bitmap and insertion list at
`4553f6e0 + track*2e18h` before applying native mono note priority. `keyboard.c`
reads that state under native exclusion, validates list pointers and bounds
traversal to 128 nodes. Unchanged bitmaps take a short path; updates preserve
TRUE's insertion order and the clock phase. This observes releases that produce
no audible event. It never writes the native held-note set.

The existing IMMEDIATE event supplies the first live template. Consumed pooled
input is freed once. Outputs use timed ENQUEUE and cannot become keyboard input
again. The normal native internal clock also runs with transport stopped.
Releasing the last key, STOP, OFF or pattern/kit replacement releases gate and
template. While keys are held, sequence roots on that track yield to the chord.
LEN edits retain it. Template allocation failure keeps native input; output
pressure drops that division and recovers without a burst. No latch is added.
Enabling while keys are already held is not separately validated; a new native
key event starts the template.

`test_st_arp_keyboard_emu.py` executes original held-key/priority instructions,
native pools/queue/cleanup, the real core dispatcher and the linked module.
Only ARP is subscribed, without POLY or an owner-map double. Its 16 cases cover
order, chord edits, suppressed releases, all eight independent digital tracks,
all 128 note bits, stopped internal clock, LEN edits, mono sequence priority,
OFF/STOP/contexts, changed malformed lists and pool pressure. All pools recover.
Sound lookup/publication, smoothing and lock application are explicit boundaries;
synthesis, physical keyboard/UI, external MIDI and full scheduling are not run.

Current results: `out/core-st-0.12.21-arp-keyboard-checked/` (`keyboard.json`,
`generator.json`, `view.json`, lint and 62 common checks, zero optional skips).
Bank MAIN: 265,176 bytes. Core MAIN/AUDIO are identical to the LEN milestone,
with 24 resident bytes free; bank AUDIO is also identical. No new core hook,
API field or reserve is needed for keys. Isolated callbacks: held keyboard not
due 140 instructions, due 508; sequence OFF 7, not due 89, due 585. These are
fixture instruction counts, not cycles or device CPU percentages.

```bash
"$PY" -B tests/test_st_arp_keyboard_emu.py \
  --core out/core-st-0.12.21-arp-keyboard-checked/main.bin \
  --bank out/core-st-0.12.21-arp-keyboard-checked/synfact-machines.smz4 \
  --out out/core-st-0.12.21-arp-keyboard-checked/keyboard.json
```

`clock.c` uses native musical time: 21,600,000 per quarter / 86,400,000 per whole
note. It receives actual frame intervals, never UI ticks or an accumulated BPM
estimate. It handles wrap, an exclusive deadline and stale generations, emitting
at most once per frame. STOP, pattern/kit pointer replacement, header load/reset,
disable and ownership changes stop the template. External-clock/device scheduling
is not yet verified.

## Offline verification

### TEST04: eight independent digital tracks

Each track owns its settings, runtime/selector, phase, generation, live flag,
context and preview Sound snapshot. The page selection never retargets another
track's engine. Only running bits are visited in MAIN; OFF returns immediately.
One output per running track per frame remains the bound. Native pools, API,
firmware, AUDIO and compiler flags/reserves are unchanged. MAIN bank: 270,364 B.

`test_st_arp_multi_emu.py` runs eight simultaneous native-producer chords,
independent disable, different rates/gates, stopping all templates, and eight UI
pages retaining their settings. Native pools balance; original keyboard,
generator, native-producer and view tests plus 62 common checks pass offline.
Physical TEST03 pad/keyboard behavior was confirmed by the user; simultaneous
TEST04 load has not yet been measured on the instrument.

Isolated callback instruction counts, with unchanged held sets:

| Running tracks | No emission due | All emissions due |
|---|---:|---:|
| 0 | 8 | 8 |
| 1 | 173 | 570 |
| 2 | 323 | 1,112 |
| 4 | 623 | 2,195 |
| 8 | 1,223 | 4,363 |

These exclude complete synthesis/device scheduling and are not CPU percentages.
The user's unchanged CPU display supports only a small visible cost in that
single-instance test; it does not measure eight instances.

Persistence is still **not connected**. The agreed ownership is the Sound,
including Sound copy/load, +Drive and kit/project save/reload. The storage audit
and the required integration tests are not in the repository yet.

### TEST03: native UI producer and borrowed preview Sound

Physical TEST02 opened but played ordinary pad/keyboard notes. Its live fixture
had supplied 10601h and a null preview Sound, unlike the native UI producer.
The original factory-default initializer `400b3574` writes flags 0780h. Note-on
`40104c02`, with UI origin 64, produces 10781h and borrows the current preview
Sound through global `444842d0`. Note-off `4010502c` produces flags 0, and native
priority may resend a held note after the release. TEST02 rejected those inputs.

TEST03 accepts the full flags and that known preview source. The first live
template captures the flat 123h-byte Sound into private instance storage, keeping
native +2ch publication semantics. It does not retain mutable UI storage or
substitute a different kit Sound. Native event copy/free own lock +44h only,
not Sound +2ch. Generated outputs are due and consumed in their current MAIN
frame under native exclusion before UI replacement of the template. Unrelated
temporary Sound sources remain unsupported. A zero-flag release updates the
held set without discarding other held keys.

`test_st_arp_live_producer_emu.py` runs factory initialization, real note-on/off
producers, mono priority, core/pools/queue and pitch/gate. It covers eight tracks,
single-note octave arpeggios, TRUE chord order, preview-copy independence,
native zero-flag release/resend, full-flag sequence roots and OFF. It rejects
TEST02 as a negative control. Thirteen cases pass alongside the original sixteen
keyboard cases, view/key and generator regressions, and 62 common checks without
optional skips. MIDI bookkeeping, record-message/position, Sound publication,
smoothing and lock application remain explicit boundaries; no synthesis or
physical input/rendering is claimed by those fixtures.

Historical TEST03 candidate: `out/core-st-0.12.21-arp-native-live-r1/`. Bank MAIN is
265,580 bytes. The core firmware and AUDIO are unchanged, as is bank AUDIO.
Only the bank must be replaced for TEST03, then the instrument rebooted.
TEST03 was subsequently confirmed on hardware. TEST04 added eight digital
instances. TEST05 adds Sound persistence; see the current behavior above.

Use [SYNTAKT-BUILD.md](../../docs/SYNTAKT-BUILD.md) flags/toolchain unchanged.
All outputs go under ignored `out/`; no MIDI/USB/device access.

- `test_st_arp_selector_emu.py`: 360 configurations / 11,520 selector calls
  against untouched Digitone instructions; twelve independent selector states,
  held-note invariants and MODE OFF opening (the nine double-tap cases went with
  the gesture in 1.7). Also 2,772 target
  clock polls across 54 division/tempo configurations. Stack/register checks,
  unchanged instruction audit and negative control.
- `test_st_arp_ui.c` (1.8, host, in the common regressions): both TRIG pages
  inside the page area, native control positions, locks, LEN, SCALE, keyboard.
  It replaces `test_st_arp_ui_emu.py`'s Digitone drawing differential.
- `test_st_note_accept_emu.py`: 384 stock/core acceptance cases and four native
  cleanup cases. Condition/dispatcher are doubles; host tests run real dispatch.
- `test_st_arp_generator_emu.py`: linked module, real core dispatch, native
  pools/refcounts/queue, pitch/gate writes and cleanup. Covers finite/infinite
  notes, pool exhaustion, rollback/recovery, replacement, STOP and next native
  notes. Publication, smoothing, lock application and owner-map provider are
  explicit doubles/boundaries; no synthesis/audio assertion. The bank contains
  LFO3/POLY, but this fixture does not initialize their active engines.
- `test_st_arp_length_emu.py`: all 128 gates and displayed labels match the
  SHA-pinned original. Executes its gate producer/store and 21,504 DN/ST
  stock/core countdown comparisons at 30/120/300 BPM. The 128 settings also
  reach native output gates through the linked module, retaining a held root
  across edits. Checks the note-off flag boundary, not synthesis or audio.
- `test_st_arp_view_emu.py`: linked TRIG-page opening (1.7: PAGE_SYNC, the
  tick, the page index, TRIG + YES), MODE OFF, A..F limits, steps,
  modal priority, STOP, close/dispose/reopen and failure passthrough; 1.9:
  the page popups on 4 and 5 pages, digital and analog (the popup `400c33d0`
  is a double; the descriptors go through the core's PAGE_LAYOUT). Stack
  ownership, allocation, base view ctor/dtor and text rasterization are doubles;
  the native rail constructor executes. Font metrics/maps/pixels (453 and 599
  glyph bytes) and 27x27 rail image/mask compare byte-for-byte to Digitone.
- Host clock/runtime tests cover tempo changes, wrap, rests, chord order,
  references and failed allocation/queue. They run in common regressions when
  the bank contains ARP. General core/bank regression retains optional reference
  and prior AUDIO comparisons; unavailable inputs are not reported as passes.

LEN milestone outputs (current results are in the standalone keyboard section):
`out/arp-selector-native-clock-final/result.json`,
`out/arp-ui-native-fonts-r1/result.json`, and
`out/core-st-0.12.21-arp-len-checked/` (verification, lint, combined bank,
regressions, `generator.json`, `view.json`, `note-accept.json`).
The laboratory ELF RWX warning describes its emulator section, not a device bank.

Generator-only callback counts in the fixture are 7 instructions OFF, 88 active
not due and 524 due including native copy/queue. These are not cycles, CPU
percentages or active LFO3/POLY composition measurements. Core resident memory is
65,512/65,536 bytes (24 free), with the agreed flags and reserve unchanged.

Example emulator environment and connected checks:

```bash
"$PY" -B tests/test_st_arp_generator_emu.py \
  --core out/core-st-0.12.21-arp-len-checked/main.bin \
  --bank out/core-st-0.12.21-arp-len-checked/synfact-machines.smz4 \
  --out out/core-st-0.12.21-arp-len-checked/generator.json
"$PY" -B tests/test_st_arp_view_emu.py \
  --core out/core-st-0.12.21-arp-len-checked/main.bin \
  --bank out/core-st-0.12.21-arp-len-checked/synfact-machines.smz4 \
  --out out/core-st-0.12.21-arp-len-checked/view.json
```

The selector differential script takes `--digitone-main`, `--toolchain` and
`--out` (a new output directory). The SHA-pinned donor remains a read-only local
input. No firmware or generated assets belong in Git.

## LEN source-port detail

`length.c` is authored C translated from the observed native instructions and
validated by executing them. The regular table is expressed as six arithmetic
ranges. Labels are formatted without shipping the firmware string table,
including its `1.5` spelling and `1/64` through `1/2` aliases.

The DN 1.44 producer adds one table entry to the displayed setting. At LEN 127
(label `128`) it reads the following positive word, 2,136,268,810. The original
consumer stores it unchanged; the signed native countdown treats it as finite.
The compatibility case retains that observed value, not an infinity sentinel.
A finite parent clips it; STOP/disable release it through the native track
release path. This does not assert parity for other Digitone OS versions.

Current LEN differential: `out/arp-length-r5/result.json`. Run it with `"$PY"`
(Unicorn, see [SETUP.md](../../docs/SETUP.md)) and a new output directory:

```bash
"$PY" -B tests/test_st_arp_length_emu.py \
  --digitone-main "$DIGITONE_SECTIONS/section_3_MAIN_OS.bin" \
  --stock-main out/arp-study/stock-main.bin \
  --core out/core-st-0.12.21-arp-len-checked/main.bin \
  --bank out/core-st-0.12.21-arp-len-checked/synfact-machines.smz4 \
  --toolchain "$SGDK_BIN" \
  --out out/arp-length-NEW
```


## TEST05 hardware candidate

`out/core-st-0.12.22-arp-sound-final/` contains the verified core and bank.
Install both, then reboot. The existing TEST04 firmware lacks host API 10 and
cannot initialize the persistence module. Artifacts for the user are packaged
separately under `out/Syntakt_ARP_Digital_TEST05_20261030/`.

`tests/test_st_arp_persist_emu.py` covers the shared lifecycle bus, actual
Sound/Kit/pattern codecs, native project serializer for Kits/pool, cleared-RAM
reload, snapshots, copy/free/defaults, nondefault LFO3 coexistence, short export
canaries, +Drive wire records and a held chord reset by loading OFF.
The project lifecycle audit and the default-carrier save/load optimization are
documented in `docs/PROJECT-LIFECYCLE-AUDIT.md`. A carrier with only default
ARP settings is omitted; old APC1 carriers remain readable.
The displayed Sound settings stay separate from another Sound selected by a
sequence Sound lock. All eight voices and existing timing paths remain active.
The final physical save/reload/reboot and +Drive IO checks remain for hardware.


## TEST06: analog tracks

`out/core-st-0.12.22-arp-analog-r1/` extends the same generator to all twelve
audio tracks. The core SYX is byte-identical to TEST05; only the SMZ changes.
Four runtime states are added. The Sound metadata format already stores all
12 Kit Sounds and needs no change. FX and MIDI tracks remain excluded, as do
POLY masters/slaves. The parent workspace and POLY sources were not edited.

The original native consumer resolves the Sound, applies transpose/clamp,
writes the shared pitch/gate arrays and sets the existing trigger masks. Its
native track-to-voice map maps tracks 9..12 to analog voices 0..3. ARP emits
ordinary native notes through that path; it adds no analog hardware sender.

`test_st_arp_analog_emu.py` executes native UI producers and effects for all
four analog tracks, repeated notes, short-gate expiry, retrigger during a long
gate, transpose/clamping, sequence roots and OFF passthrough. It also checks
12 simultaneous chords, balanced pools/STOP, owner/MIDI/FX refusal and T9..T12
pages. Its CPU differential compares the frame callback with TEST05; note-event
admission is measured separately. No SPI/DAC, machine control translation,
physical pitch/audio or physical CPU percentage is asserted.

The bank MAIN image grows by 2,228 bytes, to 441,780. The existing per-block
counts for 0/1/4/8 active live ARPs are unchanged in the fixture; 12 active ARPs
cost 1,823 instructions on a non-note block and 6,531 on a due-note block.
These are instruction counts, not cycles. Files for hardware testing are under
`out/Syntakt_ARP_AllTracks_TEST06_20261030/`.

## Parameter page handoff (1.3)

From either ARP page, SYN, FLTR, AMP and LFO close the ARP view and pass the
same press to the native page handler. SYN's second tap can then open the
machine selector without the ARP view remaining beneath it. TRIG still switches
between the two ARP pages. The linked `test_st_arp_view_emu.py` fixture checks
both pages and all four keys through the core key dispatcher, including the
native handoff of the release and second press. Physical display behavior still
needs confirmation on the Syntakt.
