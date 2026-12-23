/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN's granular engine (engine.h). Portable integer C.
 *
 * Each block: the grain clock decides which grains start on which frame
 * (schedule), SCAN moves on, then every grain adds its frames. A grain reads
 * the sample at its own Q16 step (the pitch) from where it started, through
 * its window (raised-cosine ramps, FADE and SHAP) and its pan; the window is
 * evaluated at the block's ends and ramped linearly in between.
 */
#include <syntakt/audio-hot.h>
#include "engine.h"
/* A profile build (audio.c, GR_PROFILE in grain-test.h) times the block's
 * parts; in every other build GR_PROF is nothing. */
#if __has_include("grain-test.h")
#include "grain-test.h"
#endif
#if defined(GR_PROFILE) && GR_PROFILE
void grain_prof_mark(grain_u32 part);
#define GR_PROF(part) grain_prof_mark(part)
#else
#define GR_PROF(part) ((void)0)
#endif
typedef grain_u32 u32;
typedef grain_s32 s32;
typedef grain_s16 s16;

/* 2^(i/64), i = 0..64, Q30. */
static const u32 grain_exp2_table[65]={
    0x40000000u,0x40b268fau,0x4166c34cu,0x421d1462u,0x42d561b4u,0x438fb0cbu,0x444c0740u,0x450a6abbu,
    0x45cae0f2u,0x468d6faeu,0x47521cc6u,0x4818ee22u,0x48e1e9bau,0x49ad1598u,0x4a7a77d4u,0x4b4a169cu,
    0x4c1bf829u,0x4cf022cau,0x4dc69cddu,0x4e9f6cd4u,0x4f7a9930u,0x50582888u,0x51382182u,0x521a8ad7u,
    0x52ff6b55u,0x53e6c9dau,0x54d0ad5au,0x55bd1cdbu,0x56ac1f75u,0x579dbc57u,0x5891fac1u,0x5988e209u,
    0x5a82799au,0x5b7ec8f2u,0x5c7dd7a4u,0x5d7fad59u,0x5e8451d0u,0x5f8bccdbu,0x60962665u,0x61a3666du,
    0x62b39509u,0x63c6ba64u,0x64dcdec3u,0x65f60a7fu,0x6712460bu,0x683199edu,0x69540ec9u,0x6a79ad56u,
    0x6ba27e65u,0x6cce8ae1u,0x6dfddbccu,0x6f307a41u,0x70666f76u,0x719fc4b9u,0x72dc8374u,0x741cb528u,
    0x75606374u,0x76a7980fu,0x77f25cceu,0x7940bb9eu,0x7a92be8bu,0x7be86fbau,0x7d41d96eu,0x7e9f0606u,
    0x80000000u};
/* (1 - cos(pi i/64)) / 2, i = 0..64, Q15: the window's ramp. */
static const short grain_window_table[65]={
    0,20,79,177,315,491,705,958,1247,1573,1935,2331,2761,3224,3719,4244,4799,5381,5990,6624,7281,
    7961,8660,9379,10114,10864,11628,12403,13187,13980,14778,15580,16383,17187,17989,18787,19580,
    20364,21139,21903,22653,23388,24107,24806,25486,26143,26777,27386,27968,28523,29048,29543,
    30006,30436,30832,31194,31520,31809,32062,32276,32452,32590,32688,32747,32767};
/* 1/sqrt(AMNT), Q15: AMNT grains of one sample at full scale stay under
 * 2^31 together (sqrt(8) x 2^29). */
static const unsigned short grain_norm[GR_MAX+1]={0,32767,23170,18919,16384,14654,13377,12385};
/* SYNC divisions in 1/48 beat, sparse to dense: 1 bar, 1/2, 1/2T, 1/4, 1/4T,
 * 1/8, 1/8T, 1/16, 1/16T, 1/32, 1/32T, 1/64. */
const unsigned char grain_div48[GR_DIVISIONS]={192,96,64,48,32,24,16,12,8,6,4,3};

/* 2^(x/4096) in Q16, for x below 15 octaves. */
static u32 exp2_q16(s32 x)
{
    s32 i=x>>12;u32 f=(u32)x&4095u,k=f>>6,r=f&63u;
    u32 m=grain_exp2_table[k]+(((grain_exp2_table[k+1]-grain_exp2_table[k])*r)>>6);
    return i<=14?m>>(14-i):m<<(i-14);
}
ST_AUDIO_HOT(42,grain_step)
grain_u32 grain_step(grain_s32 pitch8)
{
    s32 d=pitch8-60*256;
    if(d>48*256)d=48*256;else if(d< -48*256)d= -48*256;
    return exp2_q16(d*4/3);                     /* Q8 semitones -> Q12 octaves */
}
grain_u32 grain_size(grain_u32 raw)
{
    u32 s;
    if(raw>0x7f00u)raw=0x7f00u;
    /* 10 ms x 200^(raw/0x7f00): log2(200) x 4096 = 31310 */
    s=((exp2_q16((s32)(raw*31310u/0x7f00u))>>4)*GR_SIZE_MIN)>>12;
    return s<GR_SIZE_MIN?GR_SIZE_MIN:s>GR_SIZE_MAX?GR_SIZE_MAX:s;
}
grain_u32 grain_division(grain_u32 dens)
{
    if(dens>0x7f00u)dens=0x7f00u;
    return dens*GR_DIVISIONS/0x7f01u;
}
/* A Q8 word 0..0x7f00 as a fraction 0..65536. */
static u32 frac16(u32 raw){if(raw>0x7f00u)raw=0x7f00u;return (raw<<16)/0x7f00u;}
/* a x f / 65536 for f <= 65536, without overflow. */
static u32 scale16(u32 a,u32 f){return (a>>16)*f+(((a&0xffffu)*f)>>16);}
/* a x q / 32768 for q < 65536. */
static u32 mulq15(u32 a,u32 q){return (a>>15)*q+(((a&0x7fffu)*q)>>15);}
static u32 grain_rand(struct grain_voice *v){v->seed=v->seed*1664525u+1013904223u;return v->seed>>16;}
/* The highest set bit of m (m not 0): ff1 on the ColdFire. */
static __inline__ u32 top(u32 m){return 31u-(u32)__builtin_clz(m);}

void grain_init(struct grain_voice *v,grain_u32 seed)
{
    v->on=0;
    v->pcm=0;v->frames=0;v->seed=seed;v->clock=0;v->scan_idx=0;v->scan_frac=0;
    v->size_raw=0xffffffffu;v->size_len=GR_SIZE_MIN;v->spawned=0;
}
void grain_trig(struct grain_voice *v){v->clock=0;v->scan_idx=0;v->scan_frac=0;}
void grain_stop(struct grain_voice *v){v->on=0;}

/* Grains sounding on frame o of this block, and the earliest frame after o
 * on which one of them ends. */
static u32 sounding(const struct grain_voice *v,u32 o,u32 *end)
{
    u32 m=v->on,n=0,e=0xffffffffu,stop;
    const struct grain_grain *g=v->g;
    for(;m;m>>=1,g++){
        if(!(m&1u) || g->delay>o)continue;
        stop=g->delay+(g->len-g->age);
        if(stop<=o)continue;
        n++;if(stop<e)e=stop;
    }
    *end=e;return n;
}
/* What every grain starting in this block shares, computed once, at the
 * block's first start (the divisions of the Sound's words and the window's
 * reciprocals; a burst of eight grains on one frame paid them eight times). */
struct grain_spawn {
    u32 ready,pos,span,atk,rel,inv_atk,inv_rel,dir,pan;
};
static void prepare(struct grain_spawn *sp,const struct grain_voice *v,const struct grain_in *in,u32 len,u32 spread)
{
    u32 w;
    sp->pos=scale16(v->frames,frac16(in->pos));
    sp->span=scale16(v->frames,frac16(in->sprd));
    w=scale16(len,frac16(in->fade));
    sp->atk=scale16(w,frac16(in->shap));sp->rel=w-sp->atk;
    if(w){if(sp->atk<16u)sp->atk=16u;if(sp->rel<16u)sp->rel=16u;}
    sp->inv_atk=sp->atk?(1u<<28)/sp->atk:0;sp->inv_rel=sp->rel?(1u<<28)/sp->rel:0;
    /* PAN's balance only for grains rendered on both sides: one started
     * while the track stays mono (r null) starts centred. */
    sp->dir=frac16(in->dir);sp->pan=in->pan && spread?frac16(in->pan):0;
    sp->ready=1;
}
/* A grain on frame o: from POS plus SCAN, SPRD's random offset around it,
 * DIR's chance of forward, PAN's random balance. */
static int spawn(struct grain_voice *v,struct grain_spawn *sp,const struct grain_in *in,u32 o,u32 len,u32 norm,u32 spread)
{
    u32 k,frames=v->frames,start;s32 x,pl=32767,pr=32767;struct grain_grain *g;
    k=top(~v->on&(v->on+1u));                /* the lowest free slot */
    if(k>=GR_SLOTS)return 0;
    if(!sp->ready)prepare(sp,v,in,len,spread);
    g=v->g+k;
    start=sp->pos+v->scan_idx;
    while(start>=frames)start-=frames;
    if(sp->span){
        x=(s32)scale16(sp->span,grain_rand(v))-(s32)(sp->span>>1);
        if(x<0){x+=(s32)start;while(x<0)x+=(s32)frames;start=(u32)x;}
        else{start+=(u32)x;while(start>=frames)start-=frames;}
    }
    g->idx=start;g->frac=0;g->len=len;g->age=0;g->delay=(unsigned char)o;
    g->atk=sp->atk;g->rel=sp->rel;g->inv_atk=sp->inv_atk;g->inv_rel=sp->inv_rel;
    g->dir=grain_rand(v)<sp->dir?1:-1;
    if(sp->pan){
        /* -0.5..0.5 x PAN in Q16 is -1..1 x PAN in Q15: the balance */
        x=(s32)scale16(sp->pan,grain_rand(v))-(s32)(sp->pan>>1);
        if(x>32767)x=32767;else if(x< -32767)x= -32767;
        if(x>0)pl=32767-x;else pr=32767+x;
    }
    v->bal[k]=(short)(pr-pl);
    /* Balance x 1/sqrt(AMNT) once, Q15: a block's gain is one product. */
    g->ml=(short)((pl*(s32)norm)>>15);g->mr=(short)((pr*(s32)norm)>>15);g->mm=(short)((32767*(s32)norm)>>15);
    g->wl=g->atk?0:32767;                    /* the window at age 0: the attack's start, or no window */
    v->on|=1u<<k;
    return 1;
}
/* Past keep sounding grains (in slot order), the rest fade out from where
 * they are to 0 over GR_CUT samples: the gain they had becomes their level
 * (balance x 1/sqrt(AMNT) x window), and a release of GR_CUT from full
 * follows, so the block's gain goes on without a step. A grain with GR_CUT or
 * less to play is already ending and counts toward none. Between blocks:
 * every delay is 0, and wl is the window at age. */
static void cut(struct grain_voice *v,u32 keep)
{
    u32 m=v->on,n=0;struct grain_grain *g=v->g;
    for(;m;m>>=1,g++){
        s32 w;
        if(!(m&1u) || g->len-g->age<=GR_CUT)continue;
        if(++n<=keep)continue;
        w=g->wl;
        g->ml=(short)((g->ml*w)>>15);g->mr=(short)((g->mr*w)>>15);g->mm=(short)((g->mm*w)>>15);
        g->wl=32767;g->atk=0;g->len=g->age+GR_CUT;g->rel=GR_CUT;g->inv_rel=(1u<<28)/GR_CUT;
    }
}
/* RAND: an opportunity every SIZE/AMNT, jittered 0.5..1.5, taken with the
 * chance DENS. SYNC: one grain on each division of the tempo from the trig.
 * OSC: the next grain DENS x SIZE after the last (0 all at once, 127 one
 * after another), or as soon as one ends when AMNT are sounding. A grain
 * that does not fit under AMNT is skipped (RAND, SYNC). The intervals are
 * the same for the whole block: computed once. */
static __attribute__((noinline)) void schedule(struct grain_voice *v,const struct grain_in *in,u32 amnt,u32 len,u32 mode,u32 norm,u32 spread)
{
    u32 o,end,interval,tempo,guard=0,dens,base=0;
    struct grain_spawn sp;
    sp.ready=0;v->spawned=0;
    if(v->clock>=(GR_BLOCK<<8)){v->clock-=GR_BLOCK<<8;return;}      /* nothing starts in this block */
    dens=frac16(in->dens);
    if(mode==GR_SYNC){
        tempo=in->tempo?in->tempo:GR_TEMPO_DEFAULT;
        if(tempo<3600u)tempo=3600u;else if(tempo>36000u)tempo=36000u;
        base=(1843200000u/tempo)*grain_div48[grain_division(in->dens)];   /* Q8 samples */
    }else if(mode==GR_OSC)base=scale16(len<<8,dens);
    else base=(len<<8)/amnt;
    while(v->clock<(GR_BLOCK<<8) && guard++<64u){
        /* This block's starts used up: the rest from the next block's first frame. */
        if(v->spawned>=in->spawns){v->clock=GR_BLOCK<<8;break;}
        o=v->clock>>8;
        if(mode==GR_SYNC){
            interval=base;
            if(sounding(v,o,&end)<amnt)v->spawned+=(u32)spawn(v,&sp,in,o,len,norm,spread);
        }else if(mode==GR_OSC){
            if(sounding(v,o,&end)>=amnt){v->clock=end<<8;continue;}
            if(!spawn(v,&sp,in,o,len,norm,spread)){v->clock=GR_BLOCK<<8;break;}
            v->spawned++;
            interval=base;
        }else{
            interval=mulq15(base,16384u+(grain_rand(v)>>1));
            if(grain_rand(v)<dens && sounding(v,o,&end)<amnt)v->spawned+=(u32)spawn(v,&sp,in,o,len,norm,spread);
        }
        v->clock+=interval;
    }
    v->clock=v->clock>=(GR_BLOCK<<8)?v->clock-(GR_BLOCK<<8):0;
}
/* A ramp's value n frames into it, Q15, through its reciprocal (2^28 / its
 * length; n is below the length, so n x inv stays under 2^28). */
static __inline__ s32 ramp(u32 n,u32 inv)
{
    u32 p=(n*inv)>>16,k=p>>6,r=p&63u;
    if(k>=64u)return 32767;
    return grain_window_table[k]+(((grain_window_table[k+1]-grain_window_table[k])*(s32)r)>>6);
}
/* At a = len the window is its limit from the left (the block's end point
 * of a ramp, never a rendered frame): 0 with a release, 1 without (FADE 0). */
static __inline__ __attribute__((always_inline)) s32 window(const struct grain_grain *g,u32 a)
{
    if(a>g->len)return 0;
    if(a<g->atk)return ramp(a,g->inv_atk);
    if(g->len-a<g->rel)return ramp(g->len-a,g->inv_rel);
    return 32767;
}
/* 65536 / n, n = 1..32: a partial block's gain slope without a division. */
static const unsigned short grain_recip[33]={0,65535,32768,21845,16384,13107,10923,9362,8192,7282,6554,5958,
    5461,5041,4681,4369,4096,3855,3641,3449,3277,3121,2979,2849,2731,2621,2521,2427,2341,2260,2185,2114,2048};
static s32 slope(s32 g0,s32 g1,u32 n){return n==GR_BLOCK?(g1-g0)>>5:((g1-g0)*(s32)grain_recip[n])>>16;}

/* One frame's sample, the arithmetic grains.s does word for word:
 *   mono    a + ((b - a) x (f >> 1) >> 15)
 *   stereo  A = L + R, B the next frame's; (A + ((B - A) x (f >> 3) >> 13)) >> 1
 * then each side adds s x gain (16 x 16 bits) and the gain moves by its
 * slope; the cursor adds the step, f + step, its integer part to i. */
static __inline__ s32 sample_mono(const s16 *p,s32 i,u32 j,u32 f)
{s32 a=p[i];return a+((((s32)p[j]-a)*(s32)(f>>1))>>15);}
static __inline__ s32 sample_stereo(const s16 *p,s32 i,u32 j,u32 f)
{s32 a=(s32)p[2*i]+p[2*i+1];return (a+((((s32)p[2*j]+p[2*j+1]-a)*(s32)(f>>3))>>13))>>1;}
static __inline__ __attribute__((always_inline)) void crun(const s16 *p,struct grain_cursor *c,s32 *l,s32 *r,u32 n,
    s32 gl,s32 dgl,s32 gr,s32 dgr,const int stereo,const int both)
{
    s32 i=c->i,s,t;u32 f=c->f;
    for(;n;n--){
        s=stereo?sample_stereo(p,i,(u32)i+1u,f):sample_mono(p,i,(u32)i+1u,f);
        *l++ +=s*gl;gl+=dgl;
        if(both){*r++ +=s*gr;gr+=dgr;}
        t=(s32)f+c->step;i+=t>>16;f=(u32)t&0xffffu;
    }
    c->i=i;c->f=f;
}
/* The four runs: (mono or stereo sample) x (one side or both). On the unit
 * they are grains.s; the host and GRAIN_C_RUNS builds use the C above. */
#if defined(__mcoldfire__) && !defined(GRAIN_C_RUNS)
#define RUN(name) name
#else
#define RUN(name) name##_c
#endif
void grain_run_mm_c(const s16 *p,struct grain_cursor *c,s32 *l,s32 *r,u32 n,s32 gl,s32 dgl,s32 gr,s32 dgr)
{(void)r;(void)gr;(void)dgr;crun(p,c,l,0,n,gl,dgl,0,0,0,0);}
void grain_run_ms_c(const s16 *p,struct grain_cursor *c,s32 *l,s32 *r,u32 n,s32 gl,s32 dgl,s32 gr,s32 dgr)
{crun(p,c,l,r,n,gl,dgl,gr,dgr,0,1);}
void grain_run_sm_c(const s16 *p,struct grain_cursor *c,s32 *l,s32 *r,u32 n,s32 gl,s32 dgl,s32 gr,s32 dgr)
{(void)r;(void)gr;(void)dgr;crun(p,c,l,0,n,gl,dgl,0,0,1,0);}
void grain_run_ss_c(const s16 *p,struct grain_cursor *c,s32 *l,s32 *r,u32 n,s32 gl,s32 dgl,s32 gr,s32 dgr)
{crun(p,c,l,r,n,gl,dgl,gr,dgr,1,1);}
void grain_jobs_c(const s16 *p,struct grain_job *jobs,u32 count,u32 kind)
{
    struct grain_cursor c;
    for(;count;count--,jobs++){
        c.i=jobs->i;c.f=jobs->f;c.step=jobs->step;
        switch(kind){
        case 0:crun(p,&c,jobs->l,0,jobs->n,jobs->gl,jobs->dgl,0,0,0,0);break;
        case 1:crun(p,&c,jobs->l,jobs->r,jobs->n,jobs->gl,jobs->dgl,jobs->gr,jobs->dgr,0,1);break;
        case 2:crun(p,&c,jobs->l,0,jobs->n,jobs->gl,jobs->dgl,0,0,1,0);break;
        default:crun(p,&c,jobs->l,jobs->r,jobs->n,jobs->gl,jobs->dgl,jobs->gr,jobs->dgr,1,1);break;
        }
        jobs->i=c.i;jobs->f=c.f;
    }
}
/* Frames a run can take from the cursor before a read would leave the
 * sample (i and i + 1 within 0..frames-1), at most n. Only near an end is
 * it short, and then the distance is small (at most n x 16 frames), so the
 * products stay within 32 bits. */
static u32 fast_count(s32 i,u32 f,s32 step,u32 frames,u32 n)
{
    s32 last;u32 k;
    if(i<0 || (u32)i+1u>=frames)return 0;
    last=i+(((s32)f+step*(s32)(n-1u))>>16);
    if(last>=0 && (u32)last+1u<frames)return n;
    if(step>0)k=(u32)(((s32)((frames-1u-(u32)i)<<16)-(s32)f-1)/step)+1u;   /* every i_j <= frames - 2 */
    else k=(u32)(((s32)((u32)i<<16)+(s32)f)/(-step))+1u;                     /* every i_j >= 0 */
    return k<n?k:n;
}
/* One frame at a sample's end: the next frame wraps to its start (the sample
 * loops, as SCAN does), and so does the cursor. */
static void edge(const s16 *p,u32 frames,struct grain_cursor *c,s32 *l,s32 *r,s32 gl,s32 gr,u32 stereo)
{
    s32 i=c->i,s,t;u32 j;
    /* A run can leave the cursor just past an end: wrap it before reading. */
    while(i>=(s32)frames)i-=(s32)frames;
    while(i<0)i+=(s32)frames;
    j=(u32)i+1u;if(j>=frames)j=0;
    s=stereo?sample_stereo(p,i,j,c->f):sample_mono(p,i,j,c->f);
    *l+=s*gl;if(r)*r+=s*gr;
    t=(s32)c->f+c->step;i+=t>>16;c->f=(u32)t&0xffffu;
    while(i>=(s32)frames)i-=(s32)frames;
    while(i<0)i+=(s32)frames;
    c->i=i;
}
/* A grain whose block reaches a sample's end, segment by segment: runs
 * between the ends, one frame at each end (edge). Out of the main loop. */
static __attribute__((noinline)) void slow_grain(const s16 *p,u32 frames,struct grain_cursor *c,s32 *l,s32 *r,
    u32 n,s32 gl,s32 dgl,s32 gr,s32 dgr,u32 stereo)
{
    u32 o,m;s32 i;
    void (*run)(const s16 *,struct grain_cursor *,s32 *,s32 *,u32,s32,s32,s32,s32);
#if defined(__mcoldfire__) && !defined(GRAIN_C_RUNS)
    void (*whole)(const s16 *,struct grain_cursor *,s32 *,s32 *,u32,s32,s32,s32,s32);
    whole=stereo?(r?grain_whole_ss:grain_whole_sm):(r?grain_whole_ms:grain_whole_mm);
    /* A whole-frame step from a whole frame (unity pitch, octaves) needs no
     * interpolation: grains.s's whole runs, the same words. */
#define WHOLE_OR(run) (!(c->f|((u32)c->step&0xffffu))?whole:run)
#else
#define WHOLE_OR(run) run
#endif
    run=stereo?(r?RUN(grain_run_ss):RUN(grain_run_sm)):(r?RUN(grain_run_ms):RUN(grain_run_mm));
    for(o=0;o<n;){
        m=fast_count(c->i,c->f,c->step,frames,n-o);
        if(m){
            WHOLE_OR(run)(p,c,l+o,r?r+o:0,m,gl,dgl,gr,dgr);
            gl+=dgl*(s32)m;gr+=dgr*(s32)m;o+=m;
        }
        if(o<n){edge(p,frames,c,l+o,r?r+o:0,gl,gr,stereo);gl+=dgl;gr+=dgr;o++;}
    }
#undef WHOLE_OR
    i=c->i;
    while(i>=(s32)frames)i-=(s32)frames;          /* a run may end just past an end */
    while(i<0)i+=(s32)frames;
    c->i=i;
}
/* Every sounding grain's block: its window at the block's end (the start is
 * the last block's end), its gains and slopes; a grain whose reads all stay
 * inside the sample becomes a job (grains.s runs them together after), the
 * others go through slow_grain. pan: L and R gains, else one side. Returns
 * the jobs; *sounding counts every grain that played. */
static __inline__ __attribute__((always_inline)) u32 each_grain(struct grain_voice *v,const s16 *p,u32 frames,s32 step,
    s32 *l,s32 *r,u32 stereo,struct grain_job *j,struct grain_grain **owner,u32 *sounding,const int pan)
{
    struct grain_job *j0=j;u32 played=0,on=v->on,bit=1u;
    struct grain_grain *g=v->g;
    for(;on;on>>=1,bit<<=1,g++){
        u32 d,age,len,n,a,f;s32 w0,w1,st,i,last,gl,gr=0,dgl,dgr=0,m;
        if(!(on&1u))continue;
        d=g->delay;age=g->age;len=g->len;
        n=GR_BLOCK-d;if(len-age<n)n=len-age;
        a=age+n;
        w0=g->wl;w1=window(g,a);g->wl=(short)w1;
        /* Q15 window x Q15 balance-and-level >> 16: a Q14 gain, 16 bits */
        if(pan){
            m=g->ml;gl=(w0*m)>>16;dgl=slope(gl,(w1*m)>>16,n);
            m=g->mr;gr=(w0*m)>>16;dgr=slope(gr,(w1*m)>>16,n);
        }else{m=g->mm;gl=(w0*m)>>16;dgl=slope(gl,(w1*m)>>16,n);}
        st=g->dir>0?step:-step;
        i=(s32)g->idx;f=g->frac;
        g->age=a;g->delay=0;if(a>=len)v->on&=~bit;
        played++;
        /* every read inside the sample: i and the last frame's i, and their next frames */
        last=i+(((s32)f+st*(s32)(n-1u))>>16);
        if(i>=0 && (u32)i+1u<frames && last>=0 && (u32)last+1u<frames){
            j->i=i;j->f=f;j->step=st;j->n=n;j->l=l+d;j->r=pan?r+d:0;
            j->gl=gl;j->dgl=dgl;j->gr=gr;j->dgr=dgr;*owner++=g;j++;
        }else{
            struct grain_cursor c;
            c.i=i;c.f=f;c.step=st;
            slow_grain(p,frames,&c,l+d,pan?r+d:0,n,gl,dgl,gr,dgr,stereo);
            g->idx=(u32)c.i;g->frac=(unsigned short)c.f;
        }
    }
    *sounding=played;
    return (u32)(j-j0);
}
grain_u32 grain_block(struct grain_voice *v,const struct grain_in *in,grain_s32 *l,grain_s32 *r)
{
    u32 frames=in->frames,amnt,len,mode,k,nj,rendered,stereo=in->stereo!=0;
    s32 rate,t,i;
    struct grain_job jobs[GR_SLOTS];struct grain_grain *owner[GR_SLOTS];
    const s16 *p=in->pcm;
    if(!p || frames<2u){grain_stop(v);v->pcm=0;v->frames=0;return 0;}
    if(p!=v->pcm || frames!=v->frames){
        grain_stop(v);v->pcm=p;v->frames=frames;v->scan_idx=0;v->scan_frac=0;
    }
    amnt=in->amnt>>8;if(amnt<1u)amnt=1u;else if(amnt>GR_MAX)amnt=GR_MAX;
    /* PAN above 0: at most GR_MAX_PAN, and the grains past them fade out
     * (a p-lock or an LFO raising PAN while seven play). */
    if(in->pan){if(amnt>GR_MAX_PAN)amnt=GR_MAX_PAN;cut(v,GR_MAX_PAN);}
    mode=in->mode>>8;if(mode>GR_OSC)mode=GR_OSC;
    if(in->size!=v->size_raw){v->size_raw=in->size;v->size_len=grain_size(in->size);}
    len=v->size_len;
    schedule(v,in,amnt,len,mode,grain_norm[amnt],r!=0);
    /* SCAN: -2..+2 times real time, Q16 frames a sample, from the block's start. */
    rate=((s32)(in->scan>0x7f00u?0x7f00u:in->scan)-0x4000)*8;
    t=(s32)v->scan_frac+rate*(s32)GR_BLOCK;
    i=(s32)v->scan_idx+(t>>16);v->scan_frac=(u32)t&0xffffu;
    while(i>=(s32)frames)i-=(s32)frames;
    while(i<0)i+=(s32)frames;
    v->scan_idx=(u32)i;
    if(r)nj=each_grain(v,p,frames,(s32)in->step,l,r,stereo,jobs,owner,&rendered,1);
    else nj=each_grain(v,p,frames,(s32)in->step,l,0,stereo,jobs,owner,&rendered,0);
    GR_PROF(GR_PROF_PREPARE);
    if(nj){
        u32 kind=(stereo?2u:0u)+(r?1u:0u);
#if defined(__mcoldfire__) && !defined(GRAIN_C_RUNS)
        (kind==0?grain_jobs_mm:kind==1?grain_jobs_ms:kind==2?grain_jobs_sm:grain_jobs_ss)(p,jobs,nj);
#else
        grain_jobs_c(p,jobs,nj,kind);
#endif
        GR_PROF(GR_PROF_RUNS);
        for(k=0;k<nj;k++){
            s32 i2=jobs[k].i;
            if((u32)i2>=frames){                       /* a run may end just past an end */
                while(i2>=(s32)frames)i2-=(s32)frames;
                while(i2<0)i2+=(s32)frames;
            }
            owner[k]->idx=(u32)i2;owner[k]->frac=(unsigned short)jobs[k].f;
        }
    }
    return rendered;
}
void grain_output(const grain_s32 *acc,grain_s32 *out)
{
    u32 k;s32 x;
    for(k=0;k<GR_BLOCK;k++){
        x=acc[k];
        out[k]=x>0x1fffffff?0x7fffffff:x< -0x20000000?(s32)0x80000000u:x*4;
    }
}
grain_u32 grain_playhead(const struct grain_voice *v,const struct grain_in *in)
{
    u32 frames=v->frames,at;
    if(!frames || frames!=in->frames)return 0;
    at=scale16(frames,frac16(in->pos))+v->scan_idx;
    while(at>=frames)at-=frames;
    return at;
}
grain_u32 grain_marks(const struct grain_voice *v,unsigned short *marks)
{
    u32 k,n=0,frames=v->frames,at,pan;
    for(k=0;k<GR_SLOTS;k++){
        const struct grain_grain *g=v->g+k;
        if(!GR_ON(v,k) || !frames)continue;
        /* where it reads, in 1/1024 of the sample, without 64-bit arithmetic */
        at=frames<(1u<<22)?(g->idx<<10)/frames:g->idx/((frames>>10)+1u);
        if(at>1023u)at=1023u;
        pan=(u32)(16+(v->bal[k]*15)/32767);      /* below 0: left (1), above: right (31) */
        marks[n++]=(unsigned short)(GR_MARK|pan<<10|at);
    }
    for(k=n;k<16u;k++)marks[k]=0;
    return n;
}
