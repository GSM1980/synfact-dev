/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_PI_DELAY_WORD_H
#define MD_PI_DELAY_WORD_H
/* The three delay rings retain the high sixteen bits of a 24-bit sample. */
typedef int16_t md_pi_delay_word __attribute__((may_alias));
static inline md_pi_delay_word md_pi_delay_pack(int32_t q6)
{
    return (md_pi_delay_word)(md_q6_double_twice(q6 + 8192) >> 16);
}
static inline int32_t md_pi_delay_read(md_pi_delay_word sample)
{
    return (int32_t)sample * 256;
}
#endif
