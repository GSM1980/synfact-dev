/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_PI_BOOT_H
#define MD_PI_BOOT_H
#include "../voices/md-types.h"

/* Load the nonzero part of the shared PI boot image after clearing state.
 * The points are unsigned 24-bit words. Their signed differences and all
 * three intermediate products fit in 32 bits. */
static inline void md_pi_load_boot(uint32_t *work, uint32_t *fraction,
                                  const uint32_t *points)
{
    work[0] = 0xfffcdbu;
    work[1] = 0x323u;
    fraction[0] = 0x405218u;
    fraction[1] = 0xbf1c44u;
    fraction[320] = 0x100u;
    fraction[321] = 0x800u;
    uint32_t *out = fraction + 355;
    for (unsigned i = 0; i < 39; ++i, out += 4) {
        const int32_t first = (int32_t)points[i];
        const int32_t delta = (int32_t)points[i + 1] - first;
        out[0] = (uint32_t)first;
        out[1] = (uint32_t)(first + delta / 4);
        out[2] = (uint32_t)(first + delta / 2);
        out[3] = (uint32_t)(first + 3 * delta / 4);
    }
    out[0] = points[39];
}
#endif
