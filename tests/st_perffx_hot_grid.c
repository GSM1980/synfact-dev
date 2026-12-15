/* SPDX-License-Identifier: GPL-2.0-or-later
 * ColdFire probe for beat-repeat/hot.s's br_hot_grid: the sequencer clock
 * words at their firmware addresses get random values around every limit,
 * and the result must be module.c's grid_phase() with control.c's
 * br_grid_phase. tests/test_st_perffx_mashup_steady.py runs it on cfbench.
 */
#include "../mods/perffx-st/beat-repeat/engine.h"

#define BR_BPM (*(volatile br_u32 *)0x402d7360u)
#define BR_PLAYING (*(volatile br_u32 *)0x43bd83bcu)
#define BR_FRAME_TIME (*(volatile br_u32 *)0x800046ecu)
#define BR_TICK_DEADLINE (*(volatile br_u32 *)0x800046e8u)
#define BR_MASTER_STEP (*(volatile unsigned short *)0x43bd83c0u)
#define BR_MASTER_TICK (*(volatile unsigned char *)0x43bd83c2u)
#define BR_MASTER_SCALE (*(volatile unsigned char *)0x43bd8468u)
#define BR_SCALE_TICKS ((volatile br_u32 *)0x401dac58u)
#define BR_SCALE_COUNT 7u
extern br_u32 br_hot_grid(br_u32 *tempo);

/* hot.s's other entries call these; the probe never runs them. */
char mu_state[512],br_engine_state[128];
unsigned char br_output_only,br_history_gap,br_recording,br_physical_saved;
br_u32 br_physical_active;
void (*br_replace_output)(void);
void mu_steady(void){}
void br_audio(void){}
void br_physical_begin(void){}
void br_physical_output(void){}
void br_physical_restore(void){}
void br_sink32(void){}
void br_publish32(void){}

static br_u32 rng;
static br_u32 rand32(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static br_u32 reference(br_u32 *bpm120)        /* module.c's grid_phase() */
{
    br_u32 playing=BR_PLAYING,now=BR_FRAME_TIME,deadline=BR_TICK_DEADLINE;
    br_u32 step=BR_MASTER_STEP,tick=BR_MASTER_TICK,scale=BR_MASTER_SCALE,tempo=BR_BPM;
    *bpm120=tempo;
    return playing==1 && scale<BR_SCALE_COUNT?
        br_grid_phase(now,deadline,step,tick,BR_SCALE_TICKS[scale],tempo):BR_GRID_FREE;
}
/* n random clocks from seed: returns how many differ (0), or with which
 * the next call's count of results on the grid (not BR_GRID_FREE). */
static br_u32 on_grid;
br_u32 grid_run(br_u32 seed,br_u32 n)
{
    static const br_u32 tempi[]={3599,3600,3601,14400,20000,35999,36000,36001,0,0xffffffffu};
    br_u32 i,k,bad=0;
    rng=seed|1u;on_grid=0;
    for(k=0;k<BR_SCALE_COUNT;k++)BR_SCALE_TICKS[k]=(br_u32)"\x06\x0c\x18\x30\x04\x08\x10"[k];
    for(i=0;i<n;i++){
        br_u32 r=rand32(),a,b,ta=0,tb=1,tempo=r%3u?3600u+rand32()%32401u:tempi[rand32()%10u];
        br_s32 limit=(br_s32)(2u*tempo),remaining;
        switch(rand32()%6u){
        case 0:remaining=-limit-1+(br_s32)(rand32()%3u);break;
        case 1:remaining=(br_s32)(900000u+2u*tempo)-1+(br_s32)(rand32()%3u);break;
        case 2:remaining=(br_s32)rand32();break;
        default:remaining=(br_s32)(rand32()%(900000u+4u*tempo))-limit;break;
        }
        BR_PLAYING=r%7u?1u:rand32()%3u;
        BR_BPM=tempo;
        BR_FRAME_TIME=rand32();
        BR_TICK_DEADLINE=BR_FRAME_TIME+(br_u32)remaining;
        BR_MASTER_STEP=(unsigned short)rand32();
        BR_MASTER_SCALE=(unsigned char)(rand32()%9u);
        BR_MASTER_TICK=(unsigned char)(rand32()%50u);
        a=br_hot_grid(&ta);
        b=reference(&tb);
        if(a!=b || ta!=tb)bad++;
        if(b!=BR_GRID_FREE)on_grid++;
    }
    return bad;
}
br_u32 grid_on(br_u32 unused){(void)unused;return on_grid;}
