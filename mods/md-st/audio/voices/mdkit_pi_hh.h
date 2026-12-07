/* SPDX-License-Identifier: CC0-1.0
 * PI-HH standalone synthesis voice.
 
 * Synfact: generated from mdkit/src/pi/hh by tools/md_port.py; do not edit.
 * The changes are listed there, and marked "Synfact" here.
 */
#ifndef MDKIT_PI_HH_H
#define MDKIT_PI_HH_H
#include "md-types.h"
#include "mdkit_voice.h"
#include "md-pi-metal.h"
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
#include "../native/pi_play_clock.h"
typedef md_pi_play_events mdkit_pi_hh_events;
#else
typedef struct { uint32_t queued[8], last_raw[8]; unsigned targets, trigger, triggered; } mdkit_pi_hh_events;
#endif
typedef struct { uint32_t work[512], fraction[512], history[8][3]; } mdkit_pi_hh_modal;
typedef md_pi_metal_words mdkit_pi_hh_state_words;
typedef union { mdkit_pi_hh_state_words voice; uint32_t state_words[64]; } mdkit_pi_hh_storage;
typedef struct mdkit_pi_hh {
 mdkit_control_clock clock; mdkit_pi_hh_events events; unsigned pos, machine;
 mdkit_pi_hh_storage storage; uint32_t work[1024], fraction[1024], delay[1024] /* Synfact: the words at 0x135600 the voice uses */, block[32];
} mdkit_pi_hh;
enum { MDKIT_PI_HH_PTCH, MDKIT_PI_HH_DEC, MDKIT_PI_HH_CLSN, MDKIT_PI_HH_RING, MDKIT_PI_HH_AG, MDKIT_PI_HH_AU, MDKIT_PI_HH_BR, MDKIT_PI_HH_CLOS, MDKIT_PI_HH_CONTROLS };
extern const mdkit_voice mdkit_voice_pi_hh;
/* Synfact: the 24-bit words, sign-extended, at 44.1 kHz */
void md_st_pi_hh_render_words(void *state, int32_t *out, unsigned frames);
#endif
