/* SPDX-License-Identifier: GPL-2.0-or-later
 * Host driver for SY ACID's engine (mods/acid-st/engine.c), used by
 * tests/test_acid_st.py. Reads one block's controls per line on stdin:
 *   pitch8 wave cutoff reso envmod decay accent slide_time drive level trig accented slide dist tone
 * and writes the block's 32 Q30 samples as little-endian int32 on stdout.
 * Also checks the engine's own bound (|x| < 2^30) and exits 2 if it fails.
 */
#include <stdio.h>
#include "engine.h"

int main(void)
{
    struct acid_voice v;
    struct acid_in in;
    acid_s32 acc[ACID_BLOCK];
    int p, w, c, r, e, d, a, s, dr, l, t, ac, sl, di, to;
    unsigned i;
    acid_init(&v);
    while (scanf("%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d", &p, &w, &c, &r, &e, &d, &a, &s, &dr, &l, &t, &ac, &sl, &di, &to) == 15) {
        in.pitch = p; in.wave = (acid_u32)w; in.cutoff = (acid_u32)c; in.reso = (acid_u32)r;
        in.envmod = (acid_u32)e; in.decay = (acid_u32)d; in.accent = (acid_u32)a;
        in.slide_time = (acid_u32)s; in.drive = (acid_u32)dr; in.level = (acid_u32)l;
        in.trig = (acid_u32)t; in.accented = (acid_u32)ac; in.slide = (acid_u32)sl;
        in.dist = (acid_u32)di; in.tone = (acid_u32)to;
        for (i = 0; i < ACID_BLOCK; i++)
            acc[i] = 0;
        acid_block(&v, &in, acc);
        for (i = 0; i < ACID_BLOCK; i++) {
            if (acc[i] >= (1 << 30) || acc[i] <= -(1 << 30))
                return 2;
        }
        fwrite(acc, sizeof acc[0], ACID_BLOCK, stdout);
    }
    return 0;
}
