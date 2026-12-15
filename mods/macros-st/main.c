/* SPDX-License-Identifier: GPL-2.0-or-later
 * macros-st: Performance Macros. README.md describes the behaviour.
 *
 * After the Analog Four MKII's PERFORMANCE mode (its manual, 9.3). Hold FUNC
 * and tap FX twice quickly: the PERFORMANCE page opens over the current
 * screen. Knobs A..H turn macros 1..8. PAGE opens SETUP (CONFIGURE, RENAME);
 * FUNC + a knob push opens that macro's MODULATION SETUP: four columns,
 * knobs A..D the parameters (pushed: the tracks), E..H the depths, LEVEL a
 * preview (pushed: bipolar). NO goes back, then closes. A parameter page key
 * (TRIG, SYN, FLTR, AMP, LFO) closes the page and goes to that page.
 *
 * A macro moves each target away from a base: target = base + span x depth
 * x position x 2 / 127^2, position 0..127 or, bipolar, -64..+63. The base is
 * the target's value minus the macro's current share, read the first time
 * the macro moves after the page opens, the pattern changes or the
 * destination is edited. Targets are written through the native Sound setter,
 * as a knob edit is, once per tick. Positions, destinations, names and the
 * bipolar setting belong to the pattern (its Kit) and are saved with it
 * (persist.c). The pages are drawn by ui.c.
 *
 * Firmware facts used here (OS 1.42), all from this repository's notes:
 *   key IDs and flags          core-st/README.md ("The key ID is a 32-bit word")
 *   held keys 40102f40         playhead-st, arp-st
 *   app 4016e9c8, track 4001ff74(app + 30h)   playhead-st
 *   UI root 4016e044, manager tail +18h, frame request controller + 20h
 *                              (perffx-st, system-info-st, lfo3-st),
 *   native close 400ffec6      arp-st, recorder-st, sample-manager-st (1.42;
 *                              400ffd02 in MACHINE-REFERENCE.md is 1.41)
 *   application 444e23f4 (vtable 401c5708), KitActive +130h (vtable 401c3694)
 *                              ADAPTING.md core 2.9, comp-st
 *   track model 4000f04c, Sound getter vtable +28h, SoundParameterSet proxy
 *   401c3d4c, Sound setter 40013304(proxy, id, value, track, record, notify):
 *   it writes Sound + 14h + 2 * 400a5cc2(id) (1.42 disassembly; it is entry
 *   +78h of that proxy's vtable)
 *                              recorder-st save.c
 *   slot -> engine ID 400a6464(slot, type), flags 400a66e2(id) & 200h (the
 *   LFO destination capability)  lfo3-st ui.c (prepare_track)
 *   short label 40012b24(0, id)  core-st machine-destination-labels.s
 *   range 400a6340(id), the {min, max, initial} words returned through A0
 *                              (the 52-byte record +8 at 4022d83c; core-st
 *                              hooks it for bank machine IDs, query 13)
 * Checked by running the stock 1.42 routines in Unicorn: for every stock
 * machine type and LFO-destination slot (2,508 pairs) the setter's slot,
 * 400a5cc2(400a6464(slot, type)), is the slot itself, so the value the module
 * reads at Sound + 14h + 2 * slot is the one the setter writes. Only 1,615 of
 * those destinations span 0..7f00; others are 0..7ffe, 0..1700, 0..600,
 * 0..400, 0..100, 2800..5800 and more, hence the range lookup.
 *
 *   the FX key is ID 7         MainScreen's key switch 40033f0a: FUNC + 7
 *                              pushes PrePostRoutingMenuView (4004be26, the
 *                              ANALOG FX BLOCK ROUTING menu); the track
 *                              selection at 40046518 maps key 7 to track 12
 */
#include "macros.h"
#include <syntakt/kit.h>
#define DATA __attribute__((section(".data")))
#define KEY_FUNC 1u
#define KEY_TRK 2u
#define KEY_FX 7u
#define KEY_YES 12u
#define KEY_NO 13u
#define KEY_UP 14u
#define KEY_DOWN 15u
#define KEY_LEFT 16u
#define KEY_RIGHT 17u
#define KEY_PAGE 18u
#define KEY_LEVEL_PUSH 48u              /* core-st README: LEVEL push = 48 */
#define KEY_PAGE_FIRST 19u               /* TRIG, SYN, FLTR, AMP, LFO: 19..23 */
#define KEY_PAGE_LAST 23u
#define KEY_TRIG_FIRST 24u               /* trig keys 1..16: 24..39 */
#define KEY_TRIG_LAST 39u
#define KEY_PUSH_FIRST 40u               /* encoder pushes A..H: 40..47 */
#define KEY_PUSH_LAST 47u
#define FLAG_PRESS 1u
#define FLAG_FUNC 2u
#define FLAG_REPEAT 8u
#define ENC_LEVEL 9u
#define DOUBLE_TAP 12u                   /* ticks (30 a second): 400 ms */
#define UNKNOWN 0xffffffffu
/* Host tests (tests/test_st_macros_input.c) replace these native calls. */
/* The firmware returns pointers in D0 (40012b24 leaves A0 at its table;
 * through core-st's hook A0 is the caller's own). m68k-elf GCC reads a
 * returned pointer from D0, m68k-linux GCC from A0: 0.2.0 was built with
 * the latter, and MODULATION SETUP read its parameter labels through a stale
 * A0 and crashed. Every native that returns a pointer is declared to return
 * a u32, which both compilers take from D0. */
#define NATIVE(at,type) ((type)(at))
#ifndef MACROS_NATIVES
#define HELD ((u32 (*)(u32))0x40102f40u)
#define APP() ((u8 *)NATIVE(0x4016e9c8u,u32 (*)(void))())
#define TRACK_INDEX ((u32 (*)(void *))0x4001ff74u)
#define UI() ((u8 *)NATIVE(0x4016e044u,u32 (*)(void))())
#define VIEW_CLOSE ((void (*)(void *))0x400ffec6u)
/* The manager's deferred cleanup (recorder-st, the same double press): it
 * removes the closed view now, not at the next key the native manager
 * handles (which was the FUNC release). */
#define MANAGER_CLEANUP ((void (*)(void *))0x40101068u)
/* Native encoder travel (arp-st view.c): ticks x1 (x8 pressed), the pressed
 * flag, then the stock increment with the choices table: 1/256 of a value. */
#define ENC_TICKS ((int (*)(const void *,u32,u32))0x400f6866u)
#define ENC_PRESSED ((u32 (*)(const void *))0x400f6884u)
#define ENC_TRAVEL ((int (*)(void *,u32,int,u32,u32))0x400f6a96u)
#define TRACK_MODEL(a,t) ((u8 *)NATIVE(0x4000f04cu,u32 (*)(void *,u32))(a,t))
#define SET_PARAM ((void (*)(void *,u32,u32,u32,u32,u32))0x40013304u)
#define SLOT_ID ((u32 (*)(u32,u32))0x400a6464u)
#define PARAM_FLAGS ((u32 (*)(u32))0x400a66e2u)
#define SHORT_LABEL(o,id) ((const char *)NATIVE(0x40012b24u,u32 (*)(void *,u32))(o,id))
#define RANGE macros_native_range
/* {min, max, initial} of an engine ID: the native range copy returns its
 * 12-byte result through A0 (400a6340: 4011613c copies the record's +8). */
u32 macros_native_range(u32 id,s32 *out);
__asm__(".text\n.globl macros_native_range\nmacros_native_range:\n"
        "  movea.l 8(%sp),%a0\n"
        "  move.l 4(%sp),-(%sp)\n"
        "  jsr 0x400a6340\n"
        "  addq.l #4,%sp\n"
        "  rts\n");
#endif
#define MAIN_SCREEN 0x401c849cu
#define ENC_CHOICES 0x443db178u          /* the native choices table, as arp-st */
#define SOUND_PROXY 0x401c3d4cu         /* SoundParameterSet, as recorder-st */
#define LFO_DEST 0x200u                  /* destination capability, as lfo3-st */

static const struct st_machine_host_api *host DATA=0;
static u32 taken[4] DATA={0};                  /* releases of presses consumed here */
static u32 ticks DATA=0;
static struct {u32 pending,tick;u8 *top;} tap DATA={0,0,0};
static s32 bases[MACROS_COUNT][MACROS_DESTS] DATA;
/* Moves not yet written: macro m moved from moved_from[m] (bit m of moved).
 * The targets are written once per tick, so a fast turn never queues
 * setter calls behind the encoder events. */
static u32 moved DATA=0,moved_kit DATA=MACROS_KITS;
static u8 moved_from[MACROS_COUNT] DATA;
/* Native encoder state: one 20-byte record per field at +20 * (field + 1). */
#define ENC_FIELDS 9u                    /* A..H and LEVEL */
static u8 enc_state[20*(ENC_FIELDS+1)] DATA;
static int enc_rest[ENC_FIELDS] DATA;
static u32 based[MACROS_COUNT] DATA={0};     /* bit d: bases[m][d] is current */

static u32 word(const void *p,u32 at){return *(const u32 *)((const u8 *)p+at);}
/* A redraw only marks the page: the next TICK asks the frame controller for
 * a frame (controller + 20h, as perffx-st, system-info-st and lfo3-st), and
 * the native frame calls DRAW. 0.2.0 composed and sent the whole screen
 * (40100966) from inside every key, encoder and tick event: each knob step
 * cost a full native compose and LCD transfer, and a compose from TICK could
 * run inside the native one. */
static u32 frame DATA=0;
static void redraw(void){macros_ui.dirty=1;frame=1;}
static void forget_bases(void){u32 m;for(m=0;m<MACROS_COUNT;m++)based[m]=0;}
static void enc_reset(void)
{
    u32 i;
    for(i=0;i<sizeof(enc_state);i++)((volatile u8 *)enc_state)[i]=0;
    for(i=0;i<ENC_FIELDS;i++)enc_rest[i]=0;
}
/* Whole values for one turn of field f, as the native pages count them. */
static int enc_steps(u32 f,const void *event)
{
    int delta,steps;u32 pressed;
    if(f>=ENC_FIELDS)return 0;
    delta=ENC_TICKS(event,1,8);pressed=ENC_PRESSED(event);
    delta=ENC_TRAVEL(enc_state,f,delta,ENC_CHOICES,pressed&255u);
    if(!delta)return 0;
    if((delta<0)!=(enc_rest[f]<0))enc_rest[f]=0;
    enc_rest[f]+=delta;steps=enc_rest[f]/256;enc_rest[f]-=steps*256;
    return steps;
}
static u32 active_track(void){u8 *app=APP();return app?TRACK_INDEX(app+0x30):UNKNOWN;}
/* The top view of the UI manager's stack (tail link +18h, node view +8h). */
static u8 *stack_top(void)
{
    u8 *root=UI(),*m,*n;
    if(!root)return 0;
    m=root+0x40;n=*(u8 **)(m+0x18);
    return n && n!=m+0x14?*(u8 **)(n+8):0;
}

/* ---- targets ---- */
u32 macros_dest_id(u32 track,u32 slot)
{
    u32 type,id;
    if(track>=MACROS_TRACKS || !slot || slot>MACROS_SLOTS)return 0;
    if((type=st_kit_track_machine(track))==0xffu)return 0;
    if(!(id=SLOT_ID(slot,type)))return 0;
    return PARAM_FLAGS(id)&LFO_DEST?id:0;
}
const char *macros_dest_label(u32 track,u32 slot)
{
    u32 id=macros_dest_id(track,slot);
    return id?SHORT_LABEL(0,id):0;
}
u32 macros_next_slot(u32 track,u32 slot,int dir)
{
    u32 i,s=slot>MACROS_SLOTS?0:slot;
    for(i=0;i<=MACROS_SLOTS;i++){
        s=dir>0?(s>=MACROS_SLOTS?0:s+1u):(s?s-1u:MACROS_SLOTS);
        if(!s || macros_dest_id(track,s))return s;
    }
    return 0;
}
/* KitActive, validated as COMP does, or 0. */
static u8 *kit_active(void)
{
    u32 app=*(const volatile u32 *)0x444e23f4u;u8 *a;
    if(app<0x40000000u || app>=0x48000000u || (app&3u) || *(const volatile u32 *)app!=0x401c5708u)return 0;
    a=(u8 *)(app+0x130u);
    return *(const volatile u32 *)a==0x401c3694u?a:0;
}
/* The track's model, when its Sound is the playing Kit's (kit.h); else 0. */
static u8 *track_model(u32 t,const volatile u8 **sound)
{
    u8 *a=kit_active(),*model,*s;
    if(!a || t>=MACROS_TRACKS || !(model=TRACK_MODEL(a,t)))return 0;
    s=(u8 *)((u32 (*)(void *))(*(u32 **)model)[0x28/4])(model);   /* in D0: see NATIVE */
    if(!s || s!=(const u8 *)st_kit_sound(t))return 0;
    *sound=s;return model;
}
/* A macro's share of a target's range: depth 63 at position 127 moves it
 * 126/127 of its span (for 0..7f00, 126 whole steps). A range in whole
 * steps (min and max multiples of 100h) moves in whole steps. A bipolar
 * macro's position is -64..+63, so it moves a target both ways. */
static s32 contribution(s32 depth,s32 position,s32 span,u32 whole)
{
    s32 c=span*depth*position*2/(127*127);      /* |.| < 7fff * 16256: fits */
    if(whole)c=(c+(c<0?-0x80:0x80))/0x100*0x100;
    return c;
}
static s32 position(const struct macros_set *s,u32 m,u32 v)
{return s->bipolar&(1u<<m)?(s32)v-64:(s32)v;}
/* Macro m of Kit k moved from `from` to `to` (stored 0..127 positions). */
static void apply(u32 k,u32 m,u32 from,u32 to)
{
    u32 d,id,proxy[5],whole;s32 now,target,range[3],span,a,b;const volatile u8 *sound;u8 *model;
    const struct macros_dest *p;
    a=position(&macros_live[k],m,from);b=position(&macros_live[k],m,to);
    for(d=0;d<MACROS_DESTS;d++){
        p=&macros_live[k].dest[m][d];
        if(!(id=macros_dest_id(p->track,p->slot)) || !(model=track_model(p->track,&sound)))continue;
        range[0]=range[1]=0;RANGE(id,range);
        if(range[0]<0 || range[1]>0xffff || range[1]<=range[0])continue;
        span=range[1]-range[0];whole=!(range[0]&0xff) && !(range[1]&0xff);
        now=*(const volatile u16 *)(sound+ST_SOUND_VALUES+2u*p->slot);
        if(!(based[m]&(1u<<d))){bases[m][d]=now-contribution(p->depth,a,span,whole);based[m]|=1u<<d;}
        target=bases[m][d]+contribution(p->depth,b,span,whole);
        if(target<range[0])target=range[0];
        if(target>range[1])target=range[1];
        if(target==now)continue;
        /* SoundParameterSet borrowing the track model at +10h, as recorder-st. */
        proxy[0]=SOUND_PROXY;proxy[1]=0;proxy[2]=0;proxy[3]=0;proxy[4]=(u32)model;
        /* Arguments 5 and 6 (OS 1.42, 40013304): 5 records the value as a
         * parameter lock at the current step while the sequencer plays with
         * live recording armed (40019150, gated by 400c3016: 43bd83bc and
         * the view's +169h); 6 sends the model's change notification (vtable
         * +10h, event 401c3c78), the path a knob edit's display and sound
         * take. A macro is a performance move, so no locks: 0, 1, as
         * recorder-st (and the A4: performance macros cannot be locked). */
        SET_PARAM(proxy,id,(u32)target,p->track,0,1);
    }
}

/* ---- the pages ---- */
static void go(u32 page){macros_ui.page=page;enc_reset();redraw();}
static void open_page(void)
{
    macros_ui.kit=macros_active_kit();macros_ui.row=0;macros_ui.track_mode=0;
    macros_ui.open=1;forget_bases();go(MACROS_PAGE_PERF);
    macros_leds_open(UI(),host);                /* over a native view: later, see macros_tick */
}
static void close_page(void){macros_ui.open=0;macros_ui.track_mode=0;macros_leds_close();redraw();}
static void open_mod(u32 m,u32 back)
{
    macros_ui.macro=m;macros_ui.column=0;macros_ui.track_mode=0;macros_ui.back=back;
    go(MACROS_PAGE_MOD);
}
static void open_name(u32 m)
{
    u32 i,k=macros_ui.kit;
    macros_ui.macro=m;macros_ui.cursor=0;
    for(i=0;i<MACROS_NAME;i++)macros_ui.edit[i]=k<MACROS_KITS?macros_live[k].name[m][i]:0;
    for(i=0;i<MACROS_NAME;i++)if(!macros_ui.edit[i])macros_ui.edit[i]=' ';
    go(MACROS_PAGE_NAME);
}
static void turn_macro(u32 m,int delta)
{
    u32 k=macros_ui.kit,from,to;s32 v;
    if(k>=MACROS_KITS || m>=MACROS_COUNT)return;
    macros_ui.last=m;
    from=macros_live[k].value[m];v=(s32)from+delta;
    if(v<0)v=0;
    if(v>(s32)MACROS_VALUE_MAX)v=(s32)MACROS_VALUE_MAX;
    to=(u32)v;if(to==from){redraw();return;}
    if(moved_kit!=k){moved=0;moved_kit=k;}
    if(!(moved&(1u<<m))){moved_from[m]=(u8)from;moved|=1u<<m;}
    macros_enter();macros_live[k].value[m]=(u8)to;macros_leave();
    macros_mark_changed(k);redraw();
}
/* Once per tick: write the targets of every macro that moved. */
static void apply_moves(void)
{
    u32 m,k=moved_kit;
    if(!moved)return;
    if(k>=MACROS_KITS || k!=macros_active_kit()){moved=0;return;}
    for(m=0;m<MACROS_COUNT;m++)if(moved&(1u<<m)){
        moved&=~(1u<<m);
        if(moved_from[m]!=macros_live[k].value[m])apply(k,m,moved_from[m],macros_live[k].value[m]);
    }
}
/* The A4's TRACK LEVEL push in MODULATION SETUP: unipolar 0..127 or bipolar
 * -64..+63. The macro first returns to its neutral position (0, or the
 * centre), so its targets are back at their bases; the new mode then starts
 * at its own neutral position: the sound does not jump. */
static void toggle_bipolar(u32 m)
{
    u32 k=macros_ui.kit,neutral;struct macros_set *s;
    if(k>=MACROS_KITS || m>=MACROS_COUNT)return;
    s=&macros_live[k];
    apply_moves();
    neutral=s->bipolar&(1u<<m)?64u:0u;
    if(s->value[m]!=neutral)apply(k,m,s->value[m],neutral);
    macros_enter();
    s->bipolar^=(u8)(1u<<m);s->value[m]=(u8)(s->bipolar&(1u<<m)?64u:0u);
    macros_leave();
    macros_mark_changed(k);redraw();
}
static void edit_dest(u32 r,u32 field,int delta)
{
    u32 k=macros_ui.kit,m=macros_ui.macro,t,slot;s32 depth;struct macros_dest e,*p;
    if(k>=MACROS_KITS || r>=MACROS_DESTS || !delta)return;
    p=&macros_live[k].dest[m][r];e=*p;
    if(field==0){                               /* track: --, 1..12, one per step */
        t=e.track>=MACROS_TRACKS?0:e.track+1u;
        t=delta>0?(t>=MACROS_TRACKS?0:t+1u):(t?t-1u:MACROS_TRACKS);
        e.track=t?(u8)(t-1u):MACROS_NONE;
        if(e.track==MACROS_NONE || !macros_dest_id(e.track,e.slot))e.slot=0;
    }else if(field==1){                         /* parameter: the track's LFO destinations */
        int n=delta<0?-delta:delta;
        if(e.track>=MACROS_TRACKS){t=active_track();e.track=(u8)(t<MACROS_TRACKS?t:0);}
        slot=e.slot;
        while(n--)slot=macros_next_slot(e.track,slot,delta);
        e.slot=(u8)slot;
    }else{                                      /* depth */
        depth=(s32)e.depth+delta;
        if(depth<MACROS_DEPTH_MIN)depth=MACROS_DEPTH_MIN;
        if(depth>MACROS_DEPTH_MAX)depth=MACROS_DEPTH_MAX;
        e.depth=(s8)depth;
    }
    if(e.track==p->track && e.slot==p->slot && e.depth==p->depth)return;
    apply_moves();                              /* earlier moves use the old destination */
    macros_enter();p->track=e.track;p->slot=e.slot;p->depth=e.depth;macros_leave();
    based[m]&=~(1u<<r);                         /* the next move reads this target's base again */
    macros_mark_changed(k);redraw();
}
static void clear_dest(u32 r)
{
    u32 k=macros_ui.kit,m=macros_ui.macro;struct macros_dest *p;
    if(k>=MACROS_KITS || r>=MACROS_DESTS)return;
    p=&macros_live[k].dest[m][r];
    macros_enter();p->track=MACROS_NONE;p->slot=0;p->depth=0;macros_leave();
    based[m]&=~(1u<<r);macros_mark_changed(k);redraw();
}
/* Names: the characters the naming page offers, space first. */
static const char name_chars[]=" ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-+./*#";
static void name_char(int delta)
{
    u32 n=sizeof(name_chars)-1u,i=0;char *c=&macros_ui.edit[macros_ui.cursor];
    while(i<n && name_chars[i]!=*c)i++;
    if(i>=n)i=0;
    i=(u32)(((int)i+delta%(int)n+(int)n)%(int)n);
    *c=name_chars[i];redraw();
}
static void name_cursor(int delta)
{
    int c=(int)macros_ui.cursor+delta;
    if(c<0)c=0;
    if(c>=(int)MACROS_NAME)c=(int)MACROS_NAME-1;
    macros_ui.cursor=(u32)c;redraw();
}
static void name_save(void)
{
    u32 i,n=MACROS_NAME,k=macros_ui.kit,m=macros_ui.macro;
    if(k>=MACROS_KITS)return;
    while(n && macros_ui.edit[n-1u]==' ')n--;
    macros_enter();
    for(i=0;i<MACROS_NAME;i++)macros_live[k].name[m][i]=i<n?macros_ui.edit[i]:0;
    macros_leave();
    macros_mark_changed(k);
}

/* ---- input ---- */
static int key_open(u32 key,u32 flags,u32 func)
{
    u32 press=!(flags&FLAG_REPEAT),page=macros_ui.page,c;
    if(key==KEY_FX && func)return 1;          /* FUNC + FX on the open page: nothing */
    if(key>=KEY_PAGE_FIRST && key<=KEY_PAGE_LAST){close_page();return 0;}
    /* FUNC + a knob push: that macro's MODULATION SETUP, from any page */
    if(key>=KEY_PUSH_FIRST && key<=KEY_PUSH_LAST && func){
        if(press && page!=MACROS_PAGE_NAME)open_mod(key-KEY_PUSH_FIRST,page==MACROS_PAGE_CONFIG?MACROS_PAGE_CONFIG:MACROS_PAGE_PERF);
        return 1;
    }
    if(key==KEY_YES && func)return 0;           /* FUNC + YES stays the native quick save */
    /* Trig keys: track mutes on the PERFORMANCE page (A4 9.3.4); on the
     * other pages they do nothing, so no trig lands in the pattern. */
    if(key>=KEY_TRIG_FIRST && key<=KEY_TRIG_LAST){
        if(press && page==MACROS_PAGE_PERF){macros_mute_key(APP(),key-KEY_TRIG_FIRST,func);redraw();}
        return 1;
    }
    switch(page){
    case MACROS_PAGE_PERF:
        if(key==KEY_NO){if(press)close_page();return 1;}
        if(key==KEY_PAGE){if(press){macros_ui.row=0;go(MACROS_PAGE_SETUP);}return 1;}
        return key==KEY_YES || (key>=KEY_UP && key<=KEY_RIGHT) || (key>=KEY_PUSH_FIRST && key<=KEY_PUSH_LAST);
    case MACROS_PAGE_SETUP:
        if(key==KEY_UP || key==KEY_DOWN){macros_ui.row^=1u;redraw();return 1;}
        if(key==KEY_YES){if(press){page=macros_ui.row?MACROS_PAGE_RENAME:MACROS_PAGE_CONFIG;macros_ui.row=0;go(page);}return 1;}
        if(key==KEY_NO || key==KEY_PAGE){if(press)go(MACROS_PAGE_PERF);return 1;}
        return (key>=KEY_LEFT && key<=KEY_RIGHT) || (key>=KEY_PUSH_FIRST && key<=KEY_PUSH_LAST);
    case MACROS_PAGE_CONFIG:case MACROS_PAGE_RENAME:
        if(key==KEY_UP){if(macros_ui.row)macros_ui.row--;redraw();return 1;}
        if(key==KEY_DOWN){if(macros_ui.row+1u<MACROS_COUNT)macros_ui.row++;redraw();return 1;}
        if(key==KEY_YES){
            if(press){if(page==MACROS_PAGE_CONFIG)open_mod(macros_ui.row,MACROS_PAGE_CONFIG);else open_name(macros_ui.row);}
            return 1;
        }
        if(key==KEY_NO){if(press){macros_ui.row=page==MACROS_PAGE_CONFIG?0:1;go(MACROS_PAGE_SETUP);}return 1;}
        return (key>=KEY_LEFT && key<=KEY_RIGHT) || (key>=KEY_PUSH_FIRST && key<=KEY_PUSH_LAST) || key==KEY_PAGE;
    case MACROS_PAGE_MOD:
        c=macros_ui.column;
        if(key>=KEY_PUSH_FIRST && key<KEY_PUSH_FIRST+MACROS_DESTS){
            /* A4: press knobs A-E to select track; here push A-D toggles it */
            if(press){c=key-KEY_PUSH_FIRST;macros_ui.column=c;macros_ui.track_mode^=1u<<c;redraw();}
            return 1;
        }
        if(key==KEY_LEVEL_PUSH){if(press)toggle_bipolar(macros_ui.macro);return 1;}
        if(key==KEY_UP || key==KEY_DOWN){
            edit_dest(c,macros_ui.track_mode&(1u<<c)?0u:1u,key==KEY_UP?-1:1);return 1;
        }
        if(key==KEY_LEFT || key==KEY_RIGHT){
            if(press){macros_ui.column=key==KEY_LEFT?(c?c-1u:0u):(c+1u<MACROS_DESTS?c+1u:c);redraw();}
            return 1;
        }
        if(key==KEY_YES){if(press){macros_ui.track_mode=0;redraw();}return 1;}
        if(key==KEY_NO){
            if(!press)return 1;
            if(func)clear_dest(c);
            else{macros_ui.track_mode=0;
                if(macros_ui.back==MACROS_PAGE_CONFIG){macros_ui.row=macros_ui.macro;go(MACROS_PAGE_CONFIG);}
                else go(MACROS_PAGE_PERF);}
            return 1;
        }
        return (key>=KEY_PUSH_FIRST && key<=KEY_PUSH_LAST) || key==KEY_PAGE;
    case MACROS_PAGE_NAME:
        if(key==KEY_UP || key==KEY_DOWN){name_char(key==KEY_UP?1:-1);return 1;}
        if(key==KEY_LEFT || key==KEY_RIGHT){name_cursor(key==KEY_LEFT?-1:1);return 1;}
        if(key==KEY_YES || key==KEY_NO){
            if(press){if(key==KEY_YES)name_save();macros_ui.row=macros_ui.macro;go(MACROS_PAGE_RENAME);}
            return 1;
        }
        return (key>=KEY_PUSH_FIRST && key<=KEY_PUSH_LAST) || key==KEY_PAGE;
    }
    return 0;                                   /* FUNC, TRK, trigs, transport: native */
}
static int macros_key(void *brain,void *event)
{
    u32 key=word(event,12),flags=word(event,16),bit,func;u8 *top;
    if(key>=128u)return macros_ui.open!=0;
    bit=1u<<(key&31u);
    if(!(flags&FLAG_PRESS)){
        /* FUNC released: the tracks marked with FUNC + trig change now */
        if(key==KEY_FUNC && macros_mute_marks()){macros_mute_release(APP());redraw();}
        if(!(taken[key>>5]&bit))return 0;
        taken[key>>5]&=~bit;return 1;
    }
    func=(flags&FLAG_FUNC) || HELD(KEY_FUNC);
    if(macros_ui.open){
        if(!key_open(key,flags,func))return 0;
        taken[key>>5]|=bit;return 1;
    }
    if(flags&FLAG_REPEAT)return (taken[key>>5]&bit)!=0;
    if(key!=KEY_FX || !func){tap.pending=0;return 0;}
    /* FUNC + FX: the first tap stays native (ANALOG FX BLOCK ROUTING); a
     * second within DOUBLE_TAP closes what the first opened and opens the page. */
    if(tap.pending && ticks-tap.tick<=DOUBLE_TAP){
        tap.pending=0;
        top=stack_top();
        if(top && top!=tap.top && word(top,0)!=MAIN_SCREEN){
            VIEW_CLOSE(top);
            if(brain)MANAGER_CLEANUP((u8 *)brain+0x40);
        }
        taken[key>>5]|=bit;open_page();return 1;
    }
    tap.pending=1;tap.tick=ticks;tap.top=stack_top();
    return 0;
}
static int macros_enc(void *brain,void *event)
{
    u32 e=word(event,12),page=macros_ui.page;int delta;
    (void)brain;
    if(!macros_ui.open)return 0;
    /* LEVEL stays native except in MODULATION SETUP: the A4's TRACK LEVEL
     * preview of the macro there */
    if(e==ENC_LEVEL && page!=MACROS_PAGE_MOD)return 0;
    if(e<1u || e>ENC_LEVEL)return 1;
    e--;
    if(macros_active_kit()!=macros_ui.kit){macros_ui.kit=macros_active_kit();forget_bases();}
    if(!(delta=enc_steps(e,event)))return 1;
    switch(page){
    case MACROS_PAGE_PERF:turn_macro(e,delta);break;
    case MACROS_PAGE_MOD:
        if(e==ENC_LEVEL-1u)turn_macro(macros_ui.macro,delta);
        else if(e<MACROS_DESTS){
            macros_ui.column=e;
            edit_dest(e,macros_ui.track_mode&(1u<<e)?0u:1u,delta);
            redraw();
        }else edit_dest(e-MACROS_DESTS,2,delta);
        break;
    case MACROS_PAGE_NAME:
        if(e==0)name_char(delta);
        else if(e==1)name_cursor(delta);
        break;
    case MACROS_PAGE_CONFIG:case MACROS_PAGE_RENAME:
        if(e==0){
            s32 r=(s32)macros_ui.row+delta;
            if(r<0)r=0;
            if(r>=(s32)MACROS_COUNT)r=(s32)MACROS_COUNT-1;
            macros_ui.row=(u32)r;redraw();
        }
        break;
    }
    return 1;
}
#ifndef MACROS_NATIVES
/* The tracks the sequencer mutes (livemute-st's mute.h): track mutes, or
 * every track not soloed while one is, and the pattern/song mute mask. */
u32 macros_mutes(void)
{
    u32 solo=*(const volatile u32 *)0x8000304cu;
    return ((solo?~solo:*(const volatile u32 *)0x80003048u)|*(const volatile unsigned short *)0x43bdd828u)&0x1fffu;
}
#endif
static u32 drawn_mutes DATA=0;
static void request_frame(void *ctrl){if(frame && ctrl){frame=0;((u8 *)ctrl)[0x20]=1;}}
static void macros_tick(void *ctrl)
{
    u32 k,mutes;
    ticks++;
    apply_moves();
    macros_persist_tick();
    if(tap.pending && ticks-tap.tick>DOUBLE_TAP)tap.pending=0;
    if(!macros_ui.open){request_frame(ctrl);return;}
    /* The LED view waits while a native view is on top (the FUNC mute view
     * while FUNC is held, a menu): pushed once the MainScreen is on top. */
    if(!macros_leds_shown() && !HELD(KEY_FUNC) && macros_leds_open(UI(),host))redraw();
    if((k=macros_active_kit())!=macros_ui.kit){macros_ui.kit=k;forget_bases();enc_reset();redraw();}
    if(macros_ui.page==MACROS_PAGE_PERF && (mutes=macros_mutes())!=drawn_mutes){drawn_mutes=mutes;redraw();}
    request_frame(ctrl);
}
/* Global DRAW: after the native frame and its overlays. */
static void macros_draw(void *bitmap,void *ctrl)
{
    (void)ctrl;
    if(macros_ui.open)macros_blit(bitmap);
}
static int initialize(const struct st_smz_api *api)
{
    /* The core passes service version 1 to a module with only plain
     * KEY/ENC/TICK/DRAW subscriptions (modules.c: 2 for ST_EV_VIEW, 3 for
     * ST_EV_PRE or ST_EV_NATIVE), so any version is accepted here. The
     * services needed are in api->ui (7+) and its host (20+). A nonzero
     * return rejects the whole bank. */
    if(!api || !api->version || !api->ui || api->ui->version<7 || !(host=api->ui->host) ||
       host->version<20 || !host->persistence || !host->parameter_provider)return 1;
    macros_persist_init(host);
    macros_ui.open=0;macros_ui.page=0;macros_ui.kit=MACROS_KITS;macros_ui.dirty=1;
    host->parameter_provider(macros_query);
    return 0;
}
static const struct st_smz_subscription subscriptions[]={
    {ST_EV_KEY,(void (*)(void))macros_key},
    {ST_EV_ENC,(void (*)(void))macros_enc},
    {ST_EV_TICK,(void (*)(void))macros_tick},
    {ST_EV_DRAW,(void (*)(void))macros_draw}};
const struct st_smz_module macros_module={"PERF MACROS",initialize,subscriptions,4};
