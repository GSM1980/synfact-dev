/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN's tail (mods/grain-st/tail.c) against what it replaces, on a
 * core's AUDIO image in analog-emu's cfbench (tests/test_grain_st_natives_emu.py):
 * grain_output (x 4, saturating) then the native gain ramp 400045a0 and output
 * ramp 400049f4, on L and, for a stereo track, on R from the values L started
 * from. Random sums (from silence to far past saturation), voices, MACSR modes
 * and whatever an earlier routine left in ACC0. Built with the bank's compiler
 * and flags, linked after the AUDIO image; never in a bank.
 * check_tail returns (mismatching words << 16) | cases.
 */
#define GRAIN_C_RUNS 1
#include "../mods/grain-st/engine.c"
#include "../mods/grain-st/tail.c"
typedef unsigned char u8;
#define RAMP ((void (*)(void *,void *))0x400045a0u)
#define OUTPUT ((void (*)(void *,void *,void *,void *,void *))0x400049f4u)
static u32 seed;
static u32 rng(void){seed=seed*1664525u+1013904223u;return seed;}
static u32 voice[2][452];
static s32 acc[2][64],buf[64],outs[2][64],zero[33];
static u32 get_macsr(void){u32 m;__asm__ volatile("move.l %%macsr,%0":"=d"(m));return m;}
static void set_macsr(u32 m){__asm__ volatile("move.l %0,%%macsr"::"d"(m):"cc");}
static void set_acc0(u32 v){__asm__ volatile("move.l %0,%%acc0"::"d"(v));}
static void copy_words(void *to,const void *from,u32 n){u32 i;for(i=0;i<n;i++)((u32 *)to)[i]=((const u32 *)from)[i];}
static void native_tail(u32 *v,const s32 *l,const s32 *r,s32 *out,s32 *rout)
{
    int locals[2]={0,1};u32 ramp,start[2];
    grain_output(l,buf);if(r)grain_output(r,buf+32);
    ramp=v[0x3d4/4];RAMP(buf,v);
    if(r){v[0x3d4/4]=ramp;RAMP(buf+32,v);}
    start[0]=v[6];start[1]=v[7];OUTPUT(buf,zero,out,locals,v);
    if(r){v[6]=start[0];v[7]=start[1];OUTPUT(buf+32,zero,rout,locals,v);}
}
static s32 sum(void)
{
    s32 x=(s32)rng();
    switch(rng()&3u){case 0:return x>>(3+(rng()&15));case 1:return x>>2;case 2:return x;default:return 0;}
}
u32 check_tail(u32 cases,u32 start)
{
    static const u32 modes[4]={0x20,0xa0,0x00,0x30};
    u32 k,i,bad=0,macsr=get_macsr(),a0,mode,stereo;
    seed=start;
    for(k=0;k<cases;k++){
        for(i=0;i<452;i++)voice[0][i]=rng();
        for(i=0;i<64;i++)acc[0][i]=sum();
        voice[0][0x34/4]=(rng()&7)==0;voice[0][0x38/4]=rng()&1;
        if(rng()&1)voice[0][0x3e8/4]=0x80000000u;
        if(rng()&1)voice[0][0x3d0/4]=0x80000000u;
        mode=modes[k&3];a0=rng();if(k&4)a0=0;stereo=(k>>3)&1u;
        copy_words(voice[1],voice[0],452);copy_words(acc[1],acc[0],64);
        set_macsr(mode);set_acc0(a0);
        native_tail(voice[0],acc[0],stereo?acc[0]+32:0,outs[0],outs[0]+32);
        set_macsr(mode);set_acc0(a0);
        if(stereo)grain_tail2(acc[1],acc[1]+32,outs[1],outs[1]+32,voice[1]);
        else grain_tail1(acc[1],outs[1],voice[1]);
        for(i=0;i<(stereo?64u:32u);i++)bad+=outs[0][i]!=outs[1][i];
        for(i=0;i<0x708/4;i++)bad+=voice[0][i]!=voice[1][i];
    }
    set_macsr(macsr);
    return bad<<16|cases;
}
/* One block's tail, native and one pass, mono and stereo, for instruction counts. */
void bench_native1(void){native_tail(voice[0],acc[0],0,outs[0],0);}
void bench_tail1(void){grain_tail1(acc[1],outs[1],voice[1]);}
void bench_native2(void){native_tail(voice[0],acc[0],acc[0]+32,outs[0],outs[0]+32);}
void bench_tail2(void){grain_tail2(acc[1],acc[1]+32,outs[1],outs[1]+32,voice[1]);}
