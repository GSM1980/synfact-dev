/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/pi_metal_half.c - PI-RC, CC and HH at half rate (MD_PI_HALF under MD_AP_STRUCT;
 * judged by the spectrum and by ear, not mdkit's word for word). Included by each voice's
 * pi_<voice>_half_block.c, whose block() calls these in its voice's order. MD_PM_T is the
 * voice's state type.
 *
 * The voice runs at 22.05 kHz: a block is 16 samples, each two of mdkit's, and the output
 * stage makes the block's 32 words from them (each sample and its mean with the one before,
 * Y 0x1ff keeping the last). Stage by stage, against mdkit's:
 * - noise: half the pairs (the voice's metal_noise);
 * - window: the excitation sample read every other word (the cursor's stride doubled) into
 *   16 words, its budget still counted in mdkit's samples;
 * - excitation: its envelope's decay squared, its step doubled (it is added when the noise
 *   crosses the threshold, half as often);
 * - the three filters, y(n) = (1 + 2 c1) y(n-1) + c0 y(n-2) + c2 (x(n) + x(n+2)) + c3 x(n+1):
 *   their poles squared (as pi_sd_half_modes.c's modes); their zeros, a symmetric pair at
 *   q = c3 / c2, keep their place under 11 kHz (q' = 2 - q^2 when q <= 0) and go to 11 kHz
 *   from above it (q' = 2 when q > 0); the gain keeps the resonance's height:
 *   c2' = 2 a c2 / |a - q| (q <= 0) or 2 (a + q) c2 / a (q > 0), a = 1 + 2 c1;
 * - amplitude: the attack's step doubled, the decay's factor squared;
 * - coupling: two passes of eight (mdkit: four), the lines' strides halved (their delays in
 *   these samples), their one-pole 2 g - g^2;
 * - output: the pulse half as long; the word 2 (C + W) a sample, as mdkit's.
 */
#define MD_MH_N 16u
/* The direct biquads keep samples shifted into their EMAC operand
 * representation throughout the temporary block. State stays packed. */
#ifdef MD_PI_METAL_DIRECT_FILTER
static inline uint32_t md_mh_sample(int32_t value)
{
    return (uint32_t)value << 8;
}
static inline int32_t md_mh_value(uint32_t word)
{
    return (int32_t)word >> 8;
}
#else
static inline uint32_t md_mh_sample(int32_t value) { return md_w24(value); }
static inline int32_t md_mh_value(uint32_t word) { return md_s(word); }
#endif
static inline int32_t md_mh_mul(int32_t x, int32_t y) { return md_mul_shift_exact(x, y, 23); }
static inline uint32_t md_mh_exact_product(uint32_t x, uint32_t y)
{
    return md_w24(md_sat(md_mh_mul(md_s(x), md_s(y))));
}
#ifndef MD_PI_METAL_DIRECT_FILTER
static inline int32_t md_mh_scale16(int32_t x, int32_t k16)   /* x * k / 2^16, |k| < 2^20 */
{
    return (int32_t)(((x >> 7) * (k16 >> 3)) >> 6);
}
#endif
#if defined(MD_PI_METAL_DIRECT_FILTER) && defined(MD_EMAC)
#include "pi_metal_kernels.h"
#else
#include "pi_metal_half_rows.h"
#endif
/* a filter row's coefficients for two steps at once, as the EMAC's operands (MD_EY): c0' and
 * c1' from the row's half-rate form (tools/pi_metal_half_rows.py), c2' = k2 c2 and c3' = k3 c2
 * from the coefficients as read (the output stage's gain in them) */
#ifndef MD_PI_METAL_DIRECT_FILTER
static void md_mh_coeffs(const uint32_t coeff[5], const int32_t row[4], int32_t out[5])
{
    const int32_t c2 = md_s(coeff[2]);
    const int32_t c2h = row[2] ? md_sat(md_mh_scale16(c2, row[2])) : 0;
    const int32_t c3h = md_sat(md_mh_scale16(row[2] ? c2 : md_s(coeff[3]), row[3]));
    out[0] = MD_EY(row[0]); out[1] = MD_EY(row[1]); out[2] = MD_EY(c2h); out[3] = MD_EY(c3h); out[4] = out[2];
}
/* the struct filter (pi_metal.c part 0) over 16 samples with the half-rate coefficients */
#endif
#ifdef MD_PI_METAL_DIRECT_FILTER
void md_pi_metal_filter(uint32_t *w, uint32_t *history, uint32_t *fraction,
                        uint32_t *previous, const uint32_t coeff[5],
                        const int32_t row[4], uint32_t *carry);
static inline void md_mh_filter(MD_PM_T *s, uint32_t *work, unsigned base,
                                uint32_t *history, uint32_t *fraction, uint32_t *previous,
                                const uint32_t coeff[5], const int32_t row[4])
{
    uint32_t *carry = fraction == &s->storage.voice.output_fraction ? &s->fraction[MD_MH_N] : 0;
    md_pi_metal_filter(work + base, history, fraction, previous, coeff, row, carry);
}
#else
static __attribute__((noinline)) void md_mh_filter(MD_PM_T *s, uint32_t *work, unsigned base, uint32_t *history, uint32_t *fraction, uint32_t *previous, const uint32_t coeff[5], const int32_t row[4])
{
    int32_t k[5];
    uint32_t *w = work;
    unsigned output = base + 2, i;
    md_mh_coeffs(coeff, row, k);
    {
        const int32_t c0 = k[0], c1 = k[1], c2 = k[2], c3 = k[3], c4 = k[4];
        int32_t a = (int32_t)((uint32_t)md_s(*history) << 6) | (int32_t)((*fraction & 0xffffffu) >> 18);
        uint32_t h = (*fraction >> 17) & 1u;
        int32_t stored = 0;
        int32_t cached = (int32_t)(w[base + 1] << 8);
        int32_t x0 = (int32_t)(w[output] << 8), x1 = (int32_t)(w[output + 1] << 8);
        a += md_ar2s((int32_t)(w[base] << 8), c0, cached, c1) + (int32_t)h; h ^= 1u;
        for (i = 0; i < MD_MH_N; ++i) {
            const int32_t x2 = (int32_t)(w[output + 2] << 8), before = cached;
            int32_t word;
            a += md_ar4s(cached, c1, x0, c2, x1, c3, x2, c4) + 1;
            stored = a;
            word = md_sat(a >> 6);
            w[output] = md_w24(word);
            /* The next block's excitation takes its first noise word from
             * Y:16. Keep this scratch word, including saturation bits. */
            if (output == MD_MH_N) {
                const uint32_t low = (((uint32_t)a & 63u) << 18) | (h << 17);
                s->fraction[MD_MH_N] = word == (a >> 6) ? low : word > 0 ? 0xffffffu : 0u;
            }
            cached = (int32_t)((uint32_t)word << 8);
            a += md_ar2s(before, c0, cached, c1) + (int32_t)h; h ^= 1u;
            ++output; x0 = x1; x1 = x2;
        }
        /* The recurrence carries the last residue to the next block. */
        *history = w[output - 1];
        *fraction = (((uint32_t)stored & 63u) << 18) | ((h ^ 1u) << 17);
        *previous = w[output - 2];
    }
}
#endif
static void md_mh_window(MD_PM_T *s, uint32_t *work, uint32_t step, uint32_t gain, int ride)
{
    const int32_t budget = md_s(s->storage.voice.window_budget), limit = md_s(step);
    if (budget >= limit) return;
    const int32_t advanced = budget + 32;
    s->storage.voice.window_budget = md_w24(md_sat(advanced));
    int32_t remaining = limit - advanced;
    if (remaining > 32) remaining = 32;
    if (remaining < 0) remaining = -remaining;
    unsigned pairs = (unsigned)remaining >> 1;
    if (!pairs || pairs > MD_MH_N) pairs = MD_MH_N;          /* a sample here for each of mdkit's pairs */
    const unsigned base = ride ? MD_MH_N : 0;
    uint32_t cursor = s->storage.voice.excitation_cursor;
    const int stride2 = 2 * (int)mdkit_s24(s->storage.voice.window_step);
    uint32_t *destination = ride ? s->fraction : work;
    for (unsigned i = 0; i < pairs; ++i) {
#ifdef MD_ST_TABLES
        const unsigned index = cursor - 0x148000u;
        const uint32_t sample = index < 32768u ?
            (md_sine_word(&md_trx_bd_sine, index) + (uint32_t)((int32_t)md_pi_sine767_base[index >> 6] + md_pi_sine767[index])) & 0xffffffu :
            metal_read(s, !ride, cursor);
#else
        const uint32_t sample = metal_read(s, !ride, cursor);
#endif
        cursor = metal_advance(cursor, stride2, 0x7fff);
        const uint32_t before = destination[base + i];
        const int32_t product = md_mh_mul(md_s(sample), md_s(gain));
        if (ride)
            destination[base + i] = md_w24(md_sat(md_s(before) + product));
        else
            destination[base + i] = md_mh_sample(md_sat(md_mh_value(before) + product));
    }
    s->storage.voice.excitation_cursor = cursor;
}
#if defined(MD_PI_METAL_DIRECT_FILTER) && defined(MD_EMAC)
static inline void md_mh_excitation(MD_PM_T *s, uint32_t *work, uint32_t increment, uint32_t threshold)
{
    md_pi_metal_excitation(&s->storage.voice, s->fraction, work, increment, threshold, MD_MH_TYPE);
}
#else
static void md_mh_excitation(MD_PM_T *s, uint32_t *work, uint32_t increment, uint32_t threshold)
{
    metal_noise(s, MD_MH_TYPE == 72 ? 9 : 8);
    int32_t envelope = md_s(s->storage.voice.excitation_envelope);
    const int32_t decay2 = md_s(metal_product(s->storage.voice.excitation_decay, s->storage.voice.excitation_decay));
    const int32_t step2 = md_sat(2 * md_s(increment));
    const int32_t limit = md_s(threshold);
    uint32_t noise = s->fraction[MD_MH_N];
    for (unsigned i = 0; i < MD_MH_N; ++i) {
        const uint32_t next_noise = s->fraction[i];
        if (md_s(next_noise) > limit) envelope += step2;
        const int32_t word = md_sat(envelope);
        work[8 + i] = md_mh_sample(md_sat(md_mul_shift_exact(md_s(noise), word, 23)));
        envelope = md_mul_shift_exact(word, decay2, 23);
        noise = next_noise;
    }
    s->storage.voice.excitation_envelope = md_w24(md_sat(envelope));
    if (MD_MH_TYPE == 72 && mdkit_s24(noise) >= 0x79999a)
        s->storage.voice.excitation_envelope = mdkit_acc_to_word(mdkit_add(mdkit_from24(s->storage.voice.excitation_envelope), mdkit_from24(0x333333)));
}
#endif

static inline void md_mh_curve(MD_PM_T *s, unsigned row, int second, uint32_t coeff[5])
{
#ifdef MD_ST_TABLES
    if (row < 512u) {
        const uint32_t *curve = second ? md_pi_cc_curve_b : md_pi_cc_curve_a;
        /* The converted poles come from the half-rate row. */
        coeff[2] = curve[row + 2];
        coeff[3] = curve[row + 3];
        return;
    }
#endif
    const unsigned address = (second ? 0x145424u : 0x145224u) + row;
    coeff[2] = metal_read(s, 0, address + 2);
    coeff[3] = metal_read(s, 0, address + 3);
}

static void md_mh_body_filters(MD_PM_T *s, uint32_t *work)
{
    uint32_t coeff[5];
    const unsigned row = 4 * s->storage.voice.brightness;
    work[4] = md_mh_sample(md_s(s->storage.voice.first_previous)); work[5] = md_mh_sample(md_s(s->storage.voice.first_history));
    work[6] = md_mh_sample(md_s(s->storage.voice.first_input_previous)); work[7] = md_mh_sample(md_s(s->storage.voice.first_input));
    md_mh_curve(s, row, 0, coeff);
    s->storage.voice.first_input = md_w24(md_mh_value(work[8 + MD_MH_N - 1])); s->storage.voice.first_input_previous = md_w24(md_mh_value(work[8 + MD_MH_N - 2]));
    md_mh_filter(s, work, 4, &s->storage.voice.first_history, &s->storage.voice.first_fraction, &s->storage.voice.first_previous, coeff,
                 md_mh_rows_a[s->storage.voice.brightness & 127u]);
    work[0] = md_mh_sample(md_s(s->storage.voice.second_previous)); work[1] = md_mh_sample(md_s(s->storage.voice.second_history));
    work[2] = md_mh_sample(md_s(s->storage.voice.second_input_previous)); work[3] = md_mh_sample(md_s(s->storage.voice.second_input));
    const unsigned second_row = MD_MH_TYPE == 70 ? 4 * s->storage.voice.coupling_angle
        : mdkit_mid(mdkit_asl(mdkit_mpy(s->storage.voice.close_memory, s->storage.voice.coupling_angle), 2)) & 0xfffffc;
    md_mh_curve(s, second_row, 1, coeff);
    s->storage.voice.second_input = md_w24(md_mh_value(work[4 + MD_MH_N - 1])); s->storage.voice.second_input_previous = md_w24(md_mh_value(work[4 + MD_MH_N - 2]));
    md_mh_filter(s, work, 0, &s->storage.voice.second_history, &s->storage.voice.second_fraction, &s->storage.voice.second_previous, coeff,
                 md_mh_rows_b[(second_row >> 2) & 127u]);
}
#if defined(MD_PI_METAL_DIRECT_FILTER) && defined(MD_EMAC)
static inline void md_mh_amplitude(MD_PM_T *s, uint32_t *work)
{
    md_pi_metal_amplitude(&s->storage.voice, work, MD_MH_TYPE);
}
#else
static inline uint32_t md_mh_envelope_product(int32_t gain, uint32_t sample)
{
#if defined(MD_PI_METAL_DIRECT_FILTER) && defined(MD_EMAC)
    return (uint32_t)md_q6_double_twice(md_ar1s((int32_t)sample, MD_EY(gain))) & 0xffffff00u;
#else
    return md_mh_sample(md_sat(md_mul_shift_exact(gain, md_mh_value(sample), 23)));
#endif
}

static void md_mh_amplitude(MD_PM_T *s, uint32_t *work)
{
    uint32_t *w = work;
    int32_t running = md_s(s->storage.voice.amplitude), gain = running;
    uint32_t product = md_mh_envelope_product(gain, w[0]);
    uint32_t next = w[1];
    unsigned i;
    if (s->storage.voice.attack_gate) {
        const int32_t step = 2 * md_s(s->storage.voice.attack_gate);
        running += step;
        for (i = 0; i < MD_MH_N - 1; ++i) {
            w[i] = product;
            product = md_mh_envelope_product(gain, next);
            next = w[i + 2];
            gain = md_sat(running);
            running += step;
        }
        w[MD_MH_N - 1] = product;
        s->storage.voice.amplitude = md_w24(md_sat(running));
        if (running >= 0x7fffff) s->storage.voice.attack_gate = 0;
    } else {
        uint32_t decay = s->storage.voice.decay;
        if (md_s(s->storage.voice.ring_amplitude) < 84)
            decay = MD_MH_TYPE == 72 ? 0x7f8d50u : 0x666666u;
        const int32_t d = md_sat(md_mul_shift_exact(md_s(decay), md_s(decay), 23));
        const int32_t coefficient = MD_EY(d);
        /* The old pipeline applied each decay step to two consecutive
         * samples. The rounded product is the same for both updates. */
        for (i = 0; i < MD_MH_N; i += 2) {
            w[i] = md_mh_envelope_product(gain, w[i]);
            w[i + 1] = md_mh_envelope_product(gain, w[i + 1]);
            gain = md_ar1s(MD_EX(gain), coefficient) >> 6;
        }
        s->storage.voice.amplitude = md_w24(gain);
    }
}
#endif

static const uint32_t *md_mh_coefficients(MD_PM_T *s)
{
    const uint32_t pitch = s->storage.voice.pitch;
    const uint32_t ring = s->storage.voice.ring;
    const uint32_t hardness = MD_MH_TYPE == 70 ? s->storage.voice.hardness : 0;
    const uint32_t coupling = s->storage.voice.coupling_gain;
    const unsigned transition = MD_MH_TYPE == 72 ? s->storage.voice.gate == 2
                                                   : md_s(s->storage.voice.ring_amplitude) < 84;
    /* The half-rate path leaves these slots free. metal_reset clears
     * state words before the note path first checks the cache key. */
    uint32_t *const key = s->storage.state_words + 0x0a;
    uint32_t *const coeff = s->fraction + 0x188;
    if (key[0] && key[1] == pitch && key[2] == ring && key[3] == hardness &&
        key[4] == coupling && key[5] == transition)
        return coeff;
    metal_coefficients(s);
    coeff[0] = s->fraction[0];
    for (unsigned i = 2; i < 6; ++i) {
#ifdef MD_MH_FULLSTRIDE
        coeff[i] = s->fraction[i];
#else
        /* MD 0.4.2: a line of D samples reads through a one-pole that adds one sample,
         * D + 1 in all; at half rate the one-pole adds two, so the line is (D - 1) / 2
         * half samples for an odd D (exact) and D / 2 for an even one (one sample long).
         * 0.4.1 took D / 2 rounded down, -32 for -63: odd lines two samples long, so
         * the voice's partials 3 to 6 % low (heard as off pitch against the MD). */
        const int32_t d = md_s(s->fraction[i]);
        coeff[i] = md_w24(d < 0 ? -((-d) >> 1) : d >> 1);
#endif
    }
    const int32_t g = md_s(s->fraction[7]);
    coeff[7] = md_w24(md_sat(2 * g - md_mh_mul(g, g)));
    key[0] = 1; key[1] = pitch; key[2] = ring; key[3] = hardness;
    key[4] = coupling; key[5] = transition;
    return coeff;
}
#ifdef MD_PI_METAL_SHORT_DELAY
#if defined(MD_PI_METAL_DIRECT_FILTER) && defined(MD_EMAC)
static inline void md_mh_coupling(MD_PM_T *s, uint32_t *work, int32_t mix[MD_MH_N], const uint32_t coeff[8])
{
    md_pi_metal_coupling(s->storage.state_words + 0x14, s->storage.state_words + 0x1c,
                         s->delay, work, mix, coeff, MD_MH_TYPE);
}
#else
typedef int16_t md_mh_delay_cell __attribute__((may_alias));

static inline int16_t md_mh_narrow(int32_t value)
{
    value = md_q6_double_twice(value);
#ifdef MD_EMAC
    __asm__ ("swap %[word]" : [word] "+d" (value) :: "cc");
    return (int16_t)value;
#else
    return (int16_t)(value >> 16);
#endif
}

enum { MD_MH_RING_MASK = 255u, MD_MH_RING_MIRROR = 8u };

static void md_mh_coupling(MD_PM_T *s, uint32_t *work, int32_t mix[MD_MH_N], const uint32_t coeff[8])
{
    uint32_t *const pages = s->storage.state_words + 0x14;
    uint32_t *const history = s->storage.state_words + 0x1c;
    md_mh_delay_cell *const delay = (md_mh_delay_cell *)(void *)s->delay;
    static const unsigned capacities[4] = {
        MD_MH_TYPE == 70 ? 64u : 128u,
        MD_MH_TYPE == 70 ? 64u : 128u,
        64u,
        MD_MH_TYPE == 72 ? 256u : 64u,
    };
    unsigned offset = 0;
    const unsigned head = pages[0] & MD_MH_RING_MASK;
    md_mh_delay_cell *ring[4], *write[4];
    unsigned read[4], masks[4];
    md_mh_delay_cell discard[MD_MH_N];
    const int32_t leak = 16384 - (md_s(coeff[7]) >> 9);
    const int16_t gain = (int16_t)(md_s(coeff[0]) >> 9);
    const int16_t drive = (MD_MH_TYPE == 70 ? 0x59999a : 0x666666) >> 9;
    const int32_t wet = (MD_MH_TYPE == 70 ? 0x733333 : 0x7eb852) >> 9;
    const int16_t dry = (MD_MH_TYPE == 72 ? 0x400000 : 0xccccd) >> 9;
    for (unsigned lane = 0; lane < 4; ++lane) {
        const uint32_t page = pages[lane];
        const uint32_t at = (page & 0xffff00u) - 0x135600u;
        /* Bound each history by its longest legal read. The fourth HH
         * lane retains the preceding full turn when closure reads into
         * a write batch. All the other head-to-tap distances are >= 8. */
        const unsigned mask = capacities[lane] - 1;
        masks[lane] = mask;
        ring[lane] = at <= 768u ? delay + offset : 0;
        read[lane] = (page + coeff[2 + lane]) & mask;
        write[lane] = ring[lane] ? ring[lane] + (head & mask) : discard;
        offset += capacities[lane] + MD_MH_RING_MIRROR;
    }
    for (unsigned pass = 0; pass < MD_MH_N; pass += 8) {
        int16_t v[4][8];
        for (unsigned lane = 0; lane < 4; ++lane) {
            int16_t previous = (int16_t)(history[lane] >> 8);
            const md_mh_delay_cell *line = ring[lane];
            if (line) {
                const md_mh_delay_cell *taps = line + ((read[lane] + pass) & masks[lane]);
                for (unsigned i = 0; i < 8; i += 2) {
                    const int32_t first = taps[i], second = taps[i + 1];
                    v[lane][i] = previous;
                    v[lane][i + 1] = (int16_t)first;
                    previous = (int16_t)(second + ((leak * (first - second) + 4096) >> 13));
                }
            } else {
                for (unsigned i = 0; i < 8; ++i) {
                    v[lane][i] = previous;
                    previous = (int16_t)((leak * previous + 8192) >> 14);
                }
            }
            history[lane] = md_w24((int32_t)previous * 256);
        }
        for (unsigned i = 0; i < 8; ++i) {
            const unsigned j = pass + i;
            const int16_t input = (int16_t)(md_mh_value(work[j]) >> 8);
            const int32_t shared = input * drive;
            const int16_t a = v[0][i], b = v[1][i], c = v[2][i], d = v[3][i];
            const int32_t a_base = shared + gain * a;
            const int32_t b_base = shared - gain * b;
            const int32_t c_gain = gain * c;
            const int32_t d_gain = gain * d;
            mix[j] = md_q6_double_twice(wet * (c+d) + dry * input) >> 8;
            write[0][j] = md_mh_narrow(b_base + c_gain);
            write[1][j] = md_mh_narrow(a_base + d_gain);
            write[2][j] = md_mh_narrow(a_base - d_gain);
            write[3][j] = md_mh_narrow(b_base - c_gain);
        }
        /* The read can straddle the ring end. Mirror only the first eight
         * cells, immediately after their update and before the next pass. */
        if (!(head & 63u) && !pass) {
            for (unsigned lane = 0; lane < 4; ++lane) {
                if (ring[lane] && !(head & masks[lane]))
                    for (unsigned i = 0; i < MD_MH_RING_MIRROR; ++i)
                        ring[lane][masks[lane] + 1 + i] = ring[lane][i];
            }
        }
    }
    const unsigned next = (head + MD_MH_N) & MD_MH_RING_MASK;
    for (unsigned i = 0; i < 4; ++i) pages[i] = (pages[i] & 0xffff00u) | next;
}
#endif

#else
static void md_mh_coupling(MD_PM_T *s, uint32_t *work, int32_t mix[MD_MH_N], const uint32_t coeff[8])
{
    s->fraction[0] = coeff[0];
    for (unsigned i = 2; i < 6; ++i) s->fraction[i] = coeff[i];
    s->fraction[7] = coeff[7];
    unsigned source = 0, pass, i;
    const uint32_t delay_gain = MD_MH_TYPE == 70 ? 0x733333u : 0x7eb852u, excitation_gain = MD_MH_TYPE == 72 ? 0x400000u : 0xccccdu;
    s->fraction[6] = 0;
    for (pass = 0; pass < MD_MH_N / 8; ++pass) {
        metal_delay_read(s, s->storage.voice.page_a, s->storage.voice.page_d, s->fraction[2], s->fraction[5],
                         &s->storage.voice.delay_history_a, &s->storage.voice.delay_history_d, 0x89, 0xc9);
        metal_delay_read(s, s->storage.voice.page_c, s->storage.voice.page_b, s->fraction[4], s->fraction[3],
                         &s->storage.voice.delay_history_c, &s->storage.voice.delay_history_b, 0xc0, 0x80);
        /* The old loop wrote each mixed word one step later. Its leading
         * carry was read from, and written back to, the same slot. */
        for (i = 0; i < 8; ++i) {
            const int32_t sum = ((int32_t)(work[0xc9 + i] << 8) >> 2) + ((int32_t)(work[0xc0 + i] << 8) >> 2);
            mix[source + i] =
                md_sat((2 * md_ar2s(MD_EX((int32_t)delay_gain), sum, MD_EX((int32_t)excitation_gain),
                                           (int32_t)(work[source + i] << 8) >> 2) + 3) >> 7);
        }
        metal_delay_write(s, 0x80, 0xc0, source, &s->storage.voice.page_a, &s->storage.voice.page_d, 1);
        metal_delay_write(s, 0x89, 0xc9, source, &s->storage.voice.page_b, &s->storage.voice.page_c, 0);
        source += 8; s->fraction[6] = source;
    }
}
#endif
#if defined(MD_PI_METAL_DIRECT_FILTER) && defined(MD_PI_METAL_FREE_PULSE)
static void md_mh_pulse_tail(MD_PM_T *s, uint32_t *work, const int32_t row[4])
{
    const int32_t b=MD_EY(row[0]), a=(1<<29)+2*MD_EY(row[1]);
    int32_t previous = MD_EX(s->storage.voice.output_previous);
    int32_t word = MD_EX(s->storage.voice.output_history);
    uint32_t residue=(s->storage.voice.output_fraction & 0xffffffu)>>18;
    for (unsigned i=0; i<MD_MH_N; ++i) {
        const int32_t next=md_ar2s(previous,b,word,a)+(int32_t)residue;
        previous=word;
        word = md_q6_double_twice(next) & (int32_t)0xffffff00u;
        residue=(uint32_t)next&63u;
        if (i==MD_MH_N-2) s->fraction[MD_MH_N]=residue<<18;
        work[2+i] = (uint32_t)word;
    }
    work[MD_MH_N+2]=work[MD_MH_N+3]=0;
    s->storage.voice.output_previous = (uint32_t)previous >> 8;
    s->storage.voice.output_history = (uint32_t)word >> 8;
    s->storage.voice.output_fraction=residue<<18;
}
#endif
static void md_mh_output(MD_PM_T *s, uint32_t *work, uint32_t gain, const int32_t mix[MD_MH_N])
{
    const unsigned duration = (MD_MH_TYPE == 70 ? 16 : MD_MH_TYPE == 71 ? 6 : 8) / 2;
    uint32_t pulse = MD_MH_TYPE == 71 ? 0x333333u : 0x666666u, coeff[5], *f = s->fraction;
    const unsigned row = 4 * s->storage.voice.brightness;
    unsigned i;
    if (MD_MH_TYPE == 72 ? s->storage.voice.gate != 0x7fffff : !s->storage.voice.gate) pulse = 0;
    const int32_t *filter_row = md_mh_rows_a[MD_MH_TYPE == 72 ? 127u : s->storage.voice.brightness & 127u];
#if defined(MD_PI_METAL_DIRECT_FILTER) && defined(MD_PI_METAL_FREE_PULSE)
    if (!pulse && !(s->storage.voice.output_input | s->storage.voice.output_input_previous)) {
        md_mh_pulse_tail(s, work, filter_row);
    } else
#endif
    {
    for (i = 0; i < MD_MH_N; ++i) work[4 + i] = i < duration ? md_mh_sample((int32_t)pulse) : 0;
    work[0] = md_mh_sample(md_s(s->storage.voice.output_previous)); work[1] = md_mh_sample(md_s(s->storage.voice.output_history));
    work[2] = md_mh_sample(md_s(s->storage.voice.output_input_previous)); work[3] = md_mh_sample(md_s(s->storage.voice.output_input));
    md_mh_curve(s, MD_MH_TYPE == 72 ? 508 : row, 0, coeff);
    coeff[2] = md_w24(md_sat(md_mh_mul(md_s(gain), md_s(coeff[2]))));
    coeff[3] = md_w24(md_sat(md_mh_mul(md_s(gain), md_s(coeff[3]))));
    s->storage.voice.output_input = md_w24(md_mh_value(work[4 + MD_MH_N - 1])); s->storage.voice.output_input_previous = md_w24(md_mh_value(work[4 + MD_MH_N - 2]));
    md_mh_filter(s, work, 0, &s->storage.voice.output_history, &s->storage.voice.output_fraction, &s->storage.voice.output_previous, coeff,
                 filter_row);
    }
    int32_t previous = md_s(f[0x1ff]);
    for (i = 0; i < MD_MH_N; ++i) {
        const int32_t current = md_sat(2 * (mix[i] + md_mh_value(work[4 + i])));
#if !defined(MD_ST_TARGET) || defined(MD_ST_NO_NATIVE)
        s->block[2 * i] = (uint32_t)((previous + current) >> 1);
#endif
        s->block[2 * i + 1] = (uint32_t)(current);
        previous = current;
    }
    f[0x1ff] = md_w24(previous);
    s->storage.voice.gate = 0;
}
