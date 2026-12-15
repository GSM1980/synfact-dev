/* SPDX-License-Identifier: GPL-2.0-or-later
 * MASHUP's arrow sets, saved with each pattern's Kit (kitsets.c).
 *
 * An encoded Kit slot (1600h bytes) holds the native record in [0, 14d2h),
 * LFO3's in [14e0h, 15d0h), COMP's in [15d0h, 15e0h) and Playhead's in
 * [15e0h, 15f8h). The sets take the two gaps left: 14 bytes at 14d2h and 8
 * at 15f8h, 22 bytes read as one record:
 *   bytes 0..18   the 24 values (4 sets x 6 knobs, in the knobs' order) as
 *                 one number in mixed radix, each value less its knob's
 *                 minimum, the radix its range (201 101 12 91 101 101),
 *                 big-endian;
 *   bytes 19..21  the low 24 bits of a hash (FNV-1a, salted) of bytes 0..18.
 * Four neutral sets write no record (22 zero bytes); a slot without a valid
 * record loads four neutral sets.
 */
#ifndef PERFFX_KITSETS_H
#define PERFFX_KITSETS_H
#include <syntakt/host.h>
#include "mashup.h"

#define PFK_KITS 128u
#define PFK_VALUES (MU_ARROWS * MU_KNOBS)   /* 24 */
#define PFK_RECORD_A 0x14d2u                 /* 14 bytes */
#define PFK_RECORD_A_BYTES 14u
#define PFK_RECORD_B 0x15f8u                 /* 8 bytes */
#define PFK_RECORD_BYTES 22u
#define PFK_NUMBER_BYTES 19u

/* Initialize, all sets neutral; host API 20 or newer for kit_changed. */
void pfk_init(const struct st_machine_host_api *host);
/* ST_NATIVE_SOUND_META, from any task: the Kit codec and its lifecycle. */
void pfk_meta(const unsigned int *args);
/* UI task: re-encode the mirrors of the live Kits whose sets changed, so the
 * change survives a power cycle without a project save. */
void pfk_commit(void);
/* The record, for tests: pack (no record when all neutral: zeros) and
 * unpack (1 valid; otherwise neutral values and 0). */
void pfk_pack(unsigned char *record, const signed char *values);
int pfk_unpack(const unsigned char *record, signed char *values);
#endif
