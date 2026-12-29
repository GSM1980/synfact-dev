# Mix fast (`mix-fast-st`) 0.2

Redirects the three stock MAIN mix kernels (8-, 9- and 10-track) to versions
that skip the per-frame gain-ramp additions and the gain store-back when every
ramp increment is zero, which is the normal steady state. It changes no sound:
when the gains are ramping, or for any input it cannot prove stable, it runs
the stock kernel. No UI, no pages, no settings.

Like the modulation skip, it ships in **every** bank and is not an optional
choice: `"always": true` in `js/config/syntakt-normal.json`. It is a MAIN CPU
optimization, not a feature, so it is not offered as a module on the website.

## Why

The stock mixer (`4008f242`) calls these kernels once or more per audio block.
Each one, for 32 frames, accumulates N tracks' samples times N gains with EMAC,
and after each frame adds a per-track ramp increment to every gain, then stores
the gains back. When no gain is ramping, those increments are zero: the adds and
the store-back do nothing. The three kernels are about 14 % of MAIN at the stock
reference ([docs/STOCK-MAIN-CPU-PROFILE.md](../../docs/STOCK-MAIN-CPU-PROFILE.md)).

Instructions per call, stock vs fast path (emulator, exact):

| kernel | tracks | stock | fast | 
|---|---|---:|---:|
| `4008ef8c` | 10 | 812 | 469 |
| `4008f024` | 9 | 750 | 422 |
| `4008f0b6` | 8 | 686 | 437 |

On the stock reference pattern the mixer calls the 8-track kernel for the two
main buses and the 9/10-track kernels for the FX buses, several times a block.
The modelled saving is roughly 1–1.5 points of MAIN; the device decides. When a
track's level or pan is moving (a ramp), that kernel runs stock for that block.

## Silent buses (0.2)

Some of these calls mix a bus that nothing feeds in the current project:
every gain is zero, so every product is zero and the output is silence. In the
emulator's reference project 4 of the 14 bus calls per block are like that
(the 10-track bus at `8000dad0`/`dad4`, which no track is routed to there, and
the 8-track delay send of the `80003950` source group, whose send levels are all
zero). Which buses are silent depends on the project's routing and send levels.

From 0.2, after the increment test, each kernel tests the gains two at a
time, stopping at the first pair that is not zero. When all are zero it writes
the 32 output frames directly (`mixfast_zero`, shared by the three kernels,
48 bytes: three cache lines) instead of reading 8–10 tracks and running
256–320 MSACs. The result is the stock one: frame 0 is ACC0 read out as the
stock kernel reads it (zero in practice), the other frames are zero, MACSR's
flags are those the stock's last MSAC leaves (zero result), and d0/d1/a0/a1
hold zero, as in the stock loop.

Cost and gain, emulator with the cache model (same binary, the gain test
bypassed by a patched branch for the reference): a silent call runs about
120 instructions instead of about 440–470. In the reference project that is
−1,299 instructions and +8 I-cache misses per block (the zero path's three
lines, missed once per group of silent calls, and the 10-track kernel's gain
test), **−793 cycles per block, about 0.5 points of MAIN**. A bus in use pays
the first pair test, three more instructions than 0.1; in a project where no
bus is silent that is an estimated 50–120 cycles per block (0.03–0.07
points). The gain therefore depends on the project; the sound never does.

On the unit (2026-12-07, owner's pattern, same core, 0.1 bank against 0.2
bank): MAIN about 1 point lower on average with 0.2, no audible difference.

## How

`kernels.s` holds `mixfast_k8/k9/k10`. Each is `f(out, in, gains, increments)`.
The entry ORs the 8/9/10 increment words; if any is non-zero it rebuilds the
stock prologue and jumps into the stock kernel body (`4008f0be`, `4008f02c`,
`4008ef92`), so ramps and EMAC saturation are the stock code exactly. Otherwise
it runs the same MSAC sequence, in the same order and with the same operand
encodings as stock (checked byte-for-byte), without the increment adds or the
store-back, and returns the stock result.

`main.c` patches the three kernel entries at init with a `jmp` to the fast
versions (entry word written last, one cache invalidate), after verifying the
stock bytes it is about to overwrite. A mismatch leaves every kernel stock. It
is an init-only module (no tick, no events); the patch is permanent for the
boot, like LFO3's and Chorus's site patches.

## Validation

`tools/stock-profile`'s exact differential (analog-emu, `XDIFF`) ran each kernel
against the stock kernel from live mixer state during playback: 400 real calls
each, 0 differences, comparing all registers, the four EMAC accumulators,
MACSR, all of SRAM and DDR and the I/O. A fuzz pass of 600 cases each, with
extreme gains and samples (the Q31 limits) and both zero and non-zero ramp
increments, also found 0 differences, exercising saturation and the stock
tail-jump. The per-kernel instruction counts above come from the same runs.

A broader scan confirmed it: during 50 M instructions of playback the three
kernels were called 212,625 times in all, every call byte-exact against stock
(registers, the four accumulators, MACSR, SRAM and I/O).

A full-playback audio comparison in the emulator is **not** a valid end-to-end
check here, and this is worth recording. Redirecting a kernel adds one `jmp`
to its call, and the emulator is bounded by instruction count with idle-skip,
so that single extra instruction per call shifts the instruction/interrupt
interleaving and, after about 0.4 s, nudges a sequencer event and the music
diverges. This is not a computation difference: a **verbatim** copy of each
kernel (identical bytes, identical instruction count) relocated and redirected
the same way diverges at the same point, while rewriting a kernel's entry in
place with its own bytes (no extra instruction) leaves the audio bit-identical.
On hardware the engine runs at a fixed sample rate, so one extra `jmp` per
audio block changes neither event timing nor the rendered audio; it only costs
cycles. Correctness rests on the per-call exactness above and the verified
patch bytes. The CPU saving is recorded from a unit for 0.1 against 0.2 only
(Silent buses (0.2), above). The bank without this module against the bank with
it (Measuring it on the unit, below) has no recorded result, so the 1-1.5 points
of MAIN stated for the 0.1 kernels are the emulator's model.

For 0.2 the same differential ran on each kernel during playback of the
reference project, with every call compared (the silent and the live buses of
each kernel): 600 calls each, 0 differences, and 1,200 each for the first
version of the zero path, also 0. The instruction averages it reports (10
tracks: 812 stock, 298.5 here, two calls of four silent; 8 tracks: 686 and
360.5) match the figures above.

## Measuring it on the unit

Same core, same pattern, tempo and System Info page, restart between:

1. the bank without this module: CPU M reading;
2. the same bank with `--module mods/mix-fast-st` before
   `mods/modulation-skip-st`: CPU M after a few seconds.

No result of this comparison is recorded. The only unit measurement recorded
is 0.1 against 0.2 (2026-12-07, Silent buses (0.2), above).

Move a track's level or pan to confirm the sound is unchanged while a ramp runs
(the kernel falls back to stock during the ramp). Listen for clicks: there
should be none, as the computation is identical.

For 0.2, compare a bank with 0.1 against the same bank with 0.2. To hear the
silent-bus path at work, raise a send (delay or reverb) or change a track's
routing from zero while the pattern plays: the bus must come in at once and
without a click (its gains ramp, so that block runs the stock kernel, and the
next blocks the live path).
