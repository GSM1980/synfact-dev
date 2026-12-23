/* SPDX-License-Identifier: GPL-2.0-or-later
 * chain-fast-st's SY SWARM and SY CHORD renders against the native ones, in
 * analog-emu's cfbench: test_st_chain_fast_cfbench.py. */
#define RENDERS ((volatile u32 *)renders)
static unsigned int renders[12]={0,0,0,0,0,0x40007b38u,0,0,0,0,0x400096e8u,0};
#include "../mods/chain-fast-st/voices.c"
#define VOICE ((u32 *)0x80000000u)
#define WORDS (0x708u/4)
typedef void update_fn(u32 pitch,u32 *voice,const unsigned short *row);
static u32 seed;
static u32 rng(void){seed=seed*1664525u+1013904223u;return seed>>7^seed<<11;}
static s32 some(void)                              /* full scale, small, the ends, 0 */
{u32 r=rng()&15;return r==0?0:r==1?(s32)0x80000000u:r==2?0x7fffffff:(s32)(rng()<<9^rng())>>(rng()&15);}
static void put_macsr(u32 v){__asm__ volatile("move.l %0,%%macsr"::"d"(v));}
static u32 read_macsr(void){u32 v;__asm__ volatile("move.l %%macsr,%0":"=d"(v));return v;}
static u32 accumulators(void)
{u32 a,b,c,d;__asm__ volatile("movclr.l %%acc0,%0\n\tmovclr.l %%acc1,%1\n\tmovclr.l %%acc2,%2\n\tmovclr.l %%acc3,%3":"=d"(a),"=d"(b),"=d"(c),"=d"(d)::"cc");return a|b|c|d;}
static void words(volatile u32 *to,const volatile u32 *from,u32 n){while(n--)*to++=*from++;}
static u32 seen[16],before[WORDS],after[WORDS],out[2][32],row[72],parts[128],loud[2];
u32 visited(u32 i){return seen[i];}
/* Compared samples that are neither 0 nor an end: 0 the output, 1 CHORD's operators. */
u32 heard(u32 i){return loud[i];}
/* The largest modulation the machine's own words asked for. */
static u32 deepest;u32 depth(void){return deepest;}
static u32 inside(u32 x){return x && x!=0x7fffffffu && x!=0x80000000u;}
/* As the OS makes a voice (40003ee0): the operators' buffers among the rest. */
static void fresh_voice(void){u32 i;for(i=0;i<WORDS;i++)VOICE[i]=0;((void (*)(u32 *))0x40003ee0u)(VOICE);}
/* Every buffer of the voices, 80008c60..80009ea8, holds something else before a
 * render: neither may take what is left in them for its own. The first operator
 * reads its own if it is modulated, which only a voice left by another machine
 * is: the same rubbish for both then. */
static void soil(void)
{
    volatile u32 *p=(u32 *)0x80008c60u;u32 was=seed;
    if(VOICE[G1]|VOICE[G2]|VOICE[G1_TO]|VOICE[G2_TO])seed=1;
    for(;p<(u32 *)0x80009ea8u;p++)*p=rng();
    if(seed!=was)seed=was*69069u+1u;
}
/* Blocks in a row from the machine's own update, with the row's words, the
 * notes and the trigs changing now and then and, on wild blocks, the operators'
 * words replaced. Both renders start from the same voice. */
u32 check_voice(u32 swarm,u32 runs,u32 start)
{
    render_fn *native=(render_fn *)(swarm?SWARM_NATIVE:CHORD_NATIVE);
    update_fn *update=(update_fn *)(swarm?0x400092ecu:0x40007770u);
    unsigned short *params=(unsigned short *)row;
    u32 r,k,i,j,bad=0,pitch=60u<<16;
    seed=start;put_macsr(0xa0);accumulators();chain_voices_install();
    bad+=renders[SWARM_SLOT]!=(u32)cv_swarm_render || renders[CHORD_SLOT]!=(u32)cv_chord_render;
    /* the wave tables, which the OS fills in at boot */
    for(i=0;i<0x5600/4;i++)((u32 *)0x8000a888u)[i]=(u32)((s32)(rng()<<9^rng())>>(rng()&3));
    /* the waves of the higher notes: SWARM's 513 words each from 80004f74, CHORD's first at 80004b70 */
    for(i=0;i<(0x80007f8cu-0x80004b70u)/4;i++)((u32 *)0x80004b70u)[i]=(u32)((s32)(rng()<<9^rng())>>(rng()&3));
    for(r=0;r<runs;r++){
        fresh_voice();
        for(i=0;i<71;i++)params[i]=(unsigned short)(rng()&0x7fff);
        if(swarm){                                 /* the noise's two words, and the sines anywhere in their turn */
            VOICE[0x570/4]=rng();VOICE[0x574/4]=rng()|1u;
            for(i=0;i<3;i++)if(rng()&3){VOICE[0x644/4+4*i]=(u32)((s32)rng()>>1);VOICE[0x648/4+4*i]=VOICE[0x644/4+4*i]-(rng()&0xfffffu)+0x80000u;}
        }
        for(k=0;k<24;k++){
            u32 wild=(rng()&3)==0,trig=k==0 || !(rng()&7);
            VOICE[13]=0;VOICE[14]=trig;
            if(!(rng()&3))for(j=rng()&7;j;j--)params[rng()%71u]=(unsigned short)((rng()&3)?rng()&0x7fff:0);
            if(!(rng()&7))pitch=rng()&0x7fffffu;
            update(pitch,VOICE,params);
            if(swarm)for(i=OP;i<=4*OP;i+=3*OP)for(j=0;j<2;j++){s32 g=(s32)VOICE[i+G1_TO+j];if(g<0)g=-g;if((u32)g>deepest)deepest=(u32)g;}
            if(wild)for(i=0;i<7;i++){
                u32 *o=VOICE+i*OP;
                if(rng()&1)o[INC]=rng()&0x1ffffffu;
                if(rng()&1)o[PHASE]=rng()&(swarm?0x1ffffffu:0xffffffu);
                if(rng()&1)o[ENV]=(u32)some();
                if(rng()&1)o[ENV_TO]=(rng()&1)?(u32)some():o[ENV];
                if(!swarm){
                    if(rng()&1)o[INDEX_WAS]=o[INDEX]+(rng()&3)-1u;
                    if(rng()&1)o[W1]=rng()>>1;
                    if(rng()&1)o[W2]=rng()>>1;
                    if(rng()&1)o[MIX]=(rng()&1)?0:(rng()>>1)%0x7f000001u;
                    if(!(rng()&3)){u32 w=o[WAVE_WAS];o[WAVE_WAS]=o[WAVE2];o[WAVE2]=w?w:o[WAVE];}
                }
            }
            if(wild && swarm){
                for(i=0;i<3;i++)if(!(rng()&3)){VOICE[0x644/4+4*i]=(u32)some();VOICE[0x648/4+4*i]=(u32)some();}   /* saturating */
                u32 up=(rng()&1)?(u32)some():0,down=(rng()&1)?(u32)some():0-up,noise=(rng()&1)?(u32)some():0,still=rng()&1;
                if(rng()%5u==0){up=down=noise=0;still=1;}
                for(i=1;i<7;i++){u32 *o=VOICE+i*OP;o[G1]=i<4?up:down;o[G2]=noise;if(still){o[G1_TO]=o[G1];o[G2_TO]=noise;}}
                if(!(rng()&7))VOICE[(rng()%7u)*OP+G1+(rng()&1)]^=1u<<(rng()&31);
            }
            if(swarm){
                seen[0]++;if(!swarm_ready(VOICE))seen[1]++;
                else if(VOICE[OP+G1]!=VOICE[OP+G1_TO] || VOICE[OP+G2]!=VOICE[OP+G2_TO])seen[2]++;
                else if(!(VOICE[OP+G1]|VOICE[4*OP+G1]|VOICE[OP+G2]))seen[3]++;
                else if(!VOICE[OP+G2])seen[4]++;else seen[5]++;
            }else for(i=0;i<4;i++){
                u32 *o=VOICE+i*OP;struct chord p;u32 a=o[W1],b=o[W2];
                seen[8]++;seen[o[INDEX_WAS]+1u==o[INDEX]?9:o[INDEX_WAS]-1u==o[INDEX]?10:o[WAVE]!=o[WAVE_WAS]?11:12]++;
                chord_waves(o,&p);o[W1]=a;o[W2]=b;
                seen[(p.step[0]|p.step[1])?13:p.w[1]?14:15]++;
            }
            for(i=0;i<7;i++)if(!VOICE[i*OP+ENV] && !VOICE[i*OP+ENV_TO])seen[swarm?6:7]++;
            /* the voice's gain, which the envelope has at 0 here: open, or as it falls */
            VOICE[976/4]=(rng()&3)?0x80000000u:(u32)some();VOICE[980/4]=(rng()&3)?0x80000000u:(u32)some();
            words(before,VOICE,WORDS);
            soil();
            native((s32 *)out[0],VOICE);bad+=accumulators()!=0;
            words(after,VOICE,WORDS);
            if(!swarm)for(i=0;i<4;i++)words(parts+32*i,(u32 *)VOICE[i*OP+OUT],32);
            words(VOICE,before,WORDS);soil();
            ((render_fn *)renders[swarm?SWARM_SLOT:CHORD_SLOT])((s32 *)out[1],VOICE);bad+=accumulators()!=0;
            for(i=0;i<32;i++){bad+=out[0][i]!=out[1][i];loud[0]+=inside(out[0][i]);}
            if(!swarm)for(i=0;i<128;i++){bad+=((u32 *)VOICE[(i>>5)*OP+OUT])[i&31]!=parts[i];loud[1]+=inside(parts[i]);}
            for(i=0;i<WORDS;i++)bad+=VOICE[i]!=after[i];
            bad+=(read_macsr()&0xf0u)!=0xa0u;
        }
    }
    return bad;
}
/* Instruction counts of a held note. which: 0 nothing, 1 native, 2 this module. */
void prepare_voice(u32 swarm,u32 value)
{
    unsigned short *params=(unsigned short *)row;u32 i;
    put_macsr(0xa0);chain_voices_install();seed=5;
    fresh_voice();
    for(i=0;i<71;i++)params[i]=(unsigned short)value;
    VOICE[14]=1;
    for(i=0;i<3;i++){((update_fn *)(swarm?0x400092ecu:0x40007770u))(60u<<16,VOICE,params);((render_fn *)(swarm?SWARM_NATIVE:CHORD_NATIVE))((s32 *)out[0],VOICE);VOICE[14]=0;}
}
void bench_voice(u32 swarm,u32 which)
{if(which)(which==1?(render_fn *)(swarm?SWARM_NATIVE:CHORD_NATIVE):(render_fn *)renders[swarm?SWARM_SLOT:CHORD_SLOT])((s32 *)out[0],VOICE);}
