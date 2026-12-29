/* SPDX-License-Identifier: GPL-2.0-or-later
 * The stock multimode filter (OS 1.42 AUDIO 400019d6) on a mono track,
 * without the work that is multiplied by 0.
 *
 * The native routine has two parts. The first computes the block's targets
 * from the row; it runs as it is, from a copy made on the unit out of the
 * unit's own AUDIO image (no firmware byte is in this source or in the bank).
 * The second runs three loops of 32 frames: the filter (two outputs), a second
 * stage on them, and the mix of the dry signal and both stages with three
 * ramping weights. This is the second part, with the native's EMAC operations
 * in their order, and three shortcuts:
 *  - types 0 (LP), 1 (HP) and 7 (OFF) mix the second stage with weight 0. When
 *    the weight is already 0 the stage is skipped: the only state it leaves is
 *    its last input, which the filter's memory holds;
 *  - a filter whose coefficients are at their targets runs without its six
 *    ramps, whose steps are all 0;
 *  - LP's mix is one product.
 * And a fourth, for a track whose row and cutoff word are the last block's
 * (st_chain_steady): its coefficients and weights already are the targets, so
 * the first part is not run and the filter and its mix are one loop.
 * samplers-st's stereo tail (stereo/multimode.s) does the same on L and R.
 * tests/test_st_chain_fast_cfbench.py compares it with the native routine. */
#include <syntakt/audio-hot.h>
#include <syntakt/chain.h>
typedef unsigned int u32;typedef int s32;typedef unsigned short u16;typedef unsigned char u8;
void chain_drive_install(st_chain_drive_fn *routine);      /* drive-site.c */
void chain_voices_install(void);                            /* voices.c */
#define FROM 0x400019d6u
#define BYTES 1230u                       /* to the join of its paths, 40001ea4 */
#define PRINT 0xe1c6c2f4u                 /* OS 1.42's, FNV-1a */
u16 st_chain_first[BYTES/2+4] __attribute__((aligned(16)));
u32 st_chain_tail,st_chain_ready;
void chain_join(void);
void chain_mm_filter(s32 *buffer,const s32 *c,s32 *m,u32 moving);
void chain_mm_second(const s32 *buffer,const s32 *c,s32 last,s32 weight,s32 step);
void chain_mm_mix(s32 *buffer,const s32 *w,const s32 *step);
void chain_mm_mix_lp(s32 *buffer,s32 w,s32 step);
void chain_mm_still_lp(s32 *buffer,const s32 *c,s32 *m,s32 first);
void chain_mm_still(s32 *buffer,const s32 *c,s32 *m,s32 first,s32 dry);
#define RESET_PENDING ((volatile u8 *)0x80008550u)
#define SNAP ((volatile u8 *)0x80008558u)
#define TYPE ((u32 *)0x80008560u)
#define SECOND ((s32 *)0x80008580u)
#define STEPS ((s32 *)0x80008720u)
#define COEF ((s32 *)0x80008740u)
#define MIX ((s32 *)0x80008840u)
#define WEIGHT ((s32 *)0x800088e0u)
#define TARGET ((s32 *)0x80008900u)
#define MEMORY ((s32 *)0x80008920u)
#define WEIGHTS ((const s32 *)0x4000a288u) /* by the row's byte 4, 64 the middle */
static __inline__ s32 sub_sat(s32 a,s32 b)
{__asm__("sub.l %1,%0\n\tsats.l %0":"+d"(a):"g"(b):"cc");return a;}
static __inline__ s32 step_to(s32 to,s32 from)
{s32 d=sub_sat(to,from);if(d<0)d+=31;return d>>5;}
/* What the first part computes the targets from: the cutoff word x (31 bits,
 * envelope and modulation in it), RESO (the row's word 4) and the type. Kept
 * per track when a block ended with every coefficient at those targets and the
 * weights at that type's. Only the multimode's own code writes them: this
 * module and the stereo engine, which both say so here. 0: nothing held. */
static struct {u32 x,row;} held[8] __attribute__((aligned(16)));
#define ROW_KEY(row,type) ((u32)*(const u16 *)((row)+4)<<16 | 0x100u | (type))
ST_AUDIO_HOT(20,st_chain_ran)
void st_chain_ran(const u8 *row,s32 x,u32 t,u32 old)
{
    if(TYPE[t]==old && !SNAP[t]){held[t].x=(u32)x;held[t].row=ROW_KEY(row,old);}
    else held[t].row=0;
}
/* One buffer of a still track. mix: the type's weights (0..1, 7) or null. */
static void still(s32 *buffer,const s32 *c,s32 *m,s32 *second,u32 t,u32 type)
{
    static const s32 none[3]={0,0,0};
    if(!type)chain_mm_still_lp(buffer,c,m,0x7fffffff);
    else if(type<2 || type==7)chain_mm_still(buffer,c,m,type==1?(s32)0x80000000u:0,0x20000000);
    else{
        chain_mm_filter(buffer,c,m,0);
        chain_mm_second(buffer,c+6,*second,WEIGHT[t],0);
        chain_mm_mix(buffer,MIX+3*t,none);
    }
    *second=m[1];
}
u32 st_chain_steady(const u8 *row,s32 *buffer,s32 x,u32 t,u32 trig,s32 *other,s32 *m,s32 *second)
{
    u32 type=row[0];s32 *c;
    if(held[t].x!=(u32)x || held[t].row!=ROW_KEY(row,type) || RESET_PENDING[t] || SNAP[t])return 0;
    __asm__ volatile("move.l #160,%%macsr":::"cc");
    c=COEF+8*t;
    /* Two of the targets outlive the call: LP, HP and OFF do not compute 6 and
     * 7 and take what an earlier track left there, as the native does. */
    if(type<2 || type==7){c[6]=TARGET[6];c[7]=TARGET[7];}
    else{TARGET[6]=c[6];TARGET[7]=c[7];STEPS[6]=STEPS[7]=0;}
    still(buffer,c,MEMORY+2*t,SECOND+t,t,type);
    if(other)still(other,c,m,second,t,type);
    if(trig>>t&1)RESET_PENDING[t]=1;
    __asm__ volatile("move.l #32,%%macsr":::"cc");
    return 1;
}
ST_AUDIO_HOT(42,st_chain_multimode)
void st_chain_multimode(u8 *row,s32 *buffer,s32 x,u32 t,u32 trig,s32 word)
{
    s32 *c,*m,*mix,to[3],step[3],type;u32 i,old,moving=0,known;u8 reset;
    if(!buffer || t>7)return;
    if(!st_chain_ready){((st_chain_multimode_fn *)FROM)(row,buffer,x,t,trig,word);return;}
    if(st_chain_steady(row,buffer,x,t,trig,0,0,0))return;
    old=TYPE[t];
    st_chain_tail=(u32)chain_join;
    ((st_chain_multimode_fn *)(void *)st_chain_first)(row,buffer,x,t,trig,word);  /* MACSR a0 from here */
    c=COEF+8*t;m=MEMORY+2*t;mix=MIX+3*t;reset=RESET_PENDING[t];
    if((reset && word) || SNAP[t]){
        for(i=0;i<8;i++){c[i]=TARGET[i];STEPS[i]=0;}
        m[0]=0;m[1]=0;SNAP[t]=0;
    }else for(i=0;i<8;i++)moving|=(u32)(STEPS[i]=step_to(TARGET[i],c[i]));
    chain_mm_filter(buffer,c,m,moving);
    for(i=0;i<6;i++)c[i]=TARGET[i];
    if((old<2 || old==7) && !mix[2])SECOND[t]=m[1];
    else{
        s32 w=WEIGHT[t],goal=old<2 || old==7?WEIGHTS[64]:WEIGHTS[(signed char)row[4]];
        chain_mm_second(buffer,c+6,SECOND[t],w,(s32)((u32)goal-(u32)w)>>5);
        SECOND[t]=m[1];
    }
    c[6]=TARGET[6];c[7]=TARGET[7];
    WEIGHT[t]=WEIGHTS[(signed char)row[4]];
    type=(signed char)row[0];if(type<0)type=0;if(type>7)type=7;
    /* a change of type, but between two of 2..6: this block fades to silence
     * and the next one starts the new type clean */
    known=(u32)type==old || (old-2<=4 && (u32)type-2<=4);
    if(!known)SNAP[t]=1;
    if(reset){SNAP[t]=0;RESET_PENDING[t]=0;known=1;}
    if(trig>>t&1){SNAP[t]=0;RESET_PENDING[t]=1;known=1;}
    TYPE[t]=(u32)type;
    to[0]=known && (old==7 || old==1)?0x20000000:0;
    to[1]=!known?0:old==0?0x7fffffff:old==1?(s32)0x80000000u:0;
    to[2]=known && old>1 && old<7?0x7fffffff:0;
    for(i=0;i<3;i++)step[i]=step_to(to[i],mix[i]);
    if(!(mix[0] | step[0] | mix[2] | step[2]))chain_mm_mix_lp(buffer,mix[1],step[1]);
    else chain_mm_mix(buffer,mix,step);
    for(i=0;i<3;i++)mix[i]=to[i];
    st_chain_ran(row,x,t,old);
    __asm__ volatile("move.l #32,%%macsr":::"cc");
}
static u32 copy_first(void)
{
    const volatile u8 *from=(const volatile u8 *)FROM;const volatile u16 *words=(const volatile u16 *)FROM;
    u32 i,h=0x811c9dc5u,line;
    for(i=0;i<BYTES;i++)h=(h^from[i])*0x01000193u;
    if(h!=PRINT)return 0;
    for(i=0;i<BYTES/2;i++)st_chain_first[i]=words[i];
    st_chain_first[i++]=0x2079;                        /* movea.l st_chain_tail,a0 */
    st_chain_first[i++]=(u16)((u32)&st_chain_tail>>16);
    st_chain_first[i++]=(u16)(u32)&st_chain_tail;
    st_chain_first[i++]=0x4ed0;                        /* jmp (a0) */
    for(line=(u32)st_chain_first;line<(u32)(st_chain_first+i);line+=16)
        __asm__ volatile("cpushl %%bc,(%0)"::"a"(line):"memory");
    __asm__ volatile("nop":::"memory");
    return 1;
}
#ifndef CHAIN_DIRECTORY
#define CHAIN_DIRECTORY ((volatile u32 *)0x40040f30u)
#endif
/* Called once by the core at boot, before audio starts. The multimode goes to
 * word 3 only over the native: a filter module that is there already has
 * taken st_chain_multimode as its next entry by itself (a weak reference). */
void chain_fast_init(void)
{
    chain_drive_install(st_chain_drive);
    chain_voices_install();
    if(CHAIN_DIRECTORY[0]!=0x454c5301u || CHAIN_DIRECTORY[2]<2)return;
    st_chain_ready=copy_first();
    if(st_chain_ready && CHAIN_DIRECTORY[3]==FROM)CHAIN_DIRECTORY[3]=(u32)st_chain_multimode;
}
