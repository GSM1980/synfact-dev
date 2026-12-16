/* SPDX-License-Identifier: GPL-2.0-or-later
 * 128-step editing prototype (test only, never in a release bank). OS 1.42.
 *
 * Steps 3 and 4a of the work order in docs/SEQ-128-STEPS-FEASIBILITY.md,
 * with no setting: with the module in the bank, a track of the playing
 * pattern can be 65..128 steps long, set in the scale menu, and its steps
 * 65..128 are edited on pages 5..8 with the stock editor. Every pattern keeps
 * its own steps 65..128 in MAIN DDR across pattern changes; nothing is saved
 * to the eMMC yet (step 4b), so they are lost when the unit is switched off.
 * The stock image (what the stock keeps and saves) only ever holds steps
 * 1..64.
 *
 * Halves. Steps 1..64 of a track are half 0, steps 65..128 half 1. Each half
 * is a whole pattern's worth of the track (its step arrays and its lock
 * rows), kept either in the live pattern or in the shadow S, a second
 * pattern image. The live pattern holds the half the UI shows: on pages 5..8
 * (bank 1) every 128 track is swapped. seq128_route[2t+h] tells the
 * sequencer where half h is; a swap goes through a third image T, so the
 * sequencer always finds a whole half (swap()).
 *
 * Patterns. A table (the third shadow's room) gives each pattern the length
 * each track asks for and the slot that keeps its steps 65..128. S holds the
 * playing pattern's: loaded from the slots when the pattern starts, put back
 * when it ends. A track gets a slot the first time it goes past 64 (its
 * steps 1..64, with their locks, are the start) and keeps it: back to 64 or
 * less, then past 64 again, finds its steps 65..128 as they were.
 *
 * The scale menu goes on past 64 in per-track mode with a master length of
 * INF or a multiple of 128; its PAGE steps 16..128 and it reads length/128.
 * PAGE steps through the pages a track has, PAGE+TRIG 1..8 jumps to one. In
 * grid recording the PAGE key's LED is lit red on pages 5..8 and blinks
 * while the other half plays, and the playhead shows only in the half shown;
 * otherwise the LEDs follow the playing page and the PAGE key's LED is lit
 * white while steps 65..128 play. sites.s says what each code site replaces:
 * the UI's go in at the first UI tick, over stock bytes only, and stay; the
 * sequencer's (the ones Playhead also uses) are in only while the playing
 * pattern has a track past 64.
 */
#include <syntakt/modules.h>
#include <syntakt/host.h>
#include <syntakt/high-ram.h>
typedef unsigned int u32;typedef unsigned short u16;typedef unsigned char u8;

#define fw_app ((void *(*)(void))0x4016e9c8u)
#define fw_model ((void *(*)(void *))0x40018458u)        /* the UI's sequencer view */
#define fw_track ((int (*)(void *))0x4001ff74u)          /* its active track */
#define fw_page ((int (*)(void *))0x40020172u)           /* its page */
#define fw_set_page ((void (*)(void *,int))0x40022a10u)
#define fw_pattern_slot ((void *(*)(void *))0x40019000u)
#define fw_pattern_obj ((void *(*)(void *))0x40016056u)
#define fw_led ((void (*)(u32,u32,u32,u32))0x4000828au)  /* (manager, LED, on, palette) */
#define PATTERN_NOW (*(volatile u32 *)0x43bd8430u)
#define STEP_AT 0x43bd83fcu             /* step[t]: the step a track plays next */
#define LAST_AT 0x43bd8416u             /* last[t]: the step it plays */
#define LOOP_AT 0x43bd853cu             /* loop[t]: the Page Loop / A:B count */
#define PATTERNS 0x40a39b34u
#define PATTERN_SIZE 0x2138cu
#define TRACK_SIZE 0x499u
#define LOCKS_AT 0x3bc5u                /* 13 lock areas of 2447h: 64 rows of 144, 71 lane flags */
#define LOCKS_SIZE 0x2447u
#define HEADER_AT 0x21360u
#define S ((u8 *)ST_HIGH_RAM_SEQ128)
#define T (S+PATTERN_SIZE)
#define NONE 0xffffu
struct pat {u8 want[12];u16 slot[12];};  /* per pattern: the length asked for (0: 64 or less), the slot */
#define PATS ((struct pat *)(T+((PATTERN_SIZE+3u)&~3u)))
#define SLOT_SIZE 0x2848u               /* 3C0h + 40h block bytes, 2447h lock bytes, rounded */
#define SLOTS 425u
#define SLOT(s) ((u8 *)ST_HIGH_RAM_SEQ128_SLOTS+SLOT_SIZE*(s))
#define BLOCK(p,t) ((u8 *)(p)+TRACK_SIZE*(t))
#define LOCKS(p,t) ((u8 *)(p)+LOCKS_AT+LOCKS_SIZE*(t))
#define PAGE_KEY_LED 24u
#define PAL_RED 38u                     /* the page LEDs' bright palette, red on PAGE */
#define PAL_WHITE 20u                   /* as Perf FX's arrows */

extern void seq128_advance(void),seq128_pick(void),seq128_shown(void),seq128_page_key(void),seq128_page_trig(void),
    seq128_led_view(void),seq128_led_play(void),seq128_len_get_entry(void),seq128_len_set_entry(void),
    seq128_mirror_entry(void),seq128_update_call(void),seq128_compress_call(void),
    seq128_encode_call(void),seq128_decode_call(void),seq128_decode_pc(void),
    seq128_len_page_entry(void),seq128_len_text(void),seq128_powerdown_stub(void),
    seq128_sync(void);
extern u32 seq128_lock(void);
extern void seq128_unlock(u32),seq128_code16(u32,u32);

/* The step service (seqstep-st, mods/seqstep-st/seq-direction.h) holds the
 * five sequencer sites Playhead uses too: it plays a track's order over its
 * length here, then hands seq128_pick the step for its half. */
extern volatile u32 st_steps_pattern,st_steps_half,st_steps_shown;
extern volatile u8 st_steps_len[16];
extern u32 st_steps_use_halves(u32 on),st_steps_played(u32 t);
#define seq128_pattern st_steps_pattern
#define seq128_len st_steps_len
/* Read by sites.s. */
volatile u32 seq128_route[24];
u8 seq128_live_half[12];
u32 seq128_grid;                        /* the object 400c2f02 reads (grid recording) */
#define GRID_LAST ((volatile u8 *)0x443dabfcu)   /* 400c2f12's last reading of it */

static u32 ui_in,seq_in,tried,bank,saved_bank,entered,swaps;

/* ---- the sites: the sequencer's first (SEQ_SITES, SEQ_CONTEXTS), then the UI's ---- */
enum {JMP,CALL};
#define SEQ_SITES 1u
#define SEQ_CONTEXTS 1u
#define SITES 20u
static const struct site {u32 at;u8 kind,words;u16 stock[4];void (*stub)(void);} sites[SITES]={
    {0x4008d178u,JMP,3,{0x1232u,0x1800u,0x660cu},seq128_advance},
    {0x400404aeu,JMP,3,{0x2f2au,0x0080u,0x4eb9u},seq128_page_key},
    {0x400400aau,JMP,3,{0xb282u,0x6f1eu,0x2f02u},seq128_page_trig},
    {0x4003f324u,JMP,3,{0x7203u,0x4287u,0xcc81u},seq128_led_view},
    {0x40036f92u,JMP,4,{0x4286u,0x49f9u,0x4000u,0x8366u},seq128_led_play},
    {0x400d30f0u,JMP,4,{0x4fefu,0xfff0u,0x48d7u,0x1c04u},seq128_len_get_entry},
    {0x400d317au,JMP,4,{0x4fefu,0xffd4u,0x48d7u,0x7cfcu},seq128_len_set_entry},
    {0x400d351au,JMP,3,{0xd082u,0x4a82u,0x6f1au},seq128_len_page_entry},
    {0x400d3d66u,JMP,3,{0x4879u,0x4025u,0x0cb8u},seq128_len_text},
    {0x400a7e1au,JMP,4,{0x4fefu,0xffd4u,0x48d7u,0x7cfcu},seq128_mirror_entry},
    {0x40017870u,CALL,3,{0x4eb9u,0x400au,0x82f4u},seq128_update_call},
    {0x4001788au,CALL,3,{0x4eb9u,0x400au,0x8192u},seq128_compress_call},
    {0x400154c4u,CALL,3,{0x4eb9u,0x400au,0x8264u},seq128_encode_call},
    {0x400161b2u,CALL,3,{0x4eb9u,0x400au,0x8264u},seq128_encode_call},
    {0x4001a3f6u,CALL,3,{0x4eb9u,0x400au,0x8264u},seq128_encode_call},
    {0x400b0c30u,CALL,3,{0x4eb9u,0x400au,0x8264u},seq128_encode_call},
    {0x400b0e72u,CALL,3,{0x4eb9u,0x400au,0x8264u},seq128_encode_call},
    {0x40019e38u,CALL,3,{0x4eb9u,0x400au,0x80c0u},seq128_decode_call},
    {0x400aeea2u,JMP,4,{0x4ebau,0x921cu,0x486au,0x5c00u},seq128_decode_pc},
    {0x400bd3fau,JMP,3,{0x223cu,0xf0f0u,0xf0f0u},seq128_powerdown_stub}};
/* The code the stubs rely on (registers, returns, stack), stock in OS 1.42. */
#define CONTEXTS 12u
static const struct {u32 from,to,crc;} contexts[CONTEXTS]={
    {0x4008d14cu,0x4008d1c8u,0x1e3516f3u},     /* the advance */
    {0x400404aeu,0x400404ceu,0x98ca1b95u},     /* PAGE */
    {0x40040070u,0x400400ccu,0xdb2dc410u},     /* PAGE+TRIG */
    {0x4003f2a0u,0x4003f384u,0x36014030u},     /* the view's page LEDs */
    {0x40036f60u,0x40036fd6u,0xb2c8e305u},     /* the other page LEDs */
    {0x400d30f0u,0x400d31d6u,0x2e713b69u},     /* the scale menu's length */
    {0x400d34dcu,0x400d356cu,0xb975352au},     /* the scale menu's encoder and PAGE */
    {0x400d3d48u,0x400d3d86u,0xd3823547u},     /* its LENGTH text */
    {0x400a7e1au,0x400a7e50u,0x964400b8u},     /* the track mirror */
    {0x40017852u,0x40017898u,0x64941f6fu},     /* the lane update and compress calls */
    {0x400aee98u,0x400aeeaeu,0x00fb45c3u},     /* the pattern decode (pc-relative) */
    {0x400bd3deu,0x400bd40cu,0x981a4423u}};    /* the power-off save's last chunk */
static u32 be16(u32 at){return (u32)((const volatile u8 *)at)[0]<<8|((const volatile u8 *)at)[1];}
static u32 crc32(u32 at,u32 end)
{
    u32 c=0xffffffffu,j;
    for(;at<end;at++){
        c^=*(const volatile u8 *)at;
        for(j=0;j<8;j++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);
    }
    return ~c;
}
static u32 stock_code(u32 seq)
{
    u32 i,k,a=seq?0:SEQ_SITES,b=seq?SEQ_SITES:SITES,c=seq?0:SEQ_CONTEXTS,d=seq?SEQ_CONTEXTS:CONTEXTS;
    for(i=a;i<b;i++)for(k=0;k<sites[i].words;k++)if(be16(sites[i].at+2*k)!=sites[i].stock[k])return 0;
    for(i=c;i<d;i++)if(crc32(contexts[i].from,contexts[i].to)!=contexts[i].crc)return 0;
    return 1;
}
static void patch(u32 seq,u32 in)
{
    u32 i,k,w,at,sr=seq128_lock();
    for(i=seq?0:SEQ_SITES;i<(seq?SEQ_SITES:SITES);i++){
        at=sites[i].at;w=(u32)sites[i].stub;
        if(!in)for(k=0;k<sites[i].words;k++)seq128_code16(at+2*k,sites[i].stock[k]);
        else if(sites[i].kind==CALL){seq128_code16(at+2,w>>16);seq128_code16(at+4,w&0xffffu);}
        else{
            seq128_code16(at+2,w>>16);seq128_code16(at+4,w&0xffffu);
            seq128_code16(at,0x4ef9u);         /* jmp abs.l, written after its address */
            if(sites[i].words==4)seq128_code16(at+6,0x4e71u);
        }
    }
    seq128_sync();
    seq128_unlock(sr);
}
/* The sequencer's sites: in while the playing pattern has a track past 64.
 * The advance is ours; the five step sites are the service's, shared with
 * Playhead, which keeps them in while either of us wants them. */
static u32 seq_sites(u32 in)
{
    if(in==seq_in)return 1;
    if(in){
        if(!stock_code(1))return 0;
        st_steps_half=(u32)seq128_pick;st_steps_shown=(u32)seq128_shown;
        if(st_steps_use_halves(1))return 0;   /* the step sites are not stock */
        patch(1,1);
    }else{patch(1,0);st_steps_use_halves(0);}
    seq_in=in;
    return 1;
}

/* ---- copies: L, S and T share their alignment, so most goes by longs ---- */
static void copy(u8 *d,const u8 *s,u32 n)
{
    while(n && ((u32)d&3u)){*d++=*s++;n--;}
    if(!(((u32)s)&3u)){
        u32 *dl=(u32 *)d;const u32 *sl=(const u32 *)s;
        for(;n>=4;n-=4)*dl++=*sl++;
        d=(u8 *)dl;s=(const u8 *)sl;
    }
    while(n--)*d++=*s++;
}
static void half_copy(u8 *d,const u8 *s,u32 t)     /* one half of track t */
{
    copy(BLOCK(d,t),BLOCK(s,t),0x3c0u);
    copy(BLOCK(d,t)+0x3d8u,BLOCK(s,t)+0x3d8u,0x40u);
    copy(LOCKS(d,t),LOCKS(s,t),LOCKS_SIZE);
}
static void shared_copy(u8 *d,const u8 *s,u32 t)   /* track t's settings, as the sequencer reads them */
{
    copy(BLOCK(d,t)+0x3c0u,BLOCK(s,t)+0x3c0u,0x18u);
    copy(BLOCK(d,t)+0x418u,BLOCK(s,t)+0x418u,TRACK_SIZE-0x418u);
    copy(d+0x3b6du,s+0x3b6du,LOCKS_AT-0x3b6du);
    copy(d+HEADER_AT,s+HEADER_AT,PATTERN_SIZE-HEADER_AT);
}
static void route(u32 t,u32 h,const u8 *img){seq128_route[2*t+h]=(u32)img;}   /* one store */

/* Exchange the halves of track t between the live pattern and S. At every
 * moment each half the sequencer can be sent to is whole: half a goes to T
 * first, the live pattern takes half b, S takes half a. */
static volatile u32 moving;             /* the halves are on their way: the power-off keeps off */
static void swap(u32 t)
{
    u8 *L=(u8 *)seq128_pattern;u32 a=seq128_live_half[t],b=a^1u;
    moving++;
    shared_copy(T,L,t);
    half_copy(T,L,t);route(t,a,T);
    half_copy(L,S,t);route(t,b,L);
    half_copy(S,T,t);route(t,a,S);
    seq128_live_half[t]=(u8)b;swaps++;
    moving--;
}
static void bank_set(u32 h)
{
    u32 t;
    for(t=0;t<12;t++)if(seq128_len[t] && seq128_live_half[t]!=h)swap(t);
    bank=h;
}
static u32 swapped_any(void)
{
    u32 t;
    for(t=0;t<12;t++)if(seq128_live_half[t])return 1;
    return 0;
}
static void back_to_64(u32 at,u32 t){volatile u8 *c=(volatile u8 *)at+t;if(*c>=64 && *c<128)*c=(u8)(*c-64);}
/* S holds steps 65..128 of every track of the pattern that has a slot. */
static void track_on(u32 t,u32 len)
{
    u8 *L=(u8 *)seq128_pattern;
    shared_copy(S,L,t);
    seq128_live_half[t]=0;route(t,1,S);route(t,0,L);
    seq128_len[t]=(u8)len;
    if(bank)swap(t);
}
static void track_off(u32 t,u32 counters)
{
    u32 sr;
    if(seq128_live_half[t])swap(t);
    sr=seq128_lock();
    seq128_len[t]=0;
    if(counters){back_to_64(STEP_AT,t);back_to_64(LAST_AT,t);back_to_64(LOOP_AT,t);}
    route(t,0,0);route(t,1,0);
    seq128_unlock(sr);
}

/* ---- slots and the pattern table ---- */
static void slot_put(u32 s,const u8 *img,u32 t)
{
    copy(SLOT(s),BLOCK(img,t),0x3c0u);
    copy(SLOT(s)+0x3c0u,BLOCK(img,t)+0x3d8u,0x40u);
    copy(SLOT(s)+0x400u,LOCKS(img,t),LOCKS_SIZE);
}
static void slot_get(u8 *img,u32 t,u32 s)
{
    copy(BLOCK(img,t),SLOT(s),0x3c0u);
    copy(BLOCK(img,t)+0x3d8u,SLOT(s)+0x3c0u,0x40u);
    copy(LOCKS(img,t),SLOT(s)+0x400u,LOCKS_SIZE);
}
static u32 slot_new(void)
{
    u32 used[(SLOTS+31u)/32u],k,t,s;
    for(k=0;k<(SLOTS+31u)/32u;k++)used[k]=0;
    for(k=0;k<128;k++)for(t=0;t<12;t++)if((s=PATS[k].slot[t])<SLOTS)used[s/32u]|=1u<<(s%32u);
    for(s=0;s<SLOTS;s++)if(!(used[s/32u]&(1u<<(s%32u))))return s;
    return NONE;
}
static void table_clear(void)
{
    u32 k,t;
    for(k=0;k<128;k++)for(t=0;t<12;t++){PATS[k].want[t]=0;PATS[k].slot[t]=NONE;}
}
static u32 index_of(u32 p){return (p-PATTERNS)/PATTERN_SIZE;}
static u32 a_pattern(u32 p){return p>=PATTERNS && p<PATTERNS+128*PATTERN_SIZE && !((p-PATTERNS)%PATTERN_SIZE);}

/* ---- what the UI edits ---- */
static u32 edited(void **model,u32 *t)
{
    void *app=fw_app(),*po;u32 hdr;
    *model=fw_model(app);*t=(u32)fw_track(*model);
    po=fw_pattern_obj(fw_pattern_slot(app));
    hdr=(u32)(*(void *(**)(void *))(*(u32 *)po+40u))(po);
    return hdr-HEADER_AT;
}
static u32 per_track(u32 p){return ((const u8 *)p)[0x21379];}
static int s16(const u8 *p){return (short)((u16)p[0]<<8|p[1]);}
static u32 can(u32 p)                   /* per-track mode, master length INF or a multiple of 128 */
{
    int master=s16((const u8 *)p+0x21374);
    return per_track(p) && (master<=1 || !(master%128));
}
static u32 mine(u32 *t)                 /* the active track, of the playing pattern, may go past 64 */
{
    void *model;u32 p;
    if(!seq128_pattern)return 0;
    p=edited(&model,t);
    return p==seq128_pattern && *t<12 && can(p);
}
static u32 active(void *model,u32 *t)  /* a 128 track is the active one */
{
    if(!mine(t))return 0;
    if(model)*t=(u32)fw_track(model);
    return *t<12 && seq128_len[*t];
}
static u32 pages(u32 t){return (seq128_len[t]+15u)/16u;}
static void show(void *model,u32 vp)
{
    if(vp/4u!=bank)bank_set(vp/4u);
    fw_set_page(model,(int)(vp%4u));
}

/* ---- called from sites.s ---- */
u32 seq128_len_get(void *menu)
{
    u32 t;(void)menu;
    return mine(&t) && seq128_len[t] ? seq128_len[t] : 0;
}
/* What the table asks, for the playing pattern: a track whose length is
 * past 64 plays and shows 128 steps while the pattern allows it and the
 * sequencer's sites are free. */
static void apply(void)
{
    u8 *L=(u8 *)seq128_pattern;struct pat *e=&PATS[index_of((u32)L)];
    u32 t,ok=can((u32)L),any=0,w;
    for(t=0;t<12;t++)if(ok && e->want[t])any=1;
    if(any && !seq_sites(1))ok=0;
    for(t=0;t<12;t++){
        w=ok?e->want[t]:0u;
        if(w && !seq128_len[t])track_on(t,w);
        else if(!w && seq128_len[t])track_off(t,1);
        else if(w)seq128_len[t]=(u8)w;
    }
    if(!ok || !any)seq_sites(0);
}
int seq128_len_set(void *menu,int value)
{
    u32 t,s;struct pat *e;(void)menu;
    if(!mine(&t))return value;
    e=&PATS[index_of(seq128_pattern)];
    if(value>64){
        if(value>128)value=128;
        if(e->slot[t]==NONE){           /* the first time: steps 1..64 start steps 65..128 */
            if((s=slot_new())==NONE)return value;
            half_copy(S,(const u8 *)seq128_pattern,t);
            slot_put(s,S,t);e->slot[t]=(u16)s;
        }
        e->want[t]=(u8)value;apply();
        if(seq128_len[t])return 64;
        e->want[t]=0;                   /* the sites are taken: the stock's 64 */
        return value;
    }
    e->want[t]=0;apply();
    return value;
}
/* The scale menu's PAGE: 16, 32 .. 128 and round, instead of 16 .. 64. */
int seq128_len_page(int length,int delta)
{
    u32 t;int v;
    if(!mine(&t))return 0;
    if(delta>0){v=(length/16+1)*16;if(v>128)v=16;}
    else{v=(length-1)/16*16;if(v<16)v=128;}
    return v;
}
/* Its LENGTH reads length/128 where the track may go past 64. */
u32 seq128_len_shown(int length){u32 t;(void)length;return mine(&t);}
u32 seq128_page_next(void *model)
{
    u32 t;
    if(!active(model,&t))return 0;
    show(model,(bank*4u+(u32)fw_page(model)+1u)%pages(t));
    return 1;
}
u32 seq128_page_jump(void *model,u32 trig)
{
    u32 t;
    if(trig>=8 || !active(model,&t) || trig>=pages(t))return 0;
    show(model,trig);
    return 1;
}
static u32 half_playing(u32 t){u32 s=st_steps_played(t);return s>=64 && s<128;}   /* in its order */
static u32 grid(void)
{
    volatile u8 *g=(volatile u8 *)seq128_grid;
    return g ? g[353] && g[360] : *GRID_LAST;
}
/* Grid recording: the page LEDs show the page the track plays only in the
 * half the UI shows; the PAGE key's LED is lit on pages 5..8 and blinks
 * while the other half plays. */
static int leds(u32 t,u32 mgr,int playing,u32 phase)
{
    u32 other=playing>=0 && half_playing(t)!=bank;
    fw_led(mgr,PAGE_KEY_LED,other?(phase&3u)<=1u:bank,PAL_RED);
    return other?-1:playing;
}
int seq128_led_model(void *model,u32 mgr,int playing,u32 step)
{
    u32 t;
    if(!active(model,&t))return playing;
    return leds(t,mgr,playing,step);
}
/* The loop that runs playing: in grid recording as above; otherwise the
 * LEDs follow the playing page, whatever its half, and the PAGE key's LED
 * is lit white while steps 65..128 play. */
int seq128_led_track(u32 track,u32 mgr,int playing,u32 phase)
{
    u32 t;
    if(!active(0,&t) || t!=track)return playing;
    if(grid())return leds(t,mgr,playing,phase);
    fw_led(mgr,PAGE_KEY_LED,playing>=0 && half_playing(t),PAL_WHITE);
    return playing;
}
u32 seq128_mirror_src(u32 src)
{
    u8 *L=(u8 *)seq128_pattern;u32 t;
    if(!L || src<(u32)L || src>=(u32)BLOCK(L,12))return src;
    t=(src-(u32)L)/TRACK_SIZE;
    if(src!=(u32)BLOCK(L,t) || !seq128_live_half[t])return src;
    copy(BLOCK(S,t)+0x3c0u,BLOCK(L,t)+0x3c0u,0x18u);   /* the settings the mirror writes */
    return (u32)BLOCK(S,t);
}
u32 seq128_pattern_check(u32 p){return seq128_pattern && p==seq128_pattern && swapped_any() ? 2 : 0;}
u32 seq128_matrix_check(u32 m){return seq128_pattern_check(m-LOCKS_AT);}
u32 seq128_update_check(u32 t,u32 m)
{
    if(!seq128_pattern || m-LOCKS_AT!=seq128_pattern)return 0;
    if(t<12 && seq128_live_half[t])return 1;    /* a lane of steps 65..128: not in the image */
    return swapped_any() ? 2 : 0;
}
u32 seq128_decode_check(u32 p)
{
    if(seq128_pattern && p==seq128_pattern)bank_set(0);     /* steps 65..128 stay in S */
    return 0;
}
void seq128_enter(void){if(!entered++){saved_bank=bank;bank_set(0);}}
void seq128_leave(void){if(entered && !--entered)bank_set(saved_bank);}

/* ---- following the playing pattern ---- */
/* The pattern ends: steps 65..128 back to their slots. A counter past 64
 * goes on from the same step of the first half, as a stock track. */
static void pattern_leave(void)
{
    struct pat *e;u32 t;
    if(!seq128_pattern)return;
    moving++;
    bank_set(0);
    for(t=0;t<12;t++)if(seq128_len[t])track_off(t,1);
    e=&PATS[index_of(seq128_pattern)];
    for(t=0;t<12;t++)if(e->slot[t]!=NONE)slot_put(e->slot[t],S,t);
    seq128_pattern=0;
    moving--;
}
static void pattern_enter(u32 p)
{
    struct pat *e=&PATS[index_of(p)];u32 t;
    moving++;
    for(t=0;t<12;t++){
        seq128_live_half[t]=0;
        if(e->slot[t]!=NONE)slot_get(S,t,e->slot[t]);
    }
    bank=0;entered=0;swaps=0;seq128_grid=0;
    seq128_pattern=p;
    moving--;
}

/* ---- the working copy on the eMMC (step 4b) ----
 * The stock writes its state image at every power-off; its handler (400bcf7a)
 * then gets a hook (400bd3fa) for ours, with the same 32 KiB writer
 * (400bce58: a block number, a source). In the gap (docs/SEQ-128-STEPS-
 * FEASIBILITY.md), from ZONE: two table records, then two copies of every
 * slot, 32 KiB each. At power-off, each slot whose steps 65..128 differ from
 * its copy on the eMMC (by CRC) goes to its other copy, 31 at most (with the
 * table, 1 MiB); then the table, with each slot's copy and CRC, goes to the
 * record the last one is not in. A cut on the way leaves the last table and
 * the copies it names whole. At boot the newer valid table is read, and each
 * slot whose copy has its CRC. Nothing is written in the zone before one
 * scan has found it blank, or while it holds a table of ours. */
#define fw_chunk ((void (*)(u32,const void *))0x400bce58u)
#define ZONE 0x03500000u
#define CHUNK 0x8000u
#define TABLE_AT(i) (ZONE+CHUNK*(i))
#define DISK_SLOT(s,c) (ZONE+2u*CHUNK+CHUNK*(2u*(s)+(c)))
#define ZONE_END DISK_SLOT(SLOTS,0)
#define CAP 31u                         /* slots per power-off: 1 MiB with the table */
#define STAGE ((u8 *)PATS+0x2000u)      /* 32 KiB: a slot on its way, or a scan */
#define REC_MAGIC 0x53313238u           /* "S128" */
struct rec {u32 magic,version,seq,size;struct pat pats[128];u8 cur[SLOTS];u8 pad[3];u32 crc_of[SLOTS];u32 crc;};
#define REC ((struct rec *)(STAGE+CHUNK))   /* 32 KiB */
#define REC_BYTES ((sizeof(struct rec)+511u)&~511u)
#define SLOT_BYTES ((SLOT_SIZE+511u)&~511u)
enum {ZONE_UNKNOWN,ZONE_SCAN,ZONE_OURS,ZONE_NO};
static const struct st_machine_host_api *host;
static u32 zone,scan_at,seq,restored,wrote;
static u8 cur[SLOTS];
static u32 crc_of[SLOTS],crc_tab[256];
static void crc_init(void)
{
    u32 i,j,c;
    for(i=0;i<256;i++){c=i;for(j=0;j<8;j++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);crc_tab[i]=c;}
}
static u32 crc(const u8 *p,u32 n)
{
    u32 c=0xffffffffu;
    while(n--)c=crc_tab[(c^*p++)&0xffu]^(c>>8);
    return ~c;
}
static int card_read(u32 byte,u32 n,void *to)
{
    const struct st_storage_io *io=host?host->storage:0;
    if(!io || !io->read || !io->sectors || !io->sectors())return -1;
    return io->read(byte>>9,n,to);
}
static u32 rec_ok(const struct rec *r)
{
    u32 k,t;
    if(r->magic!=REC_MAGIC || r->version!=1u || r->size!=sizeof *r ||
       crc((const u8 *)r,(u32)((const u8 *)&r->crc-(const u8 *)r))!=r->crc)return 0;
    for(k=0;k<128;k++)for(t=0;t<12;t++)
        if(r->pats[k].want[t]>128u || (r->pats[k].slot[t]>=SLOTS && r->pats[k].slot[t]!=NONE))return 0;
    return 1;
}
/* First tick: the newer valid table, and the slots it names. */
static void restore(void)
{
    struct rec *r=REC;u32 i,k,t,s,best=2,got=0;
    restored=1;
    for(i=0;i<2;i++){
        if(card_read(TABLE_AT(i),REC_BYTES,STAGE) || !rec_ok((const struct rec *)STAGE))continue;
        if(best==2 || (int)(((const struct rec *)STAGE)->seq-r->seq)>0){copy((u8 *)r,STAGE,sizeof *r);best=i;}
    }
    if(best==2){zone=host && host->storage?ZONE_SCAN:ZONE_NO;scan_at=ZONE;return;}
    zone=ZONE_OURS;seq=r->seq;
    for(s=0;s<SLOTS;s++){cur[s]=r->cur[s]&1u;crc_of[s]=r->crc_of[s];}
    for(k=0;k<128;k++)for(t=0;t<12;t++){
        PATS[k].want[t]=r->pats[k].want[t];PATS[k].slot[t]=r->pats[k].slot[t];
        if((s=PATS[k].slot[t])==NONE)continue;
        if(!card_read(DISK_SLOT(s,cur[s]),SLOT_BYTES,STAGE) && crc(STAGE,SLOT_SIZE)==crc_of[s]){
            copy(SLOT(s),STAGE,SLOT_SIZE);got++;}
        else{PATS[k].want[t]=0;PATS[k].slot[t]=NONE;}   /* its copy is gone: steps 1..64 only */
    }
    (void)got;
}
static u32 blank(const u8 *p,u32 n)
{
    u32 i;u8 v=p[0];
    if(v && v!=0xffu)return 0;
    for(i=1;i<n;i++)if(p[i]!=v)return 0;
    return 1;
}
/* No table yet: the zone is ours only once every chunk of it reads blank. */
static void scan_tick(void)
{
    if(zone!=ZONE_SCAN)return;
    if(card_read(scan_at,CHUNK,STAGE) || !blank(STAGE,CHUNK)){zone=ZONE_NO;return;}
    scan_at+=CHUNK;
    if(scan_at>=ZONE_END){zone=ZONE_OURS;seq=0;}
}
/* Called by the power-off handler, interrupts masked, after the stock's
 * image: no allocation, no UI call. */
static void gather(void)                 /* the playing pattern's halves, wherever they are */
{
    u32 t;
    if(seq128_pattern && !moving){
        struct pat *e=&PATS[index_of(seq128_pattern)];
        for(t=0;t<12;t++)if(e->slot[t]!=NONE)
            slot_put(e->slot[t],seq128_live_half[t]?(const u8 *)seq128_pattern:S,t);
    }
}
void seq128_powerdown(void)
{
    struct rec *r=REC;u32 k,t,s,c,n=0;
    if(zone!=ZONE_OURS)return;
    gather();
    for(k=0;k<128;k++)for(t=0;t<12;t++){
        if((s=PATS[k].slot[t])>=SLOTS || n>=CAP)continue;
        c=crc(SLOT(s),SLOT_SIZE);
        if(c==crc_of[s])continue;
        copy(STAGE,SLOT(s),SLOT_SIZE);
        fw_chunk(DISK_SLOT(s,cur[s]^1u)>>9,STAGE);
        cur[s]^=1u;crc_of[s]=c;n++;
    }
    r->magic=REC_MAGIC;r->version=1;r->seq=++seq;r->size=sizeof *r;
    copy((u8 *)r->pats,(const u8 *)PATS,sizeof r->pats);
    for(s=0;s<SLOTS;s++){r->cur[s]=cur[s];r->crc_of[s]=crc_of[s];}
    r->pad[0]=r->pad[1]=r->pad[2]=0;
    r->crc=crc((const u8 *)r,(u32)((const u8 *)&r->crc-(const u8 *)r));
    fw_chunk(TABLE_AT(seq&1u)>>9,r);
    wrote=n+1u;
}
/* Every UI tick: the UI's sites in once; the playing pattern followed; S
 * follows the live pattern's settings; a view on a track that is not a 128
 * track goes back to pages 1..4. */
static void follow(void)
{
    void *model;u32 p,t;
    if(!ui_in){
        if(tried)return;
        tried=1;
        if(!stock_code(0) || !stock_code(1))return;
        patch(0,1);ui_in=1;
    }
    p=PATTERN_NOW;
    if(p!=seq128_pattern){pattern_leave();if(a_pattern(p))pattern_enter(p);}
    if(!seq128_pattern)return;
    apply();
    for(t=0;t<12;t++)if(seq128_len[t])shared_copy(S,(const u8 *)seq128_pattern,t);
    if(!bank)return;
    p=edited(&model,&t);
    if(p!=seq128_pattern || t>=12 || !seq128_len[t]){bank_set(0);return;}
    if(4u+(u32)fw_page(model)>=pages(t))fw_set_page(model,(int)((pages(t)-1u)%4u));
}

/* ---- events ---- */
/* ---- the project file (step 4c) ----
 * Core 2.17 (host API 28) tells providers after a project save {slot,
 * result} (40) and load {slot, 1} (41); NEW PROJECT is 27. Each of the 128
 * project slots has two copies of 640 KiB in the gap from PROJ_BASE: a
 * header sector (sequence, slot, payload size and CRC) and the payload: the
 * table, a CRC of each pattern's encoded steps 1..64 as saved, and each
 * track's steps 65..128, packed. A save writes the copy the newer valid one
 * is not in, payload first, header last. A load takes the newer valid copy;
 * a pattern whose steps 1..64 are not the ones it was saved with (the slot
 * saved without the module, cleared, pasted over) opens with 64 steps. A
 * copy is written only if it holds our header or reads blank. */
#define PROJ_BASE 0x05000000u
#define PROJ_STRIDE 0x140000u
#define PROJ_COPY 0xa0000u
#define PROJ_AT(slot,c) (PROJ_BASE+PROJ_STRIDE*(slot)+PROJ_COPY*(c))
#define FILE_BUF ((u8 *)ST_HIGH_RAM_SEQ128_FILE)
#define FILE_MAGIC 0x53313250u          /* "S12P" */
#define PROJECT_IMG ((const u8 *)0x40653514u)   /* the working project container */
#define ENCODED(k) (PROJECT_IMG+0x200u+0x5c00u*(k))
#define ENCODED_SIZE 0x5c00u
struct fhead {u32 magic,version,seq,slot,bytes,payload_crc,count,crc;};
struct fbody {struct pat pats[128];u32 print[128];};
u32 file_saves,file_loads,file_dropped,file_error;      /* read by the tests */
static int card_write(u32 byte,u32 n,const void *from)
{
    const struct st_storage_io *io=host?host->storage:0;
    if(!io || !io->write || !io->sectors || !io->sectors())return -1;
    return io->write(byte>>9,n,from);
}
/* PackBits: 0..127 n+1 literals, 128..255 n-125 copies of one byte (3..130). */
static u32 pack(const u8 *s,u32 n,u8 *d,u32 room)
{
    u32 i=0,o=0,r,l;
    while(i<n){
        for(r=1;i+r<n && r<130u && s[i+r]==s[i];r++);
        if(r>=3){if(o+2>room)return 0;d[o++]=(u8)(r+125u);d[o++]=s[i];i+=r;continue;}
        for(l=0;i+l<n && l<128u;l++)if(i+l+2<n && s[i+l]==s[i+l+1] && s[i+l]==s[i+l+2])break;
        if(o+1+l>room)return 0;
        d[o++]=(u8)(l-1u);copy(d+o,s+i,l);o+=l;i+=l;
    }
    return o;
}
static u32 unpack(const u8 *s,u32 n,u8 *d,u32 want)
{
    u32 i=0,o=0,c,r;
    while(i<n){
        c=s[i++];
        if(c<128u){r=c+1u;if(i+r>n || o+r>want)return 0;copy(d+o,s+i,r);i+=r;o+=r;}
        else{r=c-125u;if(i>=n || o+r>want)return 0;while(r--)d[o++]=s[i];i++;}
    }
    return o==want;
}
static u32 head_ok(const struct fhead *h,u32 slot)
{
    return h->magic==FILE_MAGIC && h->version==1u && h->slot==slot && h->bytes>=sizeof(struct fbody) &&
           h->bytes<=PROJ_COPY-512u && crc((const u8 *)h,(u32)((const u8 *)&h->crc-(const u8 *)h))==h->crc;
}
/* The newer valid copy's header in FILE_BUF; 2 if neither. */
static u32 newest(u32 slot,u32 *seq_out)
{
    u32 c,best=2,bs=0;struct fhead *h=(struct fhead *)FILE_BUF;
    for(c=0;c<2;c++){
        if(card_read(PROJ_AT(slot,c),512,FILE_BUF) || !head_ok(h,slot))continue;
        if(best==2 || (int)(h->seq-bs)>0){best=c;bs=h->seq;}
    }
    *seq_out=bs;
    return best;
}
/* Ours (our header, whole or not) or blank: may be written. */
static u32 writable(u32 at)
{
    u32 o;
    if(card_read(at,512,STAGE))return 0;
    if(((const struct fhead *)STAGE)->magic==FILE_MAGIC)return 1;
    for(o=0;o<PROJ_COPY;o+=CHUNK)if(card_read(at+o,CHUNK,STAGE) || !blank(STAGE,CHUNK))return 0;
    return 1;
}
static void save_project(u32 slot)
{
    struct fhead *h=(struct fhead *)FILE_BUF;struct fbody *b=(struct fbody *)(FILE_BUF+512u);
    u8 *p=(u8 *)(b+1),*end=FILE_BUF+PROJ_COPY;u32 k,t,s,n,count=0,c,last;
    if(slot>=128u)return;
    gather();
    c=newest(slot,&last);c=c==2?0:c^1u;
    if(!writable(PROJ_AT(slot,c))){file_error=1;return;}
    copy((u8 *)b->pats,(const u8 *)PATS,sizeof b->pats);
    for(k=0;k<128;k++){
        b->print[k]=0;
        for(t=0;t<12;t++)if(PATS[k].slot[t]<SLOTS){b->print[k]=crc(ENCODED(k),ENCODED_SIZE);break;}
        for(t=0;t<12;t++){
            if((s=PATS[k].slot[t])>=SLOTS)continue;
            n=end-p>8u?pack(SLOT(s),SLOT_SIZE,p+4,(u32)(end-p)-8u):0;
            if(!n){b->pats[k].slot[t]=NONE;b->pats[k].want[t]=0;file_dropped++;continue;}   /* no room */
            p[0]=(u8)(n>>24);p[1]=(u8)(n>>16);p[2]=(u8)(n>>8);p[3]=(u8)n;
            p+=4u+((n+3u)&~3u);count++;
        }
    }
    h->magic=FILE_MAGIC;h->version=1;h->seq=last+1u;h->slot=slot;
    h->bytes=(u32)(p-(FILE_BUF+512u));h->count=count;
    h->payload_crc=crc(FILE_BUF+512u,h->bytes);
    h->crc=crc((const u8 *)h,(u32)((const u8 *)&h->crc-(const u8 *)h));
    for(n=sizeof *h;n<512u;n++)FILE_BUF[n]=0;
    if(card_write(PROJ_AT(slot,c)+512u,(h->bytes+511u)&~511u,FILE_BUF+512u) ||
       card_write(PROJ_AT(slot,c),512,FILE_BUF)){file_error=2;return;}
    file_saves++;
}
/* The steps 65..128 of the project before go: no swap, the live patterns
 * are the new project's already. */
static void forget(void)
{
    u32 t,sr=seq128_lock();
    for(t=0;t<12;t++){
        if(seq128_len[t]){back_to_64(STEP_AT,t);back_to_64(LAST_AT,t);back_to_64(LOOP_AT,t);}
        seq128_len[t]=0;seq128_live_half[t]=0;route(t,0,0);route(t,1,0);
    }
    seq128_pattern=0;bank=0;entered=0;
    seq128_unlock(sr);
    table_clear();
}
static void load_project(u32 slot)
{
    struct fhead *h=(struct fhead *)FILE_BUF;struct fbody *b=(struct fbody *)(FILE_BUF+512u);
    const u8 *p=(const u8 *)(b+1),*end;u32 k,t,s,n,c,seqn,ok;
    forget();
    if(slot>=128u || (c=newest(slot,&seqn))==2)return;
    if(card_read(PROJ_AT(slot,c),512,FILE_BUF) ||
       card_read(PROJ_AT(slot,c)+512u,(h->bytes+511u)&~511u,FILE_BUF+512u) ||
       crc(FILE_BUF+512u,h->bytes)!=h->payload_crc){file_error=3;return;}
    end=FILE_BUF+512u+h->bytes;
    for(k=0;k<128;k++){
        ok=!b->print[k] || b->print[k]==crc(ENCODED(k),ENCODED_SIZE);
        for(t=0;t<12;t++){
            if(b->pats[k].slot[t]>=SLOTS)continue;
            if(end-p<4)return;
            n=(u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];
            if(n>(u32)(end-p)-4u)return;
            if(ok && (!b->pats[k].want[t] || (b->pats[k].want[t]>64u && b->pats[k].want[t]<=128u)) && (s=slot_new())!=NONE &&
               unpack(p+4,n,SLOT(s),SLOT_SIZE)){PATS[k].want[t]=b->pats[k].want[t];PATS[k].slot[t]=(u16)s;}
            else if(ok)file_dropped++;
            p+=4u+((n+3u)&~3u);
        }
    }
    file_loads++;
}
static int proto_query(u32 query,u32 *args,void *result,u32 *value)
{
    (void)result;(void)value;
    if(query==40u && args && (args[1]&255u))save_project(args[0]);
    else if(query==41u && args)load_project(args[0]);
    else if(query==27u && args && args[0]==(u32)PROJECT_IMG)forget();
    return 0;
}

static void proto_tick(void *ctrl)
{
    (void)ctrl;
    if(!restored)restore();
    scan_tick();
    follow();
}
static int proto_initialize(const struct st_smz_api *api)
{
    if(!api || !api->ui || api->ui->version<6)return 1;
    host=api->ui->host && api->ui->host->version>=12?api->ui->host:0;
    if(host && host->version>=28)host->parameter_provider(proto_query);   /* project save/load (4c) */
    crc_init();
    table_clear();                      /* MAIN DDR is not cleared at boot */
    return 0;
}
static const struct st_smz_subscription subscriptions[]={
    {ST_EV_TICK,(void (*)(void))proto_tick}};
const struct st_smz_module seq128_module={"SEQ 128",proto_initialize,subscriptions,1};
