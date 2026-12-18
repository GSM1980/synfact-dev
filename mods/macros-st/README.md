# Performance Macros (macros-st)

Version **0.3.0**, Syntakt OS 1.42, core 2.9 or later (host API 20).
A bank module: no firmware site is patched, no AUDIO code.

The Analog Four MKII's PERFORMANCE mode (its manual, section 9.3) on the
Syntakt: eight performance macros, one per DATA ENTRY knob. Each macro moves
up to four parameters at once, chosen from any of the twelve audio tracks,
each with its own depth. The parameters are the ones an LFO can target (the
native LFO destination lists of the track's machine). Macros can be named and
made bipolar. Positions, destinations, names and the bipolar setting belong
to the pattern (its Kit) and are saved with it, as the A4 saves them with
its kit.

> **Status: tested on one unit up to 0.1.3** (the page opened and the
> knobs worked). 0.2.0 lagged badly on the unit and then hard-crashed: every
> key, encoder and tick event composed and sent the whole screen itself
> (40100966). 0.2.1 only asks the frame controller for the next frame, as
> perffx-st and system-info-st do. 0.2.1 ran without lag but crashed on
> FUNC + an encoder push (MODULATION SETUP): it was built with m68k-linux GCC,
> which reads a returned pointer from A0, and the firmware returns pointers in
> D0 (the parameter label 40012b24, and through core-st's hook A0 is stale).
> 0.2.2 declares every pointer-returning native as returning a u32, which both
> m68k-elf and m68k-linux GCC read from D0; in the built module no firmware
> call is followed by a read of A0. 0.3.0 adds track mutes on the trig keys
> and lights them; 0.2.2 and 0.3.0 have run only in the host tests below.

## Compared with the A4

| A4 MKII (9.3) | Syntakt (macros-st) |
|---|---|
| [PERF] | hold FUNC, tap FX twice |
| 10 macros, knobs A–J | 8 macros, knobs A–H |
| 5 parameters per macro, knobs A–E / depths F–J | 4 parameters per macro, knobs A–D / depths E–H |
| FUNC + [PERF]: PERF SETUP (CONFIGURE, RENAME) | [PAGE] on the PERFORMANCE page |
| press a knob A–E: choose the track | push a knob A–D: choose the track (push again or YES: back to parameters) |
| TRACK LEVEL turn: preview; press: bipolar | LEVEL turn: preview; push: bipolar |
| parameters from all six tracks | parameters from the twelve audio tracks (the FX track is not offered) |
| track mutes on [TRIG] 1–6 (FUNC held: on release) | trig keys 1–12 the audio tracks, 13 the FX track (FUNC held: on release); the trig LEDs show the mutes |
| copy/clear/paste in the menus; PERF mute (FUNC + QPER); PERFORMANCE MIXER; QUICK PERFORMANCE | not included |
| no parameter locks of macros | the same: a macro never records locks |

## Using it

**PERFORMANCE page** (FUNC held + FX, FX within 0.4 s). The first FUNC + FX
tap still opens ANALOG FX BLOCK ROUTING, as on a stock unit; the second
closes it and opens this page, with FUNC still held.

    MUTE: □□-□□□□□□-□□□ FX        the sequencer's mutes (12 tracks, FX)
     (○)   (○)   (○)   (○)        macros A..D: knob, 3-letter name
     BIG   OVE   GRI   WOB
     (○)   (○)   (○)   (○)        macros E..H
    BIG DROP:40           [A04]   the macro last turned; the pattern

| | |
|---|---|
| **A..H** | turn macros 1..8 (0..127; bipolar: -64..+63) |
| **FUNC + push A..H** | that macro's MODULATION SETUP |
| **PAGE** | the SETUP menu |
| **trig 1..12, 13** | mute or unmute track 1..12, the FX track |
| **FUNC + trig** | mark tracks; they change together when FUNC is released |
| **NO** | close |
| TRIG, SYN, FLTR, AMP, LFO | close and go to that page |

The trig LEDs show the mutes while the page is open: green a playing track,
dim red a muted one, yellow a track marked with FUNC (trig 13 is FX; 14..16
are dark). On the other pages of the mode the trig keys do nothing, so no
trig lands in the pattern. TRK, transport, LEVEL and FUNC + YES (quick save)
keep their native functions on this page. Changing pattern while it is open shows the
new pattern's macros. The knobs turn with the firmware's own acceleration;
the targets are written once per screen tick (30 a second) with the
combined movement.

**SETUP** (PAGE): CONFIGURE or RENAME with UP/DOWN, YES to open, NO back.
Both list the eight macros by knob letter and name (UP/DOWN or knob A,
YES opens, NO back).

**MODULATION SETUP** (CONFIGURE, or FUNC + push on any page): the macro's
name, its value bar on the left (UNI/BIP), and four columns: track,
parameter, depth knob and depth.

| | |
|---|---|
| **turn A..D** | that column's parameter: the LFO destinations of its track's machine (on an empty column the active track is taken) |
| **push A..D** | that knob now chooses the column's track (`--`, T1..T12); push again or YES: back to parameters |
| **UP / DOWN** | the parameter (or track) of the column last used, one step |
| **LEFT / RIGHT** | the column last used |
| **turn E..H** | depth of columns A..D, -64..+63 |
| **turn LEVEL** | preview: turns the macro |
| **push LEVEL** | unipolar / bipolar |
| **FUNC + NO** | clear the column last used |
| **NO** | back (to the list, or to PERFORMANCE) |

**RENAME** (SETUP > RENAME > a macro): eight characters. UP/DOWN or knob A
change the character (space, A–Z, 0–9, `- + . / * #`), LEFT/RIGHT or knob B
move; YES saves, NO cancels. Unnamed macros show `MACRO 1`…, `M1`… on the
knobs; the knob label is the name's first three characters.

### What a macro does

A macro moves each of its targets away from a **base**:

    target = base + span × depth × position × 2 / 127²

where span is the parameter's range (max − min) and position is 0..127, or
-64..+63 for a bipolar macro. For a 0..127 parameter, depth +63 with the
macro at 127 moves it up by 126 steps, and depth -32 at 127 moves it down by
64. Results are clamped to the parameter's range; parameters with few
positions (waveforms, switches, ratios) move in whole positions.

The base is read the first time the macro moves after the page opens, after a
pattern change, or after that destination is edited: it is the target's value
minus the macro's current share. So a macro at 0 (bipolar: at its centre)
leaves the sound as it was, as on the A4, and a parameter changed by hand
while the page was closed becomes the new base. Switching a macro between
unipolar and bipolar first returns it to its neutral position, so the sound
does not jump.

Targets are written with the firmware's own Sound setter, as turning the
parameter's knob is: the Kit changes, and saving the pattern saves the moved
values. Unlike a knob, a macro never records parameter locks, even while live
recording. Existing locks on trigs still win over the track value during
playback, as they do for a knob.

## Saving

Pattern *k* plays Kit *k*, so each pattern's macros are stored with Kit *k*,
in a 180-byte record (`PMC2`: positions, the bipolar macros, destinations,
names) in the tail of each encoded Kit slot, at `[0x14e0, 0x1594)`. 0.1.x's
112-byte `PMC1` records still load (as unipolar macros without names) and are
written back as `PMC2`. The stock firmware never reads that range, so a
project saved here still opens on a stock unit (without macros). Records go
wherever the firmware writes a full Kit slot: the project, the power-cycle
mirrors (no project save needed), and the quick save/reload buffers (FUNC +
YES / FUNC + NO). A pattern without a record has empty macros. Layout and
checks: [persist.c](persist.c); [FORMAT.md](../../docs/FORMAT.md).

**This range is LFO3's in upstream Synfact.** The `state-st` service (which
`lfo3-st`, `arp-st` and `playhead-st` bring with them) keeps its trailer
there. This fork's bank is meant to hold **only this module**. If a bank does
contain one of those modules, macros-st notices it in the bank's mod list and
never writes or reads the slot: the macros then work but are not saved.

## The FX key

The FX key is key ID 7. It comes from the stock OS 1.42 MAIN: MainScreen's
key switch (`40033f0a`) opens `PrePostRoutingMenuView` (the ANALOG FX BLOCK
ROUTING menu, constructor `4004be26`) on FUNC + key 7, and the track
selection at `40046518` maps key 7 to track 12, the FX track.

## Build

Set up the tools as [docs/SETUP.md](../../docs/SETUP.md) says, build and
install the core `.syx` as [docs/SYNTAKT-BUILD.md](../../docs/SYNTAKT-BUILD.md)
says, then build a bank with this module alone:

```bash
"$PY" -m elekloader.sdk.syntakt.smz --module mods/macros-st --out out/macros/synfact-macros.smz4
```

The report must list `"modules": ["macros_module"]` and
`"firmware_required": false`. Send the bank as SYNTAKT-BUILD.md says
("The device"); `/mods` holds one bank, so this replaces any other.

## Tests

```bash
# The core's bank parser on the bank (SYNTAKT-BUILD.md; any 32-bit x86 C compiler)
"$LLVM_MINGW_BIN/i686-w64-mingw32-clang.exe" -O2 -I elekloader/sdk/include \
    tests/test_st_smz_extensions.c mods/core-st/smz.c -o out/check/smz-parser.exe
out/check/smz-parser.exe out/macros/synfact-macros.smz4

# The record: round trip, PMC1 compatibility, slot bounds, damaged records,
# copies, mirrors, the shared-tail guard; every page rendered (optional .pbm)
gcc -m32 -O2 -I elekloader/sdk/include -I mods/macros-st tests/test_st_macros.c -o out/check/macros-test
out/check/macros-test out/check/macros

# Input and targets: the gesture, routing close, every page's keys and knobs,
# LEVEL preview, bipolar, names, offsets and clamping, pattern change
gcc -m32 -O2 -I elekloader/sdk/include -I mods/macros-st tests/test_st_macros_input.c -o out/check/macros-input
out/check/macros-input
```

`test_st_macros_input.c` maps the firmware words the module reads (the
application singleton, the playing Kit pointer, the live Kits) at their own
addresses in a 32-bit Linux process, so it runs on Linux (or WSL), not with
the Windows clang.

## Checked against the stock OS 1.42 file

Run on the owner's official 1.42 file (MAIN SHA-256 `1a9723b1…`) with
`m68k-linux-gnu-objdump -m m68k:cfv4e` and Unicorn. The slot and range
checks rerun with `python tools/check_st_macros_firmware.py --stock
"$SYNTAKT_STOCK"`:

- FX is key 7 (MainScreen key switch `40033f0a`; track selection `40046518`).
- The setter writes `Sound + 14h + 2 × 400a5cc2(id)`, and for all 2,508
  (stock machine, LFO-destination slot) pairs `400a5cc2(400a6464(slot, type))`
  is the slot itself: the value read is the value written.
- Every LFO-capable parameter has flag 200h (the union of the native LFO
  lists; 400h and 800h mark subsets).
- Ranges come from `400a6340` (the parameter record's +8): 1,615 of those
  destinations span 0..7f00, the others do not.
- The setter's fifth argument records locks while live recording; the module
  passes 0.
- 1.42's view close is `400ffec6` (`400ffd02` and `400a62c8` in the docs
  are 1.41 addresses).

## What still needs a unit

These come from this repository's notes but have not been checked with this
module running:

- **The gesture.** FUNC + FX's first tap opens the routing menu; the second
  tap closes the view on top of the stack with the native close
  (`400ffec6`). Check that it is the routing menu that closes, and that
  nothing else does.
- **Writing targets.** The Sound setter (`40013304`) is called with record
  = 0 and notify = 1, as recorder-st does. Check that a continuous parameter
  sounds at once while the sequencer runs, and that undo, the parameter pages
  and the Kit's "edited" state behave.
- **The FX track** is not offered as a target track yet.
- **Mutes and LEDs.** Trig keys call the native mute setter `40020386`
  (project settings = application + 30h; the MIDI mute CC's path,
  `4008a2c6`); its notification should reach the screen, MIDI out and the
  sequencer's copy at the next step. The LED view is perffx-st's, pushed only
  over the MainScreen; while FUNC is held the OS's own mute view is on top
  and lights the trigs instead. Check both.
- **Mirror re-encode** after a macro change (`kit_changed`, half a second
  after the last change) and the record surviving power-off.
