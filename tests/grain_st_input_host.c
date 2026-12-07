/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN INPUT on the host, its firmware calls stubbed:
 * - its initializer against the service version the core hands it.
 *   core_modules_bind (mods/core-st/modules.c) gives a module version 1, 2
 *   when one of its subscriptions has ST_EV_VIEW, 3 when one has ST_EV_PRE
 *   or is ST_EV_NATIVE; a nonzero init rejects the whole bank. SP GRAIN
 *   0.1.0's first bank asked for 3 with view events only, and nothing loaded;
 * - FUNC + a knob's stops, AMNT and MODE by choice, one stop per 16 raw
 *   steps of travel, through the core's edit service.
 * Built and run by tests/test_grain_st.py.
 */
#include <stdio.h>
#include <syntakt/modules.h>
static st_u32 values[32],func_held;static int turn;
static st_u32 stub_type(void *view){(void)view;return 73;}
static int stub_delta(void *event,st_u32 a,st_u32 b){(void)event;(void)a;(void)b;return turn;}
static st_u32 stub_get(void *view,st_u32 id,unsigned char *locked){(void)view;*locked=0;return values[id-(0x1f9u+9u*32u)];}
static st_u32 stub_held(st_u32 key){return key==1u && func_held;}
static st_u32 stub_trig(void *ui){(void)ui;return 0;}
#define GRAIN_INPUT_NATIVE 1
#define GRAIN_INPUT_TYPE stub_type
#define GRAIN_INPUT_DELTA stub_delta
#define GRAIN_INPUT_GET stub_get
#define GRAIN_INPUT_HELD stub_held
#define GRAIN_INPUT_TRIG stub_trig
#include "../mods/grain-st/input.c"

static int failures;
#define CHECK(c,...) do{if(!(c)){failures++;printf("FAIL: ");printf(__VA_ARGS__);printf("\n");}}while(0)
static void edit(void *view,st_u32 id,int delta,st_u32 knob){(void)view;(void)knob;values[id-GRAIN_BASE]=(st_u32)((int)values[id-GRAIN_BASE]+delta);}
static unsigned char view[0x100];
/* Turn knob `index` by `raw` encoder steps (in single steps), FUNC held or not. */
static int knob(st_u32 index,int raw,int func)
{
    int taken=0,k,step=raw<0?-1:1;
    *(st_u32 *)(view+0x88)=0x14;*(st_u32 *)(view+0x90)=index>=8u && index<=12u;func_held=(st_u32)func;
    for(k=0;k!=raw;k+=step){turn=step;taken|=grain_input_encoder(view,0,GRAIN_BASE+index);}
    return taken;
}
int main(void)
{
    struct st_machine_ui_api ui={0};struct st_smz_api api;st_u32 j,version=1,e;
    ui.version=7;ui.edit=edit;
    /* modules.c's rule, on this module's own subscriptions */
    for(j=0;j<grain_input_module.count;j++){
        e=grain_input_module.subscriptions[j].event;
        if(e&ST_EV_VIEW && version<2)version=2;
        if(e&ST_EV_PRE || e==ST_EV_NATIVE)version=3;
    }
    api.version=version;api.ui=&ui;
    CHECK(!grain_input_module.init(&api),"init refused service version %u",version);
    api.version=1;CHECK(grain_input_module.init(&api),"init accepted service version 1");
    ui.version=6;api.version=version;CHECK(grain_input_module.init(&api),"init accepted UI API 6");
    ui.version=7;CHECK(!grain_input_module.init(&api),"init");
    /* Without FUNC: SIZE turns natively; AMNT and MODE step by choice. */
    values[2]=0x4000;CHECK(!knob(2,16,0) && values[2]==0x4000,"SIZE without FUNC is native");
    values[8]=0x0400;knob(8,15,0);CHECK(values[8]==0x0400,"AMNT: 15 steps are not a choice");
    knob(8,1,0);CHECK(values[8]==0x0500,"AMNT 5 after 16 steps: %x",values[8]);
    knob(8,16*9,0);CHECK(values[8]==0x0700,"AMNT stops at 7");
    values[12]=0;knob(12,32,0);CHECK(values[12]==0x0200,"MODE OSC");
    /* FUNC: TUNE by octaves from off-grid, SIZE on round durations, SCAN, FADE's minimum. */
    values[0]=0x4180;knob(0,16,1);CHECK(values[0]==0x4c00,"TUNE +12: %x",values[0]);
    knob(0,-32,1);CHECK(values[0]==0x3400,"TUNE -12: %x",values[0]);
    values[2]=0x4000;knob(2,16,1);CHECK(values[2]==0x47cf,"SIZE 200 ms: %x",values[2]);
    knob(2,-48,1);CHECK(values[2]==0x109d,"SIZE 20 ms: %x",values[2]);
    values[5]=0x4100;knob(5,-16,1);CHECK(values[5]==0x4000,"SCAN 0: %x",values[5]);
    knob(5,16*3,1);CHECK(values[5]==0x6000,"SCAN +1: %x",values[5]);
    values[10]=0x2000;knob(10,-16*4,1);CHECK(values[10]==0x0100,"FADE stops at 1: %x",values[10]);
    values[9]=0x7f00;knob(9,-32,1);CHECK(values[9]==0x3f80,"DIR 50 %%: %x",values[9]);
    values[4]=0x0400;knob(4,16,1);CHECK(values[4]==0x1000,"POS 16: %x",values[4]);
    /* DENS: quarters, and in SYNC the first value of each division. */
    values[12]=0;values[1]=0x4000;knob(1,16,1);CHECK(values[1]==0x6000,"DENS 96: %x",values[1]);
    values[12]=0x0100;values[1]=0;knob(1,16*7,1);CHECK(values[1]==(7u*0x7f01u+11u)/12u,"DENS SYNC 1/16: %x",values[1]);
    /* SPRD is control 14 (knob G of SYN 1): its stops; control 6 is never handled. */
    values[14]=0x0400;knob(14,16,1);CHECK(values[14]==0x0800,"SPRD 8: %x",values[14]);
    values[6]=0;CHECK(!knob(6,16,1) && values[6]==0,"control 6 untouched");
    /* SAMP keeps its own steps (the native edit turns it). */
    values[3]=0x0500;CHECK(!knob(3,16,1) && values[3]==0x0500,"SAMP is native");
    if(failures){printf("%d failures\n",failures);return 1;}
    printf("ok: init accepts service version %u; FUNC stops, AMNT and MODE choices\n",version);
    return 0;
}
