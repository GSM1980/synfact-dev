/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_PI_METAL_KERNELS_H
#define MD_PI_METAL_KERNELS_H
#include "../voices/md-native.h"
#include "../voices/md-pi-metal.h"

extern const int32_t md_mh_rows_a[128][4];
extern const int32_t md_mh_rows_b[128][4];

static inline uint32_t md_mh_product24(uint32_t x, uint32_t y)
{
    return md_w24(md_sat(md_mul_shift_exact(md_s(x), md_s(y), 23)));
}

void md_pi_metal_excitation(md_pi_metal_words *state, uint32_t fraction[1024],
                           uint32_t *work, uint32_t increment, uint32_t threshold, unsigned type);
void md_pi_metal_amplitude(md_pi_metal_words *state, uint32_t *work, unsigned type);
void md_pi_metal_coupling(uint32_t pages[4], uint32_t history[4], uint32_t delay_words[1024],
                         const uint32_t *work, int32_t mix[16], const uint32_t coeff[8], unsigned type);
#endif
