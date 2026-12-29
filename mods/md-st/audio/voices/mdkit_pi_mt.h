/* SPDX-License-Identifier: CC0-1.0
 * PI-MT standalone synthesis voice.
 
 * Synfact: generated from mdkit/src/pi/mt by tools/md_port.py; do not edit.
 * The changes are listed there, and marked "Synfact" here.
 */
#ifndef MDKIT_PI_MT_H
#define MDKIT_PI_MT_H
#include "md-types.h"
#include "mdkit_voice.h"
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
#include "../native/pi_play_clock.h"
typedef md_pi_play_events mdkit_pi_mt_events;
#else
typedef struct { uint32_t queued[8], last_raw[8]; unsigned targets, trigger, triggered; } mdkit_pi_mt_events;
#endif
typedef struct { uint32_t work[512], fraction[512], history[8][3]; } mdkit_pi_mt_modal;
typedef struct mdkit_pi_mt {
 mdkit_control_clock clock; mdkit_pi_mt_events events; mdkit_pi_mt_modal body; unsigned pos, variant;
 uint32_t parameters[8], excitation_slow, excitation_fast, phase_hi, phase_lo, source_filter;
 uint32_t delay_position[3], delay_filter[3], delay_x[2][512], delay_y[512];
 uint32_t feedback, feedback_previous, noise_a, noise_b, rattle_threshold, rattle_gate, rattle_tension, noise_filter;
 uint32_t block[32];
 uint32_t table_key[3], tables[24];   /* Synfact: valid, POS, TUNE; the words (native/pi_mt_block.c) */
 uint32_t quarter_key[3];
 int32_t quarter_coefficients[8][3];
 int32_t quarter_tail[2];   /* Synfact: the two words before work[0x7f] (native/pi_quarter_out.h) */
} mdkit_pi_mt;
enum { MDKIT_PI_MT_PTCH, MDKIT_PI_MT_DEC, MDKIT_PI_MT_HARD, MDKIT_PI_MT_HAMR, MDKIT_PI_MT_TUNE, MDKIT_PI_MT_DAMP, MDKIT_PI_MT_SIZE, MDKIT_PI_MT_POS, MDKIT_PI_MT_CONTROLS };
extern const mdkit_voice mdkit_voice_pi_mt;
/* Synfact: the 24-bit words, sign-extended, at 44.1 kHz */
void md_st_pi_mt_render_words(void *state, int32_t *out, unsigned frames);
#endif
