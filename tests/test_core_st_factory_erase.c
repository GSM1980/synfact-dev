/* SPDX-License-Identifier: GPL-2.0-or-later
 * Native 32-bit host test of the factory erase (core 2.10.0): /mod-status words
 * 27/28, the /mods-stage request through the real route and completion, and
 * what is and is not blanked. Built with mods/core-st/storage.c and
 * factory-erase.c; the eMMC is a sparse sector store. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CORE_ST_NATIVE_TEST
#include "../mods/core-st/files.c"
#define CARD (0x180800u+4096u) /* both HZFS windows and some extent space */
#define HZ0 (0x600u<<10)
#define HZ1 (0x601u<<10)
#define PREF0 ((CORE_MODS_SLOT_META(0)-512u)>>9)
#define PREF1 ((CORE_MODS_SLOT_META(1)-512u)>>9)
#define META0 (CORE_MODS_SLOT_META(0)>>9)
#define META1 (CORE_MODS_SLOT_META(1)>>9)
static struct {u32 lba;u8 d[512];} disk[4096];
static u32 used,writes,fail_lba=~0u,fail_write=~0u,allocs;
volatile u32 core_machine_status,core_machine_active,core_smz_failure;
volatile u32 core_machine_trial,core_machine_trial_slot,core_machine_trial_sequence;
volatile u32 core_machine_rollback;
u32 core_machine_file_bytes,core_machine_file_magic,core_machine_count,core_machine_pages;
volatile u32 core_machine_availability_seen,core_machine_last_track,core_machine_menu_limit;
u32 core_machine_paints;
volatile u32 core_machine_available_mask,core_machine_name_seen,core_machine_category_seen;
volatile u32 core_machine_vector_mask,core_machine_vector_count,core_machine_vector_calls;
int core_machine_present(u32 type){(void)type;return 0;}
int core_mods_audio_ready(void){return 1;}
int core_pool_available(void){return 0;}
int core_pool_ready(void){return 0;}
u32 core_pool_boot_timing[3];
u32 fw_mmc_ready[]={1},fw_mmc_sectors[]={CARD},fw_empty_string[]={0};
static int smz_ok;
int core_smz_validate(const struct core_smz_reader *r,struct core_smz_view *v)
{(void)r;v->contract=CORE_SMZ_CONTRACT;v->nmods=0;return smz_ok;}
void core_fn_manager(void){}
void core_mods_validate(void){}
static u8 *sector(u32 lba,int create)
{
    u32 i;
    for(i=0;i<used;i++)if(disk[i].lba==lba)return disk[i].d;
    if(!create)return 0;
    assert(used<sizeof(disk)/sizeof(*disk));
    disk[used].lba=lba;memset(disk[used].d,0,512);return disk[used++].d;
}
int fw_mmc_read(u32 lba,u32 n,void *out)
{
    u32 i;u8 *p;
    assert(n%512==0 && lba+n/512<=CARD);
    for(i=0;i<n/512;i++){
        if(lba+i==fail_lba)return -1;
        p=sector(lba+i,0);
        if(p)memcpy((u8 *)out+512*i,p,512);else memset((u8 *)out+512*i,0,512);
    }
    return 0;
}
int fw_mmc_write(u32 lba,u32 n,const void *in)
{
    u32 i;
    assert(n%512==0 && lba+n/512<=CARD);
    if(writes++==fail_write)return -1;
    for(i=0;i<n/512;i++)memcpy(sector(lba+i,1),(const u8 *)in+512*i,512);
    return 0;
}
static u32 card_sectors(void){return fw_mmc_ready[0]?fw_mmc_sectors[0]:0;}
static void *alloc(u32 n){allocs++;return malloc(n);}
static void release(void *p){allocs--;free(p);}
const struct st_storage_io core_hzfs_native_io={fw_mmc_read,fw_mmc_write,card_sectors,alloc,release};
void fw_info_copy(void *out,const void *in){memcpy(out,in,sizeof(struct info));}
void fw_string_ctor(void *out,const char *s,void *allocator){(void)allocator;(void)s;*(void **)out=fw_empty_string;}
void fw_string_assign(void *out,const char *s){(void)s;*(void **)out=fw_empty_string;}
static void put(u8 *p,u32 n){p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;}
static struct info route(const char *path)
{
    u32 out[33];struct info result;
    assert(core_mods_route(0,&path,out)==1 && *(u8 *)out==1);
    memcpy(&result,(u8 *)out+8,sizeof(result));return result;
}
static u32 stored(void){return ((u32 *)route("/mod-status").address)[28];}
static int nonzero(u32 lba){u8 *p=sector(lba,0);u32 i;if(p)for(i=0;i<512;i++)if(p[i])return 1;return 0;}
static void fill(u32 lba,u32 magic){u8 *p=sector(lba,1);memset(p,0x5a,512);put(p,magic);}
/* Stage `body` through the real route, writer and completion; returns the close status. */
static int stage(const u8 *body,u32 bytes)
{
    struct info info=route("/mods-stage");u8 header[31]={0};u32 out[33],status[5]={0};
    info.bytes=bytes;
    if(core_mods_write(0,&info,out))return 0;
    fw_mmc_write(info.address>>9,512,body);      /* the native stream's body bytes */
    put(header+13,8);put(header+25,bytes);*(u8 *)status=1;
    ((void (*)(const struct fn *,const u8 *))info.written.invoke)(&info.written,header);
    core_mods_finish(&info.written,header,status);
    return *(u8 *)status;
}
static int request(u32 parts,const char *magic)
{
    u8 body[512]={0};memcpy(body,magic,16);put(body+16,parts);return stage(body,20);
}
static void library(void)
{
    u32 i;
    fill(HZ0,0x485a4653u);fill(HZ1,0x485a4653u);
    for(i=1;i<1024;i+=97){fill(HZ0+i,0x11111111u);fill(HZ1+i,0x22222222u);}
    fill(HZ1+1023,0x33333333u);
}
static void banks(void)
{
    u8 b[512]={0};smz_ok=1;
    assert(stage(b,4096));                                    /* slot 0 CANDIDATE */
    assert(core_mods_transition_io(&io,0,CORE_MODS_CANDIDATE,CORE_MODS_TRYING));
    assert(core_mods_transition_io(&io,0,CORE_MODS_TRYING,CORE_MODS_GOOD));
    assert(stage(b,4096));                                    /* slot 1 CANDIDATE */
    smz_ok=0;fill(PREF0,0x53595052u);
}
int main(void)
{
    const char *m="SYNFACT-ERASE-01";u32 extent=0x602u<<10,before;struct core_mods_slot s;
    /* A blank card reports nothing; the feature bit is always there. */
    assert(((u32 *)route("/mod-status").address)[27]==CORE_FACTORY_FEATURES);
    assert(stored()==0);
    /* Malformed requests are just rejected banks: nothing is erased. */
    banks();library();fill(extent,0x44444444u);
    assert(stored()==CORE_FACTORY_ALL);
    assert(!request(0,m) && !request(4,m) && !request(1,"SYNFACT-ERASE-02"));
    assert(core_mods_slot_io(&io,0,&s)==1 && s.state==CORE_MODS_GOOD);
    assert(nonzero(PREF0) && nonzero(HZ0) && stored()==CORE_FACTORY_ALL);
    /* Samples only: both whole windows read blank, banks and extents stay. */
    before=allocs;assert(request(CORE_FACTORY_SAMPLES,m) && allocs==before);
    { u32 i;for(i=HZ0;i<HZ1+1024;i++)assert(!nonzero(i)); }
    assert(nonzero(extent) && stored()==CORE_FACTORY_BANKS);
    assert(core_mods_slot_io(&io,0,&s)==1 && s.state==CORE_MODS_GOOD);
    /* Banks only: metadata, preferences and legacy record; the library is left. */
    library();
    { u8 *legacy=sector(CORE_MODS_LBA,1);put(legacy,0x454c4d4fu); }
    core_machine_trial=1;
    assert(request(CORE_FACTORY_BANKS,m) && !core_machine_trial);
    assert(!nonzero(META0) && !nonzero(META1) && !nonzero(PREF0) && !nonzero(PREF1) && !nonzero(CORE_MODS_LBA));
    assert(stored()==CORE_FACTORY_SAMPLES && route("/mods").bytes==0);
    assert(nonzero(HZ0) && nonzero(extent));
    /* Both at once, from a full card. */
    banks();assert(stored()==CORE_FACTORY_ALL);
    assert(request(CORE_FACTORY_ALL,m) && stored()==0);
    /* A failed write or readback fails the close; the request can be repeated. */
    banks();library();
    fail_write=writes+3;assert(!request(CORE_FACTORY_ALL,m));fail_write=~0u;
    fail_lba=HZ1;assert(!request(CORE_FACTORY_SAMPLES,m));
    assert(stored()==CORE_FACTORY_IO);fail_lba=~0u;
    assert(allocs==0);
    assert(request(CORE_FACTORY_ALL,m) && stored()==0);
    /* A card without the HZFS windows: banks erase, samples are refused. */
    fw_mmc_sectors[0]=CORE_MODS_LBA+1;banks();
    assert(stored()==CORE_FACTORY_BANKS && !request(CORE_FACTORY_SAMPLES,m));
    assert(request(CORE_FACTORY_BANKS,m) && stored()==0);
    puts("PASS: factory erase status, requests, parts, readback failures and card bounds");
    return 0;
}
