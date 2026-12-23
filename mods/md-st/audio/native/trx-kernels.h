/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_TRX_KERNELS_H
#define MD_TRX_KERNELS_H
#include "../voices/md-types.h"
struct md_trx_edges {
    uint32_t mask;
    int32_t value;
    int32_t changes[32];
};
void md_trx_metal_prepare(struct md_trx_edges *edges, uint32_t cursors[6],
                         int32_t value, const int32_t rises[6]);
/* the low-pass alone on an even number of words, its coefficients as the EMAC reads
 * them (MD_EY) */
void md_trx_lowpass_run(uint32_t *buffer, uint32_t history[4], int32_t cs, int32_t cf, int32_t cg, const uint32_t *end);
void md_trx_lowpass(uint32_t *buffer, uint32_t history[4], int32_t square, int32_t feedback, int32_t feed);
void md_trx_cascade(const uint32_t *input, uint32_t *output, uint32_t history[6],
                    int32_t square, int32_t feedback, unsigned exact);
void md_trx_difference(const uint32_t *input, uint32_t *output, uint32_t history[4],
                       int32_t square, int32_t feedback);
#endif
