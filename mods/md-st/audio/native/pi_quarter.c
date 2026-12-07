/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pi_quarter.h"
#if defined(__GNUC__) && (defined(__mcoldfire__) || defined(__mcfv4__))
#pragma GCC optimize ("O2", "no-peel-loops", "no-unroll-loops", "no-tree-loop-distribute-patterns")
#endif

/* Both operands are signed 26-bit words. Shifting each by six gives the
 * product at the needed precision after the EMAC read and a right shift.
 * Preserve the old helper's signed 25-bit result even at wider products. */
static inline int32_t md_quarter_mul(int32_t x, int32_t y)
{
#ifdef MD_EMAC
    const int32_t product = md_ar1s(MD_EY(x), MD_EY(y)) >> 4;
    return (int32_t)((uint32_t)product << 7) >> 7;
#else
    return md_mul_shift_c(x, y, 23);
#endif
}

void md_pi_quarter_prepare(const uint32_t *y, unsigned skip, int32_t coefficients[8][3])
{
    for (unsigned mode = 0; mode < 8; ++mode) {
        if ((skip >> mode) & 1u) continue;
        const unsigned at = 0x64 + mode * 4;
        const int32_t b = md_s(y[at]), c1 = md_s(y[at+1]), g = md_s(y[at+2]);
        const int32_t b2 = -md_mul_shift_exact(b,b,23);
        const int32_t c2 = 2*c1 + md_mul_shift_exact(c1,c1,23) + 2*b;
        const int32_t g2 = 2*(g + md_mul_shift_exact(g,c1,23));
        const int32_t bp = -md_mul_shift_exact(b2,b2,23);
        const int32_t cp = 2*c2 + md_quarter_mul(c2,c2) + 2*b2;
        int32_t gp = c2 >= -0x800000 ? 2*(g2 + md_quarter_mul(g2,c2)) : 0;
        if (gp > 0x1ffffff) gp = 0x1ffffff;
        if (gp < -0x2000000) gp = -0x2000000;
        coefficients[mode][0] = MD_EY(bp);
        coefficients[mode][1] = MD_EY(cp);
        coefficients[mode][2] = MD_EY(gp);
    }
}

void md_pi_quarter_modes(uint32_t history[8][3], unsigned skip, const int32_t coefficients[8][3],
                         const int32_t in[8], int32_t bus[8])
{
    for (unsigned mode = 0; mode < 8; ++mode) {
        if ((skip >> mode) & 1u) continue;
        const int32_t y0 = coefficients[mode][0], y1 = coefficients[mode][1], y2 = coefficients[mode][2];
        int32_t a = (int32_t)((uint32_t)md_s(history[mode][0]) << 6) | (int32_t)((history[mode][1] & 0xffffffu) >> 18);
        int32_t previous = MD_EX(md_s(history[mode][2]));
        for (unsigned i = 0; i < 8; i += 2) {
            const int32_t first = md_q6_double_twice(a) & (int32_t)0xffffff00u;
            a += md_ar3s(previous, y0, first, y1, y2, in[i]);
            bus[i] = md_sat(bus[i] + (a >> 6));
            previous = md_q6_double_twice(a) & (int32_t)0xffffff00u;
            a += md_ar3s(first, y0, previous, y1, y2, in[i+1]) + 1;
            bus[i+1] = md_sat(bus[i+1] + (a >> 6));
        }
        history[mode][0] = md_w24(md_sat(a >> 6));
        history[mode][1] = (((uint32_t)a & 63u) << 18) | 0x20000u;
        history[mode][2] = md_w24(previous >> 8);
    }
}
