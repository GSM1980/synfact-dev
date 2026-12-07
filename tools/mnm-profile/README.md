# SY MnM eight-track AUDIO profile (analog-emu)

The harness behind SY MnM 0.9.0's measurements ([WORK-0.9.md](../../mods/digimono-st/WORK-0.9.md)).
It plays a pattern on the whole firmware (core SYX plus a bank) in analog-emu
with eight tracks set to SY MnM, MD KIT or FM DTONE, traces every AUDIO block
and replays it through the cache model of `tools/stock-profile`. Emulator
counts and modelled misses choose and compare variants; the AUDIO percentage
and audible underruns are the unit's to confirm. No device access.

## Build

1. analog-emu at `4177ad4` with
   [analog-emu-audio-trace.patch](../stock-profile/analog-emu-audio-trace.patch),
   then copy `dtboot-kit.rs` here to its `src/bin/` and build that binary
   (`cargo build --release --bin dtboot-kit`). It is `dtboot` plus
   `DTBOOT_KIT`: rows `MACHINE,TYPE,K1..K8` (70 MD KIT, 71 SY MnM; `65` alone
   for FM DTONE; `255` leaves a track) written into the playing kit and AUDIO's
   two mirrors, and `DTBOOT_DSP_WORDS=ADDR:COUNT:STRIDE` to print AUDIO words
   at the end.
2. A card per bank: `make_card.py BANK.smz4 CARD.img` on a formatted card,
   then boot the core with it for 4300M instructions and `--save` a snapshot
   (`DTEMU_ST142_MODIFIED=1` for a development SYX).

## Run

```sh
export DTBOOT_KIT_EXE=.../dtboot-kit.exe MNM_CORE=.../Syntakt_OS1.42_..._Core2.10.1_....syx
python tools/mnm-profile/mnm.py VARIANT par8 heavy --modes default,max,varied --dense [--notes] [--idle]
```

`VARIANT` names `out/lab/VARIANT-boot.snap` and the bank's
`out/VARIANT/synfact-VARIANT.work/audio.elf`. Each run presses PLAY on factory
pattern A01 with trigs on every second step (`--dense`: every step), note
locks on every step (`--notes`) or STOP before the trace (`--idle`), and writes
`out/lab/res/VARIANT/*.json` (per-block instruction words, I/D misses and
writebacks, channel peaks, PCM hashes) and the 8-channel DSP WAV. Modes:
`default` the TYPE's starting patch, `max` every voice and modulation path on,
`varied` per-track pseudo-random controls. `switch`/`switch1` change the TYPE
of all eight tracks, or of one, while the pattern plays (a mid-run snapshot,
then the new rows). The report's model is instruction words + 30 x (I + D
misses) + 15 x writebacks; the hardware-validated eight-EFM MD kit (V32-A)
scores mean 167.7k, peak 178.6k on it with dense trigs.

`attrib.py TRACE ELF` splits misses and instruction words by symbol (keep the
trace with `--keep`), `hot.py TRACE ELF SYMBOL` by line inside one,
`pcmdiff.py`/`bands.py A.wav B.wav` compare two captures per channel (identity,
level, error and bands; pure Python).
