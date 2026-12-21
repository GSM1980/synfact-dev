/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "syntakt/storage.h"
/* A file's card sector for its sector s, *left sectors to the end of that
 * run; 0 past its end. p: a validated catalogue, i: an entry. */
unsigned int core_hzfs_sector(const unsigned char *p,unsigned int i,unsigned int s,unsigned int *left);
/* The file's runs as (sector, sectors) pairs ending with a zero pair, from
 * io->alloc; 0 without memory. */
unsigned int *core_hzfs_map(const struct st_storage_io *io,const unsigned char *p,unsigned int i);
