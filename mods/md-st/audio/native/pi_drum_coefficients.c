/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/pi_drum_coefficients.c - drum_coefficients of PI-SD and PI-RS, word for word
 * mdkit's (mdkit/src/pi/sd/mdkit_pi_sd.c, the same in PI-RS): the eight modes' frequency,
 * damping and gain, once a block, as native/pi_coefficients.c makes them for the modal
 * voices (each accumulator read once as a word: the limited floor of its products).
 *
 * - Frequencies: modes 0 to 3 from the pitch, which the tension envelope moves every
 *   block; modes 4 to 7 from PTCH (parameter 0). Both groups use DEC, and the upper
 *   group uses parameter 7 as well. Recompute each group when its inputs change.
 *   The half-rate renderer caches its transformed poles and gain with each mode.
 *   The gains' step through X 0..7 is not kept:
 *   the block writes X 0..31 before it reads them.
 * - word(asl(mpy d, a, 1) - 0x400000 << 1) (the variant) and word(asl(mpy d, a, 1) +
 *   from24(0x800000)) are the same word, -0x800000 + floor(d a / 2^22) limited:
 *   from24(0x800000) is -0x800000.
 * - The carry out (the last mode's next amplitude by DEC) is mdkit's 48-bit product:
 *   drum_modes' exact form starts from it.
 * MD_AP_STRUCT with MD_PI_SKIP_MODES (tools/md_port.py PI_STRUCT): modes drum_modes leaves out.
 * Included by the generated voice in place of the function (tools/md_port.py, NATIVE);
 * MD_PI_T is the voice's type, MD_PI_X its modal_x and MD_PI_Y its modal_y.
 * tests/test_md_st.py compares every word with mdkit's.
 */
#if defined(MD_PI_HALF) && defined(MD_AP_STRUCT)
#if defined(MD_PD_WHOLE) && defined(MD_ST_TABLES)
#include "pi_sd_pitch_curve.h"
#endif

static inline int32_t md_pdc_square(int32_t value)
{
#ifdef MD_EMAC
    /* Both copies fit with six added bits across the full c2 range. */
    const int32_t operand = MD_EY(value);
    return md_ar1s(operand, operand) >> 4;
#else
    return md_mul_shift_c(value, value, 23);
#endif
}

static void drum_coefficients(MD_PI_T *s, uint32_t pitch)
{
    const uint32_t *p = s->parameters;
#ifdef MD_PD_WHOLE
    const uint32_t base = 0x142f33;
#else
    const uint32_t base = 0x144c9a;
#endif
    const int valid = s->coef_key[0] != 0;
    const int decay_changed = !valid || p[1] != s->coef_key[2];
    const int low_changed = !valid || pitch != s->coef_key[4];
    const int high_changed = !valid || p[0] != s->coef_key[1] || p[7] != s->coef_key[3];
    if (!(decay_changed || low_changed || high_changed)) return;

    for (unsigned i = 0; i < 8; ++i) {
        if ((MD_PI_SKIP_MODES >> i) & 1u) continue;
        if (!decay_changed && !(i < 4 ? low_changed : high_changed)) continue;
        if (decay_changed) {
            const int32_t scale = md_s(MD_PI_X(&s->body, base + 8 + i));
            const uint32_t idx = md_w24(md_sat(md_mul_shift_exact(scale, md_s(p[1]), 23)));
            const int32_t d = md_s(MD_PI_X(&s->body, 0x142949 + idx));
            const int32_t pole = md_sat(md_mul_shift_exact(-d, d, 23));
            const int32_t b2 = -md_mul_shift_exact(pole, pole, 23);
            s->quarter_damping[i][0] = d;
            s->quarter_damping[i][1] = b2;
            s->quarter_damping[i][2] = pole;
            s->half_coefficients[i][0] = MD_EY(-md_mul_shift_exact(b2, b2, 23));
        }
        const int32_t d = s->quarter_damping[i][0], b2 = s->quarter_damping[i][1];
        const int32_t frequency = md_s(i < 4 ? pitch : p[0]);
        int32_t amplitude = md_s(MD_PI_Y(&s->body, base + 16 + i));
        if (i >= 4) amplitude = md_sat(md_mul_shift_exact(md_s(p[7]), amplitude, 23));
        int32_t ya;
#if defined(MD_PD_WHOLE) && defined(MD_ST_TABLES)
        if (frequency >= 0) {
            const int32_t *row = md_sd_pitch_curve[i < 4 ? i : 4];
            const unsigned cell = (uint32_t)frequency >> 15;
            const unsigned fraction = (uint32_t)frequency & 32767u;
            ya = row[cell] + ((row[cell+1] - row[cell]) * (int32_t)fraction >> 15);
        } else
#endif
        {
        const int32_t frequency_scale = md_s(MD_PI_X(&s->body, base + i));
        const int32_t f = md_sat(md_mul_shift_exact(frequency_scale, frequency, 23));
        const int32_t old = md_sat(md_mul_shift_exact(-f, f, 23));
        const int32_t q = md_sat(md_mul_shift_exact(old, 0x155555, 23));
        ya = md_sat(0x7fffff + md_mid_mpy2_x(-f, f, q, old));
        }
        const int32_t first = md_sat(-0x800000 + md_mul_shift_exact(d, ya, 22));
        const int32_t normalized = md_sat(-0x800000 + md_mid_mpy2_x(-d, d, d, 2 * ya));
        const int32_t g = md_sat(md_mul_shift_exact(amplitude, normalized, 22));
        const int32_t pole = s->quarter_damping[i][2];
        const int32_t c2 = 2 * first + md_mul_shift_exact(first, first, 23) + 2 * pole;
        const int32_t g2 = md_sat(2 * (g + md_mul_shift_exact(g, first, 23)));
        s->half_coefficients[i][1] = MD_EY(2 * c2 + md_pdc_square(c2) + 2 * b2);
        s->half_coefficients[i][2] = c2 >= -0x800000 ? MD_EX(md_sat(2 * (g2 + md_mul_shift_exact(g2, c2, 23)))) : 0;
    }
    s->coef_key[0] = 1;
    s->coef_key[1] = p[0];
    s->coef_key[2] = p[1];
    s->coef_key[3] = p[7];
    s->coef_key[4] = pitch;
}
#else
static inline void md_pdc_mode(MD_PI_T *s, unsigned i, uint32_t base, int32_t frequency, int32_t amplitude)
{
    uint32_t *y = s->body.fraction;
    const int32_t f = md_sat(md_mul_shift_exact(md_s(MD_PI_X(&s->body, base + i)), frequency, 23));
    const int32_t old = md_sat(md_mul_shift_exact(-f, f, 23));
    const int32_t q = md_sat(md_mul_shift_exact(old, 0x155555, 23));
    const int32_t ya = md_sat(0x7fffff + md_mid_mpy2_x(-f, f, q, old));
    const uint32_t idx = md_w24(md_sat(md_mul_shift_exact(md_s(MD_PI_X(&s->body, base + 8 + i)), md_s(s->parameters[1]), 23)));
    const int32_t d = md_s(MD_PI_X(&s->body, 0x142949 + idx));
    const int32_t first = md_sat(-0x800000 + md_mul_shift_exact(d, ya, 22));
    const int32_t normalized = md_sat(-0x800000 + md_mid_mpy2_x(-d, d, d, 2 * ya));
    y[0xb4 + i] = md_w24(f);
    y[0xa0 + i] = md_w24(ya);
    const int32_t b = md_sat(md_mul_shift_exact(-d, d, 23));
    const int32_t g = md_sat(md_mul_shift_exact(amplitude, normalized, 22));
    y[0x64 + 4 * i] = md_w24(b);
    y[0x65 + 4 * i] = md_w24(first);
    y[0x66 + 4 * i] = md_w24(g);
#if defined(MD_PI_HALF) && defined(MD_AP_STRUCT)
    const int32_t b2 = -md_mul_shift_exact(b, b, 23);
    const int32_t c2 = 2 * first + md_mul_shift_exact(first, first, 23) + 2 * b;
    const int32_t g2 = md_sat(2 * (g + md_mul_shift_exact(g, first, 23)));
    s->half_coefficients[i][0] = MD_EY(-md_mul_shift_exact(b2, b2, 23));
    s->half_coefficients[i][1] = MD_EY(2 * c2 + md_mul_shift_c(c2, c2, 23) + 2 * b2);
    s->half_coefficients[i][2] = c2 >= -0x800000 ? MD_EX(md_sat(2 * (g2 + md_mul_shift_exact(g2, c2, 23)))) : 0;
#endif
}
static __attribute__((unused)) uint64_t drum_coefficients(MD_PI_T *s, uint32_t pitch)
{
    const uint32_t base = s->variant ? 0x142f33 : 0x144c9a;
    const uint32_t *p = s->parameters;
    const unsigned dirty = s->coef_key[0] != 1u + s->variant || s->coef_key[2] != p[1];
    unsigned i;
    if (dirty || s->coef_key[4] != pitch) {
        s->coef_key[4] = pitch;
        for (i = 0; i < 4; ++i) {
#if defined(MD_AP_STRUCT) && defined(MD_PI_SKIP_MODES)
            if ((MD_PI_SKIP_MODES >> i) & 1u) continue;
#endif
            md_pdc_mode(s, i, base, md_s(pitch), md_s(MD_PI_Y(&s->body, base + 16 + i)));
        }
    }
    if (dirty || s->coef_key[1] != p[0] || s->coef_key[3] != p[7]) {
        s->coef_key[0] = 1u + s->variant; s->coef_key[1] = p[0]; s->coef_key[2] = p[1]; s->coef_key[3] = p[7];
        for (i = 4; i < 8; ++i) {
#if defined(MD_AP_STRUCT) && defined(MD_PI_SKIP_MODES)
            if ((MD_PI_SKIP_MODES >> i) & 1u) continue;
#endif
            md_pdc_mode(s, i, base, md_s(p[0]),
                        md_sat(md_mul_shift_exact(md_s(p[7]), md_s(MD_PI_Y(&s->body, base + 16 + i)), 23)));
        }
    }
    return md_acc_mpy_x(MD_PI_X(&s->body, base + 16), p[1]);
}

#endif
#undef MD_PI_X
#undef MD_PI_Y
#undef MD_PI_T
