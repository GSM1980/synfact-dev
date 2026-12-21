/* SPDX-License-Identifier: GPL-2.0-or-later
 * Real MAIN pool C with sparse sector IO and explicit native RAM buffers.
 * No firmware routines or target instructions are executed.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static void receiver_sleep(unsigned int);
#define CORE_POOL_SLEEP receiver_sleep
#include "../mods/core-st/sample-pool.c"
int core_parameter_provider(unsigned int q,unsigned int *a,void *r,unsigned int *v)   /* machines.c (host API 7), none here */
{(void)q;(void)a;(void)r;(void)v;return 0;}
#include "../mods/core-st/sample-wave.c"
#include "../mods/core-st/wavetable-ui.c"
static u32 receiver_table[256],receiver_stock[128],receiver_bell,receiver_calls;
static unsigned char receiver_channels[128];
#define CHANNELS receiver_channels
#define TABLE receiver_table
#define STOCK_TABLE receiver_stock
#define WIN ((volatile u32 *)0x10000800u)
#define DOORBELL receiver_bell
#include "../mods/core-st/audio-pool.c"
static void receiver_sleep(u32 delay)
{assert(delay==500);receiver_calls++;audio_pool_receive();}
static unsigned char disk[6][0x80000],sample[64+2200];
static unsigned char project_sector[512];
static u32 io_fail,live,id,allocations,wave_reads,wave_writes,fail_wave_write;
static u32 record_lba;   /* core 2.18.0: a version 3 file's WAV1 record sector */
static u32 stock_lengths[64],stock_reads,stock_peaks,stock_io_fail;
static u32 stock_header_fail_lba,stock_header_failures;
static u32 fail_allocations,fail_boot,fail_ahead,fail_large,large_reads;
static void *owned[256];   /* core 2.18.0: a map per loaded HZFS slot */
const unsigned char core_pool_image[4096]={0x45,0x4c,0x50,0x31,0,0,0x10,0};
/* 2.1.1: only the header and code are resident (pool_audio.py); this one has a header only. */
const u32 core_pool_image_bytes=64;
u32 fw_mmc_ready[]={1},fw_mmc_sectors[]={0x3a4000},core_machine_pages;
void *fw_malloc(u32 n)
{
    if(fail_allocations || (fail_boot && n==5120) || (fail_ahead && n==(AHEAD_SECTORS<<9)+16))return 0;
    u32 i;void *p;for(i=0;i<256 && owned[i];i++){}assert(i<256);
    p=VirtualAlloc((void *)(0x47000000u+0x100000u*i),n,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(p){owned[i]=p;live++;allocations++;}return p;
}
void fw_free(void *p){u32 i;for(i=0;i<256 && owned[i]!=p;i++){}assert(i<256);
 assert(VirtualFree(p,0,MEM_RELEASE));owned[i]=0;live--;}
void *fw_memcpy(void *d,const void *s,u32 n){return memcpy(d,s,n);}
void *fw_memset(void *d,int v,u32 n){return memset(d,v,n);}
int fw_mmc_read(u32 lba,u32 n,void *p)
{
    /* Core 2.16: read-ahead windows are the only reads over 3 KiB. */
    if(n>3072){large_reads++;assert(n<=(AHEAD_SECTORS<<9));if(fail_large)return -1;}
    if(lba==0x80000u && n==512){memcpy(p,project_sector,512);return 0;}
    if(lba>=8*1024u && lba<72*1024u){
        u32 slot=(lba>>10)-8,at=(lba&1023u)*512,k,frame;u8 *q=p,header[64]={0};
        stock_reads++;
        if(stock_io_fail)return -1;
        if(n==512 && lba==stock_header_fail_lba && stock_header_failures){
            stock_header_failures--;return -1;
        }
        wr(header,0x53414d50u);wr(header+8,stock_lengths[slot]);
        for(k=0;k<n;k++){
            if(at+k<64)q[k]=header[at+k];
            else {frame=(at+k-64)/2;u32 v=slot*257;
                if(stock_peaks && !slot)v=frame==4997?1234:frame==4999?20000:0;
                q[k]=(u8)(v>>((at+k)&1?0:8));}
        }return 0;
    }
    u32 at=(lba-(0x600u<<10))*512;assert(lba>=(0x600u<<10) && at+n<=sizeof(disk));
    if(((lba&1023u)==1022 || lba==record_lba) && n==WAVE_RECORD_BYTES)wave_reads++;
    if(io_fail)return -1;memcpy(p,(u8 *)disk+at,n);return 0;
}
static int write_sector(u32 lba,u32 n,const void *p)
{u32 at=(lba-(0x600u<<10))*512;assert(at+n<=sizeof(disk));memcpy((u8 *)disk+at,p,n);return 0;}
int fw_mmc_write(u32 lba,u32 n,const void *p)
{
    assert(lba>=(ST_HZ_DATA<<10) && ((lba&1023u)==1022 || lba==record_lba) && n==WAVE_RECORD_BYTES);
    wave_writes++;
    return fail_wave_write?-1:write_sector(lba,n,p);
}
static u32 sectors(void){return fw_mmc_sectors[0];}
static void *allocate_mem(u32 n){return malloc(n);}
const struct st_storage_io core_hzfs_native_io={fw_mmc_read,write_sector,sectors,allocate_mem,free};
static u32 ui_files_allowed,ui_files;
void core_pool_ui_progress(u32 d,u32 t){(void)d;(void)t;assert(ui_files_allowed);}
void core_pool_ui_file(u32 code,u32 ordinal,u32 n){(void)code;(void)ordinal;(void)n;assert(ui_files_allowed);ui_files++;}
static int sample_source(void *ctx,u32 at,u32 n,void *dst)
{(void)ctx;memcpy(dst,sample+at,n);return 0;}
/* Core 2.8: one canonical wave (4088 samples over its nine levels). */
static unsigned char table_body[64+2*ST_WT_FRAMES];
static int table_source(void *ctx,u32 at,u32 n,void *dst)
{(void)ctx;memcpy(dst,table_body+at,n);return 0;}
static int stereo_source(void *ctx,u32 at,u32 n,void *dst)
{memcpy(dst,(const u8 *)ctx+at,n);return 0;}
static void set_flags(u32 file,u32 flags)
{
    u32 i,k;for(i=0;i<2;i++)if(rd(disk[i])==0x485a4653u){
        u8 *e=disk[i]+ST_HZ_ENTRIES;u32 n=rd(disk[i]+12),len=rd(disk[i]+36);
        for(k=0;k<n;k++,e+=64)if(rd(e)==file)wr(e+28,flags);
        wr(disk[i]+32,0);wr(disk[i]+32,~core_crc_update(0,disk[i],len));
    }
}
/* Core 2.14: a library file's key (its body CRC), and a record as a core
 * before 2.14 wrote it (version 1). */
static u32 library_crc(u32 file)
{
    struct st_hzfs fs;struct st_sample_entry e;u32 r=0;
    assert(core_hzfs_open(&fs,&core_hzfs_native_io)==1);if(find_file(&fs,file,&e))r=e.crc;
    core_hzfs_close(&fs);return r;
}
static void legacy(u8 *project,const u16 *entries)
{
    u8 *p=project+CORE_POOL_OFFSET;u32 i;
    for(i=0;i<128;i++){p[16+2*i]=entries[i]>>8;p[17+2*i]=(u8)entries[i];}
    seal(p,POOL_V1);assert(core_pool_valid(project));
}
static u32 record_version(const u8 *project){return rd(project+CORE_POOL_OFFSET+4)>>16;}
/* Core 2.18.0: split a version 3 file after its first k units, the rest
 * moved to unit dest as an extra run, in every catalogue copy naming it. */
static u8 *unit_at(u32 u){return (u8 *)disk+(u-(0x600u<<7))*ST_HZ_UNIT;}
static void split_v3(u32 file,u32 k,u32 dest)
{
    u32 i,j,n,len,units=0,first=0;u8 *e;
    for(i=0;i<2;i++)if(rd(disk[i])==0x485a4653u && rd(disk[i]+4)==3){
        n=rd(disk[i]+12);len=rd(disk[i]+36);
        for(j=0;j<n && rd(disk[i]+ST_HZ_ENTRIES+64*j)!=file;j++){}
        if(j==n)continue;
        e=disk[i]+ST_HZ_ENTRIES+64*j;first=rd(e+4);units=rd(e+8);assert(units>k && !st_hz_runs(disk[i]));
        wr(e+8,k);wr(disk[i]+len,file);wr(disk[i]+len+4,dest);wr(disk[i]+len+8,units-k);
        wr(disk[i]+0x30,1);wr(disk[i]+36,len+ST_HZ_RUN);
        wr(disk[i]+32,0);wr(disk[i]+32,~core_crc_update(0,disk[i],len+ST_HZ_RUN));
    }
    assert(units);memmove(unit_at(dest),unit_at(first+k),(units-k)*ST_HZ_UNIT);
    memset(unit_at(first+k),0xa5,(units-k)*ST_HZ_UNIT);   /* nothing may read the old place */
}
static u32 record_key(const u8 *project,u32 slot){return rd(project+CORE_POOL_OFFSET+16+4*(slot-64));}
static void reset_state(void)
{u32 k;core_pool_boot_release();if(state){for(k=0;k<128;k++)free_map(state->map[k]);fw_free(state);}
 state=0;stock_last=0xffffffffu;
 if(waves)fw_free(waves);waves=0;work=128;
 core_pool_stock_bytes=256;core_pool_boot_pages=0;core_pool_busy=0;assert(live==(saved_record!=0)+(waves!=0));}
int main(void)
{
    u16 entries[128];u8 object[516],source_project[512],copy_project[512];u32 i,wire;
    const u8 *page;const struct st_machine_wave *wave;void *project_ram;
    project_ram=VirtualAlloc((void *)0x40650000u,0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    assert(project_ram==(void *)0x40650000u);
    assert(VirtualAlloc((void *)0x10000000u,0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)==(void *)0x10000000u);
    assert(VirtualAlloc((void *)0x43bd0000u,0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)==(void *)0x43bd0000u);
    memset(source_project,0xa5,512);memset(copy_project,0,512);
    core_pool_read(source_project,entries);for(i=0;i<128;i++)assert(entries[i]==(i<64?i+1:0));
    core_pool_write(source_project,entries);assert(core_pool_valid(source_project));
    entries[64]=0x8001;core_pool_write(source_project,entries);assert(core_pool_valid(source_project));
    core_pool_before_validate(source_project);memset(source_project+0xf0,0,0x110);
    core_pool_after_validate(source_project,1);core_pool_read(source_project,entries);assert(entries[64]==0x8001);
    core_pool_before_validate(source_project);memset(source_project+0xf0,0,0x110);
    core_pool_after_validate(source_project,0);assert(!core_pool_valid(source_project));
    core_pool_write(source_project,entries);memset(object,0,sizeof(object));
    core_pool_after_snapshot(object,source_project);assert(!memcmp(object+4+0xf0,source_project+0xf0,0x110));
    core_pool_empty(copy_project);assert(core_pool_valid(copy_project));core_pool_read(copy_project,entries);
    for(i=0;i<128;i++)assert(entries[i]==(i<64?i+1:0));
    /* A successful native load/conversion with no pool creates stock defaults. */
    memset(copy_project,0,sizeof(copy_project));core_pool_before_validate(copy_project);
    core_pool_after_validate(copy_project,1);assert(core_pool_valid(copy_project));
    core_pool_read(copy_project,entries);for(i=0;i<128;i++)assert(entries[i]==(i<64?i+1:0));
    /* Valid legacy pools retain arbitrary previous assignments, without migration. */
    entries[0]=0x8002;entries[1]=0;core_pool_write(copy_project,entries);
    core_pool_before_validate(copy_project);memset(copy_project+0xf0,0,0x110);
    core_pool_after_validate(copy_project,1);core_pool_read(copy_project,entries);
    assert(entries[0]==0x8002 && !entries[1]);
    /* Successful native project load, no record: create the default in working RAM. */
    memset(project_sector,0,512);wr(project_sector,0xbeefbaceu);
    core_pool_after_load(0,1);assert(core_pool_valid(PROJECT));core_pool_read(PROJECT,entries);
    for(i=0;i<128;i++)assert(entries[i]==(i<64?i+1:0));
    /* Existing empty/legacy records also survive the actual load path unchanged. */
    entries[0]=0x8002;entries[1]=0;core_pool_write(project_sector,entries);
    core_pool_after_load(0,1);core_pool_read(PROJECT,entries);assert(entries[0]==0x8002 && !entries[1]);
    /* NEW PROJECT must overwrite a VALID prior pool, unlike LOAD PROJECT. */
    for(i=0;i<64;i++)entries[i]=64-i;
    entries[64]=0x8001;entries[127]=0x8002;core_pool_write(PROJECT,entries);
    core_pool_created();assert(core_pool_valid(PROJECT));core_pool_read(PROJECT,entries);
    for(i=0;i<128;i++)assert(entries[i]==(i<64?i+1:0));
    /* The resulting project snapshot, not the old record, is saved/reloaded. */
    core_pool_after_snapshot(object,PROJECT);assert(!memcmp(object+4+0xf0,PROJECT+0xf0,0x110));
    memcpy(project_sector,object+4,512);wr(project_sector,0xbeefbaceu);
    core_pool_after_load(0,1);core_pool_read(PROJECT,entries);
    for(i=0;i<128;i++)assert(entries[i]==(i<64?i+1:0));
    source_project[0x101]^=1;assert(!core_pool_valid(source_project));
    /* Create one >1-page sample through the real HZFS writer. */
    assert(core_hzfs_ensure(&core_hzfs_native_io)==1);
    wr(sample,0x53414d50);wr(sample+8,1100);
    for(i=64;i<sizeof(sample);i++)sample[i]=(u8)i;
    assert(core_hzfs_put(&core_hzfs_native_io,"long",sizeof(sample),0,sample_source,0,&id)==1 && id==1);
    for(i=0;i<64;i++)stock_lengths[i]=4;
    memset(PROJECT,0,512);core_pool_read(PROJECT,entries);entries[64]=0x8001;core_pool_write(PROJECT,entries);
    core_pool_prepare();assert(core_pool_boot_pages==4 && state && state->files==1);
    /* 2.16: the kick after the last stock page prepares the first long page;
     * the sender's own request then takes it as it is. */
    assert(core_pool_stock_bytes==64*12);core_pool_prefetch(1);assert(state->last_ordinal==0);
    {u32 before=large_reads;core_pool_prefetch(1);assert(large_reads==before);}
    page=core_pool_boot_page(0,&wire);assert(wire==0x8003 && !memcmp(page,sample+64,2048));
    assert(core_pool_boot_page(0,&wire)==page); /* sender retry */
    page=core_pool_boot_page(1,&wire);assert(wire==0x8004 && !memcmp(page,sample+64+2048,152));
    for(i=152;i<2048;i++)assert(!page[i]);
    page=core_pool_boot_page(2,&wire);assert(wire==0x8001 && rd(page)==IMAGE_MAGIC);
    assert(rd(page+8)==adler(state->image+12,4096-12));
    page=core_pool_boot_page(3,&wire);assert(wire==0x8002);
    assert(rd(state->image+0xc00+64*8)==1100 && rd(state->image+0xc04+64*8)==CORE_POOL_PCM);
    assert(state->frames[0]==4 && state->pointer[0]==STOCK_AUDIO+4);
    assert(core_pool_report[2]==1);
    /* Actual MAIN sync and AUDIO receiver, with a native-host mailbox driver:
     * replacing a valid reversed pool must publish all 64 identity descriptors
     * and retire the prior long sample immediately, without reboot/reload. */
    for(i=0;i<64;i++){
        entries[i]=64-i;state->code[i]=64-i;
        state->frames[i]=state->stock_frames[63-i];state->pointer[i]=state->stock_pointer[63-i];
        receiver_stock[2*i]=state->stock_frames[i];receiver_stock[2*i+1]=state->stock_pointer[i];
    }
    entries[64]=0x8001;core_pool_write(PROJECT,entries);
    for(i=0;i<128;i++){receiver_table[2*i]=state->frames[i];receiver_table[2*i+1]=state->pointer[i];}
    *(volatile u32 *)0x43bdd824u=1;core_pool_created();assert(receiver_calls);
    core_pool_read(PROJECT,entries);
    for(i=0;i<128;i++){
        assert(entries[i]==(i<64?i+1:0));assert(state->code[i]==entries[i]);
        if(i<64){assert(receiver_table[2*i]==state->stock_frames[i]);assert(receiver_table[2*i+1]==state->stock_pointer[i]);}
        else assert(!receiver_table[2*i] && !state->frames[i]);
    }
    /* Core 2.15: the sample cursors' query (owner 1) leaves System info the
     * next turn once it asked for it (owner bit 8), then goes on as before. */
    {volatile u32 *m=(void *)0x10000800u;u32 q;
     m[0]=0;assert(core_pool_ready() && !core_pool_query_owner && !state->query);
     core_pool_cursor_tick();q=state->query;assert(q && core_pool_query_owner==1);
     core_pool_query_owner|=CORE_POOL_QUERY_WAITING;
     m[6]=q<<16|1u;core_pool_cursor_tick();
     assert(!state->query && core_pool_query_owner==CORE_POOL_QUERY_WAITING);
     core_pool_cursor_tick();assert(!state->query && core_pool_query_owner==CORE_POOL_QUERY_WAITING);
     core_pool_query_owner=2;core_pool_cursor_tick();assert(!state->query);   /* System info's turn */
     core_pool_query_owner=0;m[0]=0;core_pool_cursor_tick();q=state->query;assert(q && core_pool_query_owner==1);
     m[6]=q<<16|1u;core_pool_cursor_tick();assert(!state->query && !core_pool_query_owner);
     m[0]=0;m[6]=0;}
    reset_state();
    /* IO corruption never publishes the failed PCM descriptor. */
    core_pool_prepare();disk[2][100]^=1;
    core_pool_boot_page(0,&wire);core_pool_boot_page(1,&wire);core_pool_boot_page(2,&wire);
    assert(!rd(state->image+0xc00+64*8));disk[2][100]^=1;reset_state();
    /* A missing catalogue still preserves every native stock source. */
    io_fail=1;core_pool_prepare();io_fail=0;assert(core_pool_boot_pages==2);
    core_pool_boot_page(0,&wire);assert(state->frames[0]==4 && !state->frames[64]);reset_state();
    /* Boot feeds the exact bytes it sends to AUDIO, once despite page retries.
     * The first display needs no more reads, even after a stock write. */
    stock_lengths[0]=5000;stock_peaks=1;core_pool_prepare();
    for(i=0;i<(core_pool_stock_bytes+2047)/2048;i++){
        const void *p=core_pool_stock_page(i);u32 before=stock_reads;
        assert(core_pool_stock_page(i)==p && stock_reads==before);
    }
    {u32 before=stock_reads,frames;const u8 *pcm;
     core_pool_boot_release();assert(!boot);
     assert(core_pool_sample_source(0,&pcm,&frames)==1 && !pcm && frames==5000);
     wave=core_pool_wave(0);assert(wave && wave->ready==2 && wave->hi[95]==20000);
     core_pool_wave_idle(0,2048);assert(stock_reads==before);
     core_pool_stock_changed(0x400000);core_pool_wave_idle(0,2048);assert(stock_reads==before && wave->ready==2);}
    reset_state();
    stock_lengths[0]=4;stock_peaks=0;
    /* A write during a partial lazy scan must never produce a waveform of
     * bytes different from the PCM that AUDIO loaded. */
    stock_lengths[0]=5000;core_pool_prepare();core_pool_boot_release();core_pool_wave_idle(0,64);
    wave=core_pool_wave(0);assert(wave && !wave->ready);
    {u32 before=stock_reads;core_pool_stock_changed(0x400000);core_pool_wave_idle(0,2048);
     assert(stock_reads==before && !wave->ready);}
    reset_state();stock_lengths[0]=4;
    /* Two long samples independently build and persist envelopes at boot. */
    /* Core 2.14: a second sample, not the same body: its header names it. */
    {static unsigned char two[sizeof(sample)];memcpy(two,sample,sizeof(sample));memcpy(two+12,"two",3);
     assert(core_hzfs_put(&core_hzfs_native_io,"two",sizeof(two),0,stereo_source,two,&id)==1 && id==2);}
    memset(PROJECT,0,512);core_pool_read(PROJECT,entries);entries[64]=0x8001;entries[65]=0x8002;
    core_pool_write(PROJECT,entries);core_pool_prepare();assert(state && state->files==2);
    {u32 before=wave_writes;
     for(i=0;i<state->files;i++)
         memset(disk[(state->file[i].map[0]>>10)-ST_HZ_FIRST]+ST_HZ_WINDOW-WAVE_RECORD_BYTES,0,WAVE_RECORD_BYTES);
     for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
     assert(wave_writes==before+2);}
    core_pool_boot_release();
    {const struct st_machine_wave *a=core_pool_wave(64),*b=core_pool_wave(65);
     assert(a && b && a!=b && a->ready==2 && b->ready==2 && a->code==0x8001 && b->code==0x8002);}
    reset_state();
    {u32 before=wave_writes,reads=wave_reads;
     core_pool_prepare();core_pool_boot_page(0,&wire);
     assert(position==1100 && work<128 && !waves[work].ready); /* Restored, awaiting PCM CRC. */
     for(i=1;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
     core_pool_boot_release();
     assert(wave_reads==reads+2 && wave_writes==before);
     assert(core_pool_wave(64)->ready==2 && core_pool_wave(65)->ready==2);}
    reset_state();
    {u32 before=wave_writes;
     /* 2.16: page 0's read-ahead holds the whole file, so the change is on
      * disk before it; the restored envelope still waits for the CRC. */
     disk[2][64+2048]^=1;
     core_pool_prepare();core_pool_boot_page(0,&wire);
     assert(position==1100 && !waves[work].ready);
     for(i=1;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
     disk[2][64+2048]^=1;
     core_pool_boot_release();
     assert(!core_pool_wave(64) && core_pool_wave(65)->ready==2 && wave_writes==before);}
    reset_state();
    {u8 *record=disk[2]+ST_HZ_WINDOW-WAVE_RECORD_BYTES;
     u32 before=wave_writes;
     record[sizeof(struct wave_record)-1]^=1;
     fail_wave_write=1;
     core_pool_prepare();for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
     core_pool_boot_release();
     assert(wave_writes==before+1 && core_pool_wave(64)->ready==2);
     reset_state();fail_wave_write=0;
     record[0]=0x20; /* Unknown padding stays untouched, even after a miss. */
     core_pool_prepare();for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
     core_pool_boot_release();
     assert(wave_writes==before+1 && record[0]==0x20 && core_pool_wave(64)->ready==2);}
    reset_state();
    /* The boot CRC still validates AUDIO. If disk contents later change,
     * a lazy HZFS scan must reject its new CRC rather than cache that wave. */
    core_pool_prepare();fail_allocations=1;
    for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
    fail_allocations=0;
    core_pool_boot_release();disk[2][100]^=1;core_pool_wave_idle(64,2048);
    wave=core_pool_wave(64);assert(wave && !wave->ready);disk[2][100]^=1;
    core_pool_wave_idle(64,2048);assert(wave->ready==2);reset_state();
    /* Core 1.8: a stereo entry (flag ST_HZ_STEREO, interleaved L, R; frames
     * still counts samples) boots as frame pairs with channel count 2 in the
     * image's channel table; mono slots keep 1. */
    for(i=0;i<2;i++)if(rd(disk[i])==0x485a4653u){
        u8 *e=disk[i]+ST_HZ_ENTRIES;u32 n=rd(disk[i]+12),k,len=rd(disk[i]+36);
        for(k=0;k<n;k++,e+=64)if(rd(e)==1)wr(e+28,ST_HZ_STEREO);
        wr(disk[i]+32,0);wr(disk[i]+32,~core_crc_update(0,disk[i],len));
    }
    memset(PROJECT,0,512);core_pool_read(PROJECT,entries);entries[64]=0x8001;core_pool_write(PROJECT,entries);
    core_pool_prepare();assert(state && state->files==1 && state->file[0].channels==2);
    core_pool_boot_page(0,&wire);core_pool_boot_page(1,&wire);core_pool_boot_page(2,&wire);
    assert(rd(state->image+0xc00+64*8)==550 && rd(state->image+0xc04+64*8)==CORE_POOL_PCM);
    assert(state->image[0xb80+64]==2 && state->image[0xb80]==1 && state->channels[64]==2);
    core_pool_boot_release();
    wave=core_pool_wave(64);assert(wave && wave->frames==550 && wave->ready==2 && wave->channels==2);
    assert(core_pool_sample_channels(64)==2 && core_pool_sample_channels(0)==1 && core_pool_sample_channels(65)==1);
    /* L (even bytes 64+4k..) and R keep their own peaks: the pattern is i&255,
     * so in bin 0 L's samples start 0x4041 and R's 0x4243. */
    {short l=(short)(sample[64]<<8|sample[65]),r=(short)(sample[66]<<8|sample[67]);
     assert(wave->lo[0]<=l && wave->hi[0]>=l && wave->lo_r[0]<=r && wave->hi_r[0]>=r);
     assert(wave->lo[0]!=wave->lo_r[0] || wave->hi[0]!=wave->hi_r[0]);}
    reset_state();
    /* Core 2.8: flag ST_HZ_WAVETABLE on a canonical count boots as kind 0x81
     * in the channel table, with mono frames and bytes; on any other count
     * (file 1: 1100 samples) the entry stays a plain mono sample. */
    {u32 wid;struct st_pool_memory memory;
     wr(table_body,0x53414d50);wr(table_body+8,ST_WT_FRAMES);
     for(i=64;i<sizeof(table_body);i++)table_body[i]=(u8)(i*7);
     assert(core_hzfs_put(&core_hzfs_native_io,"table",sizeof(table_body),0,table_source,0,&wid)==1);
     set_flags(1,ST_HZ_WAVETABLE);set_flags(wid,ST_HZ_WAVETABLE);
     memset(PROJECT,0,512);core_pool_read(PROJECT,entries);
     entries[64]=0x8001;entries[65]=(u16)(0x8000|wid);core_pool_write(PROJECT,entries);
     core_pool_prepare();assert(state && state->files==2);
     for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
     assert(state->image[0xb80+64]==1 && state->image[0xb80+65]==ST_POOL_KIND_WAVETABLE);
     assert(state->frames[64]==1100 && state->frames[65]==ST_WT_FRAMES && state->channels[65]==ST_POOL_KIND_WAVETABLE);
     assert(core_pool_sample_wavetable(65)==1 && !core_pool_sample_wavetable(64) && !core_pool_sample_wavetable(66));
     assert(core_pool_sample_channels(65)==1);
     core_pool_memory(&memory);assert(memory.bytes[65]==2*ST_WT_FRAMES);
     {u32 out[5];assert(core_pool_wave_storage(65,out)==0);core_pool_boot_release();
      assert(core_pool_wave_storage(65,out)==1 && out[1]==ST_WT_FRAMES && out[2]==1);}
     /* UI API 9: a level read back from eMMC, for a machine's display. */
     {static short level[ST_WT_WAVE];u32 k,n;
      for(k=0;k<ST_WT_LEVELS;k++){
          n=ST_WT_WAVE>>k;memset(level,0x55,sizeof(level));
          assert(core_pool_wavetable_level(65,k,level,64)==1);
          /* big-endian bytes, as MAIN's shorts are on the unit */
          assert(!memcmp(level,table_body+64+2*st_wt_offset(1,k,0),2*n));
      }
      assert(!core_pool_wavetable_level(65,9,level,64) && !core_pool_wavetable_level(65,0,level,0));
      assert(!core_pool_wavetable_level(64,0,level,64) && !core_pool_wavetable_level(66,0,level,64));
      io_fail=1;assert(!core_pool_wavetable_level(65,0,level,64));io_fail=0;
      /* UI API 9: any slot's frames, for a display; a mono file reads as it is. */
      assert(core_pool_sample_read(65,0,0,0)==ST_WT_FRAMES && core_pool_sample_read(64,0,0,0)==1100);
      assert(core_pool_sample_read(65,10,5,level)==5 && !memcmp(level,table_body+64+20,10));
      assert(core_pool_sample_read(64,1090,50,level)==10 && !memcmp(level,sample+64+2180,20));   /* cut at the end */
      assert(!core_pool_sample_read(64,1100,5,level) && !core_pool_sample_read(66,0,0,0));
      io_fail=1;assert(!core_pool_sample_read(65,0,5,level));io_fail=0;}
     reset_state();
     /* Both flag bits: stereo, as before core 2.8. sample_read gives L. */
     set_flags(wid,ST_HZ_STEREO|ST_HZ_WAVETABLE);core_pool_prepare();
     for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
     assert(state->channels[65]==2 && state->frames[65]==ST_WT_FRAMES/2 && !core_pool_sample_wavetable(65));
     core_pool_boot_release();
     {static short left[8];u32 k;
      assert(core_pool_sample_read(65,0,0,0)==ST_WT_FRAMES/2 && core_pool_sample_read(65,3,4,left)==4);
      for(k=0;k<4;k++)assert(!memcmp(left+k,table_body+64+4*(3+k),2));}
     reset_state();
     /* Live load: COMMIT and ALIAS carry bit 9; AUDIO's table says 0x81. */
     set_flags(wid,ST_HZ_WAVETABLE);
     assert(VirtualAlloc((void *)(CORE_POOL_PCM&~0xffffu),0x20000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)==(void *)(CORE_POOL_PCM&~0xffffu));
     memset(PROJECT,0,512);core_pool_read(PROJECT,entries);core_pool_write(PROJECT,entries);
     core_pool_prepare();for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);core_pool_boot_release();
     core_pool_read(PROJECT,entries);entries[65]=entries[66]=(u16)(0x8000|wid);core_pool_write(PROJECT,entries);
     ui_files_allowed=1;assert(core_pool_sync()==1);ui_files_allowed=0;assert(ui_files==1);
     assert(receiver_channels[65]==ST_POOL_KIND_WAVETABLE && receiver_channels[66]==ST_POOL_KIND_WAVETABLE);
     assert(receiver_table[130]==ST_WT_FRAMES && receiver_table[132]==ST_WT_FRAMES && receiver_table[131]==receiver_table[133]);
     {const u32 *w=(const u32 *)receiver_table[131];u32 k;   /* big-endian words, as the window carries them */
      for(k=0;k<ST_WT_FRAMES/2;k++)assert(w[k]==rd(table_body+64+4*k));}
     assert(core_pool_sample_wavetable(65)==1 && core_pool_sample_wavetable(66)==1);
     core_pool_read(PROJECT,entries);entries[65]=entries[66]=0;core_pool_write(PROJECT,entries);
     assert(core_pool_sync()==1 && receiver_channels[65]==1 && receiver_channels[66]==1 && !receiver_table[130]);
     reset_state();assert(VirtualFree((void *)(CORE_POOL_PCM&~0xffffu),0,MEM_RELEASE));
     /* Leave what the stereo case left: file 1 stereo in position 65. */
     set_flags(1,ST_HZ_STEREO);memset(PROJECT,0,512);core_pool_read(PROJECT,entries);
     entries[64]=0x8001;core_pool_write(PROJECT,entries);}
    /* Budget snapshots exclude stock/lower slots and deduplicate upper aliases.
     * Dry-run rejection must leave every descriptor and the mailbox untouched. */
    core_pool_prepare();for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
    core_pool_boot_release();
    {
        struct st_pool_memory memory;struct st_hzfs fs;int opened=0;
        u32 calls=receiver_calls;u32 saved_pointer=state->pointer[64];
        core_pool_memory(&memory);
        assert(memory.total==66711552u && memory.used==4096 && memory.bytes[64]==2200);
        entry(65,550,saved_pointer,2);state->code[65]=0x8001;
        core_pool_memory(&memory);assert(memory.used==4096 && memory.bytes[65]==2200);
        entry(0,550,saved_pointer+4096,2);state->code[0]=0x8001;
        core_pool_memory(&memory);assert(memory.used==4096);
        for(i=0;i<128;i++)state->wanted[i]=state->code[i];
        state->wanted[66]=0x8002;
        entry(64,(CORE_POOL_END-CORE_POOL_PCM)/2,CORE_POOL_PCM,1);
        assert(preflight(&fs,&opened)==-2);if(opened>0)core_hzfs_close(&fs);
        assert(receiver_calls==calls && state->pointer[64]==saved_pointer && !state->frames[66]);
        core_pool_write(PROJECT,state->wanted);assert(core_pool_sync()==-2);
        assert(receiver_calls==calls && state->pointer[64]==saved_pointer && !state->frames[66]);
        /* Fragmentation: sufficient total free space, no two-page hole. */
        entry(64,(CORE_POOL_END-CORE_POOL_PCM-4096)/2,CORE_POOL_PCM+2048,1);
        entry(65,0,0,1);state->code[65]=0;state->wanted[65]=0;
        entry(0,0,0,1);state->code[0]=0;state->wanted[0]=0;
        opened=0;assert(preflight(&fs,&opened)==-2);if(opened>0)core_hzfs_close(&fs);
        /* A two-page free tail fits exactly. Removal frees the old extent. */
        entry(64,(CORE_POOL_END-CORE_POOL_PCM-4096)/2,CORE_POOL_PCM,1);
        opened=0;assert(preflight(&fs,&opened)==1);if(opened>0)core_hzfs_close(&fs);
        state->wanted[64]=0;opened=0;assert(preflight(&fs,&opened)==1);if(opened>0)core_hzfs_close(&fs);
        /* Two new files: the first fits, the second does not. Neither may
         * reach AUDIO, and the existing large descriptor stays published. */
        entry(64,0,0,1);state->code[64]=0;
        entry(127,(CORE_POOL_END-CORE_POOL_PCM-4096)/2,CORE_POOL_PCM,1);state->code[127]=0x8003;
        for(i=0;i<128;i++)state->wanted[i]=state->code[i];
        state->wanted[64]=0x8001;state->wanted[65]=0x8002;
        core_pool_write(PROJECT,state->wanted);assert(core_pool_sync()==-2);
        assert(receiver_calls==calls && !state->frames[64] && !state->frames[65] && state->code[127]==0x8003);
    }
    reset_state();
    /* Full legal stock capacity and a mixture of empty, short and rejected
     * oversize headers. Compare every byte, including page boundary splits. */
    /* Core 2.16: mode 0 reads ahead, and prepares each page as the sender's
     * kick does, before the sender asks for it; mode 1's window reads fail
     * and each page falls back to its exact read; mode 2 has no window. All
     * three send the same bytes. */
    for(u32 mode=0;mode<3;mode++)
    for(u32 variant=0;variant<2;variant++){
        u32 total=0,at=0,count,reads;u8 *expected;
        fail_large=mode==1;fail_ahead=mode==2;large_reads=0;
        for(i=0;i<64;i++){
            stock_lengths[i]=variant?(i%4==0?0:i%4==1?1:i%4==2?2047:240001):240000;
            total+=4+2*(stock_lengths[i]<=240000?stock_lengths[i]:0);
        }
        expected=malloc(total);assert(expected);
        for(i=0;i<64;i++){
            u32 n=stock_lengths[i]<=240000?stock_lengths[i]:0;wr(expected+at,n);at+=4;
            for(u32 k=0;k<n;k++){expected[at++]=(u8)i;expected[at++]=(u8)i;}
        }
        memset(PROJECT,0,512);core_pool_prepare();assert(core_pool_stock_bytes==total);
        assert(!ahead==(mode==2));
        count=(total+2047)/2048;reads=stock_reads;
        for(i=0;i<count;i++){
            u32 n=total-i*2048,before;if(n>2048)n=2048;
            if(!mode && i)core_pool_prefetch(i);
            before=stock_reads;
            page=core_pool_stock_page(i);assert(!memcmp(page,expected+i*2048,n));
            if(!mode && i)assert(stock_reads==before);   /* prepared at the kick */
            for(u32 k=n;k<2048;k++)assert(!page[k]);
        }
        reads=stock_reads-reads;
        /* 480064 bytes a slot: 8 windows of 64 KiB, against 15001 pages. */
        if(!mode && !variant)assert(reads<=64*8 && large_reads>=64*7);
        if(mode==2)assert(!large_reads && reads>=count);
        if(mode==1)assert(large_reads==1 && reads>=count);   /* one failed window, then pages */
        printf("stock reads mode %u variant %u: %u for %u pages\n",mode,variant,reads,count);
        for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
        core_pool_boot_release();
        if(!variant)for(i=0;i<64;i++){
            u32 before=stock_reads;
            wave=core_pool_wave(i);assert(wave && wave->ready==2 && wave->frames==240000);
            core_pool_wave_idle(i,ST_MACHINE_WAVE_IDLE_FRAMES);assert(stock_reads==before);
            for(u32 k=0;k<96;k++)assert(wave->lo[k]==(short)(i*257) && wave->hi[k]==(short)(i*257));
        }
        core_pool_boot_release();assert(!boot && !ahead);core_pool_boot_release();free(expected);reset_state();
    }
    fail_large=fail_ahead=0;
    /* One or two failed header reads recover at boot. A third failure leaves
     * only that slot empty. A readable empty slot does not cause a retry. */
    {
        const u32 slot=17;
        stock_header_fail_lba=(slot+8)<<10;
        for(i=0;i<64;i++)stock_lengths[i]=4;
        stock_lengths[slot+1]=0;
        for(u32 failures=1;failures<=3;failures++){
            u32 before=stock_reads,retries=failures<3?failures:2;
            u32 expected=failures<3?4:0;
            stock_header_failures=failures;
            core_pool_prepare();
            assert(stock_reads==before+64+retries && !stock_header_failures);
            core_pool_stock_page(0);
            for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
            assert(rd(state->image+0xc00+slot*8)==expected);
            assert(rd(state->image+0xc00+(slot-1)*8)==4);
            assert(rd(state->image+0xc00+(slot+1)*8)==0);
            assert(rd(state->image+0xc00+(slot+2)*8)==4);
            reset_state();
        }
    }
    /* Missing disk and a failed mid-stream read retain a safe empty/silent
     * result and never publish an exact waveform for failed PCM. */
    stock_io_fail=1;core_pool_prepare();assert(core_pool_stock_bytes==256);
    page=core_pool_stock_page(0);for(i=0;i<2048;i++)assert(!page[i]);reset_state();stock_io_fail=0;
    for(i=0;i<64;i++)stock_lengths[i]=4;
    core_pool_prepare();stock_io_fail=1;core_pool_stock_page(0);stock_io_fail=0;
    core_pool_boot_release();{u32 before=stock_reads;core_pool_wave_idle(0,2048);
      wave=core_pool_wave(0);assert(stock_reads==before && (!wave || !wave->ready));}reset_state();
    fail_allocations=1;core_pool_prepare();assert(!state && !boot && core_pool_stock_bytes==256);
    page=core_pool_stock_page(0);for(i=0;i<2048;i++)assert(!page[i]);fail_allocations=0;
    fail_boot=1;core_pool_prepare();assert(!state && !boot);fail_boot=0;reset_state();
    /* Core 2.10.1: a project can name a library sample that no longer exists
     * (a factory erase of the library, then new uploads). Boot leaves its slot
     * empty; a later sync (Sample Manager adding another sample) must too,
     * instead of failing the whole pool with AUDIO ERROR. The reference stays
     * in the project. */
    assert(VirtualAlloc((void *)(CORE_POOL_PCM&~0xffffu),0x20000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)==(void *)(CORE_POOL_PCM&~0xffffu));
    memset(PROJECT,0,512);core_pool_read(PROJECT,entries);entries[64]=0xf000;core_pool_write(PROJECT,entries);
    {u32 missing=core_pool_report[3];
     core_pool_prepare();for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);core_pool_boot_release();
     assert(core_pool_report[3]==missing+1 && !state->frames[64] && !state->code[64]);}
    for(i=0;i<128;i++){receiver_table[2*i]=state->frames[i];receiver_table[2*i+1]=state->pointer[i];receiver_channels[i]=1;}
    core_pool_read(PROJECT,entries);entries[65]=0x8002;core_pool_write(PROJECT,entries);
    ui_files=0;ui_files_allowed=1;assert(core_pool_sync()==1);ui_files_allowed=0;
    assert(ui_files==1 && state->code[65]==0x8002 && state->frames[65]==1100 && receiver_table[130]==1100);
    assert(!state->frames[64] && !state->code[64] && !receiver_table[128]);
    core_pool_read(PROJECT,entries);assert(entries[64]==0xf000 && entries[65]==0x8002);
    /* Removing a slot syncs the same record: it succeeds as well. */
    entries[65]=0;core_pool_write(PROJECT,entries);assert(core_pool_sync()==1 && !receiver_table[130] && !state->frames[65]);
    /* A library that cannot be read still refuses the sync, as before. */
    entries[65]=0x8002;core_pool_write(PROJECT,entries);
    io_fail=1;assert(core_pool_sync()==-1 && !state->frames[65]);io_fail=0;
    /* No library at all (both catalogue windows blank, a factory erase):
     * every library slot is missing; once the library is back, a sync loads it. */
    {static unsigned char saved[2][0x80000];memcpy(saved,disk,sizeof(saved));memset(disk,0,sizeof(saved));
     assert(core_pool_sync()==1 && !state->frames[65] && !state->code[65] && !receiver_table[130]);
     memcpy(disk,saved,sizeof(saved));}
    ui_files_allowed=1;assert(core_pool_sync()==1);ui_files_allowed=0;
    assert(state->frames[65]==1100 && receiver_table[130]==1100 && !state->frames[64]);
    reset_state();
    {u8 scratch[WAVE_RECORD_BYTES] __attribute__((aligned(16)));
     u32 before=wave_reads;
     /* Two sectors in an owned extent are required. Crossing into either
      * sector with the logical SAMP body disallows even a cache probe. */
     core_pool_wave_boot_begin(CORE_POOL_HZ|1,(ST_HZ_WINDOW-WAVE_RECORD_BYTES-64)/2+1,
                               1,ST_HZ_DATA<<10,0,scratch);
     core_pool_wave_boot_finish(0,0,scratch);
     assert(wave_reads==before);}
    reset_state();
    /* A stereo file crosses the byte cap twice. The tail peaks must land in
     * the last bin, and corruption past the first read must fail the CRC. */
    {static u8 stereo[64+4*16385];u8 *pcm;
     wr(stereo,0x53414d50);wr(stereo+8,2*16385);
     wr(stereo+sizeof(stereo)-4,0x7fff8000);
     assert(core_hzfs_put(&core_hzfs_native_io,"stereo",sizeof(stereo),0,stereo_source,stereo,&id)==1);
     set_flags(id,ST_HZ_STEREO);
     memset(PROJECT,0,512);core_pool_read(PROJECT,entries);entries[64]=(u16)(CORE_POOL_HZ|id);
     core_pool_write(PROJECT,entries);core_pool_prepare();
     fail_allocations=1;
     for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
     fail_allocations=0;
     core_pool_boot_release();assert(state->frames[64]==16385);
     pcm=disk[(state->map[64][0]>>10)-0x600]+64;
     pcm[32768]^=1;
     for(i=0;i<3;i++)core_pool_wave_idle(64,ST_MACHINE_WAVE_IDLE_FRAMES);
     wave=core_pool_wave(64);assert(wave && !wave->ready);
     pcm[32768]^=1;
     core_pool_wave_idle(64,ST_MACHINE_WAVE_IDLE_FRAMES);assert(!wave->ready);
     core_pool_wave_idle(64,ST_MACHINE_WAVE_IDLE_FRAMES);assert(!wave->ready);
     core_pool_wave_idle(64,ST_MACHINE_WAVE_IDLE_FRAMES);
     assert(wave->ready==2 && wave->channels==2 && wave->hi[95]==32767 && wave->lo_r[95]==-32768);}
    reset_state();
    /* Core 2.14: version 2 records name library samples by their body CRC. */
    {static unsigned char a[sizeof(sample)],b[sizeof(sample)],c[sizeof(sample)];
     u32 ia,ib,ic,key_a,key_b;u8 record[CORE_POOL_RECORD];
     memset(disk,0,sizeof(disk));assert(core_hzfs_ensure(&core_hzfs_native_io)==1);
     memcpy(a,sample,sizeof(a));a[12]='a';memcpy(b,sample,sizeof(b));b[12]='b';
     memcpy(c,sample,sizeof(c));c[12]='c';c[100]^=0x55;
     assert(core_hzfs_put(&core_hzfs_native_io,"a",sizeof(a),0,stereo_source,a,&ia)==1);
     assert(core_hzfs_put(&core_hzfs_native_io,"b",sizeof(b),0,stereo_source,b,&ib)==1);
     key_a=library_crc(ia);key_b=library_crc(ib);assert(key_a && key_b && key_a!=key_b);
     /* Stock alone, and stock with files: version 2, a key for each file. */
     memset(PROJECT,0,512);core_pool_read(PROJECT,entries);core_pool_write(PROJECT,entries);
     assert(core_pool_valid(PROJECT) && record_version(PROJECT)==2 && !record_key(PROJECT,64));
     entries[64]=(u16)(CORE_POOL_HZ|ia);entries[65]=(u16)(CORE_POOL_HZ|ib);core_pool_write(PROJECT,entries);
     assert(record_version(PROJECT)==2 && record_key(PROJECT,64)==key_a && record_key(PROJECT,65)==key_b);
     /* Before any sync a key has no file yet. Boot binds and loads both. */
     core_pool_read(PROJECT,entries);assert(entries[64]==CORE_POOL_MISSING && entries[65]==CORE_POOL_MISSING);
     for(i=0;i<64;i++)assert(entries[i]==i+1);
     core_pool_prepare();assert(state->files==2);
     for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);core_pool_boot_release();
     core_pool_read(PROJECT,entries);
     assert(entries[64]==(CORE_POOL_HZ|ia) && entries[65]==(CORE_POOL_HZ|ib));
     assert(state->frames[64]==1100 && state->frames[65]==1100 && state->file_crc[64]==key_a);
     for(i=0;i<128;i++){receiver_table[2*i]=state->frames[i];receiver_table[2*i+1]=state->pointer[i];receiver_channels[i]=1;}
     /* Delete sample a: the next sync retires it, and the slot reads MISSING
      * while the record keeps its key. */
     assert(core_hzfs_remove(&core_hzfs_native_io,ia)==1);
     {u32 missing=core_pool_report[3];assert(core_pool_sync()==1 && core_pool_report[3]==missing+1);}
     assert(!state->frames[64] && !receiver_table[128] && state->frames[65]==1100);
     core_pool_read(PROJECT,entries);assert(entries[64]==CORE_POOL_MISSING && record_key(PROJECT,64)==key_a);
     /* Another edit writes MISSING back: the key stays; the emptied slot goes. */
     entries[65]=0;core_pool_write(PROJECT,entries);
     assert(record_version(PROJECT)==2 && record_key(PROJECT,64)==key_a && !record_key(PROJECT,65));
     assert(core_pool_sync()==1 && !state->frames[65] && !receiver_table[130]);
     /* Upload a again: a new id, the same body. The next sync finds it. */
     assert(core_hzfs_put(&core_hzfs_native_io,"a",sizeof(a),0,stereo_source,a,&ic)==1 && ic!=ia);
     ui_files=0;ui_files_allowed=1;assert(core_pool_sync()==1);ui_files_allowed=0;
     assert(ui_files==1 && state->code[64]==(CORE_POOL_HZ|ic) && state->frames[64]==1100 && receiver_table[128]==1100);
     core_pool_read(PROJECT,entries);assert(entries[64]==(CORE_POOL_HZ|ic));
     /* Project load takes the saved record as it is; its keys are bound again. */
     memcpy(record,PROJECT+CORE_POOL_OFFSET,sizeof(record));
     memset(project_sector,0,512);memcpy(project_sector+CORE_POOL_OFFSET,record,sizeof(record));
     wr(project_sector,0xbeefbaceu);core_pool_empty(PROJECT);
     core_pool_after_load(0,1);assert(!memcmp(PROJECT+CORE_POOL_OFFSET,record,sizeof(record)));
     core_pool_read(PROJECT,entries);assert(entries[64]==(CORE_POOL_HZ|ic) && state->frames[64]==1100);
     /* Two positions with the same sample share one file and one transfer. */
     entries[65]=(u16)(CORE_POOL_HZ|ic);core_pool_write(PROJECT,entries);
     assert(record_key(PROJECT,65)==key_a);
     ui_files=0;ui_files_allowed=1;assert(core_pool_sync()==1);ui_files_allowed=0;
     assert(!ui_files && state->pointer[65]==state->pointer[64] && state->frames[65]==1100);
     /* The same body twice in the library (another catalogue name): a position
      * keeps the file it was given while that file exists, then takes the other. */
     {u32 twin;
      assert(core_hzfs_put(&core_hzfs_native_io,"a copy",sizeof(a),0,stereo_source,a,&twin)==1 && library_crc(twin)==key_a);
      core_pool_read(PROJECT,entries);entries[65]=(u16)(CORE_POOL_HZ|twin);core_pool_write(PROJECT,entries);
      assert(record_key(PROJECT,65)==key_a);
      ui_files_allowed=1;assert(core_pool_sync()==1);ui_files_allowed=0;
      core_pool_read(PROJECT,entries);assert(entries[64]==(CORE_POOL_HZ|ic) && entries[65]==(CORE_POOL_HZ|twin));
      assert(core_pool_sync()==1);core_pool_read(PROJECT,entries);assert(entries[65]==(CORE_POOL_HZ|twin));
      assert(core_hzfs_remove(&core_hzfs_native_io,twin)==1);
      ui_files_allowed=1;assert(core_pool_sync()==1);ui_files_allowed=0;
      core_pool_read(PROJECT,entries);assert(entries[65]==(CORE_POOL_HZ|ic) && state->frames[65]==1100);}
     reset_state();
     /* A factory erase, then other uploads: ids start at 1 again. A key finds
      * no file of another body, where an id would have named one. */
     memset(disk,0,sizeof(disk));assert(core_hzfs_ensure(&core_hzfs_native_io)==1);
     assert(core_hzfs_put(&core_hzfs_native_io,"c",sizeof(c),0,stereo_source,c,&id)==1 && id==1);
     core_pool_prepare();assert(!state->files);
     for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);core_pool_boot_release();
     assert(!state->frames[64] && !state->frames[65] && record_key(PROJECT,64)==key_a);
     core_pool_read(PROJECT,entries);assert(entries[64]==CORE_POOL_MISSING);
     reset_state();
     /* Version 1 records still load. One whose 1..64 are stock and whose files
      * the library holds becomes version 2; any other stays as it is. */
     for(i=0;i<128;i++)entries[i]=i<64?i+1:0;
     entries[64]=0x8001;legacy(PROJECT,entries);
     core_pool_prepare();assert(state->files==1 && record_version(PROJECT)==2 && record_key(PROJECT,64)==library_crc(1));
     core_pool_read(PROJECT,entries);assert(entries[64]==0x8001);reset_state();
     entries[65]=0x8009;legacy(PROJECT,entries);
     core_pool_prepare();assert(state->files==1 && record_version(PROJECT)==1);
     core_pool_read(PROJECT,entries);assert(entries[64]==0x8001 && entries[65]==0x8009);reset_state();
     entries[65]=0;entries[0]=2;legacy(PROJECT,entries);
     core_pool_prepare();assert(state->files==1 && record_version(PROJECT)==1);
     core_pool_read(PROJECT,entries);assert(entries[0]==2 && entries[64]==0x8001);reset_state();
     /* A file whose key cannot be read is written as version 1, as before. */
     entries[0]=1;io_fail=1;core_pool_write(PROJECT,entries);io_fail=0;
     assert(record_version(PROJECT)==1);core_pool_read(PROJECT,entries);assert(entries[64]==0x8001);
     /* Stock in 65..128 needs version 1 too. */
     entries[64]=5;core_pool_write(PROJECT,entries);assert(record_version(PROJECT)==1);
     /* Version 2 is checked: a changed key fails the record's CRC. */
     entries[64]=0x8001;core_pool_write(PROJECT,entries);assert(record_version(PROJECT)==2);
     PROJECT[CORE_POOL_OFFSET+16]^=1;assert(!core_pool_valid(PROJECT));
     PROJECT[CORE_POOL_OFFSET+16]^=1;assert(core_pool_valid(PROJECT));}
    /* Core 2.18.0: a version 3 library and a file in two runs (3 units, then
     * 8 elsewhere). Boot pages, the WAV1 record at the end of its units, the
     * map for UI reads, and a live load all follow the runs. */
    reset_state();
    {static u8 big[64+2*20000];static short got[400];u32 v,k,before;const u32 *m;u32 out[5];
     memset(disk,0,2*0x80000);assert(core_hzfs_ensure_version(&core_hzfs_native_io,3)==1);
     wr(big,0x53414d50);wr(big+8,20000);for(k=64;k<sizeof(big);k++)big[k]=(u8)(k*13+k/7);
     assert(core_hzfs_put(&core_hzfs_native_io,"split",sizeof(big),0,stereo_source,big,&v)==1);
     split_v3(v,3,0x30280);record_lba=((0x30280u+8)<<3)-2;
     memset(PROJECT,0,512);core_pool_read(PROJECT,entries);entries[64]=(u16)(CORE_POOL_HZ|v);core_pool_write(PROJECT,entries);
     core_pool_prepare();assert(state && state->files==1);before=wave_writes;
     for(i=0;i<state->data_pages;i++){
         page=core_pool_boot_page(i,&wire);k=sizeof(big)-64-2048*i;if(k>2048)k=2048;
         assert(!memcmp(page,big+64+2048*i,k));
     }
     for(;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
     assert(state->frames[64]==20000 && wave_writes==before+1 && core_pool_wave(64)->ready==2);
     assert(core_pool_wave_storage(64,out)==0);core_pool_boot_release();
     assert(core_pool_wave_storage(64,out)==1);m=(const u32 *)out[3];
     assert(m[0]==0x30100u<<3 && m[1]==24 && m[2]==0x30280u<<3 && m[3]==64 && !m[5]);
     /* Frames 6000..6199 cross the runs (byte 12288 of the body). */
     assert(core_pool_sample_read(64,6000,200,got)==200 && !memcmp(got,big+64+12000,400));
     /* The next boot finds the record and does not write it again. */
     reset_state();core_pool_prepare();before=wave_writes;
     for(i=0;i<core_pool_boot_pages;i++)core_pool_boot_page(i,&wire);
     assert(state->frames[64]==20000 && wave_writes==before);core_pool_boot_release();
     /* Live: the slot moves to 65, read from the library by runs. */
     for(i=0;i<128;i++){receiver_table[2*i]=state->frames[i];receiver_table[2*i+1]=state->pointer[i];receiver_channels[i]=1;}
     core_pool_read(PROJECT,entries);entries[64]=0;entries[65]=(u16)(CORE_POOL_HZ|v);core_pool_write(PROJECT,entries);
     ui_files=0;ui_files_allowed=1;assert(core_pool_sync()==1);ui_files_allowed=0;
     assert(ui_files==1 && state->frames[65]==20000 && !state->map[64] && state->map[65]);
     memset(got,0,sizeof(got));assert(core_pool_sample_read(65,6000,200,got)==200 && !memcmp(got,big+64+12000,400));
     record_lba=0;}
    reset_state();assert(VirtualFree((void *)(CORE_POOL_PCM&~0xffffu),0,MEM_RELEASE));
    if(waves)fw_free(waves);if(saved_record)fw_free(saved_record);assert(!live);
    assert(VirtualFree(project_ram,0,MEM_RELEASE));
    assert(VirtualFree((void *)0x10000000u,0,MEM_RELEASE));assert(VirtualFree((void *)0x43bd0000u,0,MEM_RELEASE));
    puts("PASS: project pool codecs/migration, version 2 content keys (delete and upload again, factory erase, legacy conversion), snapshot/validation, stock preservation, boot page mapping, full long-sample CRC, shared transfer, a stereo entry and a wavetable entry (and its levels read back), the cursors leaving System info its turn, a version 3 file in two runs (boot pages, WAV1 record, UI reads, live load)");return 0;
}
