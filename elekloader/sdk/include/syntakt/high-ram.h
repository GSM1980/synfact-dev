/* SPDX-License-Identifier: GPL-2.0-or-later
 * MAIN DDR that the stock sample blob used to fill, and which module owns
 * each window. Stock OS 1.42 built all 64 stock samples into one aggregate at
 * 4584f2c5 (uncached alias 4d84f2c5) before sending it to AUDIO. Core 2.0.1
 * streams those samples instead (docs/STOCK-SAMPLE-CORE-OVERLAP.md): it
 * replaces the only call of the native builder (4008287a) and the sender's
 * two blob reads (40082fb6, 40082fce), so no stock MAIN code writes
 * [4584f2c0,4784f2c0) any more. The resident core starts at 46000000 and
 * reserves 128 KiB from core 2.13.0 (devices/syntakt.py).
 *
 * Fixed windows, no allocator: a large buffer from the native heap needs a
 * free, aligned power-of-two block (its buddy allocator rounds 5.76 MB up to
 * 8 MiB, half of its 16 MiB), which a full bank leaves fragmented. Each
 * window belongs to one module; a new owner takes unowned space and adds its
 * window here. Use the cached addresses below, not the 4dxxxxxx alias.
 * DDR is not cleared at boot: contents are undefined until the owner writes.
 * Evidence: static (tools/study_st_main_high_ram.py, tests/test_units.py);
 * the unit has not run a probe that fills the whole area.
 */
#ifndef ELEKLOADER_ST_HIGH_RAM_H
#define ELEKLOADER_ST_HIGH_RAM_H
#define ST_HIGH_RAM 0x4584f2c0u              /* the retired blob's first byte */
#define ST_HIGH_RAM_RECORDER 0x45850000u     /* Recorder's take: 60 s mono or 30 s
                                              * stereo PCM16, 5,760,000 bytes, up to ... */
#define ST_HIGH_RAM_RECORDER_END 0x45dce400u /* ... here. Unowned up to ... */
#define ST_HIGH_RAM_SEQ128 0x45dd0000u       /* 128-step shadow patterns: three
                                              * whole patterns, 3 x 2138Ch B
                                              * (docs/SEQ-128-STEPS-FEASIBILITY.md:
                                              * the playing pattern's second half,
                                              * the swap's middle copy, then the
                                              * pattern clipboard and its undo). */
#define ST_HIGH_RAM_SEQ128_FILE 0x45e40000u  /* the eMMC store's buffers: reads, a
                                              * record packed, the catalog, the
                                              * working table, a file's header
                                              * (40000h on: the last five
                                              * patterns' records), 640 KiB,
                                              * up to ... */
#define ST_HIGH_RAM_SEQ128_FILE_END 0x45ee0000u /* then */
#define ST_HIGH_RAM_SEQ128_MORE 0x45ee0000u  /* 26 more pattern records (B000h,
                                              * see SLOTS), up to ... */
#define ST_HIGH_RAM_CORE 0x46000000u         /* ... the resident core, then */
#define ST_HIGH_RAM_UPPER 0x46020000u        /* end of resident core */
#define ST_HIGH_RAM_PERFFX 0x46020000u       /* 10 MiB stereo PCM history */
#define ST_HIGH_RAM_PERFFX_TAKE 0x46a20000u  /* 10 MiB frozen take */
#define ST_HIGH_RAM_PERFFX_END 0x47420000u   /* then */
#define ST_HIGH_RAM_SEQ128_SLOTS 0x47420000u /* steps 65..128 of every pattern, a
                                              * record of B000h B for each of the
                                              * first 97 (all 13 tracks, 158
                                              * lanes in each half), up to ... */
#define ST_HIGH_RAM_END 0x4784f2c0u          /* ... the retired blob's end */
#endif
