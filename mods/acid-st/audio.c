/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY ACID on the AUDIO CPU: eight independent voices, 48 kHz, 32 frames.
 * The native update prepares declick and gains (as SP WAVETBL does), then
 * the engine (engine.c) writes the voice. The stock render filter is left
 * out: this is a 48 kHz synth. FLTR, AMP and FX follow in the OS.
 */
#include <syntakt/machines.h>
#include "engine.h"

/* Tests substitute only the firmware boundaries, never the engine. */
#ifndef ACID_STOCK_BOUNDARIES
#define ACID_TRACK_BASE 0x80000000u
#define ACID_EXTENDED st_machine_extended
#define ACID_NATIVE_UPDATE(p,v,n) ((void (*)(unsigned,void *,const void *))0x400097dcu)(p,v,n)
#define ACID_DECLICK(v) ((void (*)(void *))0x40003d42u)(v)
#define ACID_GAIN(a,v) ((void (*)(void *,void *))0x400045a0u)(a,v)
#define ACID_MIX(a,b,o,l,v) ((void (*)(void *,void *,void *,void *,void *))0x400049f4u)(a,b,o,l,v)
#define ACID_AMP_IDLE(t) (((const volatile unsigned *)0x800049e0u)[3*(t)]==0 && ((const volatile unsigned *)0x800049e0u)[3*(t)+2]==0)
#endif
/* Row word 41h (params[33h]) is the AMP page's AENR: when it is not 0, this
 * block's trig restarts the AMP envelope (40001476, row byte 82h) and resets
 * the multimode and base-width memory. The stock code copies it from MAIN's
 * frame every block (400009d0), so a value written here lasts one block. */
#define ACID_AENR 0x33u
#define ACID_SIGNATURE 0x41430101u
#define ACID_REST_BLOCKS 32u
/* Extended controls 8..13 (main.c): TUNE, WAVE, DRIV, LEV, DTYP, DTON. */
#define ACID_EXT 6u
static const unsigned short acid_ext_default[ACID_EXT]={0x4000,0,0x1000,0x6400,0,0x7f00};
struct acid_track {
    struct acid_voice voice;
    unsigned loaded,live,quiet;
    unsigned legato;   /* this block is a slide trig over a sounding note */
    unsigned short ext[ACID_EXT];
};
static struct acid_track acid_tracks[8];

static int acid_track_of(const void *voice)
{
    unsigned offset=(unsigned)voice-ACID_TRACK_BASE;
    return offset<8u*0x708u && offset%0x708u==0?(int)(offset/0x708u):-1;
}
static unsigned knob(unsigned short raw){return raw>>8;}

static struct acid_in acid_inputs[8];

void acid_update(unsigned pitch,void *voice,const unsigned short *params)
{
    unsigned *v=voice,i,trig;
    unsigned short native[71];
    const unsigned short *ext;
    struct acid_track *s;
    struct acid_in *in;
    int t=acid_track_of(voice);
    if(t<0)return;
    s=acid_tracks+t;in=acid_inputs+t;trig=v[0x38/4]!=0;
    if(v[0x6f8/4]!=ACID_SIGNATURE || !s->loaded){
        acid_init(&s->voice);
        for(i=0;i<ACID_EXT;i++)s->ext[i]=acid_ext_default[i];
        s->loaded=1;s->live=0;s->quiet=0;
    }
    /* Slide legato (0.4.0): a trig with SLDE on (word 19h; it comes in the
     * same MAIN frame as the trig bit, +34h) over a note the AMP still
     * sounds keeps the AMP envelope, the native filter and the voice's gain
     * going: AENR is 0 for this block only, and the render skips the gain
     * ramp's dip to 0 (400045a0 on +34h). From silence, a slide trig
     * starts its note as any trig does. */
    s->legato=v[0x34/4]!=0 && s->live && knob(params[0x19])!=0 && !ACID_AMP_IDLE(t);
    if(s->legato)((unsigned short *)params)[ACID_AENR]=0;
    /* Null until MAIN's values for this machine arrived: keep the last ones. */
    ext=ACID_EXTENDED(params);
    if(ext)for(i=0;i<ACID_EXT;i++)s->ext[i]=ext[i];
    /* Native words: CUT RES ENV DEC ACC SLD ACNT SLDE (12..17, 1a, 19). */
    in->cutoff=knob(params[0x12]);in->reso=knob(params[0x13]);
    in->envmod=knob(params[0x14]);in->decay=knob(params[0x15]);
    in->accent=knob(params[0x16]);in->slide_time=knob(params[0x17]);
    in->accented=knob(params[0x1a])!=0;in->slide=knob(params[0x19])!=0;
    in->pitch=(int)(pitch>>8)+((int)s->ext[0]-0x4000);
    in->wave=knob(s->ext[1]);in->drive=knob(s->ext[2]);in->level=knob(s->ext[3]);
    in->dist=knob(s->ext[4]);in->tone=knob(s->ext[5]);
    in->trig=trig;
    if(trig){s->live=1;s->quiet=0;}
    /* Sleep only after the native AMP has finished; the next trig wakes the voice. */
    if(!trig && ACID_AMP_IDLE(t)){
        if(s->quiet<ACID_REST_BLOCKS)s->quiet++;
        if(s->quiet==ACID_REST_BLOCKS)s->live=0;
    }else s->quiet=0;
    for(i=0;i<71;i++)native[i]=params[i];
    /* Control 6 (ACNT) is stored in word 1a, the native drive's dry/wet mix
     * that the chain reads after the render: read above, kept at 0 (dry)
     * every block, as SP WAVETBL and SP GRAIN do. */
    ((unsigned short *)params)[0x1a]=0;
    native[0x12]=native[0x13]=native[0x14]=0x4000;
    native[0x15]=0;native[0x16]=native[0x17]=0x4000;
    native[0x18]=0;native[0x19]=0x7f00;native[0x1a]=0;
    ACID_NATIVE_UPDATE(60u<<16,voice,native);
    v[2]=0x3fffffffu;v[3]=0;
    if(trig){v[6]=0x3fffffffu;v[7]=0;}
    v[0x6d4/4]=0;v[0x6d8/4]=0;v[0x6e8/4]=0;
    /* The stock reset clears this word; it is not passed to the PCM render filter. */
    v[0x6f8/4]=ACID_SIGNATURE;
}
void acid_render(void *out,void *voice)
{
    int acc[32],b[32],locals[2]={0,1};
    int t=acid_track_of(voice);unsigned i;
    struct acid_track *s;
    if(t<0){for(i=0;i<32;i++)((int *)out)[i]=0;return;}
    s=acid_tracks+t;
    for(i=0;i<32;i++){acc[i]=0;b[i]=0;}
    if(s->loaded && s->live)acid_block(&s->voice,acid_inputs+t,acc);
    /* The trig is consumed once: the next block is not a new note. */
    acid_inputs[t].trig=0;
    ACID_DECLICK(voice);
    if(s->legato){
        unsigned *v=voice,now=v[0x34/4];
        v[0x34/4]=0;ACID_GAIN(acc,voice);v[0x34/4]=now;
    }else ACID_GAIN(acc,voice);
    ACID_MIX(acc,b,out,locals,voice);
}
