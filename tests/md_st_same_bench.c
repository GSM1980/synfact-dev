/* SPDX-License-Identifier: GPL-2.0-or-later
 * md_st_same_bench.c - one track of the MD machine played through a random score,
 * for tests/test_md_st_same.py: the hash of its output, block by block, in two
 * versions of mods/md-st must be equal.
 */
#include MD_SAME_TRACK      /* that version's md_st_track_bench.c, which includes its md.c */

static unsigned same_seed;
static unsigned same_random(void) { same_seed = same_seed * 1664525u + 1013904223u; return same_seed >> 8; }
static unsigned short same_knob(void)
{
    const unsigned r = same_random();
    /* the ends and the middle more often than their share: limits and special cases */
    switch (r & 7u) {case 0: return 0; case 1: return 127u << 8; case 2: return 64u << 8; default: return (unsigned short)(((r >> 3) % 128u) << 8);}
}
unsigned same_first;        /* the first block whose hash differs from same_want */
unsigned same_want[4096];
/* n blocks of voice type: a note every 1 to 64 blocks, knobs turned between them and under them */
unsigned same_run(unsigned type, unsigned seed, unsigned n)
{
    static const unsigned char slots[8] = {0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x1a, 0x19};
    unsigned h = 0x811c9dc5u, b, i, next = 0;
    same_seed = seed; bench_type = type;
    for (b = 0; b < n; ++b) {
        if (b == next) {
            for (i = 0; i < 8; ++i) if (!b || same_random() & 1u) bench_params[slots[i]] = same_knob();
            bench_trigger = 1; next = b + 1u + (same_random() & (same_random() & 1u ? 63u : 15u));
        } else if (!(same_random() & 15u)) bench_params[slots[same_random() & 7u]] = same_knob();
        bench_track_block();
        for (i = 0; i < 32; ++i) h = (h ^ (unsigned)bench_track_out[i]) * 16777619u;
        same_want[b & 4095u] = h;
    }
    return h;
}
unsigned same_hash(unsigned b) { return same_want[b & 4095u]; }
/* not silent: how many of the last block's samples are not 0 */
unsigned same_live(void) { unsigned i, k = 0; for (i = 0; i < 32; ++i) k += bench_track_out[i] != 0; return k; }
