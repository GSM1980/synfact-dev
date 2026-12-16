/* SPDX-License-Identifier: GPL-2.0-or-later
 * Host API 29 (core 2.18): a module answers native Data paths with its own
 * objects, read and written by the same transport as /projects and /mods
 * (Transfer, the web). The core builds the native descriptor, its checks and
 * its completion; the module only names what a path is.
 */
#ifndef ELEKLOADER_ST_DATA_H
#define ELEKLOADER_ST_DATA_H
enum {ST_DATA_RAM=1,ST_DATA_EMMC=2};
/* Mods' eMMC zone: an object of kind ST_DATA_EMMC lies inside it. */
#define ST_DATA_EMMC_FIRST 0x03500000u
#define ST_DATA_EMMC_END 0x0f400000u
struct st_data_object {
    unsigned int kind;      /* ST_DATA_RAM (read only) or ST_DATA_EMMC */
    unsigned int address;   /* RAM address, or eMMC byte address (512-aligned) */
    unsigned int bytes;     /* the body a read returns; 0: nothing stored yet */
    unsigned int capacity;  /* the largest body a write may bring; 0: read only */
    unsigned int id;        /* the object's id: a write's header carries it */
};
struct st_data_provider {
    /* Task context (the Data transfer's). Nonzero claims the path and fills
     * the object; a claimed path with neither bytes nor capacity is "not
     * found". Paths are the native ones: NUL-terminated, from '/'. */
    int (*route)(const char *path,struct st_data_object *);
    /* After a write of the object `id` closed successfully, with the body
     * length from its header. Nonzero fails the write (DataWriteClose). */
    int (*written)(unsigned int id,unsigned int bytes);
};
#endif
