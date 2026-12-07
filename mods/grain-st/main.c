/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN (type 73): a granular sample machine after the Tonverk's Grainer
 * (README.md). MAIN owns the descriptor and the SYN pages only; the sound
 * is audio.c and engine.c. Both pages follow the Tonverk's knob order:
 *   SYN 1: TUNE DENS SIZE SAMP / POS SCAN SPRD PAN
 *   SYN 2: AMNT DIR  FADE SHAP / MODE  -    -    -
 * Control 13 is hidden: the core sends AUDIO the tempo in it (core 2.8).
 * Control 6 is hidden and always 0: its Sound word (1a) reaches the track's
 * native chain as the drive's dry/wet mix (row word 28; the stock IRQ copies
 * Sound words 11..1a into rows 1f..28), so any value there drives the grains
 * through the native clipper and makes a stereo track run the native drive on
 * all eight R buffers. SPRD, knob G of SYN 1, is control 14 instead.
 * page.c draws both pages as the Tonverk's Grainer pages; values show in
 * the native pop-up through format. Turning SAMP opens the pool list of SP
 * WAVETBL (mods/wavetable-st, slot-list.c), referenced weak: in a bank
 * without SP WAVETBL there is no list and SAMP turns as a plain control.
 */
#include <syntakt/machines.h>
typedef st_u32 u32;
#define GRAIN_TYPE 73u
#define P(label,name,hi,init) {label,name,0,hi,init,0x13}
/* SAMP has the pool sample slot's alias (0x1f2): the page randomize
 * (SYN+YES) leaves it alone, and its value reads as the pool's name.
 * TUNE spans +-24 semitones (the Tonverk's +-2 octaves). The long names
 * title the value pop-up as "name=value" on one row: kept short. */
static const struct core_machine_param grain_controls[15]={
    {"TUNE","TUNE",0x2800,0x5800,0x4000,0x13},
    P("DENS","DENSITY",0x7f00,0x4000),
    P("SIZE","GRAIN SIZE",0x7f00,0x4000),
    {"SAMP","SAMPLE",0,0x7f00,0,0x1f2},
    P("POS","POSITION",0x7f00,0),
    P("SCAN","SCAN",0x7f00,0x4000),
    {"-","NONE",0,0,0,0x13},                            /* the native drive's mix: kept at 0 */
    P("PAN","PAN SPREAD",0x7f00,0),
    {"AMNT","GRAIN AMOUNT",0x0100,0x0700,0x0400,0x13},
    P("DIR","DIRECTION",0x7f00,0x7f00),
    {"FADE","WINDOW FADE",0x0100,0x7f00,0x7f00,0x13},   /* 1..127: 0 clicked on every grain */
    P("SHAP","WINDOW SHAPE",0x7f00,0x4000),
    P("MODE","PLAY MODE",0x0200,0),
    {"TMPO","TEMPO",0,0xffff,14400,ST_MACHINE_TEMPO_PARAMETER},
    P("SPRD","SPREAD",0x7f00,0)
};
const struct core_machine_def grain_machine={73,15,"SP GRAIN","GRAIN","SYN",grain_controls,ST_MACHINE_NO_INIT,44,11,15};

enum {INTEGER,TUNE,SIZE,SAMPLE,DECIMAL,SCAN,AMOUNT,PERCENT,MODE};
static const unsigned char grain_kinds[15]={TUNE,INTEGER,SIZE,SAMPLE,DECIMAL,SCAN,INTEGER,INTEGER,
    AMOUNT,PERCENT,INTEGER,INTEGER,MODE,INTEGER,INTEGER};
static u32 kind(const struct core_machine_def *m,u32 index)
{return m->type==GRAIN_TYPE && index<15u?grain_kinds[index]:INTEGER;}
static char text[24];
static char *number(char *p,u32 n)
{if(n>=1000)*p++='0'+n/1000;if(n>=100)*p++='0'+n/100%10;if(n>=10)*p++='0'+n/10%10;*p++='0'+n%10;*p=0;return p;}
static char *word(char *p,const char *s){while(*s)*p++=*s++;*p=0;return p;}
/* Two decimals of a Q8 fraction. */
static char *hundredths(char *p,u32 raw){u32 f=((raw&255u)*100u)>>8;*p++='.';*p++='0'+f/10;*p++='0'+f%10;*p=0;return p;}
/* SIZE in ms: 10 x 200^(raw/0x7f00), as engine.c's grain_size, without its tables. */
static u32 size_ms(u32 raw)
{
    /* 200^(1/16) = 1.39271: sixteen steps of 1.39271 between 10 ms and 2 s,
     * interpolated linearly in between (the display only). */
    static const unsigned short ms[17]={10,14,19,27,38,52,73,102,141,197,274,382,532,741,1031,1436,2000};
    u32 x=raw>0x7f00u?0x7f00u:raw,k=x*16u/0x7f00u,r=x*16u%0x7f00u;
    if(k>=16u)return 2000u;
    return ms[k]+(ms[k+1]-ms[k])*r/0x7f00u;
}
static const char *format(const struct st_machine_ui_api *api,const struct core_machine_def *m,u32 index,u32 raw)
{
    u32 k=kind(m,index),n=raw>>8,popup=api->version<2 || api->format_context!=ST_UI_FORMAT_CONTROL;
    char *p=text;int v;
    switch(k){
    case SAMPLE:
        if(!popup)return m->parameter[index].label;
        if(!api->sample_name(n<128?n:127,text))word(p,"NO SAMPLE");
        return text;
    case MODE:{static const char *const modes[3]={"RAND","SYNC","OSC"};word(p,modes[n<3?n:2]);return text;}
    case SIZE:
        if(!popup)return 0;
        n=size_ms(raw);
        if(n<1000u){p=number(p,n);word(p," MS");}
        else{p=number(p,n/1000u);*p++='.';n=n%1000u/10u;*p++='0'+n/10;*p++='0'+n%10;word(p," S");}
        return text;
    case PERCENT:p=number(p,(raw*100u+0x3f80u)/0x7f00u);word(p,popup?"% FWD":"%");return text;
    case DECIMAL:p=number(p,n);hundredths(p,raw);return text;
    case TUNE:
        v=(int)raw-0x4000;*p++=v<0?'-':'+';raw=v<0?(u32)-v:(u32)v;p=number(p,raw>>8);hundredths(p,raw);
        return text;
    case SCAN:                                  /* -2.00..+1.97 times real time */
        v=((int)raw-0x4000)*2;*p++=v<0?'-':'+';raw=v<0?(u32)-v:(u32)v;
        n=(raw*100u+0x2000u)>>14;                   /* hundredths, rounded */
        p=number(p,n/100u);n%=100u;*p++='.';*p++='0'+n/10;*p++='0'+n%10;*p=0;
        return text;
    }
    return 0;
}
/* No native dials: page.c draws every control (a native dial reaches past
 * the page's clearing and stays as a mark, as SP WAVETBL found). */
static int dial(const struct st_machine_ui_api *api,const struct core_machine_def *m,u32 index,const struct st_machine_dial *d)
{
    (void)api;(void)d;return m->type==GRAIN_TYPE && index<15u && index!=6u && index!=13u;
}
/* TUNE, POS and SCAN keep the native fine encoder (Q8 fractions). */
static u32 policy(u32 i){return i==0 || i==4 || i==5?0x1f1:0xffffffffu;}
static const u32 grain_layout[16] __attribute__((aligned(4)))={
    0,1,2,3,4,5,14,7,
    8,9,10,11,12,0xffffffffu,0xffffffffu,0xffffffffu};
/* page.c: the pages drawn as the Tonverk's Grainer pages. */
void grain_draw(const struct st_machine_ui_api *,const struct core_machine_def *,void *,void *,u32);
int grain_idle(const struct st_machine_ui_api *,const struct core_machine_def *,void *,u32);
const struct st_machine_ui grain_ui={GRAIN_TYPE,2,grain_layout,grain_draw,grain_idle,dial,format,policy};
