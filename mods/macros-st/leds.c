/* SPDX-License-Identifier: GPL-2.0-or-later
 * Track mutes on the trig keys, after the A4 MKII's PERFORMANCE mode (its
 * manual, 9.3.4), and the trig LEDs that show them.
 *
 * Mutes: trig keys 1..12 mute or unmute tracks 1..12, trig 13 the FX track,
 * through the native mute setter 40020386(project settings, track, muted):
 * it sets or clears bit t of the settings' +24h mask and sends
 * ProjectSettingsTrackMuteChangedInfo (vtable 401c5904) through the
 * settings' notify (vtable +10h), as the MIDI mute CC does (4008a2c6). The
 * project settings are application + 30h (40018458). 40020342(settings, t)
 * reads the bit. The MIDI mute CC calls nothing else, so the notification
 * is what reaches the sequencer's copy (80003048). With FUNC held, the keys only mark tracks; the marks
 * are applied together when FUNC is released (the A4's FUNC + trig).
 *
 * LEDs: while the page is open the module owns an invisible view on the UI
 * stack that is a LedHandler, made as perffx-st's (and arp-st's): each UI
 * frame clears the key LEDs and offers them to the stack from the top down;
 * the first setter of an LED (40008220) wins. Trig LEDs: green a playing
 * track, dim red a muted one, yellow a FUNC mark; 14..16 unlit. The view is
 * pushed only over the MainScreen or one of its children, so it waits while
 * a native view (the FUNC mute view, a menu) is on top.
 */
#include "macros.h"
#define DATA __attribute__((section(".data")))
#define LED_VIEW_BYTES 0x50u            /* the View, then its LedHandler */
#define LED_HANDLER_BYTES 12u           /* vptr and a 64-bit claim mask */
#define MUTE_KEYS 13u                    /* trig 13 is the FX track */
#ifndef MACROS_NATIVES
/* Pointers come back in D0: declared as u32 (see NATIVE in main.c). */
#define LED_MANAGER() ((void *)((u32 (*)(void))0x4016efa4u)())
#define LED_SET ((void (*)(void *,u32,u32,u32))0x40008220u)
#define VIEW_INIT ((void (*)(void *,const char *))0x400ffd6au)
#define VIEW_OPAQUE ((void (*)(void *,u32))0x400ffcb8u)
#define VIEW_DESTROY ((void (*)(void *))0x400fffc0u)
#define VIEW_INVALIDATE ((void (*)(void *))0x400ffe22u)
#define VIEW_CLOSE_LED ((void (*)(void *))0x400ffec6u)
#define STACK_PUSH ((u32 (*)(void *,void *,u32))0x40100d86u)
#define SHARED_RELEASE ((void (*)(void *))0x4016dfacu)
#define BASE_VTABLE ((const u32 *)0x40241ef4u)
#define MUTED ((u32 (*)(void *,u32))0x40020342u)
#define SET_MUTE ((void (*)(void *,u32,u32))0x40020386u)
#endif
#define SETTINGS(app) ((void *)((u8 *)(app)+0x30))
#define MAIN_VIEW 0x401c849cu

static u8 *led_view DATA=0,*led_manager DATA=0;
static u32 led_vtable[19] DATA;
static u32 marks DATA=0;                 /* FUNC held: bit t, track t to toggle */
static const char led_type_name[]="13MacrosLedView";
static const u32 led_type[8]={0x4024979cu,(u32)led_type_name,0,2,
    0x40241ebcu,2u,0x401c73a4u,(LED_VIEW_BYTES<<8)|2u};

static u8 *top_of(u8 *manager)
{
    u8 *n=*(u8 **)(manager+0x18);
    return n && n!=manager+0x14?*(u8 **)(n+8):0;
}
static int led_foreground(void)
{
    return led_view && led_manager && !led_view[0x30] && top_of(led_manager)==led_view;
}
static void led_nothing(void *handler){(void)handler;}
static void led_paint(void *handler,void *claimed,void *offered)
{
    u32 k,muted,palette,mode;void *mgr;
    (void)claimed;(void)offered;
    if(!led_view || handler!=led_view+LED_VIEW_BYTES || !macros_ui.open || !led_foreground())return;
    mgr=LED_MANAGER();muted=macros_mutes();
    for(k=0;k<16u;k++){
        mode=2;
        if(k>=MUTE_KEYS){mode=1;palette=2;}
        else if(marks&(1u<<k))palette=23;            /* yellow: FUNC mark */
        else palette=muted&(1u<<k)?4u:9u;            /* dim red muted, green playing */
        LED_SET(mgr,k+1u,mode,palette);
    }
}
static const u32 led_handler_vtable[5]={(u32)-(int)LED_VIEW_BYTES,(u32)led_type,
    (u32)led_nothing,(u32)led_nothing,(u32)led_paint};

/* The stack let go of the view (closed here, or by the OS). */
static void led_dispose(void *v)
{
    if(v==led_view){led_view=0;led_manager=0;}
    VIEW_DESTROY(v);
}
/* MainScreen::show's persistent children (perffx-st's pf_can_open). */
static int led_can_open(u8 *manager,u8 *main)
{
    static const unsigned short children[]={0x220,0xc0,0xf0,0x218,0xe8,0x228};
    u8 *top=top_of(manager);u32 i;
    if(!top)return 0;
    if(top==main)return 1;
    for(i=0;i<sizeof(children)/sizeof(children[0]);i++)if(top==*(u8 **)(main+children[i]))return 1;
    return 0;
}
/* Push the LED view over the MainScreen; 0 when something else is open. */
int macros_leds_open(void *app,const struct st_machine_host_api *host)
{
    u8 *m,*n,*main,*root,*v;void *pair[2];u32 i;
    if(led_view || !app || !host || !host->storage || !host->storage->alloc)return led_view!=0;
    m=(u8 *)app+0x40;n=*(u8 **)(m+0x1c);
    main=n && n!=m+0x14?*(u8 **)(n+8):0;            /* the highest opaque view */
    if(!main || *(const u32 *)main!=MAIN_VIEW || !led_can_open(m,main))return 0;
    root=(u8 *)((u32 (*)(u32))host->storage->alloc)(16u+LED_VIEW_BYTES+LED_HANDLER_BYTES);
    if((u32)root<0x40000000u)return 0;
    *(u32 *)root=0x401c9910u;*(u32 *)(root+4)=1;*(u32 *)(root+8)=1;
    v=root+16;*(u8 **)(root+12)=v;
    VIEW_INIT(v,"PERF MACROS");
    VIEW_OPAQUE(v,0);                               /* not opaque: MainScreen stays */
    for(i=0;i<19u;i++)led_vtable[i]=BASE_VTABLE[i];
    led_vtable[1]=(u32)led_type;led_vtable[2]=(u32)led_dispose;
    *(u32 **)v=led_vtable+2;
    *(const u32 **)(v+LED_VIEW_BYTES)=led_handler_vtable+2;
    *(u32 *)(v+LED_VIEW_BYTES+4)=0;*(u32 *)(v+LED_VIEW_BYTES+8)=0;
    led_view=v;led_manager=m;
    pair[0]=v;pair[1]=root;
    STACK_PUSH(m,pair,0);
    SHARED_RELEASE(pair+1);
    VIEW_INVALIDATE(v);
    return 1;
}
void macros_leds_close(void)
{
    u8 *v=led_view;
    marks=0;
    if(v){VIEW_CLOSE_LED(v);if(v==led_view){led_view=0;led_manager=0;}}
}
u32 macros_leds_shown(void){return led_view!=0;}

/* ---- mutes ---- */
static void toggle(void *app,u32 t)
{
    if(!app || t>=MUTE_KEYS)return;
    SET_MUTE(SETTINGS(app),t,(MUTED(SETTINGS(app),t)&0xffu)?0u:1u);
}
/* A trig key on the PERFORMANCE page: k 0..15. */
void macros_mute_key(void *app,u32 k,u32 func)
{
    if(k>=MUTE_KEYS)return;
    if(func)marks^=1u<<k;
    else toggle(app,k);
}
/* FUNC released: the marked tracks change together. */
void macros_mute_release(void *app)
{
    u32 t,m=marks;
    marks=0;
    for(t=0;t<MUTE_KEYS;t++)if(m&(1u<<t))toggle(app,t);
}
u32 macros_mute_marks(void){return marks;}
