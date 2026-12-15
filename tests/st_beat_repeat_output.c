/* SPDX-License-Identifier: GPL-2.0-or-later
 * Original native USB/main + DIRECT pipeline, rather than an assumed gain.
 * Native code is loaded privately from the user's stock OS by the runner.
 */
#include "../mods/perffx-st/beat-repeat/engine.h"
br_s32 br_probe_zeros[64];
br_s32 br_output_debug[8];
br_u32 br_output_debug_value(br_u32 i){return (br_u32)br_output_debug[i&7u];}
extern void br_probe_native_direct(const br_s32 *,br_s32 *,br_u32);
extern void br_sink32(br_s32 *,const br_s32 *);
extern void br_publish32(br_s32 *,const br_s32 *);
extern br_u32 st_probe_call(br_u32,br_u32,br_u32,br_u32,br_u32,br_u32);
extern void st_probe_mac_get(br_u32 *),st_probe_mac_set(const br_u32 *);
br_u32 br_test_native_output(void)
{
    br_s32 raw[128],usb[64],native[256],ours[256],gain[2],step[2]={0,0};
    br_u32 i,n,level,rng=0x19660du,before[8],after[8];
    br_u32 mac[8]={0xa0,0,0,0,0,0,0,0xffffffffu};
    for(level=0;level<4;level++)for(n=0;n<16;n++){
        for(i=0;i<64;i++){
            rng=rng*1664525u+1013904223u;
            raw[i]=0;raw[64+i]=(br_s32)rng>>7;
        }
        for(i=0;i<256;i++){native[i]=0x12121212;ours[i]=0x12121212;}
        for(i=0;i<256;i++)((volatile br_s32 *)0x8000e1b0u)[i]=0;
        gain[0]=gain[1]=(br_s32)0x80000000u;
        st_probe_mac_set(mac);
        ((void (*)(br_s32 *,const br_s32 *,br_s32 *,br_s32 *))0x4008eef8u)(usb,raw,gain,step);
        ((void (*)(br_s32 *,br_u32))0x4008ef42u)(usb,8);
        ((void (*)(br_s32 *,br_u32))0x4008ef42u)(raw+64,8);
        br_probe_native_direct(raw+64,native,level);
        /* Native internal DIRECT gain is -1: the same inverted polarity
         * as USB MAIN is negated before its 24-bit physical store. */
        st_probe_mac_get(before);
        if(st_probe_call((br_u32)br_sink32,(br_u32)ours,(br_u32)usb,8,0,0))return 1;
        st_probe_mac_get(after);
        for(i=0;i<8;i++)if(before[i]!=after[i])return 2;
        for(i=0;i<32;i++)if(native[8*i+5]!=ours[8*i+5] || native[8*i+3]!=ours[8*i+3]){
            br_output_debug[0]=usb[2*i];br_output_debug[1]=native[8*i+5];br_output_debug[2]=ours[8*i+5];br_output_debug[3]=raw[64+2*i];
            br_output_debug[4]=usb[2*i+1];br_output_debug[5]=native[8*i+3];br_output_debug[6]=ours[8*i+3];br_output_debug[7]=raw[65+2*i];
            return 0x10000u+level*4096+n*64+i;
        }
        for(i=0;i<256;i++)if(i%8!=3 && i%8!=5 && ours[i]!=0x12121212)return 3;
    }
    for(i=0;i<64;i++)usb[i]=i%4==0?(br_s32)0x80000000u:i%4==1?0x7fffffff:i%4==2?-1:1;
    for(i=0;i<256;i++)ours[i]=0x34343434;
    st_probe_mac_set(mac);st_probe_mac_get(before);
    if(st_probe_call((br_u32)br_sink32,(br_u32)ours,(br_u32)usb,0,0,0))return 4;
    st_probe_mac_get(after);for(i=0;i<8;i++)if(before[i]!=after[i])return 5;
    for(i=0;i<32;i++){
        br_s32 l=usb[2*i],r=usb[2*i+1];
        l=l==(br_s32)0x80000000u?0x7fffffff:-l;
        r=r==(br_s32)0x80000000u?0x7fffffff:-r;
        if(ours[8*i+5]!=(l>>8) || ours[8*i+3]!=(r>>8))return 6;
    }
    for(i=0;i<256;i++)if(i%8!=3 && i%8!=5 && ours[i]!=0x34343434)return 7;
    {
        br_s32 *packet=(br_s32 *)0x80004760u;
        for(i=0;i<640;i++)packet[i]=0x46464646;
        for(i=0;i<256;i++)native[i]=0x34343434;
        if(st_probe_call((br_u32)br_publish32,(br_u32)native,(br_u32)usb,0,0,0))return 8;
        st_probe_mac_get(after);
        for(i=0;i<8;i++)if(before[i]!=after[i])return 9;
        for(i=0;i<256;i++)if(native[i]!=ours[i])return 10;
        for(i=0;i<640;i++){
            br_u32 channel=i%20;
            if(packet[i]!=(channel<2?usb[2*(i/20)+channel]:0x46464646))return 11;
        }
    }
    return 0;
}
