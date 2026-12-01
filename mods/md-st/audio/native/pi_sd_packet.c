/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/pi_sd_packet.c - PI-SD's mdkit_pi_sd_packet with the integer clock
 * (native/pi_clock.c): (unsigned)(128.0f * k[i]) is the stored integer. The
 * knob each word reads is mdkit's (mdkit/src/pi/sd/mdkit_pi_sd.c).
 */
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
#include "pi_sd_knobs.h"
#endif
static void mdkit_pi_sd_packet(const float k[8], uint32_t out[8])
{
    const md_pclock_u32 *q = (const md_pclock_u32 *)(const void *)k;

#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
    if (!((q[0] | q[1] | q[2] | q[7] | q[4] | q[5] | q[6] | q[3]) & 127u)) {
        out[0] = mdkit_pi_sd_word0_knob[q[0] >> 7];
        out[1] = mdkit_pi_sd_word1_knob[q[1] >> 7];
        out[2] = mdkit_pi_sd_word2_knob[q[2] >> 7];
        out[3] = mdkit_pi_sd_word3_knob[q[7] >> 7];
        out[4] = mdkit_pi_sd_word4_knob[q[4] >> 7];
        out[5] = mdkit_pi_sd_word5_knob[q[5] >> 7];
        out[6] = mdkit_pi_sd_word6_knob[q[6] >> 7];
        out[7] = mdkit_pi_sd_word7_knob[q[3] >> 7];
        return;
    }
#endif

    out[0] = mdkit_pi_sd_word0(q[0]);
    out[1] = mdkit_pi_sd_word1(q[1]);
    out[2] = mdkit_pi_sd_word2(q[2]);
    out[3] = mdkit_pi_sd_word3(q[7]);
    out[4] = mdkit_pi_sd_word4(q[4]);
    out[5] = mdkit_pi_sd_word5(q[5]);
    out[6] = mdkit_pi_sd_word6(q[6]);
    out[7] = mdkit_pi_sd_word7(q[3]);
}
