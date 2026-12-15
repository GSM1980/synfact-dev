/* SPDX-License-Identifier: GPL-2.0-or-later
 * Host test for macros-st's input and targets (main.c), with its record and
 * pages linked in. The native calls are test doubles; the firmware words the
 * module reads directly (the application singleton 444e23f4, the playing Kit
 * pointer 43bd843c and the live Kits at 41ad6134) are mapped at their own
 * addresses in this 32-bit process. Nothing here executes firmware: the
 * gesture, the learning of the FX key, the settings page, the offsets and
 * their clamping, pattern changes and the deferred mirror re-encode are what
 * is checked (the FX key is ID 7). Build:
 *
 *   gcc -m32 -O2 -I elekloader/sdk/include -I mods/macros-st \
 *       tests/test_st_macros_input.c -o out/check/macros-input
 */
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
typedef unsigned int u32_t;
static u32_t held[64],track_now,composes,closes,sets,last_set[4];
static void *closed_view;
static unsigned char root[0x100],node[16],main_view[4],routing_view[4],app_dummy[0x40];
static u32_t held_fn(u32_t k){return k<64?held[k]:0;}
static unsigned char *app_fn(void){return app_dummy;}
static u32_t track_fn(void *p){(void)p;return track_now;}
static unsigned char *ui_fn(void){return root;}
static void close_fn(void *v){closed_view=v;closes++;}
static u32_t cleanups;static void *cleanup_manager;
static void cleanup_fn(void *m){cleanup_manager=m;cleanups++;}
/* Native encoder travel without acceleration: one value per tick of delta. */
static u32_t enc_calls;
static int ticks_fn(const void *e,u32_t one,u32_t eight){(void)one;(void)eight;enc_calls++;return (int)((const u32_t *)e)[4];}
static u32_t pressed_fn(const void *e){(void)e;return 0;}
static int travel_fn(void *state,u32_t field,int delta,u32_t table,u32_t pressed)
{(void)state;assert(field<9 && table==0x443db178u && pressed==0);return delta*256;}
struct fake_model {u32_t vtable;u32_t track;};
static struct fake_model models[12];
static u32_t vtable[16];
static unsigned char *sound_of(u32_t t);
static unsigned char *getter(void *m){return sound_of(((struct fake_model *)m)->track);}
static unsigned char *model_fn(void *kit,u32_t t){(void)kit;return t<12?(unsigned char *)&models[t]:0;}
static void set_fn(void *proxy,u32_t id,u32_t value,u32_t track,u32_t publish,u32_t notify)
{
    u32_t *p=proxy;
    assert(p[0]==0x401c3d4cu && p[4]==(u32_t)&models[track] && publish==0 && notify==1);
    assert(id>0x1000u && id<=0x1000u+70u && value<=0x7ffeu);
    *(unsigned short *)(sound_of(track)+0x14+2*(id-0x1000u))=(unsigned short)value;
    sets++;last_set[0]=id;last_set[1]=value;last_set[2]=track;
}
static u32_t slot_fn(u32_t slot,u32_t type){(void)type;return slot?0x1000u+slot:0;}
static u32_t flags_fn(u32_t id){return (id-0x1000u)%2u?0x200u:0x10u;}   /* odd slots are LFO destinations */
static const char *label_fn(void *z,u32_t id){(void)z;(void)id;return "PRM";}
/* Ranges as the stock table has them: slot 1 0..7f00, slot 3 0..400 (five
 * whole steps), slot 5 2800..5800, slot 7 0..7ffe (fine), others 0..7f00. */
static void range_fn(u32_t id,int *r)
{
    u32_t s=id-0x1000u;r[0]=0;r[1]=0x7f00;r[2]=0;
    if(s==3)r[1]=0x400;
    if(s==5){r[0]=0x2800;r[1]=0x5800;}
    if(s==7)r[1]=0x7ffe;
}
#define MACROS_NATIVES
#define HELD held_fn
#define APP app_fn
#define TRACK_INDEX track_fn
#define UI ui_fn
#define VIEW_CLOSE close_fn
#define TRACK_MODEL model_fn
#define SET_PARAM set_fn
#define SLOT_ID slot_fn
#define PARAM_FLAGS flags_fn
#define SHORT_LABEL label_fn
#define RANGE range_fn
#define MANAGER_CLEANUP cleanup_fn
#define ENC_TICKS ticks_fn
#define ENC_PRESSED pressed_fn
#define ENC_TRAVEL travel_fn
static u32_t mutes_fake;
u32_t macros_mutes(void){return mutes_fake;}
static void lock(void *m){(void)m;}
#define MACROS_MUTEX_LOCK lock
#define MACROS_MUTEX_UNLOCK lock
static int blits;
static void ctor(void *b,unsigned w,unsigned h,const void *p,const void *m){(void)b;(void)w;(void)h;(void)p;(void)m;}
static void blit(void *t,const void *b,int x,int y,unsigned f){(void)t;(void)b;(void)x;(void)y;(void)f;blits++;}
#define BITMAP_CTOR ctor
#define BLIT blit
/* leds.c's natives: the mute setter on application + 30h, and the LED view. */
static u32_t mute_mask,mute_sets,leds_pushed,leds_closed,led_colour[17],led_mode[17];
static unsigned char led_mem[0x100];static void *pushed_view;
static u32_t muted_fn(void *settings,u32_t t){assert(settings==app_dummy+0x30 && t<13);return mute_mask>>t&1u;}
static void set_mute_fn(void *settings,u32_t t,u32_t on){assert(settings==app_dummy+0x30 && t<13 && on<2);mute_mask=on?mute_mask|1u<<t:mute_mask&~(1u<<t);mute_sets++;}
static void *led_manager_fn(void){return led_mem;}
static void led_set_fn(void *m,u32_t led,u32_t mode,u32_t pal){assert(m==led_mem && led>=1 && led<=16);led_mode[led]=mode;led_colour[led]=pal;}
static void view_init_fn(void *v,const char *n){(void)v;(void)n;}
static void view_opaque_fn(void *v,u32_t o){(void)v;assert(o==0);}
static void view_destroy_fn(void *v){(void)v;}
static void view_invalidate_fn(void *v){(void)v;}
static void set_top(void *view);
static u32_t push_fn(void *m,void *pair,u32_t z){(void)m;(void)z;pushed_view=((void **)pair)[0];set_top(pushed_view);leds_pushed++;return 1;}
static void view_close_led_fn(void *v){assert(v==pushed_view);leds_closed++;}
static void release_fn(void *p){(void)p;}
static const u32_t base_vtable[19];
#define LED_MANAGER led_manager_fn
#define LED_SET led_set_fn
#define VIEW_INIT view_init_fn
#define VIEW_OPAQUE view_opaque_fn
#define VIEW_DESTROY view_destroy_fn
#define VIEW_INVALIDATE view_invalidate_fn
#define VIEW_CLOSE_LED view_close_led_fn
#define STACK_PUSH push_fn
#define SHARED_RELEASE release_fn
#define BASE_VTABLE base_vtable
#define MUTED muted_fn
#define SET_MUTE set_mute_fn
#include "../mods/macros-st/main.c"
#include "../mods/macros-st/persist.c"
#include "../mods/macros-st/ui.c"
#include "../mods/macros-st/leds.c"

static unsigned char *sound_of(u32_t t){return (unsigned char *)st_kit_sound(t);}
static u32_t prefs_used,changed[128];
static int prefs_fn(unsigned k,unsigned *v,unsigned n,unsigned w){(void)k;(void)v;(void)n;(void)w;prefs_used++;return 0;}
static int kit_changed_fn(unsigned k){changed[k]++;return 1;}
static unsigned zero(unsigned x){(void)x;return 0;}
static int providers;static int (*provider)(unsigned,unsigned *,void *,unsigned *);
static void provider_fn(int (*q)(unsigned,unsigned *,void *,unsigned *)){provider=q;providers++;}
static const struct st_persistence_api fake_persistence={20,zero,zero,zero,kit_changed_fn,prefs_fn};
static struct st_machine_host_api fake_host;
static unsigned char view_heap[0x200];static u32_t allocs;
static void *alloc_fn(unsigned n){assert(n<=sizeof(view_heap));allocs++;return view_heap;}
static void free_fn(void *p){(void)p;}
static const struct st_storage_io fake_storage={0,0,0,alloc_fn,free_fn};
static struct st_machine_ui_api fake_ui;
static struct st_smz_api fake_api;

static void *map(u32_t at,u32_t bytes)
{
    void *p=mmap((void *)at,bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    assert(p==(void *)at);return p;
}
static int (*cb(u32_t ev))(void *,void *)
{u32_t i;for(i=0;i<macros_module.count;i++)if(macros_module.subscriptions[i].event==ev)return (int (*)(void *,void *))macros_module.subscriptions[i].callback;assert(0);return 0;}
static unsigned char brain[0x100];
static int key(u32_t k,u32_t flags){u32_t e[5]={0,0,0,k,flags};return cb(ST_EV_KEY)(brain,e);}
static int press(u32_t k,u32_t func){return key(k,1u|(func?2u:0u));}
static int release(u32_t k){return key(k,0x10u);}
/* The frame controller: TICK sets +20h to ask for a frame; the native
 * frame clears it. Never a compose from inside an event. */
static unsigned char ctrl[0x40];
static void tick(u32_t n){while(n--){ctrl[0x20]=0;((void (*)(void *))cb(ST_EV_TICK))(ctrl);if(ctrl[0x20])composes++;}}
/* A turn, then the tick that writes its targets. */
static int enc_raw(u32_t e,int d){u32_t ev[5]={0,0,0,e,(u32_t)d};return cb(ST_EV_ENC)(brain,ev);}
static int enc(u32_t e,int d){int r=enc_raw(e,d);tick(1);return r;}
static void draw(void){((void (*)(void *,void *))cb(ST_EV_DRAW))(0,0);}
static void set_top(void *view){*(u32_t *)(node+8)=(u32_t)view;}
static void play_kit(u32_t k){*(volatile u32_t *)0x43bd843cu=MACROS_KIT_BASE+k*MACROS_KIT_BYTES;}
static unsigned short value(u32_t t,u32_t slot){return *(unsigned short *)(sound_of(t)+0x14+2*slot);}
static void set_value(u32_t t,u32_t slot,unsigned short v){*(unsigned short *)(sound_of(t)+0x14+2*slot)=v;}

int main(void)
{
    u32_t t,i0,app_at=0x444e3000u;
    map(0x444e2000u,0x2000);map(0x43bd8000u,0x1000);map(0x41ad6000u,0xb1000);
    *(u32_t *)0x444e23f4u=app_at;*(u32_t *)app_at=0x401c5708u;*(u32_t *)(app_at+0x130)=0x401c3694u;
    for(t=0;t<12;t++){models[t].vtable=(u32_t)vtable;models[t].track=t;}
    vtable[0x28/4]=(u32_t)getter;
    *(u32_t *)(root+0x40+0x18)=(u32_t)node;*(u32_t *)(root+0x40+0x1c)=(u32_t)node;
    *(u32_t *)main_view=0x401c849cu;set_top(main_view);
    play_kit(0);
    for(t=0;t<12;t++)sound_of(t)[0xa2]=(unsigned char)(t<8?1:30);   /* machine types */

    /* The service version as core-st modules.c computes it for this module's
     * subscriptions: 1, unless one is VIEW (2) or PRE/NATIVE (3). 0.1.0 asked
     * for 3, so the real core rejected the bank. */
    {u32_t i,e;fake_api.version=1;
     for(i=0;i<macros_module.count;i++){e=macros_module.subscriptions[i].event;
        if(e&ST_EV_VIEW && fake_api.version<2)fake_api.version=2;
        if(e&ST_EV_PRE || e==ST_EV_NATIVE)fake_api.version=3;}
     assert(fake_api.version==1);}
    /* The bank refuses an older host; then binds as a provider. */fake_api.ui=&fake_ui;fake_ui.version=10;fake_ui.host=&fake_host;
    fake_host.storage=&fake_storage;fake_host.version=19;fake_host.persistence=&fake_persistence;fake_host.parameter_provider=provider_fn;
    assert(macros_module.init(&fake_api)!=0);
    fake_host.version=25;
    assert(macros_module.init(&fake_api)==0 && providers==1 && provider==macros_query);

    /* Only FUNC + FX (7) counts: other keys twice with FUNC, or FX without it, do nothing. */
    assert(!press(5,1) && !press(5,1) && !press(8,1) && !press(8,1) && !macros_ui.open);
    assert(!press(7,0) && !press(7,0) && !macros_ui.open);
    tick(13);

    /* FUNC + FX once: native (routing opens). Too slow a second tap: native again. */
    assert(!press(7,1));set_top(routing_view);assert(!release(7));
    tick(13);set_top(main_view);              /* the slow second tap closed it natively */
    assert(!press(7,1));set_top(routing_view);assert(!macros_ui.open);
    /* Within 400 ms: the routing view is closed and the page opens. */
    tick(3);assert(press(7,1)==1 && macros_ui.open && macros_ui.page==0);
    assert(closes==1 && closed_view==routing_view);
    assert(cleanups==1 && cleanup_manager==brain+0x40);  /* removed now, not at FUNC's release */
    assert(release(7)==1);                     /* its release is consumed */
    assert(!release(1));                       /* FUNC stays native */
    set_top(main_view);
    /* The LED view: not over the routing view or while FUNC is held (its
     * mute view); pushed at the first tick with the MainScreen on top. */
    assert(!leds_pushed && !macros_leds_shown());
    held[1]=1;tick(1);assert(!leds_pushed);held[1]=0;
    tick(1);assert(leds_pushed==1 && allocs==1 && pushed_view==view_heap+16 && macros_leds_shown());
    tick(1);assert(leds_pushed==1);
    composes=0;draw();assert(blits==1);
    /* A fast turn between two frames: no frame from inside the events,
     * one frame request at the next tick, none after that. */
    {u32_t v=macros_live[0].value[0],last=macros_ui.last;tick(1);composes=0;
     for(t=0;t<20;t++)assert(enc_raw(1,1)==1);
     for(t=0;t<20;t++)assert(enc_raw(1,-1)==1);
     assert(composes==0);tick(1);assert(composes==1);tick(1);assert(composes==1);
     assert(macros_live[0].value[0]==v);macros_ui.last=last;}

    /* While open: TRK, trigs, transport and LEVEL stay native on the
     * PERFORMANCE page; arrows, YES and plain pushes are ours. */
    assert(macros_ui.page==MACROS_PAGE_PERF);
    assert(!press(2,0) && !release(2) && !press(10,0));
    /* Trig keys mute (A4 9.3.4): trig 1 track 1, trig 13 FX; their releases are ours. */
    assert(press(24,0)==1 && mute_mask==1u && release(24)==1);
    assert(press(36,0)==1 && mute_mask==(1u|1u<<12) && release(36)==1);
    assert(press(24,0)==1 && mute_mask==1u<<12 && release(24)==1);
    assert(press(37,0)==1 && press(39,0)==1 && mute_mask==1u<<12);   /* 14..16: nothing */
    /* FUNC + trig marks; the marks change together on FUNC's release. */
    mute_sets=0;held[1]=1;
    assert(press(26,1)==1 && press(27,1)==1 && press(27,1)==1 && press(36,1)==1 && !mute_sets);
    assert(macros_mute_marks()==(1u<<2|1u<<12));
    /* LEDs: green playing, dim red muted, yellow marked, 14..16 unlit. */
    mutes_fake=1u<<12|1u<<5;
    led_paint(pushed_view+LED_VIEW_BYTES,0,0);
    assert(led_colour[1]==9 && led_colour[6]==4 && led_colour[3]==23 && led_colour[13]==23);
    assert(led_mode[14]==1 && led_mode[16]==1 && led_mode[1]==2);
    held[1]=0;assert(!release(1));               /* FUNC's release stays native */
    assert(mute_sets==2 && mute_mask==1u<<2 && !macros_mute_marks());
    mutes_fake=0;
    assert(press(14,0)==1 && release(14)==1 && press(40,0)==1 && release(40)==1);
    assert(enc(9,3)==0);                       /* LEVEL: native here */
    assert(press(48,0)==0);                    /* LEVEL push: native here */
    assert(press(12,0)==1 && release(12)==1);  /* YES: ours */
    assert(press(12,1)==0);                    /* FUNC + YES: the native quick save */

    /* PAGE: SETUP (CONFIGURE, RENAME); YES on CONFIGURE: the macro list;
     * DOWN twice, YES: macro C's MODULATION SETUP; NO back to the list. */
    assert(press(18,0)==1 && macros_ui.page==MACROS_PAGE_SETUP && macros_ui.row==0);
    assert(press(12,0)==1 && macros_ui.page==MACROS_PAGE_CONFIG && macros_ui.row==0);
    assert(press(15,0)==1 && press(15,0)==1 && macros_ui.row==2);
    assert(press(12,0)==1 && macros_ui.page==MACROS_PAGE_MOD && macros_ui.macro==2);
    assert(press(13,0)==1 && macros_ui.page==MACROS_PAGE_CONFIG && macros_ui.row==2);
    assert(press(13,0)==1 && macros_ui.page==MACROS_PAGE_SETUP);
    assert(press(13,0)==1 && macros_ui.page==MACROS_PAGE_PERF && macros_ui.open);

    /* FUNC + push C: straight to macro C's MODULATION SETUP. Push A: knob A
     * chooses the track (A4: press the knob); push again: A turns through
     * the track's LFO destinations; E sets the depth. */
    assert(press(42,1)==1 && macros_ui.page==MACROS_PAGE_MOD && macros_ui.macro==2 && macros_ui.back==MACROS_PAGE_PERF);
    assert(press(40,0)==1 && (macros_ui.track_mode&1));
    assert(enc(1,1)==1 && macros_live[0].dest[2][0].track==0 && macros_live[0].dest[2][0].slot==0);
    assert(press(40,0)==1 && !(macros_ui.track_mode&1));
    assert(enc(1,1)==1 && macros_live[0].dest[2][0].slot==1);
    assert(enc(1,1)==1 && macros_live[0].dest[2][0].slot==3);           /* even slots skipped */
    assert(press(14,0)==1 && macros_live[0].dest[2][0].slot==1);        /* UP: the previous one */
    assert(enc(5,25)==1 && macros_live[0].dest[2][0].depth==25);
    assert(enc(5,100)==1 && macros_live[0].dest[2][0].depth==63);       /* clamped */
    assert(enc(5,-43)==1 && macros_live[0].dest[2][0].depth==20);
    /* Column B: track 6 (index 5), first destination, depth -10. Turning B
     * on an empty column takes the active track (here track 1, index 0). */
    assert(press(41,0)==1 && macros_ui.column==1 && (macros_ui.track_mode&2));
    for(t=0;t<6;t++)enc(2,1);
    assert(macros_live[0].dest[2][1].track==5);
    assert(press(12,0)==1 && !macros_ui.track_mode);                    /* YES: back to parameters */
    assert(enc(2,1)==1 && macros_live[0].dest[2][1].slot==1);
    assert(enc(6,-10)==1 && macros_live[0].dest[2][1].depth==-10);
    assert(sets==0);                           /* setting up moves nothing */

    /* LEVEL previews the macro (A4: TRACK LEVEL); NO back to PERFORMANCE. */
    set_value(0,1,0x2000);set_value(5,1,0x0300);
    assert(enc(9,64)==1 && macros_live[0].value[2]==64);
    /* 20 x 64 x 2 / 127 = 20 steps up; -10 x 64 x 2 / 127 = -10 steps, clamped at 0. */
    assert(value(0,1)==0x2000+(20<<8) && value(5,1)==0);
    assert(press(13,0)==1 && macros_ui.page==MACROS_PAGE_PERF && macros_ui.open);
    /* Back to 0: track 1 returns to its base; track 6 returns to 3 steps. */
    assert(enc(3,-64)==1 && macros_live[0].value[2]==0 && macros_ui.last==2);
    assert(value(0,1)==0x2000 && value(5,1)==0x0300);
    /* Full travel at depth 63 clamps at the top and comes back. */
    macros_live[0].dest[2][0].depth=63;based[2]=0;
    assert(enc(3,127)==1 && value(0,1)==0x7f00);
    assert(enc(3,-127)==1 && value(0,1)==0x2000);
    assert(enc(3,-5)==1 && macros_live[0].value[2]==0);                 /* no travel below 0 */

    /* Bipolar (A4: TRACK LEVEL push in MODULATION SETUP): the macro goes to
     * its centre (64 shown as 0) with no change to the sound; then it moves
     * its targets both ways; back to unipolar from +20 first returns them. */
    assert(press(42,1)==1 && macros_ui.page==MACROS_PAGE_MOD);
    {u32_t m=mute_mask;assert(press(24,0)==1 && release(24)==1 && mute_mask==m);}   /* trigs: nothing here */
    t=sets;assert(press(48,0)==1 && (macros_live[0].bipolar&4) && macros_live[0].value[2]==64);
    assert(sets==t && value(0,1)==0x2000 && value(5,1)==0x0300);
    assert(enc(9,-10)==1 && value(0,1)==0x2000-((63*10*2/127+1)<<8)); /* -9.92 steps -> -10 */
    assert(enc(9,30)==1 && macros_live[0].value[2]==84);
    assert(value(0,1)==0x2000+((63*20*2*256/127+128)&~255));
    assert(press(48,0)==1 && !(macros_live[0].bipolar&4) && macros_live[0].value[2]==0);
    assert(value(0,1)==0x2000 && value(5,1)==0x0300);
    assert(press(13,0)==1 && macros_ui.page==MACROS_PAGE_PERF);

    /* RENAME: PAGE, DOWN, YES: the list; DOWN, YES: macro B's name.
     * A sets the character, B the position (or UP/DOWN, LEFT/RIGHT); YES
     * saves, trailing spaces dropped; NO leaves the name as it was. */
    assert(press(18,0)==1 && press(15,0)==1 && macros_ui.row==1);
    assert(press(12,0)==1 && macros_ui.page==MACROS_PAGE_RENAME);
    assert(press(15,0)==1 && press(12,0)==1 && macros_ui.page==MACROS_PAGE_NAME && macros_ui.macro==1);
    assert(enc(1,2)==1 && macros_ui.edit[0]=='B');                      /* space, A, B */
    assert(press(17,0)==1 && macros_ui.cursor==1);
    assert(press(14,0)==1 && press(14,0)==1 && press(14,0)==1 && macros_ui.edit[1]=='C');
    assert(enc(2,1)==1 && macros_ui.cursor==2);
    assert(press(15,0)==1 && macros_ui.edit[2]=='#');                   /* wraps to the last */
    assert(press(12,0)==1 && macros_ui.page==MACROS_PAGE_RENAME);
    assert(!memcmp(macros_live[0].name[1],"BC#\0\0\0\0\0",8));
    assert(press(12,0)==1 && enc(1,1)==1 && press(13,0)==1);            /* NO: not saved */
    assert(!memcmp(macros_live[0].name[1],"BC#\0\0\0\0\0",8));
    {char n[10];macros_name(&macros_live[0],1,n);assert(!strcmp(n,"BC#"));
     macros_short_name(&macros_live[0],1,n);assert(!strcmp(n,"BC#"));
     macros_name(&macros_live[0],0,n);assert(!strcmp(n,"MACRO 1"));
     macros_short_name(&macros_live[0],0,n);assert(!strcmp(n,"M1"));}
    assert(press(13,0)==1 && press(13,0)==1 && macros_ui.page==MACROS_PAGE_PERF);

    /* A target edited elsewhere while the page was closed: its base follows. */
    assert(press(13,0)==1 && !macros_ui.open);
    set_value(0,1,0x4000);
    assert(press(7,1)==0);tick(1);assert(press(7,1)==1 && macros_ui.open);
    assert(enc(3,10)==1 && value(0,1)==0x4000+0xa00);   /* 9.92 steps, rounded */

    /* Ranges: a five-step choice (0..400) moves in whole steps and stops at
     * its max; a bipolar 2800..5800 never leaves its range; a fine 0..7ffe
     * moves in fine units. Macro 5 (E) gets these three, in columns A..C. */
    assert(press(44,1)==1 && macros_ui.page==MACROS_PAGE_MOD && macros_ui.macro==4);
    {static const u32_t slots[3]={3,5,7};u32_t r;
     for(r=0;r<3;r++){
        assert(press(40+r,0)==1);enc(r+1,1);assert(press(40+r,0)==1);   /* track 1 */
        while(macros_live[0].dest[4][r].slot!=slots[r])enc(r+1,1);
        enc(5+r,63);
     }}
    set_value(0,3,0x100);set_value(0,5,0x4000);set_value(0,7,0x1234);
    assert(press(13,0)==1 && macros_ui.page==MACROS_PAGE_PERF);
    assert(enc(5,64)==1);
    /* 0x400 x 63 x 64 x 2 / 16129 = 0x1ff, rounded to whole 0x200: 0x100 + 0x200 */
    assert(value(0,3)==0x300);
    /* 0x3000 x 8064 / 16129 = 0x17ff -> whole 0x1800; clamped at 0x5800 */
    assert(value(0,5)==0x5800);
    /* fine: 0x7ffe x 8064 / 16129 = 0x3ffd, not rounded */
    assert(value(0,7)==0x1234+0x3ffd);
    assert(enc(5,63)==1 && value(0,3)==0x400 && value(0,5)==0x5800 && value(0,7)==0x7ffe);
    assert(enc(5,-127)==1 && value(0,3)==0x100 && value(0,5)==0x4000 && value(0,7)==0x1234);
    /* A fast turn: many events in one tick write each target once, from the
     * position before the first event to the one after the last. */
    macros_live[0].dest[2][0].track=0;macros_live[0].dest[2][0].slot=1;macros_live[0].dest[2][0].depth=63;
    based[2]=0;set_value(0,1,0x1000);t=sets;
    for(i0=0;i0<20;i0++)assert(enc_raw(3,1)==1);
    assert(sets==t && value(0,1)==0x1000);             /* nothing written during the events */
    tick(1);assert(sets-t>=1 && sets-t<=2);           /* once per destination (columns A and B) */
    enc(3,-20);
    assert(value(0,1)==0x1000);                        /* back to where it started */
    /* Moves pending when the pattern changes are dropped, not written to the new Kit. */
    t=sets;assert(enc_raw(3,5)==1);play_kit(6);tick(1);assert(sets==t);play_kit(0);tick(1);
    t=sets;
    /* Pattern change: the page follows the playing Kit; its macros are its own. */
    play_kit(5);tick(1);assert(macros_ui.kit==5);
    assert(enc(1,7)==1 && macros_live[5].value[0]==7 && macros_live[0].value[0]==0);
    assert(sets==t);                           /* Kit 5's macro 1 has no destination */

    /* Mirrors: each changed Kit once, after half a second without changes
     * (the turn above already ticked once). */
    memset(changed,0,sizeof changed);tick(13);assert(!changed[0] && !changed[5]);
    tick(1);assert(changed[0]==1 && changed[5]==1);

    /* FUNC + NO in MODULATION SETUP clears the column last used. */
    play_kit(0);tick(1);
    assert(press(42,1)==1 && macros_ui.page==MACROS_PAGE_MOD);
    {u32_t m=mute_mask;assert(press(24,0)==1 && release(24)==1 && mute_mask==m);}   /* trigs: nothing here */
    macros_ui.column=0;
    assert(key(13,3)==1 && macros_live[0].dest[2][0].track==MACROS_NONE && macros_live[0].dest[2][0].slot==0);
    /* The mute display follows the sequencer: a change redraws the page. */
    assert(press(13,0)==1 && macros_ui.page==MACROS_PAGE_PERF);
    composes=0;mutes_fake=1u<<4;tick(1);assert(composes==1);tick(1);assert(composes==1);

    /* A parameter page key closes the page and goes native. */
    assert(press(21,0)==0 && !macros_ui.open);
    assert(leds_closed==1 && !macros_leds_shown());
    blits=0;draw();assert(blits==0);
    /* Encoders are native again. */
    assert(enc(1,1)==0);

    assert(!prefs_used);                       /* no preferences: FX is a fixed ID */
    printf("PASS: macros-st gesture (FX = 7), routing close, PERFORMANCE/SETUP/CONFIGURE/MODULATION SETUP/RENAME navigation, track and parameter choice, depth, LEVEL preview, bipolar, names, offsets and clamping, base refresh, pattern change, mirrors, mute redraw, page keys\n");
    return 0;
}
