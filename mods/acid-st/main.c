/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY ACID (type 74): a 303-style bass voice with its own resonant low-pass,
 * filter envelope, accent and slide. MAIN owns the descriptor and the SYN
 * pages (the third, GEN, is the line generator's: generate.c, gen.c); the
 * sound is audio.c and engine.c. The stock FLTR, AMP and FX pages still
 * follow the machine.
 *
 * The per-step switches ACNT (accent) and SLDE (slide) sit on native Sound
 * words (controls 6 and 7), so that a p-lock on a trig reaches AUDIO with
 * that trig. Control 6's word (1a) is also the native drive's mix: audio.c
 * reads it and writes it back to 0 every block (docs/MACHINE-REFERENCE.md).
 */
#include <syntakt/machines.h>
typedef st_u32 u32;
#define P(label,name,hi,init) {label,name,0,hi,init,0x13}
static const struct core_machine_param acid_controls[18]={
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
    /* GEN page: the generator's settings (generate.c); AUDIO ignores them */
    P("DENS","DENSITY",0x7f00,0x5a00),
    P("ACCP","ACCENT CHANCE",0x7f00,0x2800),
    P("SLDP","SLIDE CHANCE",0x7f00,0x1e00),
    P("RNGE","NOTE RANGE",0x7f00,0x4000),
    P("OCTP","OCTAVE CHANCE",0x7f00,0x1400),
    P("MUT","MUTATION",0x7f00,0x2000)
};
const struct core_machine_def acid_machine={74,18,"SY ACID","ACID","SYN",acid_controls,ST_MACHINE_NO_INIT,44,11,16};

static const char *const acid_waves[3]={"SAW","SQR","TRI"};
static char acid_text[12];
static const char *format(const struct st_machine_ui_api *api,const struct core_machine_def *m,u32 index,u32 raw)
{
    char *p=acid_text;const char *s;int v;u32 n;
    (void)api;
    if(m->type!=74)return 0;
    if(index==6 || index==7){s=raw>>8?"ON":"OFF";while(*s)*p++=*s++;*p=0;return acid_text;}
    if(index==9){n=raw>>8;s=acid_waves[n<3?n:2];while(*s)*p++=*s++;*p=0;return acid_text;}
    if(index==8){                                     /* semitones, two decimals */
        u32 f;v=(int)raw-0x4000;
        *p++=v<0?'-':'+';raw=v<0?(u32)-v:(u32)v;n=raw>>8;
        if(n>=10)*p++='0'+n/10;*p++='0'+n%10;
        f=((raw&255u)*100u)>>8;*p++='.';*p++='0'+f/10;*p++='0'+f%10;*p=0;return acid_text;
    }
    if(index==15){                                    /* RNGE in semitones */
        n=((raw>>8)*24u+63u)/127u;
        if(n>=10)*p++='0'+n/10;*p++='0'+n%10;*p++='S';*p++='T';*p=0;return acid_text;
    }
    return 0;
}
/* TUNE keeps the native fine encoder (Q8 fractions); the rest is coarse. */
static u32 policy(u32 i){return i==8?0x1f1:0xffffffffu;}
static const u32 acid_layout[24] __attribute__((aligned(4)))={0,1,2,3,4,5,6,7,8,9,10,11,
    0xffffffffu,0xffffffffu,0xffffffffu,0xffffffffu,
    12,13,14,15,16,17,0xffffffffu,0xffffffffu};
/* The GEN page's menu (generate.c) draws over the page while it is open. */
extern int acid_menu_draw(void *view,void *ctx);
extern int acid_menu_idle(void *view);
static void draw(const struct st_machine_ui_api *api,const struct core_machine_def *m,void *view,void *ctx,u32 page)
{(void)api;(void)m;if(page==2)acid_menu_draw(view,ctx);}
static int idle(const struct st_machine_ui_api *api,const struct core_machine_def *m,void *view,u32 page)
{(void)api;(void)m;(void)page;return acid_menu_idle(view);}
const struct st_machine_ui acid_ui={74,3,acid_layout,draw,idle,ST_MACHINE_NO_CALLBACK,format,policy};
