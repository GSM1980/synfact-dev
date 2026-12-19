/* SPDX-License-Identifier: GPL-2.0-or-later
 * recreplace-st: live recording that replaces the last take. See README.md.
 *
 * The stock live recorder (4001ecb6) adds each note to the track. Its only
 * call, 400088c6 in the UI loop, goes through rr_before first (hook.s): the
 * first note a track records in a pass of its loop removes the track's trigs,
 * in the OS's own way: 40029db4 clearing the step's bit 0 resets its values and
 * its locks, and leaves what the live erase (NO+TRIG, 4002a06a) leaves with a
 * fifth of its work. Then the stock recorder writes the
 * note, so the note that starts a take is never lost. A pass with no notes
 * clears nothing: stop playing and the last take stays.
 *
 * The pass is the sequencer's own: 444db318[t] counts the wraps of track t's
 * loop (4011861a, called by the step advance at 4008d1c0 in the sequencer
 * IRQ). The advance runs as a step starts and has already moved on to the next
 * one, so the count goes up as the loop's LAST step starts: while loop[t]
 * (43bd853c, the next position) is 0, the pass still playing is count - 1, and
 * a note quantized forward to position 0 belongs to count.
 *
 * A track past 64 steps (seq128-st) keeps steps 1..64 and 65..128 as two halves,
 * one of them in the live pattern, where the OS's own calls work. Its message
 * carries the real step, 0..127. seq128_rec_step loads a half as the recorder
 * does, so both are cleared there in turn, the note's last.
 *
 * Everything but the two counters is read and written in the UI task.
 */
#include <syntakt/modules.h>
#include <syntakt/host.h>
#include <syntakt/pattern.h>
#include <syntakt/persist.h>
#include <syntakt/settings-icon.h>

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#define DATA __attribute__((section(".data")))
#define TRACKS 13u                      /* 12 audio/MIDI tracks and FX */
#define STEPS 64u
#define PASSES ((volatile u32 *)0x444db318u)     /* wraps of each track's loop */
#define LOOP_NEXT ((volatile u8 *)0x43bd853cu)   /* each track's next loop position */
#define SEQUENCE (*(volatile u32 *)0x43bd8430u)  /* the playing pattern */
#define LAST_STEP 351400u               /* app: per track, the step whose velocity is written */
#define TRACK_BYTES 0x499u              /* a track's data in its pattern */
#define PAGE_LOOP 0x458u                /* track data: loop steps, then their order */

#define APP_PATTERN ((u32 (*)(u32))0x40019000u)
#define PATTERN_TRACK ((void *(*)(u32,u32))0x40015faeu)
#define TRIG_FLAG ((void (*)(void *,u32,u32,u32))0x40029db4u)   /* track, step, flags, set */
#define INVALIDATE ((void (*)(void *))0x400ffe22u)

extern void rr_recorder(void),rr_code16(u32,u32),rr_sync(void),rr_unlock(u32);
extern u32 rr_lock(void);
/* The 128-step tracks' lengths (seqstep-st); absent from a bank without it. */
extern volatile u8 st_steps_len[16] __attribute__((weak));
extern volatile u32 st_steps_pattern __attribute__((weak));
/* seq128-st: loads the half of a step, and each long track's Page Loop. */
extern u32 seq128_rec_step(u32 t,u32 step) __attribute__((weak));
extern volatile u8 seq128_loop_n[16] __attribute__((weak));
extern volatile u8 seq128_loop_tab[TRACKS][128] __attribute__((weak));
/* state-st: the (recursive) lock the halves are changed under. */
extern void lfo3_writer_enter(void) __attribute__((weak));
extern void lfo3_writer_leave(void) __attribute__((weak));

u32 rr_on DATA = 0;                     /* SETTINGS > REC REPLACE, OFF until set */
u32 rr_cleared DATA = 0;                /* takes replaced, for the tests */
static u32 rr_hook DATA = 0;            /* 0 not tried, 1 in, 2 refused */
static const struct st_machine_host_api *rr_host DATA = 0;
static struct take {u32 sequence,pass,valid;} rr_takes[TRACKS] DATA = {{0}};

/* The stock's own test (400c3016): playing, and the recording object's +169h. */
static u32 rr_active(void)
{
    u32 state=*(volatile u32 *)0x43bd8424u|*(volatile u32 *)0x43bd83bcu;
    u32 object=*(volatile u32 *)0x444e23ecu;
    return state==1 && object && *(volatile u8 *)(object+0x169u);
}

/* The OS counts a pass when the track's own loop wraps. The pattern's master
 * length (M.LEN) also sends every track back to its start, and where that cuts a
 * loop short the OS counts nothing (4008d8f2): a 128-step track under an M.LEN of
 * 64 stays in pass 0. Seen as the next position falling with the count unchanged. */
static struct seen {u32 sequence,count,next,restarts,span;} rr_seen[TRACKS] DATA = {{0}};
static u32 rr_look(u32 t,u32 *next)
{
    struct seen *s=&rr_seen[t];u32 count,at,sequence=SEQUENCE;
    do{count=PASSES[t];at=LOOP_NEXT[t];}while(count!=PASSES[t]);     /* the IRQ moves both */
    if(s->sequence!=sequence)s->span=0;
    else if(at<s->next){
        s->span=s->next+1u;                           /* how long the pass that ended was */
        if(count==s->count)s->restarts++;
    }
    s->sequence=sequence;s->count=count;s->next=at;
    *next=at;
    return count+s->restarts;
}
/* The pass of track t's loop a note at loop position q (of n) belongs to. */
static u32 rr_pass(u32 t,u32 q,u32 n)
{
    u32 next,count=rr_look(t,&next),span=rr_seen[t].span,late;
    if(!next)return q?count-1u:count;                 /* the last step plays: 0 is the next pass's */
    late=(span && span<n?span:n)/2u;
    if(late<2u && n>=4u)late=2;                       /* a note is at most one step early */
    return q>=next+late?count-1u:count;               /* just wrapped: a late note of the one before */
}

static void rr_clear(u32 app,u32 t,void *track,const volatile u8 *data,u32 length)
{
    u32 i,step,loop=data[PAGE_LOOP],n=loop?loop:length;
    if(n>STEPS)n=STEPS;
    for(i=0;i<n;i++){
        step=loop?data[PAGE_LOOP+1u+i]:i;             /* the looped pages only */
        if(step<length && st_pattern_step_present(track,step))TRIG_FLAG(track,step,1,0);
    }
    /* The recorder skips velocity and micro timing on the step it wrote last. */
    *(volatile u32 *)(app+LAST_STEP+4u*t)=0xffffffffu;
    rr_cleared++;
}

/* ---- tracks past 64 steps ---- */
/* Does a half's step i (0..63) belong to the take: in the length, and in the loop if any. */
static u32 rr_in_take(u32 t,u32 step,u32 length)
{
    u32 i,n=seq128_loop_n[t];
    if(step>=length)return 0;
    if(!n)return 1;
    for(i=0;i<n;i++)if(seq128_loop_tab[t][i]==step)return 1;
    return 0;
}
static void rr_clear_long(u32 app,u32 t,void *track,u32 length,u32 noted)
{
    u32 k,i,h;
    lfo3_writer_enter();                              /* no save or view change swaps a half meanwhile */
    for(k=0;k<2u;k++){
        h=(noted>>6)^1u^k;                            /* the note's half last: the recorder needs it */
        seq128_rec_step(t,h*STEPS);
        for(i=0;i<STEPS;i++)
            if(rr_in_take(t,h*STEPS+i,length) && st_pattern_step_present(track,i))TRIG_FLAG(track,i,1,0);
    }
    lfo3_writer_leave();
    *(volatile u32 *)(app+LAST_STEP+4u*t)=0xffffffffu;
    rr_cleared++;
}
/* The loop position of a step: the loop's count runs over its steps, not the track's. */
static u32 rr_position(u32 t,u32 step)
{
    u32 i,n=seq128_loop_n[t];
    for(i=0;i<n;i++)if(seq128_loop_tab[t][i]==step)return i;
    return n?step%n:step;
}

/* Before the stock recorder, with its app, track and step. */
void rr_before(u32 app,u32 t,u32 step)
{
    struct take *take;void *track;const volatile u8 *data;
    u32 pattern,length,n,q,pass,is_long,sequence=SEQUENCE;
    if(!rr_on || t>=TRACKS || !app || !rr_active())return;
    if(!(pattern=APP_PATTERN(app)) || !(track=PATTERN_TRACK(pattern,t)) ||
       !(data=(const volatile u8 *)st_pattern_track_data(track)))return;
    is_long=st_steps_len && st_steps_len[t];
    if(is_long){
        length=st_steps_len[t];
        /* Another pattern is edited, or a bank without the halves: the stock overdub. */
        if(!seq128_rec_step || !lfo3_writer_enter || step>=length ||
           (u32)data!=st_steps_pattern+TRACK_BYTES*t)return;
        n=seq128_loop_n[t]?seq128_loop_n[t]:length;
        q=rr_position(t,step);
    }else{
        if(step>=STEPS)return;
        length=st_pattern_track_length(track);
        if(length>STEPS)length=STEPS;
        n=data[PAGE_LOOP]?data[PAGE_LOOP]:length;
        if(!n)return;
        q=step%n;
    }
    pass=rr_pass(t,q,n);
    take=&rr_takes[t];
    if(take->valid && take->sequence==sequence && pass-take->pass+1u<2u)return;   /* this take's, or late */
    take->valid=1;take->sequence=sequence;take->pass=pass;
    if(is_long)rr_clear_long(app,t,track,length,step);
    else rr_clear(app,t,track,data,length);
}

/* 400088c0: move.l d0,-(sp) with the pushes before it, jsr 4001ecb6, lea 40(sp),sp. */
static void rr_install(void)
{
    static const u16 stock[8]={0x2f03u,0x2f00u,0x4eb9u,0x4001u,0xecb6u,0x4fefu,0x0028u,0x6000u};
    const volatile u16 *at=(const volatile u16 *)0x400088c2u;
    u32 i,sr,to=(u32)rr_recorder;
    /* opaque: GCC else folds stock-at into one .rodata-4000887ah relocation */
    __asm__("":"+a"(at));
    rr_hook=2;
    for(i=0;i<8;i++)if(at[i]!=stock[i])return;
    sr=rr_lock();
    rr_code16(0x400088c8u,to>>16);rr_code16(0x400088cau,to&0xffffu);
    rr_sync();
    rr_unlock(sr);
    rr_hook=1;
}

/* UI task, every tick: the hook goes in when the mode is first on; each
 * recording starts its takes anew. */
void rr_tick(void)
{
    u32 t,next;
    if(!rr_on)return;
    if(!rr_hook)rr_install();
    if(!rr_active())for(t=0;t<TRACKS;t++)rr_takes[t].valid=0;
    else for(t=0;t<TRACKS;t++)rr_look(t,&next);
}

/* ---- SETTINGS > REC REPLACE, as LIVE MUTE's row ---- */
static void rr_prefs(u32 write)
{
    u32 v[1]={rr_on};
    if(!rr_host || rr_host->version<20 || !rr_host->persistence)return;
    if(rr_host->persistence->preferences(ST_PREF_REC_REPLACE,v,1,write)!=1 || write)return;
    if(v[0]<=1u)rr_on=v[0];
}
static void rr_set(u32 on,const u32 *fn)
{
    u32 t;
    rr_on=on;
    for(t=0;t<TRACKS;t++)rr_takes[t].valid=0;
    rr_prefs(1);
    if(fn && fn[0])INVALIDATE((char *)fn[0]+0x38);
}
const char *rr_text(void)
{return rr_hook==2?"REC REPLACE: N/A":rr_on?"REC REPLACE: ON":"REC REPLACE: OFF";}
__asm__(".text\n.globl rr_label\nrr_label:\n"
        "  move.l %a0,-(%sp)\n"
        "  jsr rr_text\n"
        "  move.l (%sp),%a0\n"
        "  pea 3(%sp)\n"                                /* the allocator argument: unused */
        "  move.l %d0,-(%sp)\n"
        "  move.l %a0,-(%sp)\n"
        "  jsr 0x401bf31e\n"                            /* std::string(const char *) */
        "  lea 12(%sp),%sp\n"
        "  move.l (%sp)+,%d0\n"
        "  rts\n");
void rr_select(const u32 *fn){rr_set(rr_on^1u,fn);}
void rr_change(const u32 *fn,void *item,int amount){(void)item;rr_set(amount>0,fn);}
void rr_draw(const u32 *fn,void *item,void *bmp,int x,int y)
{
    /* A record dot in a ring. */
    static const u32 pixels[9]={0x1c000000u,0x22000000u,0x41000000u,0x9c800000u,0x9c800000u,
                                0x9c800000u,0x41000000u,0x22000000u,0x1c000000u};
    (void)fn;(void)item;
    st_settings_icon(bmp,x,y,pixels);
}
void rr_settings(void *menu)
{
    extern void rr_label(void);
    static const void *row[4]={(const void *)rr_label,(const void *)rr_select,
                               (const void *)rr_draw,(const void *)rr_change};
    if(rr_host)rr_host->additem(menu,row);
}

static int initialize(const struct st_smz_api *api)
{
    const struct st_machine_host_api *h;
    if(!api || !api->ui || !(h=api->ui->host) || h->version<10 || !h->additem)return 1;
    rr_host=h;
    rr_prefs(0);
    return 0;
}
static const struct st_smz_subscription subscriptions[]={
    {ST_EV_TICK,(void (*)(void))rr_tick},
    {ST_EV_SETTINGS,(void (*)(void))rr_settings}};
const struct st_smz_module recreplace_module={"REC REPLACE",initialize,subscriptions,2};
