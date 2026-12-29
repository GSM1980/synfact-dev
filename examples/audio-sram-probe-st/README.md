# AUDIO SRAM probe (diagnostic)

Measures how fast the AUDIO CPU runs code from its internal SRAM, before any
mod's code is moved there. It is not a mod to keep in a bank. Core 2.19+.

SETTINGS > **AUDIO SRAM TEST** shows the result; NO closes it.

## What is known without it (static reading, OS 1.42)

- The AUDIO bootstrap (section 6) runs at `0x80000000`, in SRAM. It writes
  RAMBAR = `0x80000235` at `0x80000500` and goes on running from SRAM. MAIN's
  does the same with the same value. So code runs from SRAM as the unit is.
- That value has SC set, which keeps supervisor code off the SRAM's own
  port. How such a fetch is served, and what it costs, is not recorded:
  that is the question.

## The page

CPU cycles (two per tick of DTIM1) for 2 KB of code, the shortest of four
runs, less the call. A column is a body, a row where it ran:

| Column | Body |
|---|---|
| REG | registers only |
| MAC | per 16 bytes: two MACs and four loads from SRAM |
| DDR | the same, loads from cached DDR |
| LOOP | the MAC line, 64 bytes looped 32 times |

| Row | From |
|---|---|
| DDR EMPTY | DDR, I-cache just emptied: what a line costs that misses every block |
| DDR CACHED | DDR, from the I-cache |
| SRAM 1ST | SRAM, stock RAMBAR, I-cache just emptied |
| SRAM 2ND | the same again |
| SRAM OPEN | SRAM, RAMBAR `0x80000225` (SC clear), I-cache just emptied |

First line: `OK`, or `FAULT` (an exception; the row shows X), `WRONG` (another
result from SRAM), `NOT RUN` (the zone was not zero at boot). `LIVE` is the
shortest and longest run of 512 bytes, once in every audio block, with SC
clear. `ERRORS` counts wrong results. `ZONE` says `FREE` or the address of the
first part of `0x800040b0..0x800049e0` that something else wrote.

## Results (one unit, OS 1.42, core 2.19.0, 2026-12-23)

| | REG | MAC | DDR | LOOP |
|---|---:|---:|---:|---:|
| DDR EMPTY | 3902 | 3904 | 3910 | 978 |
| DDR CACHED | 1014 | 760 | 760 | 850 |
| SRAM 1ST | 2038 | 2038 | 2038 | 908 |
| SRAM 2ND | 1014 | 760 | 760 | 850 |
| SRAM OPEN | 2038 | 2038 | 2038 | 908 |

- Straight code that misses takes 30.7 cycles per 16-byte line from DDR and
  16 from SRAM. Cached, 6 to 8. A miss costs about 24 cycles from DDR and
  about 9 from SRAM: SRAM saves about 62 % of it, not all.
- SRAM code goes through the I-cache like any other (2ND equals CACHED), so
  it still takes cache lines. A loop gains almost nothing.
- Clearing SC changes nothing: OPEN equals 1ST, and the live run with SC
  clear reaches the cached time (266 cycles for 512 bytes). Leave RAMBAR alone.
- After 1,110,603 blocks (about 12 minutes of playing): no errors, live run
  266 to 606 cycles, and nothing else wrote `0x800040b0..0x800049e0`.

## What it does to the unit

At boot, before audio starts, with interrupts masked and vectors 2 to 15
caught, it times the bodies. Then it leaves SC clear until the next restart
and runs the live part in front of the stock AMP stage (`0x40000abc`). It
stops running code from the zone the moment the zone changes. It writes no
other SRAM, project, sample or setting. If the CPU hung at boot, the core's
safe boot would go back to the previous bank at the next start.

`mods/sram-code-st` puts code in the same zone: do not use both in one bank.

## Test

`tests/test_st_audio_sram_probe.py --cc <m68k gcc>` runs both sides in Unicorn.
It cannot give the times: it has no caches.
