/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/pi_quarter_out.h - PI-BD, MT and ML's output words (MD 0.4.2).
 * Their bodies run at a quarter of 44.1 kHz (MD_PI_BODY_QUARTER). md_render used
 * to draw straight lines between those words at 11,025 Hz, and PI-BD sharpened
 * them (the edge of MD_PI_AIR): both left images of the voice at 11,025 Hz less
 * and plus its partials, 15 to 35 dB above what mdkit has there (heard as a hiss
 * that follows the pitch). Each word now gets a midpoint from the four words
 * around it, (-1, 9, 9, -1) / 16 (the cubic through them), and md_render draws
 * its lines at 22,050 Hz: those images fall under mdkit's own top. The output is
 * one quarter-rate word (91 us) later. *last is the word the block ends on (24
 * bits, as the voice's work word keeps it), tail[] the two before it.
 */
#ifndef MD_PI_QUARTER_OUT_H
#define MD_PI_QUARTER_OUT_H
static inline void md_pi_quarter_out(uint32_t *block, const int32_t *words, uint32_t *last, int32_t *tail)
{
    int32_t a = tail[0], b = tail[1], c = md_s(*last);
    for (unsigned j = 0; j < 8; ++j) {
        const int32_t d = words[j];
        const int32_t mid = md_sat((9 * (b + c) - a - d + 8) >> 4);
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
        block[4*j+1] = (uint32_t)mid;   /* md_render reads the odd words (MD_RATE_HALF) */
        block[4*j+3] = (uint32_t)c;
#else
        block[4*j] = (uint32_t)((b + mid) >> 1);   /* whole words: MD_PI_PCM reads them as they are */
        block[4*j+1] = (uint32_t)mid;
        block[4*j+2] = (uint32_t)((mid + c) >> 1);
        block[4*j+3] = (uint32_t)c;
#endif
        a = b; b = c; c = d;
    }
    tail[0] = a; tail[1] = b; *last = md_w24(c);
}
#endif
