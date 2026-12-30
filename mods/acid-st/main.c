/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY ACID (type 74): a 303-style bass voice with its own resonant low-pass,
 * filter envelope, accent and slide. MAIN owns the descriptor and the SYN
 * pages only; the sound is audio.c and engine.c. The stock FLTR, AMP and FX
 * pages still follow the machine. The line generator is its own module, on
 * the TRIG pages of every audio track (mods/acid-gen-st).
 *
 * The per-step switches ACNT (accent) and SLDE (slide) sit on native Sound
 * words (controls 6 and 7), so that a p-lock on a trig reaches AUDIO with
 * that trig. Control 6's word (1a) is also the native drive's mix: audio.c
 * reads it and writes it back to 0 every block (docs/MACHINE-REFERENCE.md).
 */
#include <syntakt/machines.h>
typedef st_u32 u32;
#define P(label,name,hi,init) {label,name,0,hi,init,0x13}
static const struct core_machine_param acid_controls[14]={
    P("CUT","CUTOFF",0x7f00,0x2000),
    P("RES","RESONANCE",0x7f00,0x6800),
    P("ENV","ENV MOD",0x7f00,0x3000),
    P("DEC","DECAY",0x7f00,0x2800),
    P("ACC","ACCENT",0x7f00,0x5000),
    P("SLD","SLIDE TIME",0x7f00,0x5e00),
    P("ACNT","ACCENT STEP",0x0100,0),
    P("SLDE","SLIDE STEP",0x0100,0),
    {"TUNE","TUNE",0x1000,0x7000,0x4000,0x13},
    P("WAVE","WAVEFORM",0x0200,0),
    P("DRIV","DRIVE",0x7f00,0x1000),
    P("LEV","LEVEL",0x7f00,0x6400),
    P("DTYP","DRIVE TYPE",0x0400,0),           /* 0.6.0: PRE OVDR DIST FUZZ FOLD */
    P("DTON","DRIVE TONE",0x7f00,0x7f00)
};
const struct core_machine_def acid_machine={74,14,"SY ACID","ACID","SYN",acid_controls,ST_MACHINE_NO_INIT,44,11,16};

static const char *const acid_waves[3]={"SAW","SQR","TRI"};
static const char *const acid_dists[5]={"PRE","OVDR","DIST","FUZZ","FOLD"};
static char acid_text[12];
static const char *format(const struct st_machine_ui_api *api,const struct core_machine_def *m,u32 index,u32 raw)
{
    char *p=acid_text;const char *s;int v;u32 n;
    (void)api;
    if(m->type!=74)return 0;
    if(index==6 || index==7){s=raw>>8?"ON":"OFF";while(*s)*p++=*s++;*p=0;return acid_text;}
    if(index==9){n=raw>>8;s=acid_waves[n<3?n:2];while(*s)*p++=*s++;*p=0;return acid_text;}
    if(index==12){n=raw>>8;s=acid_dists[n<5?n:0];while(*s)*p++=*s++;*p=0;return acid_text;}
    if(index==8){                                     /* semitones, two decimals */
        u32 f;v=(int)raw-0x4000;
        *p++=v<0?'-':'+';raw=v<0?(u32)-v:(u32)v;n=raw>>8;
        if(n>=10)*p++='0'+n/10;*p++='0'+n%10;
        f=((raw&255u)*100u)>>8;*p++='.';*p++='0'+f/10;*p++='0'+f%10;*p=0;return acid_text;
    }
    return 0;
}
/* TUNE keeps the native fine encoder (Q8 fractions); the rest is coarse. */
static u32 policy(u32 i){return i==8?0x1f1:0xffffffffu;}
static const u32 acid_layout[16] __attribute__((aligned(4)))={0,1,2,3,4,5,6,7,8,9,10,11,12,13,
    0xffffffffu,0xffffffffu};
const struct st_machine_ui acid_ui={74,2,acid_layout,
    ST_MACHINE_NO_CALLBACK,ST_MACHINE_NO_CALLBACK,ST_MACHINE_NO_CALLBACK,format,policy};
