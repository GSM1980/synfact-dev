/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../voices/md-native.h"

/* RC, CC and HH share this biquad to keep one copy hot in AUDIO. */
#define MD_MH_N 16u
static inline int32_t md_mh_scale16(int32_t x, int32_t k16)   /* x * k / 2^16, |k| < 2^20 */
{
    return (int32_t)(((x >> 7) * (k16 >> 3)) >> 6);
}
static void md_mh_coeffs(const uint32_t coeff[5], const int32_t row[4], int32_t out[5])
{
    const int32_t c2 = md_s(coeff[2]);
    const int32_t c2h = row[2] ? md_sat(md_mh_scale16(c2, row[2])) : 0;
    const int32_t c3h = md_sat(md_mh_scale16(row[2] ? c2 : md_s(coeff[3]), row[3]));
    out[0] = MD_EY(row[0]); out[1] = MD_EY(row[1]); out[2] = MD_EY(c2h); out[3] = MD_EY(c3h); out[4] = out[2];
}
/* the struct filter (pi_metal.c part 0) over 16 samples with the half-rate coefficients */
static inline int32_t md_mh_filter_step(const uint32_t **input, int32_t *x0, int32_t *x1,
                                       int32_t prior, int32_t word, int32_t b,
                                       int32_t a, int32_t z0, int32_t z1)
{
    int32_t x2, next;
#ifdef MD_EMAC
    const uint32_t *p = *input;
    __asm__ volatile (
        "mac.l %[prior],%[b],(%[input])+,%[x2],%%acc0\n\t"
        "mac.l %[word],%[a],%%acc0"
        : [input] "+a" (p), [x2] "=&d" (x2)
        : [prior] "r" (prior), [b] "r" (b), [word] "r" (word), [a] "r" (a)
        : "memory");
    *input = p;
    x2 >>= 2;
    const int32_t paired = *x0 + x2;
    __asm__ volatile (
        "mac.l %[z0],%[paired],%%acc0\n\t"
        "mac.l %[z1],%[x1],%%acc0\n\t"
        "movclr.l %%acc0,%[next]"
        : [next] "=d" (next)
        : [z0] "r" (z0), [paired] "r" (paired), [z1] "r" (z1), [x1] "r" (*x1));
#else
    x2 = (int32_t)*(*input)++ >> 2;
    next = md_ar4s(prior, b, word, a, z0, *x0 + x2, z1, *x1);
#endif
    *x0 = *x1;
    *x1 = x2;
    return next;
}

void md_pi_metal_filter(uint32_t *w, uint32_t *history, uint32_t *fraction,
                        uint32_t *previous, const uint32_t coeff[5],
                        const int32_t row[4], uint32_t *carry)
{
    int32_t k[5];
    md_mh_coeffs(coeff, row, k);
    const int32_t b = k[0], a = ((int32_t)1 << 29) + 2*k[1];
    const int32_t z0 = (int32_t)((uint32_t)k[2] << 2);
    const int32_t z1 = (int32_t)((uint32_t)k[3] << 2);
    int32_t prior = (int32_t)w[0], word = (int32_t)w[1];
    int32_t x0 = (int32_t)w[2] >> 2, x1 = (int32_t)w[3] >> 2;
    const uint32_t *input = w + 4;
    uint32_t residue = (*fraction & 0xffffffu) >> 18;

    /* Only the output filter's penultimate residue crosses into the
     * next block. Its body-filter predecessors' writes were overwritten. */
    for (unsigned i = 0; i < MD_MH_N - 1; ++i) {
        const int32_t next = md_mh_filter_step(&input,&x0,&x1,prior,word,b,a,z0,z1) + (int32_t)residue;
        residue = (uint32_t)next & 63u;
        prior = word;
        word = md_q6_double_twice(next) & (int32_t)0xffffff00u;
        w[i + 2] = (uint32_t)word;
    }
    if (carry) *carry = residue << 18;
    const int32_t end = md_mh_filter_step(&input,&x0,&x1,prior,word,b,a,z0,z1) + (int32_t)residue;
    w[MD_MH_N + 1] = (uint32_t)md_q6_double_twice(end) & 0xffffff00u;
    *history = w[MD_MH_N + 1] >> 8;
    *previous = (uint32_t)word >> 8;
    *fraction = ((uint32_t)end & 63u) << 18;
}
