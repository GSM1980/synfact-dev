/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN's encoders, through the core's guarded view events (as SP
 * WAVETBL's input.c, which this follows step for step):
 * - SAMP (knob D, SYN 1) opens SP WAVETBL's pool list (slot-list.c, weak:
 *   absent from a bank without SP WAVETBL); the native edit still turns it.
 *   The list's keys (YES, NO, the others) are SP WAVETBL's module's.
 * - FUNC + a knob sticks to typical values, one per detent of travel:
 *   TUNE by octaves, DENS by quarters (the divisions in SYNC), SIZE on round
 *   durations, POS in eighths, SCAN on simple speeds, SPRD, PAN, DIR, FADE
 *   and SHAP on a few steps (grain_stops). SAMP keeps its own.
 * - AMNT and MODE take one step per detent of travel (16 raw encoder steps,
 *   the SP machines' discrete travel), not one per raw step.
 * Every edit goes through the core (Sound, lock, undo).
 */
#include <syntakt/modules.h>
typedef st_u32 u32;typedef unsigned char u8;
#ifndef GRAIN_INPUT_NATIVE
#define GRAIN_INPUT_TYPE ((u32 (*)(void *))0x40030622u)
#define GRAIN_INPUT_DELTA ((int (*)(void *,u32,u32))0x400f6866u)
#define GRAIN_INPUT_GET ((u32 (*)(void *,u32,u8 *))0x40039160u)
#define GRAIN_INPUT_HELD ((u32 (*)(u32))0x40102f40u)
#define GRAIN_INPUT_TRIG ((u32 (*)(void *))0x400c2dd6u)
#endif
#define GRAIN_TYPE 73u
#define GRAIN_BASE (0x1f9u+(GRAIN_TYPE-64u)*32u)
#define GRAIN_KEY_FUNC 1u
#define GRAIN_TRAVEL 16
void slot_list_reset(void) __attribute__((weak));
void slot_list_begin(const struct st_machine_ui_api *,void *view,st_u32 type,st_u32 page,st_u32 id) __attribute__((weak));
void slot_list_close(void *view) __attribute__((weak));
static const struct st_machine_ui_api *grain_input_api;
static struct {u32 view,id;int pending;} grain_stick;

/* FUNC + a knob sticks to typical values; AMNT and MODE always step by
 * choice. Raw Q8 words, ascending. SIZE: 10, 20, 50, 100, 200, 500 ms, 1 s,
 * 2 s on engine.c's curve; SCAN: -2, -1, -1/2, -1/4, 0, 1/4, 1/2, 1, the
 * top; DENS in SYNC: the first value of each division, else quarters. */
static const unsigned short grain_size_stops[8]={0x0000,0x109d,0x2694,0x3731,0x47cf,0x5dc5,0x6e63,0x7f00};
static const unsigned short grain_scan_stops[9]={0x0000,0x2000,0x3000,0x3800,0x4000,0x4800,0x5000,0x6000,0x7f00};
static const unsigned short grain_sprd_stops[7]={0x0000,0x0800,0x1000,0x2000,0x4000,0x6000,0x7f00};
static const unsigned short grain_quarters[5]={0x0000,0x2000,0x4000,0x6000,0x7f00};
static const unsigned short grain_fade_stops[5]={0x0100,0x2000,0x4000,0x6000,0x7f00};   /* FADE's minimum is 1 */
static u32 copy_stops(u32 *stop,const unsigned short *from,u32 n){u32 i;for(i=0;i<n;i++)stop[i]=from[i];return n;}
static u32 grain_stops(void *view,u32 index,int func,u32 *stop)
{
    u32 n=0,i;u8 locked=0;
    if(index==8){for(i=1;i<=7u;i++)stop[n++]=i<<8;return n;}                       /* AMNT 1..7 (engine.h GR_MAX) */
    if(index==12){for(i=0;i<3;i++)stop[n++]=i<<8;return n;}                        /* MODE */
    if(!func)return 0;
    switch(index){
    case 0:for(i=0;i<5;i++)stop[n++]=0x2800u+i*12u*256u;return n;                  /* TUNE by octaves */
    case 1:
        if((GRAIN_INPUT_GET(view,GRAIN_BASE+12u,&locked)&65535u)>>8==1u){         /* SYNC: the divisions */
            for(i=0;i<12;i++)stop[n++]=(i*0x7f01u+11u)/12u;return n;}
        return copy_stops(stop,grain_quarters,5);
    case 2:return copy_stops(stop,grain_size_stops,8);
    case 4:for(i=0;i<=8;i++)stop[n++]=i<8?i*16u<<8:0x7f00u;return n;                /* POS in eighths */
    case 5:return copy_stops(stop,grain_scan_stops,9);
    case 14:return copy_stops(stop,grain_sprd_stops,7);                            /* SPRD */
    case 7:case 11:return copy_stops(stop,grain_quarters,5);                       /* PAN, SHAP */
    case 10:return copy_stops(stop,grain_fade_stops,5);
    case 9:for(i=0;i<5;i++)stop[n++]=i*0x1fc0u;return n;                            /* DIR 0/25/50/75/100 % */
    }
    return 0;                                                                         /* SAMP keeps its own */
}
static int grain_input_stick(void *view,void *event,u32 id,u32 index,int func)
{
    u32 stop[16],n,raw,next,i;u8 locked=0,*v=view;int delta,steps,bound;
    n=grain_stops(view,index,func,stop);
    if(!n)return 0;
    if(grain_stick.view!=(u32)view || grain_stick.id!=id)grain_stick.pending=0;
    grain_stick.view=(u32)view;grain_stick.id=id;
    delta=GRAIN_INPUT_DELTA(event,1,1);
    if((delta<0 && grain_stick.pending>0) || (delta>0 && grain_stick.pending<0))grain_stick.pending=0;
    /* Bound a batched turn to the list (signed: a negative turn is not huge). */
    bound=GRAIN_TRAVEL*(int)n;
    if(delta>bound)delta=bound;else if(delta< -bound)delta= -bound;
    steps=(grain_stick.pending+delta)/GRAIN_TRAVEL;grain_stick.pending=(grain_stick.pending+delta)%GRAIN_TRAVEL;
    if(!steps)return 1;
    raw=GRAIN_INPUT_GET(view,id,&locked)&65535u;next=raw;
    for(;steps>0;steps--){for(i=0;i<n && stop[i]<=next;i++){}if(i<n)next=stop[i];}
    for(;steps<0;steps++){for(i=n;i && stop[i-1]>=next;i--){}if(i)next=stop[i-1];}
    if(next==raw)return 1;
    /* A trig held for a lock: the first edit makes the lock, as the SP input does. */
    if((u8)GRAIN_INPUT_TRIG(*(void **)(v+0x6c)) && (GRAIN_INPUT_HELD(2) || GRAIN_INPUT_HELD(0x12)))
        grain_input_api->edit(view,id,0,index&7u);
    grain_input_api->edit(view,id,(int)next-(int)raw,index&7u);
    return 1;
}
static int grain_input_encoder(void *view,void *event,u32 id)
{
    u8 *v=view;u32 page,index;
    if(!grain_input_api || *(u32 *)(v+0x88)!=0x14 || GRAIN_INPUT_TYPE(view)!=GRAIN_TYPE)return 0;
    page=*(u32 *)(v+0x90);
    if(page==0 && id==GRAIN_BASE+3u){
        if(slot_list_begin && GRAIN_INPUT_DELTA(event,1,1))slot_list_begin(grain_input_api,view,GRAIN_TYPE,page,id);
        return 0;        /* the native edit turns SAMP */
    }
    if(slot_list_close)slot_list_close(view);
    index=id-GRAIN_BASE;
    /* SYN 1: 0..5, 7 and SPRD (14); SYN 2: 8..12 (main.c's layout). */
    if(page<2 && index<15u && index!=6u && index!=13u && (index>=8u && index<=12u)==(page==1u))
        return grain_input_stick(view,event,id,index,GRAIN_INPUT_HELD(GRAIN_KEY_FUNC)!=0);
    grain_stick.pending=0;return 0;
}
static void grain_input_key(void *view,void *event,u32 phase)
{(void)view;(void)event;(void)phase;grain_stick.pending=0;}
/* The core hands a module the service version its subscriptions need
 * (modules.c, core_modules_bind): 2 for view events without PRE, which is
 * all this module asks. Asking for 3 here failed the init, and a failed init
 * rejects the whole bank (0.1.0's first test bank: nothing loaded). */
static int grain_input_init(const struct st_smz_api *api)
{
    if(!api || api->version<2 || !api->ui || api->ui->version<7 || !api->ui->edit)return 1;
    grain_input_api=api->ui;grain_stick.view=0;grain_stick.pending=0;
    if(slot_list_reset)slot_list_reset();
    return 0;
}
static const struct st_smz_subscription grain_input_events[]={
    {ST_EV_ENC|ST_EV_VIEW,(void (*)(void))grain_input_encoder},
    {ST_EV_KEY|ST_EV_VIEW,(void (*)(void))grain_input_key}};
const struct st_smz_module grain_input_module={"SP GRAIN INPUT",grain_input_init,grain_input_events,2};
