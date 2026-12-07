/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pi_drum_modes.h"
#include "../voices/md-native.h"

#if defined(__GNUC__) && defined(__m68k__) && !defined(__clang__)
#pragma GCC optimize ("O2", "no-peel-loops", "no-unroll-loops", "no-tree-loop-distribute-patterns")
#endif

/* PI-SD and PI-RS use the same five modes and the same output interpolation. */
void md_pi_drum_modes(uint32_t history[8][3], const int32_t coefficients[8][3],
                      uint32_t *previous, uint32_t block[32],
                      const int32_t drive[8], int32_t bus[8])
{
    int32_t in[8], last;
    unsigned mode, i;
    for (i = 0; i < 8; ++i) in[i] = MD_EY(drive[i]);
    for (mode = 0; mode < 8; ++mode) {
        if ((0xd0u >> mode) & 1u) continue;
        const int32_t *coeff = coefficients[mode];
        const int32_t c0 = coeff[0], c1 = coeff[1], c2 = coeff[2];
        int32_t st = (int32_t)((uint32_t)md_s(history[mode][0]) << 6) | (int32_t)((history[mode][1] & 0xffffffu) >> 18);
        int32_t prev = MD_EX(md_s(history[mode][2]));
        for (i = 0; i < 8; i += 2) {
            const int32_t first = (md_q6_double_twice(st) & (int32_t)0xffffff00u);
            st += md_ar3s(prev, c0, first, c1, c2, in[i]);
            bus[i] = bus[i] + (st >> 6);
            prev = (md_q6_double_twice(st) & (int32_t)0xffffff00u);
            st += md_ar3s(first, c0, prev, c1, c2, in[i + 1]) + 1;
            bus[i + 1] = bus[i + 1] + (st >> 6);
        }
        history[mode][0] = (uint32_t)md_q6_double_twice(st) >> 8;
        history[mode][1] = (((uint32_t)st & 63u) << 18) | 0x20000u;
        history[mode][2] = md_w24(prev >> 8);
    }
    last = md_s(*previous);
    for (i = 0; i < 8; ++i) {
        const int32_t v = md_sat(bus[i]);
        const int32_t d = v - last;
        #if !defined(MD_ST_TARGET) || defined(MD_ST_NO_NATIVE)
        const int32_t edge = (d >> 3) * 2;
#endif
#if !defined(MD_ST_TARGET) || defined(MD_ST_NO_NATIVE)
        block[4*i] = (uint32_t)(md_sat(last + (d>>2) + edge));
#endif
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
        block[4*i+1] = (uint32_t)(last + (d >> 2) + (d >> 4));
#else
        block[4*i+1] = (uint32_t)(md_sat(((last+v)>>1) - edge));
#endif
#if !defined(MD_ST_TARGET) || defined(MD_ST_NO_NATIVE)
        block[4*i+2] = (uint32_t)(md_sat(v - ((d+3)>>2) - edge));
#endif
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
        block[4*i+3] = (uint32_t)md_sat(v + (d >> 3));
#else
        block[4*i+3] = (uint32_t)(md_sat(v + edge));
#endif
        last = v;
    }
    *previous = md_w24(last);
}
