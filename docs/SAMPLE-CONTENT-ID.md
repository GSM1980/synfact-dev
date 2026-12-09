# Pool samples named by content (core 2.14)

Status: implemented in core 2.14.0; the specification is
[SAMPLE-POOL.md, "Version 2"](../mods/core-st/SAMPLE-POOL.md#project-record).
This page keeps the reasons and the choices.

## The problem

A project's POOL record held 128 u16 references; a library sample was
`8000 | id`. The id is the HZFS catalogue's file counter (`next id`,
catalogue `+1c`), which only grows.

1. **Delete and upload again.** The same sample got a new id. The project still
   named the old one: the slot showed MISSING for good (core 2.10.1 kept the
   reference and retried, but the old id never came back).
2. **Factory erase, then uploads.** An empty catalogue starts again at id 1
   (`hzfs.c`, `core_hzfs_ensure`; `long_samples.py`). An old project that named
   `8000|5` loaded whatever new sample took id 5: the wrong sound, with no
   message.

## Choices

- **The key is the body CRC32 the catalogue already keeps** for every file
  (SAMP header + PCM), checked at every load. HZFS, its migration, the SDK, the
  Recorder and the site do not change. The header holds 16 bytes of the name,
  so the same audio under another name is another key. Matching the audio
  alone would need a PCM hash in each entry: a catalogue version 3 with an
  explicit migration. Not needed for uploading the same file again.
- **The space comes from stock 1..64.** Every pool a current core creates has
  stock 1..64 there (Sample Manager adds only to 65..128 and protects 1..64), so
  version 2 does not store them and spends the 256 bytes on 64 u32 keys. The
  record keeps its 272 bytes at `f0`; the native project does not change.
- **Modules keep u16 codes** (host API 11 is unchanged). The core binds each
  key to a file id when it has the library open (boot and every sync that names
  a file), and a key without a file reads as `CORE_POOL_MISSING`.
- **A position keeps its file** while that file still has the key, so two
  identical files in different folders do not swap; otherwise the first file
  with the key. Identical bodies are the same sample.
- **Version 1 stays readable**, and is written whenever version 2 cannot say
  everything (stock in 65..128, a remapped 1..64, an unreadable library when a
  new file is assigned, a body CRC of 0). One whose 1..64 are stock and whose
  every file the library holds becomes version 2 when the core opens the
  library; the user saves the project to keep it.

## Limits

- Same name and same conversion are needed to match. A 48 kHz 16-bit WAV
  converts the same everywhere; resampling may differ between tools.
- A version 1 project that already names the wrong sample after an erase
  cannot be told apart: it is converted with that sample.
- An older core sees a version 2 record as absent (stock 1..64, 65..128
  empty) and writes that at its next save.
- A different file with the same CRC32 would be taken for a missing one:
  about n / 2^32 for n files.
- File id `7fff` is the MISSING code and is never assigned to a position.

## Cost and checks

1,664 bytes of the resident MAIN reserve (65,320 free on 2.13.0, 63,656 on
2.14.0). AUDIO is unchanged. `tests/test_st_pool.c` covers the cases
([TESTS.md](TESTS.md)). Device test: delete a sample a saved project uses,
upload it again with the same name, load the project.
