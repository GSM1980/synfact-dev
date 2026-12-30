# ACID GEN (Syntakt)

Version **0.2.0**, a module in the SMZ4 bank. Built and tested against
**core 2.19.0**. Status: **in development**, not yet tried on a unit.

An acid line generator for any machine on tracks 1 to 8. It is the last page
of the TRIG menu, after ARP's pages (and POLY's), on every audio track; MIDI
tracks do not get it. Press **TRIG** to step through the pages as usual.

## The page

| Control | Range | What it does |
|---|---|---|
| DENS | 0..127 | how many steps get a trig (the beat and the offbeat 8th more often than the 16ths between) |
| ACCP | 0..127 | the chance of an accent on a trig |
| SLDP | 0..127 | the chance that a trig slides in from the trig before it (SY ACID only; `--` elsewhere) |
| RNGE | 0..24 semitones | how far the notes reach above the root (from an octave on, also a fourth below) |
| OCTP | 0..127 | the chance of an octave jump, mostly up |
| MUT | 0..127 | how much MUTATE changes, and how much later bars of a long track vary |

Encoders A to F edit them; LEV stays the track's level. Each track has its
own settings while the unit is on. Since 0.2.0 the last set you turned is
also kept on the unit, as one set shared by all projects (core preferences,
key 5, written once when you leave the page, with host API 20 or later;
Microtune keeps its A4 in the same key: with both installed, saving one
resets the other to its default at the next start), and
every track starts from it at power-on. Older cores start from the defaults.

Press **YES** to open the menu, **UP/DOWN** to choose, **YES** to apply,
**NO** to leave. **TRIG + YES** makes a new line at once.

- **GENERATE NEW LINE**: a new line over the active track's length (up to 64
  steps). It circles the root, with the fifth and octave next, and favours
  repeats, which keeps it hypnotic. On a track longer than 16 steps (and a
  multiple of 16), a 16-step cell repeats, varied by MUT.
- **MUTATE LINE**: changes some steps of the line that is there (a note
  moves one or two scale steps or an octave, a trig comes or goes, an accent
  or a slide is re-rolled), as much as MUT says. Your own edits count.
- **UNDO LAST**: puts back what the last GENERATE or MUTATE replaced. Since
  0.2.0 it does so only while the track still holds the very line the
  generator wrote: after an edit, another pattern or another project it says
  PATTERN CHANGED, NO UNDO and writes nothing.

The menu does not open while trigs are held or while recording. FUNC with any
key stays native (FUNC + YES still saves the pattern).

## What it writes

Notes follow the pattern's **keyboard scale and root** when one is set (as
ARP reads them); with no scale, a natural minor on the track's NOTE. The
root sits nearest to the track's NOTE, so set NOTE for the octave. Each line
is written as trigs and the trig NOTE, and:

- on **SY ACID**, accents and slides as ACNT/SLDE p-locks (on as a lock;
  off as no lock);
- on **any other machine**, an accent as trig velocity 127 and the other
  trigs at the track's velocity; no slides.

What it leaves alone and what to know:

- steps past the track length, and steps with a trigless lock;
- the other p-locks of a trig that stays; a trig that the generator removes
  loses its p-locks, as a trig cleared by hand does, and UNDO brings back its
  trig, NOTE, velocity, ACNT, SLDE and the trig's flags (800h..4000h) but not
  those other locks: the OS gives no way to list a step's locks. For a
  complete way back, save the pattern first (FUNC + YES) and reload it
  (FUNC + NO);
- every write is read back; if the OS refuses one (a full lock pool, for
  example), every step written so far is put back and the screen says
  COULD NOT APPLY.

The generator's behaviour (density, accent and slide chances, a mutation that
keeps most of the line) was inspired by Iftah's "Sting" Max for Live device.
The code is written from scratch: no code, table or data of Sting's is used.

## How it is built

- `gen.c`, `gen.h`: the generator, in portable integer C with no firmware
  calls (tested on the host).
- `main.c`: the page. It adds itself to the TRIG view through the shared
  `syntakt/trig-pages.h` (`ST_TRIG_GEN`): its init sets the bank-wide
  `st_trig_gen_bank`, and from then on every audio track's vector ends with
  its page, after POLY's and ARP's, so their page counts read as before. It
  writes through the OS's own track model setters (trig on and off
  `40029f32(t,s,1/0)`, the trig's flags `40029db4` for UNDO, NOTE `4002817a`, velocity `40028362`) and the TRIG view's
  lock calls (`syntakt/pattern.h`). It needs host API 10 or later.

ARP 1.11.4 steps from its second page to this one on TRIG; LFO3 2.0.1 keeps
its page clipboard off this page.

## Tests

```bash
python tests/test_acid_gen.py --out out/<new folder>
python tests/test_acid_gen_native_emu.py --bank <bank>.smz4 --core <core build folder>
gcc -O2 -Wall -Wextra -m32 -I elekloader/sdk/include tests/test_st_trig_pages.c -o <exe> && <exe>
```

The first builds the generator for the host and checks the scale, the range,
each control, the seed, slides only after trigs, long tracks and MUTATE. The
second runs the bank's page in Unicorn's ColdFire V4e against OS 1.42's own
track model setters, trig reset and lock calls on fixture pattern memory:
where the page goes in the TRIG vector, its layout and drawing, the
encoders, GENERATE, MUTATE and UNDO on SY ACID and two other machines, with
and without a scale, the steps it must leave alone, a refused lock that rolls
back, UNDO refused after the pattern changed, the shared settings (one write
of key 5 once the page is left, read back at start, a bad record ignored),
and where the menu must not open. The third checks the shared TRIG
vector with and without the generator's page.
