/* SPDX-License-Identifier: GPL-2.0-or-later
 * LFO3 2.2: the shape editor on the unit, for WAVE US1..US4.
 *
 * On LFO3's page, with WAVE on US1..US4, YES opens the editor over the
 * page. It shows the shape's 32 points; LFO3 plays every change at once.
 *
 *   A  POS    the point
 *   B  VAL    its level, -31..31
 *   C  DRAW   moves the point and gives every point it passes B's level
 *   D  SHFT   turns the whole cycle by one point a step
 *   E  PRST   replaces the shape with a preset (BANK: the bank's own)
 *   F..H      nothing (they would edit LFO3's controls beneath)
 *   YES       keeps the shape: all four are written to the core's
 *             preferences (keys ST_PREF_LFO3_SHAPES..+2, 24 words), and
 *             LFO3 plays them again after power-off, in every project
 *   NO        puts the shape back as it was when the editor opened
 *
 * Leaving the page any other way (another page, FUNC, a track change, a
 * WAVE lock) also puts it back. Nothing in a project, Kit or Sound changes:
 * the shapes are the unit's. UI task only. Writing the preferences is the
 * core's redundant, verified record; a failed write says so and changes
 * nothing stored. The input and drawing follow ACID GEN's page
 * (mods/acid-gen-st), on the same OS 1.42 routines.
 */
#include <syntakt/modules.h>
#include <syntakt/persist.h>
typedef unsigned int u32;typedef int s32;typedef unsigned char u8;typedef signed char s8;
#define DATA __attribute__((section(".data")))
#define FIELD(v,o) (*(u32 *)((u8 *)(v)+(o)))
#define LFO3_ID 0x3f9u
#define LFO_VIEW 0x402403ecu
#define MAIN_SCREEN 0x401c849cu
#define KEY_YES 12u
#define KEY_NO 13u
#define KEY_FUNC 1u
#define UI ((u8 *(*)(void))0x4016e044u)
#define VALUE ((s32 (*)(void *,u32,u8 *))0x40039160u)
#define TRIGS_HELD ((u32 (*)(void *))0x400c3582u)
#define INVALIDATE ((void (*)(void *))0x400ffe22u)
#define NOTIFY ((void (*)(void *,const char *,...))0x400c347cu)
#define KEY_HELD ((u32 (*)(u32))0x40102f40u)
#define FILL ((void (*)(void *,int,int,int,int,u32))0x400f7fb6u)
#define PRINT ((void (*)(void *,void *,int,int,u32,const char *,...))0x400f8bd0u)
#define FONT ((void *)0x443db210u)
#define ENC_DELTA ((int (*)(const void *,u32,u32))0x400f6866u)
#define ENC_PRESSED ((u32 (*)(const void *))0x400f6884u)
#define ENC_INCREMENT ((int (*)(void *,u32,int,u32,u32))0x400f6a96u)
#define ENC_CHOICES 0x443db178u
#define KNOBS 5u

extern u32 lfo3_feature_enabled;
extern const struct st_persistence_api *state_persistence;
extern s8 lfo3_user[4][32];
u32 lfo3_page_is_third(void *);
void lfo3_user_tables(u32);
int lfo3_user_level(int),lfo3_user_point(int);
void lfo3_user_pack(const s8 *,u32 *);
int lfo3_user_unpack(const u32 *,s8 *);
u32 lfo3_user_presets(void);
const char *lfo3_user_preset_name(u32);
void lfo3_user_preset(s8 *,u32,u32);
void lfo3_user_shift(s8 *,int);

static struct {
    u32 open,view,shape,point,preset,down;
    s8 before[32];
} ed DATA={0};
static u8 ed_enc_state[20*(KNOBS+1)] DATA={0};
static int ed_enc_rest[KNOBS] DATA={0};

/* The page view the MainScreen shows (its +C0h, set by the page keys),
 * when it is LFO's view on LFO3's page; else 0. */
static u8 *lfo_page(void)
{
    u8 *ui=UI(),*m,*n,*main,*view;
    if(!lfo3_feature_enabled || !ui)return 0;
    m=ui+0x40;n=*(u8 **)(m+0x1c);
    if(!n || n==m+0x14 || !(main=*(u8 **)(n+8)) || FIELD(main,0)!=MAIN_SCREEN)return 0;
    view=*(u8 **)(main+0xc0);
    if(!view || FIELD(view,0)!=LFO_VIEW || FIELD(view,0x88)!=0x17u || !lfo3_page_is_third(view))return 0;
    return view;
}
/* US1..US4 on that page: 0..3; else 4. */
static u32 user_wave(u8 *view)
{
    u8 locked;s32 wave=VALUE(view,LFO3_ID+4,&locked);
    return wave>=0xb00 && wave<=0xe00 && !(wave&255)?(u32)(wave>>8)-11u:4u;
}
static void changed(void){lfo3_user_tables(ed.shape);}
static void ed_close(u8 *view,u32 keep)
{
    u32 i;
    if(!ed.open)return;
    if(!keep){for(i=0;i<32;i++)lfo3_user[ed.shape][i]=ed.before[i];changed();}
    ed.open=0;
    if(view)INVALIDATE(view);
}
/* ---- the preferences: three keys of eight words ---- */
static int store(void)
{
    u32 w[24],k;
    if(!state_persistence || !state_persistence->preferences)return 0;
    lfo3_user_pack(&lfo3_user[0][0],w);
    for(k=0;k<3;k++)if(state_persistence->preferences(ST_PREF_LFO3_SHAPES+k,w+8*k,8,1)!=1)return 0;
    return 1;
}
/* At start (task context): the kept shapes, if all three keys hold a
 * valid record; otherwise the bank's. */
void lfo3_user_load(void)
{
    u32 w[24],k;s8 points[128];
    if(!state_persistence || !state_persistence->preferences)return;
    for(k=0;k<3;k++)if(state_persistence->preferences(ST_PREF_LFO3_SHAPES+k,w+8*k,8,0)!=1)return;
    if(!lfo3_user_unpack(w,points))return;
    for(k=0;k<128;k++)lfo3_user[k>>5][k&31]=points[k];
    for(k=0;k<4;k++)lfo3_user_tables(k);
}
/* ---- keys (global, before the native and the views) ---- */
int lfo3_editor_key(void *app,const void *event)
{
    u32 key=FIELD(event,12),flags=FIELD(event,16),bit,i;u8 *view;
    (void)app;
    bit=key==KEY_YES || key==KEY_NO?1u<<(key-KEY_YES):0;
    if(!(flags&1u)){if(bit && (ed.down&bit)){ed.down&=~bit;return 1;}return 0;}
    view=lfo_page();
    if(ed.open && (!view || (u32)view!=ed.view || user_wave(view)!=ed.shape)){ed_close(view,0);}
    if(!view)return 0;
    if((flags&2u) || KEY_HELD(KEY_FUNC)){ed_close(view,0);return 0;}   /* FUNC + YES/NO stay native */
    if(!ed.open){
        if(key!=KEY_YES || (flags&8u) || (u8)TRIGS_HELD(*(void **)(view+0x6c)) || user_wave(view)>3u)return 0;
        ed.view=(u32)view;ed.shape=user_wave(view);ed.preset=0;ed.down|=bit;
        if(ed.point>31u)ed.point=0;
        for(i=0;i<32;i++)ed.before[i]=lfo3_user[ed.shape][i];
        for(i=0;i<sizeof ed_enc_state;i++)ed_enc_state[i]=0;
        for(i=0;i<KNOBS;i++)ed_enc_rest[i]=0;
        ed.open=1;INVALIDATE(view);return 1;
    }
    if(!bit){ed_close(view,0);return 0;}           /* any other key leaves, as NO */
    ed.down|=bit;
    if(flags&8u)return 1;
    if(key==KEY_YES){
        u32 shape=ed.shape;
        ed_close(view,1);
        NOTIFY(*(void **)(view+0x6c),store()?"US%d KEPT":"US%d NOT SAVED",(int)shape+1);
    }else ed_close(view,0);
    return 1;
}
/* ---- encoders: A..E edit, F..H nothing, LEVEL native ---- */
static int steps_of(u32 knob,const void *event)
{
    int delta,steps;u32 pressed;
    delta=ENC_DELTA(event,1,8);pressed=ENC_PRESSED(event);
    delta=ENC_INCREMENT(ed_enc_state,knob,delta,ENC_CHOICES,pressed&255u);
    if(!delta)return 0;
    if((delta<0)!=(ed_enc_rest[knob]<0))ed_enc_rest[knob]=0;
    ed_enc_rest[knob]+=delta;steps=ed_enc_rest[knob]/256;
    ed_enc_rest[knob]-=steps*256;return steps;
}
static int clamp(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
int lfo3_editor_encoder(void *app,const void *event)
{
    u32 knob=FIELD(event,12);u8 *view;s8 *t;int steps,n,level,i;
    (void)app;
    if(!ed.open || knob==9)return 0;
    view=lfo_page();
    if(!view || (u32)view!=ed.view || user_wave(view)!=ed.shape){ed_close(view,0);return 0;}
    if(knob<1 || knob>8)return 1;
    if(knob>KNOBS || !(steps=steps_of(knob-1,event)))return 1;
    t=lfo3_user[ed.shape];level=lfo3_user_level(t[ed.point]);
    switch(knob){
    case 1:ed.point=(u32)clamp((int)ed.point+steps,0,31);break;
    case 2:t[ed.point]=(s8)lfo3_user_point(clamp(level+steps,-31,31));changed();break;
    case 3:
        n=clamp((int)ed.point+steps,0,31);
        for(i=(int)ed.point;i!=n;){i+=n>i?1:-1;t[i]=(s8)lfo3_user_point(level);}
        ed.point=(u32)n;changed();break;
    case 4:lfo3_user_shift(t,steps);changed();break;
    case 5:
        ed.preset=(u32)clamp((int)ed.preset+steps,0,(int)lfo3_user_presets()-1);
        lfo3_user_preset(t,ed.shape,ed.preset);changed();break;
    }
    INVALIDATE(view);
    return 1;
}
/* ---- drawing, after LFO's view: the page's area below its header ---- */
#define GX 24
#define GY 27
static int y_of(int point){return GY+(point*13+(point>=0?63:-63))/127;}   /* -127..127 -> 14..40 */
void lfo3_editor_draw(void *view,void *bmp,u32 phase)
{
    const s8 *t;u32 i;int x,y,last,top,bottom;
    (void)phase;
    if(!ed.open || (u32)view!=ed.view)return;
    t=lfo3_user[ed.shape];
    FILL(bmp,20,0,127,53,0);
    PRINT(bmp,FONT,22,45,0,"US%d POS %d VAL %d",(int)ed.shape+1,(int)ed.point+1,lfo3_user_level(t[ed.point]));
    FILL(bmp,GX-2,GY,GX+96,GY,0xffffffffu);          /* the zero line, dotted below */
    for(x=GX-1;x<=GX+95;x+=2)FILL(bmp,x,GY,x,GY,0);
    last=y_of(t[0]);
    for(i=0;i<32;i++){
        int a=y_of(t[i]),b=y_of(t[(i+1)&31u]),k;
        for(k=0;k<3;k++){
            y=a+((b-a)*k)/3;x=GX+3*(int)i+k;
            top=y<last?y:last;bottom=y>last?y:last;
            FILL(bmp,x,top,x,bottom,0xffffffffu);last=y;
        }
    }
    x=GX+3*(int)ed.point;y=y_of(t[ed.point]);
    FILL(bmp,x-1,y-1,x+1,y+1,0xffffffffu);
    FILL(bmp,x,12,x,12,0xffffffffu);FILL(bmp,x,42,x,42,0xffffffffu);
    PRINT(bmp,FONT,22,3,0,"%s  YES KEEP/NO",lfo3_user_preset_name(ed.preset));
}
void lfo3_editor_tick(void)
{
    u8 *view;
    if(!ed.open)return;
    view=lfo_page();
    if(!view || (u32)view!=ed.view || user_wave(view)!=ed.shape)ed_close(view,0);
}
