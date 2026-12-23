/* SPDX-License-Identifier: GPL-2.0-or-later
 * AUDIO SRAM probe, the AUDIO CPU's side (diagnostic, not a mod to keep).
 *
 * The question: how much faster is code in the CPU's internal SRAM than in DDR?
 * The stock bootstrap already runs there after it writes RAMBAR = 80000235, a
 * value whose SC bit keeps supervisor code off the SRAM's own port. So the
 * same code is timed from DDR (I-cache empty, then full), from SRAM with the
 * stock RAMBAR (the same two) and from SRAM with SC clear.
 *
 * At boot, before audio starts, interrupts masked and vectors 2..15 caught.
 * A CPU that hangs instead never confirms the bank, and the core's safe boot
 * returns to the previous one at the next start.
 * Then, once a block, 512 bytes run from SRAM and are checked, and the zone is
 * read back a part at a time: is it really free? */
#include "probe.h"
typedef unsigned int u32;typedef unsigned short u16;typedef unsigned char u8;
#ifndef ZONE
#define ZONE 0x800040b0u               /* ..800049e0: zero and unused, as far as we know */
#endif
#define ZONE_WORDS 588u
#define CODE (ZONE+16u)
#define DATA (CODE+2048u)              /* 32 words */
#define BODY 2048u
#define LIVE_BYTES 512u
#ifndef RAMBAR_STOCK
#define RAMBAR_STOCK 0x80000235u
#endif
#define RAMBAR_OPEN 0x80000225u        /* SC clear */
#ifndef VECTORS
#define VECTORS (*(u32 *volatile *)0x4004005cu)
#endif
#ifndef TIMER
#define TIMER (*(volatile u32 *)0xfc07400cu)
#endif
#ifndef MAILBOX
#define MAILBOX ((volatile u32 *)0x800u)
#endif
#ifndef AMP_CALL
#define AMP_CALL ((volatile u16 *)0x40000abcu)
#endif
#define AMP_NATIVE 0x4000168eu
#define FAULT 0xffffffffu
extern const u32 asp_empty[],asp_reg[],asp_mac[],asp_loop[],asp_bodies_end[];
u32 asp_run(const void *body,const u32 *data,u32 *hash,u32 invalidate);
void asp_fault(void);void asp_rambar(u32);u32 asp_mask(void);void asp_unmask(u32);void asp_amp(void);
u32 asp_report[ASP_WORDS+2];           /* read by MAIN's side, page by page */
static u32 ddr_data[32] __attribute__((aligned(16)));
static u32 sums[21],live_sum,live_hash,turn;
/* {body, loads from DDR} */
static const u32 *const body_of[ASP_BODIES]={asp_reg,asp_mac,asp_mac,asp_loop};

static void put(const u32 *from,u32 bytes)
{
    volatile u32 *to=(volatile u32 *)CODE;u32 i;
    for(i=0;i<bytes/4;i++)to[i]=from[i];
}
static u32 bytes_of(const u32 *body)
{return body==asp_empty?16u:body==asp_loop?(u32)asp_bodies_end-(u32)asp_loop:BODY;}
/* The shortest of four runs. mode: 0 DDR cold, 1 DDR warm, 2 SRAM first,
 * 3 SRAM again, 4 SRAM with SC clear. */
static u32 measure(const u32 *body,u32 mode,const u32 *data,u32 *hash)
{
    const void *at=mode<2?(const void *)body:(const void *)CODE;
    u32 i,t,best=FAULT,cold=!(mode&1);
    if(mode>=2)put(body,bytes_of(body));
    if(mode==4)asp_rambar(RAMBAR_OPEN);
    if(!cold)asp_run(at,data,hash,1);
    for(i=0;i<4;i++){
        t=asp_run(at,data,hash,cold);
        if(t==FAULT){best=FAULT;break;}
        if(t<best)best=t;
    }
    if(mode==4)asp_rambar(RAMBAR_STOCK);
    return best;
}
static u32 chunk(u32 c)
{const volatile u32 *p=(const volatile u32 *)ZONE+28*c;u32 i,s=0;for(i=0;i<28;i++)s=(s<<1|s>>31)+p[i];return s;}
static u32 live_check(void)
{const volatile u32 *p=(const volatile u32 *)(CODE+BODY-LIVE_BYTES);u32 i,s=0;for(i=0;i<LIVE_BYTES/4;i++)s=(s<<1|s>>31)+p[i];return s;}

void asp_audio_init(void)
{
    u32 saved[16],i,m,b,sr,t,*r=asp_report,*vectors=VECTORS,ok=1;
    u32 want[ASP_BODIES],hash,empty;
    volatile u32 *zone=(volatile u32 *)ZONE;
    for(i=0;i<ASP_WORDS;i++)r[i]=0;
    for(i=0;i<ZONE_WORDS;i++)if(zone[i]){r[ASP_CHANGED]=(u32)(zone+i);return;}   /* not ours */
    sr=asp_mask();
    for(i=2;i<16;i++){saved[i]=vectors[i];vectors[i]=(u32)asp_fault;}
    t=TIMER;for(i=0;i<100;i++)__asm__ volatile("nop");
    if(TIMER!=t)r[ASP_STATE]|=ASP_TIMER;
    for(i=0;i<32;i++)ddr_data[i]=((volatile u32 *)DATA)[i]=(i+1)*0x01234567u;
    for(m=0;m<ASP_MODES;m++){
        empty=measure(asp_empty,m,ddr_data,&hash);
        for(b=0;b<ASP_BODIES;b++){
            t=empty==FAULT?FAULT:measure(body_of[b],m,b==2?ddr_data:(const u32 *)DATA,&hash);
            if(t==FAULT){r[ASP_FAULTS]|=1u<<m;t=0;if(m>1)ok=0;}
            else{
                if(!m)want[b]=hash;
                else if(hash!=want[b]){r[ASP_STATE]|=ASP_WRONG;ok=0;}
                t=t>empty?t-empty:0;if(t>0xffffu)t=0xffffu;
            }
            i=m*ASP_BODIES+b;r[ASP_TICKS+i/2]|=i&1?t:t<<16;
        }
    }
    /* The zone as it stays: the register body, the data, and marks around. */
    for(i=0;i<ZONE_WORDS;i++)zone[i]=0xa5000000u+i;
    put(asp_reg,BODY);
    if(ok){asp_rambar(RAMBAR_OPEN);r[ASP_STATE]|=ASP_OPEN;}
    else asp_rambar(RAMBAR_STOCK);
    for(i=0;i<21;i++)sums[i]=chunk(i);
    live_sum=live_check();
    asp_run((const u8 *)asp_reg+BODY-LIVE_BYTES,ddr_data,&live_hash,0);
    r[ASP_LIVE]=0xffff0000u;
    for(i=2;i<16;i++)vectors[i]=saved[i];
    asp_unmask(sr);
    r[ASP_STATE]|=ASP_RAN;
    if(!ok || AMP_CALL[0]!=0x4eb9u || AMP_CALL[1]!=AMP_NATIVE>>16 || AMP_CALL[2]!=(AMP_NATIVE&0xffffu))return;
    *(volatile u32 *)(AMP_CALL+1)=(u32)asp_amp;
    /* the operand crosses a cache line: both to memory, both dropped */
    __asm__ volatile("cpushl %%bc,(%0)\n\tcpushl %%bc,(%1)\n\tnop"
        ::"a"((u32)AMP_CALL&~15u),"a"(((u32)AMP_CALL&~15u)+16):"memory");
    r[ASP_STATE]|=ASP_HOOKED;
}
static void answer(void)
{
    volatile u32 *w=MAILBOX;u32 head,seq,page,i;
    __asm__("":"+a"(w));               /* a low address: not a null pointer to the compiler */
    if(w[0]!=ASP_QUERY)return;
    head=w[1];seq=head>>16;page=w[2];
    if((head&0xffffu)!=ASP_COMMAND || !seq || page>=ASP_PAGES || w[4]!=ASP_QUERY+head+page || w[41]==seq)return;
    w[41]=0;w[40]=ASP_REPLY+page;
    for(i=0;i<6;i++)w[42+i]=asp_report[6*page+i];
    w[41]=seq;w[6]=seq<<16|1u;
}
/* Once a block, in the audio interrupt. Nothing runs from a zone that changed. */
void asp_block(void)
{
    u32 *r=asp_report,t,hash,low,high,c=turn;
    r[ASP_BLOCKS]++;
    if(!r[ASP_CHANGED]){
        if(chunk(c)!=sums[c])r[ASP_CHANGED]=ZONE+112*c;
        else if(live_check()!=live_sum)r[ASP_CHANGED]=CODE+BODY-LIVE_BYTES;
        else{
            t=asp_run((const u8 *)CODE+BODY-LIVE_BYTES,ddr_data,&hash,0);
            if(hash!=live_hash)r[ASP_ERRORS]++;
            low=r[ASP_LIVE]>>16;high=r[ASP_LIVE]&0xffffu;if(t>0xffffu)t=0xffffu;
            if(t<low)low=t;
            if(t>high)high=t;
            r[ASP_LIVE]=low<<16|high;
        }
        turn=c==20?0:c+1;
    }
    answer();
}
