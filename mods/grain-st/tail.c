/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN's tail on AUDIO: the grains' sum to the track's output in one
 * pass. What it replaces, word for word (tests/test_grain_st_natives_emu.py
 * runs both on the core's AUDIO image in analog-emu):
 *   grain_output (engine.c): x = the sum x 4, saturating (one grain at full
 *     scale is 2^29);
 *   the native gain ramp 400045a0: x = -(g x x) (fractional MSAC), g moving
 *     from the voice's +3d4 to +3d0 over the block, saturating;
 *   the native output ramp 400049f4: out = ramp x x, ramp moving from the
 *     voice's +18 to +8 (the second buffer is zero and adds nothing).
 * The two ramps are samplers-st's st_voice_gains2 (audio/voice-stereo.c),
 * the natives' own EMAC operations in their order under the caller's MACSR;
 * the saturation is `add, sats` twice. The gained buffer is not written back:
 * nothing reads it after the output ramp. Call it after the native 40003d42
 * (it sets the gain target the ramp reads), as the natives run.
 */
#include "engine.h"
typedef grain_s32 s32;typedef grain_u32 u32;
#ifdef __mcoldfire__
#define SUB_SAT(out,a,b) __asm__("move.l %1,%0\n\tsub.l %2,%0\n\tsats.l %0":"=&d"(out):"r"(a),"r"(b):"cc")
/* The gain ramp's start (400045a0's prologue) and its per-frame step. */
static __inline__ void tail_start(u32 *v,s32 *target,s32 *g,s32 *step,s32 *end,s32 *ramp,s32 *slope)
{
    if(v[0x34/4])v[0x3d0/4]=0;
    else if(v[0x38/4] && v[0x3e8/4]==0x80000000u)v[0x3d4/4]=v[0x3d0/4];
    *target=(s32)v[0x3d0/4];*g=(s32)v[0x3d4/4];SUB_SAT(*step,*target,*g);*step>>=5;
    *end=(s32)v[2];*ramp=(s32)v[6];*slope=(s32)((u32)*end-(u32)*ramp)>>5;
}
void grain_tail1(const s32 *acc,s32 *out,void *voice)
{
    u32 *v=voice;s32 target,g,step,end,ramp,slope,a;const s32 *stop;
    tail_start(v,&target,&g,&step,&end,&ramp,&slope);
    __asm__ volatile(
        "lea 128(%[l]),%[e]\n"
        "1:\n\t"
        "move.l (%[l])+,%[a]\n\tadd.l %[a],%[a]\n\tsats.l %[a]\n\tadd.l %[a],%[a]\n\tsats.l %[a]\n\t"
        "msac.l %[g],%[a],%%acc0\n\tmovclr.l %%acc0,%[a]\n\t"
        "add.l %[s],%[g]\n\tsats.l %[g]\n\t"
        "mac.l %[ramp],%[a],%%acc0\n\tmovclr.l %%acc0,%[a]\n\tmove.l %[a],(%[ol])+\n\t"
        "add.l %[slope],%[ramp]\n\t"
        "cmpa.l %[e],%[l]\n\tbne.s 1b"
        :[l]"+a"(acc),[ol]"+a"(out),[g]"+d"(g),[ramp]"+d"(ramp),[a]"=&d"(a),[e]"=&a"(stop)
        :[s]"d"(step),[slope]"d"(slope):"cc","memory");
    v[0x3d4/4]=(u32)target;v[6]=(u32)end;v[7]=v[3];
}
void grain_tail2(const s32 *accl,const s32 *accr,s32 *out_l,s32 *out_r,void *voice)
{
    u32 *v=voice;s32 target,g,step,end,ramp,slope,a,b;const s32 *stop;
    tail_start(v,&target,&g,&step,&end,&ramp,&slope);
    __asm__ volatile(
        "lea 128(%[l]),%[e]\n"
        "1:\n\t"
        "move.l (%[l])+,%[a]\n\tadd.l %[a],%[a]\n\tsats.l %[a]\n\tadd.l %[a],%[a]\n\tsats.l %[a]\n\t"
        "msac.l %[g],%[a],%%acc0\n\tmovclr.l %%acc0,%[a]\n\t"
        "move.l (%[r])+,%[b]\n\tadd.l %[b],%[b]\n\tsats.l %[b]\n\tadd.l %[b],%[b]\n\tsats.l %[b]\n\t"
        "msac.l %[g],%[b],%%acc0\n\tmovclr.l %%acc0,%[b]\n\t"
        "add.l %[s],%[g]\n\tsats.l %[g]\n\t"
        "mac.l %[ramp],%[a],%%acc0\n\tmovclr.l %%acc0,%[a]\n\tmove.l %[a],(%[ol])+\n\t"
        "mac.l %[ramp],%[b],%%acc0\n\tmovclr.l %%acc0,%[b]\n\tmove.l %[b],(%[or])+\n\t"
        "add.l %[slope],%[ramp]\n\t"
        "cmpa.l %[e],%[l]\n\tbne.s 1b"
        :[l]"+a"(accl),[r]"+a"(accr),[ol]"+a"(out_l),[or]"+a"(out_r),[g]"+d"(g),[ramp]"+d"(ramp),
         [a]"=&d"(a),[b]"=&d"(b),[e]"=&a"(stop)
        :[s]"d"(step),[slope]"d"(slope):"cc","memory");
    v[0x3d4/4]=(u32)target;v[6]=(u32)end;v[7]=v[3];
}
#endif
