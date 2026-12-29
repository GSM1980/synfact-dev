/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pi_metal_kernels.h"
#if defined(__GNUC__) && (defined(__mcoldfire__) || defined(__mcfv4__))
#pragma GCC optimize ("O2", "no-peel-loops", "no-unroll-loops", "no-tree-loop-distribute-patterns")
#endif
#define MD_MH_ROWS_SCOPE
#include "pi_metal_half_rows.h"

#ifdef MD_EMAC
#define MD_MH_N 16u

static inline int32_t md_mh_noise_sample(uint32_t *out, uint32_t noise, uint32_t next_noise,
                                         int32_t envelope, int32_t step, int32_t limit,
                                         int32_t decay)
{
    if ((int32_t)next_noise > limit) envelope += step;
    /* The reset, trigger and closure paths supply nonnegative excitation
     * and decay. The positive gain cannot overflow the noise product. */
    const int32_t word = envelope > 0x7fffff ? 0x7fffff : envelope;
    const int32_t sample = md_ar1s((int32_t)noise, MD_EY(word));
    *out = ((uint32_t)sample & ~63u) << 2;
    return md_ar1s(MD_EX(word), decay) >> 6;
}
void md_pi_metal_excitation(md_pi_metal_words *state, uint32_t fraction[1024],
                           uint32_t *work, uint32_t increment, uint32_t threshold, unsigned type)
{
    int32_t envelope = md_s(state->excitation_envelope);
    const uint32_t d = state->excitation_decay;
    const int32_t decay = MD_EY(md_s(md_mh_product24(d, d)));
    const int32_t step = md_sat(2 * md_s(increment));
    const int32_t limit = MD_EX(threshold);
    uint32_t a = state->noise_a << 8, b = state->noise_b << 8;
    /* HH reads its ninth pair's first word before consuming the first
     * eight pairs. Take the same word by advancing the recurrence. */
    uint32_t noise = type == 72 ? 987u * a + 1597u * b : fraction[MD_MH_N] << 8;
    uint32_t *out = work + 8;
    for (unsigned i = 0; i < MD_MH_N; i += 2) {
        a += b;
        envelope = md_mh_noise_sample(out+i, noise, b, envelope, step, limit, decay);
        envelope = md_mh_noise_sample(out+i+1, b, a, envelope, step, limit, decay);
        noise = a;
        b += a;
    }
    if (type == 72) {
        fraction[16] = b >> 8;
        a += b;
        fraction[17] = a >> 8;
        b += a;
        if ((int32_t)noise >= MD_EX(0x79999a)) envelope = md_sat(envelope + 0x333333);
    }
    state->noise_a = b >> 8;
    state->noise_b = a >> 8;
    state->excitation_envelope = (uint32_t)envelope;
}

static inline uint32_t md_mh_envelope_product(int32_t gain, uint32_t sample)
{
    return (uint32_t)md_q6_double_twice(md_ar1s((int32_t)sample, MD_EY(gain))) & 0xffffff00u;
}

void md_pi_metal_amplitude(md_pi_metal_words *state, uint32_t *work, unsigned type)
{
    uint32_t *w = work;
    int32_t running = md_s(state->amplitude), gain = running;
    uint32_t product = md_mh_envelope_product(gain, w[0]);
    uint32_t next = w[1];
    unsigned i;
    if (state->attack_gate) {
        const int32_t step = 2 * md_s(state->attack_gate);
        running += step;
        for (i = 0; i < MD_MH_N - 1; ++i) {
            w[i] = product;
            product = md_mh_envelope_product(gain, next);
            next = w[i + 2];
            gain = md_sat(running);
            running += step;
        }
        w[MD_MH_N - 1] = product;
        state->amplitude = md_w24(md_sat(running));
        if (running >= 0x7fffff) state->attack_gate = 0;
    } else {
        uint32_t decay = state->decay;
        if (md_s(state->ring_amplitude) < 84)
            decay = type == 72 ? 0x7f8d50u : 0x666666u;
        const int32_t d = md_sat(md_mul_shift_exact(md_s(decay), md_s(decay), 23));
        const int32_t coefficient = MD_EY(d);
        /* The old pipeline applied each decay step to two consecutive
         * samples. The rounded product is the same for both updates. */
        for (i = 0; i < MD_MH_N; i += 2) {
            w[i] = md_mh_envelope_product(gain, w[i]);
            w[i + 1] = md_mh_envelope_product(gain, w[i + 1]);
            gain = md_ar1s(MD_EX(gain), coefficient) >> 6;
        }
        state->amplitude = md_w24(gain);
    }
}
typedef int16_t md_mh_delay_cell __attribute__((may_alias));

/* Use all four accumulators for the feedback matrix. Each 16-bit gain
 * is doubled so the fractional long read gives four times the integer
 * product. Overflow on that read implements the former pair of SATS. */
struct md_mh_mac_state {
    uint32_t mode, acc0, acc1, acc2, acc3, ext01, ext23;
};

static inline void md_mh_matrix_begin(struct md_mh_mac_state *saved)
{
    const uint32_t integer = 0, saturated_fractional = 0xa0;
    int32_t discard;
    __asm__ volatile (
        "move.l %%macsr,%[mode]\n\tmove.l %[integer],%%macsr\n\t"
        "move.l %%acc0,%[a]\n\tmove.l %%acc1,%[b]\n\t"
        "move.l %%acc2,%[c]\n\tmove.l %%acc3,%[d]\n\t"
        "move.l %%accext01,%[e]\n\tmove.l %%accext23,%[f]\n\t"
        "move.l %[fractional],%%macsr\n\t"
        "movclr.l %%acc0,%[discard]\n\tmovclr.l %%acc1,%[discard]\n\t"
        "movclr.l %%acc2,%[discard]\n\tmovclr.l %%acc3,%[discard]"
        : [mode] "=&r" (saved->mode), [a] "=&r" (saved->acc0), [b] "=&r" (saved->acc1),
          [c] "=&r" (saved->acc2), [d] "=&r" (saved->acc3), [e] "=&r" (saved->ext01),
          [f] "=&r" (saved->ext23), [discard] "=&d" (discard)
        : [integer] "d" (integer), [fractional] "d" (saturated_fractional));
}

static inline void md_mh_matrix_end(const struct md_mh_mac_state *saved)
{
    const uint32_t integer = 0;
    __asm__ volatile (
        "move.l %[integer],%%macsr\n\t"
        "move.l %[a],%%acc0\n\tmove.l %[b],%%acc1\n\t"
        "move.l %[c],%%acc2\n\tmove.l %[d],%%acc3\n\t"
        "move.l %[e],%%accext01\n\tmove.l %[f],%%accext23\n\t"
        "move.l %[mode],%%macsr"
        : : [mode] "r" (saved->mode), [a] "r" (saved->acc0), [b] "r" (saved->acc1),
            [c] "r" (saved->acc2), [d] "r" (saved->acc3), [e] "r" (saved->ext01),
            [f] "r" (saved->ext23), [integer] "d" (integer));
}

static __attribute__((noinline)) void md_mh_matrix(const uint32_t *input, int32_t *mix,
        const int16_t *taps, md_mh_delay_cell *out0, md_mh_delay_cell *out1,
        md_mh_delay_cell *out2, md_mh_delay_cell *out3, int32_t gain, int32_t drive,
        int32_t wet, int32_t dry)
{
    unsigned remaining = 8;
    int32_t x, t, c, d;
    __asm__ volatile (
        "1: move.l (%[input])+,%[x]\n\t"
        "mac.w %[x]u,%[drive]l,%%acc0\n\t"
        "move.l %%acc0,%%acc1\n\t"
        "move.w 16(%[taps]),%[t]\n\tmsac.w %[t]l,%[gain]l,%%acc0\n\t"
        "move.w 0(%[taps]),%[t]\n\tmac.w %[t]l,%[gain]l,%%acc1\n\t"
        "move.l %%acc0,%%acc3\n\tmove.l %%acc1,%%acc2\n\t"
        "move.w 32(%[taps]),%[c]\n\tmove.w 48(%[taps]),%[d]\n\t"
        "mac.w %[c]l,%[gain]l,%%acc0\n\tmac.w %[d]l,%[gain]l,%%acc1\n\t"
        "msac.w %[d]l,%[gain]l,%%acc2\n\tmsac.w %[c]l,%[gain]l,%%acc3\n\t"
        "movclr.l %%acc0,%[t]\n\tswap %[t]\n\tmove.w %[t],(%[out0])+\n\t"
        "movclr.l %%acc1,%[t]\n\tswap %[t]\n\tmove.w %[t],(%[out1])+\n\t"
        "movclr.l %%acc2,%[t]\n\tswap %[t]\n\tmove.w %[t],(%[out2])+\n\t"
        "movclr.l %%acc3,%[t]\n\tswap %[t]\n\tmove.w %[t],(%[out3])+\n\t"
        "mac.w %[c]l,%[wet]l,%%acc0\n\tmac.w %[d]l,%[wet]l,%%acc0\n\t"
        "mac.w %[x]u,%[dry]l,%%acc0\n\tmovclr.l %%acc0,%[t]\n\t"
        "asr.l #8,%[t]\n\tmove.l %[t],(%[mix])+\n\t"
        "addq.l #2,%[taps]\n\tsubq.l #1,%[remaining]\n\tbne.w 1b"
        : [input] "+&a" (input), [mix] "+&a" (mix), [taps] "+&a" (taps),
          [out0] "+&a" (out0), [out1] "+&a" (out1), [out2] "+&a" (out2),
          [out3] "+&a" (out3), [remaining] "+m" (remaining),
          [x] "=&d" (x), [t] "=&d" (t), [c] "=&d" (c), [d] "=&d" (d)
        : [gain] "d" (gain), [drive] "d" (drive), [wet] "d" (wet), [dry] "d" (dry)
        : "cc", "memory");
}

enum { MD_MH_RING_MASK = 255u, MD_MH_RING_MIRROR = 8u };

/* Eight taps, two at a time: the loop md_pi_metal_coupling keeps in C below. The
 * last tap leaked and the new one change registers, so that neither is moved. */
static inline int32_t md_mh_leak8(int16_t *out, const md_mh_delay_cell *taps, int32_t previous, int32_t leak)
{
    int32_t first, second;
    __asm__ (
        ".rept 2\n\t"
        "mvs.w (%[taps])+,%[first]\n\tmvs.w (%[taps])+,%[second]\n\t"
        "move.w %[previous],(%[out])+\n\tmove.w %[first],(%[out])+\n\t"
        "sub.l %[second],%[first]\n\tmuls.l %[leak],%[first]\n\tadd.l %[half],%[first]\n\t"
        "asr.l %[shift],%[first]\n\tadd.l %[second],%[first]\n\t"
        "mvs.w (%[taps])+,%[previous]\n\tmvs.w (%[taps])+,%[second]\n\t"
        "move.w %[first],(%[out])+\n\tmove.w %[previous],(%[out])+\n\t"
        "sub.l %[second],%[previous]\n\tmuls.l %[leak],%[previous]\n\tadd.l %[half],%[previous]\n\t"
        "asr.l %[shift],%[previous]\n\tadd.l %[second],%[previous]\n\t.endr"
        : [taps] "+&a" (taps), [out] "+&a" (out), [previous] "+&d" (previous),
          [first] "=&d" (first), [second] "=&d" (second)
        : [leak] "d" (leak), [half] "r" (4096), [shift] "d" (13) : "cc", "memory");
    return previous;
}

void md_pi_metal_coupling(uint32_t pages[4], uint32_t history[4], uint32_t delay_words[1024],
                         const uint32_t *work, int32_t mix[16], const uint32_t coeff[8], unsigned type)
{
    md_mh_delay_cell *const delay = (md_mh_delay_cell *)(void *)delay_words;
    const unsigned capacities[4] = {
        type == 70 ? 64u : 128u,
        type == 70 ? 64u : 128u,
        64u,
        type == 72 ? 256u : 64u,
    };
    unsigned offset = 0;
    const unsigned head = pages[0] & MD_MH_RING_MASK;
    md_mh_delay_cell *ring[4], *write[4];
    unsigned read[4], masks[4];
    md_mh_delay_cell discard[MD_MH_N];
    const int32_t leak = 16384 - (md_s(coeff[7]) >> 9);
    const int16_t gain = (int16_t)(md_s(coeff[0]) >> 9);
    const int16_t drive = (type == 70 ? 0x59999a : 0x666666) >> 9;
    const int32_t wet = (type == 70 ? 0x733333 : 0x7eb852) >> 9;
    const int16_t dry = (type == 72 ? 0x400000 : 0xccccd) >> 9;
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
    struct md_mh_mac_state saved;
    md_mh_matrix_begin(&saved);
    for (unsigned pass = 0; pass < MD_MH_N; pass += 8) {
        int16_t v[4][8];
        for (unsigned lane = 0; lane < 4; ++lane) {
            int16_t previous = (int16_t)(history[lane] >> 8);
            const md_mh_delay_cell *line = ring[lane];
            if (line) {
                const md_mh_delay_cell *taps = line + ((read[lane] + pass) & masks[lane]);
#if defined(__mcoldfire__) && !defined(MD_ST_NO_NATIVE)
                previous = (int16_t)md_mh_leak8(v[lane], taps, previous, leak);
#else
                for (unsigned i = 0; i < 8; i += 2) {
                    const int32_t first = taps[i], second = taps[i + 1];
                    v[lane][i] = previous;
                    v[lane][i + 1] = (int16_t)first;
                    previous = (int16_t)(second + ((leak * (first - second) + 4096) >> 13));
                }
#endif
            } else {
                for (unsigned i = 0; i < 8; ++i) {
                    v[lane][i] = previous;
                    previous = (int16_t)((leak * previous + 8192) >> 14);
                }
            }
            history[lane] = md_w24((int32_t)previous * 256);
        }
        md_mh_matrix(work + pass, mix + pass, &v[0][0], write[0] + pass, write[1] + pass,
                     write[2] + pass, write[3] + pass, 2 * gain, 2 * drive, 2 * wet, 2 * dry);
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
    md_mh_matrix_end(&saved);
    const unsigned next = (head + MD_MH_N) & MD_MH_RING_MASK;
    for (unsigned i = 0; i < 4; ++i) pages[i] = (pages[i] & 0xffff00u) | next;
}
#endif
