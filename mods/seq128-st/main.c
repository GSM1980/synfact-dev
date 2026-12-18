/* SPDX-License-Identifier: GPL-2.0-or-later
 * 128 steps (seq128-st). OS 1.42, core 2.19 (host API 30).
 *
 * With no setting: with the module in the bank, a track can be 65..128 steps
 * long, set in the scale menu, and its steps 65..128 are edited on pages
 * 5..8 with the stock editor. Every pattern keeps its own steps 65..128 in
 * MAIN DDR, in a working copy on the eMMC written at power-off, and in a file
 * per project (README.md; the design and its measurements are in
 * docs/SEQ-128-STEPS-FEASIBILITY.md). The stock image (what the stock keeps
 * and saves) only ever holds steps 1..64.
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
#include <syntakt/project.h>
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
#define TRACKS 13u                      /* the 12 audio tracks and the FX track */
#define LOCKS_AT 0x3bc5u                /* 13 lock areas of 2447h: 64 rows of 144, 71 lane flags */
#define LOCKS_SIZE 0x2447u
#define HEADER_AT 0x21360u
#define S ((u8 *)ST_HIGH_RAM_SEQ128)
#define T (S+PATTERN_SIZE)
#define NONE 0xffffu
/* Every pattern's steps 65..128, in a record of its own (B000h each, all
 * 128 in DDR): the length each track asks for (0: 64 or less), which tracks
 * have steps 65..128, then each such track: its 3C0h + 40h block bytes, its
 * 71 lane flags, a map of the lock columns kept (72 bits) and those columns,
 * 64 steps each. A column with no lock on any step is not kept: it reads
 * FFFFh. 158 lanes in the 13 tracks fit; nothing is capped by the room.
 * Then the lanes of steps 1..64 past the stock block (`ovf` of them, the
 * stock keeps 79): track, slot and 64 steps, 130 B each, up to 158 lanes in
 * all. Records 0..96 fill ST_HIGH_RAM_SEQ128_SLOTS, 97..122
 * ST_HIGH_RAM_SEQ128_MORE, 123..127 the store's buffer area.
 * `loop` is the pattern's Page Loop over pages 1..8 (bit p: page p + 1), for
 * its tracks past 64 (0.14); it sits in what was the top of a 32-bit size
 * (0.13 and before), so their records read as no loop. */
struct prec {u8 loop,spare;u16 bytes;u16 has;u8 want[TRACKS];u8 ovf;};
#define REC_ROOM 0xb000u
#define REC_HEAD ((u32)sizeof(struct prec))
#define LANE 130u
#define LANE_LIMIT 158u                 /* lanes in steps 1..64, and in 65..128 */
#define PREC(k) ((struct prec *)((k)<97u?ST_HIGH_RAM_SEQ128_SLOTS+REC_ROOM*(k):\
    (k)<123u?ST_HIGH_RAM_SEQ128_MORE+REC_ROOM*((k)-97u):\
    ST_HIGH_RAM_SEQ128_FILE+0x40000u+REC_ROOM*((k)-123u)))
#define TRACK_FIXED 0x450u              /* 400h block bytes, 71 lane flags, 9 map bytes */
#define NONE32 0xffffffffu
#define BLOCK(p,t) ((u8 *)(p)+TRACK_SIZE*(t))
#define LOCKS(p,t) ((u8 *)(p)+LOCKS_AT+LOCKS_SIZE*(t))
#define PAGE_KEY_LED 24u
#define PAL_RED 38u                     /* the page LEDs' bright palette, red on PAGE */
#define PAL_WHITE 20u                   /* as Perf FX's arrows */

extern void seq128_native_a(void),seq128_native_b(void),seq128_loop_bound(void),seq128_capture_entry(void),
    seq128_has_entry(void),seq128_loop_map(void),seq128_mask_call(void),seq128_view_pages(void),seq128_view_end(void),
    seq128_rec_now(void),seq128_rec_next(void),seq128_rec_take(void),seq128_rec_get(void),seq128_live_obj(void);
u32 seq128_copy_call(u32,int),seq128_paste_call(u32,u32,u32),seq128_clear_call(u32,u32,u32,u32,u32),seq128_undo_call(u32,u32,u32);
extern void seq128_advance(void),seq128_pick(void),seq128_shown(void),seq128_page_key(void),seq128_page_trig(void),
    seq128_led_view(void),seq128_led_play(void),seq128_len_get_entry(void),seq128_len_set_entry(void),
    seq128_mirror_entry(void),seq128_update_call(void),seq128_compress_call(void),
    seq128_encode_call(void),seq128_decode_call(void),seq128_decode_pc(void),seq128_project_call(void),seq128_load_call(void),
    seq128_len_page_entry(void),seq128_len_text(void),seq128_powerdown_stub(void),seq128_keep(void),
    seq128_sync(void),seq128_master_len(void),seq128_cycle_len(void);
extern u32 seq128_lock(void);
extern void seq128_unlock(u32),seq128_code16(u32,u32);

/* The step service (seqstep-st, mods/seqstep-st/seq-direction.h) holds the
 * five sequencer sites Playhead uses too: it plays a track's order over its
 * length here, then hands seq128_pick the step for its half. */
extern volatile u32 st_steps_pattern,st_steps_half,st_steps_shown,st_steps_loop;
extern volatile u8 st_steps_len[16];
extern u32 st_steps_use_halves(u32 on),st_steps_played(u32 t);
#define seq128_pattern st_steps_pattern
#define seq128_len st_steps_len
/* Read by sites.s. */
volatile u32 seq128_route[2*TRACKS];
u8 seq128_live_half[TRACKS];
u32 seq128_grid;                        /* the object 400c2f02 reads (grid recording) */
#define GRID_LAST ((volatile u8 *)0x443dabfcu)   /* 400c2f12's last reading of it */

static u32 ui_in,seq_in,tried,bank,saved_bank,entered,swaps;

/* ---- the sites: the sequencer's first (SEQ_SITES, SEQ_CONTEXTS), then the UI's ---- */
enum {JMP,CALL};
#define SEQ_SITES 5u
#define SEQ_CONTEXTS 5u
#define SITES 55u
static const struct site {u32 at;u8 kind,words;u16 stock[4];void (*stub)(void);} sites[SITES]={
    {0x4008d178u,JMP,3,{0x1232u,0x1800u,0x660cu},seq128_advance},
    {0x4008b954u,JMP,3,{0x1028u,0x0458u,0x670cu},seq128_native_a},
    {0x4008bdbcu,JMP,3,{0x1028u,0x0458u,0x670cu},seq128_native_b},
    {0x4008d564u,JMP,3,{0x203cu,0x0002u,0x1374u},seq128_master_len},
    {0x4008d2c6u,JMP,3,{0x203cu,0x0002u,0x1374u},seq128_cycle_len},
    {0x400400ccu,JMP,3,{0x5182u,0x7003u,0xb082u},seq128_loop_bound},
    {0x4002a43cu,JMP,3,{0x588fu,0x4a80u,0x6700u},seq128_capture_entry},
    {0x4002a3a6u,JMP,3,{0x4a28u,0x0458u,0x56c0u},seq128_has_entry},
    {0x400400e2u,CALL,3,{0x4eb9u,0x4001u,0x635au},seq128_mask_call},
    {0x40028834u,CALL,3,{0x4eb9u,0x4001u,0x635au},seq128_mask_call},
    {0x4003ef6au,CALL,3,{0x4eb9u,0x4001u,0x635au},seq128_mask_call},
    {0x4003eee2u,JMP,4,{0x4281u,0x49f9u,0x4000u,0x8336u},seq128_view_pages},
    {0x4003efdcu,JMP,3,{0x7004u,0x5289u,0xb089u},seq128_view_end},
    {0x4008dbe2u,JMP,3,{0x203cu,0x0002u,0x1388u},seq128_rec_now},
    {0x4008dbf6u,JMP,3,{0x203cu,0x0002u,0x1388u},seq128_rec_next},
    {0x4001ecdau,JMP,3,{0x2002u,0x4680u,0xd080u},seq128_rec_take},
    {0x400c216cu,JMP,3,{0x202fu,0x0008u,0x6c04u},seq128_rec_get},
    {0x400c3016u,CALL,3,{0x4eb9u,0x4008u,0xb838u},seq128_live_obj},
    {0x4003180cu,CALL,3,{0x4eb9u,0x4001u,0xe2a8u},(void (*)(void))seq128_copy_call},
    {0x400c5f5au,CALL,3,{0x4eb9u,0x4001u,0xe2a8u},(void (*)(void))seq128_copy_call},
    {0x400335dcu,CALL,3,{0x4eb9u,0x4001u,0xfa0eu},(void (*)(void))seq128_paste_call},
    {0x400c5f2au,CALL,3,{0x4eb9u,0x4001u,0xfa0eu},(void (*)(void))seq128_paste_call},
    {0x4003368cu,CALL,3,{0x4eb9u,0x4001u,0xf7c0u},(void (*)(void))seq128_clear_call},
    {0x400c5e8cu,CALL,3,{0x4eb9u,0x4001u,0xf7c0u},(void (*)(void))seq128_clear_call},
    {0x4018292eu,CALL,3,{0x4eb9u,0x4001u,0xf7c0u},(void (*)(void))seq128_clear_call},
    {0x40182a16u,CALL,3,{0x4eb9u,0x4001u,0xf7c0u},(void (*)(void))seq128_clear_call},
    {0x400335a6u,CALL,3,{0x4eb9u,0x4001u,0xad70u},(void (*)(void))seq128_undo_call},
    {0x40033650u,CALL,3,{0x4eb9u,0x4001u,0xad70u},(void (*)(void))seq128_undo_call},
    {0x400c5e6cu,CALL,3,{0x4eb9u,0x4001u,0xad70u},(void (*)(void))seq128_undo_call},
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
    {0x400085c8u,CALL,3,{0x4eb9u,0x400au,0xe3b0u},seq128_project_call},
    {0x40018292u,CALL,3,{0x4eb9u,0x400au,0xe3b0u},seq128_project_call},
    {0x4001a794u,CALL,3,{0x4eb9u,0x400au,0xe3b0u},seq128_project_call},
    {0x4006ef60u,CALL,3,{0x4eb9u,0x400au,0xe3b0u},seq128_project_call},
    {0x4006efb2u,CALL,3,{0x4eb9u,0x400au,0xe3b0u},seq128_project_call},
    {0x400c1e28u,CALL,3,{0x4eb9u,0x400au,0xe070u},seq128_load_call},
    {0x400aeea2u,JMP,4,{0x4ebau,0x921cu,0x486au,0x5c00u},seq128_decode_pc},
    {0x400bd3fau,JMP,3,{0x223cu,0xf0f0u,0xf0f0u},seq128_powerdown_stub},
    {0x400a81f4u,JMP,3,{0x784eu,0xb882u,0x6d42u},seq128_keep}};
/* The code the stubs rely on (registers, returns, stack), stock in OS 1.42. */
#define CONTEXTS 27u
static const struct {u32 from,to,crc;} contexts[CONTEXTS]={
    {0x4008d14cu,0x4008d1c8u,0x1e3516f3u},     /* the advance */
    {0x4008b94cu,0x4008b96au,0x97a09e49u},     /* the trig preparations' Page Loop remap */
    {0x4008bdb4u,0x4008bdd2u,0x4c565c6bu},
    {0x4008d53cu,0x4008d58au,0x7f85eec8u},     /* the master counter's wrap */
    {0x4008d28eu,0x4008d2d0u,0xb9dfcd7eu},     /* the cycle a pattern change waits for */
    {0x400400ccu,0x40040110u,0x2beab9f1u},     /* PAGE+TRIG 9..12: the loop's pages */
    {0x4002a422u,0x4002a4d8u,0x1685b15au},     /* a track's Page Loop table */
    {0x4002a382u,0x4002a3b6u,0x7bebf0eau},     /* has a track a Page Loop */
    {0x4003eee2u,0x4003f04eu,0x02bada82u},     /* PAGE held: the trigs' pages and loop */
    {0x40028820u,0x4002884cu,0xf2a877beu},     /* a length set re-applies the loop */
    {0x4001635au,0x40016370u,0xae36c382u},     /* the mask's accessors */
    {0x4008dbdeu,0x4008dc06u,0x4159c7e4u},     /* the record message's step (now or next) */
    {0x4001ecb6u,0x4001ecf0u,0xf943c943u},     /* the live recorder takes it */
    {0x400c216cu,0x400c2188u,0x93ebb692u},     /* the UI's step of a track */
    {0x400c3016u,0x400c3030u,0x9b1d0384u},     /* live recording? */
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
    {0x400bd3deu,0x400bd40cu,0x981a4423u},     /* the power-off save's last chunk */
    {0x400a81d6u,0x400a8254u,0x087a9553u}};    /* the lane compress's loop */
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
        st_steps_half=(u32)seq128_pick;st_steps_shown=(u32)seq128_shown;st_steps_loop=(u32)seq128_loop_map;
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
/* For POLY (1.11.3, a weak reference): is image one of track t's halves of
 * pattern, as the sequencer is handed them? Its trigs then read their step
 * lanes from image. Any task, the sequencer's interrupt too: reads only. */
u32 seq128_half_image(u32 t,u32 image,u32 pattern)
{
    return t<TRACKS && image && pattern==(u32)seq128_pattern &&
        (seq128_route[2*t]==image || seq128_route[2*t+1u]==image);
}

/* Exchange the halves of track t between the live pattern and S. At every
 * moment each half the sequencer can be sent to is whole: half a goes to T
 * first, the live pattern takes half b, S takes half a. */
static volatile u32 moving;             /* the halves are on their way: the power-off keeps off */
/* ---- LFO3 and ARP lanes of steps 65..128 (state-st) ----
 * state-st keeps the LFO3/ARP lanes of a pattern in a store found by the
 * pattern's address. S is registered with it as a pattern of its own, so
 * S's store holds the lanes of the second halves: the stock's lock capture
 * and conversion read the store of the pattern a trig comes from, S for
 * steps 65..128. A swap moves a track's lanes with its half;
 * seq128_lanes_moved[t] says where they are (1: the live pattern holds the
 * second half's). A move state-st refuses (a store past 79 lanes) is counted
 * and tried again at the next swap of the track. */
extern u32 lfo3_owned_register(u32),lfo3_owned_lanes_get(u32,u32,u16 *),
    lfo3_owned_lanes_put(u32,u32,const u16 *,u32);
extern u32 (*lfo3_lane_census)(u32,u32,u32);
#define S_MATRIX ((u32)S+LOCKS_AT)
static u32 s_store;
u8 seq128_lanes_moved[TRACKS];
u32 seq128_lanes_refused;
static u16 lane_x[16*64],lane_y[16*64];
static u32 bits(u32 m){u32 n=0;for(;m;m&=m-1u)n++;return n;}
static u32 live_matrix(void){return (u32)seq128_pattern+LOCKS_AT;}
static void lanes_follow(u32 t)
{
    u32 l,mx,my;
    if(!s_store || !seq128_pattern || seq128_lanes_moved[t]==seq128_live_half[t])return;
    l=live_matrix();
    mx=lfo3_owned_lanes_get(l,t,lane_x);my=lfo3_owned_lanes_get(S_MATRIX,t,lane_y);
    if(mx|my){
        if(!lfo3_owned_lanes_put(l,t,lane_y,my)){seq128_lanes_refused++;return;}
        if(!lfo3_owned_lanes_put(S_MATRIX,t,lane_x,mx)){
            lfo3_owned_lanes_put(l,t,lane_x,mx);seq128_lanes_refused++;return;
        }
    }
    seq128_lanes_moved[t]=seq128_live_half[t];
}
/* Track t's lanes of half h: their mask, and the values into buf if any. */
static u32 half_lanes(u32 t,u32 h,u16 *buf)
{
    if(!s_store || !seq128_pattern)return 0;
    return lfo3_owned_lanes_get(seq128_lanes_moved[t]==h ? live_matrix() : S_MATRIX,t,buf);
}
static u32 half_total(u32 h)
{
    u32 t,n=0;
    for(t=0;t<TRACKS;t++)n+=bits(half_lanes(t,h,0));
    return n;
}
/* The halves are changed by the UI task (the view's bank, the tick, the
 * menu) and by whatever task runs a guarded stock call (a save's or a load's
 * worker: seq128_enter / seq128_leave). A guard's call runs with every track
 * at steps 1..64; the UI must not swap a track back while it runs (0.23: a
 * save from pages 5..8 encoded steps 1..64 with the LFO3/ARP lanes of steps
 * 65..128, swapped back mid-encode). Every change of the halves, and the
 * tick, is made holding state-st's writer mutex (recursive, the stock's
 * 40001980): one lock for both, taken in the same order everywhere, as
 * state-st's own calls into the stock reach the guards holding it. While a
 * task is inside a guard (entered), the UI changes no half. */
extern void lfo3_writer_enter(void),lfo3_writer_leave(void);
static void halves_lock(void){lfo3_writer_enter();}
static void halves_unlock(void){lfo3_writer_leave();}
static void swap(u32 t)
{
    u8 *L=(u8 *)seq128_pattern;u32 a=seq128_live_half[t],b=a^1u;
    moving++;
    shared_copy(T,L,t);
    half_copy(T,L,t);route(t,a,T);
    half_copy(L,S,t);route(t,b,L);
    half_copy(S,T,t);route(t,a,S);
    seq128_live_half[t]=(u8)b;swaps++;
    lanes_follow(t);
    moving--;
}
/* ---- live recording ----
 * The stock records into the live pattern at the step & 63 (the UI's
 * arrays). While it records live (400c3016: playing and the recording
 * object's +169h), each 128 track holds in the live pattern the half that
 * plays, so a knob's lock or a trig lands in its half; the view's bank comes
 * back when it stops. A trig's message carries its real step (4008dae6), and
 * the recorder (4001ecb6) and the UI's step (400c216c) check the half first,
 * so the crossing between two UI ticks is exact too. */
u32 seq128_rec_obj;                    /* the recording object 400c3016 reads */
static u32 live_rec(void)
{
    volatile u8 *o=(volatile u8 *)seq128_rec_obj;
    return o && o[361] && (*(volatile u32 *)0x43bd8424u|*(volatile u32 *)0x43bd83bcu)==1u;
}
static void bank_set(u32 h)
{
    u32 t;
    if(!live_rec())for(t=0;t<TRACKS;t++)if(seq128_len[t] && seq128_live_half[t]!=h)swap(t);
    bank=h;
}
static u32 swapped_any(void)
{
    u32 t;
    for(t=0;t<TRACKS;t++)if(seq128_live_half[t])return 1;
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
/* Not inlined: in a loop over t, GCC would index seq128_len[t] from the
 * counters' absolute address (st_steps_len - 43bd853c), a relocation the
 * bank cannot carry. */
static __attribute__((noinline)) void track_off(u32 t,u32 counters)
{
    u32 sr;
    if(seq128_live_half[t])swap(t);
    sr=seq128_lock();
    seq128_len[t]=0;
    if(counters){back_to_64(STEP_AT,t);back_to_64(LAST_AT,t);back_to_64(LOOP_AT,t);}
    route(t,0,0);route(t,1,0);
    seq128_unlock(sr);
}

/* ---- the records ---- */
static u32 crc(const u8 *p,u32 n);
static u32 rec_crc[128];               /* each record's CRC, kept as it changes */
u32 rec_dropped;                        /* lock columns past a record's room (none within 158 lanes) */
static volatile u32 flux=NONE32;        /* the record being written: the power-off leaves it */
/* ---- the lanes of steps 1..64 past the stock block ----
 * The stock block (the encoded pattern's 80 lanes of 130 B at +31EFh: the
 * parameter's id and the track, then 64 steps) keeps the first 79 native
 * lanes, slot by slot, or fewer when LFO3/ARP lanes share it
 * (lfo3_native_keep, state-st). The live pattern holds them all: the lanes
 * a record keeps are the flagged ones the block does not hold. */
#define BLOCK_AT 0x31efu
#define PROJECT_IMG ((const u8 *)0x40653514u)   /* the working project container */
/* The encoded patterns a check reads: the working project's container, or
 * during a slot's save the container that save wrote (0.24). A slot's save
 * encodes the project into a container of the manager's (400c1a40), not the
 * working one, which is encoded again only after it (4001a82e) and until
 * then may be older: a length or a lane the save wrote was not in it, so
 * the file's print did not match the slot at the next load (64 steps). */
static const u8 *img_now=PROJECT_IMG;
/* The last container 400ae3b0 encoded into, the mirror's own (PROJECT_IMG)
 * aside. A load (4001d6fe) reads the slot, then saves the project it decoded
 * to the working slot 128 (4001a6e6, no event: the core sends 40 for slots
 * 0..127) before event 41: that container is the loaded project. The working
 * one is the stock mirror's, of the project before (0.25: the load checked
 * the file against it, and dropped every pattern of a file saved since). */
static u32 saved_image;
/* A load (400c1d88) reads the slot into a container (400c1b8a) and decodes
 * the project from it (400ae070): the patterns' prints are taken there, from
 * the bytes the slot holds. A container the load encodes afterwards (its
 * save to the working slot 128, in the same buffer) is not the same: an
 * encode of the decoded project is not always the bytes it came from (0.27;
 * 0.25 took that encode, and a load after the project B was saved from
 * dropped B's patterns). */
static u32 load_print[128],load_print_ok;
void seq128_load_seen(u32 image);
/* ---- a log of the project events, read at /seq128-log (0.26, a
 * diagnostic: tools/seq128_log.py) ----
 * 128 entries in a ring: the events as they come, and what the save, the
 * load and the project manager did with each slot's file. */
#define LOG_MAGIC 0x5331324cu           /* "S12L" */
#define LOG_N 128u
struct lent {u8 tag,a;u16 b;u32 x,y,z;};
struct dlog {u32 magic,version,size,count,mirror,spare[3];struct lent e[LOG_N];};
/* In high RAM, as the core's Data objects must be: between the file
 * header's buffer and the Transfer summary (BUF+3E000h, 2080 bytes). */
#define dlog_buf (*(struct dlog *)(ST_HIGH_RAM_SEQ128_FILE+0x3e000u))
static void dlog(u32 tag,u32 a,u32 b,u32 x,u32 y,u32 z)
{
    struct lent *e;
    if(dlog_buf.magic!=LOG_MAGIC || dlog_buf.version!=1u || dlog_buf.size!=sizeof(struct dlog)){
        dlog_buf.magic=LOG_MAGIC;dlog_buf.version=1;dlog_buf.size=sizeof(struct dlog);dlog_buf.count=0;dlog_buf.mirror=0;
    }
    e=&dlog_buf.e[dlog_buf.count%LOG_N];
    e->tag=(u8)tag;e->a=(u8)a;e->b=(u16)b;e->x=x;e->y=y;e->z=z;dlog_buf.count++;
}
enum {L_QUERY=1,L_SAVE,L_SAVE_REC,L_SAVE_END,L_LOAD,L_LOAD_REC,L_LOAD_END,L_IMAGE,L_NEW,L_PENDING,L_DROP,L_COPY,L_READ,L_IN_ROUTE,L_IN_WRITTEN,L_IN_COMMIT,L_ADOPT,L_ORPHAN};
#define ENCODED(k) (img_now+0x200u+0x5c00u*(k))
#define ENCODED_SIZE 0x5c00u
#define PARAMS(t) ((const u32 *)((t)==12u?0x40234118u:0x40234344u))
extern u32 lfo3_lane_limit,lfo3_native_keep;       /* state-st 1.1 */
static const u8 *half_a(u32 k,u32 t)    /* where steps 1..64 of track t of pattern k are */
{
    u32 p=PATTERNS+PATTERN_SIZE*k;
    return p==(u32)seq128_pattern && seq128_live_half[t] ? S : (const u8 *)p;
}
static u32 block_has(const u8 *b,u32 t,u32 c)
{
    u32 i;u8 id=(u8)PARAMS(t)[c];
    for(i=0;i<80;i++,b+=LANE)if(b[0]==id && b[1]==t)return 1;
    return 0;
}
static u32 block_used(const u8 *b)
{
    u32 i,n=0;
    for(i=0;i<80;i++,b+=LANE)if(b[0]!=0xffu || b[1]!=0xffu)n++;
    return n;
}
static u32 ovf_pack(u32 k,u8 *d,u32 room)    /* d 0: only counts */
{
    const u8 *b=(const u8 *)ENCODED(k)+BLOCK_AT,*L;u32 c,t,r,n=0,used=block_used(b);
    for(c=0;c<71;c++)for(t=0;t<TRACKS;t++){
        L=LOCKS(half_a(k,t),t);
        if(!L[0x2400u+c] || block_has(b,t,c))continue;
        if(used+n>=LANE_LIMIT || n>=79u || room<LANE*(n+1u)){if(d)rec_dropped++;continue;}
        if(d){
            d[0]=(u8)t;d[1]=(u8)c;
            for(r=0;r<64;r++){d[2u+2u*r]=L[r*144u+2u*c];d[3u+2u*r]=L[r*144u+2u*c+1u];}
            d+=LANE;
        }
        n++;
    }
    return n;
}
static void ovf_apply(u32 k)            /* the record's lanes into the live pattern (or S) */
{
    const struct prec *r=PREC(k);const u8 *s=(const u8 *)r+r->bytes-LANE*r->ovf;u8 *L;u32 i,j,t,c;
    for(i=0;i<r->ovf;i++,s+=LANE){
        t=s[0];c=s[1];L=(u8 *)LOCKS(half_a(k,t),t);
        L[0x2400u+c]=1;
        for(j=0;j<64;j++){L[j*144u+2u*c]=s[2u+2u*j];L[j*144u+2u*c+1u]=s[3u+2u*j];}
    }
}
static u32 lanes_a(u32 k)               /* native lanes of steps 1..64, wherever they are */
{
    const u8 *L;u32 t,c,n=0;
    for(t=0;t<TRACKS;t++){L=LOCKS(half_a(k,t),t)+0x2400u;for(c=0;c<71;c++)n+=L[c]?1u:0u;}
    return n;
}
static u32 sparse_lanes(u32 k)          /* LFO3/ARP lanes in the stock block */
{
    const u8 *b=(const u8 *)ENCODED(k)+BLOCK_AT;u32 i,n=0;
    for(i=0;i<80;i++,b+=LANE)if(b[0]>=0x58u && b[0]<=0x67u && b[1]<13u)n++;
    return n;
}
/* Edits mark a pattern; its lanes are packed again once edits pause (a
 * record's CRC is not free), and always before a write. */
static u8 ovf_due[128];
static u32 due_any,due_quiet;
static void ovf_mark(u32 k){if(k<128u){ovf_due[k]=1;due_any=1;due_quiet=0;}}
static u32 track_pack(u8 *d,u32 room,const u8 *img,u32 t)
{
    const u8 *L=LOCKS(img,t);u8 *map=d+0x447u;u32 c,r,n=TRACK_FIXED,keep;
    if(room<TRACK_FIXED)return 0;
    copy(d,BLOCK(img,t),0x3c0u);copy(d+0x3c0u,BLOCK(img,t)+0x3d8u,0x40u);
    copy(d+0x400u,L+0x2400u,71u);
    for(c=0;c<9;c++)map[c]=0;
    for(c=0;c<72;c++){
        keep=c<71 && L[0x2400u+c];
        for(r=0;r<64 && !keep;r++)if(L[r*144u+2u*c]!=0xffu || L[r*144u+2u*c+1u]!=0xffu)keep=1;
        if(!keep)continue;
        if(n+128u>room){rec_dropped++;continue;}
        map[c>>3]|=(u8)(1u<<(c&7u));
        for(r=0;r<64;r++){d[n++]=L[r*144u+2u*c];d[n++]=L[r*144u+2u*c+1u];}
    }
    return n;
}
static u32 track_unpack(u8 *img,u32 t,const u8 *s,u32 n)
{
    u8 *L=LOCKS(img,t);const u8 *map=s+0x447u;u32 c,r,o=TRACK_FIXED;
    if(n<TRACK_FIXED)return 0;
    copy(BLOCK(img,t),s,0x3c0u);copy(BLOCK(img,t)+0x3d8u,s+0x3c0u,0x40u);
    copy(L+0x2400u,s+0x400u,71u);
    for(c=0;c<72;c++){
        if(map[c>>3]&(1u<<(c&7u))){
            if(o+128u>n)return 0;
            for(r=0;r<64;r++){L[r*144u+2u*c]=s[o++];L[r*144u+2u*c+1u]=s[o++];}
        }else for(r=0;r<64;r++){L[r*144u+2u*c]=0xffu;L[r*144u+2u*c+1u]=0xffu;}
    }
    return o;
}
static u32 rec_valid(const struct prec *r)
{
    u32 t,n=REC_HEAD,c,m;const u8 *map;
    if(r->bytes<REC_HEAD || r->bytes>REC_ROOM || r->has>=(1u<<TRACKS) || r->ovf>79u)return 0;
    for(t=0;t<TRACKS;t++){
        if(r->want[t]>128u || (r->want[t] && (r->want[t]<=64u || !(r->has&(1u<<t)))))return 0;
        if(!(r->has&(1u<<t)))continue;
        if(n+TRACK_FIXED>r->bytes)return 0;
        map=(const u8 *)r+n+0x447u;
        for(m=0,c=0;c<72;c++)m+=(map[c>>3]>>(c&7u))&1u;
        n+=TRACK_FIXED+128u*m;
    }
    if(r->spare>79u || n+LANE*(r->spare+r->ovf)!=r->bytes)return 0;
    for(m=0;m<r->spare;m++,n+=LANE){   /* the LFO3/ARP lanes of steps 65..128 */
        t=((const u8 *)r)[n];
        if(t>=TRACKS || !(r->has&(1u<<t)) || ((const u8 *)r)[n+1u]>=16u)return 0;
    }
    for(m=0;m<r->ovf;m++,n+=LANE)if(((const u8 *)r)[n]>=TRACKS || ((const u8 *)r)[n+1u]>=71u)return 0;
    return 1;
}
static u32 rec_sum(u32 k){return crc((const u8 *)PREC(k),PREC(k)->bytes);}
static u32 used(u32 k){return PREC(k)->has || PREC(k)->ovf;}
static void rec_empty(u32 k)
{
    struct prec *r=PREC(k);u32 t;
    r->loop=0;r->spare=0;r->bytes=REC_HEAD;r->has=0;r->ovf=0;
    for(t=0;t<TRACKS;t++)r->want[t]=0;
    rec_crc[k]=rec_sum(k);
}
/* Pattern k's record from S, or from the live pattern for the halves it holds. */
static void rec_put(u32 k)
{
    struct prec *r=PREC(k);u8 *d=(u8 *)r+REC_HEAD;u32 t,n,m,c,room=REC_ROOM-REC_HEAD;
    u32 live=(u32)seq128_pattern==PATTERNS+PATTERN_SIZE*k;
    flux=k;
    for(t=0;t<TRACKS;t++){
        if(!(r->has&(1u<<t)))continue;
        n=track_pack(d,room,live && seq128_live_half[t]?(const u8 *)seq128_pattern:S,t);
        if(!n){r->has&=(u16)~(1u<<t);r->want[t]=0;rec_dropped++;continue;}
        d+=n;room-=n;
    }
    r->spare=0;                         /* the LFO3/ARP lanes of steps 65..128 */
    if(live)for(t=0;t<TRACKS;t++){
        if(!(r->has&(1u<<t)))continue;
        m=half_lanes(t,1,lane_x);
        for(c=0;c<16;c++)if(m&(1u<<c)){
            if(room<LANE || r->spare>=79u){rec_dropped++;continue;}
            d[0]=(u8)t;d[1]=(u8)c;copy(d+2,(const u8 *)(lane_x+64u*c),128u);
            d+=LANE;room-=LANE;r->spare++;
        }
    }
    r->ovf=(u8)ovf_pack(k,d,room);
    r->bytes=(u32)(d-(u8 *)r)+LANE*r->ovf;
    rec_crc[k]=rec_sum(k);
    flux=NONE32;
}
/* Any pattern's record: its lanes past the stock block again, the tracks
 * as they are. */
static void rec_ovf(u32 k)
{
    struct prec *r=PREC(k);u32 end=r->bytes-LANE*r->ovf;
    flux=k;
    r->ovf=(u8)ovf_pack(k,(u8 *)r+end,REC_ROOM-end);
    r->bytes=end+LANE*r->ovf;
    rec_crc[k]=rec_sum(k);
    flux=NONE32;
}
static void rec_get(u32 k)              /* into S */
{
    struct prec *r=PREC(k);const u8 *s=(const u8 *)r+REC_HEAD;u32 t,n,left=r->bytes-REC_HEAD;
    for(t=0;t<TRACKS;t++){
        if(!(r->has&(1u<<t)))continue;
        n=track_unpack(S,t,s,left);
        if(!n){r->has&=(u16)((1u<<t)-1u);break;}       /* cannot happen: records are checked */
        s+=n;left-=n;
    }
}
/* The record's LFO3/ARP lanes of steps 65..128 into S's store. */
static void lanes_load(u32 k)
{
    const struct prec *r=PREC(k);const u8 *s=(const u8 *)r+r->bytes-LANE*(r->ovf+r->spare),*e;
    u32 t,i,m,c;
    if(!s_store)return;
    for(t=0;t<TRACKS;t++){seq128_lanes_moved[t]=0;lfo3_owned_lanes_put(S_MATRIX,t,lane_x,0);}
    for(t=0;t<TRACKS;t++){
        for(i=0;i<16u*64u;i++)lane_x[i]=0xffffu;
        for(m=0,i=0;i<r->spare;i++){
            e=s+LANE*i;c=e[1];
            if(e[0]==t){m|=1u<<c;copy((u8 *)(lane_x+64u*c),e+2,128u);}
        }
        if(m && !lfo3_owned_lanes_put(S_MATRIX,t,lane_x,m))seq128_lanes_refused++;
    }
}
static void table_clear(void)
{
    u32 k;
    for(k=0;k<128;k++)rec_empty(k);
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
/* Per-track mode with a master length of INF or a multiple of 128, or
 * pattern mode with the stock's length at 64 (the length past 64 is the
 * module's, the stock keeps 64). */
static u32 can(u32 p)
{
    int master=s16((const u8 *)p+0x21374);
    return per_track(p) ? master<=1 || !(master%128) : master==64;
}
/* The length track t plays past 64: per-track mode, its own; pattern mode,
 * the pattern's, which every track has (as the stock sets them all), none
 * while they differ (per-track lengths kept for per-track mode). */
static u32 want_of(const struct prec *e,u32 p,u32 t)
{
    u32 w,i;
    if(per_track(p))return e->want[t];
    w=e->want[0];
    for(i=1;i<TRACKS;i++)if(e->want[i]!=w)return 0;
    return w;
}
static u32 mine(u32 *t)                 /* the active track, of the playing pattern, may go past 64 */
{
    void *model;u32 p;
    if(!seq128_pattern)return 0;
    p=edited(&model,t);
    return p==seq128_pattern && *t<TRACKS && (can(p) || !per_track(p));   /* pattern mode: from any length */
}
static u32 active(void *model,u32 *t)  /* a 128 track is the active one */
{
    if(!mine(t))return 0;
    if(model)*t=(u32)fw_track(model);
    return *t<TRACKS && seq128_len[*t];
}
static u32 pages(u32 t){return (seq128_len[t]+15u)/16u;}
static void show(void *model,u32 vp)
{
    halves_lock();
    if(!entered && vp/4u!=bank)bank_set(vp/4u);
    halves_unlock();
    fw_set_page(model,(int)(vp%4u));
}

/* ---- the Page Loop over 8 pages ----
 * The stock keeps a pattern's loop as a mask of pages in its pattern object
 * (+664h, bits 0..3) and, from it, a table per track (+458h: how many steps,
 * +459h..: which, up to 64) that the sequencer plays. PAGE + TRIG 9..12
 * toggle pages 1..4; 13..16 toggle pages 5..8 here, while the edited pattern
 * has a track past 64 (the mask is a byte, and the stock's tables skip the
 * pages past a track's length). The mask goes in the pattern's record; a
 * track past 64 plays its own table, steps 0..127 of the pages it has, in
 * the stock's order: the step it plays in its order, then table[step % n],
 * then its half. Its stock table is left as it is (the stock's fallback) and
 * not used while the module runs it. */
volatile u8 seq128_loop_n[16];
volatile u8 seq128_loop_tab[TRACKS][128];
static u32 loop_sig=0;
static void loop_tables(void)
{
    u32 m=seq128_pattern?PREC(index_of(seq128_pattern))->loop:0u,t,q,s,e,n,sig=m+1u,sr;
    u8 tab[128];
    for(t=0;t<TRACKS;t++)sig=sig*131u+seq128_len[t];
    sig^=seq128_pattern;
    if(sig==loop_sig)return;
    loop_sig=sig;
    for(t=0;t<TRACKS;t++){
        n=0;
        if(seq128_len[t])for(q=0;q<8u;q++)if(m&(1u<<q)){
            e=16u*q+16u;if(e>seq128_len[t])e=seq128_len[t];
            for(s=16u*q;s<e;s++)tab[n++]=(u8)s;
        }
        sr=seq128_lock();
        for(s=0;s<n;s++)seq128_loop_tab[t][s]=tab[s];
        seq128_loop_n[t]=(u8)n;
        seq128_unlock(sr);
    }
}
/* The step a track plays in its loop (sequencer interrupt and UI task). */
u32 seq128_loop_step(u32 t,u32 s)
{
    u32 n;
    if(t<TRACKS && s<128u && (n=seq128_loop_n[t])!=0u)return seq128_loop_tab[t][s%n];
    return s;
}
/* 4002a43c: the stock sets track block's Page Loop from mask (its pattern's
 * byte, for every track in turn); the first track's call keeps it. */
void seq128_loop_capture(u32 block,u32 mask)
{
    u32 k;struct prec *r;
    if(block<PATTERNS || block>=PATTERNS+128u*PATTERN_SIZE || (block-PATTERNS)%PATTERN_SIZE)return;
    k=index_of(block);r=PREC(k);mask&=255u;
    if(r->loop==mask)return;
    r->loop=(u8)mask;rec_crc[k]=rec_sum(k);
    if(block==seq128_pattern)loop_tables();
}
/* 400400cc: PAGE + TRIG 9..12 (stock) or 9..16 (the edited pattern may go
 * past 64): the last loop key's index. */
u32 seq128_loop_keys(void)
{
    void *model;u32 t,p=edited(&model,&t),k;
    if(!a_pattern(p) || !can(p))return 3;
    k=index_of(p);
    for(t=0;t<TRACKS;t++)if(want_of(PREC(k),p,t))return 7;
    return 3;
}
/* 4002a3a6: a track past 64 of the playing pattern has no stock loop for the
 * UI: its UI step is already the loop's (the step service's UI copy). */
u32 seq128_loop_native_off(u32 block)
{
    u32 t;
    if(!seq128_pattern || block<seq128_pattern)return 0;
    t=(block-seq128_pattern)/TRACK_SIZE;
    return t<TRACKS && block==seq128_pattern+TRACK_SIZE*t && seq128_len[t];
}

/* The pattern a pattern object (the stock's, +664h its loop's mask) is of. */
static u32 obj_pattern(u32 obj)
{
    return (u32)(*(void *(**)(void *))(*(u32 *)obj+40u))((void *)obj)-HEADER_AT;
}
/* 400400e2 (PAGE + TRIG: the toggle), 40028834 (a length set re-applies the
 * loop) and 4003ef6a (PAGE held: the loop's LEDs) read the mask through
 * 4001635a. A pattern that has a track past 64 takes its record's, all 8
 * pages, and the stock's byte follows it (the stock clears its byte at boot;
 * the record keeps the loop across it). */
u32 seq128_mask_get(u32 obj,u32 stock)
{
    u32 p,k,t;
    if(!obj)return stock;
    p=obj_pattern(obj);
    if(!a_pattern(p))return stock;
    k=index_of(p);
    for(t=0;t<TRACKS;t++)if(want_of(PREC(k),p,t))break;
    if(t==TRACKS)return stock;
    if((stock&255u)!=PREC(k)->loop)((u8 *)obj)[0x664]=PREC(k)->loop;
    return PREC(k)->loop;
}
/* 4003eee2, PAGE held: trigs 1..8 show the edited 128 track's pages, 9..16
 * its loop (any track of a pattern that may go past 64: seq128_view_long).
 * -> 0 (the stock's pages), else pages | the edited page << 8 | the playing
 * page << 16 | the loop's playing page << 24 (FFh: none, as `loop` = -1). */
volatile u8 seq128_view_long;
u32 seq128_view8(u32 t,u32 loop)
{
    void *model;u32 tt,p,play;
    seq128_view_long=(u8)(seq128_loop_keys()==7u);   /* the loop on trigs 9..16 */
    p=edited(&model,&tt);
    if(!seq128_pattern || p!=seq128_pattern || t>=TRACKS || !seq128_len[t])return 0;
    play=(seq128_loop_step(t,st_steps_played(t))&127u)>>4;
    seq128_view_long=1;
    return pages(t)|(4u*bank+(u32)fw_page(model)%4u)<<8|play<<16|(loop==NONE32?255u:play)<<24;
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
volatile u8 seq128_plen;                /* the playing pattern's length past 64 in pattern mode, else 0 */
static void apply(void)
{
    u8 *L=(u8 *)seq128_pattern;struct prec *e=PREC(index_of((u32)L));
    u32 t,ok=can((u32)L),any=0,w,plen;
    for(t=0;t<TRACKS;t++)if(ok && want_of(e,(u32)L,t))any=1;
    if(any && !seq_sites(1))ok=0;
    plen=ok && any && !per_track((u32)L) ? want_of(e,(u32)L,0) : 0u;
    if(!plen)seq128_plen=0;
    for(t=0;t<TRACKS;t++){
        w=ok?want_of(e,(u32)L,t):0u;
        if(w && !seq128_len[t])track_on(t,w);
        else if(!w && seq128_len[t])track_off(t,1);
        else if(w)seq128_len[t]=(u8)w;
    }
    seq128_plen=(u8)plen;
    if(!ok || !any)seq_sites(0);
    loop_tables();
}
static void wants(struct prec *e,u32 from,u32 to,u32 w){for(;from<to;from++)e->want[from]=(u8)w;}
/* The scale menu's length: per-track mode, the active track's; pattern mode,
 * every track's, as the stock sets them all. */
static int len_set(int value);
int seq128_len_set(void *menu,int value)
{
    int r;(void)menu;
    halves_lock();
    r=entered?(value>64?64:value):len_set(value);  /* another task inside a guard: no change */
    halves_unlock();
    return r;
}
static int len_set(int value)
{
    u32 t,u,a,b;struct prec *e;
    if(!mine(&t))return value;
    e=PREC(index_of(seq128_pattern));
    if(per_track(seq128_pattern)){a=t;b=t+1u;}
    else{
        a=0;b=TRACKS;
        if(value>64 && !can(seq128_pattern))return 64;  /* past 64 from the stock's 64 only */
    }
    if(value>64){
        if(value>128)value=128;
        for(u=a;u<b;u++)if(!(e->has&(1u<<u))){  /* the first time: steps 1..64 start steps 65..128 */
            half_copy(S,(const u8 *)seq128_pattern,u);
            e->has|=(u16)(1u<<u);
            if(s_store && !lfo3_owned_lanes_put(S_MATRIX,u,lane_x,lfo3_owned_lanes_get(live_matrix(),u,lane_x)))
                seq128_lanes_refused++;     /* and its LFO3/ARP lanes */
        }
        wants(e,a,b,(u32)value);apply();
        if(seq128_len[t])return 64;
        wants(e,a,b,0);                 /* the sites are taken: the stock's 64 */
        return value;
    }
    wants(e,a,b,0);apply();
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
/* 400d3d66 draws it (the stock: "%d/%d" in the large font, 6 x 10, centred
 * at x 18, top at y 23; "100/128" takes 48 pixels there and loses its first
 * digit at the left edge). The firmware's 5 x 9 font (443db1b8, set up at
 * boot with the others) fits it whole: each character a 5-pixel cell and a
 * pixel (the stock's width, 400f9518), 41 pixels with three digits, on the
 * large font's bottom line, centred at x 18, from x 0 when it is wider. */
#define FONT_MID 0x443db1b8u            /* 5 x 9 */
typedef void (*text_fn)(u32 screen,u32 font,int x,int y,u32 flags,const char *format,...);
void seq128_len_draw(u32 screen,int length,text_fn text)
{
    int chars=(length>=100?3:length>=10?2:1)+4,x=18-(6*chars-1)/2;
    if(x<0)x=0;
    text(screen,FONT_MID,x,0x17+10-9,0,"%d/128",length);
}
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
static u32 half_playing(u32 t){u32 s=seq128_loop_step(t,st_steps_played(t));return s>=64 && s<128;}   /* in its order, then its loop */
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
    if(!L || src<(u32)L || src>=(u32)BLOCK(L,TRACKS))return src;
    t=(src-(u32)L)/TRACK_SIZE;
    if(src!=(u32)BLOCK(L,t) || !seq128_live_half[t])return src;
    copy(BLOCK(S,t)+0x3c0u,BLOCK(L,t)+0x3c0u,0x18u);   /* the settings the mirror writes */
    return (u32)BLOCK(S,t);
}
u32 seq128_pattern_check(u32 p)
{
    if(a_pattern(p))ovf_mark(index_of(p));         /* its lanes past the block may change */
    return seq128_pattern && p==seq128_pattern && swapped_any() ? 2 : 0;
}
u32 seq128_matrix_check(u32 m){return seq128_pattern_check(m-LOCKS_AT);}
/* The whole project into its image (a save, 400ae3b0): with a track swapped,
 * every track back to steps 1..64 for the time of it. */
void seq128_load_seen(u32 image)
{
    u32 k;
    load_print_ok=0;
    if(image<0x40000000u || image>=0x48000000u-0x2e0200u || (image&1u) || *(const u32 *)image!=0xbeefbaceu){dlog(L_READ,0,0,image,0,0);return;}
    for(k=0;k<128;k++)load_print[k]=crc((const u8 *)image+0x200u+0x5c00u*k,ENCODED_SIZE);
    load_print_ok=1;
    dlog(L_READ,1,0,image,load_print[0],load_print[8]);
}
u32 seq128_project_check(u32 image)
{
    if(image==(u32)PROJECT_IMG){if(dlog_buf.magic==LOG_MAGIC)dlog_buf.mirror++;}
    else dlog(L_IMAGE,0,0,image,image>=0x40000000u?*(const u32 *)image:0u,dlog_buf.mirror);
    if(image>=0x40000000u && image<0x48000000u-0x2e0200u && image!=(u32)PROJECT_IMG)saved_image=image;
    return seq128_pattern && swapped_any() ? 2 : 0;
}
static u32 lanes_b(void)                /* the playing pattern's lanes of steps 65..128 */
{
    const u8 *L;u32 t,c,n=0,has=PREC(index_of(seq128_pattern))->has;
    for(t=0;t<TRACKS;t++){
        if(seq128_live_half[t])L=LOCKS(seq128_pattern,t);
        else if(has&(1u<<t))L=LOCKS(S,t);
        else continue;
        for(c=0;c<71;c++)n+=L[0x2400u+c]?1u:0u;
    }
    return n;
}
/* state-st's census for an LFO3/ARP lane (lfo3_lane_census): with tracks
 * swapped, the live store mixes the halves, so the half the edit goes to
 * counts its own native and LFO3/ARP lanes. */
u32 seq128_census(u32 matrix,u32 track,u32 native)
{
    u32 h,own,mixed=0,t,nat;
    if(!s_store || !seq128_pattern || matrix!=live_matrix() || track>=TRACKS || !swapped_any())return native;
    h=seq128_live_half[track];
    for(t=0;t<TRACKS;t++)mixed+=bits(lfo3_owned_lanes_get(matrix,t,0));
    own=half_total(h);
    nat=h?lanes_b():lanes_a(index_of(seq128_pattern));
    return nat+own>mixed?nat+own-mixed:0u;
}
/* 0: the stock's call; 1: done (a lane of steps 65..128 is not in the
 * image); 2: the stock's call with every track at steps 1..64; 3: refused,
 * past 158 lanes in steps 65..128 (the stock's "Lock mem full!"). */
u32 seq128_update_check(u32 t,u32 m)
{
    if(a_pattern(m-LOCKS_AT))ovf_mark(index_of(m-LOCKS_AT));
    if(!seq128_pattern || m-LOCKS_AT!=seq128_pattern)return 0;
    if(t<TRACKS && seq128_live_half[t])return lanes_b()+half_total(1)>LANE_LIMIT ? 3 : 1;
    return swapped_any() ? 2 : 0;
}
/* After the stock's update: one that found the block full (no lane past
 * its 79) is a lane past the block, kept by the record, while steps 1..64
 * keep 158 lanes or fewer. */
u32 seq128_update_done(u32 result,u32 m,u32 slot,u32 t)
{
    u32 k;
    if(result&255u || !a_pattern(m-LOCKS_AT) || t>=TRACKS || slot>=71u)return result;
    k=index_of(m-LOCKS_AT);
    if(lanes_a(k)+sparse_lanes(k)>LANE_LIMIT)return result;
    ovf_mark(k);
    return 1;
}
u32 seq128_decode_check(u32 p)
{
    if(a_pattern(p))ovf_mark(index_of(p));         /* the block replaces the lanes */
    if(seq128_pattern && p==seq128_pattern){halves_lock();bank_set(0);halves_unlock();}  /* steps 65..128 stay in S */
    return 0;
}
void seq128_enter(void){halves_lock();if(!entered++){saved_bank=bank;bank_set(0);}halves_unlock();}
void seq128_leave(void){halves_lock();if(entered && !--entered)bank_set(saved_bank);halves_unlock();}

/* ---- following the playing pattern ---- */
/* The pattern ends: steps 65..128 back to its record. A counter past 64
 * goes on from the same step of the first half, as a stock track. */
static void pattern_leave(void)
{
    u32 t;
    if(!seq128_pattern)return;
    moving++;
    bank_set(0);
    for(t=0;t<TRACKS;t++)if(seq128_len[t])track_off(t,1);
    rec_put(index_of(seq128_pattern));
    seq128_pattern=0;
    loop_tables();
    moving--;
}
static void pattern_enter(u32 p)
{
    u32 t;
    moving++;
    for(t=0;t<TRACKS;t++)seq128_live_half[t]=0;
    rec_get(index_of(p));
    if(!s_store)s_store=lfo3_owned_register(S_MATRIX);
    lanes_load(index_of(p));
    bank=0;entered=0;swaps=0;seq128_grid=0;
    seq128_pattern=p;
    moving--;
}

/* ---- copy, paste, clear and their undo, of whole patterns ----
 * The stock copies a pattern into its clipboard (4001e2a8), pastes it into
 * a selection of patterns (4001fa0e, keeping their old contents for undo),
 * clears a selection (4001f7c0: its sequence, its kit or both) and undoes
 * the last paste or clear when it is asked again over the same selection
 * (4001ad70, op 2 or 1). The calls to them come here: the record of the
 * copied pattern goes to a clipboard of ours, a paste gives each target its
 * steps 65..128, its lengths and its 8-page loop, a clear of the sequence
 * empties them, and the undo brings back the records as they were. A copy
 * of the playing pattern shows the stock its steps 1..64 for the time of the
 * copy; a paste, clear or undo over it leaves it first (every track back to
 * steps 1..64, its record written) and enters it again at the next UI tick. The lanes past 79
 * of steps 1..64 are state-st's, which copies them with the pattern: each
 * record takes them again after (rec_ovf). The undo keeps the targets'
 * records while they fit (about 91 KB); one that does not opens with 64
 * steps after the undo. */
#define CLIP (S+2u*PATTERN_SIZE)        /* the third shadow pattern: unused */
#define UNDO (CLIP+REC_ROOM)
#define UNDO_ROOM (PATTERN_SIZE-REC_ROOM)
static u32 clip_ok;
static struct {u32 ok,op,n;u8 k[128];u32 at[128],len[128];} undone;
static u32 sel_list(u32 sel,u8 *out)
{
    const int *b=*(const int *const *)sel,*e=*(const int *const *)(sel+4u);u32 n=0;int v;
    for(;b<e && n<128u;b++){v=*b;out[n++]=(u8)(v<0?0:v>127?127:v);}
    return n;
}
static void leave_if(const u8 *l,u32 n)
{
    u32 i;
    if(!seq128_pattern)return;
    for(i=0;i<n;i++)if(l[i]==index_of(seq128_pattern)){pattern_leave();return;}
}
static void rec_from(u32 k,const u8 *src)
{
    const struct prec *r=(const struct prec *)src;
    if(rec_valid(r)){copy((u8 *)PREC(k),src,r->bytes);rec_crc[k]=rec_sum(k);}
    else rec_empty(k);
}
static void undo_keep(u32 op,const u8 *l,u32 n)
{
    u32 i,at=0,len;const struct prec *r;
    undone.ok=1;undone.op=op;undone.n=n;
    for(i=0;i<n;i++){
        undone.k[i]=l[i];r=PREC(l[i]);len=(r->bytes+3u)&~3u;
        if(rec_valid(r) && at+len<=UNDO_ROOM){copy(UNDO+at,(const u8 *)r,r->bytes);undone.at[i]=at;undone.len[i]=len;at+=len;}
        else undone.len[i]=0;
    }
}
u32 seq128_copy_call(u32 app,int index)
{
    u32 k=(u32)(index<0?0:index>127?127:index),r,live=seq128_pattern && k==index_of(seq128_pattern);
    if(live){                           /* steps 1..64 in the pattern while the stock copies it */
        seq128_enter();
        if(swapped_any()){seq128_leave();pattern_leave();live=0;}  /* live recording */
        else rec_put(k);
    }
    r=((u32 (*)(u32,int))0x4001e2a8u)(app,index);
    if(live)seq128_leave();
    clip_ok=0;
    if(rec_valid(PREC(k))){copy(CLIP,(const u8 *)PREC(k),PREC(k)->bytes);clip_ok=1;}
    return r;
}
u32 seq128_paste_call(u32 app,u32 sel,u32 undo)
{
    u8 l[128];u32 n=sel_list(sel,l),i,r;
    leave_if(l,n);
    if(undo&255u)undo_keep(2,l,n);
    r=((u32 (*)(u32,u32,u32))0x4001fa0eu)(app,sel,undo);
    if(clip_ok)for(i=0;i<n;i++){rec_from(l[i],CLIP);rec_ovf(l[i]);}
    return r;
}
u32 seq128_clear_call(u32 app,u32 sel,u32 seq,u32 kit,u32 undo)
{
    u8 l[128];u32 n=sel_list(sel,l),i,r;
    if(seq&255u){leave_if(l,n);if(undo&255u)undo_keep(1,l,n);}
    else if(undo&255u)undone.ok=0;      /* the stock's undo is a kit's now */
    r=((u32 (*)(u32,u32,u32,u32,u32))0x4001f7c0u)(app,sel,seq,kit,undo);
    if(seq&255u)for(i=0;i<n;i++){rec_empty(l[i]);rec_ovf(l[i]);}
    return r;
}
u32 seq128_undo_call(u32 app,u32 sel,u32 op)
{
    u8 l[128];u32 n=sel_list(sel,l),i,r,same;
    leave_if(l,n);
    r=((u32 (*)(u32,u32,u32))0x4001ad70u)(app,sel,op);
    if(!(r&255u))return r;
    same=undone.ok && undone.op==(op&255u) && undone.n==n;
    for(i=0;same && i<n;i++)if(undone.k[i]!=l[i])same=0;
    if(same)for(i=0;i<n;i++){
        if(undone.len[i])rec_from(l[i],UNDO+undone.at[i]);else rec_empty(l[i]);
        rec_ovf(l[i]);
    }
    undone.ok=0;
    return r;
}

/* ---- the store on the eMMC (steps 4b and 4c) ----
 * In the gap (docs/SEQ-128-STEPS-FEASIBILITY.md), from 03500000:
 *   03500000  the working table: two records of 32 KiB
 *   03510000  the working copy: two copies of 64 KiB of each pattern's record
 *   04510000  the catalog: two records of 32 KiB
 *   04520000  the project files, in blocks of 32 KiB, up to 0f000000
 * A record of two is written where the newer valid one is not, so a cut
 * leaves the one before whole. Nothing is written before one scan has found
 * the store blank (0.9's zone, where its table is, counts as ours); a block
 * of the files' area that is not blank then is never used.
 *
 * The working table names a project file (the one last saved or loaded) and
 * says, for each pattern, where its record is: nowhere (no steps 65..128),
 * in that file, or in one of its two working copies, with its CRC. At
 * power-off (the stock's handler, 400bcf7a, gives us a hook at 400bd3fa, and
 * its 32 KiB writer, 400bce58) each record that differs from it goes to its
 * other working copy, 1 MiB at most, then the table. While running, more
 * than DRAIN_AT records waiting are written one a tick, so a power-off has
 * at most that many. At boot the newer valid table is read, then each
 * record from where it says, if its CRC agrees.
 *
 * A project save (core 2.17, host API 28: 40 {slot, result}) writes a file
 * for that slot in free blocks, chained in the catalog (any free block will
 * do, so free space never splits up): a header block (for each pattern, a CRC of
 * its encoded steps 1..64 as saved, and its record's place, size and CRC),
 * then the records packed; then the catalog names it and the working table
 * names it. A load (41 {slot, 1}) reads the file the catalog names for the
 * slot; a pattern whose steps 1..64 are not the ones it was saved with (the
 * slot saved without the module, cleared, pasted over) opens with 64 steps.
 * NEW PROJECT (27) clears every record. */
#define fw_chunk ((void (*)(u32,const void *))0x400bce58u)
#define CHUNK 0x8000u
#define STORE 0x03500000u
#define TABLE_AT(i) (STORE+CHUNK*(i))
#define DISK_PAT(k,c) (STORE+0x10000u+0x10000u*(2u*(k)+(c)))
#define CAT_AT(i) (STORE+0x1010000u+CHUNK*(i))
#define BLK0 (STORE+0x1020000u)
#define STORE_END 0x0f000000u
#define NBLK ((STORE_END-BLK0)/CHUNK)
#define BLK(b) (BLK0+CHUNK*(b))
#define OLD_END 0x04fa0000u             /* 0.9's zone */
#define BUDGET 32u                      /* chunks per power-off: 1 MiB */
#define DRAIN_AT 12u
#define BUF ((u8 *)ST_HIGH_RAM_SEQ128_FILE)   /* 40000h on: the last four records */
#define STAGE BUF                       /* 64 KiB: reads, the scan, a file on its way */
#define PACKED (BUF+0x10000u)           /* 64 KiB: a record packed */
#define CATBUF (BUF+0x20000u)
#define TABBUF (BUF+0x28000u)
#define HEADBUF (BUF+0x30000u)
#define TAB_MAGIC 0x53313238u           /* "S128" */
#define CAT_MAGIC 0x53313243u           /* "S12C" */
#define FILE_MAGIC 0x53313250u          /* "S12P" */
enum {W_NONE,W_BASE,W_WORK0,W_WORK1};
struct wtab {u32 magic,version,seq,size,base_slot,base_seq;u8 where[128];u32 crc_of[128];u32 crc;};
struct cent {u16 start,blocks;u32 seq,bytes;};
/* Catalog version 3: version 2's slots, free blocks and chains, then files
 * no slot names (orph: a slot's own file another project's file took the
 * place of, kept for the slot that project went to) and each file's
 * signature (sig[slot], sig[128 + j]: its first pattern's print). */
#define ORPH 64u
struct sig {u32 print;u8 k,pad[3];};
struct cat {u32 magic,version,seq,size;struct cent ent[128];u8 usable[(NBLK+7u)/8u];u16 next[NBLK];
            struct cent orph[ORPH];struct sig sig[128u+ORPH];u32 crc;};
struct cat2 {u32 magic,version,seq,size;struct cent ent[128];u8 usable[(NBLK+7u)/8u];u16 next[NBLK];u32 crc;};
#define END_OF_FILE 0xffffu
#define MAX_BLOCKS 160u                 /* a file: the header and 4.3 MB of records at most */
struct fhead {u32 magic,version,seq,slot,bytes,count,size;u32 print[128],off[128],len[128],rcrc[128];u32 crc;};
#define BYTES(t) ((sizeof(t)+511u)&~511u)
enum {STORE_UNKNOWN,STORE_SCAN,STORE_OURS,STORE_NO};
static const struct st_machine_host_api *host;
u32 store,scan_at,old_ours,restored,wrote,wseq,base_slot=NONE32,base_seq,pending_save,busy;  /* read by the tests */
u32 pending_load,pending_new,held,file_imports,file_exports,file_drops,file_copies;
u32 pending_paste,pending_paste_src,pending_drop[4];
static u8 where[128];
static u32 crc_of[128],crc_tab[256];
u32 file_saves,file_loads,file_dropped,file_error,drained;
static void crc_init(void)
{
    u32 i,j,c;
    for(i=0;i<256;i++){c=i;for(j=0;j<8;j++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);crc_tab[i]=c;}
}
static u32 crc_run(u32 c,const u8 *p,u32 n){while(n--)c=crc_tab[(c^*p++)&0xffu]^(c>>8);return c;}
static u32 crc(const u8 *p,u32 n){return ~crc_run(0xffffffffu,p,n);}
static u32 sum(const void *rec,const u32 *crc_field){return crc((const u8 *)rec,(u32)((const u8 *)crc_field-(const u8 *)rec));}
static int card_read(u32 byte,u32 n,void *to)
{
    const struct st_storage_io *io=host?host->storage:0;
    if(!io || !io->read || !io->sectors || !io->sectors())return -1;
    return io->read(byte>>9,n,to);
}
static int card_write(u32 byte,u32 n,const void *from)
{
    const struct st_storage_io *io=host?host->storage:0;
    if(!io || !io->write || !io->sectors || !io->sectors())return -1;
    return io->write(byte>>9,n,from);
}
static u32 blank(const u8 *p,u32 n)
{
    u32 i;u8 v=p[0];
    if(v && v!=0xffu)return 0;
    for(i=1;i<n;i++)if(p[i]!=v)return 0;
    return 1;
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
static u32 unpack(const u8 *s,u32 n,u8 *d,u32 room)   /* the bytes made, 0 if it does not fit */
{
    u32 i=0,o=0,c,r;
    while(i<n){
        c=s[i++];
        if(c<128u){r=c+1u;if(i+r>n || o+r>room)return 0;copy(d+o,s+i,r);i+=r;o+=r;}
        else{r=c-125u;if(i>=n || o+r>room)return 0;while(r--)d[o++]=s[i];i++;}
    }
    return o;
}

/* ---- the working table and the catalog ---- */
static u32 tab_ok(const u8 *p)
{
    const struct wtab *w=(const struct wtab *)p;u32 k;
    if(w->magic!=TAB_MAGIC || w->version!=2u || w->size!=sizeof *w || sum(w,&w->crc)!=w->crc)return 0;
    if(w->base_slot>=128u && w->base_slot!=NONE32)return 0;
    for(k=0;k<128;k++)if(w->where[k]>W_WORK1)return 0;
    return 1;
}
/* Each file a chain of its own, `blocks` long. */
static u32 chains_ok(const struct cent *e,u32 n,const u16 *next,u8 *seen)
{
    u32 k,i,b;
    for(k=0;k<n;k++){
        if(e[k].blocks>MAX_BLOCKS)return 0;
        for(i=0,b=e[k].start;i<e[k].blocks;i++,b=next[b]){
            if(b>=NBLK || (seen[b>>3]>>(b&7u))&1u)return 0;
            seen[b>>3]|=(u8)(1u<<(b&7u));
            if(i+1u==e[k].blocks && next[b]!=END_OF_FILE)return 0;
        }
    }
    return 1;
}
static u32 cat_ok(const u8 *p)
{
    const struct cat *c=(const struct cat *)p;u32 i;u8 seen[(NBLK+7u)/8u];
    if(c->magic!=CAT_MAGIC || c->version!=3u || c->size!=sizeof *c || sum(c,&c->crc)!=c->crc)return 0;
    for(i=0;i<sizeof seen;i++)seen[i]=0;
    return chains_ok(c->ent,128,c->next,seen) && chains_ok(c->orph,ORPH,c->next,seen);
}
static u32 cat2_ok(const u8 *p)          /* 0.11..0.28's catalog, read once to become version 3 */
{
    const struct cat2 *c=(const struct cat2 *)p;u32 i;u8 seen[(NBLK+7u)/8u];
    if(c->magic!=CAT_MAGIC || c->version!=2u || c->size!=sizeof *c || sum(c,&c->crc)!=c->crc)return 0;
    for(i=0;i<sizeof seen;i++)seen[i]=0;
    return chains_ok(c->ent,128,c->next,seen);
}
/* The newer valid record of two into `into`; 2 if neither. */
static u32 pick(u32 a0,u32 a1,u32 n,u32 (*ok)(const u8 *),u8 *into)
{
    u32 i,best=2,bs=0;
    for(i=0;i<2;i++){
        if(card_read(i?a1:a0,n,STAGE) || !ok(STAGE))continue;
        if(best==2 || (int)(((const u32 *)STAGE)[2]-bs)>0){copy(into,STAGE,n);best=i;bs=((const u32 *)STAGE)[2];}
    }
    return best;
}
static void tab_fill(void)
{
    struct wtab *w=(struct wtab *)TABBUF;u32 k;
    w->magic=TAB_MAGIC;w->version=2;w->seq=++wseq;w->size=sizeof *w;
    w->base_slot=base_slot;w->base_seq=base_seq;
    for(k=0;k<128;k++){w->where[k]=where[k];w->crc_of[k]=crc_of[k];}
    w->crc=sum(w,&w->crc);
}
static int tab_write(void){tab_fill();return card_write(TABLE_AT(wseq&1u),BYTES(struct wtab),TABBUF);}
static int cat_write(void)
{
    struct cat *c=(struct cat *)CATBUF;
    c->seq++;c->crc=sum(c,&c->crc);
    return card_write(CAT_AT(c->seq&1u),BYTES(struct cat),CATBUF);
}
/* Every record as it is now is where the table says. */
static void all_at(u32 w)
{
    u32 k;
    for(k=0;k<128;k++){where[k]=(u8)(used(k)?w:W_NONE);crc_of[k]=rec_crc[k];}
}

/* ---- the working copy ---- */
static u32 chunks_of(u32 k){return (PREC(k)->bytes+CHUNK-1u)/CHUNK;}
static void work_put(u32 k,u32 at_powerdown)
{
    u32 c=where[k]==W_WORK0?1u:0u,i;   /* the copy it is not in */
    if(!used(k)){where[k]=W_NONE;crc_of[k]=rec_crc[k];return;}
    if(at_powerdown)
        for(i=0;i<chunks_of(k);i++)fw_chunk((DISK_PAT(k,c)+CHUNK*i)>>9,(const u8 *)PREC(k)+CHUNK*i);
    else if(card_write(DISK_PAT(k,c),(PREC(k)->bytes+511u)&~511u,PREC(k))){file_error=4;return;}
    where[k]=(u8)(W_WORK0+c);crc_of[k]=rec_crc[k];
}
static u32 work_get(u32 k,u32 c)
{
    u32 n;
    if(card_read(DISK_PAT(k,c),512,STAGE))return 0;
    n=((const struct prec *)STAGE)->bytes;
    if(n<REC_HEAD || n>REC_ROOM || card_read(DISK_PAT(k,c),(n+511u)&~511u,PREC(k)))return 0;
    return rec_valid(PREC(k));
}
static void gather(void)                /* the playing pattern's record, from wherever its halves are, */
{                                       /* and the lanes of the patterns edits marked */
    u32 k,p=seq128_pattern && !moving ? index_of(seq128_pattern) : NONE32;
    if(p!=NONE32)rec_put(p);
    if(!due_any || moving)return;
    due_any=0;
    for(k=0;k<128;k++)if(ovf_due[k]){
        ovf_due[k]=0;
        if(k!=p && (PREC(k)->ovf || ovf_pack(k,0,REC_ROOM)))rec_ovf(k);
    }
}
/* Called by the power-off handler, interrupts masked, after the stock's
 * image: no allocation, no UI call. */
void seq128_powerdown(void)
{
    u32 k,n=0;
    if(store!=STORE_OURS || busy)return;
    gather();
    for(k=0;k<128;k++){
        if(k==flux || rec_crc[k]==crc_of[k])continue;
        if(used(k) && n+chunks_of(k)>BUDGET)continue;
        if(used(k))n+=chunks_of(k);
        work_put(k,1);
    }
    tab_fill();
    fw_chunk(TABLE_AT(wseq&1u)>>9,TABBUF);
    wrote=n+1u;
}
/* While running: more than DRAIN_AT records waiting, one goes now. */
static void drain(void)
{
    u32 k,n=0,p=seq128_pattern?index_of(seq128_pattern):128u;
    if(store!=STORE_OURS)return;
    for(k=0;k<128;k++)if(k!=p && rec_crc[k]!=crc_of[k])n++;
    if(n<=DRAIN_AT)return;
    for(k=0;k<128;k++)if(k!=p && rec_crc[k]!=crc_of[k]){
        busy++;work_put(k,0);if(tab_write())file_error=5;busy--;
        drained++;return;
    }
}

/* ---- the project files ---- */
/* The files' blocks are chained (the catalog's next[]): a file takes any
 * free blocks, wherever they are, so free space never splits up. */
static u16 fblk[MAX_BLOCKS];            /* the file being read or written, block by block */
/* An import from Transfer (core 2.18): its blocks, picked one by one as the
 * parts come, free in the catalog until the header part commits them. */
struct import {u32 open,done,slot;u16 blk[MAX_BLOCKS];u32 len[MAX_BLOCKS];} imp;
#define NO_BLOCK 0xffffu
static u32 chain_of(const struct cent *e)   /* a file's blocks into fblk; its length */
{
    const struct cat *c=(const struct cat *)CATBUF;u32 i,b=e->start;
    for(i=0;i<e->blocks;i++){fblk[i]=(u16)b;b=c->next[b];}
    return e->blocks;
}
static u32 chain(u32 slot){return chain_of(&((const struct cat *)CATBUF)->ent[slot]);}
static u32 orph_oldest(void)            /* the orphan saved longest ago; ORPH if none */
{
    const struct cat *c=(const struct cat *)CATBUF;u32 j,o=ORPH;
    for(j=0;j<ORPH;j++)if(c->orph[j].blocks && (o==ORPH || (int)(c->orph[j].seq-c->orph[o].seq)<0))o=j;
    return o;
}
static void ent_clear(struct cent *e,struct sig *g){e->start=0;e->blocks=0;e->seq=0;e->bytes=0;g->print=0;g->k=0xffu;}
static u32 alloc(u32 need)              /* `need` free blocks into fblk; 0 if there are not as many */
{
    struct cat *c=(struct cat *)CATBUF;u8 *taken=STAGE;u32 k,i,b,n,j;
    if(need>MAX_BLOCKS)return 0;
    for(;;){                            /* short of room: the oldest orphans go first */
        for(i=0;i<(NBLK+7u)/8u;i++)taken[i]=(u8)~c->usable[i];
        for(k=0;k<128u+ORPH;k++){
            const struct cent *e=k<128u?&c->ent[k]:&c->orph[k-128u];
            for(i=0,b=e->start;i<e->blocks;i++,b=c->next[b])taken[b>>3]|=(u8)(1u<<(b&7u));
        }
        if(imp.open)for(i=0;i<MAX_BLOCKS;i++)if(imp.blk[i]!=NO_BLOCK)taken[imp.blk[i]>>3]|=(u8)(1u<<(imp.blk[i]&7u));
        for(n=0,b=0;b<NBLK && n<need;b++)if(!((taken[b>>3]>>(b&7u))&1u))fblk[n++]=(u16)b;
        if(n==need)return 1;
        if((j=orph_oldest())==ORPH)return 0;
        dlog(L_ORPHAN,2,j,c->orph[j].seq,c->orph[j].blocks,0);
        ent_clear(&c->orph[j],&c->sig[128u+j]);
    }
}
/* A file's signature: its first pattern and that pattern's print. */
static void sig_of(struct sig *g,const struct fhead *h)
{
    u32 k;
    g->k=0xffu;g->print=0;
    for(k=0;k<128;k++)if(h->len[k]){g->k=(u8)k;g->print=h->print[k];return;}
}
static u32 head_of(const struct cent *e,u32 slot)   /* e's header into HEADBUF, its chain in fblk; slot NONE32: any slot */
{
    const struct fhead *h=(const struct fhead *)HEADBUF;
    if(!e->blocks || !chain_of(e) || card_read(BLK(fblk[0]),BYTES(struct fhead),HEADBUF))return 0;
    return h->magic==FILE_MAGIC && h->version==2u && h->size==sizeof *h && (slot==NONE32 || h->slot==slot) &&
           h->seq==e->seq && h->bytes==e->bytes && h->bytes<=CHUNK*(e->blocks-1u) && sum(h,&h->crc)==h->crc;
}
static u32 file_head(u32 slot){return head_of(&((const struct cat *)CATBUF)->ent[slot],slot);}
static u32 file_rec_to(u32 k,u8 *to_rec)   /* pattern k's record from the file in HEADBUF, into to_rec */
{
    const struct fhead *h=(const struct fhead *)HEADBUF;const struct prec *r=(const struct prec *)to_rec;
    u32 from,to,lead,o,blk,a,b,got=0;  /* fblk holds its chain (file_head) */
    if(!h->len[k] || h->off[k]>h->bytes || h->len[k]>h->bytes-h->off[k] || h->len[k]>0x10000u-1024u)return 0;
    from=h->off[k];to=from+h->len[k];lead=from&511u;
    for(o=from&~511u;o<to;o=b){         /* the sectors it spans, block by block, end to end in STAGE */
        blk=o/CHUNK;a=o%CHUNK;
        b=(blk+1u)*CHUNK;if(b>((to+511u)&~511u))b=(to+511u)&~511u;
        if(card_read(BLK(fblk[1u+blk])+a,b-o,STAGE+got))return 0;
        got+=b-o;
    }
    o=unpack(STAGE+lead,h->len[k],to_rec,REC_ROOM);
    return o>=REC_HEAD && o==r->bytes && rec_valid(r) && crc(to_rec,o)==h->rcrc[k];
}
static u32 file_rec(u32 slot,u32 k){(void)slot;return file_rec_to(k,(u8 *)PREC(k));}
static void save_into(u32 slot);
static void save_project(u32 slot)
{
    if(saved_image)img_now=(const u8 *)saved_image;    /* the slot's own container (4001a6e6 just wrote it) */
    save_into(slot);
    dlog(L_SAVE_END,slot,file_error,base_seq,file_saves,base_slot);
    img_now=PROJECT_IMG;saved_image=0;
}
static void save_into(u32 slot)
{
    dlog(L_SAVE,slot,store,(u32)img_now,saved_image,base_slot);
    struct cat *c=(struct cat *)CATBUF;struct fhead *h=(struct fhead *)HEADBUF;
    u32 k,i,n,m,upper=0,pos=0,fill=0,b=0;
    if(slot>=128u)return;
    if(store==STORE_SCAN){pending_save=slot+1u;return;}
    if(store!=STORE_OURS)return;
    busy++;
    gather();
    for(k=0;k<128;k++)if(used(k))upper+=PREC(k)->bytes+PREC(k)->bytes/128u+2u;
    if(!alloc(1u+(upper+CHUNK-1u)/CHUNK)){file_error=1;busy--;return;}   /* full */
    for(i=0;i<sizeof *h;i++)HEADBUF[i]=0;
    for(k=0;k<128;k++){
        if(!used(k))continue;
        n=pack((const u8 *)PREC(k),PREC(k)->bytes,PACKED,0x10000u);
        h->print[k]=crc(ENCODED(k),ENCODED_SIZE);h->off[k]=pos;h->len[k]=n;h->rcrc[k]=rec_crc[k];h->count++;
        dlog(L_SAVE_REC,k,0,h->print[k],n,pos);
        for(i=0;i<n;i+=m){
            m=n-i<CHUNK-fill?n-i:CHUNK-fill;
            copy(STAGE+fill,PACKED+i,m);fill+=m;
            if(fill==CHUNK){if(card_write(BLK(fblk[1u+b]),CHUNK,STAGE)){file_error=2;busy--;return;}b++;fill=0;}
        }
        pos+=n;
    }
    if(fill){
        for(i=fill;i<((fill+511u)&~511u);i++)STAGE[i]=0;
        if(card_write(BLK(fblk[1u+b]),(fill+511u)&~511u,STAGE)){file_error=2;busy--;return;}
        b++;
    }
    h->magic=FILE_MAGIC;h->version=2;h->seq=c->seq+1u;h->slot=slot;h->bytes=pos;h->size=sizeof *h;
    h->crc=sum(h,&h->crc);
    if(card_write(BLK(fblk[0]),BYTES(struct fhead),HEADBUF)){file_error=2;busy--;return;}
    for(i=0;i<b;i++)c->next[fblk[i]]=fblk[i+1u];
    c->next[fblk[b]]=END_OF_FILE;
    c->ent[slot].start=fblk[0];c->ent[slot].blocks=(u16)(1u+b);c->ent[slot].seq=h->seq;c->ent[slot].bytes=pos;
    sig_of(&c->sig[slot],h);
    if(cat_write()){file_error=3;busy--;return;}
    base_slot=slot;base_seq=h->seq;
    all_at(W_BASE);
    if(tab_write())file_error=5;
    file_saves++;
    busy--;
}
/* The steps 65..128 of the project before go: no swap, the live patterns
 * are the new project's already. */
static void forget(void)
{
    u32 t,sr=seq128_lock();
    for(t=0;t<TRACKS;t++){
        if(seq128_len[t]){back_to_64(STEP_AT,t);back_to_64(LAST_AT,t);back_to_64(LOOP_AT,t);}
        seq128_len[t]=0;seq128_live_half[t]=0;route(t,0,0);route(t,1,0);
    }
    seq128_pattern=0;bank=0;entered=0;
    seq128_unlock(sr);
    table_clear();
}
static void copy_file(u32 src,u32 dst);
/* The loaded project's print of pattern k (from the slot's bytes, 0.27). */
static u32 now_print(u32 k){return load_print_ok?load_print[k]:crc(ENCODED(k),ENCODED_SIZE);}
/* The file in HEADBUF has patterns, and each one's print is the loaded project's. */
static u32 head_matches(void)
{
    const struct fhead *h=(const struct fhead *)HEADBUF;u32 k,any=0;
    for(k=0;k<128;k++)if(h->len[k]){any=1;if(h->print[k]!=now_print(k))return 0;}
    return any;
}
/* A project the core does not tell of moving (Transfer's move, copy and swap
 * on the unit's own storage): its file is under the slot it came from. The
 * newest file, of another slot or an orphan, whose every pattern is the
 * loaded project's: 0..127 a slot, 128 + j an orphan; NONE32 if none. */
static u32 find_file(u32 slot)
{
    const struct cat *c=(const struct cat *)CATBUF;u32 i,best=NONE32,bseq=0;
    for(i=0;i<128u+ORPH;i++){
        const struct cent *e=i<128u?&c->ent[i]:&c->orph[i-128u];
        const struct sig *g=&c->sig[i];
        if(i==slot || !e->blocks || g->k>=128u || g->print!=now_print(g->k))continue;
        if(best!=NONE32 && (int)(e->seq-bseq)<=0)continue;
        if(!head_of(e,i<128u?i:NONE32) || !head_matches())continue;
        best=i;bseq=e->seq;
    }
    return best;
}
/* The slot's own file, not its project's, becomes an orphan (the oldest
 * orphan goes when they are all taken). */
static void orphan(u32 slot)
{
    struct cat *c=(struct cat *)CATBUF;u32 j;
    for(j=0;j<ORPH && c->orph[j].blocks;j++);
    if(j==ORPH){j=orph_oldest();dlog(L_ORPHAN,2,j,c->orph[j].seq,c->orph[j].blocks,0);}
    c->orph[j]=c->ent[slot];c->sig[128u+j]=c->sig[slot];
    ent_clear(&c->ent[slot],&c->sig[slot]);
    dlog(L_ORPHAN,1,slot,j,c->orph[j].seq,c->orph[j].blocks);
}
/* File `from` (find_file's) becomes slot's: an orphan moves to it, another
 * slot's file is copied (that slot may still hold the project). 1 done. */
static u32 adopt(u32 from,u32 slot)
{
    struct cat *c=(struct cat *)CATBUF;struct fhead *h=(struct fhead *)HEADBUF;u32 j;
    dlog(L_ADOPT,slot,from<128u?0u:1u,from<128u?from:from-128u,0,0);
    if(c->ent[slot].blocks)orphan(slot);
    if(from<128u){copy_file(from,slot);return file_head(slot);}
    j=from-128u;
    if(!head_of(&c->orph[j],NONE32))return 0;
    h->slot=slot;h->seq=c->seq+1u;h->crc=sum(h,&h->crc);
    if(card_write(BLK(fblk[0]),BYTES(struct fhead),HEADBUF)){file_error=2;return 0;}
    c->ent[slot]=c->orph[j];c->ent[slot].seq=h->seq;c->sig[slot]=c->sig[128u+j];
    ent_clear(&c->orph[j],&c->sig[128u+j]);
    if(cat_write()){file_error=3;return 0;}
    file_copies++;
    return file_head(slot);
}
static void load_project(u32 slot)
{
    const struct fhead *h=(const struct fhead *)HEADBUF;u32 k,own,from;
    busy++;
    forget();
    base_slot=NONE32;base_seq=0;
    dlog(L_LOAD,slot,store,(u32)img_now,saved_image,load_print_ok);
    saved_image=0;
    own=store==STORE_OURS && slot<128u && file_head(slot);
    if(store==STORE_OURS && slot<128u && !(own && head_matches()) && (from=find_file(slot))!=NONE32)
        own=adopt(from,slot);
    if(own){
        dlog(L_LOAD,slot,0x100u|store,h->seq,h->count,h->bytes);
        for(k=0;k<128;k++){
            u32 now,ok;
            if(!h->len[k])continue;
            ok=file_rec(slot,k)?1u:0u;now=load_print_ok?load_print[k]:crc(ENCODED(k),ENCODED_SIZE);
            dlog(L_LOAD_REC,k,ok|(h->print[k]==now?2u:0u),h->print[k],now,h->len[k]);
            if(!ok || h->print[k]!=now){rec_empty(k);file_dropped++;}
            else {rec_crc[k]=rec_sum(k);ovf_apply(k);}
        }
        base_slot=slot;base_seq=h->seq;file_loads++;
    }
    dlog(L_LOAD_END,slot,file_error,file_loads,file_dropped,base_slot);
    load_print_ok=0;
    img_now=PROJECT_IMG;
    all_at(W_BASE);
    if(store==STORE_OURS && tab_write())file_error=5;
    busy--;
}
/* The project manager (core 2.19, host API 30: 42 {worker, result,
 * capture}, read by syntakt/project.h): a cleared or deleted slot's file
 * goes; a paste copies the last copied slot's file to the target, or drops
 * the target's when the source has none. A slot the working table names as its base hands its records to
 * the working copy first, as an import does. */
static void detach_base(void);
static u32 take(void);
static void give(void);
static u32 part_size(u32 i,const struct fhead *h);
static u16 sblk[MAX_BLOCKS];
static void drop_file(u32 slot)
{
    struct cat *c=(struct cat *)CATBUF;
    dlog(L_DROP,slot,store,slot<128u?c->ent[slot].blocks:0u,base_slot,0);
    if(store!=STORE_OURS || slot>=128u || !c->ent[slot].blocks)return;
    busy++;
    if(slot==base_slot)detach_base();
    ent_clear(&c->ent[slot],&c->sig[slot]);
    if(cat_write())file_error=3;else file_drops++;
    busy--;
}
static void copy_file(u32 src,u32 dst)
{
    struct cat *c=(struct cat *)CATBUF;struct fhead *h=(struct fhead *)HEADBUF;u32 n,i,m;
    dlog(L_COPY,src,dst,store,base_slot,0);
    if(store!=STORE_OURS || dst>=128u || src==dst)return;
    if(src>=128u || !file_head(src)){drop_file(dst);return;}
    n=c->ent[src].blocks;
    for(i=0;i<n;i++)sblk[i]=fblk[i];
    if(!alloc(n)){file_error=1;drop_file(dst);return;}  /* full: the target opens with 64 steps */
    busy++;
    for(i=1;i<n;i++){
        m=(part_size(i,h)+511u)&~511u;
        if(card_read(BLK(sblk[i]),m,STAGE) || card_write(BLK(fblk[i]),m,STAGE)){file_error=2;busy--;return;}
    }
    h->slot=dst;h->seq=c->seq+1u;h->crc=sum(h,&h->crc);
    if(card_write(BLK(fblk[0]),BYTES(struct fhead),HEADBUF)){file_error=2;busy--;return;}
    if(dst==base_slot)detach_base();
    for(i=0;i+1u<n;i++)c->next[fblk[i]]=fblk[i+1u];
    c->next[fblk[n-1u]]=END_OF_FILE;
    c->ent[dst].start=fblk[0];c->ent[dst].blocks=(u16)n;c->ent[dst].seq=h->seq;c->ent[dst].bytes=h->bytes;
    sig_of(&c->sig[dst],h);
    if(cat_write())file_error=3;else file_copies++;
    busy--;
}
static void manager_pending(void)
{
    u32 i;
    if(pending_paste){i=pending_paste-1u;pending_paste=0;copy_file(pending_paste_src,i);}
    for(i=0;i<128u;i++)if((pending_drop[i>>5]>>(i&31u))&1u){pending_drop[i>>5]&=~(1u<<(i&31u));drop_file(i);}
}
static u32 copied=NONE32,ev_slots[128];
static void project_event(const u32 *ev)
{
    u32 n=st_project_slots(ev,ev_slots,128),i,s;
    if(!n)return;
    if(ev[0]==ST_PROJECT_COPY){copied=ev_slots[0];return;}
    if(ev[0]==ST_PROJECT_PASTE){pending_paste_src=copied;pending_paste=ev_slots[0]+1u;}
    else for(i=0;i<n;i++){s=ev_slots[i];pending_drop[s>>5]|=1u<<(s&31u);}
    if(take()){if(store==STORE_OURS)manager_pending();give();}
}
static void new_project(void)
{
    dlog(L_NEW,0,store,base_slot,0,0);
    busy++;
    forget();
    base_slot=NONE32;base_seq=0;all_at(W_NONE);
    if(store==STORE_OURS && tab_write())file_error=5;
    busy--;
}

/* ---- Transfer: a project's file with its .stprj (core 2.18, host API 29) ----
 * /seq128/N       read: struct xinfo, the slot's file (N = 1..128, as /projects/N)
 * /seq128/N/i     read: part i of it: 0 its header, 1.. its records 32 KiB at a time
 * /seq128-in/N    read: starts an import into slot N (struct xinfo of its file now)
 * /seq128-in/N/i  write: part i of the file, then read back; the header (0)
 *                 goes last and commits the file to the slot. After that the
 *                 parts read back as they are, and none can be written
 * The parts are the store's own blocks: an export reads them where they are,
 * an import writes them into free blocks, which the catalog names only once
 * the header and every record check (CRCs, records, the slot in the header).
 * The store is held by one side at a time (held): the transfer's task or the
 * UI's; the UI defers a save, a load or NEW PROJECT to its next tick. */
#define XINFO (BUF+0x3f000u)
#define XMAGIC 0x53313258u              /* "S12X" */
#define ID_INFO 0x53100000u
#define ID_OUT 0x53110000u
#define ID_LOG 0x53130000u
#define ID_IN 0x53120000u
struct xinfo {u32 magic,version,size,slot,seq,head,data,parts;};
static u32 take(void){u32 sr=seq128_lock(),ok=!held;held=1;seq128_unlock(sr);return ok;}
static void give(void){held=0;}
/* "N" or "N/i" after the prefix: slot 0..127, part (or NONE32) */
static u32 slot_part(const char *s,const char *prefix,u32 *slot,u32 *part)
{
    u32 n=0,i=0,d=0;
    while(*prefix)if(*s++!=*prefix++)return 0;
    while(*s>='0' && *s<='9' && d<4){n=n*10u+(u32)(*s++-'0');d++;}
    if(!d || n<1u || n>128u)return 0;
    *slot=n-1u;*part=NONE32;
    if(!*s)return 1;
    if(*s++!='/')return 0;
    for(d=0;*s>='0' && *s<='9' && d<4;d++)i=i*10u+(u32)(*s++-'0');
    if(!d || *s || i>=MAX_BLOCKS)return 0;
    *part=i;return 1;
}
static u32 free_block(void)
{
    u32 b;
    if(!alloc(1u))return NONE32;
    b=fblk[0];return b;
}
static u32 part_size(u32 i,const struct fhead *h)
{
    u32 n;
    if(!i)return BYTES(struct fhead);
    n=h->bytes-CHUNK*(i-1u);return n<CHUNK?n:CHUNK;
}
static int x_route(const char *path,struct st_data_object *o)
{
    struct xinfo *x=(struct xinfo *)XINFO;const struct fhead *h=(const struct fhead *)HEADBUF;
    u32 slot,part,in=0,i,have;
    {const char *a=path,*b="/seq128-log";while(*b && *a==*b){a++;b++;}
     if(!*a && !*b){o->kind=ST_DATA_RAM;o->address=(u32)&dlog_buf;o->bytes=sizeof dlog_buf;o->id=ID_LOG;return 1;}}
    if(!slot_part(path,"/seq128/",&slot,&part) && !(in=slot_part(path,"/seq128-in/",&slot,&part)))return 0;
    if(store!=STORE_OURS || !take()){if(in)dlog(L_IN_ROUTE,slot,part,NONE32,store,held);return 1;}   /* claimed, nothing: refused */
    have=file_head(slot);
    if(in && part==NONE32){             /* an import starts */
        imp.open=1;imp.done=0;imp.slot=slot;
        for(i=0;i<MAX_BLOCKS;i++){imp.blk[i]=NO_BLOCK;imp.len[i]=0;}
    }
    if(part==NONE32){
        for(i=0;i<sizeof *x;i++)((u8 *)x)[i]=0;
        x->magic=XMAGIC;x->version=1;x->size=sizeof *x;x->slot=slot;
        if(have){x->seq=h->seq;x->head=BYTES(struct fhead);x->data=h->bytes;x->parts=1u+(h->bytes+CHUNK-1u)/CHUNK;}
        o->kind=ST_DATA_RAM;o->address=(u32)x;o->bytes=sizeof *x;o->id=(in?ID_IN|255u:ID_INFO)|slot<<8;
    }else if(!in){
        if(have && part<1u+(h->bytes+CHUNK-1u)/CHUNK){
            o->kind=ST_DATA_EMMC;o->address=BLK(fblk[part]);o->bytes=part_size(part,h);o->id=ID_OUT|slot<<8|part;
            if(!part)file_exports++;
        }
    }else if(imp.slot==slot && (imp.open || imp.done)){
        if(imp.open && imp.blk[part]==NO_BLOCK && (i=free_block())!=NONE32)imp.blk[part]=(u16)i;
        if(imp.blk[part]!=NO_BLOCK){
            o->kind=ST_DATA_EMMC;o->address=BLK(imp.blk[part]);o->bytes=imp.len[part];
            o->capacity=imp.open?(part?CHUNK:BYTES(struct fhead)):0u;o->id=ID_IN|slot<<8|part;
        }
    }
    if(in)dlog(L_IN_ROUTE,slot,part,part==NONE32?(u32)have:(u32)imp.blk[part<MAX_BLOCKS?part:0],imp.open|imp.done<<1|imp.slot<<8,o->bytes|o->capacity<<16);
    give();return 1;
}
/* The working table's records that were the slot's file go to the working
 * copy: an import replaces the file the table names. */
static void detach_base(void)
{
    u32 k;
    gather();
    for(k=0;k<128;k++)if(where[k]==W_BASE)work_put(k,0);
    base_slot=NONE32;base_seq=0;
    if(tab_write())file_error=5;
}
static int import_commit(void)
{
    struct cat *c=(struct cat *)CATBUF;struct fhead *h=(struct fhead *)HEADBUF;u32 n,i,k;
    if(imp.len[0]!=BYTES(struct fhead)){dlog(L_IN_COMMIT,1,0,imp.len[0],BYTES(struct fhead),0);return 0;}
    if(card_read(BLK(imp.blk[0]),BYTES(struct fhead),HEADBUF)){dlog(L_IN_COMMIT,2,0,imp.blk[0],0,0);return 0;}
    if(h->magic!=FILE_MAGIC || h->version!=2u || h->size!=sizeof *h || h->slot!=imp.slot || sum(h,&h->crc)!=h->crc){
        dlog(L_IN_COMMIT,3,h->slot,h->magic,h->size|h->version<<16,h->crc^sum(h,&h->crc));return 0;
    }
    n=(h->bytes+CHUNK-1u)/CHUNK;
    if(1u+n>MAX_BLOCKS){dlog(L_IN_COMMIT,4,0,n,0,0);return 0;}
    for(i=1;i<=n;i++)if(imp.blk[i]==NO_BLOCK || imp.len[i]!=part_size(i,h)){dlog(L_IN_COMMIT,5,i,imp.blk[i],imp.len[i],part_size(i,h));return 0;}
    for(i=0;i<=n;i++)fblk[i]=imp.blk[i];
    for(k=0;k<128;k++)if(h->len[k] && !file_rec_to(k,PACKED)){dlog(L_IN_COMMIT,6,k,h->off[k],h->len[k],h->rcrc[k]);return 0;}
    if(imp.slot==base_slot)detach_base();
    for(i=0;i<n;i++)c->next[fblk[i]]=fblk[i+1u];
    c->next[fblk[n]]=END_OF_FILE;
    c->ent[imp.slot].start=fblk[0];c->ent[imp.slot].blocks=(u16)(1u+n);
    c->ent[imp.slot].seq=h->seq;c->ent[imp.slot].bytes=h->bytes;
    sig_of(&c->sig[imp.slot],h);
    if(cat_write()){file_error=3;dlog(L_IN_COMMIT,7,0,0,0,0);return 0;}
    imp.open=0;imp.done=1;file_imports++;
    dlog(L_IN_COMMIT,0,imp.slot,h->seq,h->count,h->bytes);
    return 1;
}
static int x_written(unsigned int id,unsigned int bytes)
{
    u32 slot=(id>>8)&255u,part=id&255u,ok;
    if((id&0xffff0000u)!=ID_IN || !imp.open || slot!=imp.slot || part>=MAX_BLOCKS || imp.blk[part]==NO_BLOCK){
        dlog(L_IN_WRITTEN,slot,part,bytes,9,imp.open|imp.slot<<8);return 1;
    }
    imp.len[part]=bytes;
    if(part){dlog(L_IN_WRITTEN,slot,part,bytes,0,imp.blk[part]);return 0;}
    if(!take()){dlog(L_IN_WRITTEN,slot,part,bytes,8,held);return 1;}
    busy++;ok=import_commit();busy--;
    dlog(L_IN_WRITTEN,slot,part,bytes,ok?0u:1u,imp.blk[0]);
    give();return !ok;
}
static const struct st_data_provider x_provider={x_route,x_written};

/* ---- boot ---- */
/* Version 2's catalog (0.11..0.28) becomes version 3: no orphans, each
 * slot's signature from its file's header. 1 done. */
static u32 cat_upgrade(void)
{
    struct cat *c=(struct cat *)CATBUF;const struct fhead *h=(const struct fhead *)HEADBUF;u32 k;
    if(pick(CAT_AT(0),CAT_AT(1),BYTES(struct cat2),cat2_ok,CATBUF)==2)return 0;
    for(k=0;k<ORPH;k++)ent_clear(&c->orph[k],&c->sig[128u+k]);
    for(k=0;k<128;k++){c->sig[k].k=0xffu;c->sig[k].print=0;if(file_head(k))sig_of(&c->sig[k],h);}
    c->version=3;c->size=sizeof *c;
    dlog(L_ORPHAN,9,0,c->seq,0,0);
    return !cat_write();
}
/* First tick: the catalog, the newer valid working table, and each record
 * where it says. No catalog: the scan first. */
static void restore(void)
{
    const struct wtab *w=(const struct wtab *)TABBUF;struct cat *c=(struct cat *)CATBUF;u32 k,i,ok,have;
    restored=1;
    if(!host || !host->storage){store=STORE_NO;return;}
    if(pick(CAT_AT(0),CAT_AT(1),BYTES(struct cat),cat_ok,CATBUF)==2 && !cat_upgrade()){
        for(i=0;i<2;i++)if(!card_read(TABLE_AT(i),512,STAGE) && ((const u32 *)STAGE)[0]==TAB_MAGIC)old_ours=1;
        for(i=0;i<sizeof *c;i++)CATBUF[i]=0;
        store=STORE_SCAN;scan_at=STORE;
        return;
    }
    store=STORE_OURS;
    if(pick(TABLE_AT(0),TABLE_AT(1),BYTES(struct wtab),tab_ok,TABBUF)==2)return;
    busy++;
    wseq=w->seq;base_slot=w->base_slot;base_seq=w->base_seq;
    have=base_slot<128u && file_head(base_slot);
    for(k=0;k<128;k++){
        ok=0;
        if(w->where[k]==W_BASE)ok=have && file_rec(base_slot,k);
        else if(w->where[k]>=W_WORK0)ok=work_get(k,w->where[k]-W_WORK0);
        if(ok)rec_crc[k]=rec_sum(k);
        if(!ok || rec_crc[k]!=w->crc_of[k]){rec_empty(k);where[k]=W_NONE;crc_of[k]=rec_crc[k];continue;}
        where[k]=w->where[k];crc_of[k]=w->crc_of[k];
        ovf_apply(k);
    }
    busy--;
}
/* 64 KiB a tick. The working table, copies and catalog must read blank (or
 * be 0.9's); the files' blocks that do are the ones the files may use. */
static void scan_tick(void)
{
    struct cat *c=(struct cat *)CATBUF;u32 i,at,clean,b;
    if(store!=STORE_SCAN)return;
    if(card_read(scan_at,2u*CHUNK,STAGE)){store=STORE_NO;return;}
    for(i=0;i<2;i++){
        at=scan_at+CHUNK*i;
        clean=(old_ours && at<OLD_END) || blank(STAGE+CHUNK*i,CHUNK);
        if(at<BLK0){if(!clean){store=STORE_NO;return;}}
        else if(clean){b=(at-BLK0)/CHUNK;c->usable[b>>3]|=(u8)(1u<<(b&7u));}
    }
    scan_at+=2u*CHUNK;
    if(scan_at<STORE_END)return;
    c->magic=CAT_MAGIC;c->version=3;c->seq=0;c->size=sizeof *c;
    for(i=0;i<128u+ORPH;i++)c->sig[i].k=0xffu;
    if(cat_write()){store=STORE_NO;return;}
    store=STORE_OURS;wseq=0;
    all_at(W_NONE);
    for(i=0;i<128;i++)if(used(i))crc_of[i]=~rec_crc[i];   /* edited during the scan: to be written */
    if(tab_write())file_error=5;
    if(pending_save){i=pending_save-1u;pending_save=0;save_project(i);}
}
/* Each 128 track's half in the live pattern: the one that plays while
 * recording live, the view's bank otherwise. */
static void halves(void)
{
    u32 t,l=live_rec(),want;
    if(!seq128_pattern)return;
    for(t=0;t<TRACKS;t++){
        if(!seq128_len[t])continue;
        want=l?half_playing(t):bank;
        if(seq128_live_half[t]!=want)swap(t);
    }
}
static u32 rec_track(u32 t)
{
    void *model;u32 tt;
    return t<TRACKS && seq128_pattern && seq128_len[t] && edited(&model,&tt)==seq128_pattern;
}
/* 4001ecda: the recorder's step (the message's: 0..127 for a 128 track,
 * 4008dae6) -> the step it writes, 0..63, its half in the live pattern. */
u32 seq128_rec_step(u32 t,u32 s)
{
    if((int)s<0)return 0;
    if(rec_track(t)){
        if(s>127u)s=127u;
        halves_lock();
        if(seq128_live_half[t]!=(s>=64u))swap(t);
        halves_unlock();
        return s&63u;
    }
    return s>63u?63u:s;
}
/* 400c216c: the UI's step of track t, which the live recording's knobs and
 * trigs read; while recording live, its half first. */
void seq128_rec_follow(u32 t)
{
    u32 h;
    if(!live_rec() || t>=TRACKS || !seq128_len[t] || !rec_track(t))return;
    h=half_playing(t);
    halves_lock();
    if(seq128_live_half[t]!=h)swap(t);
    halves_unlock();
}

/* Every UI tick: the UI's sites in once; the playing pattern followed; S
 * follows the live pattern's settings; a view on a track that is not a 128
 * track goes back to pages 1..4. */
static void follow(void)
{
    void *model;u32 p,t;
    if(entered)return;                  /* proto_tick holds the halves */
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
    for(t=0;t<TRACKS;t++)if(seq128_len[t])shared_copy(S,(const u8 *)seq128_pattern,t);
    if(bank){
        p=edited(&model,&t);
        if(p!=seq128_pattern || t>=TRACKS || !seq128_len[t])bank_set(0);
        else if(4u+(u32)fw_page(model)>=pages(t))fw_set_page(model,(int)((pages(t)-1u)%4u));
    }
    halves();
}

/* ---- events ---- */
static int proto_query(u32 query,u32 *args,void *result,u32 *value)
{
    (void)result;(void)value;
    if(!args || (query!=40u && query!=41u && query!=27u && query!=ST_PROJECT_EVENT))return 0;
    if(query!=27u || args[0]==(u32)PROJECT_IMG)
        dlog(L_QUERY,query,(u32)held|((u32)entered<<8),args[0],query==27u?0u:args[1],query==ST_PROJECT_EVENT?args[2]:0u);
    halves_lock();                      /* only the project's, from a task (any query may come from elsewhere) */
    if(query==40u && (args[1]&255u)){if(take()){save_project(args[0]);give();}else pending_save=args[0]+1u;}
    else if(query==41u){if(take()){load_project(args[0]);give();}else pending_load=args[0]+1u;}
    else if(query==27u && args[0]==(u32)PROJECT_IMG){if(take()){new_project();give();}else pending_new=1;}
    else if(query==ST_PROJECT_EVENT)project_event(args);
    halves_unlock();
    return 0;
}

static void proto_tick(void *ctrl)
{
    u32 i;(void)ctrl;
    halves_lock();
    if(entered){halves_unlock();return;}    /* a save or a load inside a guard: next tick */
    if(take()){                         /* the transfer may hold the store: next tick */
        if(!restored)restore();
        if(due_any && ++due_quiet>=50u){due_quiet=0;gather();}
        scan_tick();
        drain();
        if(pending_save && store!=STORE_SCAN){i=pending_save-1u;pending_save=0;dlog(L_PENDING,1,0,i,0,0);save_project(i);}
        if(pending_new){pending_new=0;dlog(L_PENDING,2,0,0,0,0);new_project();}
        if(pending_load){i=pending_load-1u;pending_load=0;dlog(L_PENDING,3,0,i,0,0);load_project(i);}
        if(store==STORE_OURS)manager_pending();
        give();
    }
    follow();
    halves_unlock();
}
static int proto_initialize(const struct st_smz_api *api)
{
    if(!api || !api->ui || api->ui->version<6)return 1;
    host=api->ui->host && api->ui->host->version>=12?api->ui->host:0;
    if(host && host->version>=28)host->parameter_provider(proto_query);   /* project save/load (4c) */
    if(host && host->version>=29)host->data_provider_set(&x_provider);    /* Transfer (6) */
    crc_init();
    table_clear();                      /* MAIN DDR is not cleared at boot */
    lfo3_lane_limit=LANE_LIMIT;         /* state-st: native and sparse lanes of steps 1..64 */
    lfo3_lane_census=seq128_census;     /* and of the half an LFO3/ARP edit goes to */
    return 0;
}
static const struct st_smz_subscription subscriptions[]={
    {ST_EV_TICK,(void (*)(void))proto_tick}};
const struct st_smz_module seq128_module={"SEQ 128",proto_initialize,subscriptions,1};
