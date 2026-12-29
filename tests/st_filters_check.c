/* SPDX-License-Identifier: GPL-2.0-or-later
 * filter-st's AUDIO side for analog-emu's cfbench: test_st_filters_cfbench.py. */
#include "../mods/filter-st/audio.c"
#define ROWS ((u8 *)0x80003c40u)
s32 out[16384],hi[16384],lo[16384];
static s32 block[FRAMES];
static u32 rng=1,osc;
static void put_macsr(u32 v){__asm__ volatile("move.l %0,%%macsr"::"d"(v));}
static u32 read_macsr(void){u32 v;__asm__ volatile("move.l %%macsr,%0":"=d"(v));return v;}
void clean(void)
{
    u32 i;u8 *p=(u8 *)voices;
    for(i=0;i<sizeof voices;i++)p[i]=0;
    for(i=0,p=(u8 *)widths;i<sizeof widths;i++)p[i]=0;
    for(i=0;i<142;i++)ROWS[i]=0;
    for(i=0x80008540u;i<0x80008a60u;i+=4)*(volatile u32 *)i=0;
    next=(multimode *)0x400019d6u;put_macsr(0x20);
}
static void set(u32 type,u32 reso)
{u8 *row=ROWS+0x52;row[0]=(u8)type;row[4]=(u8)(reso>>8);row[5]=(u8)reso;*(volatile u32 *)0x80008560u=type&7;}
/* 0 an impulse, 1 noise, else a saw of that phase step, or a sine (bit 31) */
static void source(u32 kind,s32 amp,u32 k)
{
    u32 i;
    for(i=0;i<FRAMES;i++)block[i]=0;
    if(kind==0){if(k==0)block[0]=amp;}
    else for(i=0;i<FRAMES;i++){
        if(kind==1){rng=rng*1664525u+1013904223u;block[i]=((s32)rng>>16)*(amp>>15);}
        else if(kind>>31){osc+=kind&0x7fffffff;block[i]=mul(sine((s32)osc),amp);}
        else{osc+=kind;block[i]=mul((s32)osc,amp);}
    }
}
/* `blocks` of output after eight of silence, x going to x1 and back when x1 is not -1. */
u32 play(u32 type,u32 x,u32 reso,u32 blocks,u32 kind,s32 amp,u32 x1)
{
    u32 k,i,n=0;
    clean();osc=0;rng=1;set(type,reso);
    for(k=0;k<blocks+8;k++){
        s32 y=(s32)x;
        if(k>=8 && x1!=0xffffffffu){u32 j=k-8;y=(s32)x+((s32)(x1>>8)-(s32)(x>>8))*(s32)(j&255);if(j&256)y=(s32)(x1-(u32)(y-(s32)x));}
        source(k<8?0:kind,k<8?0:amp,k-8);
        filter_multimode(ROWS+0x52,block,y,0,0,0);
        if(k>=8)for(i=0;i<FRAMES;i++)out[n++]=block[i];
    }
    for(i=0;i<n;i++){hi[i]=out[i];lo[i]=out[i]<<16;}
    return n;
}
void prepare(u32 type,u32 reso){clean();set(type,reso);}
void one(u32 x){u32 i;for(i=0;i<FRAMES;i++)block[i]=0x01000000*(s32)(i-16);filter_multimode(ROWS+0x52,block,(s32)x,0,0,0);}
/* ---- BASE/WDTH's Q: the native base-width, then the entry with `next` a stub ---- */
static u32 passed;
static void pass(u8 *r,s32 *b,s32 x,u32 t,u32 g,s32 w){(void)r;(void)b;(void)x;(void)t;(void)g;(void)w;passed++;}
static s32 eight[8*FRAMES];
static void width_set(u32 base,u32 width,u32 q)
{u8 *row=ROWS+0x52;row[1]=(u8)q;*(u16 *)(row+0x14)=(u16)base;*(u16 *)(row+0x16)=(u16)width;}
#define BASE_WIDTH ((void (*)(void *,void *,u32))0x40002320u)
/* As play(), of base-width and its Q; q moves to q1 and back when q1 is not -1. */
u32 width_play(u32 base,u32 width,u32 q,u32 blocks,u32 kind,s32 amp,u32 q1)
{
    u32 k,i,n=0;
    clean();osc=0;rng=1;next=pass;set(0,0);
    for(k=0;k<blocks+8;k++){
        u32 v=q;
        if(k>=8 && q1!=0xffffffffu){u32 j=k-8;v=j&32?q+(q1-q)*(32-(j&31))/32:q+(q1-q)*(j&31)/32;}
        width_set(base,width,v);
        source(k<8?0:kind,k<8?0:amp,k-8);
        for(i=0;i<FRAMES;i++)eight[i]=block[i];
        put_macsr(0x20);BASE_WIDTH(eight,ROWS,0);
        filter_multimode(ROWS+0x52,eight,0,0,0,0);
        if(k>=8)for(i=0;i<FRAMES;i++)out[n++]=eight[i];
    }
    for(i=0;i<n;i++){hi[i]=out[i];lo[i]=out[i]<<16;}
    return n;
}
void width_prepare(u32 base,u32 width,u32 q){clean();next=pass;set(0,0);width_set(base,width,q);}
void width_one(u32 add)
{u32 i;*(u16 *)(ROWS+0x66)+=(u16)add;for(i=0;i<FRAMES;i++)block[i]=0x01000000*(s32)(i-16);filter_multimode(ROWS+0x52,block,0,0,0,0);}
/* A stock type through the entry is the native routine: state, output, MACSR.
 * Returns differing words. */
u32 stock_same(u32 blocks)
{
    static s32 a[FRAMES],b[FRAMES];static u32 sa[330],sb[330];
    u32 k,i,bad=0,*state=(u32 *)0x80008540u;
    clean();for(i=0;i<330;i++)sa[i]=sb[i]=0;
    for(k=0;k<blocks;k++){
        u32 x,word;
        rng=rng*1664525u+1013904223u;x=rng>>1;word=(rng>>5&7)==0;
        if(!(k&7))set(rng>>13&7,rng>>16&0x7fff);
        for(i=0;i<FRAMES;i++){rng=rng*1664525u+1013904223u;a[i]=b[i]=(s32)rng>>3;}
        for(i=0;i<330;i++)state[i]=sa[i];
        put_macsr(0x20);next(ROWS+0x52,a,(s32)x,0,k&1,(s32)word);
        for(i=0;i<330;i++){sa[i]=state[i];state[i]=sb[i];}
        put_macsr(0x20);filter_multimode(ROWS+0x52,b,(s32)x,0,k&1,(s32)word);
        for(i=0;i<330;i++)sb[i]=state[i];
        for(i=0;i<FRAMES;i++)bad+=a[i]!=b[i];
        for(i=0;i<330;i++)bad+=sa[i]!=sb[i];
    }
    return bad;
}
/* Every type to every other on a steady saw: the largest step between two
 * samples at a change, over 2^16, and the caller's MACSR kept. */
u32 changes(void)
{
    u32 from,to,k,i,worst=0;s32 last;
    clean();osc=0;
    for(from=0;from<=FILTER_LAST;from++)for(to=FILTER_FIRST;to<=FILTER_LAST;to++){
        for(k=0;k<8;k++){
            set(k<4?from:to,0x2000);source(2000000,0x10000000,1);put_macsr(0x20);
            last=block[0];filter_multimode(ROWS+0x52,block,0x60000000,0,0,0);
            if(read_macsr()&0xf0u && (read_macsr()&0xf0u)!=0x20u)return 0xffffffffu;
            if(k==4){s32 d=(block[0]>>1)-(out[0]>>1);if(d<0)d=-d;if((u32)d>>15>worst)worst=(u32)d>>15;}
            out[0]=block[FRAMES-1];
        }
    }
    (void)last;(void)i;return worst;
}
/* The initializer on this image's own chain directory: 1 chained, and only once. */
u32 installs(void)
{
    u32 was=CHAIN_DIRECTORY[3],ok;
    next=0;filter_audio_init();
    ok=(u32)next==was && was==0x400019d6u && CHAIN_DIRECTORY[3]==(u32)filter_multimode;
    CHAIN_DIRECTORY[3]=was;CHAIN_DIRECTORY[0]^=1;next=0;filter_audio_init();
    ok&=!next && CHAIN_DIRECTORY[3]==was;
    CHAIN_DIRECTORY[0]^=1;
    return ok;
}
