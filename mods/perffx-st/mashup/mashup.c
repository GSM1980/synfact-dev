/* SPDX-License-Identifier: GPL-2.0-or-later
 * MASHUP on Performance FX's page 2: performance repeats and effects played
 * from Beat Repeat's history ring.
 *
 * Ported from MASHUP 0.6.1 for the Digitakt mk1 by Robbie
 * (https://github.com/ClaidArremer/digitakt-mashup, src/stutter.c,
 * GPL-2.0-or-later). The configurations, voices, timing and knobs are
 * MASHUP's. What changed for the Syntakt:
 *  - the ring is Beat Repeat's (24-bit stereo in 32-bit words, 27 s), so
 *    MASHUP keeps no buffer of its own and records nothing while idle;
 *  - the 16ths come from the sequencer's grid (br_grid_phase), not from a
 *    render timeline;
 *  - a repeat's seam blends from its last frame over 64 frames, as Beat
 *    Repeat's do, so a pass lasts exactly its length (MASHUP's seam crossfade
 *    shortened each pass by 64 frames and drifted from the grid);
 *  - the knobs' filter, crush and mix run only when they are not neutral;
 *  - while a frozen voice plays steadily (no live mix, no crossfade, no 16th
 *    inside the block), the block is a replacement block: the core skips the
 *    native MAIN mix (mu_can_replace), as it does for Beat Repeat.
 * The keys are page 2's (README.md); FUNC latches them, as on page 1.
 */
#include "mashup.h"

/* The I-cache: between two blocks the OS's audio code evicts ours, so every
 * line a block runs is a miss. What runs once a block is compiled for size;
 * what runs at a 16th, a pass or a knob turn is kept out of its lines. */
#if defined(__GNUC__) && !defined(__clang__)
#define MU_COLD __attribute__((noinline))
#define MU_GLUE
#else
#define MU_COLD __attribute__((noinline))
#define MU_GLUE
#endif
#define MU_RARELY(c) __builtin_expect(!!(c),0)

extern br_u32 br_irq_lock(void);
extern void br_irq_unlock(br_u32);

#define U16TH 5400000u          /* grid units in a 16th (BR_GRID_TICK x 6) */
#define MU_N 262144             /* MASHUP's window, frames: its lengths keep its limits */
#define C BR_CAPACITY
enum {V_LIVE,V_LOOP,V_TAPE,V_RUN};
enum {C_LIVE,C_LOOP,C_UNUSED,C_SWOOP,C_HALFTIME,C_BACKSPIN,C_SCRAMBLE};
#define F_TOP_SCR 0x0f
#define F_DOWN 0x10
#define F_UP 0x20
#define F_ROLL 0x40
#define F_BACKSPIN 0x80
#define K_REV 6
#define K_HALF 7
#ifndef MU_ASSERT
#define MU_ASSERT(c) ((void)0)
#endif

struct mu_engine mu_state;      /* global: beat-repeat/hot.s reads its first words */
#define mu mu_state
typedef char mu_hot_layout[
    __builtin_offsetof(struct mu_engine,keys)==0 && __builtin_offsetof(struct mu_engine,applied)==12 &&
    __builtin_offsetof(struct mu_engine,xf)==16 && __builtin_offsetof(struct mu_engine,w)==20 &&
    __builtin_offsetof(struct mu_engine,gap)==24 && __builtin_offsetof(struct mu_engine,junction_left)==28 &&
    __builtin_offsetof(struct mu_engine,recorded)==32?1:-1];
/* And the offsets mashup/steady.s uses (on the unit: pointers are 4 bytes). */
#ifdef __mcoldfire__
#define MU_AT(s,f,n) (__builtin_offsetof(struct s,f)==(n))
typedef char mu_steady_layout[
    MU_AT(mu_engine,knobs0,4) && MU_AT(mu_engine,knobs1,8) && MU_AT(mu_engine,cur,36) &&
    MU_AT(mu_engine,l16,252) && MU_AT(mu_engine,t,256) && MU_AT(mu_engine,ph,260) && MU_AT(mu_engine,n16,264) &&
    MU_AT(mu_engine,g16,272) && MU_AT(mu_engine,gnext,276) && MU_AT(mu_engine,b_bend,284) &&
    MU_AT(mu_engine,b_gate,288) && MU_AT(mu_engine,b_rev,292) && MU_AT(mu_engine,b_filt,300) &&
    MU_AT(mu_engine,b_bits,308) && MU_AT(mu_engine,b_mix,316) && MU_AT(mu_engine,edge,344) &&
    MU_AT(mu_engine,last_l,356) && MU_AT(mu_engine,last_r,360) && MU_AT(mu_engine,o_n,368) &&
    MU_AT(mu_engine,out_l,380) && MU_AT(mu_engine,out_r,384) && MU_AT(mu_engine,k_seen0,388) &&
    MU_AT(mu_engine,k_seen1,392) && MU_AT(mu_engine,w_keys,396) && MU_AT(mu_engine,w_n16,400) &&
    MU_AT(mu_engine,w_val,404) && MU_AT(mu_engine,w_ok,408) && MU_AT(mu_engine,sready,412) &&
    MU_AT(mu_voice,s,4) && MU_AT(mu_voice,l,8) && MU_AT(mu_voice,l2,12) && MU_AT(mu_voice,plen,16) &&
    MU_AT(mu_voice,o,20) && MU_AT(mu_voice,rev,28) && MU_AT(mu_voice,half,32) && MU_AT(mu_voice,semis,40) &&
    MU_AT(mu_voice,dsemi,44) && MU_AT(mu_voice,warble,48) && MU_AT(mu_voice,pi,52) && MU_AT(mu_voice,rate,60) &&
    MU_AT(mu_voice,pf,64) && MU_AT(mu_voice,pos,68) && MU_AT(mu_voice,frac,72) && MU_AT(mu_voice,speed,76) &&
    MU_AT(mu_voice,decel,80) && MU_AT(mu_voice,gfade,84) && MU_AT(mu_voice,keep,92) && MU_AT(mu_voice,seam,96) &&
    MU_AT(br_engine,history,0) && MU_AT(br_engine,write,24) && MU_AT(br_engine,valid,28) &&
    V_LOOP==1 && V_TAPE==2 && MU_XF==64 && BR_BLOCK==32 && BR_GRID_FREE==~0u && U16TH==5400000u?1:-1];
#endif
struct mu_engine *mu_engine(void){return &mu;}
/* Global, with the module's own names: mashup/steady.s writes them. */
br_u32 wp __asm__("mu_wp");     /* the next ring frame written (MASHUP's wp) */
br_u32 valid __asm__("mu_valid");   /* frames of history behind wp */
static br_s32 junction_l,junction_r;


/* ---- the UI task: keys, latches, knobs ------------------------------------------------------- */
static br_u32 ui_phys,ui_latch;
static br_s32 ui_len=-1,ui_len2=-1;
static br_s32 kn[MU_KNOBS];
static br_u32 ui_gen;           /* knob resets, sent in knobs1's top byte */
/* The arrows' knob sets: UP, DOWN, LEFT, RIGHT, the playing Kit's
 * (mu_kit_sets). Held alone, an arrow shows its set and A-F edit it; held
 * with an effect (pressed before or during it), the effect plays with that
 * set until it ends, and the knobs turned then go into the set. The sets are
 * never reset; they are saved with their Kit. */
static br_u32 ui_arrows;        /* bit a: arrow a is held */
static br_s32 ui_set=-1;        /* the set the effect plays with, -1 none (the free knobs) */
static signed char *ui_set_at;  /* its values, kept for the effect even if the pattern changes */
static br_s32 ui_edit=-1;       /* the set shown and edited with no effect on, -1 none */
/* FILTER CRUSH STEP GATE REV MIX. MASHUP's BEND is not here: the engine's
 * bend stays 0. */
const br_s32 mu_knob_lo[MU_KNOBS]={-100,0,1,10,0,0},mu_knob_hi[MU_KNOBS]={100,100,12,100,100,100};
const br_s32 mu_knob_def[MU_KNOBS]={0,0,1,100,0,100};
#define kn_def mu_knob_def
#define K_STEP 2u

/* Page 2: trig 9 is REV, 10..15 MASHUP's 1/2 bar, 1/4, 1/8, 1/8 triplet,
 * 1/16, 1/32, and 16 HALF. A trig's length, in MASHUP's order (0..5: 1/2
 * bar, 1/4, 1/8, 1/16, 1/32, 1/8 triplet), -1 for REV and HALF. */
static const signed char key_lengths[8]={-1,0,1,2,5,3,4,-1};
#define KEY_REV 8u
static br_s32 key_length(br_u32 k){return k>=8 && k<16?key_lengths[k-8]:-1;}
static br_u32 held_bits(br_u32 on)
{
    br_u32 h=0,k;
    for(k=8;k<16;k++)if(on>>k&1u){
        br_s32 l=key_length(k);
        h|=l>=0?1u<<l:k==KEY_REV?1u<<K_REV:1u<<K_HALF;
    }
    return h;
}
static void ui_update(br_s32 newlen)   /* MASHUP's st_update: the length that counts and another */
{
    br_u32 h=held_bits(ui_phys|ui_latch);br_s32 j,n=-1;
    if(newlen>=0)ui_len=newlen;
    else if(ui_len<0 || !(h>>ui_len&1u)){
        for(j=0;j<K_REV;j++)if(h>>j&1u)n=j;
        ui_len=n;
    }
    n=-1;
    for(j=K_REV-1;j>=0;j--)if((h>>j&1u) && j!=ui_len)n=j;
    ui_len2=ui_len>=0?n:-1;
}
/* Publishes the keys and the knobs. When no key is left (the last one let go,
 * the last latch taken off, NO), the knobs go back to their starting values
 * for the next effect; the values that go out with the empty keys are still
 * the ones turned, so the tail that is still sounding ends as it was. The
 * reset goes out with the next key, counted in knobs1's top byte: if the
 * tail still sounds then, the engine blends its output into the new values
 * (knobs_block) instead of jumping. */
static void ui_publish(void)
{
    br_u32 i,on=ui_phys|ui_latch,keys=MU_PACK(on&255u,held_bits(on),ui_len,ui_len2);
    br_u32 k0=96u|(br_u32)(kn[0]+100)<<8|(br_u32)kn[1]<<16|(br_u32)kn[2]<<24;     /* bend 0 */
    br_u32 k1=(br_u32)kn[3]|(br_u32)kn[4]<<8|(br_u32)kn[5]<<16|(ui_gen&255u)<<24;
    br_u32 sr=br_irq_lock();
    mu.knobs0=k0;mu.knobs1=k1;
    __asm__ volatile("" ::: "memory");
    mu.keys=keys;
    br_irq_unlock(sr);
    if(!on){
        ui_set=-1;ui_set_at=0;
        for(i=0;i<MU_KNOBS;i++)if(kn[i]!=kn_def[i]){
            for(i=0;i<MU_KNOBS;i++)kn[i]=kn_def[i];
            ui_gen++;
        }
    }
}
/* The effect plays with set a from now: its knobs jump to the set's, and
 * the engine blends its output into them as after a reset (when an effect
 * was already sounding). */
static void use_set(br_s32 a,int sounding)
{
    br_u32 i;
    ui_set=a;
    ui_set_at=mu_kit_sets()+a*(br_s32)MU_KNOBS;
    for(i=0;i<MU_KNOBS;i++)kn[i]=ui_set_at[i];
    if(sounding)ui_gen++;       /* the engine blends only while a voice sounds */
}
/* The arrow held last that is still held, -1 none. */
static br_s32 held_arrow(br_s32 prefer)
{
    br_s32 a;
    if(prefer>=0 && (ui_arrows>>prefer&1u))return prefer;
    for(a=0;a<(br_s32)MU_ARROWS;a++)if(ui_arrows>>a&1u)return a;
    return -1;
}
void mu_init(void)
{
    br_u32 i;
    br_s32 *e=(br_s32 *)&mu;
    for(i=0;i<sizeof mu/4;i++)e[i]=0;
    mu.gap=0;mu.junction_left=0;mu.recorded=0;
    for(i=0;i<MU_KNOBS;i++)kn[i]=kn_def[i];
    ui_phys=ui_latch=0;ui_len=ui_len2=-1;ui_gen=0;
    ui_arrows=0;ui_set=ui_edit=-1;ui_set_at=0;
    mu.rand=0x2545f491u;mu.l16=6000;mu.t=14400;mu.ph=6000;mu.b_fa=16383;mu.b_hold=1;
    mu.b_gate=100;mu.b_mix=100;mu.b_mixg=64;mu.b_step=1;
    ui_publish();
}
int mu_press(br_u32 k)
{
    br_u32 bit=1u<<k;br_s32 a;
    if(ui_latch&bit){ui_latch&=~bit;ui_update(-1);ui_publish();return 1;}
    if(!(ui_phys|ui_latch) && (a=held_arrow(ui_edit))>=0)use_set(a,1);   /* an arrow held first: the effect starts with its set */
    ui_phys|=bit;ui_update(key_length(k));ui_publish();
    return 0;
}
void mu_arrow(br_u32 a,int down)
{
    if(a>=MU_ARROWS)return;
    if(!down){
        ui_arrows&=~(1u<<a);
        if(ui_edit==(br_s32)a)ui_edit=held_arrow(-1);
        return;
    }
    ui_arrows|=1u<<a;
    ui_edit=(br_s32)a;              /* shown when no effect is on */
    if(!(ui_phys|ui_latch))return;
    if(ui_set!=(br_s32)a)use_set((br_s32)a,1);      /* during an effect: it plays with this set */
    else{                           /* its arrow again: the set is let go, the knobs neutral (blended) */
        br_u32 i;
        ui_set=-1;ui_set_at=0;
        for(i=0;i<MU_KNOBS;i++)kn[i]=kn_def[i];
        ui_gen++;
    }
    ui_publish();
}
br_s32 mu_set(void){return (ui_phys|ui_latch)?ui_set:ui_edit;}
br_u32 mu_arrows(void){return ui_arrows;}
void mu_release(br_u32 k)
{
    if(!(ui_phys>>k&1u))return;
    ui_phys&=~(1u<<k);ui_update(-1);ui_publish();
}
br_u32 mu_latch(void)
{
    br_u32 n=0,p=ui_phys;
    ui_latch|=p;ui_phys=0;
    for(;p;p&=p-1)n++;
    if(n)ui_publish();
    return n;
}
void mu_clear(void)
{
    ui_phys=ui_latch=0;ui_len=ui_len2=-1;
    ui_arrows=0;ui_edit=-1;
    ui_publish();
}
br_u32 mu_on(void){return ui_phys|ui_latch;}
br_u32 mu_latched(void){return ui_latch;}
br_u32 mu_physical(void){return ui_phys;}
int mu_turn(br_u32 knob,br_s32 delta)
{
    br_s32 v;
    signed char *set;
    if(!mu_knob_used(knob))return 0;   /* only while an effect it acts on is on, or a set is shown */
    if(!(ui_phys|ui_latch)){           /* a set shown alone: edit it */
        set=mu_kit_sets()+ui_edit*(br_s32)MU_KNOBS;
        v=set[knob]+delta;
    }else{set=ui_set_at;v=kn[knob]+delta;}
    if(v<mu_knob_lo[knob])v=mu_knob_lo[knob];
    if(v>mu_knob_hi[knob])v=mu_knob_hi[knob];
    if(ui_phys|ui_latch){
        if(v==kn[knob])return 0;
        kn[knob]=v;
        ui_publish();
    }else if(v==set[knob])return 0;
    if(set){set[knob]=(signed char)v;mu_kit_touch(set);}   /* the set keeps what is turned while it plays */
    return 1;
}
br_s32 mu_knob_value(br_u32 knob)
{
    if(knob>=MU_KNOBS)return 0;
    return !(ui_phys|ui_latch) && ui_edit>=0?mu_kit_sets()[ui_edit*(br_s32)MU_KNOBS+(br_s32)knob]:kn[knob];
}

/* What plays, in two parts, by one rule: the effect (the key that decides
 * what plays, in st_want's order), and the modifiers that change it (the
 * lengths in play, REV, HALF, and the pitch when it rides on ROLL). A
 * modifier that the effect ignores is not named: SCRAMBLE takes a length but
 * not REV or HALF, BACKSPIN takes REV and HALF but no length. */
static char mods_text[40];
static char *add(char *p,const char *s)
{
    if(p!=mods_text)*p++=' ';
    while(*s)*p++=*s++;
    *p=0;
    return p;
}
const char *mu_shown(void)
{
    static const char *const lengths[6]={"1/2","1/4","1/8","1/16","1/32","1/8T"};
    br_u32 on=ui_phys|ui_latch,fx=on&255u,h=held_bits(on),rev=h>>K_REV&1u,half=h>>K_HALF&1u;
    const char *pitch=(fx&0x30u)==0x30u?"WARBLE":fx&F_UP?"PITCH UP":fx&F_DOWN?"PITCH DOWN":0;
    const char *effect;
    char *p=mods_text;
    *p=0;
    if(!on)return 0;
    if(fx&F_BACKSPIN){
        effect="BACKSPIN";
        if(rev)p=add(p,"REV");
        if(half)p=add(p,"HALF");
    }else if(fx&F_TOP_SCR){
        effect=fx&1u?"SCRAMBLE":fx&2u?"SCRAMBLE 8":fx&4u?"SCRAMBLE REV":"SCRAMBLE MIX";
        if(ui_len>=0)p=add(p,lengths[ui_len]);
    }else if(ui_len>=0 || (fx&F_ROLL)){
        if(ui_len>=0){
            effect=pitch?pitch:"REPEAT";
            p=add(p,lengths[ui_len]);
            if(ui_len2>=0)p=add(p,lengths[ui_len2]);
        }else{
            effect="ROLL";
            if(pitch)p=add(p,pitch);
        }
        if(rev)p=add(p,"REV");
        if(half)p=add(p,"HALF");
    }else if(rev){
        effect="REVERSE";
        if(half)p=add(p,"HALF");
    }else if(half)effect="HALF TIME";
    else{                       /* PITCH alone plays nothing until a length joins it */
        effect=pitch;
        p=add(p,"NEEDS LENGTH");
    }
    return effect;
}
const char *mu_modifiers(void){return mods_text;}

/* Whether a knob changes what plays now. STEP only moves PITCH UP, DOWN and
 * WARBLE, which need a length or ROLL, and SCRAMBLE and BACKSPIN ignore them;
 * the other knobs act on every effect. A knob that does not act is not shown
 * and does not turn (it keeps its value). */
int mu_knob_used(br_u32 knob)
{
    br_u32 fx=(ui_phys|ui_latch)&255u;
    if(knob>=MU_KNOBS)return 0;
    if(!(ui_phys|ui_latch))return ui_edit>=0;     /* a set shown alone: all of it */
    if(knob!=K_STEP)return 1;
    return (fx&(F_UP|F_DOWN)) && !(fx&(F_BACKSPIN|F_TOP_SCR)) && (ui_len>=0 || (fx&F_ROLL));
}

/* ---- the ring --------------------------------------------------------------------------------- */
br_s32 *H __asm__("mu_ring_h");    /* Beat Repeat's history: interleaved stereo, C frames (steady.s writes it) */
static br_u32 wrap(br_u32 x){return x>=C?x-C:x;}
static br_u32 back(br_u32 x,br_u32 d){return x>=d?x-d:x+C-d;}       /* d <= C */
static br_u32 move(br_u32 x,br_s32 d){return d<0?back(x,(br_u32)-d):wrap(x+(br_u32)d);}
/* Frame i and its neighbour in direction dir (+1 or -1), with a 16-bit fraction. */
static void ring_read(br_u32 i,br_u32 frac,br_s32 dir,br_s32 *l,br_s32 *r)
{
    const br_s32 *a=H+2*i,*b;
    br_s32 f=(br_s32)(frac>>7),al,ar;
    MU_ASSERT(i<C);
    if(!f){*l=a[0];*r=a[1];return;}
    b=H+2*(dir>0?wrap(i+1):back(i,1));
    al=a[0]>>10;ar=a[1]>>10;
    *l=(al+((((b[0]>>10)-al)*f)>>9))*1024;
    *r=(ar+((((b[1]>>10)-ar)*f)>>9))*1024;
}

/* 65536 x 2^(q/48), q = -96..96 quarter-tones (MASHUP's table). */
static const br_s32 qratio[193]={
    16384,16622,16864,17109,17358,17611,17867,18127,18390,18658,18929,19205,
    19484,19767,20055,20347,20643,20943,21247,21556,21870,22188,22511,22838,
    23170,23507,23849,24196,24548,24905,25268,25635,26008,26386,26770,27159,
    27554,27955,28362,28774,29193,29618,30048,30485,30929,31379,31835,32298,
    32768,33245,33728,34219,34716,35221,35734,36254,36781,37316,37859,38409,
    38968,39535,40110,40693,41285,41886,42495,43113,43740,44376,45022,45677,
    46341,47015,47699,48393,49097,49811,50535,51270,52016,52773,53540,54319,
    55109,55911,56724,57549,58386,59235,60097,60971,61858,62757,63670,64596,
    65536,66489,67456,68438,69433,70443,71468,72507,73562,74632,75717,76819,
    77936,79069,80220,81386,82570,83771,84990,86226,87480,88752,90043,91353,
    92682,94030,95398,96785,98193,99621,101070,102540,104032,105545,107080,108638,
    110218,111821,113448,115098,116772,118470,120194,121942,123715,125515,127341,129193,
    131072,132978,134913,136875,138866,140886,142935,145014,147123,149263,151434,153637,
    155872,158139,160439,162773,165140,167542,169979,172452,174960,177505,180087,182706,
    185364,188060,190795,193571,196386,199243,202141,205081,208064,211090,214161,217276,
    220436,223642,226895,230195,233544,236941,240387,243884,247431,251030,254681,258386,
    262144};
static br_s32 qrate(br_s32 q){return qratio[(q<-96?-96:q>96?96:q)+96];}
static br_u32 rnd(void){mu.rand=mu.rand*1664525u+1013904223u;return mu.rand>>16;}

/* ---- the voices -------------------------------------------------------------------------------- */

static void loop_at(const struct mu_voice *v,br_s32 o,br_s32 *l,br_s32 *r)
{
    br_s32 step=v->half?o>>1:o;br_u32 frac=v->half && (o&1)?32768u:0;
    if(v->rev)ring_read(move(v->s,v->l-1-step),frac,-1,l,r);
    else ring_read(move(v->s,step),frac,1,l,r);
}
static void pass_begin(struct mu_voice *v)
{
    v->plen=v->l2 && (v->pass&1)?v->l2:v->l;
    v->o=v->pi=0;v->pf=0;
    v->prev=mu.b_rev && (br_s32)(rnd()%100u)<mu.b_rev;
    v->gend=v->plen/100*mu.b_gate+(v->plen%100)*mu.b_gate/100;
}
MU_COLD static void pass_next(struct mu_voice *v)
{
    v->pass++;
    if(v->warble)v->semis=(v->pass&1)?mu.b_step:-mu.b_step;
    else if(v->dsemi){
        v->semis+=v->dsemi*mu.b_step;
        if(v->semis>24)v->semis=24;
        if(v->semis<-24)v->semis=-24;
    }
    pass_begin(v);
}
static void loop_rate(struct mu_voice *v)
{
    br_s32 r=qrate(v->semis*4+mu.b_bend);
    v->rate=v->half?r>>1:r;
}
static int loop_plain(const struct mu_voice *v)
{
    return v->rate==(v->half?32768:65536) && !v->semis && !v->dsemi && !v->warble && !v->l2 &&
           mu.b_gate==100 && !mu.b_rev;
}
/* One frame of a voice; LIVE reads the input. */
static void voice(struct mu_voice *v,const br_s32 *in,br_s32 *l,br_s32 *r)
{
    switch(v->type){
    case V_LIVE:*l=in[0];*r=in[1];return;
    case V_LOOP:{
        br_s32 o=v->o;
        if(loop_plain(v)){      /* the loop; its seam blends from the last frame */
            loop_at(v,o,l,r);
            if(v->seam){
                br_s32 k=MU_XF-v->seam--;
                *l=v->from_l+((((*l>>9)-(v->from_l>>9))*k)<<3);
                *r=v->from_r+((((*r>>9)-(v->from_r>>9))*k)<<3);
            }
            if(++o>=v->l){o=0;v->seam=MU_XF;v->from_l=*l;v->from_r=*r;}
            v->o=v->pi=o;v->pf=0;v->plen=v->l;
            return;
        }
        {                       /* resampled, gated, faded at its edges */
            br_s32 plen=v->plen,q,g,back_=v->rev^v->prev;
            while(v->pi>=plen)v->pi-=plen;
            q=v->pi;
            if(back_)ring_read(move(v->s,plen-1-q),v->pf,-1,l,r);
            else ring_read(move(v->s,q),v->pf,1,l,r);
            g=o<plen-1-o?o:plen-1-o;
            if(q<g)g=q;
            if(plen-1-q<g)g=plen-1-q;
            if(o>=v->gend)g=0;
            else if(v->gend-1-o<g)g=v->gend-1-o;
            if(g<MU_XF){*l=(*l>>6)*g;*r=(*r>>6)*g;}
            v->pf+=(br_u32)v->rate;
            v->pi+=(br_s32)(v->pf>>16);
            v->pf&=0xffffu;
            if(++o>=plen)pass_next(v);
            else v->o=o;
            return;
        }
    }
    case V_TAPE:{               /* reads behind the writes: half time, or a tape start */
        br_s32 sp=v->speed;
        ring_read(v->pos,v->frac,1,l,r);
        if(v->gfade){br_s32 g=sp>>10;*l=(*l>>6)*g;*r=(*r>>6)*g;}
        if(mu.b_bend)sp=((sp>>4)*(qrate(mu.b_bend)>>4))>>8;
        v->frac+=(br_u32)sp;
        v->pos=wrap(v->pos+(v->frac>>16));
        v->frac&=0xffffu;
        v->speed-=v->decel;
        if(v->speed<0)v->speed=0;
        if(v->speed>65536)v->speed=65536;
        if(back(wp,v->pos)>C-4096u)v->pos=back(wp,1);   /* a bend upward caught up with the writes */
        return;
    }
    default:{                   /* V_RUN: the past, backwards (a swoop, or a backspin slowing) */
        br_s32 left=(br_s32)valid-4096-v->gone,sp=v->speed;
        br_s32 g=left<=0?0:left<4096?left>>6:64;   /* fade out before the oldest recorded frame */
        if(v->gfade && sp<16384 && sp>>8<g)g=sp>>8;
        ring_read(v->pos,v->frac,-1,l,r);
        if(g!=64){*l=(*l>>6)*g;*r=(*r>>6)*g;}
        if(mu.b_bend)sp=((sp>>4)*(qrate(mu.b_bend)>>4))>>8;
        v->frac+=(br_u32)sp;
        v->pos=back(v->pos,v->frac>>16);
        v->gone+=(br_s32)(v->frac>>16);
        v->frac&=0xffffu;
        v->speed-=v->decel;
        if(v->speed<0)v->speed=0;
        return;
    }
    }
}
static int frozen(const struct mu_voice *v){return (v->type==V_LOOP && !v->keep) || v->type==V_RUN;}
static int frozen_kind(br_u32 c)
{
    br_u32 kind=c&15u;
    return kind==C_LOOP || kind==C_SCRAMBLE || (kind==C_BACKSPIN && !(c>>8&1u));
}

/* ---- the configurations (MASHUP's st_want and st_start) ---------------------------------------- */
MU_COLD static br_u32 want(br_u32 keys)
{
    br_u32 h=keys>>8&255u,fx=keys&255u,rev=h>>K_REV&1u,half=h>>K_HALF&1u,pitch;
    br_s32 len=(br_s32)(keys>>16&15u)-1,len2=(br_s32)(keys>>20&15u)-1;
    if(fx&F_BACKSPIN)return C_BACKSPIN|rev<<8|half<<9;
    if(fx&F_TOP_SCR){
        br_u32 which=(fx&1u)?1:(fx&2u)?2:(fx&4u)?3:4;
        return C_SCRAMBLE|which<<12|(len>=0?1u<<15|(br_u32)len<<4:0);
    }
    if(len<0 && (fx&F_ROLL)){   /* 1/4 > 1/8 > 1/16 > 1/32, a beat each */
        len=mu.n16>=12?4:1+(mu.n16>>2);
        len2=-1;
    }
    pitch=(fx&(F_UP|F_DOWN))==(F_UP|F_DOWN)?3:(fx&F_UP)?1:(fx&F_DOWN)?2:0;
    if(len>=0)return C_LOOP|(br_u32)len<<4|rev<<8|half<<9|pitch<<10|(br_u32)(len2>=0?len2:15)<<16;
    if(rev)return C_SWOOP|half<<9;
    if(half)return C_HALFTIME;
    return C_LIVE;
}
/* want() for the keys now: the same answer until the keys or the 16th count
 * (ROLL's length) change, so the blocks between ask it again for nothing. */
static br_u32 want_now(br_u32 keys)
{
    if(!mu.w_ok || keys!=mu.w_keys || (br_u32)mu.n16!=mu.w_n16){
        mu.w_val=want(keys);mu.w_keys=keys;mu.w_n16=(br_u32)mu.n16;mu.w_ok=1;
    }
    return mu.w_val;
}
static br_s32 frames_of(br_s32 len)
{
    static const br_s32 num[6]={691200000,345600000,172800000,86400000,43200000,115200000};
    br_s32 f=num[len]/mu.t;
    if(f>MU_N/2-4*MU_XF)f=MU_N/2-4*MU_XF;
    return f<4*MU_XF?4*MU_XF:f;
}
static void zero(struct mu_voice *v)
{br_u32 i;br_s32 *a=(br_s32 *)v;for(i=0;i<sizeof *v/4;i++)a[i]=0;}
static void copy_voice(struct mu_voice *d,const struct mu_voice *v)
{br_u32 i;br_s32 *a=(br_s32 *)d;const br_s32 *b=(const br_s32 *)v;for(i=0;i<sizeof *d/4;i++)a[i]=b[i];}
MU_COLD static void loop_init(struct mu_voice *v,br_u32 s,br_s32 l)
{
    v->type=V_LOOP;v->s=s;v->l=l;
    pass_begin(v);loop_rate(v);
}
MU_COLD static br_u32 slice_start(br_s32 l)     /* keep the old slice's start if it still fits */
{
    if(mu.cur.type==V_LOOP || (mu.xf && mu.old.type==V_LOOP)){
        const struct mu_voice *p=mu.cur.type==V_LOOP?&mu.cur:&mu.old;
        if(back(wp,p->s)>=(br_u32)l)return p->s;
    }
    return back(wp,(br_u32)l);
}
MU_COLD static br_s32 scramble(struct mu_voice *v,br_u32 which,br_s32 len)
{
    br_s32 l,n,j,div;
    if(len>=0){
        l=frames_of(len);
        div=(l+mu.l16/2)/mu.l16;
        if(div<1)div=1;
    }else{
        div=which==2 || (which==4 && (rnd()&1u))?2:1;
        l=mu.l16*div;
    }
    n=16*mu.l16/l;
    while(n>1 && n*l>MU_N-8*MU_XF)n--;
    if(n<1)n=1;
    j=(br_s32)(rnd()%(br_u32)n);
    loop_init(v,back(wp,(br_u32)(n*l-j*l)),l<4*MU_XF?4*MU_XF:l);
    v->rev=which>=3 && rnd()%3u==0;
    return div;
}
MU_COLD static void start(br_u32 c)
{
    struct mu_voice v;
    br_u32 kind=c&15u,len=c>>4&15u,rev=c>>8&1u,half=c>>9&1u,pitch=c>>10&3u,len2=c>>16&15u;
    zero(&v);
    switch(kind){
    case C_LOOP:{
        br_s32 l=frames_of((br_s32)len),l2=len2!=15?frames_of((br_s32)len2):0;
        v.rev=(br_s32)rev;v.half=(br_s32)half;
        v.dsemi=pitch==1?1:pitch==2?-1:0;v.warble=pitch==3;v.l2=l2;
        loop_init(&v,slice_start(l>l2?l:l2),l);
        break;
    }
    case C_SCRAMBLE:
        mu.left=scramble(&v,c>>12&7u,(c>>15&1u)?(br_s32)len:-1);
        break;
    case C_SWOOP:{              /* REV: the last beat backwards, beat by beat (HALF: over two) */
        br_s32 l=(half?8:4)*mu.l16;
        if(l>MU_N/2)l=MU_N/2;
        v.rev=1;v.half=(br_s32)half;v.keep=1;
        loop_init(&v,back(wp,(br_u32)l),l);
        break;
    }
    case C_BACKSPIN:
        if(rev){                /* TAPE START: from a stop up to speed in a beat */
            v.type=V_TAPE;v.pos=wp;
            v.decel=-(65536/(4*mu.l16)+1);v.gfade=1;
        }else{                  /* backwards at 3x (HALF: 1.5x), slowing to a stop in a beat (two) */
            v.type=V_RUN;v.pos=back(wp,1);
            v.speed=half?98304:196608;
            v.decel=v.speed/((half?8:4)*mu.l16);v.gfade=1;
        }
        break;
    case C_HALFTIME:            /* the mix from now, at half speed, as long as it is held */
        v.type=V_TAPE;v.pos=wp;v.speed=32768;
        break;
    default:break;
    }
    if(kind!=(mu.applied&15u))mu.n16=0;
    if(mu.xf){mu.edge=MU_XF;mu.e_l=mu.last_l;mu.e_r=mu.last_r;}   /* the old crossfade is dropped */
    copy_voice(&mu.old,&mu.cur);
    copy_voice(&mu.cur,&v);
    mu.xf=MU_XF;
    mu.applied=c;
}
/* At a 16th: a new configuration, the next SCRAMBLE slice, or nothing. A
 * replacement block (no native mix) defers what would need the live mix. */
MU_COLD static void sixteenth(br_u32 keys,int native)
{
    br_u32 w,kind=mu.applied&15u;
    mu.n16++;
    mu.g16=mu.gnext;
    w=want_now(keys);
    if(!native && !frozen_kind(w) && w!=mu.applied)w=mu.applied;
    if(w!=mu.applied)start(w);
    else if((kind==C_HALFTIME && !(mu.g16&7)) ||
            (kind==C_SWOOP && !(mu.g16&((mu.applied>>9&1u)?7:3))))
        start(w);               /* HALF TIME's half bar, REV's beat: again, in time */
    else if(kind==C_SCRAMBLE && --mu.left<=0){
        struct mu_voice v;
        zero(&v);
        mu.left=scramble(&v,mu.applied>>12&7u,(mu.applied>>15&1u)?(br_s32)(mu.applied>>4&15u):-1);
        if(mu.xf){mu.edge=MU_XF;mu.e_l=mu.last_l;mu.e_r=mu.last_r;}
        copy_voice(&mu.old,&mu.cur);
        copy_voice(&mu.cur,&v);
        mu.xf=MU_XF;
    }
}
/* Which sounding loops take the plain path (no gate, no edge fades). */
static br_u32 plain_loops(void)
{
    return (mu.cur.type==V_LOOP && loop_plain(&mu.cur))|(br_u32)(mu.xf && mu.old.type==V_LOOP && loop_plain(&mu.old))<<1;
}
/* FILTER's pole, Q14: 32767 closed by 5 % n times (a = a*95/100), halved;
 * n = -knob for low-pass, 112 - knob for high-pass. */
static const short filter_pole[113]={
    16383, 15564, 14785, 14046, 13343, 12676, 12042, 11439, 10867, 10324, 9807, 9317, 8851, 8408, 7987, 7588,
    7208, 6848, 6505, 6180, 5871, 5577, 5298, 5033, 4781, 4541, 4314, 4098, 3893, 3698, 3513, 3337,
    3170, 3011, 2860, 2717, 2581, 2451, 2328, 2212, 2101, 1995, 1895, 1800, 1710, 1624, 1543, 1465,
    1392, 1322, 1255, 1192, 1132, 1075, 1021, 970, 921, 875, 831, 789, 749, 712, 676, 642,
    609, 579, 550, 522, 496, 471, 447, 424, 403, 382, 363, 344, 327, 310, 294, 279,
    265, 252, 239, 227, 215, 204, 194, 184, 174, 165, 157, 149, 141, 134, 127, 120,
    114, 108, 102, 97, 92, 87, 82, 78, 74, 70, 66, 63, 59, 56, 53, 50,
    47};
MU_COLD static void knobs_full(br_u32 k0,br_u32 k1)
{
    br_u32 plain=0,
           gated=(k1&0xffffu)!=100u,changes=gated!=(mu.b_gate!=100 || mu.b_rev!=0);   /* GATE or REV CHANCE off or on */
    br_s32 f,crush=(br_s32)(k0>>16&255u);
    mu.k_seen0=k0;mu.k_seen1=k1;
    if(changes)plain=plain_loops();
    mu.b_bend=(br_s32)(k0&255u)-96;
    f=(br_s32)(k0>>8&255u)-100;
    mu.b_step=(br_s32)(k0>>24);
    mu.b_gate=(br_s32)(k1&255u);
    mu.b_rev=(br_s32)(k1>>8&255u);
    mu.b_mix=(br_s32)(k1>>16&255u);
    mu.b_mixg=mu.b_mix*64/100;
    if(k1>>24!=mu.k_gen){       /* the knobs were reset: blend out of the tail's last frame */
        mu.k_gen=k1>>24;
        if(mu.w || mu.xf || mu.cur.type!=V_LIVE){mu.o_n=MU_XF;mu.o_l=mu.out_l;mu.o_r=mu.out_r;}
    }
    if(f!=mu.b_filt){
        /* The pole closes by 5 % a step. Low-pass: the cutoff falls as the
           knob goes down, from about 23 kHz at -1 to about 45 Hz at -100.
           High-pass: it rises as the knob goes up, from about 25 Hz at 1
           to about 6 kHz at 100, so the knob thins the sound more the
           further it turns, on both sides. */
        mu.b_fa=filter_pole[f<0?-f:112-f];
        if(f && (!mu.b_filt || (f<0)!=(mu.b_filt<0))){
            /* On, or to the other side: the pole starts where the output
               stays the input (low-pass at the signal, high-pass at 0). */
            mu.f_l=f<0?mu.last_l>>16:0;mu.f_r=f<0?mu.last_r>>16:0;
        }
        mu.b_filt=f;
    }
    mu.b_bits=crush*12/100;
    mu.b_hold=1+crush/12;
    if(mu.cur.type==V_LOOP)loop_rate(&mu.cur);
    if(mu.xf && mu.old.type==V_LOOP)loop_rate(&mu.old);
    /* GATE or REV CHANCE turned off or on: a loop changes path and may be
       near a slice edge, where only the gated path fades. Blend out of the
       last frame, as after a reset. */
    if(changes && plain!=plain_loops() && !mu.o_n){mu.o_n=MU_XF;mu.o_l=mu.out_l;mu.o_r=mu.out_r;}
}
static void knobs_block(void)
{
    br_u32 k0=mu.knobs0,k1=mu.knobs1;
    if(k0!=mu.k_seen0 || k1!=mu.k_seen1){knobs_full(k0,k1);return;}
    /* the knobs as they were: only the rates follow PITCH */
    if(mu.cur.type==V_LOOP)loop_rate(&mu.cur);
    if(mu.xf && mu.old.type==V_LOOP)loop_rate(&mu.old);
}

#ifndef MU_FRAME_BY_FRAME             /* the host test's reference renders frame by frame */
/* ---- runs of frames ---------------------------------------------------------------------------- */
/* What voice() gives frame by frame, for n frames at once, into o
 * (interleaved). w0 is where the writes are at the first frame; they move by
 * ws (0 or 1) a frame, as wp does in mu_block. */
static void voice_run(struct mu_voice *v,const br_s32 *in,br_s32 *o,br_s32 n,br_u32 w0,br_u32 ws)
{
    br_s32 j=0;
    switch(v->type){
    case V_LIVE:
        for(;j<2*n;j++)o[j]=in[j];
        return;
    case V_LOOP:
        if(loop_plain(v)){      /* constant for the run: only pass_next changes what it reads */
            br_s32 oo=v->o,len=v->l;
            while(j<n){
                if(!v->seam && !v->rev && !v->half){   /* straight from the ring */
                    br_u32 at=move(v->s,oo),run=(br_u32)(n-j);
                    if(run>(br_u32)(len-oo))run=(br_u32)(len-oo);
                    if(run>C-at)run=C-at;
                    br_copy_frames(o+2*j,H+2*at,run);
                    j+=(br_s32)run;oo+=(br_s32)run;
                    if(oo>=len){oo=0;v->seam=MU_XF;v->from_l=o[2*j-2];v->from_r=o[2*j-1];}
                    continue;
                }
                {               /* loop_at(), inline: REV and HALF read a frame, or half way to the next */
                    br_s32 step=v->half?oo>>1:oo,*d=o+2*j;
                    br_u32 at=v->rev?move(v->s,len-1-step):move(v->s,step);
                    const br_s32 *a=H+2*at;
                    if(!(v->half && (oo&1))){d[0]=a[0];d[1]=a[1];}
                    else{
                        const br_s32 *b=H+2*(v->rev?back(at,1):wrap(at+1));
                        br_s32 al=a[0]>>10,ar=a[1]>>10;
                        d[0]=(al+(((b[0]>>10)-al)>>1))*1024;
                        d[1]=(ar+(((b[1]>>10)-ar)>>1))*1024;
                    }
                }
                if(v->seam){
                    br_s32 k=MU_XF-v->seam--;
                    o[2*j]=v->from_l+((((o[2*j]>>9)-(v->from_l>>9))*k)<<3);
                    o[2*j+1]=v->from_r+((((o[2*j+1]>>9)-(v->from_r>>9))*k)<<3);
                }
                if(++oo>=len){oo=0;v->seam=MU_XF;v->from_l=o[2*j];v->from_r=o[2*j+1];}
                j++;
            }
            v->o=v->pi=oo;v->pf=0;v->plen=len;
            return;
        }
        while(j<n){             /* resampled, gated, faded at its edges: a pass at a time */
            br_s32 plen=v->plen,oo=v->o,pi=v->pi,gend=v->gend,rate=v->rate,back_=v->rev^v->prev;
            br_s32 olim=(gend<plen?gend:plen)-MU_XF-1,qlim=plen-MU_XF-1;   /* inside both: no edge fade */
            br_u32 s=v->s,pf=v->pf;
            while(pi>=plen)pi-=plen;
            for(;j<n;j++){
                br_s32 g,q=pi,*d=o+2*j;
                const br_s32 *a,*b;
                br_u32 at=back_?move(s,plen-1-q):move(s,q);
                br_s32 f=(br_s32)(pf>>7);
                a=H+2*at;
                if(!f){d[0]=a[0];d[1]=a[1];}
                else{
                    br_s32 al=a[0]>>10,ar=a[1]>>10;
                    b=H+2*(back_?back(at,1):wrap(at+1));
                    d[0]=(al+((((b[0]>>10)-al)*f)>>9))*1024;
                    d[1]=(ar+((((b[1]>>10)-ar)*f)>>9))*1024;
                }
                if(oo<MU_XF || oo>olim || q<MU_XF || q>qlim){
                    g=oo<plen-1-oo?oo:plen-1-oo;
                    if(q<g)g=q;
                    if(plen-1-q<g)g=plen-1-q;
                    if(oo>=gend)g=0;
                    else if(gend-1-oo<g)g=gend-1-oo;
                    if(g<MU_XF){d[0]=(d[0]>>6)*g;d[1]=(d[1]>>6)*g;}
                }
                pf+=(br_u32)rate;
                pi+=(br_s32)(pf>>16);
                pf&=0xffffu;
                if(++oo>=plen){
                    v->pi=pi;v->pf=pf;
                    pass_next(v);   /* the next pass: its length, REV CHANCE, GATE, pitch */
                    j++;
                    break;
                }
                while(pi>=plen)pi-=plen;
            }
            if(oo<plen){v->o=oo;v->pi=pi;v->pf=pf;}
        }
        return;
    case V_TAPE:{
        br_u32 pos=v->pos,frac=v->frac,wq=w0;
        br_s32 sp0=v->speed,decel=v->decel,bend=mu.b_bend,qb=bend?qrate(bend)>>4:0;
        for(;j<n;j++,wq=wrap(wq+ws)){
            br_s32 sp=sp0,*d=o+2*j;
            ring_read(pos,frac,1,d,d+1);
            if(v->gfade){br_s32 g=sp>>10;d[0]=(d[0]>>6)*g;d[1]=(d[1]>>6)*g;}
            if(bend)sp=((sp>>4)*qb)>>8;
            frac+=(br_u32)sp;
            pos=wrap(pos+(frac>>16));
            frac&=0xffffu;
            sp0-=decel;
            if(sp0<0)sp0=0;
            if(sp0>65536)sp0=65536;
            if(back(wq,pos)>C-4096u)pos=back(wq,1);
        }
        v->pos=pos;v->frac=frac;v->speed=sp0;
        return;
    }
    default:{
        br_u32 pos=v->pos,frac=v->frac;
        br_s32 sp0=v->speed,decel=v->decel,gone=v->gone,bend=mu.b_bend,qb=bend?qrate(bend)>>4:0;
        for(;j<n;j++){
            br_s32 left=(br_s32)valid-4096-gone,sp=sp0,*d=o+2*j;
            br_s32 g=left<=0?0:left<4096?left>>6:64;
            if(v->gfade && sp<16384 && sp>>8<g)g=sp>>8;
            ring_read(pos,frac,-1,d,d+1);
            if(g!=64){d[0]=(d[0]>>6)*g;d[1]=(d[1]>>6)*g;}
            if(bend)sp=((sp>>4)*qb)>>8;
            frac+=(br_u32)sp;
            pos=back(pos,frac>>16);
            gone+=(br_s32)(frac>>16);
            frac&=0xffffu;
            sp0-=decel;
            if(sp0<0)sp0=0;
        }
        v->pos=pos;v->frac=frac;v->speed=sp0;v->gone=gone;
        return;
    }
    }
}
/* Frames [i0, i0+n) of the block with no event inside: the voices, the
 * crossfade and edge blends, then the knobs and the ramp in and out, as the
 * frame-by-frame loop does them. */
static void run_frames(br_s32 *pcm,br_s32 n,int native,int writes)
{
    static br_s32 x[2*BR_BLOCK],y[2*BR_BLOCK];
    br_s32 j,m,xf0=mu.xf,live=mu.cur.type==V_LIVE;
    br_u32 ws=writes?1u:0u;
    m=xf0<n?xf0:n;
    if(!m && !mu.edge && !live && mu.w==MU_XF && !mu.b_bits && !mu.b_filt && mu.b_mix==100){
        voice_run(&mu.cur,pcm,pcm,n,wp,ws);  /* steady, knobs neutral: straight into the block */
        wp=wrap(wp+(br_u32)n*ws);
        mu.last_l=pcm[2*n-2];mu.last_r=pcm[2*n-1];
        return;
    }
    if(m && mu.b_rev && mu.cur.type==V_LOOP && mu.old.type==V_LOOP){
        /* REV CHANCE draws at each pass: cur and old frame by frame, in order */
        for(j=0;j<m;j++){
            voice(&mu.cur,pcm+2*j,x+2*j,x+2*j+1);
            voice(&mu.old,pcm+2*j,y+2*j,y+2*j+1);
            wp=wrap(wp+ws);
        }
        voice_run(&mu.cur,pcm+2*m,x+2*m,n-m,wp,ws);
        wp=wrap(wp+(br_u32)(n-m)*ws);
    }else{
        voice_run(&mu.cur,pcm,x,n,wp,ws);
        if(m)voice_run(&mu.old,pcm,y,m,wp,ws);
        wp=wrap(wp+(br_u32)n*ws);
    }
    for(j=0;j<m;j++){
        br_s32 k=MU_XF-(xf0-j),*d=x+2*j,*a=y+2*j;
        d[0]=a[0]+((((d[0]>>9)-(a[0]>>9))*k)<<3);
        d[1]=a[1]+((((d[1]>>9)-(a[1]>>9))*k)<<3);
    }
    mu.xf=xf0-m;
    for(j=0;mu.edge && j<n;j++){
        br_s32 k=MU_XF-mu.edge--,*d=x+2*j;
        d[0]=mu.e_l+((((d[0]>>9)-(mu.e_l>>9))*k)<<3);
        d[1]=mu.e_r+((((d[1]>>9)-(mu.e_r>>9))*k)<<3);
    }
    mu.last_l=x[2*n-2];mu.last_r=x[2*n-1];
    if(!live && mu.w==MU_XF && !mu.b_bits && !mu.b_filt && mu.b_mix==100){
        br_copy_frames(pcm,x,(br_u32)n);    /* the effect as it is */
        return;
    }
    if(live && !mu.w){          /* the input as it came, but under the crossfade */
        for(j=0;j<m;j++){if(xf0-(j+1)){pcm[2*j]=x[2*j];pcm[2*j+1]=x[2*j+1];}}
        return;
    }
    for(j=0;j<n;j++){
        br_s32 l=x[2*j],r=x[2*j+1],dl=pcm[2*j],dr=pcm[2*j+1];
        if(!live){
            if(mu.w<MU_XF){
                if(!mu.w){mu.f_l=mu.b_filt<0?l>>16:0;mu.f_r=mu.b_filt<0?r>>16:0;mu.h_n=0;}
                mu.w++;
            }
        }else if(mu.w)mu.w--;
        if(!mu.w){
            if(live && xf0-(j+1)<=0)continue;
        }else{
            if(mu.b_bits){
                if(--mu.h_n<=0){
                    br_u32 mask=~((1u<<(16+mu.b_bits))-1u);
                    mu.h_n=mu.b_hold;
                    mu.h_l=(br_s32)((br_u32)l&mask);mu.h_r=(br_s32)((br_u32)r&mask);
                }
                l=mu.h_l;r=mu.h_r;
            }
            if(mu.b_filt){
                br_s32 xx=l>>16,yy=r>>16;
                mu.f_l+=((xx-mu.f_l)*mu.b_fa)>>14;
                mu.f_r+=((yy-mu.f_r)*mu.b_fa)>>14;
                if(mu.b_filt<0){xx=mu.f_l;yy=mu.f_r;}
                else{xx-=mu.f_l;yy-=mu.f_r;}
                if(xx>32767)xx=32767;
                if(xx<-32768)xx=-32768;
                if(yy>32767)yy=32767;
                if(yy<-32768)yy=-32768;
                l=xx*65536;r=yy*65536;
            }
            if(mu.w!=MU_XF || mu.b_mix!=100){
                br_s32 g=mu.w==MU_XF?mu.b_mixg:mu.w*mu.b_mix/100;
                if(!native)g=64;
                l=dl+((((l>>9)-(dl>>9))*g)<<3);
                r=dr+((((r>>9)-(dr>>9))*g)<<3);
            }
        }
        pcm[2*j]=l;pcm[2*j+1]=r;
    }
}

#endif
/* ---- the block --------------------------------------------------------------------------------- */
int mu_engaged(void)
{
    return mu.keys || mu.applied || mu.xf || mu.w;
}
/* The next block can do without the native mix: a frozen voice, fully wet,
 * no crossfade, no knob that blends the live mix, and nothing due in it. */
MU_GLUE int mu_can_replace(void)
{
    br_u32 w,mix=mu.knobs1>>16&255u;
    if(!(mu.applied && frozen(&mu.cur) && !mu.xf && mu.w==MU_XF && mix==100 && mu.ph>=(br_s32)BR_BLOCK))return 0;
    w=want_now(mu.keys);
    return w==mu.applied || frozen_kind(w);
}
/* MASHUP records only while no frozen voice plays; the ring advances by
 * whole blocks, so a block is recorded when it starts that way. */
MU_GLUE static void capture(struct br_engine *ring,const br_s32 *pcm)
{
    br_copy_block(ring->history+2*ring->write,pcm);
    ring->write=wrap(ring->write+BR_BLOCK);
    if(ring->valid<C)ring->valid+=BR_BLOCK;
    mu_recorded(ring);
}
void mu_unrecorded(void){mu.gap=1;}
br_u32 mu_history(void){return mu.recorded;}
/* The ring starts over (Performance FX opens): nothing behind the write point
 * counts, and there is no junction to blend. */
void mu_forget(void){mu.recorded=0;mu.gap=0;mu.junction_left=0;}
/* A recording that resumes after a gap starts with a jump in time. Blend the
 * first 64 stored frames from the last frame before it, so that a repeat,
 * a scramble or a spin that reads across it does not click. The output is
 * not touched; Beat Repeat never reads across a gap (it restarts its window). */
MU_GLUE void mu_recorded(struct br_engine *ring)
{
    br_s32 *p;br_u32 i,at=back(ring->write,BR_BLOCK);
    if(mu.recorded<C)mu.recorded+=BR_BLOCK;
    if(mu.gap){
        const br_s32 *last=ring->history+2*back(at,1);
        mu.gap=0;mu.junction_left=MU_XF;junction_l=last[0];junction_r=last[1];
    }
    if(!mu.junction_left)return;
    p=ring->history+2*at;
    for(i=0;i<BR_BLOCK && mu.junction_left;i++,mu.junction_left--){
        br_s32 k=MU_XF-mu.junction_left;
        p[2*i]=junction_l+((((p[2*i]>>9)-(junction_l>>9))*k)<<3);
        p[2*i+1]=junction_r+((((p[2*i+1]>>9)-(junction_r>>9))*k)<<3);
    }
}
#if !defined(MU_FRAME_BY_FRAME) && defined(__mcoldfire__) && !defined(MU_NO_ASM)
br_s32 mu_steady(struct br_engine *ring,br_s32 *pcm,int native,br_u32 phase,br_u32 tempo);   /* steady.s */
#define STEADY mu_steady
#elif !defined(MU_FRAME_BY_FRAME)
#define STEADY steady
#endif
#ifndef MU_FRAME_BY_FRAME
/* What a steady block needs of the state only the IRQ changes (start,
 * sixteenth, the knobs, the voices): worked out after each full block, kept
 * by steady blocks (they change none of it), read by steady.s in one word.
 * The UI changes only the keys and knob words, which steady.s reads itself. */
static br_u32 steady_ready(void)
{
    const struct mu_voice *v=&mu.cur;
    if(!mu.applied || mu.xf || mu.edge || mu.o_n || mu.w!=MU_XF || mu.b_bits || mu.b_filt || mu.b_mix!=100)return 0;
    if(v->type==V_LOOP)
        return !v->semis && !v->dsemi && !v->warble && !v->l2 && !mu.b_bend && !mu.b_rev && mu.b_gate==100 && !v->seam;
    if(v->type==V_TAPE)return !v->decel && !v->gfade && !mu.b_bend && v->speed>=0 && v->speed<=65536;
    return 0;
}
#endif
#if !defined(MU_FRAME_BY_FRAME) && !(defined(__mcoldfire__) && !defined(MU_NO_ASM))
/* A steady block: a voice that plays straight on (a plain repeat forwards,
 * backwards or at half speed, or HALF TIME), no 16th, crossfade, blend or
 * knob change in it, and the knobs that work frame by frame neutral. It does
 * what mu_block does then, in a short run of code, so that such a block loads
 * few cache lines. -1: not one (nothing changed; mu_block does it all). */
static br_s32 steady(struct br_engine *ring,br_s32 *pcm,int native,br_u32 phase,br_u32 tempo)
{
    struct mu_voice *v=&mu.cur;
    br_s32 ph,gnext,j,writes,rate=0,oo=v->o;
    br_u32 w0=ring->write;
    MU_ASSERT(mu.sready==steady_ready());   /* nothing else changed what it depends on */
    if(!mu.applied || mu.xf || mu.edge || mu.o_n || mu.w!=MU_XF ||
       mu.knobs0!=mu.k_seen0 || mu.knobs1!=mu.k_seen1 ||
       mu.b_bits || mu.b_filt || mu.b_mix!=100 || (br_s32)tempo!=mu.t)return -1;
    if(phase!=BR_GRID_FREE){            /* where the next 16th is, as mu_block reads it */
        br_u32 p=phase%U16TH,delta=2u*tempo;
        ph=p?(br_s32)(((U16TH-p)*BR_BLOCK+delta-1)/delta):0;
        gnext=(br_s32)(phase/U16TH)+(p?1:0);
    }else{                              /* stopped: the keys must want what plays */
        ph=mu.ph>=mu.l16?mu.l16-1:mu.ph;
        gnext=mu.g16+1;
        if(!mu.w_ok || mu.keys!=mu.w_keys || (br_u32)mu.n16!=mu.w_n16 || mu.w_val!=mu.applied)return -1;
    }
    if(ph<(br_s32)BR_BLOCK)return -1;
    writes=native && !frozen(v);
    if(writes && (mu.gap || mu.junction_left))return -1;
    if(v->type==V_LOOP){
        br_s32 r=qrate(v->semis*4+mu.b_bend);
        rate=v->half?r>>1:r;
        if(rate!=(v->half?32768:65536) || v->semis || v->dsemi || v->warble || v->l2 ||
           mu.b_gate!=100 || mu.b_rev || v->seam || oo+(br_s32)BR_BLOCK>=v->l)return -1;
        if(!v->rev && !v->half && C-move(v->s,oo)<BR_BLOCK)return -1;
    }else if(v->type==V_TAPE){
        if(v->decel || v->gfade || mu.b_bend || v->speed<0 || v->speed>65536 ||
           back(w0,v->pos)+BR_BLOCK>C-4096u)return -1;  /* it cannot catch up with the writes */
    }else return -1;
    /* What mu_block would do, from here on. */
    H=ring->history;wp=w0;
    mu.ph=ph;mu.gnext=gnext;
    if(writes){
        br_copy_block(H+2*w0,pcm);
        ring->write=wrap(w0+BR_BLOCK);
        if(ring->valid<C)ring->valid+=BR_BLOCK;
        if(mu.recorded<C)mu.recorded+=BR_BLOCK;
        wp=ring->write;
    }else mu.gap=1;
    valid=mu.recorded;
    if(v->type==V_LOOP){
        v->rate=rate;
        if(!v->rev && !v->half){
            br_copy_frames(pcm,H+2*move(v->s,oo),BR_BLOCK);
            oo+=(br_s32)BR_BLOCK;
        }else for(j=0;j<(br_s32)BR_BLOCK;j++,oo++){
            br_s32 step=v->half?oo>>1:oo,*d=pcm+2*j;
            br_u32 at=v->rev?move(v->s,v->l-1-step):move(v->s,step);
            const br_s32 *a=H+2*at;
            if(!(v->half && (oo&1))){d[0]=a[0];d[1]=a[1];}
            else{
                const br_s32 *b=H+2*(v->rev?back(at,1):wrap(at+1));
                br_s32 al=a[0]>>10,ar=a[1]>>10;
                d[0]=(al+(((b[0]>>10)-al)>>1))*1024;
                d[1]=(ar+(((b[1]>>10)-ar)>>1))*1024;
            }
        }
        v->o=v->pi=oo;v->pf=0;v->plen=v->l;
    }else{
        br_u32 pos=v->pos,frac=v->frac,sp=(br_u32)v->speed;
        for(j=0;j<(br_s32)BR_BLOCK;j++){
            br_s32 *d=pcm+2*j,f=(br_s32)(frac>>7);
            const br_s32 *a=H+2*pos;
            if(!f){d[0]=a[0];d[1]=a[1];}
            else{
                const br_s32 *b=H+2*wrap(pos+1);
                br_s32 al=a[0]>>10,ar=a[1]>>10;
                d[0]=(al+((((b[0]>>10)-al)*f)>>9))*1024;
                d[1]=(ar+((((b[1]>>10)-ar)*f)>>9))*1024;
            }
            frac+=sp;
            pos=wrap(pos+(frac>>16));
            frac&=0xffffu;
        }
        v->pos=pos;v->frac=frac;
    }
    mu.last_l=mu.out_l=pcm[2*BR_BLOCK-2];mu.last_r=mu.out_r=pcm[2*BR_BLOCK-1];
    mu.ph-=(br_s32)BR_BLOCK;
    return writes;
}
#endif
MU_COLD static int block_work(struct br_engine *ring,br_s32 *pcm,int native,br_u32 phase,br_u32 tempo);
#ifdef MU_COUNT_STEADY
br_u32 mu_steady_hits;          /* tests: blocks steady() or steady.s did */
#endif
MU_GLUE int mu_block(struct br_engine *ring,br_s32 *pcm,int native,br_u32 phase,br_u32 tempo)
{
    br_s32 r;
#ifndef MU_FRAME_BY_FRAME
    r=STEADY(ring,pcm,native,phase,tempo);
    if(r>=0){
#ifdef MU_COUNT_STEADY
        mu_steady_hits++;
#endif
        return (int)r;
    }
#endif
    r=block_work(ring,pcm,native,phase,tempo);
#ifndef MU_FRAME_BY_FRAME
    mu.sready=steady_ready();
#endif
    return (int)r;
}
MU_COLD static int block_work(struct br_engine *ring,br_s32 *pcm,int native,br_u32 phase,br_u32 tempo)
{
    br_u32 keys=mu.keys,w;
    br_s32 i,at=BR_BLOCK,now=0,delta,writes;
    H=ring->history;
    wp=ring->write;
    if(MU_RARELY((br_s32)tempo!=mu.t)){    /* the tempo changed: a 16th's frames */
        mu.t=tempo<3600 || tempo>36000?14400:(br_s32)tempo;
        mu.l16=86400000/mu.t;
    }
    delta=2*mu.t;
    if(!MU_RARELY(phase==BR_GRID_FREE)){    /* playing: the next 16th from the grid */
        br_u32 p=phase%U16TH;
        mu.ph=p?(br_s32)(((U16TH-p)*BR_BLOCK+(br_u32)delta-1)/(br_u32)delta):0;
        mu.gnext=(br_s32)(phase/U16TH)+(p?1:0);
    }else{                      /* stopped: changes at once; 16ths of the tempo from wherever */
        if(mu.ph>=mu.l16)mu.ph=mu.l16-1;
        mu.gnext=mu.g16+1;
        w=want_now(keys);
        if(w!=mu.applied && (native || frozen_kind(w)))now=1;
    }
    if(MU_RARELY(mu.ph<(br_s32)BR_BLOCK))at=mu.ph;
    /* The ring records the native mix unless a frozen voice plays (or one
       still fades out under LIVE): a voice that reads behind the writes
       (HALF TIME, a tape start, REV's beat) needs it from the frame it
       starts, also when it starts in this block or fades in over a frozen
       one. */
    writes=native && !(frozen(&mu.cur) || (mu.xf && frozen(&mu.old) && mu.cur.type==V_LIVE));
    if(MU_RARELY(native && !writes && (now || at<(br_s32)BR_BLOCK))){
        w=want_now(keys);
        if(w!=mu.applied && (w&15u)!=C_LIVE && !frozen_kind(w))writes=1;
    }
    if(writes)capture(ring,pcm);
    else mu.gap=1;
    valid=mu.recorded;
    if(MU_RARELY(!mu.applied && !mu.xf && !mu.w && !now && (at>=(br_s32)BR_BLOCK || !want_now(keys)))){
        if(at<(br_s32)BR_BLOCK)mu.n16++;
        mu.ph=at<(br_s32)BR_BLOCK?mu.l16+at-(br_s32)BR_BLOCK:mu.ph-(br_s32)BR_BLOCK;
        return writes;          /* live: the native mix as it came */
    }
    knobs_block();
#ifndef MU_FRAME_BY_FRAME
    if(MU_RARELY(now))start(want_now(keys));
    if(at>0)run_frames(pcm,at<(br_s32)BR_BLOCK?at:(br_s32)BR_BLOCK,native,writes);
    if(MU_RARELY(at<(br_s32)BR_BLOCK)){
        sixteenth(keys,native);
        run_frames(pcm+2*at,(br_s32)BR_BLOCK-at,native,writes);
    }
#else
    for(i=0;i<(br_s32)BR_BLOCK;i++){
        br_s32 *in=pcm+2*i,l,r,dl=in[0],dr=in[1];
        if(now && i==0)start(want_now(keys));
        if(i==at)sixteenth(keys,native);
        voice(&mu.cur,in,&l,&r);
        if(mu.xf){
            br_s32 a,b,k=MU_XF-mu.xf;
            voice(&mu.old,in,&a,&b);
            l=a+((((l>>9)-(a>>9))*k)<<3);
            r=b+((((r>>9)-(b>>9))*k)<<3);
            mu.xf--;
        }
        if(mu.edge){
            br_s32 k=MU_XF-mu.edge--;
            l=mu.e_l+((((l>>9)-(mu.e_l>>9))*k)<<3);
            r=mu.e_r+((((r>>9)-(mu.e_r>>9))*k)<<3);
        }
        mu.last_l=l;mu.last_r=r;
        if(writes)wp=wrap(wp+1);
        if(mu.cur.type!=V_LIVE){
            if(mu.w<MU_XF){
                if(!mu.w){      /* the effect comes in: the filter starts at the signal, as above */
                    mu.f_l=mu.b_filt<0?l>>16:0;mu.f_r=mu.b_filt<0?r>>16:0;mu.h_n=0;
                }
                mu.w++;
            }
        }else if(mu.w)mu.w--;
        if(!mu.w){
            if(mu.cur.type==V_LIVE && !mu.xf)continue;     /* the input as it came */
        }else{
            if(mu.b_bits){      /* CRUSH: fewer bits, held longer */
                if(--mu.h_n<=0){
                    br_u32 mask=~((1u<<(16+mu.b_bits))-1u);
                    mu.h_n=mu.b_hold;
                    mu.h_l=(br_s32)((br_u32)l&mask);mu.h_r=(br_s32)((br_u32)r&mask);
                }
                l=mu.h_l;r=mu.h_r;
            }
            if(mu.b_filt){      /* FILTER: one pole, low or high, at 16 bits */
                br_s32 x=l>>16,y=r>>16;
                mu.f_l+=((x-mu.f_l)*mu.b_fa)>>14;
                mu.f_r+=((y-mu.f_r)*mu.b_fa)>>14;
                if(mu.b_filt<0){x=mu.f_l;y=mu.f_r;}
                else{x-=mu.f_l;y-=mu.f_r;}
                if(x>32767)x=32767;
                if(x<-32768)x=-32768;
                if(y>32767)y=32767;
                if(y<-32768)y=-32768;
                l=x*65536;r=y*65536;
            }
            if(mu.w!=MU_XF || mu.b_mix!=100){   /* MIX, and the ramp in and out */
                br_s32 g=mu.w==MU_XF?mu.b_mixg:mu.w*mu.b_mix/100;   /* 0..64 */
                if(!native)g=64;
                l=dl+((((l>>9)-(dl>>9))*g)<<3);
                r=dr+((((r>>9)-(dr>>9))*g)<<3);
            }
        }
        in[0]=l;in[1]=r;
    }
#endif
    for(i=0;mu.o_n && i<(br_s32)BR_BLOCK;i++){     /* after a knob reset: out of the last frame */
        br_s32 *o=pcm+2*i,k=MU_XF-mu.o_n--;
        o[0]=mu.o_l+((((o[0]>>9)-(mu.o_l>>9))*k)<<3);
        o[1]=mu.o_r+((((o[1]>>9)-(mu.o_r>>9))*k)<<3);
    }
    mu.out_l=pcm[2*BR_BLOCK-2];mu.out_r=pcm[2*BR_BLOCK-1];
    mu.ph=at<(br_s32)BR_BLOCK?mu.l16+at-(br_s32)BR_BLOCK:mu.ph-(br_s32)BR_BLOCK;
    return writes;
}
