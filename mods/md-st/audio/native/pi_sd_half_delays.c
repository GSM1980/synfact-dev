/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/pi_sd_half_delays.c - PI-SD's drum_delays at half rate (MD_PI_HALF; see
 * pi_sd_half_block.c). Sixteen samples a block, each two of mdkit's:
 * - the excitation filter and the three lines' one-poles take their two-step gains,
 *   2 g - g^2 (md_pd_gain2); the lines were at half rate already (MD_PD_WHOLE: delays
 *   123, 129 and 166 of these samples), now without the words between;
 * - the noise: eight of mdkit's pairs a block, sixteen words; its leaky sum (y += n - 0.3 y)
 *   takes the pole 0.7 squared, y += 1.7 n - 0.51 y: the input's 1.7 keeps its gain at DC
 *   (1 / 0.3 = 1.7 / 0.51); 1.2, for the power spread over half the band, left PI-RS
 *   1.5 dB low and PI-SD 0.8, against 1.3 and 0.6 with 1.7;
 * - the rattle and the lines' writes per sample as mdkit's, X 0x60.. the excitation filter's
 *   words a sample late (mdkit's carry), the carry in from the bus's last word (X 0x4f here,
 *   X 0x5f there).
 * Included by pi_delays.c in place of drum_delays.
 */
#include "pi_delay_word.h"
static __attribute__((noinline)) int32_t md_pd_q(int32_t a, int32_t g2, const md_pi_delay_word *ring, unsigned position, unsigned delay, int32_t *out)
{
    const int32_t g = MD_EX(g2);
    unsigned j;
#ifdef MD_PD_WHOLE
    const md_pi_delay_word *tap = ring + ((position - ((delay + 2u) >> 1)) & 511u);
    for (j = 0; j < 8u; ++j) {
        const int32_t word = md_q6_double_twice(a) >> 8;
        out[j] = word;
        a += md_ar1s(g, MD_EY(md_pi_delay_read(tap[j]) - word)) + (int32_t)(j & 1u);
    }
#else
    const md_pi_delay_word *tap = ring + ((position - ((delay + 1u) >> 1) - 1u) & 511u);
    int32_t previous = *tap++;
    for (j = 0; j < 8u; ++j) {
        const int32_t next = tap[j];
        const int32_t word = md_sat(a >> 6), x = (next + previous) * 128;
        out[j] = word;
        previous = next;
        a += md_ar1s(g, MD_EY(x - word)) + (int32_t)(j & 1u);
    }
#endif
    return a;
}
static void drum_delays(MD_PI_T *s, uint32_t excitation_gain, uint32_t line_gain,
                        const int32_t excitation[8], int32_t drive[8], int32_t bus[8],
                        int32_t delayed[3][8], int32_t gain, int32_t cross)
{
    const int32_t eg = md_pd_gain2(md_pd_gain2(md_s(excitation_gain)));
    const int32_t rg = md_pd_gain2(md_pd_gain2(md_s(line_gain)));
    md_pi_delay_word *rings[3] = {
        (md_pi_delay_word *)(void *)s->delay_x[0],
        (md_pi_delay_word *)(void *)s->delay_x[1],
        (md_pi_delay_word *)(void *)s->delay_y,
    };
    int32_t source = MD_PD_FROM24(s->source_filter);
    for (unsigned i = 0; i < 8; ++i) {
        const int32_t old = md_q6_double_twice(source) >> 8;
        drive[i] = old;
        source += md_ar1(eg, excitation[i] - old) + (int32_t)(i & 1u);
    }
    s->source_filter = (uint32_t)md_q6_double_twice(source) >> 8;
    static const unsigned lengths[3] = {122, 128, 165};
    for (unsigned k = 0; k < 3; ++k) {
        const int32_t history = MD_PD_FROM24(s->delay_filter[k]);
        s->delay_filter[k] = (uint32_t)md_q6_double_twice(md_pd_q(history, rg, rings[k], s->delay_position[k], lengths[k], delayed[k])) >> 8;
    }
    uint32_t sum = s->noise_a, next = s->noise_b;
    int32_t noise = MD_PD_FROM24(s->noise_filter), rattle_noise[8];
    for (unsigned i = 0; i < 8; i += 2) {
        sum = (sum + next) & 0xffffffu;
        rattle_noise[i] = md_q6_double_twice(noise) >> 8;
        int32_t n = md_s(next);
        noise += (int32_t)((uint32_t)n << 7) + md_ar1(0x443958,n) + md_ar1(-0x614467,rattle_noise[i]);
        rattle_noise[i+1] = md_q6_double_twice(noise) >> 8;
        n = md_s(sum);
        noise += (int32_t)((uint32_t)n << 7) + md_ar1(0x443958,n) + md_ar1(-0x614467,rattle_noise[i+1]) + 1;
        next = (next + sum) & 0xffffffu;
    }
    s->noise_a = next;
    s->noise_b = sum;
    s->noise_filter = (uint32_t)md_q6_double_twice(noise) >> 8;
    int32_t residual = rattle_noise[7], absnoise = md_s(sum);
    if (absnoise < 0) absnoise = -absnoise;
    if (absnoise >= md_s(s->rattle_threshold)) {
        residual = 0x7fffff;
    }
    const int32_t threshold = md_word_mpy_exact(md_s(s->rattle_threshold), residual);
    const int32_t rattle = md_word_mpy_exact(md_s(s->parameters[5]), threshold);
    const int32_t small = md_word_mpy_exact(0x266666, rattle);
#ifdef MD_PD_WHOLE
    const int32_t large = md_word_mpy_exact(0x59999a, rattle);
    for (unsigned i = 0; i < 8; ++i) {
        const int32_t n = rattle_noise[i];
        bus[i] = md_sat(2 * excitation[i] + md_mul_shift_exact(large, n, 23));
        drive[i] = md_sat(drive[i] + md_mul_shift_exact(small, n, 23));
    }
#else
    for (unsigned i = 0; i < 8; ++i) {
        const int32_t r = md_mul_shift_exact(small, rattle_noise[i], 23);
        bus[i] = md_sat(excitation[i] + r);
        drive[i] = md_sat(drive[i] + r);
    }
#endif
    md_pi_delay_word *const first = rings[0] + s->delay_position[0];
    md_pi_delay_word *const second = rings[1] + s->delay_position[1];
    md_pi_delay_word *const third = rings[2] + s->delay_position[2];
    for (unsigned i = 0; i < 8; ++i) {
        const int32_t a = drive[i], ra = delayed[1][i], rc = delayed[2][i];
        const int32_t shared = md_ar1(a, 0x7eb852);
        second[i] = md_pi_delay_pack(shared + md_ar1(cross, ra + rc));
        first[i] = md_pi_delay_pack(shared + md_ar1(cross, rc - ra));
        third[i] = md_pi_delay_pack(shared + md_ar1(gain, delayed[0][i]));
    }
    for (unsigned k = 0; k < 3; ++k) {
        /* Mirror the first batch in the spare half of each backing array. */
        if (!s->delay_position[k])
            for (unsigned i = 0; i < 8; ++i) rings[k][512u + i] = rings[k][i];
        s->delay_position[k] = (s->delay_position[k] + 8u) & 511u;
    }
}
