# MAIN analog voice control

The OS 1.42 MAIN audio interrupt runs `0x4009f1be` for the native drum
oscillator path on tracks 9–11. The routine writes waveform switches,
oscillator calibration codes and the 32-value control ramp. Its outputs feed
the analog control frame. Track 12 has a separate cymbal path.

Core 2.16.3 replaces three fragments in that routine.

- The waveform update uses fixed clear and set masks for the two oscillators
  per voice. It preserves unrelated frame bits and publishes the same three
  locals for the later pitch and envelope code.
- The calibration selector scans the ten live signed thresholds from the end.
  The first match is the last one the original forward scan would have kept.
  This also preserves repeated and unordered thresholds, including the default
  index of zero.
- The ramp stores eight consecutive values per `MOVEM`. Between stores each
  lane advances eight times the original increment with 32-bit wrapping.

The new code and tables occupy 616 bytes inside the replaced switch region.
The two other fragments jump into this region. The original switches used
internal jump tables. The rest of the firmware still reaches the routine at
its original entry. The SDK pins the whole replacement span to its stock
SHA-256, and the core builder audits the three assembled functions. The
resident MAIN layout is identical to 2.16.2, so the existing USB SRAM plans
and the SMZ4 bank can be used as built.

## Verification

```sh
python tests/test_st_analog_control_emu.py "$SYNTAKT_STOCK" out/CORE_BUILD
```

The linked test compares all 256 mode byte values for each voice and the
default layout, 1,024 signed calibration cases, and 768 ramps including
wraparound and steps of zero. It checks the live registers, live stack and
MAIN SRAM at each stock continuation. The same test runs in the common
regressions when Unicorn and the stock file are available.

An analog-emu XDIFF with the full bank compared 80 complete native calls
from live state. Registers, EMAC, SRAM, DDR and I/O agreed in all cases.
The average fell from 822 to 569 instructions per call.

For a full-bank performance comparison, boot each image with the same SMZ4
and snapshot at rest after the lender settles. Profile matching repeated MIDI
notes on tracks 1–3, 9–11 and 12 over 488 MAIN blocks. Use the existing cache
table for the selected USB configuration with `XPROF_ILOCK`. The model uses
the method in [Stock MAIN CPU profile](STOCK-MAIN-CPU-PROFILE.md). The measured
quantity is from emulation. System Info `M` and `MPK` on the instrument give
the hardware result.

USB MIDI with the full 9-machine, 23-module bank (including Performance FX,
Microtune and ICACHE LOCK). Both runs started from the same snapshot with
seven notes per chosen track at 40 ms intervals. The baseline uses the
original three fragments at their native addresses.

| Scene | Stock control, modeled MAIN | Compact control, modeled MAIN | Saving |
| --- | ---: | ---: | ---: |
| Stopped, one digital or three digital tracks | Same | Same | 0.00 pp |
| One analog drum track (9) | 46.18% | 45.93% | 0.25 pp |
| Three analog drum tracks (9–11) | 50.57% | 49.68% | 0.90 pp |
| Cymbal track (12) | 45.17% | 45.17% | 0.00 pp |

With the same 23 modules, the USB AUDIO/MIDI SRAM plan saved 0.45 and 0.95
points for one and three analog tracks. The OVERBRIDGE configuration saved
0.33 and 0.77 points. These profiles select the corresponding SRAM plan and
locked lines without USB traffic. The experiment with a zero-step ramp branch
gave effectively the same result for one voice and a further 0.11 points for
three voices in the 22-module USB MIDI run, so the implementation uses one
ramp path.

A USB MIDI simulation reassigned the four locked lines that now hold table
data. It recovered a further 0.10 points during analog playback with the
23-module bank. The profiles above use the existing lock table, so
the change is usable with the same bank on Core 2.16.2 and 2.16.3.

## Track 12 and the USB SRAM lender

The USB MIDI plan already copies the native cymbal renderer (`0x4009b73c`)
and its filter helper into SRAM. Core 2.16.4 links that copy to the cymbal
slot at `0x402a1f04` when the stock slot still points to the original routine.
The level-5 renderer caches four callbacks starting at `0x43bdd7f8` and
reuses them between triggers. The lender switches the matching live callbacks
under the same interrupt mask as the table update. It restores them during
reclaim even if another writer has since changed the table entry. USB
AUDIO/MIDI and OVERBRIDGE use the DDR renderer for track 12.

The native and SRAM routines agreed for 84 XDIFF calls from live voice state,
including the release tail. In a separate full-bank comparison the complete
24-bit SSI transmit stream agreed across 48,000 frames on all eight codec
channels, and 637 analog control frames matched. The emulated analog WAV
shows a timing artifact. The model samples the last DAC value when the
firmware reads SSI receive data. Four reads picked different DAC6 samples
from the same ordered transmit stream, and the analog filter carried those
differences into later output samples.

The USB tests exercise both native clear hooks and check the callbacks at
the entry to the clear routines. The full-bank emulation switches modes in
the firmware menu with notes on track 12 and checks the live callback, SRAM
loan and ICACHE LOCK state for all six transitions between USB MIDI,
USB AUDIO/MIDI and OVERBRIDGE. A 48,000-frame capture spanning the switch
from USB MIDI to USB AUDIO/MIDI also matched the DDR callback baseline on
all eight 24-bit codec channels.

With the same 23-module bank and the USB MIDI I-cache lock table, seven notes
on track 12 over 488 MAIN blocks cost 45.18% modeled MAIN with the DDR callback
and 44.27% with SRAM in the same 2.16.4 build. Compared with 2.16.3, the complete
2.16.4 build went from 45.17% to 44.27% on track 12. The complete build moved
from 41.95% to 41.98% at rest, from 46.43% to 46.56% on three digital tracks,
and from 49.68% to 49.74% on tracks 9-11. These are emulated cache and cycle
estimates.

## MAIN render returns in USB MIDI

The MAIN renderer can leave SRAM for `0x400a47aa` and `0x400a47c6`. Both
paths branch back into the analog preparation. The DDR branch targets were
inside existing SRAM pieces, but execution continued from their DDR copies.
Core 2.16.5 uses the last 44 bytes of the USB MIDI window for these paths
and relocates their three return branches. On USB MIDI the resulting SRAM
plan reaches `0x8000c100`, the exclusive end of the original window.

With the previous I-cache lock lists, a live-snapshot comparison isolated
these returns and saved 0.31 to 0.43 modeled points across idle, tracks 1-3,
tracks 9-11 and track 12. All 48,000 frames matched on the eight 24-bit
codec channels in each test. With the new lock lists, restoring only the
DDR paths in the same 2.16.5 image increased the modeled MAIN cost by
1.23 percentage points on track 12 and 0.83 in the mixed scene. The codec
frames also matched in both tests.

The pitch-conversion callbacks at `0x40118f34` and `0x40118f52` are also
copied into SRAM. A native table at `0x40245b58` still directs the renderer
to DDR. The callbacks had no measured I-cache misses in the track 12 and
mixed scenes with the new lists.

[I-cache lock 0.2.1](../mods/icache-lock-st/README.md#full-bank-profiles-021)
retunes the three tables against the full bank and can be evaluated separately.

## Core 2.17.1 with the 128-step bank

The optimized core includes the changes on `origin/main` at `d2426e3`.
The full bank has nine machines and 25 modules. On this build, restoring
both DDR returns with the new lock lists cost 1.05 modeled MAIN percentage
points on track 12 and 0.75 in the mixed scene while Seq128 was scanning its
initial storage area. The eight 24-bit codec channels matched in both A/B
runs. The indirect pitch-conversion callbacks still had zero measured
I-cache misses. In the follow-up with the Seq128 store initialized, the new
lock list took USB MIDI track 12 from 45.02% to 41.82% modeled MAIN. See
[the other USB modes](../mods/icache-lock-st/README.md#full-bank-profiles-021).
