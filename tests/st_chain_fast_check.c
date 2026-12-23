/* SPDX-License-Identifier: GPL-2.0-or-later
 * chain-fast-st against the native routines of a core's AUDIO image, in
 * analog-emu's cfbench: test_st_chain_fast_cfbench.py. */
#include "../mods/chain-fast-st/drive.c"
#undef TABLE
#include "../mods/chain-fast-st/drive-site.c"
#include "../mods/chain-fast-st/multimode.c"
#define ROWS ((u8 *)0x80003c40u)
#define TRACKS ((s32 *)0x80003840u)
#define DRIVE_STOCK ((void (*)(s32 *,u8 *))0x4000112cu)
#define MULTI_STOCK ((void (*)(u8 *,s32 *,s32,u32,u32,s32))FROM)
static u32 seed;
static u32 rng(void){seed=seed*1664525u+1013904223u;return seed>>7^seed<<11;}
static s32 sample(void){s32 x=(s32)(rng()<<9^rng());return x>>(rng()&15);}
static void put_macsr(u32 v){__asm__ volatile("move.l %0,%%macsr"::"d"(v));}
static u32 read_macsr(void){u32 v;__asm__ volatile("move.l %%macsr,%0":"=d"(v));return v;}
/* What the accumulators hold, saturated; they must be 0 after a stage. */
static u32 accumulators(void)
{u32 a,b,c,d;__asm__ volatile("movclr.l %%acc0,%0\n\tmovclr.l %%acc1,%1\n\tmovclr.l %%acc2,%2\n\tmovclr.l %%acc3,%3":"=d"(a),"=d"(b),"=d"(c),"=d"(d)::"cc");return a|b|c|d;}
static void words(volatile u32 *to,const volatile u32 *from,u32 n){while(n--)*to++=*from++;}
static u32 seen[16];
u32 visited(u32 i){return seen[i];}
static s32 in[256],out[2][256];
/* The drive: blocks in a row, each from the state the last one left, tracks
 * going on and off. seen[n]: blocks with n tracks on; seen[9]: wet tails. */
u32 check_drive(u32 runs,u32 start)
{
    static u32 before[40],after[40];u32 *live=(u32 *)0x800083b0u;u32 r,k,t,i,bad=0,on;
    seed=start;put_macsr(0x20);accumulators();
    /* the clipped signal's level by drive, which the OS fills in at boot */
    for(i=0;i<128;i++)((s32 *)0x800081b0u)[i]=-(s32)(0x7fffffffu-i*0x00c00000u);
    for(r=0;r<runs;r++){
        u32 share=rng()&3;                             /* none, few, half, all on */
        for(i=0;i<40;i++)before[i]=i<8?0:i<16?0x3fffffffu:i>=32?0x13a57c52u:rng();
        for(t=0;t<8;t++)*(short *)(ROWS+142*t+0x50)=0;
        for(k=0;k<12;k++){
            for(t=0,on=0;t<8;t++){
                short *d=(short *)(ROWS+142*t+0x50);
                if(!(rng()&3))*d=(share==0 || (share<3 && (rng()&3)>=share))?(short)-(s32)(rng()%32769u):
                    (rng()&1)?(short)(1+rng()%2047u):(short)(rng()&0x7fff);
                on+=*d>0 || before[t];seen[9]+=*d<=0 && before[t];
            }
            seen[on]++;
            for(i=0;i<256;i++)in[i]=sample();
            words(live,before,40);words((u32 *)TRACKS,(u32 *)in,256);
            DRIVE_STOCK(TRACKS,ROWS);bad+=accumulators()!=0;
            words(after,live,40);words((u32 *)out[0],(u32 *)TRACKS,256);
            words(live,before,40);words((u32 *)TRACKS,(u32 *)in,256);
            st_chain_drive(TRACKS,ROWS);bad+=accumulators()!=0;
            for(i=0;i<256;i++)bad+=TRACKS[i]!=out[0][i];
            for(i=0;i<40;i++)bad+=live[i]!=after[i];
            bad+=read_macsr()>>5!=1;                   /* the mode; the flags are not kept */
            words(before,after,40);
        }
    }
    return bad;
}
/* The multimode: the same, on every track, with types, cutoff, flags and
 * trigs that change now and then. */
static const u32 spans[7][2]={{0x80008550u,12},{0x80008580u,8},{0x80008720u,8},{0x80008740u,64},{0x80008840u,24},{0x800088e0u,8},{0x80008900u,24}};
#define ALL 148u                                   /* the spans' sum */
/* Words of the state that every call writes before it reads them: the
 * increments (80008720) and the targets 0..5 (80008900). A still track leaves
 * them out; a block of the whole routine must leave the native's. The two
 * runs keep a state each (mine), so what is left out would show if read. */
#define SCRATCH(i) (((i)>=20 && (i)<28) || ((i)>=124 && (i)<130))
static void state(u32 *w,int save)
{u32 i,j;for(i=0;i<7;i++)for(j=0;j<spans[i][1];j++,w++){volatile u32 *p=(volatile u32 *)spans[i][0]+j;if(save)*w=*p;else *p=*w;}}
u32 check_multimode(u32 runs,u32 start)
{
    static u32 before[ALL],after[ALL],now[ALL],mine[ALL];u32 r,k,t,i,bad=0,trig,still;s32 x[8],word;u8 *row;
    seed=start;put_macsr(0x20);accumulators();
    if(!st_chain_ready && !(st_chain_ready=copy_first()))return 0xffff;
    for(r=0;r<runs;r++){
        for(i=0;i<ALL;i++)before[i]=mine[i]=0;
        for(i=0;i<8;i++)held[i].row=0;             /* a state no block of ours left */
        for(t=0;t<8;t++){
            row=ROWS+142*t;x[t]=(s32)(rng()>>1);
            for(i=0;i<142;i+=2)*(short *)(row+i)=(short)((rng()&127)<<8|(rng()&255));
            row[0x52]=(u8)(rng()&7);row[0x56]=(u8)(rng()&127);
        }
        for(k=0;k<24;k++){
            trig=(rng()&3)?0:rng()&rng()&255;
            for(t=0;t<8;t++){
                row=ROWS+142*t;
                if(!(rng()&7))row[0x52]=(rng()&15)?(u8)(rng()&7):(u8)rng();
                if(!(rng()&7))row[0x56]=(u8)(rng()&127);
                if(!(rng()&7))row[0x57]=(u8)rng();             /* RESO's fraction alone */
                if(t&1 ? !(rng()&7) : (k&7)>3)x[t]=(s32)(rng()>>1);
                if(!(rng()&7))x[t]^=(s32)(1u<<(rng()%31));     /* one bit of the cutoff */
                word=(rng()&3)?0:(s32)(short)rng();
                state(before,0);
                for(i=0;i<32;i++)in[i]=sample();
                words((u32 *)out[0],(u32 *)in,32);MULTI_STOCK(row+0x52,out[0],x[t],t,trig,word);
                bad+=accumulators()!=0;bad+=read_macsr()>>4!=2;state(after,1);
                state(mine,0);
                seen[10]+=(TYPE[t]<2 || TYPE[t]==7) && !MIX[3*t+2];
                seen[11]+=TYPE[t]>1 && TYPE[t]<7;seen[12]+=(TYPE[t]<2 || TYPE[t]==7) && MIX[3*t+2];
                still=held[t].x==(u32)x[t] && held[t].row==ROW_KEY(row+0x52,row[0x52]) && !RESET_PENDING[t] && !SNAP[t];
                seen[still?((TYPE[t]<2 || TYPE[t]==7)?(TYPE[t]?8:7):9):15]++;
                words((u32 *)out[1],(u32 *)in,32);st_chain_multimode(row+0x52,out[1],x[t],t,trig,word);
                bad+=accumulators()!=0;bad+=read_macsr()>>4!=2;state(now,1);
                if(!still){u32 any=0;for(i=0;i<8;i++)any|=(u32)STEPS[i];seen[any?13:14]++;}
                for(i=0;i<32;i++)bad+=out[0][i]!=out[1][i];
                for(i=0;i<ALL;i++)bad+=now[i]!=after[i] && !(still && SCRATCH(i));
                words(before,after,ALL);words(mine,now,ALL);
            }
        }
    }
    return bad;
}
/* The notices to the next entry leave everything as it was. */
u32 check_notice(void)
{
    static u32 a[ALL],b[ALL];u32 i,bad=0;s32 q[32];
    st_chain_ready=copy_first();for(i=0;i<32;i++)q[i]=(s32)i;
    state(a,1);st_chain_multimode(ROWS+0x52,0,5,0,1,1);st_chain_multimode(ROWS+0x52,q,5,16,1,1);state(b,1);
    for(i=0;i<ALL;i++)bad+=a[i]!=b[i];
    for(i=0;i<32;i++)bad+=q[i]!=(s32)i;
    return bad;
}
/* The initializer on this image: 1 the drive's call, 2 word 3, 4 the copy.
 * change: 1 another call at the site, 2 other bytes in the routine, 3 a module
 * in word 3 already. */
u32 check_init(u32 change)
{
    if(change==1)*(volatile u32 *)0x40000a48u=0x40001234u;
    if(change==2)*(volatile u16 *)0x40001a00u^=1;
    if(change==3)CHAIN_DIRECTORY[3]=0x42051234u;
    chain_fast_init();
    return (*(volatile u32 *)0x40000a48u==(u32)st_chain_drive)|(CHAIN_DIRECTORY[3]==(u32)st_chain_multimode)<<1|(st_chain_ready!=0)<<2;
}
/* Instruction counts. which: 0 nothing, 1 native, 2 this module. */
void bench_drive(u32 which,u32 on)
{
    u32 t;for(t=0;t<8;t++){*(short *)(ROWS+142*t+0x50)=on>>t&1?0x3000:0;((u32 *)0x800083b0u)[t]=0;((u32 *)0x800083d0u)[t]=OPEN;}
    put_macsr(0x20);if(which)(which==1?DRIVE_STOCK:st_chain_drive)(TRACKS,ROWS);
}
void prepare(u32 type){u32 i;st_chain_ready=copy_first();for(i=0;i<142;i++)ROWS[i]=0x40;ROWS[0x52]=(u8)type;TYPE[0]=type;put_macsr(0x20);}
void bench_multimode(u32 which,u32 x)
{if(which)(which==1?MULTI_STOCK:st_chain_multimode)(ROWS+0x52,in,(s32)x,0,0,0);}
