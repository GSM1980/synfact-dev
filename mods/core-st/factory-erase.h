/* SPDX-License-Identifier: GPL-2.0-or-later
 * Factory erase (core 2.10.0): what Synfact keeps on the eMMC, and one request
 * that returns it to blank before the official Elektron OS goes back on.
 * See STORAGE.md, "Factory erase".
 */
#ifndef CORE_ST_FACTORY_ERASE_H
#define CORE_ST_FACTORY_ERASE_H
#include <syntakt/storage.h>
#include "storage.h"
/* /mod-status word 27: bit 0, this core accepts the erase request. */
#define CORE_FACTORY_FEATURES 1u
/* /mod-status word 28 and the request's part mask. */
#define CORE_FACTORY_BANKS   1u /* bank slots, their preference sectors, legacy /mods */
#define CORE_FACTORY_SAMPLES 2u /* both HZFS catalogue windows: samples, wavetables, folders */
#define CORE_FACTORY_ALL     3u
#define CORE_FACTORY_IO      0x80000000u /* word 28 only: a read failed, nothing is known */
/* The request is a /mods-stage object of exactly this many bytes: the 16-byte
 * magic SYNFACT-ERASE-01, then the big-endian part mask (1..3). */
#define CORE_FACTORY_ERASE_BYTES 20u
/* Nonzero for a well-formed request; *parts receives its mask. */
int core_factory_erase_request(const core_u8 *,core_u32 bytes,core_u32 *parts);
/* What is stored now: CORE_FACTORY_BANKS/SAMPLES bits, or CORE_FACTORY_IO. Reads only. */
core_u32 core_factory_stored(const struct core_mods_io *,const struct st_storage_io *);
/* Blanks the requested parts and reads every written byte back.
 * Nonzero only when all of them now read as blank. Task context only. */
int core_factory_erase(const struct core_mods_io *,const struct st_storage_io *,core_u32 parts);
#endif
