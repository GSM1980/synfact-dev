/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/pi_modal_filter.c - mdkit_pi_<voice>_modal_filter, word for word mdkit's
 * (the same code in every PI voice, mdkit/src/pi/*): the eight resonant modes.
 *
 * The coefficient pointer is a DSP modulo register over three words (wrap step 1,
 * modulus 3, from 0x64 + 4 mode, a multiple of 4), read three times a sample: it
 * comes back to its start each sample, so the three coefficients are fixed words
 * Y0, Y1, Y2. A sample's three MACs into a (x1 Y0, old Y1, Y2 x0, old = a's word
 * before them) are one exact sum (md_acc_mac3); a keeps its A0 from block to
 * block, so it stays an md_acc. b and the workspace keep mdkit's order.
 * Included by the generated voice in place of the function (tools/md_port.py,
 * NATIVE); MD_MODAL names it and MD_MODAL_T is the voice's modal state type.
 */

#if defined(MD_PI_BODY_QUARTER) && defined(MD_AP_STRUCT)
#ifdef MD_EMAC
#include "pi_quarter.h"
static inline void md_quarter_prepare(const MD_MODAL_T *c, int32_t coefficients[8][3])
{
    md_pi_quarter_prepare(c->fraction, MD_PI_SKIP_MODES, coefficients);
}

static inline void md_quarter_modes(MD_MODAL_T *c, const int32_t coefficients[8][3],
                                    const int32_t in[8], int32_t bus[8])
{
    md_pi_quarter_modes(c->history, MD_PI_SKIP_MODES, coefficients, in, bus);
}
#else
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

static __attribute__((noinline)) void md_quarter_prepare(const MD_MODAL_T *c, int32_t coefficients[8][3])
{
    const uint32_t *y = c->fraction;
    for (unsigned mode = 0; mode < 8; ++mode) {
        if ((MD_PI_SKIP_MODES >> mode) & 1u) continue;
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

static __attribute__((noinline)) void md_quarter_modes(MD_MODAL_T *c, const int32_t coefficients[8][3],
                                                       const int32_t in[8], int32_t bus[8])
{
    for (unsigned mode = 0; mode < 8; ++mode) {
        if ((MD_PI_SKIP_MODES >> mode) & 1u) continue;
        const int32_t y0 = coefficients[mode][0], y1 = coefficients[mode][1], y2 = coefficients[mode][2];
        int32_t a = (int32_t)((uint32_t)md_s(c->history[mode][0]) << 6) | (int32_t)((c->history[mode][1] & 0xffffffu) >> 18);
        int32_t previous = MD_EX(md_s(c->history[mode][2]));
        for (unsigned i = 0; i < 8; i += 2) {
            const int32_t first = md_q6_double_twice(a) & (int32_t)0xffffff00u;
            a += md_ar3s(previous, y0, first, y1, y2, in[i]);
            bus[i] = md_sat(bus[i] + (a >> 6));
            previous = md_q6_double_twice(a) & (int32_t)0xffffff00u;
            a += md_ar3s(first, y0, previous, y1, y2, in[i+1]) + 1;
            bus[i+1] = md_sat(bus[i+1] + (a >> 6));
        }
        c->history[mode][0] = md_w24(md_sat(a >> 6));
        c->history[mode][1] = (((uint32_t)a & 63u) << 18) | 0x20000u;
        c->history[mode][2] = md_w24(previous >> 8);
    }
}
#endif
#elif defined(MD_AP_ACC) && !defined(MD_MODAL_EXACT)
/* MD_AP_ACC (MD_ST_APPROX): a held as one word, s = floor(a / 2^18) (its high word and
 * A0's top 6 bits), stepped by the EMAC's read of the three products (md_ar3, the same
 * unit) and half a unit a sample (one every other sample) so that the floor has no mean.
 * a's high word is s >> 6; |a| < 2^25 words, as a block's start leaves it under one word
 * (mdkit stores acc_to_word(a)). Not mdkit's word for word: tests/md_st_voice_ser.c.
 * MD_MODAL_EXACT (PI-BD: its long low modes took this at -72 dBFS) keeps the exact form.
 * The bus stays limited after each mode on the mode's unlimited word, as mdkit's: PI-ML
 * at full level clips its partial sums, and its modes pass full scale on their own
 * (limited once at the end: -16 dBFS of error; adding the limited word: -46 dBFS).
 * MD_AP_STRUCT (a voice judged by its spectrum, tools/md_port.py PI_STRUCT): the modes in
 * MD_PI_SKIP_MODES, the ones that weigh least on its sound, are left out. */
static inline __attribute__((unused)) void MD_MODAL(MD_MODAL_T *c)
{
    uint32_t *w = c->work, *y = c->fraction;
    int32_t in[32], bus[32];           /* X 0x60.. (the EMAC's y operands) and 0x40.., read once */
    unsigned i;
    for (i = 0; i < 32; ++i) { in[i] = MD_EY(md_s(w[0x60 + i])); bus[i] = md_s(w[0x40 + i]); }
    for (unsigned mode = 0; mode < 8; ++mode) {
#if defined(MD_AP_STRUCT) && defined(MD_PI_SKIP_MODES)
        if ((MD_PI_SKIP_MODES >> mode) & 1u) continue;
#endif
        const unsigned coef = 0x64 + mode * 4;
        /* the operands shifted once (md_ar3s); two samples a turn, the second taking the half unit */
        const int32_t y0 = MD_EY(md_s(y[coef])), y1 = MD_EY(md_s(y[coef + 1])), y2 = MD_EX(md_s(y[coef + 2]));
        int32_t s = (int32_t)((uint32_t)md_s(c->history[mode][0]) << 6) | (int32_t)((c->history[mode][1] & 0xffffffu) >> 18);
        int32_t x1 = MD_EX(md_s(c->history[mode][2]));
        for (i = 0; i < 32; i += 2) {
            const int32_t first = MD_EX(md_sat(s >> 6));
            s += md_ar3s(x1, y0, first, y1, y2, in[i]);
            bus[i] = md_sat(bus[i] + (s >> 6));
            x1 = MD_EX(md_sat(s >> 6));
            s += md_ar3s(first, y0, x1, y1, y2, in[i + 1]) + 1;
            bus[i + 1] = md_sat(bus[i + 1] + (s >> 6));
        }
        c->history[mode][0] = md_w24(md_sat(s >> 6));
        c->history[mode][1] = (((uint32_t)s & 63u) << 18) | 0x20000u;
        c->history[mode][2] = md_w24(x1 >> 8);
    }
    for (i = 0; i < 32; ++i) w[0x40 + i] = md_w24(bus[i]);
}
#else
static inline __attribute__((unused)) void MD_MODAL(MD_MODAL_T *c)
{
    uint32_t *w = c->work, *y = c->fraction;
    for (unsigned mode = 0; mode < 8; ++mode) {
        const unsigned coef = 0x64 + mode * 4;
        const int32_t y0 = md_s(y[coef]), y1 = md_s(y[coef + 1]), y2 = md_s(y[coef + 2]);
        unsigned read = 0x60, write = 0x40;
        md_acc a = md_acc_make(md_s(c->history[mode][0]), c->history[mode][1] & 0xffffffu);
        int32_t x1 = md_s(c->history[mode][2]), x0 = md_s(w[read++]);
        int32_t old = md_s(md_acc_acc_to_word(a));
        a = md_acc_mac3_x(a, x1, y0, old, y1, y2, x0);
        x1 = old;
        md_acc b = md_acc_from24(w[write]);
        for (unsigned i = 0; i < 31; ++i) {
            b = md_acc_add(b, a);
            x0 = md_s(w[read++]);
            old = md_s(md_acc_acc_to_word(a));
            a = md_acc_mac3_x(a, x1, y0, old, y1, y2, x0);
            x1 = old;
            w[write++] = md_acc_acc_to_word(b);
            b = md_acc_from24(w[write]);
        }
        b = md_acc_add(b, a);
        w[write] = md_acc_acc_to_word(b);
        c->history[mode][0] = md_acc_acc_to_word(a);
        c->history[mode][1] = md_acc_low(a);
        c->history[mode][2] = (uint32_t)x1 & 0xffffffu;
    }
}
#endif
#undef MD_MODAL
#undef MD_MODAL_T
