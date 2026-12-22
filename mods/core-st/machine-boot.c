/* SPDX-License-Identifier: GPL-2.0-or-later
 * Optional machine bank: silent preflight/load, private initialization, then
 * native project/sample startup. Never writes the boot firmware. Its only
 * eMMC write is a trial slot's record (CANDIDATE -> TRYING), so the boot
 * storage must have a write function: core 1.7 had none and called address 0
 * at the first trial boot, on every boot (fixed in 1.7.1).
 */
#include "machines.h"
#include "boot-preimages.h"
#include "cold.h"
typedef st_u32 u32;typedef core_u8 u8;
extern int fw_mmc_read(u32,u32,void *),fw_mmc_write(u32,u32,const void *);
extern u32 fw_mmc_ready[],fw_mmc_sectors[];
extern void *fw_malloc(u32);extern void fw_free(void *);
extern void *fw_memcpy(void *,const void *,u32);
extern void core_machine_flush(void *,u32);
extern const u32 core_machine_audio_abi[];
extern int core_pool_available(void);
struct st_smz_module;
extern int core_modules_bind(const struct st_smz_module *,u32);
extern void core_native_initialize(void);
static u32 sectors(void){return fw_mmc_ready[0]?fw_mmc_sectors[0]:0;}
static const struct core_mods_io storage={fw_mmc_read,fw_mmc_write,sectors};
volatile u32 core_machine_status=9;
volatile u32 core_machine_trial,core_machine_trial_slot,core_machine_trial_sequence;
volatile u32 core_machine_rollback;
u32 core_machine_file_bytes,core_machine_file_magic;
u32 core_machine_paints; /* Reserved diagnostic: silent loading never draws. */
u32 core_machine_pages;
const u8 *core_machine_audio;
static void *retained;
u8 *core_machine_transfer;  /* the whole file, AUDIO section included, until the sender is done */
/* TASK context, after the sender's last memcpy into the FPGA mailbox: no page
 * is read again (the native sender never returns to its page state). */
void core_machine_audio_release(void)
{u8 *p=core_machine_transfer;core_machine_transfer=0;if(p){core_machine_audio=0;fw_free(p);}}
/* Host API 12: the loaded bank's mod-info directory, null when none is published. */
const unsigned char *core_bank_info;
/* The first native UI message changes the title; subsequent messages update
 * the original bar. Report percentage changes even for batches <128 pages. */
#ifndef CORE_SAMPLE_NOTIFY
#define CORE_SAMPLE_NOTIFY ((void (*)(u32))0x400829f4u)
#endif
void core_sample_progress(u32 page,u32 total)
{
    static u32 previous=101;u32 percent;
    if(!total)return;
    percent=100u*(page+1)/total;
    if(!page){previous=101;CORE_SAMPLE_NOTIFY(0);}
    if(percent!=previous){previous=percent;CORE_SAMPLE_NOTIFY(percent);}
}
void core_machine_load(void)
{
    struct core_smz_reader reader;
    struct core_smz_view again;
    struct core_mods_slot chosen,backup;u32 size,at,n,allocated,base,trial=0;
    int selection;u8 *file;void *guard;
    /* This is a once-per-boot operation. A repeated native state load must
     * never reinitialize live machines or leak the resident bank. */
    if(retained)return;
    core_native_initialize();
    core_machine_active=0;core_machine_pages=0;core_machine_audio=0;core_machine_ui_definitions=0;
    core_machine_trial=0;
    core_machine_rollback=0;
    core_machine_status=1;
    selection=core_mods_select_io(&storage,&chosen,&backup);
    {struct core_mods_slot old;
     if(core_mods_slot_io(&storage,0,&old)==1 && old.state==CORE_MODS_TRYING)core_machine_rollback=1;
     if(core_mods_slot_io(&storage,1,&old)==1 && old.state==CORE_MODS_TRYING)core_machine_rollback=1;}
    if(selection<0){core_machine_status=8;return;}
    if(selection==1){base=chosen.base;size=chosen.bytes;trial=chosen.state==CORE_MODS_CANDIDATE;}
    else {int found=core_mods_stat_io(&storage,&size);
          if(found!=1){if(found<0)core_machine_status=8;return;}
          base=CORE_MODS_BASE;backup.bytes=0;}
preflight:
    core_machine_file_bytes=size;core_machine_status=6;
    if(core_machine_audio_abi[0]!=CORE_SMZ_ABI)return;
    /* 2.16: one cheap look at the header before any allocation, then the whole
     * file is read in 64 KiB pieces and validated once, in RAM: the copy that
     * runs. Until 2.15 a complete validation also ran from the eMMC first,
     * through a 4 KiB cache that the parser's jumps between the relocation
     * table and the image emptied ~29,000 times for a full bank (~120 MB read
     * for a 2.6 MB file): most of the time between the Elektron logo and the
     * animated one. The RAM validation, the one that guards execution, is
     * unchanged; a bank it refuses is freed before the next one is tried. */
    core_machine_status=2;
    {u8 header[512] __attribute__((aligned(16)));u32 feature;
     if(size<80 || fw_mmc_read(base>>9,512,header))goto next_bank;
     core_machine_file_magic=core_smz_be(header);feature=core_smz_be(header+24);
     if(core_smz_be(header)!=0x53414645u || core_smz_be(header+4)!=2u)goto next_bank;
     if(!(feature&16u) || core_smz_be(header+64)!=CORE_SMZ_CONTRACT){core_machine_status=10;goto next_bank;}
     if(core_smz_be(header+8)!=CORE_SMZ_ABI || core_smz_be(header+12)!=size || size>CORE_MODS_MAX)goto next_bank;
     if(feature&1u && !core_pool_available()){core_machine_status=7;goto next_bank;}}
    allocated=(size+511)&~511u;core_machine_status=4;
    /* Keep the native sample builder's unchecked 512 KiB scratch allocation
     * available. The file cannot consume this reservation. */
    guard=fw_malloc(0x80000u);if((u32)guard<0x40000000u)goto next_bank;
    file=fw_malloc(allocated);
    if((u32)file<0x40000000u){fw_free(guard);goto next_bank;}
    core_machine_status=3;
    for(at=0;at<size;at+=n){
        n=size-at;if(n>0x10000u)n=0x10000u;
        if(fw_mmc_read((base+at)>>9,(n+511)&~511u,file+at))goto reject;
    }
    /* Check the actual RAM bytes before changing ANY pointer or publishing
     * anything. */
    reader.context=file;reader.read=core_smz_memory_read;reader.bytes=size;
    core_machine_status=2;if(!core_smz_validate(&reader,&again))goto reject;
    if(again.contract!=CORE_SMZ_CONTRACT){core_machine_status=10;goto reject;}
    if(again.nmods &&
       (again.info==CORE_SMZ_NONE ||
        !core_boot_preimages_ok(file+again.image+again.info))){
        core_machine_status=11;goto reject;
    }
    if(trial && !core_mods_transition_io(&storage,chosen.slot,
                 CORE_MODS_CANDIDATE,CORE_MODS_TRYING))goto reject;
    /* Only the boot page sender reads the AUDIO section. MAIN's part (envelope,
     * relocations, image: everything before it) moves to a block of its own,
     * copied from the validated bytes before any relocation; the whole file
     * goes back to the heap once the last page is in the FPGA mailbox
     * (core_machine_audio_release). Without that block the file stays whole,
     * as before 2.1.1. The pointer is read only once core_machine_pages is set. */
    core_machine_audio=file+again.audio;
    {u8 *own=fw_malloc(again.audio);
     if((u32)own>=0x40000000u){fw_memcpy(own,file,again.audio);core_machine_transfer=file;file=own;}}
    core_smz_relocate(file,&again);
    core_machine_flush(file+again.image,again.bytes);
    if(again.ui!=CORE_SMZ_NONE)core_machine_ui_definitions=(void *)(file+again.image+again.ui);
    core_machine_status=5;
    if(!core_machine_bind((void *)(file+again.image+again.descriptors),again.count)){
        /* An initializer may have retained a private pointer. Keep its own
         * block alive until reboot, but publish no machine or AUDIO batch. */
        retained=file;fw_free(guard);return;
    }
    if(again.nmods && !core_modules_bind((void *)(file+again.image+again.modules),again.nmods)){
        core_machine_active=0;retained=file;fw_free(guard);return;}
    retained=file;core_bank_info=again.info==CORE_SMZ_NONE?0:file+again.image+again.info;
    core_machine_pages=again.audio_bytes>16+CORE_SMZ_EXT_STATE?(again.audio_bytes+2047)>>11:0;
    core_machine_status=0;
    if(trial){core_machine_trial=1;core_machine_trial_slot=chosen.slot;
              core_machine_trial_sequence=chosen.sequence;}
    fw_free(guard);return;
reject:
    fw_free(file);fw_free(guard);
next_bank:
    if(trial){
        /* A failed candidate is spent. The next boot must select the prior
         * GOOD bank instead of re-running a reproducibly bad initializer. */
        core_mods_transition_io(&storage,chosen.slot,CORE_MODS_CANDIDATE,CORE_MODS_TRYING);
        core_machine_rollback=1;
    }
    if(backup.bytes){base=backup.base;size=backup.bytes;backup.bytes=0;trial=0;goto preflight;}
}
