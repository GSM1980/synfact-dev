# USB SRAM probe (diagnostic)

Shows which parts of MAIN's SRAM change while the unit runs, to learn which
areas each USB mode (SETTINGS > SYSTEM > USB CONFIG: OVERBRIDGE, USB MIDI,
USB AUDIO/MIDI) really uses. It is not a mod to keep in a bank.

It only **reads** SRAM. From the first UI tick it keeps a copy of all 64 KB
in DDR and, 4 KB per tick, marks each 64-byte cell that changed between two
looks and each that ever held a nonzero word. It writes no SRAM, patches no
native code, saves nothing and does no device IO. The USB controller fills
its queues and buffers by DMA; a cell it rewrote with a different value
between two looks shows as changed.

What the stock MAIN code says about these areas (static reading, OS 1.42):

| Area | Use |
|---|---|
| `0x80000800` | the controller's endpoint queue heads (`ENDPTLISTADDR`), 64 bytes each |
| `0x80008000..0x8000c100` | cleared at USB start; pools of 64-byte entries used by two endpoint drivers that exclude each other |
| `0x8000c100..0x8000c300` | eight more 64-byte entries |

## The map

SETTINGS > **USB SRAM MAP** opens it.

- Page 1: all 64 KB. A cell is 256 bytes, a row 8 KB; `0x80000000` is the
  top row. The header counts the changed cells.
- Page 2: the USB areas. A cell is 64 bytes, a row 2 KB: four rows from
  `0x80000000`, then nine from `0x80008000`. The header gives the changed
  cells of each block.
- A filled square changed, a hollow one held data but never changed, an
  empty one stayed zero.
- UP/DOWN or PAGE switch pages, YES starts over (the next full pass only
  records), NO closes. PASS counts the full passes.

## Test

`tests/test_st_usb_sram_probe.py --cc <m68k gcc>` compiles the module and
runs it in Unicorn with a fake SRAM: it never writes SRAM, it marks the
changed and nonzero cells, and the two pages draw them.

## First results (OS 1.42, 2026-12-10)

One device, a fresh boot in each mode, the map read once without a cable
and once after a minute of use with a computer (MIDI both ways; DAW audio
both ways for USB AUDIO/MIDI; the Overbridge plugin with every track on).
Changed 64-byte cells in `0x80008000..0x8000c800`:

| Mode | No cable | Connected | Written by USB |
|---|---:|---:|---|
| USB MIDI | 20 | 20 | nothing in `0x80008000..0x8000c2ff` |
| USB AUDIO/MIDI | 20 | 112 | `0x80008000..0x800096ff` |
| OVERBRIDGE | 20 | 232 | `0x80008000..0x8000afff` whole, `0x8000b000..0x8000bfff` one cell in four |

The 20 cells always changed are `0x8000c300..0x8000c7ff`, stock data in
every mode. USB AUDIO/MIDI also writes `0x8000e200..0x8000e9ff`, zero in
the other modes. Not yet tested: large SysEx transfers, and changing the
mode without a restart.

## Where the lender hooks (static reading, OS 1.42)

Core 2.15.0 uses this: see *USB SRAM lender* in
[the core's README](../../mods/core-st/README.md).


- The USB driver table is at `0x4029a808 + 40·n`; `0x405d44a4` holds the
  current `n`, `0x405d44a0` its entry (`start`, `stop`, descriptors...).
  SETTINGS > USB CONFIG calls `0x40006f02(n)` at once, without a restart:
  USB MIDI is driver 2, OVERBRIDGE 6, USB AUDIO/MIDI 5. Changing it stops
  the old driver; the new one starts at the host's SET_CONFIGURATION.
- `start` runs only from the control-request handler inside the USB
  interrupt (vector `0x40000218`, level 4). The audio block interrupt is
  level 5 (`0x400002fc`), so it is never running when `start` runs, but
  it can interrupt `start`.
- `0x80008000..0x8000c2ff` is zero in the boot image (copied from
  `0x40341330`). Only the OVERBRIDGE and AUDIO/MIDI drivers address it
  (`0x40002fc0..0x400040b4`), and both `start`s clear `0x80008000..0x8000c0ff`
  first: `jsr 0x4000398c` at `0x40003960` (OVERBRIDGE) and
  `jsr 0x400039a0` at `0x40004434` (AUDIO/MIDI). The USB MIDI driver writes
  only its queue heads at `0x80000880..0x800008f4`.
- So code that runs only inside the audio interrupt could borrow
  `0x80008000..0x8000c0ff` while the driver is not 5 or 6, if those two
  `jsr`s first switch it back to its DDR copy.
