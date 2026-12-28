/* SPDX-License-Identifier: GPL-2.0-or-later
 * LFO3 2.1: the waves after RND. The renderer (render.s) takes its waves
 * and their latched values from lfo3_wave_table and the three value tables
 * below: 15-entry copies of the stock tables (0x40245b58, b04, b20, b3c),
 * filled by lfo3_shapes_init. Entries 7..14 call lfo3_wave_entry
 * (shapes.s), which passes the wave (D3), the increment (D5) and word 5 to
 * lfo3_shape. Same contract as the native waves: the phase of one cycle is
 * the whole u32 range, the result is a signed Q31 value. Bounded integer
 * code, no memory writes: it runs in the LFO operation for each engine.
 *
 *   7..10  DK1..DK4  sidechain ducks. Rest is 0 (no change to the
 *                    destination), the duck is -1 (a positive DEP pulls the
 *                    destination down). Each cycle starts fully ducked and
 *                    rises back with the shape's curve. The end of every
 *                    cycle always fades back down to -1, so the next cycle
 *                    starts where the last one ended: the value never jumps
 *                    from rest to full duck. The fade is 4 ms with SLEW 0
 *                    and 20 ms with SLEW 127 (SLEW is the SPH word; the
 *                    knob reads SLEW on these waves, as on RND, and they
 *                    always start at phase 0). It is counted in blocks of
 *                    the LFO's own speed, so it lasts the same time at
 *                    every tempo, and is at most half a cycle.
 *   11..14 US1..US4  user shapes: 32 points each (user_shapes.h, generated
 *                    from user-shapes.json by tools/user_shapes.py), linear
 *                    between points and from the last point back to the
 *                    first, so a cycle joins the next without a step.
 */
#include "user_shapes.h"
typedef unsigned int u32;typedef int s32;typedef signed char s8;

#define LFO3_WAVE_FIRST 7u
#define LFO3_WAVE_DUCKS 4u
#define LFO3_WAVE_USERS 4u
/* Blocks of 32 frames at 48 kHz (1500 blocks a second): 6 is 4 ms, 30 is 20 ms. */
#define TAIL_BLOCKS 6u
#define TAIL_BLOCKS_MAX 30u
/* The renderer's phase increment is in its own units (one cycle is
 * 0x5265c000); the wave phase is that times 0x636ba875 / 2^29, about
 * 3.111 = 28/9, rounded up below. */
static u32 tail_factor(u32 slew)
{
    u32 blocks=TAIL_BLOCKS+(slew>127u?127u:slew)*(TAIL_BLOCKS_MAX-TAIL_BLOCKS)/127u;
    return (blocks*28u+8u)/9u;
}
#define DUCK (-0x7fffffff)

_Static_assert(sizeof(lfo3_user_shapes)==LFO3_WAVE_USERS*32,"LFO3 user shapes: 4 x 32 points");

/* Duck rise, u = 0..65535 of the rise. Returns 0..65536 (0 ducked, 65536 rest). */
static u32 rise(u32 wave,u32 u)
{
    u32 v=65535u-u;
    switch(wave){
    case 0:case 1:return 65536u-((v*v)>>16);        /* DK1, DK2: fast first, eases into rest */
    case 2:return (u*u)>>16;                          /* DK3: slow first, a long pump */
    default:return u;                                 /* DK4: a straight ramp */
    }
}
/* Fraction of the cycle that rises (Q16) and the fully ducked hold before it. */
static const u32 rise_length[LFO3_WAVE_DUCKS]={16384u,32768u,55705u,65536u};
static const u32 hold_length[LFO3_WAVE_DUCKS]={0u,1311u,0u,0u};

static s32 duck(u32 wave,u32 p,s32 increment,u32 slew)
{
    u32 step=increment<0?(u32)-increment:(u32)increment,tail,u,r,h,level,fade,factor=tail_factor(slew);
    if(increment<0)p=~p;                    /* backwards: the shape still runs forwards in time */
    /* The end fade: at least one block of the LFO's own movement, at most
     * half a cycle. The phase at the end of the cycle is 2^32 - 1. */
    tail=step>0x80000000u/factor?0x80000000u:step*factor;
    if(tail<0x10000u)tail=0x10000u;
    u=p>>16;h=hold_length[wave];r=rise_length[wave];
    if(u<h)level=0;
    else if(u-h>=r)level=65536u;
    else level=rise(wave,(u32)(((u-h)<<16)/r));
    if(~p<tail){                            /* within the fade: rest -> duck */
        fade=~p/(tail>>16);                 /* tail >= 0x10000 */
        if(fade<level)level=fade;
    }
    /* level 65536 is rest (0), 0 is the full duck. */
    return level>=65536u?0:DUCK+(s32)(level*32767u);
}

static s32 user(u32 shape,u32 p)
{
    const s8 *t=lfo3_user_shapes[shape];
    u32 i=p>>27,frac=(p>>19)&255u;
    s32 a=t[i],b=t[(i+1)&31u];
    return (a*256+(b-a)*(s32)frac)<<16;
}

/* word5: the engine's SPH/SLEW word, 0..0x7f00 (SLEW on DK1..DK4). */
s32 lfo3_shape(u32 p,u32 wave,s32 increment,s32 word5)
{
    wave-=LFO3_WAVE_FIRST;
    if(wave<LFO3_WAVE_DUCKS)return duck(wave,p,increment,word5<0?0u:(u32)word5>>8);
    wave-=LFO3_WAVE_DUCKS;
    if(wave<LFO3_WAVE_USERS)return user(wave,p);
    return 0;
}

/* The renderer's tables (render.s). Waves 0..5 and RND's values are the
 * stock entries; 7..14 are shapes.c's. Values: at half a cycle (HALF mode),
 * at the end going forwards and at the start going backwards (ONE mode). */
extern void lfo3_wave_entry(void);
/* initialized .data: module blobs get no BSS clear (shadow.c) */
#define DATA __attribute__((section(".data")))
u32 lfo3_wave_table[15] DATA={0},lfo3_wave_half[15] DATA={0},lfo3_wave_end[15] DATA={0},lfo3_wave_start[15] DATA={0};
void lfo3_shapes_init(void)
{
    u32 i;
    for(i=0;i<7;i++){
        lfo3_wave_table[i]=((const u32 *)0x40245b58u)[i];lfo3_wave_half[i]=((const u32 *)0x40245b04u)[i];
        lfo3_wave_end[i]=((const u32 *)0x40245b20u)[i];lfo3_wave_start[i]=((const u32 *)0x40245b3cu)[i];
    }
    for(i=7;i<15;i++){
        lfo3_wave_table[i]=(u32)lfo3_wave_entry;
        lfo3_wave_half[i]=(u32)lfo3_shape(0x80000000u,i,1,0);
        lfo3_wave_end[i]=(u32)lfo3_shape(0xffffffffu,i,1,0);
        lfo3_wave_start[i]=(u32)lfo3_shape(0,i,-1,0);
    }
    /* A DK cycle ends fully ducked both ways (the last step of its fade). */
    for(i=7;i<11;i++)lfo3_wave_end[i]=lfo3_wave_start[i]=(u32)DUCK;
}

/* Names for the WAVE value (query 17): the stock waves, then the new ones. */
static const char names[15][4]={"TRI","SIN","SQR","SAW","EXP","RMP","RND",
    "DK1","DK2","DK3","DK4","US1","US2","US3","US4"};
const char *lfo3_wave_name(u32 raw){return raw<=0xe00u && !(raw&255u)?names[raw>>8]:0;}

/* The WAVE preview of the new waves: the stock preview's box (20,6)-(72,24)
 * is cleared and the cycle is drawn in it, a column per pixel. */
#define FILL ((void (*)(void *,int,int,int,int,u32))0x400f7fb6u)
void lfo3_shape_preview(void *canvas,u32 wave)
{
    int x,y,last=-1,top,bottom;
    FILL(canvas,20,6,72,24,0);
    for(x=0;x<=52;x++){
        /* An increment that makes the fade two pixels wide, so it shows. */
        s32 v=lfo3_shape((u32)x*(0xffffffffu/52u),wave,0x84a000,0);
        y=15-(int)(v>>28);                  /* -8..7 -> 23..8 */
        if(y<7)y=7;
        if(y>23)y=23;
        top=y;bottom=y;
        if(last>=0){if(last<top)top=last;if(last>bottom)bottom=last;}
        FILL(canvas,20+x,top,20+x,bottom,0xffffffffu);
        last=y;
    }
}
