/* SPDX-License-Identifier: GPL-2.0-or-later
 * Generic project sample pool. Native stock PCM and its 64 descriptors remain
 * native. High-zone PCM uses the upper sample-store region. Boot transfers share
 * the stock sender, handshake and progress bar; no disk IO runs in an IRQ.
 * Core 1.8: an HZFS entry with flag ST_HZ_STEREO holds interleaved L, R; its
 * frames field counts 16-bit samples as before. On AUDIO the descriptor counts
 * frame pairs and the channel table says 2 (audio-pool.c).
 * Core 2.8: an entry with flag ST_HZ_WAVETABLE and a canonical count
 * (wavetable.h) is a mono wavetable. Its kind byte is 0x81 on both CPUs and
 * travels in bit 9 of the slot; its frames and bytes are a mono sample's.
 * Core 2.14: a version 2 project record names library samples by content (the
 * body CRC32 the catalogue keeps), so a sample deleted and uploaded again is
 * found again. Modules still see u16 codes: the core binds each key to the
 * file id it resolves to (SAMPLE-POOL.md, "Project record").
 */
#include "sample-pool.h"
#include "crc.h"
#include <syntakt/machines.h>
#include "hzfs.h"
#include "cold.h"
typedef pool_u8 u8;typedef pool_u16 u16;typedef pool_u32 u32;
#define PROJECT ((u8 *)0x40653514u)
/* CPU2 is byte-identical in 1.41/1.42. This is an AUDIO address, not MAIN. */
#define STOCK_AUDIO 0x4004f750u
#define WIRE_FIRST 0x8001u  /* core 2.2: CORE_POOL_AUDIO is page 8001 */
#define IMAGE_MAGIC 0x454c5031u
#define POOL_V1 0x00010080u  /* version 1, 128 u16 references */
#define POOL_V2 0x00020040u  /* version 2, 64 u32 keys for positions 65..128 */
extern void *fw_malloc(u32);extern void fw_free(void *);
extern int fw_mmc_read(u32,u32,void *);
extern u32 fw_mmc_ready[],fw_mmc_sectors[];
extern u32 core_machine_pages;
extern const u32 core_pool_image_bytes;  /* 2.1.1: the header and code kept resident (pool_audio.py) */
struct file_plan {u32 id,*map,frames,crc,offset,pages,sum,last,bad,channels;char name[17];};
struct pool_state {
    u8 image[4096] __attribute__((aligned(16)));
    u16 wanted[128],code[128];
    u32 frames[128],pointer[128],stock_frames[64],stock_pointer[64];
    u32 *map[128],file_crc[128],stock_map[64][4];
    u8 stock_changed[64];
    u8 channels[128];
    char names[128][17];
    struct file_plan file[128];
    u32 files,data_pages,last_ordinal,boot_finished,seq,fault,query,query_age;
    struct st_machine_cursor cursors[16];   /* core 2.8: 8 + t is track t's second */
    struct st_machine_marks marks[8];       /* core 2.11: each digital track's display marks */
    u32 key[64];u16 bound[64];   /* core 2.14: PROJECT's keys, 65..128, and their codes or MISSING */
};
static struct pool_state *state;
/* TASK-only boot scratch. No aggregate PCM allocation or fixed native blob.
 * Released after the final native sender memcpy, before the completion kick. */
struct boot_buffers {u8 page[2048],read[3072];};
static struct boot_buffers *boot;
/* Core 2.16: boot read-ahead. One eMMC command per 64 KiB of a sample instead
 * of one per 2 KiB page (each with its mutexes, three interrupts and task
 * switches, and up to 1 KiB read twice). The window never runs past the
 * sample's own sectors. A failed window read falls back to the page's exact
 * read, and the rest of the boot reads page by page, as before; so does a
 * boot without the allocation. */
#define AHEAD_SECTORS 128u
static u8 *ahead;static void *ahead_block;static u32 ahead_lba,ahead_count;
static const u8 *boot_read(u32 lba,u32 sectors,u32 limit)
{
    u32 n;
    if(ahead){
        if(lba>=ahead_lba && lba+sectors<=ahead_lba+ahead_count)return ahead+((lba-ahead_lba)<<9);
        n=limit<AHEAD_SECTORS?limit:AHEAD_SECTORS;if(n<sectors)n=sectors;
        ahead_count=0;
        if(n<=AHEAD_SECTORS && !fw_mmc_read(lba,n<<9,ahead)){ahead_lba=lba;ahead_count=n;return ahead;}
        ahead=0;   /* a window read failed: the rest of this boot reads page by page */
    }
    return fw_mmc_read(lba,sectors<<9,boot->read)?0:boot->read;
}
static u32 stock_last=0xffffffffu,boot_stock_wave;
u32 core_pool_map_sector(const u32 *m,u32 s,u32 *left)
{for(;m && m[1];m+=2){if(s<m[1]){*left=m[1]-s;return m[0]+s;}s-=m[1];}return 0;}
int core_pool_map_read(const u32 *m,u32 s,u32 bytes,u8 *out)
{
    u32 left,lba,n;
    while(bytes){
        lba=core_pool_map_sector(m,s,&left);if(!lba)return -1;
        n=left<<9;if(n>bytes)n=bytes;if(fw_mmc_read(lba,n,out))return -1;
        out+=n;s+=n>>9;bytes-=n;
    }return 0;
}
static u32 map_sectors(const u32 *m){u32 n=0;for(;m[1];m+=2)n+=m[1];return n;}
/* Maps come from the HZFS allocator (core_hzfs_map) and go back to it. */
static u32 *dup_map(const u32 *m)
{u32 n=2,*d,i;if(!m)return 0;while(m[n-1])n+=2;d=core_hzfs_native_io.alloc(4*n);if(!d)return 0;for(i=0;i<n;i++)d[i]=m[i];return d;}
static void free_map(u32 *m){if(m)core_hzfs_native_io.free(m);}
static void set_map(u32 slot,u32 *m){free_map(state->map[slot]);state->map[slot]=m;}
u32 core_pool_stock_bytes=256;
u32 core_pool_boot_pages,core_pool_busy,core_pool_query_owner;
/* Core 2.16: the boot sender's timing, MAIN timer ticks (fc07000c), for
 * /mod-status words 29..31: from the first page to the last kick, the task's
 * own time in that span (page generation, mailbox copy, kick, next page's
 * preparation; the rest is waiting for AUDIO), and the pages sent. Written
 * by sample-hooks.s only. */
u32 core_pool_boot_timing[3],core_pool_boot_first,core_pool_boot_from;
u32 core_pool_report[8]; /* available, planned files, loaded files, missing, bytes, errors, used, free */
static u8 *saved_record;static u32 saved_valid;
static u32 rd(const u8 *p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static void wr(u8 *p,u32 v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
/* Task-only copies use the native byte-counted primitives; avoid replicating
 * large inline copy/clear loops in the resident 64 KiB core. */
extern void *fw_memcpy(void *,const void *,u32),*fw_memset(void *,int,u32);
#define cp fw_memcpy
#define zero(p,n) fw_memset(p,0,n)
#define crc(c,p,n) core_crc_update(c,p,n)
static u32 adler(const u8 *p,u32 n)
{u32 a=1,b=0;while(n--){a+=*p++;if(a>=65521)a-=65521;b+=a;if(b>=65521)b-=65521;}return b<<16|a;}
int core_pool_available(void){return rd(core_pool_image)==IMAGE_MAGIC && rd(core_pool_image+4)==4096;}
static u32 rd16(const u8 *p){return (u32)p[0]<<8|p[1];}
/* Version 1: 128 u16 references. Version 2 (core 2.14): positions 1..64 are
 * stock 1..64 and not stored; 64 u32 keys for 65..128, 0 empty. */
CORE_HOT int core_pool_valid(const u8 *project)
{
    const u8 *p=project+CORE_POOL_OFFSET;u32 i,v,h=rd(p+4);
    if(rd(p)!=0x504f4f4c || (h!=POOL_V1 && h!=POOL_V2) || rd(p+8)!=~crc(0,p+16,256))return 0;
    if(h==POOL_V1)for(i=0;i<128;i++){v=rd16(p+16+2*i);
        if(v>64 && (!(v&CORE_POOL_HZ) || v==CORE_POOL_HZ))return 0;
    }
    return 1;
}
static int is_v2(const u8 *project)
{return core_pool_valid(project) && rd(project+CORE_POOL_OFFSET+4)==POOL_V2;}
/* A key's code: PROJECT's binding of that position first, then any position's.
 * A key no sync has found in the library reads as CORE_POOL_MISSING. */
static u32 bound_code(u32 slot,u32 key)
{
    u32 j;if(!key)return 0;if(!state)return CORE_POOL_MISSING;
    if(state->key[slot]==key)return state->bound[slot];
    for(j=0;j<64;j++)if(state->key[j]==key)return state->bound[j];
    return CORE_POOL_MISSING;
}
void core_pool_read(const u8 *project,u16 *out)
{
    const u8 *p=project+CORE_POOL_OFFSET;u32 i;
    if(!core_pool_valid(project)){for(i=0;i<128;i++)out[i]=i<64?i+1:0;return;}
    if(rd(p+4)==POOL_V2){
        for(i=0;i<64;i++){out[i]=(u16)(i+1);out[64+i]=(u16)bound_code(i,rd(p+16+4*i));}
        return;
    }
    for(i=0;i<128;i++)out[i]=(u16)rd16(p+16+2*i);
}
static void seal(u8 *p,u32 header)
{wr(p,0x504f4f4c);wr(p+4,header);wr(p+8,~crc(0,p+16,256));wr(p+12,0);}
static void write_v2(u8 *project,const u32 *keys,const u16 *codes)
{
    u8 *p=project+CORE_POOL_OFFSET;u32 i;
    for(i=0;i<64;i++){wr(p+16+4*i,keys[i]);
        if(state && project==PROJECT){state->key[i]=keys[i];state->bound[i]=keys[i]?codes[i]:0;}}
    seal(p,POOL_V2);
}
static int find_file(struct st_hzfs *fs,u32 id,struct st_sample_entry *out);
/* Version 2 when it can say everything: stock 1..64 in place, and for each
 * file in 65..128 a key. A position this record already binds keeps its key;
 * a new file's key is its body CRC, read from the library. MISSING keeps the
 * key the record holds there. Otherwise version 1, as before core 2.14. */
void core_pool_write(u8 *project,const u16 *entries)
{
    u8 *p=project+CORE_POOL_OFFSET;u32 keys[64],i,n,old=is_v2(project),ok=1;u16 codes[64];
    struct st_hzfs fs;struct st_sample_entry e;int opened=0;
    for(i=0;i<64;i++)if(entries[i]!=i+1)ok=0;
    for(i=0;ok && i<64;i++){
        n=entries[64+i];keys[i]=0;codes[i]=(u16)n;
        if(!n)continue;
        if(n==CORE_POOL_MISSING){
            if(old)keys[i]=rd(p+16+4*i);
            if(!keys[i] && state && project==PROJECT && state->bound[i]==n)keys[i]=state->key[i];
            continue;
        }
        if(!(n&CORE_POOL_HZ)){ok=0;break;}
        if(state && project==PROJECT && state->bound[i]==n && state->key[i]){keys[i]=state->key[i];continue;}
        if(!opened)opened=core_hzfs_open(&fs,&core_hzfs_native_io)==1?1:-1;
        if(opened<0 || !find_file(&fs,n&0x7fff,&e) || !e.crc){ok=0;break;}
        keys[i]=e.crc;
    }
    if(opened>0)core_hzfs_close(&fs);
    if(ok){write_v2(project,keys,codes);return;}
    for(i=0;i<128;i++){p[16+2*i]=entries[i]>>8;p[17+2*i]=(u8)entries[i];}
    seal(p,POOL_V1);
}
/* Has the record a library file to look for: a key, or a version 1 code? */
static int names_files(void)
{
    const u8 *p=PROJECT+CORE_POOL_OFFSET;u32 i;
    if(!core_pool_valid(PROJECT))return 0;
    for(i=0;i<64;i++)if(rd(p+4)==POOL_V2?rd(p+16+4*i)!=0:(rd16(p+16+2*(64+i))&CORE_POOL_HZ)!=0)return 1;
    if(rd(p+4)==POOL_V1)for(i=0;i<64;i++)if(rd16(p+16+2*i)&CORE_POOL_HZ)return 1;
    return 0;
}
/* With the library open: bind each key of a version 2 PROJECT record to a
 * file whose body CRC it is, or MISSING. A position keeps the file it is bound
 * to while that file still has the key (the first pass); otherwise it takes
 * the first such file (files with the same body are the same sample). A
 * version 1 record whose 1..64 are stock and whose every file the library
 * holds becomes version 2 (the user saves to keep it); any other stays as it
 * is. Works in the binding table itself: sync's stack is already deep. */
static __attribute__((noinline)) void resolve(struct st_hzfs *fs)
{
    const u8 *p=PROJECT+CORE_POOL_OFFSET;u32 i,k,n,v2,key,pass,kept[2]={0,0};
    u32 *keys;u16 *codes;struct st_sample_entry e;
    if(!state || !core_pool_valid(PROJECT))return;
    keys=state->key;codes=state->bound;v2=rd(p+4)==POOL_V2;
    if(!v2)for(i=0;i<64;i++){
        n=rd16(p+16+2*(64+i));
        if(rd16(p+16+2*i)!=i+1 || (n && (!(n&CORE_POOL_HZ) || n==CORE_POOL_MISSING)))return;
    }
    for(i=0;i<64;i++){
        if(!v2){keys[i]=0;codes[i]=(u16)rd16(p+16+2*(64+i));continue;}
        key=rd(p+16+4*i);
        if(!key)codes[i]=0;else if(keys[i]!=key)codes[i]=CORE_POOL_MISSING;
        keys[i]=key;
    }
    for(pass=0;pass<2;pass++){
        if(pass)for(i=0;i<64;i++)if(keys[i] && !(kept[i>>5]>>(i&31)&1))codes[i]=CORE_POOL_MISSING;
        for(k=0;k<core_hzfs_count(fs);k++){
            if(core_hzfs_entry(fs,k,&e)!=1 || !e.crc || !e.frames || e.id>=0x7fff)continue;
            for(i=0;i<64;i++){
                if(!v2){if(codes[i]==(CORE_POOL_HZ|e.id))keys[i]=e.crc;continue;}
                if(keys[i]!=e.crc)continue;
                if(!pass){if(codes[i]==(CORE_POOL_HZ|e.id))kept[i>>5]|=1u<<(i&31);}
                else if(codes[i]==CORE_POOL_MISSING)codes[i]=(u16)(CORE_POOL_HZ|e.id);
            }
        }
        if(!v2)break;
    }
    if(v2)return;
    for(i=0;i<64;i++)if(codes[i] && !keys[i])return;
    write_v2(PROJECT,keys,codes);
}
extern int core_parameter_provider(u32,u32 *,void *,u32 *);
CORE_HOT void core_pool_empty(u8 *p)
{u16 e[128];u32 i;for(i=0;i<128;i++)e[i]=i<CORE_POOL_STOCK_SLOTS?i+1:0;
 core_pool_write(p,e);
 {u32 a=(u32)p;core_parameter_provider(27,&a,0,0);}}  /* NEW PROJECT (LFO3) */
/* NEW PROJECT initializes the live project through 4001d16a, not the cached
 * project constructor at 40018ab0. Run after the native body has finished.
 * A valid previous pool must be replaced here, even though LOAD preserves it. */
void core_pool_created(void)
{core_pool_empty(PROJECT);core_pool_sync();}
void core_pool_before_validate(u8 *p)
{
    saved_valid=p && core_pool_valid(p);
    if(saved_valid && !saved_record){saved_record=fw_malloc(CORE_POOL_RECORD);
        if((u32)saved_record<0x40000000u){saved_record=0;saved_valid=0;}}
    if(saved_valid)cp(saved_record,p+CORE_POOL_OFFSET,CORE_POOL_RECORD);
}
void core_pool_after_validate(u8 *p,u32 ok)
{if(p && (ok&255)){
    if(saved_valid)cp(p+CORE_POOL_OFFSET,saved_record,CORE_POOL_RECORD);
    else if(!core_pool_valid(p)){u16 e[128];core_pool_read(p,e);core_pool_write(p,e);}
 }saved_valid=0;}
void core_pool_after_snapshot(u8 *object,u8 *source)
{
    if(!object || !source)return;
    if(core_pool_valid(source))cp(object+4+CORE_POOL_OFFSET,source+CORE_POOL_OFFSET,CORE_POOL_RECORD);
    else if(!core_pool_valid(object+4)){u16 e[128];core_pool_read(source,e);core_pool_write(object+4,e);}
}
void core_pool_before_save(void *object,u32 slot)
{
    u8 *cached;
    if(slot>128 || !core_pool_valid(PROJECT))return;
    cached=((u8 *(*)(void *,u32))0x400c17acu)(object,slot);
    if(!cached || (u32)cached<0x40000000u)return;cached+=12;
    if(cached!=PROJECT)cp(cached+CORE_POOL_OFFSET,PROJECT+CORE_POOL_OFFSET,CORE_POOL_RECORD);
}
static u32 found;   /* find_file's entry */
static int find_file(struct st_hzfs *fs,u32 id,struct st_sample_entry *out)
{u32 i;if(id>=0x7fff)return 0;for(i=0;i<core_hzfs_count(fs);i++)if(core_hzfs_entry(fs,i,out)==1 && out->id==id){found=i;return 1;}return 0;}
static u32 *map_found(struct st_hzfs *fs){return core_hzfs_map(&core_hzfs_native_io,fs->copy[fs->best],found);}
/* A slot's kind: 1 mono, 2 stereo, ST_POOL_KIND_WAVETABLE (mono samples).
 * frames: frame pairs for a stereo slot; bytes: what the slot's PCM spans. */
static u32 kind_count(u32 k){return k==2?2:1;}
static u32 kind_byte(u32 k){return k==2 || k==ST_POOL_KIND_WAVETABLE?k:1;}
static u32 slot_bits(u32 k){return k==2?0x100u:k==ST_POOL_KIND_WAVETABLE?0x200u:0;}
static void entry(u32 slot,u32 frames,u32 pointer,u32 channels)
{state->frames[slot]=frames;state->pointer[slot]=frames?pointer:0;state->channels[slot]=(u8)kind_byte(channels);}
static u32 bytes_of(u32 slot){return 2*kind_count(state->channels[slot])*state->frames[slot];}
static u32 channels_of(const struct st_sample_entry *e)
{
    if((e->flags&ST_HZ_STEREO) && !(e->frames&1))return 2;
    return st_wt_waves(e->flags,e->frames)?ST_POOL_KIND_WAVETABLE:1;
}
CORE_HOT void core_pool_memory(struct st_pool_memory *out)
{
    u32 i,j;out->used=0;out->total=CORE_POOL_END-CORE_POOL_PCM;
    for(i=0;i<128;i++){
        out->bytes[i]=state?bytes_of(i):0;
        if(!state || i<CORE_POOL_STOCK_SLOTS || !state->frames[i] || state->pointer[i]<CORE_POOL_PCM)continue;
        for(j=CORE_POOL_STOCK_SLOTS;j<i;j++)
            if(state->frames[j] && state->pointer[j]==state->pointer[i])break;
        if(j==i)out->used+=(bytes_of(i)+2047)&~2047u;
    }
}
static void account(void)
{
    u32 i,j,used=0;for(i=0;i<128;i++)if(state->frames[i] && state->pointer[i]>=CORE_POOL_PCM){
        for(j=0;j<i && state->pointer[j]!=state->pointer[i];j++){}
        if(j==i)used+=(bytes_of(i)+2047)&~2047u;
    }
    core_pool_report[6]=used;core_pool_report[7]=CORE_POOL_END-CORE_POOL_PCM-used;
}
void core_pool_prepare(void)
{
    struct st_hzfs fs;struct st_sample_entry e;u32 i,j,pos=0,frames,n,room;
    int opened;
    if(state)return;
    core_pool_boot_pages=0;core_pool_stock_bytes=256;stock_last=0xffffffffu;boot_stock_wave=0;
    state=fw_malloc(sizeof(*state));if(!state){core_pool_report[5]++;return;}
    if((u32)state<0x40000000u){state=0;core_pool_report[5]++;return;}
    zero(state,sizeof(*state));state->last_ordinal=0xffffffffu;
    boot=fw_malloc(sizeof(*boot));
    if((u32)boot<0x40000000u){boot=0;goto invalid;}
    ahead_count=0;ahead_block=fw_malloc((AHEAD_SECTORS<<9)+16);  /* 16-byte aligned: eMMC DMA straight in */
    if((u32)ahead_block<0x40000000u)ahead_block=0;
    ahead=ahead_block?(u8 *)(((u32)ahead_block+15)&~15u):0;
    /* Preserve the native AUDIO byte layout, including an empty length for
     * missing/invalid slots. Validate BEFORE planning or writing any PCM. */
    for(i=0;i<64;i++){
        u32 lba=(i+8)<<10;
        int result=fw_mmc_read(lba,512,boot->read);
        /* Retry an I/O failure before fixing this slot's length for the session. */
        for(u32 retry=0;result && retry<2;retry++)
            result=fw_mmc_read(lba,512,boot->read);
        frames=0;
        if(!result && rd(boot->read)==0x53414d50u){
            n=rd(boot->read+8);if(n<=240000u)frames=n;
        }
        pos+=4;state->stock_frames[i]=frames;state->stock_pointer[i]=STOCK_AUDIO+pos;pos+=2*frames;
        state->stock_map[i][0]=lba;state->stock_map[i][1]=1024;
    }
    core_pool_stock_bytes=pos;
    if(!core_pool_available())return;
    cp(state->image,core_pool_image,core_pool_image_bytes);  /* the rest stays zero until the service pages */
    if(!core_pool_valid(PROJECT)){core_pool_read(PROJECT,state->wanted);core_pool_write(PROJECT,state->wanted);}
    opened=core_hzfs_open(&fs,&core_hzfs_native_io)==1;
    if(opened)resolve(&fs);
    core_pool_read(PROJECT,state->wanted);
    for(i=0;i<128;i++){
        n=state->wanted[i];state->code[i]=n;
        if(n && n<=64){entry(i,state->stock_frames[n-1],state->stock_pointer[n-1],1);continue;}
        if(!(n&CORE_POOL_HZ))continue;
        for(j=0;j<state->files && state->file[j].id!=(n&0x7fff);j++){}
        if(j<state->files)continue;
        room=CORE_POOL_END-CORE_POOL_PCM-state->data_pages*2048;
        if(!opened || !find_file(&fs,n&0x7fff,&e) || !e.frames || e.frames>room/2){core_pool_report[3]++;continue;}
        {struct file_plan *f=&state->file[state->files];
         if(!(f->map=map_found(&fs))){core_pool_report[5]++;continue;}
         state->files++;
         f->id=e.id;f->frames=e.frames;f->crc=e.crc;cp(f->name,e.name,16);f->name[16]=0;
         f->channels=channels_of(&e);
         f->offset=state->data_pages;f->pages=(2*e.frames+2047)>>11;f->last=0xffffffffu;
         state->data_pages+=f->pages;}
    }
    if(opened)core_hzfs_close(&fs);
    core_pool_boot_pages=2+state->data_pages;core_pool_report[0]=1;
    core_pool_report[1]=state->files;core_pool_report[4]=state->data_pages*2048;return;
invalid:fw_free(state);state=0;core_pool_report[5]++;
}
/* Sequential stock pages through the unchanged native sender/FPGA handshake.
 * Retries return the cached page without feeding the envelope twice. */
const void *core_pool_stock_page(u32 ordinal)
{
    u32 at=ordinal*2048,out=0,i,start,offset,n,skip,physical,bytes,first;const u8 *src;
    if(!boot){zero((void *)0x10000800u,2048);return (const void *)0x10000800u;}
    if(stock_last==ordinal)return boot->page;
    stock_last=ordinal;zero(boot->page,2048);
    for(i=0;i<64 && out<2048;i++){
        start=state->stock_pointer[i]-STOCK_AUDIO-4;bytes=2*state->stock_frames[i];
        if(at>=start+4+bytes)continue;
        offset=at-start;
        while(offset<4 && out<2048){boot->page[out++]=(u8)(state->stock_frames[i]>>(8*(3-offset)));offset++;at++;}
        if(offset<4 || out==2048 || !bytes)continue;
        offset-=4;n=bytes-offset;if(n>2048-out)n=2048-out;
        if(!offset && !state->stock_changed[i] && core_pool_code_used(i+1)){
            core_pool_wave_begin(i+1,state->stock_frames[i],1);
            boot_stock_wave=i+1;
        }
        skip=(64+offset)&511u;physical=(skip+n+511)&~511u;first=(64+offset)>>9;
        src=boot_read(((i+8)<<10)+first,physical>>9,((64+bytes+511)>>9)-first);
        if(!src){
            src=boot->read;zero(boot->read+skip,n);state->stock_changed[i]=1;core_pool_report[5]++;
        }
        if(boot_stock_wave==i+1){
            if(!state->stock_changed[i])core_pool_wave_feed(src+skip,n);
            if(state->stock_changed[i] || offset+n==bytes){
                core_pool_wave_finish(!state->stock_changed[i]);
                boot_stock_wave=0;
            }
        }
        cp(boot->page+out,src+skip,n);
        out+=n;at+=n;
    }
    return boot->page;
}
void core_pool_boot_release(void)
{
    struct boot_buffers *p=boot;void *a=ahead_block;u32 k;
    boot=0;ahead=0;ahead_block=0;ahead_count=0;
    /* The plan's maps: each slot has its own copy since the last page. */
    if(state)for(k=0;k<state->files;k++){free_map(state->file[k].map);state->file[k].map=0;}
    if(a)fw_free(a);
    if(p)fw_free(p);
}
/* Sender worker task, before AUDIO voices exist. Page indices use the native
 * sample-store mapping. Metadata/code pages are sent LAST, after file CRCs. */
const void *core_pool_boot_page(u32 ordinal,u32 *wire)
{
    struct file_plan *f;u32 j,at,n,skip,bytes,physical,offset,k,first,lba,left,limit;const u8 *src;
    if(!state || !boot || ordinal>=core_pool_boot_pages)return 0;
    if(ordinal>=state->data_pages){
        if(!state->boot_finished){
            for(j=0;j<128;j++){
                if(state->wanted[j]&CORE_POOL_HZ){
                    for(k=0;k<state->files;k++)if(state->file[k].id==(state->wanted[j]&0x7fff)){
                        f=state->file+k;if(!f->bad && f->last+1==f->pages && ~f->sum==f->crc)
                            {entry(j,f->frames/kind_count(f->channels),CORE_POOL_PCM+f->offset*2048,f->channels);
                             set_map(j,dup_map(f->map));state->file_crc[j]=f->crc;cp(state->names[j],f->name,17);}
                        break;
                    }
                }
                wr(state->image+0xc00+8*j,state->frames[j]);wr(state->image+0xc04+8*j,state->pointer[j]);
                state->image[0xb80+j]=state->frames[j]?state->channels[j]:1;
                if(!state->frames[j])state->code[j]=0; /* allow a later retry after missing/failed PCM */
            }
            for(k=0;k<state->files;k++)if(!state->file[k].bad && ~state->file[k].sum==state->file[k].crc)core_pool_report[2]++;
            wr(state->image+8,adler(state->image+12,4096-12));state->boot_finished=1;account();
        }
        j=ordinal-state->data_pages;*wire=WIRE_FIRST+j;return state->image+2048*j;
    }
    *wire=WIRE_FIRST+2+ordinal;if(state->last_ordinal==ordinal)return boot->page;
    state->last_ordinal=ordinal;zero(boot->page,2048);
    for(j=0;j<state->files;j++){
        f=state->file+j;if(ordinal<f->offset || ordinal-f->offset>=f->pages)continue;
        offset=ordinal-f->offset;
        if((!offset && f->last!=0xffffffffu) || (offset && f->last!=offset-1)){f->bad=1;return boot->page;}
        f->last=offset;if(f->bad)return boot->page;
        at=offset*2048;bytes=2*f->frames-at;n=bytes<2048?bytes:2048;
        skip=(64+at)&511u;physical=(skip+n+511)&~511u;first=(64+at)>>9;
        lba=core_pool_map_sector(f->map,first,&left);limit=((64+2*f->frames+511)>>9)-first;
        /* A page across two runs reads them in turn, without the window. */
        src=lba && left>=physical>>9?boot_read(lba,physical>>9,left<limit?left:limit):
            core_pool_map_read(f->map,first,physical,boot->read)?0:boot->read;
        if(!src){
            f->bad=1;core_pool_report[5]++;core_pool_wave_finish(0);return boot->page;
        }
        if(!offset){
            if(rd(src)!=0x53414d50u || rd(src+8)!=f->frames){f->bad=1;return boot->page;}
            f->sum=crc(0,src,64);
        }
        f->sum=crc(f->sum,src+skip,n);
        cp(boot->page,src+skip,n);
        /* boot->read is the wave record's scratch from here: src is consumed. */
        if(!offset){
            u32 channels=kind_count(f->channels),total=map_sectors(f->map);
            /* The record: the last 1024 bytes of the file's space, if free. */
            lba=64+2*f->frames<=(total-2)<<9?core_pool_map_sector(f->map,total-2,&left):0;
            core_pool_wave_boot_begin(CORE_POOL_HZ|f->id,f->frames/channels,channels,
                                      lba,f->crc,boot->read);
        }
        core_pool_wave_feed(boot->page,n);
        if(offset+1==f->pages)core_pool_wave_boot_finish(~f->sum==f->crc,f->crc,boot->read);
        return boot->page;
    }return boot->page;
}
/* Core 2.16: the sender task, right after its kick for the page before
 * (sample-hooks.s, core_pool_kick): prepare the next page while AUDIO copies
 * that one out of the mailbox. The sender's map call for it then takes the
 * cached page above, so no page is read or fed twice. Stock and long-sample
 * pages only: machine pages are already in RAM, and the service pages are
 * built once, last. Never after the release: the sender is done. */
void core_pool_prefetch(u32 ordinal)
{
    u32 stock=(core_pool_stock_bytes+2047)>>11,wire;
    if(!boot)return;
    if(ordinal<stock){core_pool_stock_page(ordinal);return;}
    ordinal-=stock;if(ordinal<core_machine_pages)return;
    ordinal-=core_machine_pages;
    if(state && ordinal<state->data_pages)core_pool_boot_page(ordinal,&wire);
}
#ifndef CORE_POOL_SLEEP
#define CORE_POOL_SLEEP ((void (*)(u32))0x401162f8u)
#endif
static void sleep(void){CORE_POOL_SLEEP(500);}
CORE_HOT int core_pool_ready(void)
{return state && state->boot_finished && !state->fault && !core_pool_busy && *(volatile u32 *)0x43bdd824u;}
/* Keep one foreground mailbox implementation in the resident core. GCC's
 * constant-argument clone duplicated its entire retry/timeout protocol. */
__attribute__((noinline,noclone)) static int send(u32 cmd,u32 dst,u32 len,const u8 *data,u32 bytes)
{
    volatile u32 *m=(void *)0x10000800u;u32 i,seq,sum,attempt,status;
    seq=state->seq%65535+1;state->seq=seq;
    sum=CORE_POOL_MAGIC+(seq<<16|cmd)+dst+len;
    for(i=0;i<bytes/4;i++){u32 v=rd(data+4*i);m[8+i]=v;sum+=v;}
    m[0]=0;m[2]=dst;m[3]=len;m[4]=sum;m[6]=0;m[1]=cmd;
    __asm__ volatile("":::"memory");m[0]=CORE_POOL_MAGIC;m[1]=seq<<16|cmd;
    /* Retry the SAME idempotent request/sequence. Never reuse an uncertain extent. */
    for(attempt=0;attempt<3;attempt++){
        for(i=0;i<200;i++){
            status=m[6];if(status>>16==seq)return (status&65535)==1?1:-1;sleep();
        }
        __asm__ volatile("":::"memory");m[1]=seq<<16|cmd;
    }
    state->fault=1;core_pool_report[5]++;return -1;
}
static u32 allocate(u32 bytes)
{
    u32 at=CORE_POOL_PCM,i,end,again;bytes=(bytes+2047)&~2047u;
    do{
        again=0;if(at>=CORE_POOL_END || bytes>CORE_POOL_END-at)return 0;
        for(i=0;i<128;i++)if(state->frames[i] && state->pointer[i]>=CORE_POOL_PCM){
            end=state->pointer[i]+((bytes_of(i)+2047)&~2047u);
            if(at<end && state->pointer[i]<at+bytes){at=end;again=1;}
        }
    }while(again);return at;
}
struct stream {u8 buffer[992];u32 used,dst,total,done;};
/* *opened: 0 not tried, 1 open, -1 no library (both catalogue windows
 * blank), -2 the library could not be read. Returns 1 found, 0 missing,
 * -1 unreadable. 2.10.1: a library sample the project names but the library
 * no longer holds (a factory erase, then new uploads, or none) is missing, as
 * at boot: its slot stays empty and a later sync tries it again. It no longer
 * fails the whole pool. A read or corruption error still does. */
static void open_library(struct st_hzfs *fs,int *opened)
{int r;if(!*opened){r=core_hzfs_open(fs,&core_hzfs_native_io);*opened=r==1?1:r==ST_HZ_ABSENT?-1:-2;}}
static int library_file(struct st_hzfs *fs,int *opened,u32 n,struct st_sample_entry *e)
{
    open_library(fs,opened);
    if(*opened==-2)return -1;
    return *opened>0 && find_file(fs,n&0x7fff,e) && e->frames;  /* MISSING: id 7fff, never found */
}
/* Dry-run the same first-fit allocation/order as sync, including holes,
 * aliases and page padding. Refuse before RETIRE/BEGIN can change AUDIO. */
static int preflight(struct st_hzfs *fs,int *opened)
{
    u32 pointer[128],bytes[128],i,j,n,at,end,again;u16 code[128];int r;
    struct st_sample_entry e;
    for(i=0;i<128;i++){
        code[i]=state->wanted[i]==state->code[i]?state->code[i]:0;
        pointer[i]=code[i]?state->pointer[i]:0;
        bytes[i]=code[i]?((bytes_of(i)+2047)&~2047u):0;
    }
    for(i=0;i<128;i++)if(state->wanted[i] && !code[i]){
        n=state->wanted[i];
        if(n<=64){code[i]=n;pointer[i]=state->stock_pointer[n-1];bytes[i]=0;continue;}
        for(j=0;j<128;j++)if(code[j]==n && bytes[j])break;
        if(j<128){code[i]=n;pointer[i]=pointer[j];bytes[i]=bytes[j];continue;}
        r=library_file(fs,opened,n,&e);if(r<0)return -1;if(!r)continue;
        if(e.frames>(CORE_POOL_END-CORE_POOL_PCM)/2)return -2;
        n=(2*e.frames+2047)&~2047u;at=CORE_POOL_PCM;
        do{
            again=0;if(n>CORE_POOL_END-at)return -2;
            for(j=0;j<128;j++)if(bytes[j] && pointer[j]>=CORE_POOL_PCM){
                end=pointer[j]+bytes[j];
                if(at<end && pointer[j]<at+n){at=end;again=1;}
            }
        }while(again);
        code[i]=state->wanted[i];pointer[i]=at;bytes[i]=n;
    }
    return 1;
}
static int flush(struct stream *s)
{
    u32 i,n=(s->used+3)&~3u;if(!n)return 0;
    for(i=s->used;i<n;i++)s->buffer[i]=0;
    if(send(2,s->dst,n,s->buffer,n)!=1)return -1;s->dst+=n;s->used=0;
    s->done+=n;core_pool_ui_progress(s->done,s->total);return 0;
}
static int sink(void *context,u32 at,u32 bytes,void *data)
{
    struct stream *s=context;u8 *p=data;u32 n;
    if(at<64){n=64-at;if(n>bytes)n=bytes;p+=n;bytes-=n;}
    core_pool_wave_feed(p,bytes);
    while(bytes){n=992-s->used;if(n>bytes)n=bytes;cp(s->buffer+s->used,p,n);
        s->used+=n;p+=n;bytes-=n;if(s->used==992 && flush(s))return -1;}
    return 0;
}
int core_pool_sync(void)
{
    struct st_hzfs fs;struct st_sample_entry e;struct stream stream;
    u32 i,j,n,frames,pointer,bytes,ordinal=0,ch,*map,checksum;u8 payload[4];int opened=0,result=1,found;
    if(!state || !state->boot_finished || state->fault || core_pool_busy || !*(volatile u32 *)0x43bdd824u)return -1;
    if(state->query){volatile u32 *m=(void *)0x10000800u;
        for(i=0;i<200 && m[6]>>16!=state->query;i++)sleep();
        if(m[6]>>16!=state->query)return -1;state->query=0;core_pool_query_owner=0;}
    core_pool_busy=1;
    /* Let an outstanding read-only System info query finish before taking its window. */
    {volatile u32 *m=(void *)0x10000800u;u32 seq=m[1]>>16;
     if(m[0]==0x48543133u && seq)for(i=0;i<200 && (m[6]>>16)!=seq;i++)sleep();
     if(m[0]==0x48543133u && seq && (m[6]>>16)!=seq){core_pool_busy=0;return -1;}}
    core_pool_query_owner=0;
    /* Core 2.14: bind keys again at every sync that names a file, so a sample
     * uploaded again since is found, and a changed library is followed. */
    if(names_files()){open_library(&fs,&opened);if(opened>0)resolve(&fs);}
    core_pool_read(PROJECT,state->wanted);
    result=preflight(&fs,&opened);if(result!=1)goto done;
    for(i=0;i<128;i++)if(state->wanted[i]!=state->code[i]){
        if(send(4,i,0,0,0)!=1){result=-1;goto done;}
        entry(i,0,0,1);state->code[i]=0;state->names[i][0]=0;set_map(i,0);
    }
    for(i=0;i<128;i++)if(state->wanted[i] && state->wanted[i]!=state->code[i]){
        n=state->wanted[i];frames=pointer=checksum=0;map=0;ch=1;
        if(n<=64){frames=state->stock_frames[n-1];pointer=state->stock_pointer[n-1];}
        else for(j=0;j<128;j++)if(state->code[j]==n && state->frames[j]){
            frames=state->frames[j];pointer=state->pointer[j];ch=state->channels[j];
            map=dup_map(state->map[j]);checksum=state->file_crc[j];
            cp(state->names[i],state->names[j],17);break;}
        if(frames){
            wr(payload,pointer);if(send(5,i|slot_bits(ch),frames,payload,4)!=1){result=-1;goto done;}
        }else if(n&CORE_POOL_HZ){
            /* Missing (library_file): the slot stays empty, as at boot. */
            found=library_file(&fs,&opened,n,&e);
            if(found<0){result=-1;goto done;}
            if(!found){core_pool_report[3]++;continue;}
            if(e.frames>(CORE_POOL_END-CORE_POOL_PCM)/2){result=-1;goto done;}
            ch=channels_of(&e);frames=e.frames/kind_count(ch);bytes=(2*e.frames+3)&~3u;pointer=allocate(bytes);
            if(!pointer){result=-2;goto done;}
            core_pool_ui_file(n,++ordinal,bytes);
            if(send(1,pointer,bytes,0,0)!=1){result=-1;goto done;}
            zero(&stream,sizeof(stream));stream.dst=pointer;stream.total=bytes;
            core_pool_wave_begin(n,frames,kind_count(ch));
            if(core_hzfs_get(&core_hzfs_native_io,n&0x7fff,sink,&stream)!=1 || flush(&stream) ||
               send(3,i|slot_bits(ch),frames,0,0)!=1){core_pool_wave_finish(0);result=-1;goto done;}
            core_pool_wave_finish(1);
            map=map_found(&fs);checksum=e.crc;
            cp(state->names[i],e.name,16);state->names[i][16]=0;
        }
        entry(i,frames,pointer,ch);state->code[i]=n;set_map(i,map);state->file_crc[i]=checksum;
    }
done:if(opened>0)core_hzfs_close(&fs);account();core_pool_busy=0;return result;
}
CORE_HOT int core_pool_cached_name(u32 code,char *out)
{
    u32 i;if(!state)return 0;
    for(i=0;i<128;i++)if(state->code[i]==code && state->names[i][0]){cp(out,state->names[i],17);return 1;}
    return 0;
}
void core_pool_after_load(u32 index,u32 ok)
{
    u8 head[512];u16 entries[128];
    if(!(ok&255) || index>=128)return;
    if(!fw_mmc_read((index+0x40u)*0x2000u,512,head) && rd(head)==0xbeefbaceu){
        /* The record as saved: its keys are bound by the sync below. */
        if(core_pool_valid(head))cp(PROJECT+CORE_POOL_OFFSET,head+CORE_POOL_OFFSET,CORE_POOL_RECORD);
        else {core_pool_read(head,entries);core_pool_write(PROJECT,entries);}
    }
    core_pool_sync();
    {u32 a[2]={index,ok&255u};core_parameter_provider(41,a,0,0);}   /* host API 29 */
}
/* Host API 29: after the native save of the working project to a slot. */
void core_project_saved(u32 slot,u32 result)
{u32 a[2]={slot,result&255u};if(slot<128)core_parameter_provider(40,a,0,0);}
CORE_HOT u32 core_pool_sample_source(u32 slot,const u8 **pcm,u32 *frames)
{
    u32 code;*pcm=0;*frames=0;if(!state || slot>=128)return 0;
    code=state->code[slot];*frames=state->frames[slot];
    return *frames?code:0;
}
/* Some pool slot names this sample (stock 1..64 or HZ|id), loaded or not yet. */
CORE_HOT u32 core_pool_code_used(u32 code)
{u32 i;if(state)for(i=0;i<128;i++)if(state->code[i]==code)return 1;return 0;}
CORE_HOT u32 core_pool_sample_channels(u32 slot)
{return state && slot<128 && state->frames[slot] && state->channels[slot]==2?2:1;}
/* Core 2.8: waves in a loaded wavetable slot, else 0. */
CORE_HOT u32 core_pool_sample_wavetable(u32 slot)
{
    if(!state || slot>=128 || !state->frames[slot] || state->channels[slot]!=ST_POOL_KIND_WAVETABLE)return 0;
    return st_wt_waves(ST_HZ_WAVETABLE,state->frames[slot]);
}
/* UI-task lazy waveform source: code, frame pairs, channels, first sector, CRC.
 * Never lend boot PCM, and never read a stock file changed since AUDIO load. */
CORE_HOT int core_pool_wave_storage(u32 slot,u32 *out)
{
    u32 code;if(!state || boot || core_pool_busy || slot>=128 || !state->frames[slot])return 0;
    code=state->code[slot];if(!code)return 0;
    out[0]=code;out[1]=state->frames[slot];out[2]=kind_count(state->channels[slot]);
    if(code<=64){if(state->stock_changed[code-1])return 0;out[3]=(u32)state->stock_map[code-1];out[4]=0;}
    else {if(!state->map[slot])return 0;out[3]=(u32)state->map[slot];out[4]=state->file_crc[slot];}
    return 1;
}
CORE_HOT void core_pool_stock_changed(u32 address)
{if(state && address>=0x400000u && address<0x2400000u)state->stock_changed[(address-0x400000u)>>19]=1;}
CORE_HOT int core_pool_sample_name(u32 slot,char *out)
{
    u32 code,i;const u8 *pcm;u32 frames;void *fs;
    code=core_pool_sample_source(slot,&pcm,&frames);if(!code)return 0;
    if(code>64)return core_pool_cached_name(code,out);
    fs=((void *(*)(void))0x4016f292u)();if((u32)fs<0x40000000u)return 0;
    pcm=(const u8 *)fs+0x12e28+24*(code-1);
    for(i=0;i<16 && pcm[i];i++)out[i]=(char)pcm[i];out[i]=0;return i!=0;
}
CORE_HOT const struct st_machine_cursor *core_pool_cursor(u32 track,u32 slot)
{
    const struct st_machine_cursor *c;if(!state || track>=16 || slot>=128)return 0;
    c=state->cursors+track;
    return c->frames==state->frames[slot] && c->pointer==state->pointer[slot]?c:0;
}
/* Core 2.11 (UI API 10): track t's display marks, lent only while they were
 * published for this slot's PCM, as the cursor records. */
CORE_HOT const struct st_machine_marks *core_pool_marks(u32 track,u32 slot)
{
    const struct st_machine_marks *k;if(!state || track>=8 || slot>=128)return 0;
    k=state->marks+track;
    return k->frames && k->frames==state->frames[slot] && k->pointer==state->pointer[slot]?k:0;
}
CORE_HOT void core_pool_cursor_tick(void)
{
    /* Query 6's answer: 64 cursor words, then 80 words of marks (core 2.11). */
    volatile u32 *m=(void *)0x10000800u;u32 i,sum,seq,values[144];
    if(!core_pool_ready())return;
    if(core_pool_query_owner==2)return;
    if(state->query){
        seq=state->query;
        if(m[6]>>16!=seq){if(++state->query_age<8)return;
            state->query=0;core_pool_query_owner&=CORE_POOL_QUERY_WAITING;zero(state->cursors,sizeof(state->cursors));
            zero(state->marks,sizeof(state->marks));return;}
        if((m[6]&65535u)==1){sum=seq;
            for(i=0;i<144;i++){values[i]=m[8+i];sum+=values[i];}
            if(sum==m[7] && m[6]==(seq<<16|1u)){
                cp(state->cursors,values,sizeof(state->cursors));cp(state->marks,values+64,sizeof(state->marks));}}
        state->query=0;core_pool_query_owner&=CORE_POOL_QUERY_WAITING;return;
    }
    /* Core 2.15: System info found the mailbox ours and asked for the next
     * turn (owner bit 8); leave it the mailbox until it has posted its query,
     * so its AUDIO readings keep coming while a waveform page is open. */
    if(core_pool_query_owner&CORE_POOL_QUERY_WAITING)return;
    /* System info and PCM writes share this mailbox. Never replace a pending
     * request, and never wait in a UI idle callback. */
    if(m[0] && m[1]>>16 && m[6]>>16!=m[1]>>16)return;
    seq=state->seq%65535+1;state->seq=seq;state->query=seq;state->query_age=0;
    core_pool_query_owner=1;
    m[0]=0;m[2]=m[3]=0;m[4]=CORE_POOL_MAGIC+(seq<<16|6u);m[6]=0;
    __asm__ volatile("":::"memory");m[0]=CORE_POOL_MAGIC;m[1]=seq<<16|6u;
}
