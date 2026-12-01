/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_TRX_OUTPUT_H
#define MD_TRX_OUTPUT_H

/* The target reads a complete block in place. Its PCM packing reads the
 * signed low 24 bits directly. Keep signed copies for partial readers. */
static inline void md_trx_output(int32_t *out, const uint32_t block[32],
                                 unsigned pos, unsigned count, unsigned audible)
{
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
    if (!pos && out == (const int32_t *)(const void *)block && audible) return;
#endif
    if (audible) {
        for (unsigned i = 0; i < count; ++i) out[i] = md_s(block[pos+i]);
    } else {
        for (unsigned i = 0; i < count; ++i) out[i] = 0;
    }
}
#endif
