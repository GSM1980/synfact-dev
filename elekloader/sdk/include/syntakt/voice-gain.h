/* SPDX-License-Identifier: GPL-2.0-or-later
 * AUDIO, for a machine that keeps the native voice's gain stage: its two
 * passes in one. The natives, in their order, are 400045a0 (x = -(g x x),
 * fractional MSAC, g moving from the voice's +3d4 to +3d0 over the block,
 * saturating) and 400049f4 (out = ramp x x, ramp moving from the voice's +18
 * to +8; its second buffer is silence in these machines and adds nothing).
 * Same EMAC operations under the caller's MACSR, same output, same voice
 * words after. Call it after the native 40003d42, which sets the gain target.
 * The gained signal in between is not written anywhere: nothing reads it.
 * ACC0 must be clear on entry, as every stock routine and movclr leave it. */
#ifndef ELEKLOADER_ST_VOICE_GAIN_H
#define ELEKLOADER_ST_VOICE_GAIN_H
#ifdef __mcoldfire__
struct st_voice_ramps {int gain,step,ramp,slope;};
/* Reads the block's two ramps and leaves the voice as the natives do. Returns
 * 1 when both stand still and the gain is -1.0 in plain fractional mode: the
 * MSAC then gives its input exactly, and out = ramp x x. */
static __inline__ int st_voice_ramps(unsigned int *v,struct st_voice_ramps *r)
{
    int target,step;unsigned int stop=v[2],mode;
    if(v[0x34/4])v[0x3d0/4]=0;
    else if(v[0x38/4] && v[0x3e8/4]==0x80000000u)v[0x3d4/4]=v[0x3d0/4];
    target=step=(int)v[0x3d0/4];r->gain=(int)v[0x3d4/4];
    __asm__("sub.l %1,%0\n\tsats.l %0":"+d"(step):"g"(r->gain):"cc");
    r->step=step>>5;
    r->ramp=(int)v[6];r->slope=(int)(stop-(unsigned int)r->ramp)>>5;
    v[0x3d4/4]=(unsigned int)target;v[6]=stop;v[7]=v[3];
    if(r->step | r->slope | (r->gain^(int)0x80000000u))return 0;
    __asm__ volatile("move.l %%macsr,%0":"=d"(mode));
    return (mode&0x70u)==0x20u;
}
/* 32 frames, in to out (they may be the same). */
static __inline__ void st_voice_gain(const int *in,int *out,void *voice)
{
    struct st_voice_ramps r;const int *end=in+32;int x;
    if(st_voice_ramps((unsigned int *)voice,&r))
        __asm__ volatile("1:\n\t"
            ".rept 2\n\tmove.l (%[in])+,%[x]\n\tmac.l %[ramp],%[x],%%acc0\n\t"
            "movclr.l %%acc0,%[x]\n\tmove.l %[x],(%[out])+\n\t.endr\n\t"
            "cmpa.l %[end],%[in]\n\tbne.s 1b"
            :[in]"+&a"(in),[out]"+&a"(out),[x]"=&d"(x)
            :[end]"a"(end),[ramp]"a"(r.ramp):"cc","memory");
    else
        __asm__ volatile("1:\n\tmove.l (%[in])+,%[x]\n\t"
            "msac.l %[g],%[x],%%acc0\n\tmovclr.l %%acc0,%[x]\n\t"
            "add.l %[step],%[g]\n\tsats.l %[g]\n\t"
            "mac.l %[ramp],%[x],%%acc0\n\tmovclr.l %%acc0,%[x]\n\tmove.l %[x],(%[out])+\n\t"
            "add.l %[slope],%[ramp]\n\tcmpa.l %[end],%[in]\n\tbne.s 1b"
            :[in]"+&a"(in),[out]"+&a"(out),[g]"+&d"(r.gain),[ramp]"+&d"(r.ramp),[x]"=&d"(x)
            :[end]"a"(end),[step]"d"(r.step),[slope]"d"(r.slope):"cc","memory");
}
#endif
#endif
