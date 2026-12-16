/* SPDX-License-Identifier: GPL-2.0-or-later
 * 128-step editing prototype (test only, never in a release bank). OS 1.42.
 *
 * Step 3 of the work order in docs/SEQ-128-STEPS-FEASIBILITY.md: a track of
 * the playing pattern can be 65..128 steps long, set in the scale menu, and
 * its steps 65..128 are edited on pages 5..8 with the stock editor. Nothing
 * is saved: steps 65..128 live in RAM until 128 is turned off or the unit is
 * switched off, and the stock image (what the stock keeps and saves) only
 * ever holds steps 1..64.
 *
 * Halves. Steps 1..64 of a track are half 0, steps 65..128 half 1. Each half
 * is a whole pattern's worth of the track (its step arrays and its lock
 * rows), kept either in the live pattern or in the shadow S, a second
 * pattern image. The live pattern holds the half the UI shows: on pages 5..8
 * (bank 1) every 128 track is swapped. seq128_route[2t+h] tells the
 * sequencer where half h is; a swap goes through a third image T, so the
 * sequencer always finds a whole half (swap()).
 *
 * A SETTINGS row, SEQ 128, opens a list (the whole screen): UP/DOWN or ENC A
 * move, ENC B changes the value, YES acts, NO closes.
 *
 *  128     YES turns it on or off. On needs the playing pattern in per-track
 *          scale mode with a master length of INF or a multiple of 128.
 *  FILL    what steps 65..128 hold when 128 is turned on: COPY (steps 1..64,
 *          with their locks) or EMPTY (no trigs).
 *  STEP    the active track's length and the step it plays (1..128).
 *  BANK    the pages the UI shows (1-4 or 5-8) and the swaps made.
 *
 * With 128 on, the scale menu's length goes on past 64 for the active track
 * (per-track mode), its PAGE steps 16..128 and it reads length/128; PAGE
 * steps through the pages a track has, PAGE+TRIG 1..8
 * jumps to one. In grid recording the PAGE key's LED is lit on pages 5..8
 * and blinks while the other half plays, and the playhead shows only in the
 * half shown; otherwise the LEDs follow the playing page and the PAGE key's
 * LED is lit white while steps 65..128 play. sites.s says what each code site replaces. They go in,
 * over stock bytes only, when 128 is turned on and come out when it is
 * turned off.
 */
#include <syntakt/modules.h>
#include <syntakt/host.h>
#include <syntakt/high-ram.h>
typedef unsigned int u32;typedef unsigned short u16;typedef unsigned char u8;

#define fw_invalidate ((void (*)(void *))0x400ffe22u)
#define fw_fillrect ((void (*)(void *,int,int,int,int,unsigned int))0x400f7fb6u)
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
#define BLOCK(p,t) ((u8 *)(p)+TRACK_SIZE*(t))
#define LOCKS(p,t) ((u8 *)(p)+LOCKS_AT+LOCKS_SIZE*(t))
#define PAGE_KEY_LED 24u
#define PAL_RED 38u                     /* the page LEDs' bright palette, red on PAGE */
#define PAL_WHITE 20u                   /* as Perf FX's arrows */

#define LIST_LINES 10
#define KEY_YES 12
#define KEY_NO 13
#define KEY_UP 14
#define KEY_DOWN 15

extern void seq128_advance(void),seq128_trig_a(void),seq128_trig_b(void),seq128_trig_c(void),
    seq128_ui_copy(void),seq128_shown(void),seq128_page_key(void),seq128_page_trig(void),
    seq128_led_view(void),seq128_led_play(void),seq128_len_get_entry(void),seq128_len_set_entry(void),
    seq128_mirror_entry(void),seq128_update_call(void),seq128_compress_call(void),
    seq128_encode_call(void),seq128_decode_call(void),seq128_decode_pc(void),
    seq128_len_page_entry(void),seq128_len_text(void),
    seq128_label(void),seq128_sync(void);
extern u32 seq128_lock(void);
extern void seq128_unlock(u32),seq128_code16(u32,u32);

/* Read by sites.s. */
u32 seq128_pattern;
volatile u32 seq128_route[24];
u8 seq128_len[12],seq128_live_half[12];
u32 seq128_grid;                        /* the object 400c2f02 reads (grid recording) */
#define GRID_LAST ((volatile u8 *)0x443dabfcu)   /* 400c2f12's last reading of it */

static const struct st_machine_host_api *host;
static u32 open,cursor,top,dirty,swallowed,fill,on,error,bank,saved_bank,entered,swaps;

/* ---- the sites ---- */
enum {JMP,CALL};
#define SITES 24u
static const struct site {u32 at;u8 kind,words;u16 stock[4];void (*stub)(void);} sites[SITES]={
    {0x4008d178u,JMP,3,{0x1232u,0x1800u,0x660cu},seq128_advance},
    {0x4008cf78u,JMP,3,{0x2f05u,0x42a7u,0x7396u},seq128_trig_a},
    {0x4008cf8cu,JMP,3,{0x2f05u,0x42a7u,0x7396u},seq128_trig_b},
    {0x4008c27cu,JMP,3,{0x2f00u,0x2f08u,0x2f39u},seq128_trig_c},
    {0x4008d230u,JMP,3,{0x139eu,0x0800u,0x2247u},seq128_ui_copy},
    {0x4008b7beu,JMP,3,{0x41f9u,0x43bdu,0x8414u},seq128_shown},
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
    {0x400aeea2u,JMP,4,{0x4ebau,0x921cu,0x486au,0x5c00u},seq128_decode_pc}};
/* The code the stubs rely on (registers, returns, stack), stock in OS 1.42. */
#define CONTEXTS 15u
static const struct {u32 from,to,crc;} contexts[CONTEXTS]={
    {0x4008d14cu,0x4008d1c8u,0x1e3516f3u},     /* the advance */
    {0x4008cf72u,0x4008cfa4u,0xcc47c601u},     /* both trig pushes and calls */
    {0x4008c26au,0x4008c28eu,0xb810e12au},     /* the mid-pattern trig */
    {0x4008d1f8u,0x4008d24au,0x1be04482u},     /* the UI copy loop */
    {0x4008b7acu,0x4008b7cau,0xc43b9480u},     /* the step the LEDs show */
    {0x400404aeu,0x400404ceu,0x98ca1b95u},     /* PAGE */
    {0x40040070u,0x400400ccu,0xdb2dc410u},     /* PAGE+TRIG */
    {0x4003f2a0u,0x4003f384u,0x36014030u},     /* the view's page LEDs */
    {0x40036f60u,0x40036fd6u,0xb2c8e305u},     /* the other page LEDs */
    {0x400d30f0u,0x400d31d6u,0x2e713b69u},     /* the scale menu's length */
    {0x400d34dcu,0x400d356cu,0xb975352au},     /* the scale menu's encoder and PAGE */
    {0x400d3d48u,0x400d3d86u,0xd3823547u},     /* its LENGTH text */
    {0x400a7e1au,0x400a7e50u,0x964400b8u},     /* the track mirror */
    {0x40017852u,0x40017898u,0x64941f6fu},     /* the lane update and compress calls */
    {0x400aee98u,0x400aeeaeu,0x00fb45c3u}};    /* the pattern decode (pc-relative) */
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
static u32 stock_code(void)
{
    u32 i,k;
    for(i=0;i<SITES;i++)for(k=0;k<sites[i].words;k++)if(be16(sites[i].at+2*k)!=sites[i].stock[k])return 0;
    for(i=0;i<CONTEXTS;i++)if(crc32(contexts[i].from,contexts[i].to)!=contexts[i].crc)return 0;
    return 1;
}
static void patch(u32 in)
{
    u32 i,k,w,at;
    for(i=0;i<SITES;i++){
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
static void swap(u32 t)
{
    u8 *L=(u8 *)seq128_pattern;u32 a=seq128_live_half[t],b=a^1u;
    shared_copy(T,L,t);
    half_copy(T,L,t);route(t,a,T);
    half_copy(L,S,t);route(t,b,L);
    half_copy(S,T,t);route(t,a,S);
    seq128_live_half[t]=(u8)b;swaps++;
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
static void track_on(u32 t,u32 len)
{
    u8 *L=(u8 *)seq128_pattern;
    shared_copy(S,L,t);
    seq128_live_half[t]=0;route(t,1,S);route(t,0,L);
    seq128_len[t]=(u8)len;
    if(bank)swap(t);
}
static void track_off(u32 t)
{
    u32 sr;
    if(seq128_live_half[t])swap(t);
    sr=seq128_lock();
    seq128_len[t]=0;
    back_to_64(STEP_AT,t);back_to_64(LAST_AT,t);back_to_64(LOOP_AT,t);
    route(t,0,0);route(t,1,0);
    seq128_unlock(sr);
}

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
static u32 mine(u32 *t)                 /* the active track of the pattern 128 is on in */
{
    void *model;u32 p;
    if(!on)return 0;
    p=edited(&model,t);
    return p==seq128_pattern && *t<12 && per_track(p);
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
int seq128_len_set(void *menu,int value)
{
    u32 t;(void)menu;
    if(!mine(&t))return value;
    if(value>64){
        if(value>128)value=128;
        if(!seq128_len[t])track_on(t,(u32)value);
        else seq128_len[t]=(u8)value;
        return 64;
    }
    if(seq128_len[t])track_off(t);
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
/* Its LENGTH reads length/128 while 128 is on. */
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
static u32 half_playing(u32 t){u8 s=((volatile u8 *)LAST_AT)[t];return s>=64 && s<128;}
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
    if(!on || src<(u32)L || src>=(u32)BLOCK(L,12))return src;
    t=(src-(u32)L)/TRACK_SIZE;
    if(src!=(u32)BLOCK(L,t) || !seq128_live_half[t])return src;
    copy(BLOCK(S,t)+0x3c0u,BLOCK(L,t)+0x3c0u,0x18u);   /* the settings the mirror writes */
    return (u32)BLOCK(S,t);
}
u32 seq128_pattern_check(u32 p){return on && p==seq128_pattern && swapped_any() ? 2 : 0;}
u32 seq128_matrix_check(u32 m){return seq128_pattern_check(m-LOCKS_AT);}
u32 seq128_update_check(u32 t,u32 m)
{
    if(!on || m-LOCKS_AT!=seq128_pattern)return 0;
    if(t<12 && seq128_live_half[t])return 1;    /* a lane of steps 65..128: not in the image */
    return swapped_any() ? 2 : 0;
}
u32 seq128_decode_check(u32 p)
{
    if(on && p==seq128_pattern)bank_set(0);     /* steps 65..128 stay in S */
    return 0;
}
void seq128_enter(void){if(!entered++){saved_bank=bank;bank_set(0);}}
void seq128_leave(void){if(entered && !--entered)bank_set(saved_bank);}

/* ---- turning it on and off ---- */
enum {E_NONE,E_PATTERN,E_MODE,E_MASTER,E_SITES,E_LEFT};
static int s16(const u8 *p){return (short)((u16)p[0]<<8|p[1]);}
static u32 check(u32 p)
{
    const u8 *pat=(const u8 *)p;int master;
    if(p<PATTERNS || p>=PATTERNS+128*PATTERN_SIZE || (p-PATTERNS)%PATTERN_SIZE)return E_PATTERN;
    if(!per_track(p))return E_MODE;
    master=s16(pat+0x21374);
    if(master>1 && master%128)return E_MASTER;
    return E_NONE;
}
static void turn_on(void)
{
    u32 p=PATTERN_NOW,t,k,sr;
    error=check(p);
    if(error)return;
    if(!stock_code()){error=E_SITES;return;}
    copy(S,(const u8 *)p,PATTERN_SIZE);
    if(fill)for(t=0;t<12;t++)for(k=0;k<0x80;k++)BLOCK(S,t)[k]=0;
    for(t=0;t<12;t++){seq128_len[t]=0;seq128_live_half[t]=0;route(t,0,0);route(t,1,0);}
    seq128_pattern=p;bank=0;entered=0;swaps=0;seq128_grid=0;
    sr=seq128_lock();patch(1);seq128_unlock(sr);
    on=1;
}
static void turn_off(void)
{
    u32 sr,t;
    bank_set(0);
    sr=seq128_lock();
    patch(0);
    /* A track past step 64 goes on from the same step of the first half. */
    for(t=0;t<12;t++){
        if(seq128_len[t] && PATTERN_NOW==seq128_pattern){back_to_64(STEP_AT,t);back_to_64(LAST_AT,t);back_to_64(LOOP_AT,t);}
        seq128_len[t]=0;route(t,0,0);route(t,1,0);
    }
    seq128_unlock(sr);
    seq128_pattern=0;on=0;
}
/* Every UI tick: S follows the live pattern's settings; leaving the
 * pattern turns 128 off; a view on a track that is not a 128 track goes
 * back to pages 1..4. */
static void follow(void)
{
    void *model;u32 p,t;
    if(!on)return;
    if(PATTERN_NOW!=seq128_pattern || !per_track(seq128_pattern)){turn_off();error=E_LEFT;return;}
    for(t=0;t<12;t++)if(seq128_len[t])shared_copy(S,(const u8 *)seq128_pattern,t);
    if(!bank)return;
    p=edited(&model,&t);
    if(p!=seq128_pattern || t>=12 || !seq128_len[t]){bank_set(0);return;}
    if(4u+(u32)fw_page(model)>=pages(t))fw_set_page(model,(int)((pages(t)-1u)%4u));
}

/* ---- text ---- */
static char *put(char *p,const char *s){while(*s)*p++=*s++;*p=0;return p;}
static char *dec(char *p,u32 n)
{
    char t[10];u32 k=0;
    do{t[k++]=(char)('0'+n%10);n/=10;}while(n);
    while(k)*p++=t[--k];
    *p=0;return p;
}
static const u8 font[41][5]={
 {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
 {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7},
 {2,5,7,5,5},{6,5,6,5,6},{7,4,4,4,7},{6,5,5,5,6},{7,4,6,4,7},
 {7,4,6,4,4},{7,4,5,5,7},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,7},
 {5,5,6,5,5},{4,4,4,4,7},{5,7,7,5,5},{5,7,7,7,5},{7,5,5,5,7},
 {6,5,6,4,4},{7,5,5,7,1},{6,5,6,5,5},{7,4,7,1,7},{7,2,2,2,2},
 {5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2},
 {7,1,2,4,7},
 {0,0,7,0,0},{5,1,2,4,5},{0,2,0,2,0},{0,0,0,0,2},{1,1,2,4,4}};
static const u8 *glyph(char c)
{
    if(c>='0'&&c<='9')return font[c-'0'];
    if(c>='A'&&c<='Z')return font[10+c-'A'];
    switch(c){case '-':return font[36];case '%':return font[37];
    case ':':return font[38];case '.':return font[39];case '/':return font[40];
    default:return 0;}
}
static void draw_text(void *bmp,int x,int base,const char *s,u32 ink)
{
    int r,c;const u8 *g;
    while(*s && x<=124){if(*s==' '){s++;x+=4;continue;}
        g=glyph(*s++);if(g)for(r=0;r<5;r++)for(c=0;c<3;c++)
        if(g[r]&(4u>>c))fw_fillrect(bmp,x+c,base-r,x+c,base-r,ink);
        x+=4;}
}

/* ---- the list ---- */
enum {R_ON,R_FILL,R_STEP,R_BANK,R_MODE,R_END};
static void row_text(u32 row,char *o)
{
    static const char *const errors[]={"","NO PATTERN","NOT PER TRACK","MASTER LEN","SITES NOT STOCK",
        "PATTERN LEFT"};
    const u8 *pat=(const u8 *)PATTERN_NOW;u32 t,n;int master;void *model;
    switch(row){
    case R_ON:
        o=put(o,"128 ");
        if(on){o=put(o,"ON ");for(n=t=0;t<12;t++)n+=seq128_len[t]!=0;o=dec(o,n);put(o," TRK");}
        else if(error)put(o,errors[error]);
        else put(o,"OFF");
        break;
    case R_FILL:put(o,fill?"FILL EMPTY":"FILL COPY");break;
    case R_STEP:
        o=put(o,"STEP ");
        if(!on || edited(&model,&t)!=seq128_pattern || t>=12){put(o,"-");break;}
        o=put(o,"T");o=dec(o,t+1);o=put(o," ");
        if(seq128_len[t]){o=put(o,"L");o=dec(o,seq128_len[t]);o=put(o," ");}
        n=((volatile u8 *)LAST_AT)[t];if(n<128)dec(o,n+1);else put(o,"-");
        break;
    case R_BANK:
        o=put(o,"BANK ");o=put(o,bank?"5-8":"1-4");
        if(on){o=put(o," SWAPS ");dec(o,swaps);}
        break;
    default:
        if(check(PATTERN_NOW)==E_PATTERN){put(o,"NO PATTERN");break;}
        o=put(o,pat[0x21379]?"PER TRACK ":"PATTERN ");
        master=s16(pat+0x21374);
        o=put(o,"M ");if(master<=1)put(o,"INF");else dec(o,(u32)master);
    }
}
static void move(int delta)
{
    if(delta<0){if(cursor)cursor--;}
    else if(delta>0 && cursor+1<R_END)cursor++;
    if(cursor<top)top=cursor;
    if(cursor>=top+LIST_LINES)top=cursor-LIST_LINES+1;
    dirty=1;
}
static void value(int delta)
{
    if(on || cursor!=R_FILL)return;     /* FILL: turn 128 off first */
    fill=delta>0;error=0;dirty=1;
}
static void yes(void)
{
    if(cursor==R_ON){if(on)turn_off();else turn_on();}
    dirty=1;
}

/* ---- events ---- */
static u32 be(const u8 *p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
const char *seq128_label_text(void){return "SEQ 128";}
struct capture {void *data;u32 unused,manager,invoke;};
static void proto_select(const struct capture *fn)
{
    open=1;cursor=R_ON;top=0;dirty=1;
    if(fn->data)fw_invalidate((u8 *)fn->data+0x38);
}
static void proto_icon(const struct capture *fn,void *item,void *bmp,int x,int y)
{(void)fn;(void)item;(void)bmp;(void)x;(void)y;}
static void proto_change(const struct capture *fn,int amount){(void)fn;(void)amount;}
static void proto_settings(void *menu)
{
    static const void *row[]={seq128_label,proto_select,proto_icon,proto_change};
    host->additem(menu,row);
}
static int proto_key(void *brain,void *ev)
{
    const u8 *e=ev;u32 key=be(e+12),flags=be(e+16);
    (void)brain;
    if(!(flags&1)){
        if(swallowed && key==swallowed){swallowed=0;return 1;}
        return open?1:0;
    }
    if(!open)return 0;
    if(key==KEY_YES)yes();
    else if(key==KEY_NO){open=0;swallowed=KEY_NO;dirty=1;}
    else if(key==KEY_UP)move(-1);
    else if(key==KEY_DOWN)move(1);
    return 1;
}
static int proto_enc(void *brain,void *ev)
{
    const u8 *e=ev;u32 encoder=be(e+12);int delta=(int)be(e+16);
    (void)brain;
    if(!open)return 0;
    if(encoder==1 && delta)move(delta>0?1:-1);
    else if(encoder==2 && delta)value(delta);
    return 1;
}
static void proto_tick(void *ctrl)
{
    follow();
    if(open && (dirty || on)){dirty=0;((u8 *)ctrl)[0x20]=1;}
}
static void proto_draw(void *bmp,void *ctrl)
{
    char line[48];u32 k,row;int base;
    (void)ctrl;
    if(!open)return;
    fw_fillrect(bmp,0,0,127,63,0);
    for(k=0;k<LIST_LINES && top+k<R_END;k++){
        row=top+k;base=60-6*(int)k;
        row_text(row,line);
        if(row==cursor){fw_fillrect(bmp,0,base-5,127,base+1,1);draw_text(bmp,2,base,line,0);}
        else draw_text(bmp,2,base,line,1);
    }
}
static int proto_initialize(const struct st_smz_api *api)
{
    if(!api || !api->ui || api->ui->version<6 || !api->ui->host || api->ui->host->version<12)return 1;
    host=api->ui->host;return 0;
}
static const struct st_smz_subscription subscriptions[]={
    {ST_EV_SETTINGS,(void (*)(void))proto_settings},
    {ST_EV_TICK,(void (*)(void))proto_tick},
    {ST_EV_DRAW,(void (*)(void))proto_draw},
    {ST_EV_KEY,(void (*)(void))proto_key},
    {ST_EV_ENC,(void (*)(void))proto_enc}};
const struct st_smz_module seq128_module={"SEQ 128",proto_initialize,subscriptions,5};
