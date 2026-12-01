/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_EFM_RESONANCE_H
#define MD_EFM_RESONANCE_H
#include "../voices/md-native.h"

#ifdef MD_EMAC
/* The history is the first product. Read it before adding the feedback.
 * Keep the floor convention selected by MD_AP_MID. When the exact floor
 * is required, recover the low products only on the guard-bit boundary. */
static inline int32_t md_efm_resonator(int32_t input, int32_t gain, int32_t previous,
                                       int32_t coefficient, int32_t *history, unsigned rounded)
{
    const int32_t old = *history;
    int32_t first, sum;
    __asm__ volatile (
        "mac.l %[x],%[g],%%acc0\n\tmove.l %%acc0,%[first]\n\t"
        "mac.l %[p],%[c],%%acc0\n\tmovclr.l %%acc0,%[sum]"
        : [first] "=&r" (first), [sum] "=&r" (sum)
        : [x] "r" (input), [g] "r" (gain), [p] "r" (previous), [c] "r" (coefficient));
    *history = first >> 6;
    if (rounded) {
        sum += 32;
    }
#ifndef MD_AP_MID
    else if (__builtin_expect((sum & 63) == 63, 0)) {
        const uint32_t low = md_low32(input >> 8, gain >> 6) + md_low32(previous >> 8, coefficient >> 6);
        sum += (int32_t)((low - ((uint32_t)sum << 17)) >> 17);
    }
#endif
    return md_trx_sat((sum >> 6) - old);
}
#endif
#endif
