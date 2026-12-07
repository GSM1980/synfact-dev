/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/pi_sd_half_modes.c - PI-SD's drum_modes at half rate (MD_PI_HALF; see
 * pi_sd_half_block.c).
 *
 * A mode is y(n + 1) = a y(n) + b y(n - 1) + g x(n), with a = 1 + c1, b = c0 and g = c2,
 * its poles r e^(+-i theta) (a = 2 r cos theta, b = -r^2). Two steps at once are the poles
 * squared: a' = a^2 + 2 b, b' = -b^2, so c1' = a' - 1 = 2 c1 + c1^2 + 2 b (in (-3, 1): kept
 * as a 32-bit word, shifted once into the EMAC's operand). The gain: driven by the filtered
 * excitation (not an impulse), a mode's peak gain g / ((1 - r) 2 sin theta) has both factors
 * doubled at half rate, so g' = 4 g cos theta, here 2 g a (r near 1; the spectrum test put the
 * body bands 6 dB low with g a). a >= 0 in mdkit's words, so every
 * mode is under 11 kHz and none aliases. Sixteen samples a block as the rest of the voice;
 * the bus's words then make the block's 32 output words, each sample and the mean of it
 * and the one before (X 0x50 keeps the last; the half-rate bus is X 0x40..0x4f).
 * pi_drum_coefficients.c converts the coefficients when they change.
 * Included by pi_modes.c in place of drum_modes.
 */
#if defined(__m68k__) && MD_PI_SKIP_MODES == 0xd0u && MD_PI_AIR == 2
#include "pi_drum_modes.h"
static void drum_modes(MD_PI_T *s, const int32_t drive[8], int32_t bus[8])
{
    md_pi_drum_modes(s->body.history, s->half_coefficients, &s->body.work[0x50],
                     s->block, drive, bus);
}
#else
static __attribute__((unused)) void drum_modes(MD_PI_T *s, const int32_t drive[8], int32_t bus[8])
{
    MD_PI_MODAL_T *c = &s->body;
    uint32_t *w = c->work;
    int32_t in[8], last;
    unsigned mode, i;
    for (i = 0; i < 8; ++i) in[i] = MD_EY(drive[i]);
    for (mode = 0; mode < 8; ++mode) {
        if (MD_PM_SKIP(mode)) continue;
        const int32_t *coefficients = s->half_coefficients[mode];
        const int32_t c0 = coefficients[0], c1 = coefficients[1], c2 = coefficients[2];
        int32_t st = (int32_t)((uint32_t)md_s(c->history[mode][0]) << 6) | (int32_t)((c->history[mode][1] & 0xffffffu) >> 18);
        int32_t prev = MD_EX(md_s(c->history[mode][2]));
        for (i = 0; i < 8; i += 2) {
            const int32_t first = (md_q6_double_twice(st) & (int32_t)0xffffff00u);
            st += md_ar3s(prev, c0, first, c1, c2, in[i]);
            bus[i] = bus[i] + (st >> 6);
            prev = (md_q6_double_twice(st) & (int32_t)0xffffff00u);
            st += md_ar3s(first, c0, prev, c1, c2, in[i + 1]) + 1;
            bus[i + 1] = bus[i + 1] + (st >> 6);
        }
        c->history[mode][0] = (uint32_t)md_q6_double_twice(st) >> 8;
        c->history[mode][1] = (((uint32_t)st & 63u) << 18) | 0x20000u;
        c->history[mode][2] = md_w24(prev >> 8);
    }
    last = md_s(w[0x50]);
    for (i = 0; i < 8; ++i) {
        const int32_t v = md_sat(bus[i]);
        const int32_t d = v - last;
#ifdef MD_PI_AIR
        const int32_t edge = (d >> 3) * MD_PI_AIR;
        s->block[4*i] = (uint32_t)(md_sat(last + (d>>2) + edge));
        s->block[4*i+1] = (uint32_t)(md_sat(((last+v)>>1) - edge));
        s->block[4*i+2] = (uint32_t)(md_sat(v - ((d+3)>>2) - edge));
        s->block[4*i+3] = (uint32_t)(md_sat(v + edge));
#else
        s->block[4 * i] = (uint32_t)(last + (d >> 2));
        s->block[4 * i + 1] = (uint32_t)((last + v) >> 1);
        s->block[4 * i + 2] = (uint32_t)(v - ((d + 3) >> 2));
        s->block[4 * i + 3] = (uint32_t)(v);
#endif
        last = v;
    }
    w[0x50] = md_w24(last);
}
#endif
