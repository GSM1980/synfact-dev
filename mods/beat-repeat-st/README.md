# Beat Repeat USB 0.1.1

0.1.1 fixes the UI tick's argument: TICK receives the view controller, while
KEY receives the app that owns it at +40h. Treating a controller as an app
cancelled a held repeat at the first compose tick. The linked test now calls
the resident core's tick bridge and holds through 36 compose ticks / 1,800
audio blocks, checking repeated PCM across wraps. The previous 0.1 bank must
fail that regression. Audio kernels/core contract are unchanged; with core 1.9
already installed, only the bank needs replacing.

Momentary stereo beat repeat on **USB MAIN**, for Syntakt OS 1.41 and core 1.9.
The physical jacks retain their native routing. USB individual tracks retain
their native audio. Select MAIN as the computer's input.

| Hold TRACK and press | Window | At 120 BPM |
|---|---|---:|
| TRIG 13 | quarter note | 500 ms |
| TRIG 14 | eighth note | 250 ms |
| TRIG 15 | sixteenth note | 125 ms |
| TRIG 16 | thirty-second note | 62.5 ms |

Release TRACK or the last repeat trig to return to live USB MAIN. Several held
trigs use the last pressed; releasing it returns to the previous held window.
Switching windows restarts at their beginning, using the same capture endpoint.
A new gesture captures new audio. Tempo is latched at the first press. The
sequencer and synthesis keep running. Lengths are sample-accurate.

The gesture is accepted on the main screen, including its parameter pages,
with FUNC up. Entering another screen or losing TRACK ends the repeat. Releases
whose presses were consumed remain consumed, including after TRACK-up. An
already-held trig does not start a repeat merely because TRACK is pressed.

## Implementation

The reusable core event `ST_EV_USB_MAIN` (15) runs at `4008fb74`: the native
mix at `8000ded0` has passed the main/ADC + DIRECT combination and gain, before
its 32 stereo PCM32 frames are scattered to USB main. Capture inherits the
OS's mix without the Recorder's preceding-block PRE/POST reconstruction. No
analog gate or DAC is changed. The bank installs no private firmware patch.

Two native-heap buffers use **2 MiB total**. History holds 131,072 stereo frames
(2.731 seconds). The largest window is one quarter at 30 BPM, 96,000 frames.
The first UI tick allocates outside IRQ exclusion, without clearing PCM.
Startup windows are bounded by recorded history. Allocation failure disables
this effect without rejecting the other modules; debugger `br_status` is 2
(0 waiting, 1 capturing). A short saved-SR exclusion publishes two command words.
Generation bits distinguish gestures even when release/repress occurs between IRQs.

Dry USB MAIN is captured continuously, including while repeating. A snapshot is
evacuated oldest-first, at most 32 frames per callback. Playback reads the saved
prefix or still-valid history. The writer cannot overtake evacuation. No trigger
copies a whole window. Repeated output never feeds history. Only the IRQ owns
PCM positions; no allocation, IO, floating point or tempo division occurs there.

Capture-only has an assembly entry bypassing the C worker. Its fixed block copy
uses eight paired MOVEMs. Playback/evacuation reuse this copy when spans permit;
partial spans never overread. There is no per-sample history modulo or analysis.

Entry, release, size changes and seams ramp from the last output frame to the
new stream over **32 frames (0.667 ms)**, retaining the exact loop period. Only
transitions discard up to seven low PCM32 bits; steady audio/history are exact.
The bounded convex blend uses ordinary 32-bit hardware multiplies and preserves
full-scale bounds, including opposed extremes. No EMAC register/state is touched;
there is no EMAC save/restore cost. Listening on the instrument remains necessary.

## Measurements and tests

Actual engine on analog-emu, SGDK GCC 13.2 and unchanged repository flags:

| Engine entry, 32 frames | Instructions |
|---|---:|
| Capture-only, history full | 46 |
| Capture through the C worker | 66 |
| Stable repeat, snapshot ready | 150 |
| Repeat during snapshot evacuation | 209 |
| Block crossing a loop seam | 900 |
| First block of a new gesture | 969 |
| Release block | 795 |

Counts include entry and kernels, excluding callback/core dispatch and native
mixing. They are **not cycles or physical CPU percentages**. At 1,500 blocks/s,
capture is 69,000 instructions/s and stable replay 225,000. Capture is 30% fewer
instructions than the checked C-worker path. Transition work occurs only on
transition blocks; shorter windows increase seam frequency, not PCM sample rate.

`tools/bench_st_beat_repeat.py` checks a host oracle and actual ColdFire engine
over 2,400 blocks / 76,800 exact stereo frames each: dry history, snapshot,
arbitrary wraps, rapid gestures, size changes, release ownership, generation
wrap, full-scale PCM and null buffers. The target fixture checks every partial
copy length 0..32, canaries, callee registers and physical EMAC state. A suppressed
capture negative control must fail. A separate build uses production capacity.

`tests/test_st_usb_main_emu.py` runs the real linked hook/native scatter for
120 cases with zero/one/two callbacks: live registers, stack, callback order,
MAIN audio and untouched other USB slots/physical direct bus. It then executes
the real bank init/tick/input/audio code, with heap/held-key boundaries:
allocation failure, publication, capture/repeat/release and modal cancellation.

## Building and first instrument test

Follow `docs/SETUP.md` and `docs/SYNTAKT-BUILD.md`. Build core 1.9 and its complete
bank, **both contract `53594604`**. Older contract-03 banks are not substitutes;
earlier cores also refuse event 15. This first module is opt-in through the
bank command; publishing a website catalog is a separate step.

After the ordinary imports, add `--module mods/beat-repeat-st` after the chorus
and before Modulation Skip. The complete command is in SYNTAKT-BUILD.md.

```sh
python tools/bench_st_beat_repeat.py --cc "$LLVM_MINGW_BIN/x86_64-w64-mingw32-clang.exe" \
  --out out/beat-repeat-bench
python tests/test_st_usb_main_emu.py out/beat-repeat
```

Installation is performed by the user. Test a rhythmic USB MAIN signal with
each chord, rapid changes and release in either order; include analog tracks,
analog FX and delay/reverb in the USB mix. Compare CPU M with/without the module
using the same project/meter settings. No physical CPU percentage, complete
boot, cache/codec/DMA timing or listening result is claimed by offline tests.

Delivery validation: core SYX re-read/verified, protected sections unchanged,
complete 12-module bank and parser/lint pass; 87 common checks pass. Four optional
comparisons were not run: original Synfact FM reference, previous AUDIO image,
previous native-service/mixer performance, and previous LFO3 event differential.
The standalone engine/physical-EMAC and linked USB/module tests pass. TypeScript:
62 pass, one independent desktop-reference comparison skipped. No instrument
access or installation was performed.
