/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_PI_DRUM_MODES_H
#define MD_PI_DRUM_MODES_H
#include "../voices/md-native.h"

void md_pi_drum_modes(uint32_t history[8][3], const int32_t coefficients[8][3],
                      uint32_t *previous, uint32_t block[32],
                      const int32_t drive[8], int32_t bus[8]);
#endif
