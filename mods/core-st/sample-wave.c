/* SPDX-License-Identifier: GPL-2.0-or-later
 * Generic min/max envelope cache. Data stays in owned native heap, not the
 * 64 KiB code reserve. Boot and runtime pool loads feed their PCM directly.
 * UI idle reads bounded disk slices when a loaded sample has no envelope.
 * A stereo sample (interleaved L, R) counts frame pairs, as the AUDIO
 * descriptor does: lo/hi hold L's peaks and lo_r/hi_r R's (UI API 8).
 */
#include "sample-pool.h"
#include "crc.h"
#include <syntakt/machines.h>
typedef pool_u32 u32;typedef pool_u8 u8;
#define WAVE_CHUNK_BYTES 32768u
#define WAVE_RECORD_BYTES 1024u
#define WAVE_RECORD_MAGIC 0x57415631u /* WAV1 */
extern void *fw_malloc(u32);
extern void fw_free(void *);
extern void *fw_memcpy(void *,const void *,u32),*fw_memset(void *,int,u32);
extern int fw_mmc_read(u32,u32,void *);
extern int fw_mmc_write(u32,u32,const void *);
static struct st_machine_wave *waves;
static u32 work=128,position,bin,end;
static u32 lazy_crc,boot_wave_lba;
struct wave_record {
    u32 magic,pcm_crc;
    struct st_machine_wave wave;
    u32 crc;
};
_Static_assert(sizeof(struct wave_record)==796,"WAV1 layout");
static u32 wave_rd(const u8 *p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static struct st_machine_wave *find(u32 code)
{u32 i;if(waves)for(i=0;i<128;i++)if(waves[i].code==code)return waves+i;return 0;}
void core_pool_wave_begin(u32 code,u32 frames,u32 count)
{
    u32 i;struct st_machine_wave *w=find(code);
    work=128;if(!code || !frames)return;
    if(!waves){waves=fw_malloc(128*sizeof(*waves));if((u32)waves<0x40000000u){waves=0;return;}
        for(i=0;i<128;i++)waves[i].code=0;}
    /* A free entry first; else one whose sample no pool slot names. "Names"
     * is the slot's code, set at boot before any PCM arrives: its frames are
     * published only once the whole boot load is done, so testing them let
     * each long sample loaded at boot evict the previous one's wave. */
    for(i=0;!w && i<128;i++)if(!waves[i].code)w=waves+i;
    for(i=0;!w && i<128;i++)if(!core_pool_code_used(waves[i].code))w=waves+i;
    if(!w)return;
    w->code=code;w->frames=frames;w->ready=0;w->channels=count==2?2:1;
    for(i=0;i<96;i++){w->lo[i]=w->lo_r[i]=32767;w->hi[i]=w->hi_r[i]=-32768;}
    work=(u32)(w-waves);position=bin=0;end=frames/96;
}
static inline short pcm16(const u8 *p)
{
    short value;
    __builtin_memcpy(&value,p,sizeof(value));
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    value=(short)__builtin_bswap16((unsigned short)value);
#endif
    return value;
}
void core_pool_wave_feed(const u8 *pcm,u32 bytes)
{
    struct st_machine_wave *w;
    u32 stop,first=position;
    if(work>=128)return;
    w=waves+work;
    if(first==w->frames)return; /* A restored envelope needs no PCM scan. */
    stop=position+bytes/(2*w->channels);
    if(stop>w->frames)stop=w->frames;
    while(first<stop){
        u32 last;
        short lo,hi,lo_r,hi_r;
        while(position>=end && bin<95){bin++;end=(w->frames*(bin+1))/96;}
        last=end<stop?end:stop;
        lo=w->lo[bin];hi=w->hi[bin];
        if(w->channels==2){
            lo_r=w->lo_r[bin];hi_r=w->hi_r[bin];
            for(;first<last;first++,pcm+=4){
                short l=pcm16(pcm),r=pcm16(pcm+2);
                if(l<lo)lo=l;
                if(l>hi)hi=l;
                if(r<lo_r)lo_r=r;
                if(r>hi_r)hi_r=r;
            }
            w->lo_r[bin]=lo_r;w->hi_r[bin]=hi_r;
        }else for(;first<last;first++,pcm+=2){
            short v=pcm16(pcm);
            if(v<lo)lo=v;
            if(v>hi)hi=v;
        }
        w->lo[bin]=lo;w->hi[bin]=hi;position=first;
    }
}
void core_pool_wave_finish(u32 ok)
{if(work<128)waves[work].ready=ok && position==waves[work].frames?2:0;work=128;}
/* Boot owns the HZFS catalogue and sender scratch. The tail sectors belong to
 * this extent only if they start after the entire sector containing its PCM.
 * A missing, foreign or damaged record can never affect the PCM transfer. */
void core_pool_wave_boot_begin(u32 code,u32 frames,u32 channels,u32 first,u32 pcm_crc,u8 *scratch)
{
    struct wave_record *record=(void *)scratch;
    u32 bytes=64+2*frames*channels,tail=ST_HZ_WINDOW-WAVE_RECORD_BYTES;
    u32 lba,i;
    boot_wave_lba=0;
    core_pool_wave_begin(code,frames,channels);
    if(work>=128 || ((bytes-1)%ST_HZ_WINDOW)>=tail)return;
    lba=first+(((bytes-1)&~(ST_HZ_WINDOW-1u))+tail)/512u;
    if(fw_mmc_read(lba,WAVE_RECORD_BYTES,scratch))return;
    if(record->magic==WAVE_RECORD_MAGIC){
        if(record->pcm_crc==pcm_crc && record->wave.code==code && record->wave.frames==frames &&
           record->wave.channels==channels && record->wave.ready==2 &&
           record->crc==~core_crc_update(0,scratch,sizeof(*record)-4)){
            fw_memcpy(waves+work,&record->wave,sizeof(record->wave));
            waves[work].ready=0;
            position=frames; /* Publish only after the sender checks the PCM. */
            return;
        }
    }else{
        for(i=0;i<WAVE_RECORD_BYTES;i++)if(scratch[i] && scratch[i]!=255)return;
    }
    boot_wave_lba=lba;
}
void core_pool_wave_boot_finish(u32 ok,u32 pcm_crc,u8 *scratch)
{
    struct wave_record *record=(void *)scratch;
    struct st_machine_wave *w=work<128?waves+work:0;
    core_pool_wave_finish(ok);
    if(!boot_wave_lba || !w || w->ready!=2)return;
    fw_memset(scratch,0,WAVE_RECORD_BYTES);
    record->magic=WAVE_RECORD_MAGIC;record->pcm_crc=pcm_crc;
    fw_memcpy(&record->wave,w,sizeof(*w));
    record->crc=~core_crc_update(0,scratch,sizeof(*record)-4);
    fw_mmc_write(boot_wave_lba,WAVE_RECORD_BYTES,scratch);
    boot_wave_lba=0;
}
const struct st_machine_wave *core_pool_wave(u32 slot)
{const u8 *pcm;u32 frames,code=core_pool_sample_source(slot,&pcm,&frames);return code?find(code):0;}
void core_pool_wave_idle(u32 slot,u32 budget)
{
    u32 source[5],check[5],n,at,skip,physical,i,index,progress,frame_bytes,max_frames;
    u8 *buffer;struct st_machine_wave *w;
    core_pool_cursor_tick();if(!budget || !core_pool_wave_storage(slot,source))return;
    w=find(source[0]);if(w && w->ready==2 && w->frames==source[1] && w->channels==source[2])return;
    if(work>=128 || waves[work].code!=source[0] || waves[work].frames!=source[1])
        core_pool_wave_begin(source[0],source[1],source[2]);
    if(work>=128)return;
    index=work;progress=position;
    frame_bytes=2*source[2];
    max_frames=WAVE_CHUNK_BYTES/frame_bytes;
    n=source[1]-position;if(n>budget)n=budget;
    if(n>max_frames)n=max_frames;
    n*=frame_bytes;
    at=64+position*frame_bytes;skip=at&511u;physical=(skip+n+511)&~511u;
    buffer=fw_malloc(physical);if((u32)buffer<0x40000000u)return;
    if(fw_mmc_read(source[3]+(at>>9),physical,buffer) ||
       !core_pool_wave_storage(slot,check))goto failed;
    for(i=0;i<5;i++)if(check[i]!=source[i])goto failed;
    if(work!=index || position!=progress)goto failed;
    if(!position){
        if(wave_rd(buffer)!=0x53414d50u || wave_rd(buffer+8)!=source[1]*source[2])goto failed;
        lazy_crc=core_crc_update(0,buffer,64);
    }
    if(source[0]&CORE_POOL_HZ)lazy_crc=core_crc_update(lazy_crc,buffer+skip,n);
    core_pool_wave_feed(buffer+skip,n);fw_free(buffer);
    if(position==source[1])core_pool_wave_finish(!(source[0]&CORE_POOL_HZ) || ~lazy_crc==source[4]);
    return;
failed:fw_free(buffer);if(!core_pool_busy && work==index && position==progress)core_pool_wave_finish(0);
}
