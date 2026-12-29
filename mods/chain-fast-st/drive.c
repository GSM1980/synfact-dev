/* SPDX-License-Identifier: GPL-2.0-or-later
 * The stock overdrive (OS 1.42 AUDIO 4000112c) without the work that a drive
 * at 0 multiplies by 0.
 *
 * The native routine runs the eight digital tracks in pairs. For each track
 * it raises the signal by a gain that ramps over the block, clips it with a
 * polynomial (three passes), and mixes: out = dry x + wet y, both weights
 * ramping. A track whose row word 0x28 is <= 0 has targets dry 0x3fffffff and
 * wet 0. When its current wet weight is 0 too, every wet product is 0 and
 * out = dry x, whatever the clipper made. That is every track of a kit whose
 * drives are at 0, on any machine.
 *
 * Here those tracks take that MAC alone. The others run the native's two
 * loops (kernels.s), two tracks at a time whichever they are. An odd one
 * takes an idle track along, as the native pair does. So no kit costs more
 * pairs than the native's four. The kept state is the native's, word for word:
 * wet 800083b0, dry 800083d0, last gain 80008430, and the scratch 800083f0 and
 * 80008410. tests/test_st_chain_fast_cfbench.py compares both. */
#include <syntakt/audio-hot.h>
#include <syntakt/chain.h>
typedef unsigned int u32;typedef int s32;typedef unsigned short u16;typedef unsigned char u8;
#define STATE ((u32 *)0x800083b0u)
enum {WET=0,DRY=8,GAIN=16,STEP=24,LAST=32};
#define TABLE ((const s32 *)0x800081b0u)
#define OPEN 0x3fffffffu
#define DRIVE(t) (*(const short *)(rows+142u*(t)+0x50))
void chain_drive_pair(s32 *a,s32 *b,const u32 *p);
/* out = dry x, dry ramping. Four products at a time when it is still. */
static __inline__ void dry_track(s32 *x,s32 dry,s32 step)
{
    s32 *end=x+32,*in=x;s32 a,b,c,d;
    if(step){
        __asm__ volatile("1:\n\tmove.l (%0),%%d0\n\tmac.l %1,%%d0,%%acc0\n\tadd.l %2,%1\n\t"
                         "movclr.l %%acc0,%%d0\n\tmove.l %%d0,(%0)+\n\tcmpa.l %3,%0\n\tbne.s 1b"
                         :"+a"(x),"+d"(dry):"d"(step),"a"(end):"d0","cc","memory");
        return;
    }
    /* reads four words past the end, as the native reads two: never used */
    __asm__ volatile("move.l (%1)+,%2\n\tmove.l (%1)+,%3\n\tmove.l (%1)+,%4\n\tmove.l (%1)+,%5\n"
        "1:\n\tmac.l %6,%2,(%1)+,%2,%%acc0\n\tmac.l %6,%3,(%1)+,%3,%%acc1\n\t"
        "mac.l %6,%4,(%1)+,%4,%%acc2\n\tmac.l %6,%5,(%1)+,%5,%%acc3\n\t"
        "movclr.l %%acc0,%%d0\n\tmove.l %%d0,(%0)+\n\tmovclr.l %%acc1,%%d0\n\tmove.l %%d0,(%0)+\n\t"
        "movclr.l %%acc2,%%d0\n\tmove.l %%d0,(%0)+\n\tmovclr.l %%acc3,%%d0\n\tmove.l %%d0,(%0)+\n\t"
        "cmpa.l %7,%0\n\tbne.s 1b"
        :"+a"(x),"+a"(in),"=&d"(a),"=&d"(b),"=&d"(c),"=&d"(d):"a"(dry),"a"(end):"d0","cc","memory");
}
/* One track for the pair kernel: {gain, step, dry, step, wet, step}; its
 * weights are at their targets after it. */
static void pair_words(u32 *p,u32 t,s32 drive)
{
    u32 *s=STATE;s32 dry=0,wet=0x7fffffff;
    if(drive<=0){dry=0x7fffffff;wet=0;}
    else if(drive<=2047){wet=drive<<20;dry=0x7fffffff-wet;}
    dry>>=1;
    __asm__ volatile("msac.l %0,%1,%%acc0\n\tmovclr.l %%acc0,%0":"+d"(wet):"d"(TABLE[drive>>8]):"cc");
    p[0]=s[LAST+t];p[1]=s[STEP+t];
    p[2]=s[DRY+t];p[3]=(u32)((s32)((u32)dry-s[DRY+t])>>5);
    p[4]=s[WET+t];p[5]=(u32)((s32)((u32)wet-s[WET+t])>>5);
    s[DRY+t]=(u32)dry;s[WET+t]=(u32)wet;
}
ST_AUDIO_HOT(20,st_chain_drive)
void st_chain_drive(s32 *x,u8 *rows)
{
    u32 *s=STATE,t,on=0,odd=0,p[12];s32 *held=0;
    for(t=0;t<8;t++){
        s32 drive=DRIVE(t),g=drive*drive*2;
        __asm__ volatile("mac.l %1,%0,%%acc0\n\tmovclr.l %%acc0,%0":"+d"(g):"d"(0x6c5a83ad):"cc");
        g+=0x13a57c52;
        s[GAIN+t]=(u32)g;s[STEP+t]=(u32)((s32)((u32)g-s[LAST+t])>>5);
        if(drive>0 || s[WET+t]){on|=1u<<t;odd^=1;}
    }
    if(odd)on|=~on&(on+1);                             /* the lowest idle track goes along */
    for(t=0;t<8;t++,x+=32){
        if(!(on&(1u<<t))){dry_track(x,(s32)s[DRY+t],(s32)(OPEN-s[DRY+t])>>5);s[DRY+t]=OPEN;}
        else if(!held){held=x;pair_words(p,t,DRIVE(t));}
        else{pair_words(p+6,t,DRIVE(t));chain_drive_pair(held,x,p);held=0;}
        s[LAST+t]=s[GAIN+t];
    }
}
