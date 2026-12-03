/* SPDX-License-Identifier: GPL-2.0-or-later
 * Core AUDIO sample service, compiled at 4404ff90 and transported by the core
 * (core 2.2: sample store page 8001, docs/AUDIO-MEMORY-MAP.md).
 * Its code/table are outside the SMZ. No disk IO, allocation or waits in AUDIO.
 * BEGIN verifies a free, unpublished extent; DATA is sequential and checksummed
 * before copying; COMMIT publishes one complete descriptor after all PCM arrives.
 * Core 1.8: COMMIT and ALIAS carry the channel count in bit 8 of the slot
 * (set: stereo, interleaved L, R). The descriptor's frames count frame pairs;
 * CHANNELS holds 1 or 2 per slot (machines.h st_machine_sample_channels).
 * Core 2.8: bit 9 of the slot marks a mono wavetable (wavetable.h); CHANNELS
 * then holds 0x81. Bits 8 and 9 together are refused.
 */
typedef unsigned int u32;typedef unsigned short u16;
#define LO 0x44050f50u
#define HI 0x47feff50u
#ifndef TABLE
#define TABLE ((volatile u32 *)0x44050b50u)
#endif
#ifndef WIN
#define WIN ((volatile u32 *)0x800u)
#endif
#ifndef DOORBELL
#define DOORBELL (*(volatile u32 *)0x40040050u)
#endif
#ifndef CHANNELS
#define CHANNELS ((volatile unsigned char *)0x44050ad0u)
#endif
#ifndef STOCK_TABLE
#define STOCK_TABLE ((const u32 *)0x4404f754u)
#endif
#define MAGIC 0x45505331u
static u32 last,answer,start,extent,received;
/* Core 2.8: 16 records; record 8 + t is track t's second (a second
 * oscillator's position, SP WAVETBL). Query 6 answers all 64 words. */
static u32 cursors[64];
void audio_pool_cursor(u32 track,u32 pointer,u32 frames,u32 position,u32 active)
{
    u32 *r;if(track>=16)return;r=cursors+4*track;
    r[0]=pointer;r[1]=frames;r[2]=position<frames?position:frames;r[3]=active!=0;
}
/* Core 2.11: each digital track's display marks, {pointer, frames, 16 marks
 * of 16 bits, two a word, the first high}; their meaning is the machine's
 * (SP GRAIN: its grains). Null marks clear them. Query 6 answers the 80
 * words after the 64 cursor words. */
static u32 marks[80];
void audio_pool_marks(u32 track,u32 pointer,u32 frames,const u16 *m)
{
    u32 *r,i;if(track>=8)return;r=marks+10*track;
    r[0]=pointer;r[1]=frames;
    for(i=0;i<8;i++)r[2+i]=m?(u32)m[2*i]<<16|m[2*i+1]:0;
}
static int pcm_span(u32 p,u32 n){return p>=LO && p<HI && n && !(p&3) && n<=HI-p;}
static int stock(u32 p,u32 frames)
{
    const u32 *s=STOCK_TABLE;u32 i;
    for(i=0;i<64;i++)if(s[2*i]==frames && s[2*i+1]==p)return 1;return 0;
}
static u32 slot_channels(u32 i){return CHANNELS[i]==2?2:1;}
#define WAVETABLE 0x81u  /* ST_POOL_KIND_WAVETABLE */
static u32 slot_kind(u32 i){u32 k=CHANNELS[i];return k==2 || k==WAVETABLE?k:1;}
/* The kind a COMMIT/ALIAS slot carries: 1, 2, WAVETABLE, or 0 (refused). */
static u32 wire_kind(u32 dst){u32 b=dst&0x300u;return b==0x100u?2:b==0x200u?WAVETABLE:b?0:1;}
static int busy(u32 p,u32 n)
{
    u32 i,f,q;for(i=0;i<128;i++){
        f=TABLE[2*i];q=TABLE[2*i+1];if(!f || q<LO || q>=HI)continue;
        if(p<q+2*slot_channels(i)*f && q<p+n)return 1;
    }return 0;
}
static void ack(u32 seq,u32 status)
{WIN[6]=(seq<<16)|status;DOORBELL=1;}
void audio_pool_receive(void)
{
    u32 seq,cmd,dst,len,sum,i,p,frames,n,ch,k;
    if(WIN[0]!=MAGIC)return;
    seq=WIN[1]>>16;cmd=WIN[1]&65535u;if(!seq)return;
    if(seq==last){ack(seq,answer);return;}
    dst=WIN[2];len=WIN[3];sum=MAGIC+WIN[1]+dst+len;
    n=cmd==2?len:cmd==5?4:0;
    if(n>992 || (n&3))goto reject;
    for(i=0;i<n/4;i++)sum+=WIN[8+i];
    if(sum!=WIN[4])return; /* incomplete publication: do not acknowledge */
    if(cmd==1){
        if(!pcm_span(dst,len) || (len&3) || busy(dst,len))goto reject;
        start=dst;extent=len;received=0;
    }else if(cmd==2){
        if(!start || !len || len>extent-received || dst!=start+received)goto reject;
        for(i=0;i<len/4;i++)((u32 *)dst)[i]=WIN[8+i];
        received+=len;
    }else if(cmd==3){
        frames=len;k=wire_kind(dst);ch=k==2?2:1;dst&=~0x300u;
        if(!k || dst>=128 || !frames || frames>(HI-LO)/(2*ch) || !start ||
           ((2*ch*frames+3)&~3u)!=extent || received!=extent)goto reject;
        TABLE[2*dst]=0;CHANNELS[dst]=(unsigned char)k;TABLE[2*dst+1]=start;TABLE[2*dst]=frames;
        start=extent=received=0;
    }else if(cmd==4){
        if(dst>=128 || len)goto reject;
        TABLE[2*dst]=0;TABLE[2*dst+1]=0;CHANNELS[dst]=1;
    }else if(cmd==5){
        p=WIN[8];frames=len;k=wire_kind(dst);ch=k==2?2:1;dst&=~0x300u;
        if(!k || dst>=128 || !frames || frames>0x7fffffu)goto reject;
        if(k!=1 || !stock(p,frames)){
            if(!pcm_span(p,2*ch*frames))goto reject;
            for(i=0;i<128;i++)if(TABLE[2*i]==frames && TABLE[2*i+1]==p && slot_kind(i)==k)break;
            if(i==128)goto reject;
        }
        TABLE[2*dst]=0;CHANNELS[dst]=(unsigned char)k;TABLE[2*dst+1]=p;TABLE[2*dst]=frames;
    }else if(cmd==6){
        if(dst || len)goto reject;sum=seq;
        for(i=0;i<64;i++){WIN[8+i]=cursors[i];sum+=cursors[i];}
        for(i=0;i<80;i++){WIN[72+i]=marks[i];sum+=marks[i];}WIN[7]=sum;
    }else goto reject;
    last=seq;answer=1;ack(seq,1);return;
reject:last=seq;answer=2;ack(seq,2);
}
