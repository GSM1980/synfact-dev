/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_PI_QUARTER_H
#define MD_PI_QUARTER_H
#include "../voices/md-native.h"

void md_pi_quarter_prepare(const uint32_t *fraction, unsigned skip, int32_t coefficients[8][3]);
void md_pi_quarter_modes(uint32_t history[8][3], unsigned skip, const int32_t coefficients[8][3],
                         const int32_t in[8], int32_t bus[8]);
#endif
