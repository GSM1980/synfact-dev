/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_PI_PLAY_CLOCK_H
#define MD_PI_PLAY_CLOCK_H
#include "../voices/mdkit_voice.h"

typedef struct {
    uint32_t queued[8], last_raw[8];
    unsigned targets, trigger, triggered;
} md_pi_play_events;

unsigned md_pi_play_boundary(mdkit_control_clock *clock, md_pi_play_events *events);
#endif
