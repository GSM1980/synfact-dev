/* SPDX-License-Identifier: GPL-2.0-or-later
 * Factory erase (core 2.10.0). The official Elektron OS never reads the areas
 * Synfact owns on the eMMC, so it leaves them as they are: a later Synfact
 * install would find the old banks, settings and sample library again. One
 * /mods-stage request (files.c) blanks them first:
 *
 * - banks: both slot metadata sectors, both preference sectors before them
 *   and the legacy /mods record. No record then names a bank, so none loads.
 * - samples: both entire HZFS catalogue windows (samples, wavetables and
 *   folders). Entirely blank windows are what a core initializes as an empty
 *   library; a partly cleared one it would refuse to format.
 *
 * Bank and sample payloads stay where they are, unreachable. Stock sample
 * slots, projects and sounds are Elektron's and are not touched.
 * Task context only. Every written sector is read back.
 */
#include "factory-erase.h"
#include "cold.h"
typedef core_u32 u32;typedef core_u8 u8;
#define CHUNK 4096u
#define HZ_LBA (ST_HZ_FIRST*(ST_HZ_WINDOW>>9))
#define HZ_END (HZ_LBA+2u*(ST_HZ_WINDOW>>9))
#define PREF_MAGIC 0x53595052u /* preferences.c */
#define HZ_MAGIC 0x485a4653u   /* "HZFS" */
static const u8 magic[16]={'S','Y','N','F','A','C','T','-','E','R','A','S','E','-','0','1'};
/* Slot metadata 0 and 1, the legacy record, then the preference sectors. */
static const u8 order[5]={1,3,4,0,2};
static u32 get(const u8 *p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static int card(u32 sectors,u32 end){return sectors!=0xffffffffu && sectors>=end;}
/* 0/2: preference sector of slot 0/1, 1/3: metadata of slot 0/1, 4: legacy record. */
static u32 bank_lba(u32 i)
{
    if(i<4)return (CORE_MODS_SLOT_META(i>>1)-((i&1u)?0u:512u))>>9;
    return CORE_MODS_LBA;
}
int core_factory_erase_request(const u8 *p,u32 bytes,u32 *parts)
{
    u32 i,m;
    if(!p || bytes!=CORE_FACTORY_ERASE_BYTES)return 0;
    for(i=0;i<16;i++)if(p[i]!=magic[i])return 0;
    m=get(p+16);
    if(!m || (m&~CORE_FACTORY_ALL))return 0;
    *parts=m;return 1;
}
u32 core_factory_stored(const struct core_mods_io *io,const struct st_storage_io *hz)
{
    u8 b[512] __attribute__((aligned(16)));struct core_mods_slot slot;u32 i,n,mask=0;int r;
    for(i=0;i<2;i++){
        r=core_mods_slot_io(io,i,&slot);
        if(r<0)return CORE_FACTORY_IO;
        if(r)mask|=CORE_FACTORY_BANKS;
    }
    r=core_mods_stat_io(io,&n);
    if(r<0)return CORE_FACTORY_IO;
    if(r)mask|=CORE_FACTORY_BANKS;
    for(i=0;i<4;i+=2){
        if(io->read(bank_lba(i),512,b))return CORE_FACTORY_IO;
        if(get(b)==PREF_MAGIC)mask|=CORE_FACTORY_BANKS;
    }
    /* A card without both windows never held a library. */
    if(!card(hz->sectors(),HZ_END))return mask;
    for(i=0;i<2;i++){
        if(hz->read(HZ_LBA+i*(ST_HZ_WINDOW>>9),512,b))return CORE_FACTORY_IO;
        if(get(b)==HZ_MAGIC)mask|=CORE_FACTORY_SAMPLES;
    }
    return mask;
}
static int blank(int (*read)(u32,u32,void *),int (*write)(u32,u32,const void *),
                 u32 lba,u8 *b,u32 n)
{
    u32 i;
    for(i=0;i<n;i++)b[i]=0;
    if(write(lba,n,b) || read(lba,n,b))return 0;
    for(i=0;i<n;i++)if(b[i])return 0;
    return 1;
}
int core_factory_erase(const struct core_mods_io *io,const struct st_storage_io *hz,u32 parts)
{
    u8 b[512] __attribute__((aligned(16)));u8 *chunk;u32 i,lba;int ok=1;
    if(!parts || (parts&~CORE_FACTORY_ALL))return 0;
    if(parts&CORE_FACTORY_BANKS){
        if(!io->write || !card(io->sectors(),CORE_MODS_LBA+1u))return 0;
        /* Metadata first: from the first write on, no bank can be chosen. */
        for(i=0;i<5;i++)
            if(!blank(io->read,io->write,bank_lba(order[i]),b,512))return 0;
    }
    if(parts&CORE_FACTORY_SAMPLES){
        if(!hz->write || !card(hz->sectors(),HZ_END))return 0;
        chunk=hz->alloc(CHUNK);if(!chunk)return 0;
        for(lba=HZ_LBA;ok && lba<HZ_END;lba+=CHUNK>>9)
            ok=blank(hz->read,hz->write,lba,chunk,CHUNK);
        hz->free(chunk);
    }
    return ok;
}
