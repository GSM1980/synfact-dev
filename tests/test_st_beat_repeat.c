/* SPDX-License-Identifier: GPL-2.0-or-later
 * Independent absolute-time PCM oracle. No firmware or instrument access.
 */
#include "../mods/beat-repeat-st/engine.h"
static br_s32 history[2*BR_CAPACITY],take[2*BR_CAPACITY],bus[66];
struct br_engine br_probe_state;
br_s32 br_probe_bus[64];
static br_s32 signal(br_u32 frame,br_u32 side)
{
    br_u32 n=frame*0x19660du+0x3c6ef35fu+side*0x41414141u;
    n^=n<<13;n^=n>>17;n^=n<<5;return (br_s32)n;
}
static br_s32 blend(br_s32 a,br_s32 b,br_u32 weight)
{
    /* Separate scalar oracle; exact endpoint and representable intermediates. */
    br_s32 x,y;
    if(weight==32)return b;
    x=(a>>6)*(br_s32)(32-weight);y=(b>>6)*(br_s32)weight;
    return (x+y)*2;
}
#define CHECK(c,n) do{if(!(c))return (n);}while(0)
br_u32 br_test_engine(void)
{
    struct br_engine s;
    br_u32 frame=0,block,i,channel,gesture,choice=0,epoch=0,command=0;
    br_u32 anchor=0,maximum=0,quarter=0,length=0,pos=0,fade=0,copied=0;
    br_u32 travel=0,step=0;
    br_u32 rng=0x1234u,previous_command=0,valid,at,offset;
    br_s32 expected[64],last[2]={0,0},from[2]={0,0},v;
    br_engine_init(&s,history,take);
    for(block=0;block<2400;block++){
        gesture=block/60;
        rng=rng*1664525u+1013904223u;
        if(block%60==8 || block%60==41){
            epoch+=16;quarter=1u+rng%BR_CAPACITY;
            choice=1u+(rng>>20)%4u;command=epoch|choice;
        }else if(block%60==37 || block%60==57){choice=0;command=epoch;}
        else if(choice && block%3==0){choice=1u+(rng>>16)%4u;command=epoch|choice;}
        /* Also start a new gesture without an IRQ observing the intervening
         * release; generation must invalidate the old snapshot. */
        if(block%60==24){epoch+=16;command=epoch|choice;}
        valid=frame<BR_CAPACITY?frame:BR_CAPACITY;
        if(command!=previous_command){
            if(choice){
                if(!(previous_command&7u) || (previous_command&BR_EPOCH_MASK)!=(command&BR_EPOCH_MASK)){
                    maximum=quarter<valid?quarter:valid;anchor=frame;copied=0;
                }
                length=quarter>>(choice-1u);if(length>maximum)length=maximum;if(!length)length=1;
                pos=travel=0;
                step=choice==BR_BRAKE?1048576:524288;
            }
            if((previous_command&7u) || choice){from[0]=last[0];from[1]=last[1];fade=32;}
            previous_command=command;
        }
        if(choice){copied+=32;if(copied>maximum)copied=maximum;}
        for(i=0;i<32;i++){
            br_u32 read=pos,width=length/4,gate=16;
            if(choice==BR_SCATTER && pos>=width && pos<3*width)
                read=pos<2*width?pos+width:4*width-1-pos;
            if(choice==BR_CRUSH_GATE){
                br_u32 beginning=pos<length/2?0:length/2;
                br_u32 span=beginning?length-beginning:length/2;
                if(!span)span=length;
                br_u32 open=(3*span+3)/4,local=pos-beginning;
                gate=local<open?open-local:0;
                if(gate>local+1)gate=local+1;
                if(gate>16)gate=16;
                read=(pos/4)*4;
            }
            for(channel=0;channel<2;channel++){
                v=signal(choice?anchor-length+read:frame+i,channel);
                if(choice==BR_CRUSH_GATE)
                    v=((br_s32)((br_u32)v&0xfff00000u)/16)*(br_s32)gate;
                if(choice==BR_BRAKE || choice==BR_SPINBACK){
                    if(pos==length)v=0;
                    else{
                        br_u32 index=travel/512,a,b,weight=travel%512;
                        if(index>=length)index=length-1;
                        a=choice==BR_BRAKE?anchor-length+index:anchor-1-index;
                        b=a;
                        if(index+1<length)b=choice==BR_BRAKE?a+1:a-1;
                        br_s32 x=signal(a,channel)>>10,y=signal(b,channel)>>10;
                        v=((x*(br_s32)(512-weight)+y*(br_s32)weight)>>9)*1024;
                        if(choice==BR_BRAKE && length-pos<=32)
                            v=(v>>5)*(br_s32)(length-1-pos);
                    }
                }
                if(fade)v=blend(from[channel],v,33-fade);
                expected[2*i+channel]=v;last[channel]=v;
                bus[2*i+channel]=signal(frame+i,channel);
            }
            if(fade)fade--;
            if(choice && pos<length){
                if(choice==BR_BRAKE || choice==BR_SPINBACK){
                    travel+=step/2048;
                    if(choice==BR_BRAKE)step-=1048576/length;
                    else step+=1048576/length;
                }
                pos++;
                if(choice!=BR_BRAKE && pos==length){
                    pos=travel=0;step=524288;
                    from[0]=last[0];from[1]=last[1];fade=32;
                }else if(choice==BR_SCATTER && width && pos<=3*width && pos%width==0){
                    from[0]=last[0];from[1]=last[1];fade=32;
                }
            }
        }
        bus[64]=0x12121212;bus[65]=-1234567;
        s.quarter=quarter;s.command=command;
        br_engine_process(&s,bus);
        for(i=0;i<64;i++)CHECK(bus[i]==expected[i],100000u+64*block+i);
        CHECK(bus[64]==0x12121212 && bus[65]==-1234567,2);
        frame+=32;
        CHECK(s.write==(frame&(BR_CAPACITY-1u)),3);
        CHECK(s.valid==(frame<BR_CAPACITY?frame:BR_CAPACITY),4);
        if(choice){
            CHECK(s.copied==copied,5);
            for(i=0;i<copied;i++)for(channel=0;channel<2;channel++)
                CHECK(take[2*i+channel]==signal(anchor-maximum+i,channel),6);
        }
        /* Check every dry ring frame, even while replay is replacing output. */
        valid=frame<BR_CAPACITY?frame:BR_CAPACITY;
        for(i=0;i<valid;i++){
            at=frame-valid+i;offset=at&(BR_CAPACITY-1u);
            for(channel=0;channel<2;channel++)CHECK(history[2*offset+channel]==signal(at,channel),7);
        }
        (void)gesture;
    }
    /* Null/failed allocations bypass without touching output. */
    br_engine_init(&s,0,take);bus[0]=77;br_engine_process(&s,bus);CHECK(bus[0]==77,8);
    return 0;
}
br_u32 br_test_control(void)
{
    struct br_control c;br_u32 first,selected;
    br_control_init(&c);
    CHECK(!br_control_key(&c,36,1,1,0,14400),1);
    CHECK(!br_control_key(&c,36,1,0,1,14400),2);
    CHECK(!br_control_key(&c,36,3,1,1,14400),3);
    CHECK(br_control_key(&c,36,1,1,1,14400),4);first=c.command;
    CHECK((first&7u)==1 && c.quarter==24000,5);
    CHECK(br_control_key(&c,39,1,1,1,3600),6);
    selected=c.command;
    CHECK((selected&7u)==4 && (selected&BR_EPOCH_MASK)==(first&BR_EPOCH_MASK) && c.quarter==24000,7);
    CHECK(br_control_key(&c,39,9,0,0,3600) && c.command==selected,8);
    CHECK(br_control_key(&c,39,16,0,0,3600) && c.command==selected,9);
    CHECK(!br_control_key(&c,2,16,0,0,14400) && c.command==selected,10);
    CHECK(br_control_key(&c,36,16,0,0,14400) && !c.swallowed,11);
    CHECK(!br_control_key(&c,39,16,1,1,14400),12);
    CHECK(br_control_key(&c,39,1,1,1,3600) && c.command==(selected^BR_RETRIGGER),13);
    CHECK(br_control_key(&c,39,16,0,0,14400),14);
    for(br_u32 mode=1;mode<=4;mode++){
        CHECK(br_control_key(&c,35+mode,1,1,1,14400),15);
        for(br_u32 knob=0;knob<4;knob++){
            CHECK(br_control_turn(&c,knob,0x7fffffff) ||
                  br_knob(c.settings[mode-1],knob)==br_control_limit(mode,knob),16);
            CHECK(br_knob(c.settings[mode-1],knob)==br_control_limit(mode,knob),17);
            CHECK(!br_control_turn(&c,knob,1),18);
            CHECK(br_control_turn(&c,knob,-0x7fffffff) && !br_knob(c.settings[mode-1],knob),19);
        }
        CHECK(br_control_key(&c,35+mode,16,0,0,14400),20);
    }
    CHECK(br_control_key(&c,13,1,0,0,14400) && !(c.command&7u),21);
    CHECK(!br_control_turn(&c,0,1),22);
    CHECK(br_control_key(&c,13,9,0,0,14400) && br_control_key(&c,13,16,0,0,14400),23);
    CHECK(!br_control_key(&c,13,1,1,0,14400) && !c.swallowed,24);
    c.command=0xfffffff0u;CHECK(br_control_key(&c,36,1,1,1,3600),25);
    CHECK(c.command==(BR_RETRIGGER|BR_SCATTER) && c.quarter==96000,26);
    CHECK(!c.settings[0] && !c.settings[1] && !c.settings[2] && !c.settings[3],27);
    CHECK(!br_control_turn(&c,0,8) && !br_knob(c.settings[0],0),28);
    CHECK(br_control_turn(&c,0,8) && br_knob(c.settings[0],0)==1,29);
    CHECK(!br_control_turn(&c,0,12) && !br_control_turn(&c,0,-4),30);
    CHECK(br_control_turn(&c,0,-12) && !br_knob(c.settings[0],0),31);
    return 0;
}
/* Counts exclude preparation. The production-capacity engine is compiled
 * separately for these calls; tests above use a small ring to exhaust wraps. */
void br_probe_prepare(br_u32 mode)
{
    br_u32 i;
    br_engine_init(&br_probe_state,history,take);
    br_probe_state.valid=BR_CAPACITY;
    for(i=0;i<2*BR_CAPACITY;i++){history[i]=signal(i/2,i&1);take[i]=history[i];}
    for(i=0;i<64;i++)br_probe_bus[i]=signal(i/2,i&1);
    br_probe_state.quarter=BR_CAPACITY<24000?BR_CAPACITY:24000;
    if(mode){
        br_probe_state.command=9;br_engine_process(&br_probe_state,br_probe_bus);
        if(mode!=2)br_probe_state.copied=br_probe_state.maximum;
        br_probe_state.fade=0;
        if(mode==3)br_probe_state.position=br_probe_state.length-7;
        if(mode==4)br_probe_state.command=17;
        if(mode==5)br_probe_state.command=8;
    }
}
/* Production timing starts with a mostly frozen history span, as it does
 * when the core owns both MAIN sinks. */
void br_probe_prepare_fx(br_u32 effect,br_u32 seam)
{
    br_probe_prepare(0);
    br_probe_state.command=8|effect;
    br_engine_process(&br_probe_state,br_probe_bus);
    if(seam){
        br_probe_state.position=effect==BR_SCATTER?br_probe_state.slice_width-7:br_probe_state.length-7;
        if(effect==BR_BRAKE){br_probe_state.speed=600;br_probe_state.phase=3000u<<9;}
    }
}
#ifndef BR_PORTABLE
extern br_u32 st_probe_call(br_u32,br_u32,br_u32,br_u32,br_u32,br_u32);
extern void st_probe_mac_get(br_u32 *),st_probe_mac_set(const br_u32 *);
br_u32 br_test_abi(void)
{
    br_u32 mode,i,n,before[8],after[8];
    br_u32 mac[8]={0xf80,0x12345678,0x87654321,0x7fffffff,0x80000000,0x71238abc,0x9123def0,0xfffefdfc};
    br_s32 in[66],out[66];
    for(i=0;i<66;i++)in[i]=signal(i,0);
    for(n=0;n<=32;n++){
        for(i=0;i<66;i++)out[i]=123;
        st_probe_mac_set(mac);st_probe_mac_get(before);
        CHECK(!st_probe_call((br_u32)br_copy_frames,(br_u32)(out+1),(br_u32)(in+1),n,0,0),1);
        st_probe_mac_get(after);
        for(i=0;i<8;i++)CHECK(before[i]==after[i],2);
        for(i=0;i<66;i++)CHECK(out[i]==(i>=1 && i<1+2*n?in[i]:123),3);
    }
    for(mode=0;mode<6;mode++){
        br_probe_prepare(mode);st_probe_mac_set(mac);st_probe_mac_get(before);
        CHECK(!st_probe_call((br_u32)br_engine_process,(br_u32)&br_probe_state,(br_u32)br_probe_bus,0,0,0),4);
        st_probe_mac_get(after);for(i=0;i<8;i++)CHECK(before[i]==after[i],5);
    }
    return 0;
}
#endif
#ifdef BR_HOST
#include <stdio.h>
int main(void)
{
    br_u32 a=br_test_control(),b=br_test_engine();
    printf("control=%u engine=%u; 2400 blocks, 76800 exact stereo frames\n",a,b);
    return !!(a|b);
}
#endif
