/* SPDX-License-Identifier: GPL-2.0-or-later
 * OS 1.42 plain IView, using the Recorder's native shared-owner lifecycle.
 * Included by module.c; no private code patches or parameter-provider claim.
 */
#include "ui.h"
#include "length.h"
#include <syntakt/page-clipboard.h>
#include <syntakt/pattern.h>
#include <syntakt/trig-pages.h>
typedef unsigned char arp_u8;
#define UI_CALL(a,t) ((t)(a))
#define ARP_DIRTY UI_CALL(0x400ffe22u,void (*)(void *))
#define ARP_CLOSE UI_CALL(0x400ffec6u,void (*)(void *))
#define ARP_FILLRECT UI_CALL(0x400f7fb6u,void (*)(void *,int,int,int,int,arp_u32))
static arp_u8 *arp_view DATA=0,*arp_manager DATA=0;
static arp_u8 *arp_main DATA=0;
static arp_u32 arp_vtable[19] DATA={0};
/* The application the last key event came with: the tick opens the view
 * from it when the TRIG view reached an arp page some other way. */
static void *arp_brain DATA=0;
/* 1.8: the pages draw in the TRIG view; mark it (and the LED view) dirty. */
static void arp_dirty(void);
static unsigned int arp_selected DATA=0;
static void *arp_proxy DATA=0;
static arp_u32 arp_ui_sound DATA=0;
static struct arp_settings arp_ui_parameters DATA=ARP_DEFAULT;
static unsigned int arp_lock_mode DATA=0,arp_lock_step DATA=0,arp_lock_shown DATA=0;
/* While LEN turns, and 1500 telemetry blocks after, its value replaces its
 * label (as the native controls show a value), then "LEN" again. */
static arp_u32 arp_length_until DATA=0;
static unsigned int arp_length_show DATA=0;
static arp_u32 arp_held[2] DATA={0,0};
/* Arp steps held on the trig keys outside REC (bit k = key k = arp step k),
 * and whether an encoder edited them during this hold. */
static arp_u32 arp_steps_held DATA=0;
static unsigned int arp_steps_edited DATA=0;
/* A press owned by ARP keeps its release, even after a page/focus change.
 * Cancel editing immediately; consume that release without toggling a step. */
static arp_u32 arp_steps_cancelled DATA=0;
static void arp_cancel_steps(void)
{
    arp_steps_cancelled|=arp_steps_held;arp_steps_held=0;arp_steps_edited=0;
}
/* List item 37: the arp (page 0) and the chord (page 1: NOTE, NOT2..NOT4)
 * are the last two TRIG pages, after the native two and POLY's (the shared
 * vector, syntakt/trig-pages.h). TRIG on the last page before them opens
 * the view on the arp page, TRIG there shows the chord page, and TRIG on
 * the chord page goes back to the first TRIG page. The TRIG view's own index
 * follows the page shown, so its indicator counts every page. */
static unsigned int arp_page DATA=0;
/* As on native pages, a standalone TRIG tap navigates on release. A
 * shortcut uses the original page and keeps the release from navigating. */
static arp_u8 *arp_trig_pending DATA=0;
static unsigned int arp_trig_origin DATA=0,arp_trig_shortcut DATA=0;
/* 1.10.8: FUNC + YES (save) or FUNC + NO (reload) presses given to native,
 * bit 0 YES and bit 1 NO, so their releases go there too. */
static unsigned int arp_func_native DATA=0;
/* 1.10.8: the settings generation the view last read (persist.h). */
static arp_u32 arp_seen_generation DATA=0;
extern int lfo3_pattern_get(void *,arp_u32,arp_u32,arp_u32);
extern arp_u32 lfo3_pattern_set(void *,arp_u32,arp_u32,arp_u32,int);
/* The application (4016e804) and its active track model (40019036), as
 * 400c34d6, 40019150 and the core's lock preview take them. The lock setter
 * 40017602 (LFO3's lfo3_pattern_set) and getter 4001722a take the active
 * pattern's (40019000) lock model at +620h (40016062), as 4001ef50 passes it;
 * not the pattern itself, nor anything from the parameter view's +68h. */
static void *arp_app(void)
{return UI_CALL(0x4016e9c8u,void *(*)(void))();}
static void *arp_pattern_model(void)
{
    void *app=arp_app(),*pattern=app?UI_CALL(0x40019000u,void *(*)(void *))(app):0;
    return pattern?UI_CALL(0x40016062u,void *(*)(void *))(pattern):0;
}
static arp_u32 active_kit_sound(unsigned int track);
static void arp_ui_read_settings(arp_u32 sound,unsigned int track,struct arp_settings *p)
{
    arp_u32 owned=active_kit_sound(track);
    arp_sound_read(owned?owned:sound,p);
}
static void arp_lock_read(void)
{
    unsigned short values[ARP_LOCK_SLOTS];unsigned int i,mask=0;int n;void *model=arp_pattern_model();
    arp_ui_read_settings(arp_ui_sound,arp_track,&arp_ui_parameters);arp_lock_shown=0;
    if(!model)return;
    for(i=0;i<ARP_LOCK_SLOTS;i++){
        n=lfo3_pattern_get(model,arp_track,arp_lock_step,0x60u+i);
        values[i]=n<0?0:(unsigned short)n;if(n>=0)mask|=1u<<i;
    }
    arp_locks_apply(&arp_ui_parameters,mask,values);arp_lock_shown=mask;
}
/* The sequencer's UI state (singleton 4016e8aa), as the parameter view sees it. */
static void *arp_selection(void)
{
    arp_u8 *parameter=arp_main?*(arp_u8 **)(arp_main+0xc0):0;
    return parameter?*(void **)(parameter+0x6c):0;
}
/* Grid REC (400c2e56, +168h, toggled by REC) or live REC (400c2fb6, +16Ah,
 * REC+PLAY). Either way the trig keys belong to the sequencer. */
static int arp_recording(void)
{
    const volatile arp_u8 *selection=arp_selection();
    /* The stock getters load these bytes only while the selection is active
     * (+161h). Preserve that gate without two calls on every LED frame. */
    return selection && selection[0x161] && (selection[0x168] | selection[0x16a]);
}
/* The native lock editor's test (40038e42, and the lock preview after
 * 400391a8): trigs selected within the track length (400c34d6), then the
 * 64-step selection itself. The app keeps that selection from the trig keys
 * whichever view is on top; never maintain another mask from key codes or
 * guess the current sequencer page. */
static void arp_lock_sync(void)
{
    void *selection=arp_selection();
    unsigned int i,first=64,previous=arp_lock_mode;
    arp_held[0]=arp_held[1]=0;
    if(selection && (unsigned char)UI_CALL(0x400c3582u,arp_u32 (*)(void *))(selection)){
        for(i=0;i<64;i++)if((unsigned char)UI_CALL(0x400c2e40u,arp_u32 (*)(void *,arp_u32))(selection,i)){
            arp_held[i>>5]|=1u<<(i&31);if(first==64)first=i;
        }
    }
    arp_lock_mode=first<64;
    if(arp_lock_mode){arp_lock_step=first;arp_lock_read();}
    else if(previous)arp_ui_read_settings(arp_ui_sound,arp_track,&arp_ui_parameters);
}
/* As the native editor after a lock edit (40038e66): mark the held trigs as
 * locked, so that their release does not toggle them. */
static void arp_lock_mark(void)
{
    void *selection=arp_selection();
    if(selection)UI_CALL(0x400c2de0u,void (*)(void *,arp_u32))(selection,1);
}
static int arp_lock_write(unsigned int slot,unsigned int value)
{
    void *app=arp_app(),*model=arp_pattern_model(),*track=app?st_pattern_active_track(app):0;
    if(slot>=ARP_LOCK_SLOTS || !model || !track || arp_lock_step>=st_pattern_track_length(track) ||
       !lfo3_pattern_set(model,arp_track,arp_lock_step,0x60u+slot,(int)value))return 0;
    if(!st_pattern_step_present(track,arp_lock_step))
        UI_CALL(0x40029faau,void (*)(void *,arp_u32,arp_u32))(track,arp_lock_step,1);
    arp_lock_read();return 1;
}
/* Encoder push with trigs held: clear that lock on every held step, as the
 * native pages do. -1 deletes (lfo3_pattern_delete's own call). */
static void arp_lock_clear(unsigned int slot)
{
    void *model=arp_pattern_model();unsigned int i,first=arp_lock_step,done=0;
    if(!model || slot>=ARP_LOCK_SLOTS)return;
    for(i=0;i<64;i++)if(arp_held[i>>5]&(1u<<(i&31)))
        if(lfo3_pattern_get(model,arp_track,i,0x60u+slot)>=0)
            done|=lfo3_pattern_set(model,arp_track,i,0x60u+slot,-1);
    if(done)arp_lock_mark();
    arp_lock_step=first;arp_lock_read();arp_dirty();
}
/* The chord page edits chord.h's lanes of the active track through the
 * track model's native setters, which notify as the TRIG page's edits do.
 * Without held trigs, the track defaults; with them (the native selection,
 * as the locks above), each held step within the track length, starting from
 * its own value or the default. */
static volatile arp_u8 *arp_chord_data(void **track)
{
    void *app=arp_app(),*t=app?st_pattern_active_track(app):0;
    if(track)*track=t;
    return t?(volatile arp_u8 *)st_pattern_track_data(t):0;
}
static void arp_chord_store(void *track,unsigned int lane,unsigned int step,unsigned int value)
{
    static const arp_u32 set_default[4]=ST_CHORD_SET_DEFAULT,set_step[4]=ST_CHORD_SET_STEP;
    unsigned int off=step<ST_CHORD_STEPS?ST_CHORD_STEP(lane,step):ST_CHORD_DEFAULT(lane);
    volatile arp_u8 *model,*mirror;
    arp_u32 sequence;
    if(step<ST_CHORD_STEPS)UI_CALL(set_step[lane],void (*)(void *,arp_u32,arp_u32))(track,step,value);
    else UI_CALL(set_default[lane],void (*)(void *,arp_u32))(track,value);
    /* The stock track model notifies the UI, but its dormant NOT2..NOT4
     * lanes are not guaranteed to reach the playing sequencer copy in time.
     * Mirror the value accepted by the native setter, as POLY's live chord
     * recorder does, so the next TRIG reads this step rather than the default. */
    if(!lane || arp_track>=ARP_TRACKS ||
       !(sequence=*(const volatile arp_u32 *)0x43bd8430u) ||
       !(model=(volatile arp_u8 *)st_pattern_track_data(track)))return;
    mirror=(volatile arp_u8 *)sequence+arp_track*ST_CHORD_TRACK_BYTES;
    mirror[off]=model[off];
}
static unsigned int arp_chord_value(const volatile arp_u8 *data,unsigned int lane,unsigned int *locked)
{
    unsigned int raw=arp_lock_mode?data[ST_CHORD_STEP(lane,arp_lock_step)]:ST_CHORD_INHERIT;
    if(raw!=ST_CHORD_INHERIT){*locked|=1u<<lane;return raw;}
    return data[ST_CHORD_DEFAULT(lane)];
}
static int arp_chord_edit(unsigned int lane,int delta)
{
    void *track;volatile arp_u8 *data=arp_chord_data(&track);
    unsigned int i,raw,limit=lane?127u:arp_track<8?127u:84u,done=0;int n;
    if(!data || lane>3 || !delta)return 0;
    for(i=0;i<64;i++){
        if(arp_lock_mode){
            if(!(arp_held[i>>5]&(1u<<(i&31))) || i>=st_pattern_track_length(track))continue;
            raw=data[ST_CHORD_STEP(lane,i)];
            if(raw==ST_CHORD_INHERIT)raw=data[ST_CHORD_DEFAULT(lane)];
        }else raw=data[ST_CHORD_DEFAULT(lane)];
        if(lane && (!raw || raw>127u))raw=ST_CHORD_OFF;
        n=(int)raw+delta;if(n<(lane?1:0))n=lane?1:0;if(n>(int)limit)n=(int)limit;
        arp_chord_store(track,lane,arp_lock_mode?i:ST_CHORD_STEPS,(unsigned int)n);
        done=1;
        if(!arp_lock_mode)break;
    }
    if(done && arp_lock_mode)arp_lock_mark();
    if(done)arp_dirty();
    return done;
}
/* Encoder push with trigs held: the held steps inherit NOT2..NOT4 again. */
static void arp_chord_clear(unsigned int lane)
{
    void *track;volatile arp_u8 *data=arp_chord_data(&track);unsigned int i,done=0;
    if(!data || lane<1 || lane>3)return;
    for(i=0;i<64;i++)if(i<st_pattern_track_length(track) &&
        (arp_held[i>>5]&(1u<<(i&31))) && data[ST_CHORD_STEP(lane,i)]!=ST_CHORD_INHERIT){
        arp_chord_store(track,lane,i,ST_CHORD_INHERIT);done=1;
    }
    if(done)arp_lock_mark();
    arp_dirty();
}
static arp_u32 proxy_sound(void *proxy)
{
    arp_u32 *vt,*inner;
    if(!proxy || !(vt=*(arp_u32 **)proxy) || vt[0x28/4]!=0x40012986u)return 0;
    inner=*(arp_u32 **)((arp_u8 *)proxy+0x10);
    if(!inner || !*inner)return 0;
    return ((arp_u32 (*)(void *))(*(arp_u32 **)inner)[0x28/4])(inner);
}
/* The parameter view may expose an editable Sound mirror. A project snapshot
 * encodes the active Kit's Sound, so keep its metadata in step with an edit
 * made through that mirror. Only a Kit in the live project bank is eligible;
 * an unrelated preview must not alter another Sound. */
static arp_u32 active_kit_sound(unsigned int track)
{
    const arp_u32 base=0x41ad6134u,size=0x1618u;
    arp_u32 kit=*(const volatile arp_u32 *)0x43bd843cu;
    if(track>=ARP_TRACKS || kit<base || kit>=base+128u*size || (kit-base)%size)return 0;
    return kit+0x2au+track*0x123u;
}
static int save_ui_settings(const struct arp_settings *p)
{
    arp_u32 owned;
    if(proxy_sound(arp_proxy)!=arp_ui_sound || !arp_ui_sound || !eligible(arp_track))return 0;
    if(!arp_sound_store(arp_ui_sound,p))return 0;
    owned=active_kit_sound(arp_track);
    if(owned && owned!=arp_ui_sound && !arp_sound_store(owned,p))return 0;
    arp_sound_configure(arp_track,p,arp_ui_sound);
    /* Same native model notification as a Sound parameter edit (task only). */
    UI_CALL(0x40013084u,void (*)(void *))(arp_proxy);
    arp_ui_read_settings(arp_ui_sound,arp_track,&arp_ui_parameters);return 1;
}
static const char *arp_speeds[]={"1/1","1/2","1/3","1/4","1/5","1/6","1/8","1/10","1/12",
    "1/16","1/20","1/24","1/32","1/40","1/48","1/64","1/80","1/96"};
static arp_u32 view_word(const void *v,unsigned int off)
{return *(const arp_u32 *)((const arp_u8 *)v+off);}
static arp_u8 *arp_top(void *app)
{
    arp_u8 *m=(arp_u8 *)app+0x40,*n=*(arp_u8 **)(m+0x1c);
    return n && n!=m+0x14?*(arp_u8 **)(n+8):0;
}
static arp_u8 *arp_stack_top(arp_u8 *manager)
{
    arp_u8 *n=*(arp_u8 **)(manager+0x18);
    return n && n!=manager+0x14?*(arp_u8 **)(n+8):0;
}
/* MainScreen::show (40033b74) publishes these persistent children through
 * 400ffd62/401015b8. TRIG (+c0h) is followed by four transparent layers;
 * ordinarily +220h, not TRIG, is the last view. Only opening checks this
 * list. Permanent mute is a transparent cover: open beneath it, never above. */
static int arp_can_open(void *app,arp_u8 *main)
{
    static const unsigned short children[]={0x220,0xc0,0xf0,0x218,0xe8,0x228};
    arp_u8 *top=arp_stack_top((arp_u8 *)app+0x40);unsigned int i;
    if(!top)return 0;
    if(top==main)return 1;
    if(top==*(arp_u8 **)(main+0x230) && view_word(top,0)==0x401c92b0u)return 2;
    for(i=0;i<sizeof(children)/sizeof(children[0]);i++)
        if(top==*(arp_u8 **)(main+children[i]))return 1;
    return 0;
}
/* The ARP view is the top of the stack: the list's last node (the sentinel
 * at manager +14h, its previous node at +4, as the LED walk 40100856 starts).
 * Not +1Ch: that is the highest opaque view (40100ade), and since 1.8 the ARP
 * view is not opaque, so +1Ch stays the MainScreen beneath it. */
static int arp_foreground(void)
{
    if(!arp_view || !arp_manager || arp_view[0x30])return 0;
    return arp_stack_top(arp_manager)==arp_view;
}
/* Permanent mute covers the keyboard, but leaves TRIG's parameter controls
 * available. Other windows retain exclusive encoder ownership. */
static int arp_encoder_active(void *app)
{
    arp_u8 *top;
    if(arp_foreground())return 1;
    if(!app || !arp_view || !arp_manager || arp_view[0x30] || arp_top(app)!=arp_main)return 0;
    top=arp_stack_top(arp_manager);
    return top && top==*(arp_u8 **)(arp_main+0x230) && view_word(top,0)==0x401c92b0u;
}
static void arp_forget(void *v)
{
    if(v==arp_view){arp_cancel_steps();arp_view=arp_manager=arp_main=0;arp_proxy=0;arp_ui_sound=0;arp_lock_mode=0;arp_length_show=0;
        arp_steps_held=0;arp_steps_edited=0;arp_page=0;
        if(arp_trig_pending)arp_trig_shortcut=1;}
}
static void arp_dispose(void *v)
{
    arp_forget(v);
    UI_CALL(0x400fffc0u,void (*)(void *))(v);
}
static void arp_view_close(void)
{
    void *v=arp_view;
    ARP_CLOSE(v);
    /* Native callbacks/shared owners can retain a closed view after stack
     * removal. End its logical session now; a later destructor must not clear
     * a newer ARP session. Native ownership still controls the old allocation. */
    arp_forget(v);
}
/* Key LEDs. Each UI frame (400094f4) clears the LEDs, then the view stack
 * (40100856) offers them from the top down to each view that is a
 * LedHandler (dynamic_cast from View 40241b9c to LedHandler 401c7104, then
 * its vtable +8): the first setter of an LED wins (40008220). The view is
 * a View followed by a LedHandler (vptr and a 64-bit claim mask) at +50h,
 * described by its own __vmi_class_type_info (vtable 4024947c), as
 * TrackSelect's (401d42ec) describes its LedHandler at +78h. */
#define ARP_VIEW_BYTES 0x50u
#define ARP_LED_BYTES 12u
/* Palettes of the stock RGB table (40113c4a uploads it to the panel, 41
 * entries of r,g,b at 4024321c): 3 red, a note trig; 2 unlit (mode 1 forces
 * it); 14 blue (0,0,f). 1.8 took 9, green (0,f,0); 1.9 is blue (user's choice). */
#define ARP_LED_ACTIVE 14u
#define ARP_LED_INACTIVE 3u
static const char arp_type_name[]="10ArpSeqView";
static const arp_u32 arp_type[8]={0x4024979cu,(arp_u32)arp_type_name,0,2,
    0x40241ebcu,2u,0x401c73a4u,(ARP_VIEW_BYTES<<8)|2u};
static void arp_led_nothing(void *handler){(void)handler;}
static void arp_view_leds(void *handler,void *claimed,void *offered)
{
    struct arp_settings *p=&arp_ui_parameters;
    unsigned int k,mode,palette;void *mgr;(void)claimed;(void)offered;
    if(!arp_view || handler!=arp_view+ARP_VIEW_BYTES || arp_lock_mode || arp_page ||
       !arp_foreground() || arp_recording())return;
    mgr=UI_CALL(0x4016efa4u,void *(*)(void))();
    for(k=0;k<16;k++){
        if(k>p->length){mode=1;palette=2;}
        else{mode=2;palette=p->enabled&(1u<<k)?ARP_LED_ACTIVE:ARP_LED_INACTIVE;}
        UI_CALL(0x40008220u,void (*)(void *,arp_u32,arp_u32,arp_u32))(mgr,k+1,mode,palette);
    }
}
static const arp_u32 arp_led_vtable[5]={(arp_u32)-(int)ARP_VIEW_BYTES,(arp_u32)arp_type,
    (arp_u32)arp_led_nothing,(arp_u32)arp_led_nothing,(arp_u32)arp_view_leds};
/* 1.8: the native page fonts (labels 443da230, values 443da210), the native
 * rectangle/fill/hatch primitives, the stock AMP.T/FLT.T toggle (40070362,
 * borrowing the boot-owned bitmap vector, as FM's ECO) and the native
 * note-length icons for LEN. */
static void arp_fill(void *bmp,int x,int y,int x2,int y2,unsigned int col){ARP_FILLRECT(bmp,x,y,x2,y2,col);}
static void arp_text(void *bmp,unsigned int font,int x,int y,unsigned int align,const char *s)
{
    if(font==ARP_FONT_SMALL){arp_small_text(bmp,arp_fill,x,y,align,s);return;}
    UI_CALL(0x400f8bd0u,void (*)(void *,const void *,int,int,arp_u32,const char *,const char *))
        (bmp,(const void *)(font==ARP_FONT_VALUE?0x443db210u:0x443db230u),x,y,align,"%s",s);
}
static void arp_shape(void *bmp,unsigned int kind,int x,int y,int x2,int y2,unsigned int col)
{
    if(kind==ARP_RECT)
        UI_CALL(0x400f7d9au,void (*)(void *,int,int,int,int,arp_u32))(bmp,x,y,x2,y2,col);
    else if(kind==ARP_PATTERN)   /* the hatched key fill of POLY's keyboard */
        UI_CALL(0x400f82c8u,void (*)(void *,int,int,int,int,arp_u32))(bmp,x,y,x2,y2,col);
    else if(kind==ARP_TOGGLE)
        UI_CALL(0x400703dau,void (*)(void *,arp_u32,void *,int,int,arp_u32))(0,col?0x100u:0,bmp,x,y,0);
    else ARP_FILLRECT(bmp,x,y,x2,y2,col);
}
static void arp_bitmap(void *bmp,unsigned int resource,int x,int y,unsigned int mode)
{UI_CALL(0x400f8f70u,void (*)(void *,const void *,int,int,arp_u32))(bmp,(const void *)resource,x,y,mode);}
/* The MainScreen's parameter view while it is TRIG's (key 13h), else 0. */
static arp_u8 *arp_trig_view(const arp_u8 *main)
{
    arp_u8 *trig;
    if(!main || view_word(main,0)!=0x401c849cu || !(trig=*(arp_u8 *const *)(main+0xc0)) ||
       view_word(trig,0)!=ST_TRIG_VIEW || view_word(trig,0x88)!=0x13u)return 0;
    return trig;
}
static arp_u32 arp_trig_track(const arp_u8 *trig)
{
    void *model=*(void *const *)(trig+0x74);
    return model?UI_CALL(0x4001ff74u,arp_u32 (*)(void *))(model):0xffffffffu;
}
/* PAGE_SYNC (and the tick): ARP's two pages on an eligible audio track's
 * TRIG view (native pages 2,3 digital or 1,3 analog). */
static void arp_trig_sync(void *raw)
{
    arp_u8 *trig=raw;const arp_u32 *pages;arp_u32 track;
    if(view_word(trig,0)!=ST_TRIG_VIEW || view_word(trig,0x88)!=0x13u ||
       !(pages=*(const arp_u32 *const *)(trig+0x7c)))return;
    track=arp_trig_track(trig);
    st_trig_set(trig,ST_TRIG_ARP,track<ARP_TRACKS && (pages[0]==1 || pages[0]==2) && eligible(track));
    if(st_trig_mask(trig)&ST_TRIG_ARP)st_trig_name_first(trig);
}
static void arp_trig_index(arp_u8 *trig,arp_u32 index)
{
    if(trig && view_word(trig,0x90)!=index){*(arp_u32 *)(trig+0x90)=index;ST_TRIG_RESET(trig+0x94);}
}
/* Show one ARP page; the TRIG view's index follows it. */
static void arp_trig_page(unsigned int page)
{
    arp_u8 *trig=arp_trig_view(arp_main);
    arp_page=page;
    if(trig && (st_trig_mask(trig)&ST_TRIG_ARP) && eligible(arp_trig_track(trig)))
        arp_trig_index(trig,st_trig_first(st_trig_mask(trig),ST_TRIG_ARP)+page);
}
/* 1.9: the page popup the native page key shows ("Arpeggiator (4/5)",
 * "TRIG (1/5)"), for the TRIG presses that move the page here instead. */
static void arp_trig_popup(arp_u8 *trig){if(trig){arp_trig_sync(trig);st_trig_popup(trig);}}
/* Close the view and return to the first TRIG page. */
static arp_u8 *arp_trig_close(void)
{
    arp_u8 *trig=arp_trig_view(arp_main);
    arp_cancel_steps();
    if(trig && st_trig_owner(trig,view_word(trig,0x90))==ST_TRIG_ARP)arp_trig_index(trig,0);
    arp_view_close();
    return trig;
}
static void arp_dirty(void)
{
    arp_u8 *trig=arp_trig_view(arp_main);
    if(arp_view)ARP_DIRTY(arp_view);
    if(trig)ARP_DIRTY(trig);
}
/* 1.10.8: the track the MainScreen shows. While TRK is held (the track
 * selection view on top), the session keeps its track until the selection
 * ends (arp_sync_track), but the native rows already follow the new track:
 * NOTE..NOT4 read the active pattern track. Draw that track's Kit Sound
 * settings too, so SCALE and the arp page never show the previous track's.
 * Display only: the session, its locks and its held steps are unchanged. */
static const struct arp_settings *arp_shown_settings(struct arp_settings *p,arp_u32 *track)
{
    arp_u32 t=arp_track,sound;
    if(arp_main && view_word(arp_main,0xa4))
        t=UI_CALL(0x4001ff74u,arp_u32 (*)(void *))(*(void **)(arp_main+0xa4));
    if(t!=arp_track && t<ARP_TRACKS && eligible(t) && (sound=active_kit_sound(t))!=0){
        arp_sound_read(sound,p);*track=t;return p;
    }
    *track=arp_track;return &arp_ui_parameters;
}
/* Contextual DRAW after the TRIG view (as POLY's page): on an ARP page, its
 * content in x 20..123, rows 0..53, then the native tail and the page
 * indicator over every TRIG page. The native rail (x < 19) and the header
 * (rows 54..63) stay the native view's. Until the view opens (one tick at
 * most), the page shows empty. */
static void arp_view_draw(void *v,void *bmp,arp_u32 phase)
{
    struct arp_canvas c={bmp,arp_text,arp_shape,arp_bitmap};
    arp_u8 *trig=v;arp_u32 mask,first,index,track;(void)phase;
    struct arp_settings other;const struct arp_settings *shown;
    if(!trig || view_word(trig,0)!=ST_TRIG_VIEW || view_word(trig,0x88)!=0x13u)return;
    mask=st_trig_mask(trig);
    if(!(mask&ST_TRIG_ARP))return;
    if(!eligible(arp_trig_track(trig))){st_trig_set(trig,ST_TRIG_ARP,0);return;}
    /* only ARP's own two pages: the acid generator's page follows them */
    if((index=view_word(trig,0x90))<(first=st_trig_first(mask,ST_TRIG_ARP)) ||
       st_trig_owner(trig,index)!=ST_TRIG_ARP)return;
    ARP_FILLRECT(bmp,ARP_AREA_X0,0,127,ARP_AREA_Y1,0);
    if(arp_view && arp_trig_view(arp_main)==trig){
        /* Native TRIG can advance beneath a transparent mute/selection view.
         * The index owns the drawing, even before ARP regains foreground. */
        shown=arp_shown_settings(&other,&track);
        if(index!=first){
            struct arp_chord_screen cs;const volatile arp_u8 *data=arp_chord_data(0);unsigned int i;
            if(data){
                cs.track=track;cs.locked=0;cs.scale=shown->scale;
                for(i=0;i<4;i++)cs.value[i]=arp_chord_value(data,i,&cs.locked);
                arp_draw_chord(&cs,&c);
            }
        }else{
            struct arp_screen s;arp_u32 icons,last,count;char length[12];
            icons=*(const volatile arp_u32 *)0x444e0618u;last=*(const volatile arp_u32 *)0x444e061cu;
            count=(last-icons)/28u;
            if(count>=24 && count<=128){
                s.settings=shown;s.track=track;s.selected=arp_selected;
                s.speed_text=arp_speeds[shown->speed];
                s.length_text=shown==&arp_ui_parameters && arp_length_show &&
                    (int)(arp_length_until-arp_host->machine_telemetry[0])>0?
                    arp_format_note_length(length,shown->note_length):0;
                s.length_bitmap=icons+28u*(12u+((count-23u)*shown->note_length>>7));
                s.locked=shown==&arp_ui_parameters && arp_lock_mode?arp_lock_shown:0;
                arp_draw(&s,&c);
            }
        }
    }
    ((void (*)(void *,void *,arp_u32))(*(arp_u32 **)trig)[0xb8/4])(trig,bmp,0);
    UI_CALL(0x4003a1c2u,void (*)(void *,void *,arp_u32,arp_u32,arp_u32))(trig,bmp,st_trig_count(trig),index,7);
}
/* SCALE (1.8, list item 28): the active pattern's keyboard scale and root
 * from its PatternSettings record (pattern +2Ch, data through its vtable
 * +28h, as 40015c00/40015b74 read them): +1Eh the scale (signed; -1 none),
 * +20h the root key. The degree table 40248818 holds 16 words per scale, row
 * scale+1 (row 0 chromatic); words 8..15 are the scale's notes from the root.
 * Read on the UI tick only while some Sound has SCALE on. */
static void arp_scale_update(void)
{
    void *app,*pattern;arp_u8 *model;const volatile signed char *h;
    arp_u32 key=0,i;int row,root;
    for(i=0;i<ARP_TRACKS && !arp_parameters[i].scale;i++);
    if(i==ARP_TRACKS && !arp_ui_parameters.scale){arp_scale_key=0;return;}
    app=arp_app();pattern=app?UI_CALL(0x40019000u,void *(*)(void *))(app):0;
    if(pattern){
        model=(arp_u8 *)pattern+0x2cu;
        h=((const volatile signed char *(*)(void *))(*(arp_u32 **)model)[0x28/4])(model);
        if(h && (row=h[0x1e]+1)>=1 && row<=35){
            const int *degree=(const int *)(0x40248b38u+64u*(arp_u32)row);
            for(i=8;i<16;i++)key|=1u<<((arp_u32)degree[i]%12u);
            root=h[0x20]%12;if(root<0)root+=12;
            key|=(arp_u32)root<<16;
        }
    }
    arp_scale_key=key;
}
/* PAGE_LAYOUT for page 3 while the TRIG view the MainScreen shows is on an
 * ARP page: ARP's descriptor (syntakt/trig-pages.h), so the header reads
 * "Arpeggiator (n/m)" rather than page 3's "Euclidean", and the native
 * editor finds no control there (eight IDs 0): it can never edit Euclidean's
 * controls from an ARP page. Otherwise the stock page 3. */
static const struct st_trig_title arp_title=ST_TRIG_TITLE("Arpeggiator");
static const struct st_trig_title arp_clip_titles[]={ST_TRIG_TITLE("ARP1"),ST_TRIG_TITLE("ARP2")};
static const arp_u32 arp_clip_layouts[2][ST_TRIG_DESCRIPTOR_WORDS]={
    {(arp_u32)arp_clip_titles[0].text,(arp_u32)arp_title.text},
    {(arp_u32)arp_clip_titles[1].text,(arp_u32)arp_title.text}
};
static arp_u32 arp_descriptor[ST_TRIG_DESCRIPTOR_WORDS] DATA={0};
static int arp_trig_layout(const arp_u32 *a,arp_u32 *result)
{
    arp_u8 *trig;const arp_u32 *page3;
    if(a && a[0]-ST_CLIPBOARD_ARP1<2u){*result=(arp_u32)arp_clip_layouts[a[0]-ST_CLIPBOARD_ARP1];return 1;}
    if(!a || a[0]!=ST_TRIG_ADDED_ID || !(trig=st_trig_current()) ||
       st_trig_owner(trig,view_word(trig,0x90))!=ST_TRIG_ARP || !eligible(arp_trig_track(trig)))return 0;
    page3=(const arp_u32 *)arp_host->native_original(ST_NATIVE_PAGE_LAYOUT,a);
    if(!page3)return 0;
    *result=(arp_u32)st_trig_descriptor(arp_descriptor,page3,&arp_title,0);return 1;
}
/* An ARP page of the TRIG view the MainScreen shows (1.8): its encoders and
 * their pushes are ARP's even when the ARP view is not on top. */
static int arp_trig_page_shown(void *app)
{
    arp_u8 *trig=arp_trig_view(arp_top(app));
    return trig && st_trig_owner(trig,view_word(trig,0x90))==ST_TRIG_ARP && eligible(arp_trig_track(trig));
}
static void arp_enc_reset(void);
/* UI events and the existing foreground tick adopt native navigation. Never
 * push the saved subpage back over a page selected while ARP was covered. */
static int arp_follow_page(void)
{
    arp_u8 *trig=arp_trig_view(arp_main);unsigned int page;
    if(!trig || st_trig_owner(trig,view_word(trig,0x90))!=ST_TRIG_ARP || !eligible(arp_trig_track(trig))){
        arp_cancel_steps();arp_view_close();return 0;
    }
    page=view_word(trig,0x90)-st_trig_first(st_trig_mask(trig),ST_TRIG_ARP);
    if(page!=arp_page){arp_page=page;arp_cancel_steps();arp_enc_reset();arp_dirty();}
    return 1;
}
static int arp_open(void *app,arp_u32 track,unsigned int page,int covered)
{
    arp_u8 *root,*v,*main,*parameter,*cover=0;void *pair[2],*proxy;arp_u32 sound;
    unsigned int i,position;struct arp_settings p;
    if(track>=ARP_TRACKS || !eligible(track))return 0;
    main=arp_top(app);if(!main || view_word(main,0)!=0x401c849cu)return 0;
    parameter=*(arp_u8 **)(main+0xc0);if(!parameter || view_word(parameter,0)!=0x401c9a9cu)return 0;
    position=arp_can_open(app,main);if(!position || (position==2 && !covered))return 0;
    if(position==2)cover=*(arp_u8 **)((arp_u8 *)app+0x40+0x18);
    proxy=((void *(*)(void *,arp_u32,int))(*(arp_u32 **)parameter)[0xc4/4])(parameter,0x60u,-1);
    sound=proxy_sound(proxy);if(!sound)return 0;
    arp_ui_read_settings(sound,track,&p);
    if(arp_view)return 0;
    root=arp_host->storage->alloc(16+ARP_VIEW_BYTES+ARP_LED_BYTES);if((arp_u32)root<0x40000000u)return 0;
    *(arp_u32 *)root=0x401c9910u;*(arp_u32 *)(root+4)=1;*(arp_u32 *)(root+8)=1;
    v=root+16;*(void **)(root+12)=v;
    UI_CALL(0x400ffd6au,void (*)(void *,const char *))(v,"ARPEGGIATOR");
    arp_activate(&p);
    for(i=0;i<sizeof(p);i++)((volatile arp_u8 *)&arp_ui_parameters)[i]=((const arp_u8 *)&p)[i];
    /* 1.8: not opaque (+16h, 400ffaf4): the MainScreen and its TRIG view stay
     * visible and draw beneath (the manager, 40100ade, hides only the views
     * below the highest opaque one). The view draws nothing; it remains for
     * the step LEDs (a LedHandler) and as the ARP's foreground mark. Keys it
     * does not take pass to the views beneath, as before. */
    UI_CALL(0x400ffcb8u,void (*)(void *,arp_u32))(v,0);
    for(i=0;i<19;i++)arp_vtable[i]=((const arp_u32 *)0x40241ef4u)[i];
    arp_vtable[1]=(arp_u32)arp_type;arp_vtable[2]=(arp_u32)arp_dispose;*(arp_u32 **)v=arp_vtable+2;
    *(const arp_u32 **)(v+ARP_VIEW_BYTES)=arp_led_vtable+2;
    *(arp_u32 *)(v+ARP_VIEW_BYTES+4)=0;*(arp_u32 *)(v+ARP_VIEW_BYTES+8)=0;
    arp_track=track;arp_proxy=proxy;arp_ui_sound=sound;arp_view=v;arp_main=main;arp_manager=(arp_u8 *)app+0x40;arp_selected=0;
    arp_seen_generation=arp_settings_generation;
    arp_steps_held=0;arp_steps_edited=0;arp_enc_reset();
    /* Push recomputes visibility and synchronously composes the UI, including
     * core_tick, before attaching the new view. Publish the selected page first
     * so that the nested tick cannot close this just-created ARP session. */
    arp_trig_page(page);
    pair[0]=v;pair[1]=root;
    UI_CALL(0x40100d86u,arp_u32 (*)(void *,void *,arp_u32))(arp_manager,pair,0);
    if(cover){
        arp_u32 guard[2];arp_u8 *node;
        /* Native push appends. Move that same retained node before mute using
         * the native list primitives, under the manager's own mutex. Both
         * views are transparent, so highest opaque/visibility do not change.
         * Only opening does this; foreground and the periodic paths stay as-is. */
        UI_CALL(0x4016e92eu,void (*)(void *,void *))(guard,arp_manager+4);
        node=*(arp_u8 **)(arp_manager+0x18);
        UI_CALL(0x401bb5b8u,void (*)(void *))(node);
        UI_CALL(0x401bb592u,void (*)(void *,void *))(node,cover);
        UI_CALL(0x4016e954u,void (*)(void *))(guard);
    }
    UI_CALL(0x4016dfacu,void (*)(void *))(pair+1);arp_dirty();return 1;
}
/* Encoder turns as the native pages take them (1.2). 400f66a2 scales the
 * event's ticks by 1, or 8 with the knob pressed; the stock increment
 * (400f68d2) turns them into travel in 1/256 of a value with the native
 * choices table 443da178, as the native menu at 40049766 takes whole values
 * from it, for every control. Only whole values move; the rest waits for the
 * next turn the same way. 1.1 took control 13h's multipliers (a 0..127 Sound
 * parameter's) and rounded any travel up to a whole value, so a slight turn
 * moved every control. The MIDI TRIG page's table 443da124, tried for LEN,
 * OFS and the chord page, gave them no travel at all on the unit (2026-11-06).
 * The routine keeps one 20-byte record per position p at base+20*p+20, so the
 * block holds eight fields from base+20 (A..F on the arp page, A..E on the
 * chord page). Records and rests are cleared when the view opens, the track
 * or the page changes. */
#define ARP_ENC_FIELDS 8
#define ARP_ENC_CHOICES 0x443db178u
static arp_u8 arp_enc_state[20*(ARP_ENC_FIELDS+1)] DATA={0};
static int arp_enc_rest[ARP_ENC_FIELDS] DATA={0};
static void arp_enc_reset(void)
{
    unsigned int i;
    for(i=0;i<sizeof(arp_enc_state);i++)((volatile arp_u8 *)arp_enc_state)[i]=0;
    for(i=0;i<ARP_ENC_FIELDS;i++)arp_enc_rest[i]=0;
}
static int arp_encoder_steps(unsigned int field,const void *event)
{
    arp_u32 pressed;int delta,steps;
    if(field>=ARP_ENC_FIELDS)return 0;
    delta=UI_CALL(0x400f6866u,int (*)(const void *,arp_u32,arp_u32))(event,1,8);
    pressed=UI_CALL(0x400f6884u,arp_u32 (*)(const void *))(event);
    delta=UI_CALL(0x400f6a96u,int (*)(void *,arp_u32,int,arp_u32,arp_u32))(arp_enc_state,field,delta,ARP_ENC_CHOICES,pressed&255u);
    if(!delta)return 0;
    if((delta<0)!=(arp_enc_rest[field]<0))arp_enc_rest[field]=0;
    arp_enc_rest[field]+=delta;steps=arp_enc_rest[field]/256;
    arp_enc_rest[field]-=steps*256;return steps;
}
static int arp_edit(unsigned int field,int delta)
{
    struct arp_settings p=arp_ui_parameters;int n,limit;
    if(field>5 || !delta || (arp_lock_mode && field>=ARP_LOCK_SLOTS))return 0;
    if(delta>127)delta=127;if(delta< -127)delta=-127;
    /* RANGE turns through its shown order (arp.h) and stores its value. */
    n=field==0?p.mode:field==1?p.speed:field==2?arp_range_position(p.range):field==3?p.note_length:
        field==4?p.offset[arp_selected]:p.length;
    limit=field==0?4:field==1?17:field==2?6:field==3?127:field==4?24:15;
    n+=delta;if(n<(field==4?-24:0))n=field==4?-24:0;if(n>limit)n=limit;
    if(field==2)n=(int)arp_range_value(n);
    if(field==0)p.mode=n;else if(field==1)p.speed=n;else if(field==2)p.range=n;
    else if(field==3)p.note_length=n;else if(field==4)p.offset[arp_selected]=n;else p.length=n;
    if(arp_lock_mode){if(!arp_lock_write(field,(unsigned int)n))return 0;}
    else if(!save_ui_settings(&p))return 0;
    if(field==3){arp_length_until=arp_host->machine_telemetry[0]+1500u;arp_length_show=1;}
    arp_dirty();return 1;
}
/* TRIG + YES (list item 22), as the native pages' page key + YES: each
 * control drawn uniformly over its encoder range by the firmware's rand
 * (40131d24, 0..32767), scaled by its high bits as the native draw (40077ee8).
 * The arp page draws A..F (OFS on the selected step) and keeps the steps.
 * on/off, which YES itself toggles, and whether the arp is on: MODE OFF stays
 * OFF, an arp that is on draws one of its four modes. The chord page draws
 * NOT2..NOT4's track defaults over the native range 0..127, as POLY's page
 * does, and keeps NOTE, as the stock TRIG page does. Not with locks shown. */
static int arp_random(int low,int high)
{return low+(int)((UI_CALL(0x40131ee8u,arp_u32 (*)(void))()&0x7fffu)*(arp_u32)(high-low+1)>>15);}
static void arp_randomize(void)
{
    struct arp_settings p=arp_ui_parameters;void *track;volatile arp_u8 *data;unsigned int i;
    if(arp_lock_mode)return;
    if(arp_page){
        if(!(data=arp_chord_data(&track)))return;
        for(i=1;i<4;i++)arp_chord_store(track,i,ST_CHORD_STEPS,(unsigned int)arp_random(0,127));
    }else{
        if(p.mode)p.mode=arp_random(1,4);
        p.speed=arp_random(0,17);p.range=arp_random(0,ARP_RANGE_MAX);
        p.note_length=arp_random(0,127);p.length=arp_random(0,15);
        p.offset[arp_selected]=(signed char)arp_random(-24,24);
        if(!save_ui_settings(&p))return;
    }
    arp_dirty();
}
/* Bind parameter edits to the selected track even while mute owns the keys.
 * Encoders also synchronize here before the next periodic UI tick. */
static int arp_sync_track(void)
{
    if(arp_main && view_word(arp_main,0xa4)){
        arp_u32 track=UI_CALL(0x4001ff74u,arp_u32 (*)(void *))(*(void **)(arp_main+0xa4));
        if(!eligible(track)){arp_trig_close();return 0;}
        if(track!=arp_track){
            arp_u8 *parameter=*(arp_u8 **)(arp_main+0xc0);void *proxy=0;arp_u32 sound=0;
            if(parameter && view_word(parameter,0)==0x401c9a9cu){
                proxy=((void *(*)(void *,arp_u32,int))(*(arp_u32 **)parameter)[0xc4/4])(parameter,0x60u,-1);
                sound=proxy_sound(proxy);
            }
            if(!sound){arp_trig_close();return 0;}
            arp_track=track;arp_proxy=proxy;arp_ui_sound=sound;arp_cancel_steps();arp_enc_reset();
            arp_ui_read_settings(sound,track,&arp_ui_parameters);arp_length_show=0;arp_dirty();
            if(arp_lock_mode)arp_lock_read();
            /* A track switch rebuilds the native vector. Only this transition
             * carries the current ARP subpage over to the new track. */
            if(arp_trig_view(arp_main)){arp_trig_sync(parameter);arp_trig_page(arp_page);}
        }
    }
    return 1;
}
/* Read the Sound rather than an encoder's current lock preview. ARP2 owns
 * SCALE and the track's chord defaults; sequence steps keep their locks. */
union arp_clip_settings {struct arp_settings settings;arp_u32 words[6];};
_Static_assert(sizeof(struct arp_settings)==6*sizeof(arp_u32),"ARP clipboard");
static int arp_clip_ready(void *app)
{
    arp_u8 *trig=st_trig_current();
    return trig && view_word(trig,0x68)==(arp_u32)app && trig==arp_trig_view(arp_main) &&
        arp_view && !arp_view[0x30] && arp_sync_track() && arp_follow_page();
}
static int arp1_capture(void *app,arp_u32 *values)
{
    union arp_clip_settings snapshot;
    unsigned int i;
    if(!arp_clip_ready(app))return 0;
    arp_ui_read_settings(arp_ui_sound,arp_track,&snapshot.settings);
    snapshot.settings.scale=0;
    for(i=0;i<6;i++)values[i]=snapshot.words[i];
    return 1;
}
static int arp1_apply(void *app,const arp_u32 *values)
{
    union arp_clip_settings snapshot;
    struct arp_settings current;
    unsigned int i;
    if(!arp_clip_ready(app))return 0;
    arp_ui_read_settings(arp_ui_sound,arp_track,&current);
    for(i=0;i<6;i++)snapshot.words[i]=values[i];
    snapshot.settings.scale=current.scale;
    if(!save_ui_settings(&snapshot.settings))return 0;
    arp_lock_sync();arp_dirty();
    return 1;
}
static int arp2_capture(void *app,arp_u32 *values)
{
    struct arp_settings p;
    const volatile arp_u8 *data;
    unsigned int lane;
    if(!arp_clip_ready(app) || !(data=arp_chord_data(0)))return 0;
    arp_ui_read_settings(arp_ui_sound,arp_track,&p);
    for(lane=0;lane<4;lane++)values[lane]=data[ST_CHORD_DEFAULT(lane)];
    values[4]=p.scale;
    return 1;
}
static int arp2_apply(void *app,const arp_u32 *values)
{
    struct arp_settings p;
    void *track;
    unsigned int lane,limit;
    if(!arp_clip_ready(app) || !arp_chord_data(&track))return 0;
    arp_ui_read_settings(arp_ui_sound,arp_track,&p);
    p.scale=values[4];
    if(!save_ui_settings(&p))return 0;
    limit=arp_track<8?127u:84u;
    arp_chord_store(track,0,ST_CHORD_STEPS,values[0]>limit?limit:values[0]);
    for(lane=1;lane<4;lane++)arp_chord_store(track,lane,ST_CHORD_STEPS,values[lane]);
    arp_scale_update();arp_lock_sync();arp_dirty();
    return 1;
}
static const struct st_page_clipboard
    arp1_clipboard={6,arp1_capture,arp1_apply},arp2_clipboard={5,arp2_capture,arp2_apply};
static void arp_view_tick(void *controller)
{
    arp_u32 now=arp_host->machine_telemetry[0];int foreground;(void)controller;
    arp_rec_ui();arp_scale_update();
    /* The TRIG view on an arp page without the view (a path other than TRIG):
     * open it on that page, or leave the page if the track has no arp. */
    if(!arp_view && arp_brain){
        arp_u8 *main=arp_top(arp_brain),*trig=arp_trig_view(main);arp_u32 mask,first,index;
        if(trig && ((mask=st_trig_mask(trig))&ST_TRIG_ARP) &&
           (index=view_word(trig,0x90))>=(first=st_trig_first(mask,ST_TRIG_ARP)) &&
           st_trig_owner(trig,index)==ST_TRIG_ARP && arp_can_open(arp_brain,main)){
            if(!arp_open(arp_brain,arp_trig_track(trig),index-first,1))arp_trig_index(trig,0);
        }
    }
    if(!arp_view)return; /* no view also means no held steps or LEN popup */
    /* 1.10.8: a reload (FUNC+NO) or any other store changed the settings
     * beneath the view: show them again, with the held trigs' locks. */
    if(arp_settings_generation!=arp_seen_generation){
        arp_seen_generation=arp_settings_generation;
        if(arp_lock_mode)arp_lock_read();
        else arp_ui_read_settings(arp_ui_sound,arp_track,&arp_ui_parameters);
        arp_dirty();
    }
    foreground=arp_foreground();
    if(arp_encoder_active(arp_brain) && !arp_sync_track())return;
    if(foreground){
        arp_u8 *trig=arp_trig_view(arp_main);
        unsigned int before=arp_lock_mode,step=arp_lock_step;
        if(trig)arp_trig_sync(trig);
        if(!arp_follow_page())return;
        arp_lock_sync();
        if(before!=arp_lock_mode || (arp_lock_mode && step!=arp_lock_step))arp_dirty();
    }else if(arp_steps_held)arp_cancel_steps();
    if(arp_length_show && (int)(now-arp_length_until)>=0){
        arp_length_show=0;if(arp_view)arp_dirty();
    }
}
static int arp_view_encoder(void *app,const void *event)
{
    arp_u32 knob=view_word(event,12);
    int steps;
    if(knob==9)return 0; /* LEV belongs to the native TRIG view. */
    if(!arp_encoder_active(app))return arp_trig_page_shown(app);
    if(!arp_foreground() && arp_steps_held)arp_cancel_steps();
    if(!arp_sync_track() || !arp_follow_page())return 0;
    arp_lock_sync();
    if(arp_page){
        /* 1.8: NOTE, NOT2..NOT4 on A..D; SCALE on E. NOTE uses the native
         * choices travel. On the unit NOT2..NOT4 could select a step
         * (inverted value) without advancing; apply their signed native ticks
         * directly, including the pressed x8 rate. F..H do nothing. */
        if(knob>=1 && knob<=4){
            steps=knob==1?arp_encoder_steps(0,event):
                UI_CALL(0x400f6866u,int (*)(const void *,arp_u32,arp_u32))(event,1,8);
            if(steps)arp_chord_edit(knob-1,steps);
        }else if(knob==5 && !arp_lock_mode && (steps=arp_encoder_steps(4,event))!=0){
            struct arp_settings p=arp_ui_parameters;
            if(p.scale!=(steps>0)){p.scale=steps>0;if(save_ui_settings(&p)){arp_scale_update();arp_dirty();}}
        }
        return 1;
    }
    if(knob>=1 && knob<=6){
        /* One native increment per turn: held steps and locks all take it. */
        steps=arp_encoder_steps(knob-1,event);
        if(!steps)return 1;
        if(arp_lock_mode){
            unsigned int i,first=arp_lock_step,done=0;
            for(i=0;i<64;i++)if(arp_held[i>>5]&(1u<<(i&31))){
                arp_lock_step=i;arp_lock_read();done|=arp_edit(knob-1,steps);
            }
            if(done)arp_lock_mark();
            arp_lock_step=first;arp_lock_read();
        }else if(arp_steps_held){
            /* Held arp steps: any of A..F edits each one's note (OFS). */
            unsigned int i,first=arp_selected;
            for(i=0;i<16;i++)if(arp_steps_held&(1u<<i)){arp_selected=i;arp_edit(4,steps);}
            arp_selected=first;arp_steps_edited=1;
        }else arp_edit(knob-1,steps);
    }
    return 1;
}
/* Trig keys 24..39 outside REC are the arp's sixteen steps: a press selects
 * the step, a release without an encoder edit toggles it. With REC, or with
 * FUNC (1), key 2 or key 12h held, they stay the sequencer's: the native
 * selection then drives the p-lock editing above. A release whose press
 * went to the sequencer goes there too. */
static int arp_step_key(arp_u32 key,arp_u32 flags)
{
    unsigned int k=key-24,bit=1u<<k;
    if(arp_steps_cancelled&bit)return 1; /* its release is taken by arp_view_key */
    if(!(flags&1)){
        if(!(arp_steps_held&bit))return 0;
        arp_steps_held&=~bit;
        if(!arp_steps_edited && k<=arp_ui_parameters.length){
            struct arp_settings p;unsigned int i;
            for(i=0;i<sizeof p;i++)((volatile arp_u8 *)&p)[i]=((const volatile arp_u8 *)&arp_ui_parameters)[i];
            p.enabled^=bit;save_ui_settings(&p);
        }
        if(!arp_steps_held)arp_steps_edited=0;
        arp_dirty();return 1;
    }
    if(arp_recording() || UI_CALL(0x40102f40u,arp_u32 (*)(arp_u32))(1) ||
       UI_CALL(0x40102f40u,arp_u32 (*)(arp_u32))(2) || UI_CALL(0x40102f40u,arp_u32 (*)(arp_u32))(0x12)){
        arp_steps_held=0;arp_steps_edited=0;return 0;
    }
    if(!(flags&8)){
        if(!arp_steps_held)arp_steps_edited=0;
        arp_steps_held|=bit;arp_selected=k;arp_dirty();
    }
    return 1;
}
static int arp_view_key(void *app,const void *event)
{
    arp_u32 key=view_word(event,12),flags=view_word(event,16),track=0xffffffffu;
    arp_u8 *top=arp_top(app),*trig=arp_trig_view(top);
    int foreground=arp_foreground();
    arp_brain=app;
    if(key==0x13){
        if(arp_trig_pending){
            if(!(flags&1)){
                int navigate=!arp_trig_shortcut && (flags&16) && trig==arp_trig_pending &&
                    view_word(trig,0x90)==arp_trig_origin;
                arp_trig_pending=0;
                if(navigate){
                    if(!arp_view){
                        track=arp_trig_track(trig);
                        if(!arp_open(app,track,0,0))return 0;
                    }else if(!foreground || !arp_follow_page())return 0;
                    else if(!arp_page){
                        arp_trig_page(1);arp_cancel_steps();arp_enc_reset();arp_dirty();
                    }else{
                        /* 1.11.4: on to the acid generator's page when it
                         * follows ARP's (syntakt/trig-pages.h), else page 1. */
                        trig=arp_trig_close();
                        if(trig && st_trig_has_gen(trig))
                            arp_trig_index(trig,st_trig_first(st_trig_mask(trig),ST_TRIG_GEN));
                    }
                    arp_trig_popup(trig);
                }
            }
            return 1;
        }
        if(trig && (flags&1) && !(flags&10) &&
           (foreground || (!arp_view && arp_can_open(app,top)==1 &&
            (st_trig_mask(trig)&ST_TRIG_ARP) &&
            eligible(arp_trig_track(trig)) &&
            view_word(trig,0x90)+1==st_trig_first(st_trig_mask(trig),ST_TRIG_ARP)))){
            arp_trig_pending=trig;arp_trig_origin=view_word(trig,0x90);arp_trig_shortcut=0;
            return 1;
        }
        return 0;
    }
    /* REC, PLAY and STOP continue to the native COPY, CLEAR and PASTE
     * handlers. YES/NO also use the page that was visible at press time. */
    if(arp_trig_pending && key>=9 && key<=13 && (flags&1) && !(flags&8) &&
       UI_CALL(0x40102f40u,arp_u32 (*)(arp_u32))(0x13))arp_trig_shortcut=1;
    /* 1.10.8: FUNC + YES (the native save) and FUNC + NO (the reload) go to
     * native on both ARP pages: never a step toggle or a close (YES and NO
     * alone still do those). Each release follows its press. */
    if(key==12 || key==13){
        unsigned int bit=key==12?1u:2u;
        if((flags&1) && ((flags&2) || UI_CALL(0x40102f40u,arp_u32 (*)(arp_u32))(1))){arp_func_native|=bit;return 0;}
        if(!(flags&1) && (arp_func_native&bit)){arp_func_native&=~bit;return 0;}
    }
    if(!foreground && arp_steps_held)arp_cancel_steps();
    if(key>=24 && key<=39 && !(flags&1) && (arp_steps_cancelled&(1u<<(key-24)))){
        arp_steps_cancelled&=~(1u<<(key-24));return 1;
    }
    /* Page keys may reach MainScreen beneath a transparent mute view. Close
     * ARP before native dispatch, also when that view is above us. */
    if(arp_view && !arp_view[0x30] && key>=0x14 && key<=0x17 && (flags&1) && !(flags&8)){
        arp_trig_close();return 0;
    }
    if(!foreground)return key>=40 && key<=47 && arp_trig_page_shown(app);
    if(!arp_follow_page())return 0;
    /* YES with TRIG held randomizes the visible ARP page. */
    if(key==12 && UI_CALL(0x40102f40u,arp_u32 (*)(arp_u32))(0x13)){
        if((flags&1) && !(flags&8)){
            arp_lock_sync();
            arp_randomize();
        }
        return 1;
    }
    if(key>=0x14 && key<=0x17)return 0;
    /* On the chord page the trig keys stay the sequencer's: with REC, held
     * trigs select the steps A..D edit. */
    if(key>=24 && key<=39)return arp_page?0:arp_step_key(key,flags);
    arp_lock_sync();
    if(key==13){if(flags&1)arp_trig_close();return 1;}
    if(arp_page){
        if(arp_lock_mode && key>=41 && key<=43){
            if((flags&1) && !(flags&8))arp_chord_clear(key-40);
            return 1;
        }
        return key==12 || (key>=14 && key<=17) || (key>=40 && key<=47);
    }
    if(arp_lock_mode && key>=40 && key<40+ARP_LOCK_SLOTS){
        if((flags&1) && !(flags&8))arp_lock_clear(key-40);
        return 1;
    }
    if(key==12){
        if((flags&1) && !(flags&8) && !arp_lock_mode){
            struct arp_settings p;unsigned int i;
            /* Keep the freestanding SMZ build independent of libc memcpy. */
            for(i=0;i<sizeof p;i++)
                ((volatile arp_u8 *)&p)[i]=((volatile const arp_u8 *)&arp_ui_parameters)[i];
            p.enabled^=1u<<arp_selected;
            save_ui_settings(&p);arp_dirty();
        }
        return 1;
    }
    if(key>=14 && key<=17){
        if(flags&1){
            if(key==16 && arp_selected)arp_selected--;
            if(key==17 && arp_selected<15)arp_selected++;
            if(key==14 || key==15)arp_edit(4,key==14?1:-1);
            arp_dirty();
        }
        return 1;
    }
    /* Transport and track selection keep their native app handling. */
    return 0;
}
