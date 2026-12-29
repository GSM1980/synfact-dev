/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP WAVETBL's osc.s against engine.c's own loop, block by block, in
 * analog-emu's cfbench: test_wavetable_st_cfbench.py, which builds engine.c a
 * second time without osc.s, its functions ending in _c. */
#include "../mods/wavetable-st/engine.h"
void wt_osc_block_c(struct wt_osc *o,const struct wt_osc_in *in,wt_s32 *acc);
static short pcm[64*4088];
static unsigned seed;
static unsigned rng(void){seed=seed*1664525u+1013904223u;return seed>>7^seed<<11;}
static unsigned seen[8];
unsigned same_seen(unsigned i){return seen[i];}
/* Differing words over runs of blocks whose controls change now and then. */
unsigned same_wt(unsigned runs,unsigned start)
{
    static unsigned starts[64];
    static const unsigned waves[8]={1,2,3,8,16,33,63,64};
    int a[32],b[32];unsigned r,k,i,bad=0;struct wt_osc o,c;struct wt_osc_in in;
    unsigned was;
    seed=start;__asm__ volatile("move.l #0xa0,%macsr");
    for(i=0;i<64u*4088u;i++){k=rng();pcm[i]=(k&0x700)?(short)k:(k&1)?-32768:32767;}
    for(r=0;r<runs;r++){
        wt_osc_init(&o,rng());wt_osc_trig(&o);c=o;
        in.pcm=pcm;in.tempo=14400;in.shift=0;in.starts=0;in.waves=waves[rng()&7];
        if(!(rng()&3)){in.shift=!(rng()&3);in.waves=wt_sample_starts(in.waves*2048u,in.shift,starts);in.starts=starts;}
        in.anim=rng()%0xc00u;in.spd=rng()&0x7fff;in.pos=rng()&0x7fff;in.lev=rng()&0x7fff;in.alev=in.apos=0x4000;in.inc=wt_increment((int)(rng()&0x7fff));
        for(k=0;k<32;k++){
            if(!(rng()&7))in.inc=wt_increment((int)(rng()&0x7fff));
            if(!(rng()&7))in.pos=(rng()&3)?rng()&0x7fff:(rng()&1)*0x7f00u;
            if(!(rng()&7))in.lev=(rng()&3)?rng()&0x7fff:0;
            if(!(rng()&7))in.alev=(rng()&1)?rng()&0x7fff:0x4000;
            if(!(rng()&7))in.apos=(rng()&1)?0x3800u+(rng()&0xfffu):0x4000;
            for(i=0;i<32;i++)a[i]=b[i]=(int)(rng()&0x3fffffffu)-0x20000000;
            was=o.phase;
            wt_osc_block(&o,&in,a);wt_osc_block_c(&c,&in,b);
            for(i=0;i<32;i++)bad+=a[i]!=b[i];
            for(i=0;i<sizeof o/4;i++)bad+=((unsigned *)&o)[i]!=((unsigned *)&c)[i];
            seen[was!=o.phase]++;
        }
    }
    {unsigned v[3];__asm__ volatile("movclr.l %%acc0,%0\n\tmovclr.l %%acc1,%1\n\tmovclr.l %%acc2,%2":"=d"(v[0]),"=d"(v[1]),"=d"(v[2])::"cc");bad+=(v[0]|v[1]|v[2])!=0;}
    return bad;
}
