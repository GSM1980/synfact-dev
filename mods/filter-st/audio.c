/* SPDX-License-Identifier: GPL-2.0-or-later
 * The digital track filters, AUDIO side. The core's chain directory calls
 * filter_multimode where the stock chain ran its multimode filter: TYPE 0..7
 * goes on to the previous entry (the stock's, or the stereo engine's), the
 * types of filter.h run here, one track (one block of 32 frames) per call.
 *
 * The types and most algorithms are Digital Alchemy DSP's FILTER-PLUS,
 * DigiFilter and Filter-FX (GPL 2.0 or later), written again for this chain:
 * the cutoff is the stock filter's own word (envelope and modulation included,
 * 31 bits), RESO its row word, and every kernel costs no more than the stock
 * filter. COMB, VOWL, FOLD, CRSH, PHAS and FLNG follow other published designs,
 * named at each; NOTICE has the credits. */
#include <syntakt/chain.h>
#include "dsp.h"
#include "filter.h"
#include "tables.h"

#ifndef CHAIN_DIRECTORY
#define CHAIN_DIRECTORY ((u32 *)0x40040f30u)
#define CHAIN_MAGIC 0x454c5301u
#define RESET_PENDING ((volatile u8 *)0x80008550u)     /* per track; base-width reads it too */
#define NATIVE_SNAP ((volatile u8 *)0x80008558u)
#define NATIVE_ENV ((volatile s32 *)0x80008580u)
#define NATIVE_MEMORY ((volatile s32 *)0x80008920u)     /* two words a track */
#define R_BUFFERS 0x8000f400u                          /* the stereo engine's R */
#endif
#define FRAMES 32
#define UNKNOWN ((s32)0x80000000u)                     /* no last output on record */
#define LINE 1024                                      /* COMB, FLANGER: 21 ms */
#define CLEARED 320                                    /* what a new line needs at 0 before its start */

struct voice {
    u8 type,fresh;                                     /* fresh: no last block to ramp from */
    u16 serial;                                        /* blocks run: R follows L, or starts over */
    s32 cutoff,reso;                                   /* the inputs behind target[] */
    s32 last;                                          /* the last output sample */
    s32 target[14];                                    /* coefficients at the last block's end */
    s32 state[16];
    u32 phase;
};
static struct voice voices[16] __attribute__((aligned(16)));
static s32 lines[16][LINE+4];                          /* the first four again at the end */
typedef void multimode(u8 *row,s32 *buf,s32 x,u32 t,u32 trig,s32 word);
static multimode *next;
#pragma weak st_chain_multimode                        /* chain-fast-st: the stock types, lighter */

void filter_svf_band(s32 *,s32 *,const s32 *);
void filter_svf_notch(s32 *,s32 *,const s32 *);
void filter_svf_high_first(s32 *,s32 *,const s32 *);
void filter_svf_high_second(s32 *,s32 *,const s32 *);
void filter_ladder4(s32 *,s32 *,s32 *,u32);
void filter_ladder2(s32 *,s32 *,s32 *,u32);
void filter_comb(s32 *,s32 *,s32 *,const s32 *,const s32 *,u32);
void filter_pair(const s32 *,s32 *,s32 *,const s32 *);
void filter_width1(s32 *,s32 *,const s32 *,const s32 *);
void filter_width2(s32 *,s32 *,const s32 *,const s32 *);

INLINE s32 sat8(s32 y)                                 /* y x 8, saturated */
{
    if(__builtin_expect(y>0x0fffffff,0))y=0x0fffffff;
    else if(__builtin_expect(y<-0x0fffffff,0))y=-0x0fffffff;
    return y<<3;
}
/* A table at a 31-bit position (x) or a Q8 parameter (0..0x7fff), linear. */
INLINE s32 at(const s32 *table,s32 x)
{const s32 *p=table+(x>>24);return p[0]+mul(p[1]-p[0],(x&0xffffff)<<7);}
/* 1 / d for d in Q26, 1 <= d < 32: Q31. A division and one Newton step. */
INLINE s32 inverse(s32 d)
{
    s32 r=(s32)((0x80000000u/((u32)d>>10))<<16);
    if(r<0)r=0x7fffffff;                               /* d = 1 */
    return r+(mul(r,0x04000000-mul(r,d))<<5);
}
/* n coefficients from the last block's end, and their steps per 8 frames. */
INLINE void ramp(const struct voice *v,s32 *last,s32 *c,const s32 *to,u32 n)
{
    u32 i;
    for(i=0;i<n;i++){s32 b=to[i],a=v->fresh?b:last[i];c[i]=a;c[n+i]=(b>>2)-(a>>2);last[i]=b;}
}
/* The same without a move. */
INLINE void still(const s32 *last,s32 *c,u32 n)
{u32 i;for(i=0;i<n;i++){c[i]=last[i];c[n+i]=0;}}
INLINE int same(struct voice *v,s32 x,s32 reso)
{
    int r=!v->fresh && v->cutoff==x && v->reso==reso;
    v->cutoff=x;v->reso=reso;
    return r;
}
/* 2a2 b1 a2 a3 k/2 of the trapezoidal SVF: g Q27, k Q30. */
INLINE void svf_coef(s32 g,s32 k,s32 *c)
{
    s32 a1,a2;
    a1=inverse(0x04000000+(mul(g,(g>>1)+(k>>4))<<4));  /* 1 + g (g + k) */
    a2=mul(g,a1)<<4;
    c[0]=a2<<1;c[1]=(a1-0x40000000)<<1;c[2]=a2;c[3]=mul(g,a2)<<4;c[4]=k;
}
/* One-pole G = g / (1 + g). */
INLINE s32 pole(s32 g){return mul(g,inverse(0x04000000+(g>>1)))<<4;}

static void svf(struct voice *v,s32 *buf,s32 x,s32 reso,u32 type)
{
    s32 c[20],to[10];u32 i,n=type==FILTER_HP4?10:5;
    if(same(v,x,reso))for(i=0;i<n;i+=5)still(v->target+i,c+2*i,5);
    else{
        s32 g=at(FILTER_G,x);
        svf_coef(g,at(FILTER_K,reso<<16),to);
        if(n==10)svf_coef(g,0x40000000,to+5);
        for(i=0;i<n;i+=5)ramp(v,v->target+i,c+2*i,to+i,5);
    }
    if(n==10){filter_svf_high_first(buf,v->state,c+10);filter_svf_high_second(buf,v->state+2,c);}
    else if(type==FILTER_BP)filter_svf_band(buf,v->state,c);
    else filter_svf_notch(buf,v->state,c);
}
/* 6 dB per octave: v = G (x - s), y = s + v, s = y + v. */
static void one_pole(struct voice *v,s32 *buf,s32 x,u32 high)
{
    s32 s=v->state[0],G,d,k,i;
    if(!v->fresh && v->cutoff==x){G=v->target[0];d=0;}
    else{
        s32 to=pole(at(FILTER_G,x));
        G=v->fresh?to:v->target[0];d=(to>>2)-(G>>2);
        v->target[0]=to;v->cutoff=x;
    }
    for(k=0;k<4;k++){
        G+=d;
        if(high)for(i=0;i<8;i++){
            s32 e=(*buf>>3)-s,t=mul(e,G);
            s+=t+t;*buf++=sat8(e-t);
        }else for(i=0;i<8;i++){
            s32 t=mul((*buf>>3)-s,G),y=s+t;
            s=y+t;*buf++=y<<3;
        }
    }
    v->state[0]=s;
}
/* The OB ladder's 14 coefficients (kernels.s). RESO: DigiFilter's quadratic
 * law, k = 10 r^2 with the drive past 4 compressed towards 4.25. */
static void ladder_coef(s32 x,s32 reso,s32 *c)
{
    s32 G=pole(at(FILTER_G,x)),H=0x7fffffff-G,G2=mul(G,G),G3=mul(G2,G),G4=mul(G2,G2);
    s32 e1=mul(G,H),e2=mul(G2,H),e3=mul(G3,H),k8,r;
    u32 k24;
    s32 q=reso<<16;
    k24=(u32)mul(mul(q,q),170425262);                /* 10 (r / 127)^2, Q24 */
    if(k24>(4u<<24)){
        u32 d12=(k24>>12)-(5u<<11);                    /* k - 2.5, Q12 */
        k24=((17u<<14)-(3u<<25)/d12)<<8;               /* 4.25 - 0.375 / (k - 2.5) */
    }
    k8=(s32)(k24<<4);
    r=inverse(0x04000000+(mul(k8,G4)>>2));             /* 1 + k G^4: k8 G4 is Q31 / 8 = Q28 */
    c[0]=mul(r,e3);c[1]=mul(r,e2);c[2]=mul(r,e1);c[3]=mul(r,H);
    c[4]=mul(r,G4);c[5]=k8;
    c[6]=G<0x40000000?0x7fffffff-(G<<1):-(s32)(((u32)G<<1)-0x7fffffffu);c[7]=e1<<1;c[8]=e2<<1;c[9]=e3<<1;
    c[10]=G;c[11]=G2;c[12]=G3;c[13]=G4;
}
static void ladder(struct voice *v,s32 *buf,s32 x,s32 reso,u32 two)
{
    s32 c[28],to[14],*use;u32 moving=!same(v,x,reso);
    if(moving){
        ladder_coef(x,reso,to);
        ramp(v,v->target,c,to,14);use=c;
    }else use=v->target;
    /* An analogue filter's own noise (-102 dB, a random sign each block), near
     * oscillation only: self-oscillation starts from silence. */
    if(v->target[5]>1057635697){
        v->phase=v->phase*1664525u+1013904223u;
        v->state[0]+=(s32)v->phase<0?-1024:1024;
    }
    if(two)filter_ladder2(buf,v->state,use,moving);else filter_ladder4(buf,v->state,use,moving);
}
/* Four resonators: positions u (Q8), Q and gains. BANK's are Filter-FX's, Q 1.7
 * to 8 from RESO; VOWL's are a tenor's I E A O U, each formant with its own
 * bandwidth and level (Csound's formant table): RESO makes them 4 times as wide
 * (0) to half as wide (127). */
static void bank(struct voice *v,s32 *buf,s32 x,s32 reso,u32 vowel)
{
    s32 dx[FRAMES+1],to[12],c[24];u32 i,b;
    s32 x1=v->state[8],x2=v->state[9];
    for(i=0;i<FRAMES;i++){s32 w=buf[i]>>4;dx[i]=w-x2;x2=x1;x1=w;buf[i]=0;}
    dx[FRAMES]=0;v->state[8]=x1;v->state[9]=x2;
    if(same(v,x,reso)){
        still(v->target,c,6);still(v->target+6,c+12,6);
    }else{
        s32 k=at(FILTER_K,((41<<8)+128+(reso*53>>7))<<16)>>4;      /* Q26 */
        s32 n=x>>29,h=(x&0x1fffffff)<<2,wide=at(VOWEL_W,reso<<16);
        for(b=0;b<4;b++){
            s32 u,g,g2,gk,r,gain,n1,n2;
            if(!vowel){u=(s32)(b*2705)+15265+((x>>16)-0x4000)*40/256;gain=0x20000000;}
            else{
                const s32 *e=VOWEL[b][n];              /* position, gain, bandwidth; the next vowel's */
                u=(e[0]+mul(e[3]-e[0],h))>>16;gain=e[1]+mul(e[4]-e[1],h);
                k=mul(e[2]+mul(e[5]-e[2],h),wide)<<3;
            }
            g=at(FILTER_G,u<<16);
            g2=mul(g,g>>1)<<4;gk=mul(g,k)<<4;           /* Q26 */
            r=inverse(0x04000000+g2+gk);
            to[3*b]=mul(mul(gk,r)<<5,gain);             /* g k / (1 + g k + g^2) x gain */
            n1=mul(0x04000000-g2,r)<<5;                 /* half of 2 (1 - g^2) / .. */
            n2=-(mul(0x04000000-gk+g2,r)<<5);
            to[3*b+1]=n1;to[3*b+2]=n2;
        }
        ramp(v,v->target,c,to,6);ramp(v,v->target+6,c+12,to+6,6);
    }
    filter_pair(dx,buf,v->state,c);filter_pair(dx,buf,v->state+4,c+12);
    for(i=0;i<FRAMES;i++){                             /* twice Filter-FX's level */
        s32 y=buf[i];
        if(__builtin_expect(y>0x03ffffff,0))y=0x03ffffff;
        else if(__builtin_expect(y<-0x03ffffff,0))y=-0x03ffffff;
        buf[i]=y<<5;
    }
}
/* A delay line's value between two words: 4-point Hermite, as stmlib's
 * ReadHermite (Emilie Gillet, MIT), from a table of 256 phases. l: four words,
 * the oldest first; at: Q16, from the second to the third. */
#ifdef __mcoldfire__
INLINE s32 hermite(const s32 *l,u32 at)
{
    s32 r;const s32 *c=filter_hermite[(at&0xffff)>>8];
    __asm__("movem.l (%2),%%d0-%%d3\n\tmove.l (%1)+,%0\n\t"
            "mac.l %0,%%d0,(%1)+,%0,%%acc0\n\tmac.l %0,%%d1,(%1)+,%0,%%acc0\n\t"
            "mac.l %0,%%d2,(%1)+,%0,%%acc0\n\tmac.l %0,%%d3,%%acc0\n\tmovclr.l %%acc0,%0"
            :"=&r"(r),"+a"(c):"a"(l):"d0","d1","d2","d3","cc","memory");
    return r;
}
#else
INLINE s32 hermite(const s32 *l,u32 at)
{
    const s32 *c=filter_hermite[(at&0xffff)>>8];long long a=0;u32 i;
    for(i=0;i<4;i++)a+=((long long)c[i]*l[i])>>23;
    return sat48(a>>8);
}
#endif
/* A string after Mutable Instruments' Rings (string.cc, Emilie Gillet, MIT):
 * the delay is the period of the cutoff frequency (47 Hz up), read with
 * Hermite interpolation; a symmetric three-tap filter of one sample's delay
 * loses treble each time round and keeps the note in tune; RESO is the decay
 * TIME, 40 ms to 3.9 s at every pitch. The feedback is bent softly, as Surge
 * and Vital do, and the input lowered as it grows, so the level stays. All
 * glide. At RESO 0 there is no feedback.
 * target: delay Q16, the two gains, the input's level; state: the last two
 * reads, the input's DC, samples written, target[] computed. */
static void comb(struct voice *v,s32 *line,s32 *buf,s32 x,s32 reso)
{
    s32 to[4],c[4],dc[4],i,k,level,dc_in=v->state[2],written=v->state[3],near;u32 p=v->phase;
    if(same(v,x,reso))for(i=0;i<4;i++)to[i]=v->state[4+i];
    else{
        s32 u=mul(x,1391292315),z=(s32)((u32)u+(u32)mul(reso<<16,763911986)),g,b;
        if(z<0)z=0x7fffffff;                           /* the top corner of both knobs */
        g=at(COMB_G,z);to[3]=at(COMB_S,z);
        to[0]=(s32)((3145728000u/((u32)at(FILTER_HZ,x)>>8))<<8);
        if(to[0]<(4<<16) || to[0]<0)to[0]=4<<16;
        if(to[0]>((LINE-2)<<16))to[0]=(LINE-2)<<16;
        if(reso<0x1000){g=mul(g,reso<<19);to[3]=0x7fffffff-mul(0x7fffffff-to[3],reso<<19);}
        b=at(COMB_G,u+(11<<24));                       /* the treble's share: 0.12 s at 24 kHz */
        to[1]=mul(g,0x40000000+(b>>1));to[2]=mul(g,0x20000000-(b>>2));
        for(i=0;i<4;i++)v->state[4+i]=to[i];
    }
    for(i=0;i<4;i++){
        c[i]=v->fresh?to[i]:v->target[i];
        dc[i]=(to[i]>>2)-(c[i]>>2);v->target[i]=to[i];
    }
    dc[0]/=FRAMES;v->target[0]=c[0]+dc[0]*FRAMES;      /* the delay: a quarter each block */
    near=(c[0]<v->target[0]?c[0]:v->target[0])>>16;
    level=c[3];
    for(k=0;k<4;k++){
        level+=dc[3];
        for(i=0;i<8;i++){s32 in=(*buf>>3)-dc_in;dc_in+=in>>8;*buf++=mul(in,level);}
    }
    buf-=FRAMES;
    if(near>written+FRAMES+3){                         /* nothing has come round yet */
        for(i=0;i<FRAMES;i++){s32 y=buf[i];line[p+i]=y;buf[i]=y<<3;}
        if(!p)for(i=0;i<4;i++)line[LINE+i]=line[i];
    }else{
        c[0]=(s32)((p-1)<<16)-c[0];dc[0]=0x10000-dc[0];/* the oldest word it reads, and its step */
        filter_comb(buf,line,v->state,c,dc,p);
    }
    v->phase=(p+FRAMES)&(LINE-1);v->state[2]=dc_in;
    v->state[3]=written<LINE?written+FRAMES:written;
}
/* A triangle folder: the drive is 1 (FREQ 0) to 8, the bias 0 to 1 (RESO). The
 * bias's own output is taken off, so silence stays silent, and 1 / (1 + bias)
 * keeps the peaks at full scale.
 * Its corners would alias. The first-order antiderivative method (Parker,
 * Zavalishin and Le Bivic, DAFx-16; Esqueda et al. for folders, Applied Sciences
 * 7, 1328) gives the mean between two samples. Only its difference from the
 * straight line is used, half on each sample: between corners it is 0, so the
 * treble stays whole. ONE is 1.0, Q27; w = u + 1, the triangle's period 4. */
#define ONE (1<<27)
static void fold(struct voice *v,s32 *buf,s32 x,s32 reso)
{
    s32 c[6],to[3],i,w0=v->state[0],t0=v->state[1],e0=v->state[2];
    to[0]=(4096+mul(x,28896))<<15;to[1]=reso<<12;to[2]=inverse(0x04000000+(reso<<11));
    for(i=0;i<3;i++){c[i]=v->fresh?to[i]:v->target[i];c[3+i]=(to[i]-c[i])>>5;v->target[i]=to[i];}
    if(v->fresh){w0=c[1]+ONE;t0=c[1];}
    for(i=0;i<FRAMES;i++){
        s32 w,t,e=0,s,s0=w0>>28,y;
        c[0]+=c[3];c[1]+=c[4];c[2]+=c[5];
        w=mul(buf[i],c[0])+c[1]+ONE;s=w>>28;           /* s: which slope, even ones rise */
        t=(w&(2*ONE-1))-ONE;if(s&1)t=-t;
        if(s!=s0){
            s32 k=s>s0?s:s0;
            if(s-s0==1 || s0-s==1){                    /* a corner between two samples: a b / (a + b) */
                s32 a=w0-(k<<28),b=w-(k<<28),d;
                if(a<0)a=-a;
                if(b<0)b=-b;
                d=(a+b)>>13;
                if(d>0){e=mul(b,(s32)((u32)(a<<2)/(u32)d)<<16);if(e>ONE/2)e=ONE/2;}
                if(!(k&1))e=-e;
            }else{                                     /* several: the difference of t^2 / 2, Q30 */
                s32 f=mul(t<<3,t<<3)>>1,f0=mul(t0<<3,t0<<3)>>1;
                if(s&1)f=0x40000000-f;
                if(s0&1)f0=0x40000000-f0;
                e=((f-f0)/((w>>14)-(w0>>14))<<10)-((t+t0)>>1);
            }
        }
        y=t0+((e+e0)>>1);w0=w;t0=t;e0=e;               /* one sample late */
        y=mul((y<<2)-(c[1]<<2),c[2]);                  /* -1..1 in 2^29 */
        if(__builtin_expect(y>0x1fffffff,0))y=0x1fffffff;
        else if(__builtin_expect(y<-0x1fffffff,0))y=-0x1fffffff;
        buf[i]=y<<2;
    }
    v->state[0]=w0;v->state[1]=t0;v->state[2]=e0;
}
/* Sample and hold at 1500 Hz (FREQ 0) to 48 kHz, 16 to 2 bits (RESO). The
 * samples are taken at the exact time, between two of the input's, and each
 * step is band-limited (polyBLEP), as in Plaits' sample_rate_reducer.h (Emilie
 * Gillet, MIT). FREQ 127 passes every sample. One sample late. */
static void crush(struct voice *v,s32 *buf,s32 x,s32 reso)
{
    u32 p=v->phase,step=(u32)at(CRUSH_RATE,x),i,shift=15+(reso>>11),each,whole=x>=0x7f000000;
    s32 held=v->state[0],after=v->state[1],last=v->state[2],mask=(s32)(~0u<<shift),half=(s32)((1u<<shift)>>1);
    if(whole)step=0x80000000u;
    each=0xffffffffu/(step>>15);                       /* 2^47 / step */
    for(i=0;i<FRAMES;i++){
        s32 in=buf[i],y=after;                         /* y, held, after: 1/4 */
        after=0;p+=step;
        if((s32)p<0){
            s32 s=in,t=0,u;
            p&=0x7fffffffu;
            if(!whole){
                u32 q=(p>>14)*(each>>2);               /* how long ago, 0..1 samples */
                t=q>0x7fffffffu?0x7fffffff:(s32)q;
                s=in-mul2((in>>1)-(last>>1),t);
            }
            s=((s>0x7fffffff-half?0x7fffffff:s+half)&mask)>>2;
            if(!whole){
                u=0x7fffffff-t;
                y+=mul(s-held,mul(t,t)>>1);after=-mul(s-held,mul(u,u)>>1);
            }
            held=s;
        }
        after+=held;last=in;
        buf[i]=sat8(y>>1);
    }
    v->phase=p;v->state[0]=held;v->state[1]=after;v->state[2]=last;
}
/* sin(pi p / 2^31), Q31: the parabola y = 4 p (1 - |p|) and its correction
 * y (0.775 + 0.225 |y|), 0.1 % of harmonics and no table. */
INLINE s32 sine(s32 p)
{
    s32 a=p<0?~p:p,h;
    h=mul(p,0x7fffffff-a)<<1;                          /* y / 2 */
    a=h<0?-h:h;
    return mul2(h,1664299800+mul(a,966367641));
}
/* The input times a sine at the cutoff frequency (up to 8 kHz): RESO goes
 * from dry to ring modulation. */
static void ring(struct voice *v,s32 *buf,s32 x,s32 reso)
{
    s32 hz=at(FILTER_HZ,x),i,wet=v->target[0],dw,to=reso<<16;u32 p=v->phase,step;
    if(hz>(8000<<16))hz=8000<<16;
    step=(u32)hz+(u32)mul(hz,784566813);               /* 2^16 / 48000 */
    if(v->fresh)wet=to;
    dw=(to-wet)>>5;v->target[0]=to;
    for(i=0;i<FRAMES;i++){
        s32 s;
        p+=step;wet+=dw;s=sine((s32)p);
        buf[i]=mul(buf[i],(0x7fffffff-wet)+mul(s,wet));
    }
    v->phase=p;
}
/* Six first-order all-passes, y = x1 + a (y1 - x), three notches. A sine moves
 * them along a logarithmic scale, 150 Hz to 6 kHz, as Surge's phaser does: FREQ is
 * its rate, RESO its depth and the feedback (up to 0.6). Half in, half out, the
 * feedback in both, which keeps the notches whole. */
static void phaser(struct voice *v,s32 *buf,s32 x,s32 reso)
{
    s32 *z=v->state,z0=z[0],z1=z[1],z2=z[2],z3=z[3],z4=z[4],z5=z[5],z6=z[6];
    s32 a=v->target[0],da,k,i,g=mul(reso<<16,1288490189);u32 p=v->phase,step=(u32)at(LFO_RATE,x);
    for(k=0;k<4;k++){
        s32 to;
        p+=step;to=at(PHASE_A,0x40000000+(mul(sine((s32)p),reso<<16)>>1));
        if(v->fresh){a=to;v->fresh=0;}
        da=(to>>3)-(a>>3);
        for(i=0;i<8;i++){
            s32 in=(*buf>>3)+mul(z6,g),y=in,w;
            a+=da;
            w=z0+mul(a,z1-y);z0=y;
            y=z1+mul(a,z2-w);z1=w;
            w=z2+mul(a,z3-y);z2=y;
            y=z3+mul(a,z4-w);z3=w;
            w=z4+mul(a,z5-y);z4=y;
            y=z5+mul(a,z6-w);z5=w;z6=y;
            *buf++=sat8((in+y)>>1);
        }
    }
    z[0]=z0;z[1]=z1;z[2]=z2;z[3]=z3;z[4]=z4;z[5]=z5;z[6]=z6;
    v->phase=p;v->target[0]=a;
}
/* A delay of 128 +- 127 samples moved by a sine, with regeneration: FREQ is
 * the rate, RESO depth and regeneration (up to 0.8), read as COMB's. Half dry, half wet. */
static void flanger(struct voice *v,s32 *line,s32 *buf,s32 x,s32 reso)
{
    s32 d=v->target[0],g=v->target[1],dd,dg,k,i;u32 w=v->state[0],p=v->phase,step=(u32)at(LFO_RATE,x);
    s32 tg=mul(reso<<16,1717986918);
    if(v->fresh)g=tg;
    dg=(tg-g)>>5;
    for(k=0;k<4;k++){
        s32 to;
        p+=step;to=(128<<16)+(mul(sine((s32)p),reso<<16)>>8);
        if(v->fresh){d=to;v->fresh=0;}
        dd=(to-d)/8;
        for(i=0;i<8;i++){
            u32 q;s32 in=*buf>>3,s,y;
            d+=dd;g+=dg;
            q=((w-1)<<16)-(u32)(d<(2<<16)?2<<16:d);        /* the oldest of the four words */
            s=hermite(line+((q>>16)&(LINE-1)),q);
            y=in+mul(s,g);
            if(__builtin_expect(y>0x0fffffff,0))y=0x0fffffff;
            else if(__builtin_expect(y<-0x0fffffff,0))y=-0x0fffffff;
            line[w]=y;if(w<4)line[w+LINE]=y;
            w=(w+1)&(LINE-1);
            *buf++=sat8((in+s)>>1);
        }
    }
    v->state[0]=w;v->phase=p;v->target[0]=d;v->target[1]=g;
}

/* The end of a line about to start at 0. FLANGER reads 258 words back at most.
 * COMB reads nothing until its delay has gone by, and then at most a block, the
 * delay's glide (a quarter) and the four words before the start: under 320. */
static void clear(s32 *line)
{
#ifdef __mcoldfire__
    s32 *from=line+LINE-CLEARED,*end=line+LINE;
    __asm__ volatile("clr.l %%d0\n\tclr.l %%d1\n\tclr.l %%d2\n\tclr.l %%d3\n"
                     "1:\tmovem.l %%d0-%%d3,(%0)\n\tmovem.l %%d0-%%d3,16(%0)\n\t"
                     "movem.l %%d0-%%d3,32(%0)\n\tmovem.l %%d0-%%d3,48(%0)\n\t"
                     "lea 64(%0),%0\n\tcmpa.l %1,%0\n\tbne.s 1b\n\tmovem.l %%d0-%%d3,(%0)"
                     :"+a"(from):"a"(end):"d0","d1","d2","d3","cc","memory");
#else
    u32 i;for(i=LINE-CLEARED;i<LINE+4;i++)line[i]=0;
#endif
}
/* One track. t 0..7; the R voices of stereo tracks follow the L ones. */
static void run(u8 *row,s32 *buf,s32 x,u32 t,s32 word,u32 type)
{
    struct voice *v=voices+t;s32 reso,first,i,in=buf[0];
    s32 *line=lines[t];u32 changed=v->type!=type;
    v->serial++;
    if(t>=8 && v->serial!=v[-8].serial){v->serial=v[-8].serial;v->last=UNKNOWN;changed=1;}
    x=x<0?0:x;
    reso=((u32)row[4]<<8|row[5])&0x7fff;
    if(changed || (RESET_PENDING[t&7] && word)){
        for(i=0;i<16;i++)v->state[i]=0;
        v->phase=0;v->fresh=1;v->type=(u8)type;
        if(type==FILTER_COMB || type==FILTER_FLANGER)clear(line);
    }
    switch(type){
    case FILTER_LP1:one_pole(v,buf,x,0);break;
    case FILTER_HP1:one_pole(v,buf,x,1);break;
    case FILTER_OB4:ladder(v,buf,x,reso,0);break;
    case FILTER_OB2:ladder(v,buf,x,reso,1);break;
    case FILTER_COMB:comb(v,line,buf,x,reso);break;
    case FILTER_VOWEL:bank(v,buf,x,reso,1);break;
    case FILTER_BANK:bank(v,buf,x,reso,0);break;
    case FILTER_FOLD:fold(v,buf,x,reso);break;
    case FILTER_CRUSH:crush(v,buf,x,reso);break;
    case FILTER_RING:ring(v,buf,x,reso);break;
    case FILTER_PHASER:phaser(v,buf,x,reso);break;
    case FILTER_FLANGER:flanger(v,line,buf,x,reso);break;
    default:svf(v,buf,x,reso,type);
    }
    v->fresh=0;
    first=buf[0];
    if(changed){                                       /* no step at a change of type */
        s32 off=((v->last==UNKNOWN?in:v->last)>>5)-(first>>5),n;
        for(i=0,n=off*(FRAMES-1);i<FRAMES;i++,n-=off){
            s32 y=(buf[i]>>1)+(n>>1);
            buf[i]=y>0x3fffffff?0x7fffffff:y<-0x3fffffff?-0x7fffffff:y<<1;
        }
    }
    v->last=buf[FRAMES-1];
}
/* ---- BASE/WDTH's Q -------------------------------------------------------
 * The stock base-width (two one-pole filters) has already run. Two band-pass
 * filters at its two cutoffs are added to what it left: at Q 0 nothing is, and
 * the slopes stay. A cutoff at its open end has no peak (WIDTH_LOW, _HIGH), so
 * a track with one side open runs one filter, and none with both. */
#define WIDTH_OPEN 0x7f00                              /* the stock's own clamp of BASE + WDTH */
#define WIDTH_LOW 0x1000                               /* BASE fades its peak in, to 15 Hz */
#define WIDTH_HIGH 0x0f00                              /* the top cutoff fades it out, from 13 kHz */
struct width {
    u8 active,q;                                       /* bits 0, 1: the filters running */
    u16 base,width,serial;                             /* serial: blocks run, as voice */
    s32 target[8];
    s32 state[4];
};
static struct width widths[16] __attribute__((aligned(16)));
/* Two filters close together add up: each gives up its share. (k^2 + p) /
 * (2 k^2 + p), p = the cutoffs' log distance squared; Q15. */
static u32 width_share(s32 k,u32 distance)
{
    u32 q=(u32)mul(k,k)>>7,p=(distance*distance>>8)*324u,n; /* Q22; 0.1406 per 1/256th step */
    q+=1;n=(u32)__builtin_clz(2*q+p);
    return ((q+p)<<n)/(((2*q+p)<<n)>>15);
}
static u32 width_coef(u32 base,u32 width,u32 q,s32 *to)
{
    u32 top=base+width,low,high,on=0,i;s32 k;
    if(top>WIDTH_OPEN)top=WIDTH_OPEN;
    low=base<WIDTH_LOW?base:WIDTH_LOW;                 /* Q12 */
    high=WIDTH_OPEN-top<WIDTH_HIGH?(WIDTH_OPEN-top)*17>>4:WIDTH_LOW;
    k=at(FILTER_K,(s32)(((16u<<8)+q*192u)<<16));
    low*=q;high*=q;                                    /* Q19 */
    if(low && high){
        u32 share=width_share(k,top-base);
        low=low*(share>>3)>>12;high=high*(share>>3)>>12;
    }
    for(i=0;i<2;i++){
        u32 gain=i?high:low;s32 *c=to+4*i,g,a1,a2;
        c[3]=0;
        if(!gain)continue;
        on|=1u<<i;
        /* The one-poles' law, 5 Hz exp(0.0703 u), on the table's 0.0656. */
        {u32 u=i?top:base;u+=u*37>>9;g=at(FILTER_G,(s32)((u>0x7fff?0x7fffu:u)<<16));}
        if(g>0x07ffffff)g=0x07ffffff;                  /* 12 kHz: the word below holds less than 1 */
        a1=inverse(0x04000000+(mul(g,(g>>1)+(k>>4))<<4));a2=mul(g,a1)<<4;
        c[0]=(a1-0x40000000)<<1;c[1]=a2<<1;c[2]=g<<4;
        c[3]=mul(k,(s32)(gain<<12))<<3;                /* the peak is 1 + 8 q: 8 q k / 2 */
    }
    return on;
}
/* row, one track's 32 samples, voice 0..15; clear: AENR's reset */
static void width_q(const u8 *row,s32 *buf,u32 voice,u32 clear)
{
    struct width *w=widths+voice;
    u32 base=*(const u16 *)(row+0x14),width=*(const u16 *)(row+0x16),q=row[1]&127u,run,i;
    s32 c[8],d[8];
    w->serial++;
    if(voice>=8 && w->serial!=w[-8].serial){w->serial=w[-8].serial;w->active=0;w->q=0xff;}
    if(clear)for(i=0;i<4;i++)w->state[i]=0;
    if(w->q==q && w->base==base && w->width==width){
        run=w->active;if(!run)return;
        for(i=0;i<8;i++){c[i]=w->target[i];d[i]=0;}
    }else{
        s32 to[8];u32 on=width_coef(base&0x7fff,width&0x7fff,q,to);
        run=on|w->active;
        for(i=0;i<8;i+=4){
            u32 bit=i?2:1,j,was=w->active&bit;
            if(!(run&bit))continue;
            for(j=0;j<4;j++){                          /* a new filter fades in, a stopped one out */
                s32 a=was?w->target[i+j]:j==3?0:to[i+j],b=!(on&bit) && j<3?a:to[i+j];
                c[i+j]=a;d[i+j]=(b>>2)-(a>>2);w->target[i+j]=b;
            }
            if(!was)w->state[i>>1]=w->state[(i>>1)+1]=0;
        }
        w->active=(u8)on;w->q=(u8)q;w->base=(u16)base;w->width=(u16)width;
    }
    if(run==3)filter_width2(buf,w->state,c,d);
    else if(run)filter_width1(buf,w->state+(run&2),c+2*(run&2),d+2*(run&2));
}
#ifdef __mcoldfire__
#define EMAC_ON(was) __asm__ volatile("move.l %%macsr,%0\n\tmove.l %1,%%macsr":"=&d"(was):"d"(FILTER_MACSR))
#define EMAC_OFF(was) __asm__ volatile("move.l %0,%%macsr"::"d"(was))
#else
#define EMAC_ON(was) ((was)=0)
#define EMAC_OFF(was) ((void)(was))
#endif
/* The chain's per-track multimode entry, with the native routine's arguments.
 * The stereo engine also calls it with R's buffer, after the same track's L,
 * and with no buffer when it runs a stock type itself; then it asks for the Q
 * of L and of R with FILTER_ONLY_Q. */
void filter_multimode(u8 *row,s32 *buf,s32 x,u32 t,u32 trig,s32 word)
{
    u32 type=row[0],macsr,voice;
    if(buf && (row[1] | widths[voice=(t&7)+((u32)buf>=R_BUFFERS?8:0)].active)){
        EMAC_ON(macsr);
        width_q(row,buf,voice,RESET_PENDING[t&7] && word);
        EMAC_OFF(macsr);
    }
    if(t&FILTER_ONLY_Q)return;
    if(!buf || type<FILTER_FIRST || type>FILTER_LAST){
        struct voice *v=voices+t;
        if(v->type){                                   /* back to a stock type: start it clean */
            v->type=0;v[8].type=0;NATIVE_SNAP[t]=1;NATIVE_ENV[t]=0;
            NATIVE_MEMORY[2*t]=0;NATIVE_MEMORY[2*t+1]=0;
        }
        if(!buf){v->last=v[8].last=UNKNOWN;return;}
        next(row,buf,x,t,trig,word);
        v->last=buf[FRAMES-1];
        return;
    }
    EMAC_ON(macsr);
    run(row,buf,x,t+((u32)buf>=R_BUFFERS?8:0),word,type);
    EMAC_OFF(macsr);
    RESET_PENDING[t]=0;
    if(trig&(1u<<t)){NATIVE_SNAP[t]=0;RESET_PENDING[t]=1;}
}
/* Called once by the core at boot, after it has checked the bank. */
void filter_audio_init(void)
{
    if(CHAIN_DIRECTORY[0]!=CHAIN_MAGIC || CHAIN_DIRECTORY[2]<2)return;
    next=(multimode *)CHAIN_DIRECTORY[3];
    if((u32)next==0x400019d6u && st_chain_multimode)next=(multimode *)st_chain_multimode;
    CHAIN_DIRECTORY[3]=(u32)filter_multimode;
}
