/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN's SYN pages, drawn as the Tonverk's Grainer SRC pages (Tonverk
 * User Manual OS 1.5.0, A.2.4; both screens are 128 x 64, header on top and
 * the track rail on the left, so the layout carries over almost pixel for
 * pixel):
 *
 *   SYN 1  top     TUNE box . DENS . SIZE . the sample slot, inverted
 *          middle  the sample (L above R for a stereo sample), the playhead
 *                  (POS plus SCAN) as a dotted line, and a small square on
 *                  every sounding grain: across, where it reads now; up and
 *                  down, its balance (left on top, right at the bottom)
 *          bottom  POS SCAN SPRD PAN
 *   SYN 2  top     AMNT's grains . DIR's arrow and its share forward . the
 *                  grain window across FADE and SHAP
 *          bottom  MODE's icon and name, and three empty slots
 *
 * The native rail (x < 19), the header (y > 51) and the page indicator
 * (x > 124) stay native. Native LCD rows count upwards: y 0 is the bottom.
 * p-locked controls are inverted (XOR), as SP WAVETBL marks them.
 * The wave is the core's waveform cache (api->wave, no card read in a draw);
 * the playhead is AUDIO's cursor record and the grains its display marks
 * (audio.c, engine.c grain_marks; core 2.11, UI API 10). Values show in the
 * native pop-up while a knob turns (main.c, format).
 */
#include <syntakt/machines.h>
#include "engine.h"
#if __has_include("grain-test.h")
#include "grain-test.h"
#endif
#ifndef GR_PROFILE
#define GR_PROFILE 0
#endif
#if GR_PROFILE
#include <syntakt/stereo.h>
#endif
typedef st_u32 u32;typedef int s32;typedef unsigned char u8;
#ifndef GRAIN_UI_PRIMITIVES
#define FILL ((void (*)(void *,s32,s32,s32,s32,u32))0x400f7fb6u)
#define TEXT ((void (*)(void *,void *,s32,s32,u32,const char *,const char *))0x400f8bd0u)
#define SMALL ((void *)0x443db230u)
#define GET ((u32 (*)(void *,u32,u8 *))0x40039160u)
#define TRACK(view) (((u32 (*)(void *))0x4001ff74u)(*(void **)((u8 *)(view)+0x74)))
#define PAGE_INDICATOR ((void (*)(void *,void *,u32,u32,u32))0x4003a1c2u)
#endif
#define XOR 0xffffffffu
#define GRAIN_TYPE 73u
#define ID(index) (0x1f9u+(GRAIN_TYPE-64u)*32u+(index))
/* Columns: four cells of 22 pixels from x 20, 26 apart, as the four knobs. */
#define CX(i) (20+26*(i))
#define CW 22
#define WAVE_X 23          /* the sample: x 23..122, as on the Tonverk */
#define WAVE_W 100
#define L_Y 33             /* a stereo sample's L band, centre and half height */
#define R_Y 15             /* its R band */
#define BAND 7
#define MONO_Y 24          /* a mono sample's band */
#define MONO_H 15
#define HEAD_LO 6          /* the playhead's dotted line */
#define HEAD_HI 39
/* SP WAVETBL's pool list (mods/wavetable-st/slot-list.h), weak: absent from a
 * bank without SP WAVETBL. */
int slot_list_idle(void *view,st_u32 type,st_u32 page) __attribute__((weak));
int slot_list_draw(void *view,void *ctx,st_u32 type,st_u32 page) __attribute__((weak));
int slot_list_active(void *view) __attribute__((weak));

static u32 get(void *view,u32 index,u8 *locked){u8 l=0;u32 v=GET(view,ID(index),&l)&65535u;if(locked)*locked=l;return v;}
/* Pixels straight into the native bitmap, as SP WAVETBL and FM TONE do: +4
 * width, +8 height, +12 words per column, +16 the 1-bit plane, column-major,
 * row y in bit 31 - (y & 31) of word y >> 5. Colour 1 only; clipped. */
static struct {u32 *plane;s32 stride,width,height;} cv;
static void canvas(void *ctx)
{const s32 *c=ctx;cv.plane=*(u32 *const *)((const u8 *)ctx+16);cv.stride=c[3];cv.width=c[1];cv.height=c[2]>64?64:c[2];}
static __inline__ void dot(s32 x,s32 y)
{
    if((u32)x>=(u32)cv.width || (u32)y>=(u32)cv.height)return;
    cv.plane[x*cv.stride+(y>>5)]|=0x80000000u>>(y&31);
}
static __inline__ void undot(s32 x,s32 y)
{
    if((u32)x>=(u32)cv.width || (u32)y>=(u32)cv.height)return;
    cv.plane[x*cv.stride+(y>>5)]&=~(0x80000000u>>(y&31));
}
/* Rows y0..y1 of column x. */
static void span(s32 x,s32 y0,s32 y1)
{
    u32 *col;s32 t;
    if(y0>y1){t=y0;y0=y1;y1=t;}
    if((u32)x>=(u32)cv.width || y1<0 || y0>=cv.height)return;
    if(y0<0)y0=0;if(y1>=cv.height)y1=cv.height-1;
    col=cv.plane+x*cv.stride;
    if(y1<32)col[0]|=(0xffffffffu>>y0)&(0xffffffffu<<(31-y1));
    else if(y0>=32)col[1]|=(0xffffffffu>>(y0-32))&(0xffffffffu<<(63-y1));
    else{col[0]|=0xffffffffu>>y0;col[1]|=0xffffffffu<<(63-y1);}
}
/* Every other pixel of a row or a column. */
static void dot_row(s32 x0,s32 x1,s32 y){s32 x;for(x=x0;x<=x1;x+=2)dot(x,y);}
static void dot_col(s32 x,s32 y0,s32 y1){s32 y;for(y=y0;y<=y1;y+=2)dot(x,y);}
/* A dotted box with cut corners: the Tonverk's empty slot. */
static void empty_slot(s32 x0,s32 y0,s32 x1,s32 y1){dot_row(x0+2,x1-2,y0);dot_row(x0+2,x1-2,y1);dot_col(x0,y0+2,y1-2);dot_col(x1,y0+2,y1-2);}
static char *number(char *p,u32 n)
{if(n>=100)*p++='0'+n/100;if(n>=10)*p++='0'+n/10%10;*p++='0'+n%10;*p=0;return p;}
/* A filled rectangle, x0..x1 by y0..y1. */
static void box(s32 x0,s32 y0,s32 x1,s32 y1){s32 x;for(x=x0;x<=x1;x++)span(x,y0,y1);}

#if GR_PROFILE
/* A profile build (audio.c): the track's marks carry the profile of every SP
 * GRAIN track, in permille of the block. Lines, top down:
 *   N native update  U the rest of the update  S grains' block work  L runs
 *   B rest of grain_block  T tail  R whole render  G grains sounding (tenths)
 *   P this track's pitch >> 8 (60 x 256 = C4)  W its TUNE word (16384 = 0)
 *     F its step's fraction (0: the whole-frame runs)
 *   the stereo engine's D drive+width  M multimode  V AMP  E restore+send
 * (the small font has no J or X) */
static char *decimal(char *p,u32 n){char t[10];u32 k=0;do{t[k++]=(char)('0'+n%10u);n/=10u;}while(n);while(k)*p++=t[--k];*p=0;return p;}
static char *word(char *p,const char *w){while(*w)*p++=*w++;*p=0;return p;}
static void profile_line(void *ctx,s32 y,const char *const *names,const u32 *v,u32 n)
{
    char line[48],*p=line;u32 i;
    for(i=0;i<n;i++){if(i)p=word(p," ");p=word(p,names[i]);p=decimal(p,v[i]>99999u?99999u:v[i]);}
    TEXT(ctx,SMALL,WAVE_X+WAVE_W/2,y,2,"%s",line);
}
/* A bench build (audio.c, bench.c): the odd tracks' marks carry the micro
 * benchmark instead, mean timer ticks a kernel (bench.c says which is which). */
static int bench(void *ctx,const struct st_machine_marks *mk)
{
    static const char *const n[15]={"A","Z","G","H","F","E","D","B","O","L","U","Y","T","N","C"};
    u32 v[4],k,i;
    FILL(ctx,WAVE_X-1,9,WAVE_X+WAVE_W,41,0);
    for(i=0;i<4;i++){
        u32 m=i<3?4u:3u;
        for(k=0;k<m;k++)v[k]=mk->mark[4*i+k];
        profile_line(ctx,35-8*(s32)i,n+4*i,v,m);
    }
    return 1;
}
static int profile(void *ctx,const struct st_machine_marks *mk)
{
    static const char *const a[4]={"N","U","S","L"},*const b[4]={"B","T","R","G"},*const c[3]={"P","W","F"},*const d[4]={"D","M","V","E"};
    u32 v[4],k,w;
    if(mk && mk->mark[15]==0x4245u)return bench(ctx,mk);
    if(!mk || mk->mark[15]!=GR_PROF_MAGIC)return 0;
    FILL(ctx,WAVE_X-1,9,WAVE_X+WAVE_W,41,0);
    for(k=0;k<4;k++)v[k]=mk->mark[k];
    profile_line(ctx,35,a,v,4);
    v[0]=mk->mark[GR_PROF_AFTER];v[1]=mk->mark[GR_PROF_TAIL];v[2]=mk->mark[GR_PROF_RENDER];v[3]=mk->mark[GR_PROF_GRAINS];
    profile_line(ctx,27,b,v,4);
    v[0]=mk->mark[GR_PROF_PERIOD];v[1]=mk->mark[10];v[2]=mk->mark[11];profile_line(ctx,19,c,v,3);
    /* the stereo engine's words (samplers-st stereo/audio.c): +4 state<<16 |
     * drive, +8 multimode<<16 | AMP, +12 send<<16 | sampler renders */
#define STW(o) (*(const volatile u32 *)(ST_STEREO_MAIN+ST_STEREO_PROFILE+(o)))
    w=STW(4);v[0]=w&0xffffu;w=STW(8);v[1]=w>>16;v[2]=w&0xffffu;w=STW(12);v[3]=w>>16;
#undef STW
    profile_line(ctx,11,d,v,4);
    return 1;
}
#endif
/* ---------- SYN 1 ---------- */
/* One channel's 96 bins over WAVE_W columns, centred on y, +-half rows. */
static void band(const short *lo,const short *hi,s32 y,s32 half)
{
    s32 i,bin,low,high;
    for(i=0;i<WAVE_W;i++){
        bin=i*95/(WAVE_W-1);
        if(lo[bin]>hi[bin]){span(WAVE_X+i,y,y);continue;}
        low=y+(lo[bin]*half)/32768;high=y+(hi[bin]*half)/32768;
        span(WAVE_X+i,low,high);
    }
}
/* A grain: a 3 x 3 ring on a cleared 5 x 5, readable on the wave and off it. */
static void grain_square(s32 x,s32 y)
{
    s32 i,j;
    for(i=-2;i<=2;i++)for(j=-2;j<=2;j++)undot(x+i,y+j);
    for(i=-1;i<=1;i++){dot(x+i,y-1);dot(x+i,y+1);}
    dot(x-1,y);dot(x+1,y);
}
static void page1(const struct st_machine_ui_api *api,void *view,void *ctx,const u32 *raw,const u8 *locked)
{
    const struct st_machine_wave *w;const struct st_machine_cursor *c=0;const struct st_machine_marks *mk=0;
    u32 slot=raw[3]>>8,track,i,at,stereo;s32 x,y,v;char text[8];
    if(slot>127u)slot=127u;
    track=TRACK(view);w=api->wave(slot);
    /* Top row. TUNE in a box: whole semitones between dots when it is exactly
     * on one (at the note's C and its octaves the grains then take the
     * whole-frame runs), else with hundredths and no dots, so that what the
     * box shows is what plays (a fraction below a hundredth shows .01; past
     * 10 semitones tenths, at least .1; the value popup has the hundredths). */
    x=CX(0);FILL(ctx,x+1,42,x+CW-1,42,1);FILL(ctx,x+1,51,x+CW-1,51,1);
    FILL(ctx,x,43,x,50,1);FILL(ctx,x+CW,43,x+CW,50,1);
    v=(s32)(raw[0]&0xffffu)-0x4000;
    {u32 a=(u32)(v<0?-v:v),f=((a&255u)*100u)>>8;char *p=text;
     if(v)*p++=v<0?'-':'+';
     p=number(p,a>>8);
     if(a&255u){
         if(!f)f=1;*p++='.';
         if(a>>8>=10u){*p++=(char)('0'+(f/10?f/10:1));*p=0;}   /* past 10 semitones, tenths: six characters fill the box */
         else{*p++=(char)('0'+f/10);*p++=(char)('0'+f%10);*p=0;}}
     else{dot_row(x+2,x+4,46);dot_row(x+CW-4,x+CW-2,46);}}
    TEXT(ctx,SMALL,x+CW/2,44,2,"%s",text);
    TEXT(ctx,SMALL,CX(1)+CW/2,44,2,"%s","DENS");
    TEXT(ctx,SMALL,CX(2)+CW/2,44,2,"%s","SIZE");
    /* The slot: its pool position, inverted in a box. */
    x=CX(3);number(text,slot+1u);
    FILL(ctx,x+1,42,x+CW+1,42,1);FILL(ctx,x+1,51,x+CW+1,51,1);FILL(ctx,x,43,x,50,1);FILL(ctx,x+CW+2,43,x+CW+2,50,1);
    TEXT(ctx,SMALL,x+CW/2+1,44,2,"%s",text);FILL(ctx,x+2,43,x+CW,50,XOR);
    /* Bottom row. */
    {static const char *const names[4]={"POS","SCAN","SPRD","PAN"};
     for(i=0;i<4;i++)TEXT(ctx,SMALL,CX(i)+CW/2,1,2,"%s",names[i]);}
    /* The sample. */
    if(!w || !w->ready || !w->frames){
        u32 frames=w?w->frames:0;
        TEXT(ctx,SMALL,WAVE_X+WAVE_W/2,22,2,"%s",!w || (!frames && w->ready)?"NO SAMPLE":"LOADING WAVE");
    }else{
        stereo=api->version>=8 && w->channels==2;
        if(stereo){band(w->lo,w->hi,L_Y,BAND);band(w->lo_r,w->hi_r,R_Y,BAND);}
        else band(w->lo,w->hi,MONO_Y,MONO_H);
        /* The playhead: AUDIO's while the track plays, else POS. The core
         * lends the record only for this slot's PCM. */
        c=api->cursor(track,slot);
        if(c && c->active && c->frames)at=(c->position>=c->frames?c->frames-1u:c->position)*(u32)(WAVE_W-1)/c->frames;
        else at=(raw[4]>0x7f00u?0x7f00u:raw[4])*(u32)(WAVE_W-1)/0x7f00u;
        x=WAVE_X+(s32)at;
        for(y=HEAD_LO;y<=HEAD_HI;y++)if(!(y&1))dot(x,y);else undot(x,y);
        FILL(ctx,x,HEAD_HI-1,x+1,HEAD_HI+1,1);
        /* The grains (core 2.11). */
        if(api->version>=10 && api->marks)mk=api->marks(track,slot);
#if GR_PROFILE
        if(profile(ctx,mk))mk=0;
#endif
        if(mk)for(i=0;i<16;i++){
            u32 m=mk->mark[i],pan;
            if(!(m&GR_MARK))continue;
            pan=GR_MARK_PAN(m);if(pan<1u)pan=1u;else if(pan>31u)pan=31u;
            x=WAVE_X+(s32)(GR_MARK_AT(m)*(u32)(WAVE_W-1)/1023u);
            y=L_Y-((s32)pan-1)*(L_Y-R_Y)/30;
            grain_square(x,y);
        }
    }
    /* p-locks: the control's cell inverted. */
    for(i=0;i<8;i++){
        if(!locked[i] || i==3)continue;
        x=CX(i&3u);
        if(i<4)FILL(ctx,x-1,42,x+CW+1,51,XOR);else FILL(ctx,x-1,0,x+CW+1,7,XOR);
    }
    if(locked[3]){x=CX(3);FILL(ctx,x-1,41,x+CW+3,41,1);}   /* a locked sample: underlined */
}

/* ---------- SYN 2 ---------- */
/* AMNT: a dotted line with the grains that can sound around it (x0 the
 * cell's left): AMNT, at most GR_MAX_PAN with PAN above 0 (engine.c). */
static void amount(s32 x0,u32 n)
{
    static const signed char at[8][2]={{-5,47},{4,49},{-3,42},{5,43},{-6,37},{3,38},{-4,32},{6,34}};
    s32 mid=x0+CW/2,i;
    dot_col(mid,31,50);
    for(i=0;i<(s32)n && i<8;i++)box(mid+at[i][0]-1,at[i][1],mid+at[i][0]+1,at[i][1]+1);
}
/* DIR: an arrow, and a dotted scale with a tick at the share forward. */
static void direction(s32 x0,u32 raw)
{
    s32 x,y=44,tick;
    dot_row(x0+2,x0+10,y);
    for(x=0;x<4;x++)span(x0+11+x,y-3+x,y+3-x);
    dot_row(x0,x0+CW-1,33);
    tick=x0+(s32)((raw>0x7f00u?0x7f00u:raw)*(u32)(CW-1)/0x7f00u);
    span(tick,33,36);
}
/* The window across FADE and SHAP, as engine.c computes it: a raised-cosine
 * attack FADE x SHAP of the grain and release FADE x (1 - SHAP), outlined,
 * every other pixel under it lit (the Tonverk's dotted fill). */
static void window_shape(s32 x0,s32 x1,s32 y0,s32 y1,u32 fade,u32 shap)
{
    static const short rc[17]={0,312,1247,2761,4799,7281,10114,13187,16383,19580,22653,25486,27968,30006,31520,32452,32767};
    s32 n=x1-x0,i,y,last=y0,h=y1-y0;u32 w,atk,rel;
    if(fade>0x7f00u)fade=0x7f00u;if(fade<0x0100u)fade=0x0100u;if(shap>0x7f00u)shap=0x7f00u;
    w=(u32)n*fade/0x7f00u;atk=w*shap/0x7f00u;rel=w-atk;
    dot_row(x0,x1,y0);
    for(i=0;i<=n;i++){
        u32 a=(u32)i,q;s32 v=32767;
        if(atk && a<atk){q=a*16u/atk;v=rc[q];}
        else if(rel && (u32)n-a<rel){q=((u32)n-a)*16u/rel;v=rc[q];}
        y=y0+v*h/32767;
        span(x0+i,i?last:y,y);
        {s32 f;for(f=y0+1+((i+y0)&1);f<y;f+=2)dot(x0+i,f);}
        last=y;
    }
}
/* MODE: RAND scattered dots, SYNC even ticks, OSC the Tonverk's switch. */
static void mode_icon(s32 x0,u32 mode)
{
    s32 x=x0+3,i;
    if(mode>=GR_OSC){
        dot_row(x+1,x+9,19);dot_row(x+1,x+9,15);dot(x,16);dot(x,17);dot(x,18);
        box(x+11,15,x+15,19);undot(x+11,15);undot(x+15,15);undot(x+11,19);undot(x+15,19);
    }else if(mode==GR_SYNC){
        for(i=0;i<5;i++)span(x+i*4,15,19);
        dot_row(x,x+16,15);
    }else{
        static const signed char at[7][2]={{0,17},{3,19},{6,15},{8,18},{11,16},{13,19},{16,15}};
        for(i=0;i<7;i++)box(x+at[i][0],at[i][1],x+at[i][0]+1,at[i][1]+1);
    }
}
static void page2(void *ctx,const u32 *raw,const u8 *locked,u32 pan)
{
    static const char *const modes[3]={"RAND","SYNC","OSC"};
    u32 i,mode=raw[4]>>8,n=raw[0]>>8;s32 x;
    (void)ctx;
    if(n>GR_MAX)n=GR_MAX;
    if(pan && n>GR_MAX_PAN)n=GR_MAX_PAN;
    amount(CX(0),n);
    direction(CX(1),raw[1]);
    window_shape(CX(2),CX(3)+CW,33,49,raw[2],raw[3]);
    {static const char *const names[4]={"AMNT","DIR","FADE","SHAP"};
     for(i=0;i<4;i++)TEXT(ctx,SMALL,CX(i)+CW/2,24,2,"%s",names[i]);}
    if(mode>GR_OSC)mode=GR_OSC;
    mode_icon(CX(0),mode);
    TEXT(ctx,SMALL,CX(0)+CW/2,8,2,"%s",modes[mode]);
    TEXT(ctx,SMALL,CX(0)+CW/2,1,2,"%s","MODE");
    for(i=1;i<4;i++)empty_slot(CX(i)+2,3,CX(i)+CW-2,20);
    for(i=0;i<5;i++){
        if(!locked[i])continue;
        x=CX(i&3u);
        if(i<4)FILL(ctx,x-1,23,x+CW+1,30,XOR);else FILL(ctx,x-1,0,x+CW+1,6,XOR);
    }
}

void grain_draw(const struct st_machine_ui_api *api,const struct core_machine_def *m,void *view,void *ctx,u32 page)
{
    u32 raw[8],i;u8 locked[8];
    if(m->type!=GRAIN_TYPE || page>1)return;
    if(slot_list_draw && slot_list_draw(view,ctx,GRAIN_TYPE,page))return;     /* SAMP turning: the pool list */
    /* The page's controls, knob by knob (main.c's layout: SYN 1's G is SPRD,
     * control 14; SYN 2 has five, its F, G and H empty). */
    {static const unsigned char knobs[2][8]={{0,1,2,3,4,5,14,7},{8,9,10,11,12,255,255,255}};
     for(i=0;i<8;i++){raw[i]=0;locked[i]=0;if(knobs[page][i]!=255u)raw[i]=get(view,knobs[page][i],locked+i);}}
    canvas(ctx);
    FILL(ctx,19,0,124,51,0);
    if(page==0)page1(api,view,ctx,raw,locked);
    else{u8 lk;page2(ctx,raw,locked,get(view,7,&lk)&0xffffu);}
    PAGE_INDICATOR(view,ctx,2,page,7);
}
/* Redraw when the wave arrives or changes, and while the grains or the
 * playhead move: at most every GRAIN_MOVING_CALLS idle calls. */
#define GRAIN_MOVING_CALLS 2u
int grain_idle(const struct st_machine_ui_api *api,const struct core_machine_def *m,void *view,u32 page)
{
    static u32 shown[6],idle_calls,moved_at,moving;
    u32 now[6],slot,track,i,h;int changed=0;
    const struct st_machine_wave *w;const struct st_machine_cursor *c;const struct st_machine_marks *mk=0;
    if(m->type!=GRAIN_TYPE || page>1)return 0;
    if(slot_list_active && slot_list_active(view))return slot_list_idle(view,GRAIN_TYPE,page);
    if(slot_list_idle && slot_list_idle(view,GRAIN_TYPE,page))changed=1;     /* the list just closed */
    if(page!=0){shown[0]=0;return changed;}
    slot=get(view,3u,0)>>8;if(slot>127u)slot=127u;
    api->wave_idle(slot,2048);                  /* refines the wave; asks AUDIO for its records */
    w=api->wave(slot);track=TRACK(view);c=api->cursor(track,slot);
    if(api->version>=10 && api->marks)mk=api->marks(track,slot);
    now[0]=(u32)view;now[1]=slot;now[2]=w?w->frames:0;now[3]=w?w->ready:0;
    /* What moves: the playhead (a column's worth) and the grains. */
    h=c && c->active && c->frames?c->position*(u32)WAVE_W/c->frames+1u:0;
    if(mk)for(i=0;i<16;i++)h=h*33u^mk->mark[i];
    now[4]=h;now[5]=0;
    idle_calls++;
    for(i=0;i<4;i++)if(shown[i]!=now[i])changed=1;
    moving=shown[4]!=now[4];
    if(moving){
        if(!changed && idle_calls-moved_at<GRAIN_MOVING_CALLS)return 0;   /* keep it for later */
        moved_at=idle_calls;changed=1;
    }
    for(i=0;i<6;i++)shown[i]=now[i];
    return changed;
}
