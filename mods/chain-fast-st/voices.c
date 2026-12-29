/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY SWARM's and SY CHORD's renders (OS 1.42 AUDIO 400096e8 and 40007b38) with
 * the same samples and less work. Both play operators: an interpolated wave
 * times an envelope that ramps over the block.
 *
 * SWARM has seven. Six of them are phase modulated by one of three sines and by
 * a noise, the same for all, and each native loop multiplies both again and
 * reads the noise again. Here what each sine and the noise add to a phase is
 * worked out once for the two operators that use it, in the sine's own loop,
 * and the operators add up in the output as they are made. The native keeps
 * seven buffers and adds them at the end.
 *
 * CHORD has four, each between two waves. The native loop also ramps two
 * products of the modulated kind and throws their sum away, keeps its weights
 * in memory, and reads the second wave when its weight is 0.
 *
 * An operator whose envelope stays at 0 only moves its phase. A voice whose
 * words are not as the machine's own update leaves them (the block after a
 * change of machine) goes to the native routine, which puts them in order.
 * What is not kept: the operators' buffers (8000945c..80009ea8), which every
 * machine that uses them fills before it reads them.
 * tests/test_st_chain_fast_cfbench.py compares both with the native. */
#include <syntakt/audio-hot.h>
typedef unsigned int u32;typedef int s32;
#ifndef RENDERS
#define RENDERS ((volatile u32 *)0x40040ec0u)      /* the core's table of renders */
#endif
typedef void render_fn(s32 *out,u32 *v);
#define SWARM_NATIVE 0x400096e8u
#define CHORD_NATIVE 0x40007b38u
#define SWARM_SLOT 10u
#define CHORD_SLOT 5u
/* The operator's words, from the voice, 80h apart */
enum {PHASE=0x6c/4,INC=0x78/4,ENV_TO=0x7c/4,ENV=0x80/4,G1_TO=0x8c/4,G2_TO=0x90/4,G1=0x94/4,G2=0x98/4,
      IN1=0x9c/4,IN2=0xa0/4,MIX=0xa4/4,W2=0xa8/4,W1=0xac/4,WAVE=0xb0/4,WAVE2=0xb4/4,WAVE_WAS=0xb8/4,WAVE2_WAS=0xbc/4,
      INDEX=0xc0/4,INDEX_WAS=0xc4/4,OUT=0xc8/4,OP=0x80/4};
#define BUFFER(k) (0x8000945cu+0x124u*(k))         /* operators 0..6 */
#define SINE(k) (0x80009c58u+0x94u*(k))
#define NOISE 0x80009e14u
u32 cv_swarm_op(s32 *out,const s32 *wave,u32 phase,u32 inc,s32 env,s32 step,const s32 *mod);
void cv_swarm_mod(s32 *sine,const s32 *noise,s32 *up,s32 *down,const s32 *g);
void cv_swarm_sine(s32 *sine);
struct chord {const s32 *wave[2];s32 w[2],step[2];};
u32 cv_chord_op(s32 *out,u32 phase,u32 inc,s32 env,s32 step,const struct chord *p);

/* The voice is as the machine's update and the last block's end leave it, and
 * its modulation cannot saturate: the native adds the phase (below 2000000h)
 * and both products before it cuts them, here the products are cut on their own. */
#define FAR(g) ((u32)(g)+0x3c000000u>0x78000000u)
static __inline__ int swarm_ready(const u32 *v)
{
    const u32 *a=v+OP,*b=v+4*OP;u32 k,bad;
    bad=v[G1]|v[G2]|v[G1_TO]|v[G2_TO];
    for(k=0;k<3;k++,a+=OP,b+=OP){
        bad|=(a[IN1]^SINE(k))|(b[IN1]^SINE(k))|(a[IN2]^NOISE)|(b[IN2]^NOISE);
        bad|=(a[G1]^v[OP+G1])|(a[G1_TO]^v[OP+G1_TO])|(b[G1]^v[4*OP+G1])|(b[G1_TO]^v[4*OP+G1_TO]);
        bad|=(a[G2]^v[OP+G2])|(a[G2_TO]^v[OP+G2_TO])|(b[G2]^v[OP+G2])|(b[G2_TO]^v[OP+G2_TO]);
    }
    a=v+OP;b=v+4*OP;
    return !bad && !(FAR(a[G1])|FAR(a[G1_TO])|FAR(b[G1])|FAR(b[G1_TO])|FAR(a[G2])|FAR(a[G2_TO]));
}
ST_AUDIO_HOT(45,cv_swarm_render)
void cv_swarm_render(s32 *out,u32 *v)
{
    s32 g[6],*n,x,y,env,step;u32 k,moved;u32 *o;
    if(!swarm_ready(v)){((render_fn *)SWARM_NATIVE)(out,v);return;}
    g[0]=(s32)v[OP+G1];g[1]=(s32)v[4*OP+G1];g[2]=(s32)v[OP+G2];
    g[3]=(s32)(v[OP+G1_TO]-v[OP+G1])>>5;g[4]=(s32)(v[4*OP+G1_TO]-v[4*OP+G1])>>5;g[5]=(s32)(v[OP+G2_TO]-v[OP+G2])>>5;
    moved=(u32)(g[0]|g[1]|g[2]|g[3]|g[4]|g[5]);
    n=(s32 *)NOISE;
    x=(s32)v[0x570/4];y=(s32)v[0x574/4];
    for(k=8;k;k--){x+=y;y+=x;*n++=x;x+=y;y+=x;*n++=x;x+=y;y+=x;*n++=x;x+=y;y+=x;*n++=x;}
    v[0x570/4]=(u32)x;v[0x574/4]=(u32)y;
    for(k=0;k<3;k++){
        s32 *sine=(s32 *)v+0x640/4+4*k;
        if(moved)cv_swarm_mod(sine,(s32 *)NOISE,(s32 *)BUFFER(1+k),(s32 *)BUFFER(4+k),g);
        else cv_swarm_sine(sine);
    }
    for(k=0;k<32;k+=4){out[k]=0;out[k+1]=0;out[k+2]=0;out[k+3]=0;}
    for(k=0,o=v;k<7;k++,o+=OP){
        env=(s32)o[ENV];step=(s32)(o[ENV_TO]-o[ENV])>>5;
        if(env|step)o[PHASE]=cv_swarm_op(out,(const s32 *)o[WAVE],o[PHASE],o[INC],env,step,
                                         k && moved?(const s32 *)BUFFER(k):0)&0x1ffffffu;
        else o[PHASE]=(o[PHASE]+32u*o[INC])&0x1ffffffu;
        o[ENV]=o[ENV_TO];o[G1]=o[G1_TO];o[G2]=o[G2_TO];
    }
    ((void (*)(u32 *))0x40003d42u)(v);
    ((render_fn *)0x400045a0u)(out,v);
}
/* An operator's two waves and weights, as the native chooses them: a wave
 * index that moved by one fades between the shared wave's weight and the ones
 * at its sides; any other change of wave fades the old pair out in one block. */
static __inline__ void chord_waves(u32 *o,struct chord *p)
{
    s32 mix=(s32)o[MIX],a=(s32)o[W1],b=(s32)o[W2],a1,b1;
    u32 was=o[INDEX_WAS],now=o[INDEX];
    if(was+1u==now){                                   /* one up */
        s32 to=0x7f000000-mix;
        p->wave[0]=(const s32 *)o[WAVE];p->wave[1]=(const s32 *)o[WAVE_WAS];
        p->w[0]=a;p->w[1]=b;p->step[0]=(to-a)>>5;p->step[1]=-b>>5;o[W2]=(u32)to;o[W1]=0;
        return;
    }
    if(was-1u==now){                                   /* one down */
        p->wave[0]=(const s32 *)o[WAVE_WAS+1];p->wave[1]=(const s32 *)o[WAVE2];
        p->w[0]=a;p->w[1]=b;p->step[0]=-a>>5;p->step[1]=(mix-b)>>5;o[W2]=0;o[W1]=(u32)mix;
        return;
    }
    if(o[WAVE]!=o[WAVE_WAS]){
        p->wave[0]=(const s32 *)o[WAVE_WAS];p->wave[1]=(const s32 *)o[WAVE2_WAS];
        p->w[0]=b;p->w[1]=a;p->step[0]=-b>>5;p->step[1]=-a>>5;o[W1]=o[W2]=0;
        return;
    }
    a1=0x7f000000-mix;b1=mix;
    p->wave[0]=(const s32 *)o[WAVE];p->wave[1]=(const s32 *)o[WAVE2];
    p->w[0]=b;p->w[1]=a;p->step[0]=(a1-b)>>5;p->step[1]=(b1-a)>>5;o[W2]=(u32)a1;o[W1]=(u32)b1;
}
static __inline__ s32 sub_sat(s32 a,s32 b)
{__asm__("sub.l %1,%0\n\tsats.l %0":"+d"(a):"g"(b):"cc");return a;}
/* The render up to its operators; cv_chord_render (voices.s) goes on into the
 * native's rest: the mix, the overdrive, the filters and the gain. */
ST_AUDIO_HOT(45,cv_chord_operators)
void cv_chord_operators(u32 *v)
{
    struct chord p;u32 k;u32 *o;s32 env,step,*out;
    ((void (*)(u32 *,u32))0x40003c0eu)(v,4);
    for(k=4,o=v;k;k--,o+=OP){
        env=(s32)o[ENV];step=sub_sat((s32)o[ENV_TO],env)>>5;out=(s32 *)o[OUT];
        chord_waves(o,&p);
        if(env|step)o[PHASE]=cv_chord_op(out,o[PHASE],o[INC],env,step,&p)&0xffffffu;
        else{
            u32 i;for(i=0;i<8;i++){*out++=0;*out++=0;*out++=0;*out++=0;}
            o[PHASE]=(o[PHASE]+32u*o[INC])&0xffffffu;
        }
        o[ENV]=o[ENV_TO];o[WAVE_WAS]=o[WAVE];o[WAVE2_WAS]=o[WAVE2];
    }
}
void cv_chord_render(s32 *out,u32 *v);
void chain_voices_install(void)
{
    if(RENDERS[SWARM_SLOT]==SWARM_NATIVE)RENDERS[SWARM_SLOT]=(u32)cv_swarm_render;
    if(RENDERS[CHORD_SLOT]==CHORD_NATIVE)RENDERS[CHORD_SLOT]=(u32)cv_chord_render;
}
