/* SPDX-License-Identifier: GPL-2.0-or-later
 * The stereo engine with filter-st in the chain (test_st_filters_cfbench.py):
 * stereo tracks against two mono runs of the same chain, one per channel. */
#include "../mods/samplers-st/stereo/audio.c"
extern void filter_audio_init(void);
#pragma weak chain_fast_init
extern void chain_fast_init(void);     /* chain-fast-st, in the second image: the same words */
static u32 still;                      /* blocks of a stock type that its short path ran */
#define TRIG_AT 0x80008180u
#define WORD(t) (*(short *)(ROWS+142*(t)+0x82))
#define BLOCKS 72
#define BACK 40                                /* from here: a stock type, one of the module's, the first again */
static u32 seed=1;
static u32 rng(void){seed=seed*1664525u+1013904223u;return seed>>8;}
static s32 left[256],right[256];
static s32 want[2][BLOCKS][256];
static u32 script_x[8];
static void clear_all(void)
{
    u32 i;
    for(i=0x80008380u;i<0x80008a60u;i+=4)*(volatile u32 *)i=0;
    for(i=0x800049e0u;i<0x80004a40u;i+=4)*(volatile u32 *)i=0;
    for(i=0;i<40;i++)ST_STEREO_SIGNAL[i]=0;
    for(i=0;i<8*142;i++)ROWS[i]=0;
    stock=0;resonant=0;primed=0;claimed=0;last=0;
}
/* The block's rows, cutoffs and input, from the seed alone. TYPE changes every
 * few blocks, over the stock types and the module's. */
static void script(u32 k)
{
    u32 t,i;
    seed=k*7919u+17;
    *(volatile u8 *)0x80008180u=k?0:0xff;*(volatile u8 *)0x80008181u=0xff;
    *(volatile u16 *)0x80008182u=0;*(volatile u8 *)0x800081a8u=0;
    for(t=0;t<8;t++){
        u8 *row=ROWS+142*t;
        if(!(k&7) || (k+t)%5==0){row[0x52]=(u8)((k*5+t*3)%23);row[0x56]=(u8)(rng()&0x7f);row[0x57]=0;}
        if(k>=BACK){row[0x52]=(u8)((k>>2)&1?8+(t*2+(k>>3))%15:t);row[0x56]=(u8)(t*15);}
        if((k+2*t)%6==0){                              /* BASE/WDTH and their Q, off now and then */
            row[0x53]=(u8)(rng()&1?rng()&0x7f:0);*(short *)(row+0x66)=(short)(rng()%0x6000);
            *(short *)(row+0x68)=(short)(rng()&1?rng()%0x7f00:0x7f00);
        }
        WORD(t)=!k || (k+t)%3==0?0x100:0;
        for(i=0x6a;i<0x82;i+=2)*(short *)(row+i)=0x7f00;   /* an open AMP */
        script_x[t]=((k>>2)+t)&1?0x30000000u+(t<<24):(rng()<<7);
        if(k>=BACK)script_x[t]=0x30000000u+(t<<24);
    }
    for(i=0;i<256;i++){left[i]=(s32)(rng()<<8)>>2;right[i]=(s32)(rng()<<8)>>3;}
}
static void chain(s32 *buffers,u32 k)
{
    u32 t;
    for(t=0;t<8;t++){
        volatile u32 *mark=(volatile u32 *)0x80008900u;*mark=0x5e5e5e5eu;
        ((void (*)(void *,s32 *,u32,u32,u32,s32))ST_CHAIN_DIRECTORY[3])(ROWS+142*t+0x52,buffers+32*t,script_x[t],t,(k&7)==1?0xffu:0,WORD(t));
        still+=ROWS[142*t+0x52]<STOCK_TYPES && *mark==0x5e5e5e5eu;
    }
}
/* The stock chain around the multimode, on one side's buffers. */
static void pre(s32 *buffers){DRIVE(buffers,ROWS);WIDTH(buffers,ROWS,0);}
static void post(s32 *buffers,u32 k)
{
    u32 t;
    for(t=0;t<8;t++)ENVELOPE(buffers+32*t,(void *)(0x800049e0u+12*t),ROWS+142*t+0x6a,!k,1,t,0);
}
u32 detail[8];
/* mode 1: the fused second part. Returns differing words << 16 | blocks. */
u32 check(u32 mode,u32 mask)
{
    u32 type[8],k,t,i,side,bad=0,macsr=get_macsr(),was=ST_CHAIN_DIRECTORY[3];
    set_macsr(0x20);
    if(was==ST_CHAIN_MULTIMODE_NATIVE){filter_audio_init();if(chain_fast_init)chain_fast_init();}
    if(!st_stereo_claim(0) || st_stereo_next==ST_CHAIN_MULTIMODE_NATIVE)return 0xffff0000u;
    if(mode){fused=FUSED_UNKNOWN;fused_prepare();}else fused=FUSED_OFF;
    if(mode && fused!=FUSED_READY)return 0xfffe0000u;
    for(side=0;side<2;side++){
        clear_all();
        /* let the module leave its types: one block of a stock type */
        for(t=0;t<8;t++)ROWS[142*t+0x52]=7;
        for(i=0;i<256;i++)((s32 *)TRACKS)[i]=0;
        chain(TRACKS,0);clear_all();
        for(k=0;k<BLOCKS;k++){
            script(k);for(i=0;i<256;i++)((s32 *)TRACKS)[i]=side?right[i]:left[i];
            pre(TRACKS);chain(TRACKS,k);
            post(TRACKS,k);
            for(i=0;i<256;i++)want[side][k][i]=((s32 *)TRACKS)[i];
        }
    }
    clear_all();for(t=0;t<8;t++)ROWS[142*t+0x52]=7;
    for(i=0;i<256;i++)((s32 *)TRACKS)[i]=0;
    chain(TRACKS,0);clear_all();
    for(t=0;t<8;t++)type[t]=7;
    for(k=0;k<BLOCKS;k++){
        script(k);claimed=mask;
        for(i=0;i<256;i++){((s32 *)TRACKS)[i]=left[i];ST_STEREO_R(0)[i]=right[i];}
        copy_words(drive_before,DRIVE_STATE,DRIVE_WORDS);primed=1;
        pre(TRACKS);chain(TRACKS,k);
        post(TRACKS,k);claimed=0;last=mask;stock&=mask;
        for(t=0;t<8;t++){
          /* The engine runs the stock types of a stereo track itself: the first
           * block of a new type then fades from its input, not from the last
           * output, which only the mono runs know. */
          u32 from=type[t],to=ROWS[142*t+0x52];type[t]=to;
          if((mask>>t&1) && from<STOCK_TYPES && to>=STOCK_TYPES)continue;
          for(i=0;i<32;i++){
            if(((s32 *)TRACKS)[32*t+i] && (mask>>t&1) && ST_STEREO_R(t)[i])detail[4]++;
            if(((s32 *)TRACKS)[32*t+i]!=want[0][k][32*t+i]){bad++;if(!detail[0]++)detail[1]=k<<16|t<<8|ROWS[142*t+0x52];}
            if((mask>>t&1) && ST_STEREO_R(t)[i]!=want[1][k][32*t+i]){bad++;if(!detail[2]++)detail[3]=k<<16|t<<8|ROWS[142*t+0x52];}
          }
        }
    }
    set_macsr(macsr);
    return bad<<16|BLOCKS;
}
u32 get_detail(u32 i){return detail[i];}
u32 get_still(void){return still;}
/* The mono runs of both sides, to compare the two images. */
u32 get_print(void)
{
    u32 h=0x811c9dc5u,i;const u32 *w=(const u32 *)want;
    for(i=0;i<sizeof want/4;i++)h=(h^w[i])*0x01000193u;
    return h;
}
