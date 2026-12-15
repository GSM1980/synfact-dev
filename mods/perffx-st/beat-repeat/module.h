/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SYNFACT_PERFFX_REPEAT_MODULE_H
#define SYNFACT_PERFFX_REPEAT_MODULE_H

#include "engine.h"

void br_init(void (*replace)(void));
void br_audio(int *pcm);
void br_physical_begin(void);
void br_physical_output(int *codec, const int *pcm);
void br_physical_restore(void);
void br_record(int on);         /* UI: record idle blocks only while on; on starts the ring over */
unsigned int br_ready(unsigned int width);   /* the history recorded, 0..width (width at a bar) */
/* hot.s: the same four entries, which return at once on an idle block. */
void br_hot_begin(void);
void br_hot_audio(int *pcm);
void br_hot_output(int *codec, const int *pcm);
void br_hot_restore(void);

#endif
