/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_EFM_KNOB_H
#define MD_EFM_KNOB_H
/* Published controls are finite binary32 values between 0 and 127.
 * Recover the truncated knob directly on the CPU without an FPU. */
static inline unsigned md_efm_knob(float value)
{
    union { float value; uint32_t word; } bits = { .value = value };
    const unsigned exponent = bits.word >> 23;
    if (exponent < 127u) return 0;
    return ((bits.word & 0x7fffffu) | 0x800000u) >> (150u - exponent);
}
#endif
