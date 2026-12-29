/* SPDX-License-Identifier: GPL-2.0-or-later
 * SP GRAIN on the AUDIO CPU: eight independent voices, 48 kHz, 32 frames.
 * The native update prepares declick and gains (as SP WAVETBL does), the
 * grains (engine.c) replace the PCM, and the native tail runs on L, and on R
 * for a stereo track. The stock render filter is left out: the grains are
 * interpolated at 48 kHz. FLTR, AMP and FX follow in the OS.
 *
 * Stereo: with PAN above 0 the grains are spread between L and R and the
 * track is claimed as a stereo track (docs/MACHINE-REFERENCE.md, "Stereo
 * tracks") while it sounds. The stereo engine is samplers-st's, referenced
 * weak: in a bank without it the track stays mono and L carries (L + R) / 2.
 * With PAN at 0 the grains are mono and the track costs no R pass, except to
 * finish a stereo tail.
 */
#include <syntakt/audio-hot.h>
#include <syntakt/machines.h>
#include <syntakt/stereo.h>
#include "engine.h"
/* A measurement build adds grain-test.h to a copy of this folder (as
 * samplers-st's stereo-test.h): GR_ALWAYS_LIVE 1 keeps every SP GRAIN voice
 * computing its grains from its first trig on, even after its AMP envelope
 * has closed, so that CPU A shows what each track costs while it plays. */
#if __has_include("grain-test.h")
#include "grain-test.h"
#endif
#ifndef GR_ALWAYS_LIVE
#define GR_ALWAYS_LIVE 0
#endif
/* A profile build (GR_PROFILE 1 in grain-test.h) times the parts of every
 * SP GRAIN track's update and render with the DMA timer System info's meter
 * runs (it counts only while System info measures, like the stereo engine's
 * profile) and shows them on SYN 1 instead of the grains (page.c). */
#ifndef GR_PROFILE
#define GR_PROFILE 0
#endif
/* A bench build (GR_BENCH 1, with GR_PROFILE 1) also times small kernels
 * every fourth block (bench.c) and shows them on the odd tracks' SYN 1. */
#ifndef GR_BENCH
#define GR_BENCH 0
#endif
#if GR_BENCH && !GR_PROFILE
#error "GR_BENCH needs GR_PROFILE"
#endif

/* Tests substitute only the firmware boundaries, never the engine. */
#ifndef GR_STOCK_BOUNDARIES
#pragma weak st_stereo_claim
#define GR_TRACK_BASE 0x80000000u
#define GR_EXTENDED st_machine_extended
#define GR_SAMPLE st_machine_sample
#define GR_CHANNELS st_machine_sample_channels
#define GR_NATIVE_UPDATE(p,v,n) ((void (*)(unsigned,void *,const void *))0x400097dcu)(p,v,n)
#define GR_DECLICK(v) ((void (*)(void *))0x40003d42u)(v)
#define GR_AMP_IDLE(t) (((const volatile unsigned *)0x800049e0u)[3*(t)]==0 && ((const volatile unsigned *)0x800049e0u)[3*(t)+2]==0)
#define GR_R(t) ST_STEREO_R(t)
#define GR_CLAIM(t) (st_stereo_claim?st_stereo_claim(t):(int *)0)
#define GR_CURSOR st_machine_cursor_publish
#define GR_MARKS st_machine_marks_publish
/* Accumulators in AUDIO SRAM (one cycle, no cache line to fill), only
 * during this render: the stock sample render's own buffer (samplers-st uses
 * it the same way) for L, and the stereo engine's render scratch for R
 * (stereo.h; free in a render, and unused by anything else when samplers-st
 * is not in the bank). */
#define GR_ACC_L ((int *)0x80008c60u)
#define GR_ACC_R ST_STEREO_SCRATCH
/* tail.c: the sum to the output with the native gain and output ramps. */
#define GR_TAIL1 grain_tail1
#define GR_TAIL2 grain_tail2
#endif
void grain_tail1(const int *acc,int *out,void *voice);
void grain_tail2(const int *accl,const int *accr,int *out_l,int *out_r,void *voice);
/* The display (main.c, SYN 1) every GR_SHOW_BLOCKS blocks (2.7 ms): the
 * playhead in the track's cursor record, the grains in its marks (core 2.11;
 * an older core takes neither). MAIN reads them when its page asks. */
#define GR_SHOW_BLOCKS 4u
/* Grain starts in one block: at most GR_SPAWNS_TRACK on a track and
 * GR_SPAWNS_BLOCK on all SP GRAIN tracks together; the rest start on the next
 * block's first frame (engine.h, spawns). A trig on every track on one step,
 * or OSC starting AMNT grains on one frame, then costs a few blocks a little
 * each instead of one block all of it. The renders run track 0 to 7 in a
 * block, so a track number that does not grow starts a new block. */
#define GR_SPAWNS_TRACK 2u
#define GR_SPAWNS_BLOCK 8u
static unsigned grain_spawns_used,grain_spawns_track=8u;
#define GR_SIGNATURE 0x47520101u
#define GR_REST_BLOCKS 32u
/* Extended controls 8..14, in this order (main.c): AMNT, DIR, FADE, SHAP,
 * MODE, the hidden tempo, then SPRD (not control 6: main.c says why). */
#define GR_EXT 7u
static const unsigned short grain_ext_default[GR_EXT]={0x0400,0x7f00,0x7f00,0x4000,0,GR_TEMPO_DEFAULT,0};
struct grain_track {
    struct grain_voice voice;
    struct grain_in in;
    unsigned loaded,live,quiet,claimed,shown;   /* claimed: stereo in the last block */
    unsigned short ext[GR_EXT],marks[16];
#if GR_PROFILE
    unsigned short pitch8,tune;          /* the last update's pitch >> 8 and TUNE word, for the profile's P line */
#endif
};
static struct grain_track grain_tracks[8];
#if GR_PROFILE
#define GR_CLOCK (*(volatile unsigned *)0xfc07000cu)
#define GR_PROF_BLOCKS 512u
/* Ticks by part over GR_PROF_BLOCKS blocks, all tracks together; shown as
 * permille of the block period, the period in ticks, the grains sounding in
 * tenths a block. */
static unsigned grain_prof[GR_PROF_PARTS],grain_prof_at,grain_prof_block,grain_prof_blocks;
static unsigned short grain_prof_shown[16];
void grain_prof_mark(unsigned part){unsigned now=GR_CLOCK;grain_prof[part]+=now-grain_prof_at;grain_prof_at=now;}
static void grain_prof_new_block(void)
{
    unsigned now=GR_CLOCK,k,unit,v;
    if(grain_prof_block)grain_prof[GR_PROF_PERIOD]+=now-grain_prof_block;
    grain_prof_block=now;
    if(++grain_prof_blocks<GR_PROF_BLOCKS)return;
    unit=grain_prof[GR_PROF_PERIOD]/1000u;
    for(k=0;k<GR_PROF_PERIOD;k++){v=unit?grain_prof[k]/unit:0;grain_prof_shown[k]=(unsigned short)(v>32767u?32767u:v);}
    v=grain_prof[GR_PROF_PERIOD]/GR_PROF_BLOCKS;grain_prof_shown[GR_PROF_PERIOD]=(unsigned short)(v>32767u?32767u:v);
    v=grain_prof[GR_PROF_GRAINS]*10u/GR_PROF_BLOCKS;grain_prof_shown[GR_PROF_GRAINS]=(unsigned short)(v>32767u?32767u:v);
    grain_prof_shown[15]=GR_PROF_MAGIC;
    for(k=0;k<GR_PROF_PARTS;k++)grain_prof[k]=0;
    grain_prof_blocks=0;
}
#if GR_BENCH
#include "bench.c"
#define GR_BENCH_SHOWN gb_shown
#else
#define GR_BENCH_SHOWN grain_prof_shown
#endif
#endif

static int grain_track_of(const void *voice)
{
    unsigned offset=(unsigned)voice-GR_TRACK_BASE;
    return offset<8u*0x708u && offset%0x708u==0?(int)(offset/0x708u):-1;
}
ST_AUDIO_HOT(42,grain_update)
void grain_update(unsigned pitch,void *voice,const unsigned short *params)
{
    unsigned *v=voice,i,trig,slot;
    unsigned short keep[8];
    const unsigned short *ext;
    const struct st_pool_sample *s;
    struct grain_track *g;
    int t=grain_track_of(voice);
#if GR_PROFILE
    unsigned prof_start=GR_CLOCK,prof_native;
#endif
    if(t<0)return;
    g=grain_tracks+t;trig=v[0x38/4]!=0;
    if(v[0x6f8/4]!=GR_SIGNATURE || !g->loaded){
        grain_init(&g->voice,0x9e3779b9u*(2u*(unsigned)t+1u));
        for(i=0;i<GR_EXT;i++)g->ext[i]=grain_ext_default[i];
        g->loaded=1;g->live=0;g->quiet=0;g->claimed=0;
    }
    /* Null until MAIN's values for this machine arrived: keep the last ones. */
    ext=GR_EXTENDED(params);
    if(ext)for(i=0;i<GR_EXT;i++)g->ext[i]=ext[i];
    /* params is the track's native parameter row (+1Ch; the stock IRQ copies
     * the Sound's words 11..1a into it from MAIN's frame), the row the track's
     * native chain reads after the render. Its word 1a is row word 28, the
     * native drive's dry/wet mix: SP GRAIN keeps it at 0 (dry) every block,
     * whatever a Sound or a modulation put there, so that the grains never go
     * through the native clipper and a stereo track's R takes the stereo
     * engine's dry path instead of the native drive on all eight R buffers.
     * Control 6, whose word that is, is hidden and always 0 (main.c). */
    ((unsigned short *)params)[0x1a]=0;
    /* SYN 1 from the native words: TUNE DENS SIZE SAMP POS SCAN (12..17),
     * PAN (control 7, word 19); SPRD is the extended control 14. */
    g->in.step=grain_step((int)(pitch>>8)+((int)params[0x12]-0x4000));
#if GR_PROFILE
    g->pitch8=(unsigned short)(pitch>>8);g->tune=params[0x12];
#endif
    g->in.dens=params[0x13];g->in.size=params[0x14];
    slot=params[0x15]>>8;if(slot>127u)slot=127u;
    s=GR_SAMPLE(slot);
    g->in.pcm=s && s->frames?s->pcm:0;g->in.frames=s?s->frames:0;
    g->in.stereo=g->in.pcm && GR_CHANNELS(slot)==2u;
    g->in.pos=params[0x16];g->in.scan=params[0x17];g->in.sprd=g->ext[6];g->in.pan=params[0x19];
    /* SYN 2: AMNT DIR FADE SHAP MODE, and the tempo. */
    g->in.amnt=g->ext[0];g->in.dir=g->ext[1];
    g->in.fade=g->ext[2]<0x0100u?0x0100u:g->ext[2];    /* FADE 1..127 (main.c): a Sound saved with 0 plays as 1 */
    g->in.shap=g->ext[3];g->in.mode=g->ext[4];g->in.tempo=g->ext[5];
    if(trig){grain_trig(&g->voice);g->live=1;g->quiet=0;}
    /* Sleep only after the native AMP has finished; the next trig wakes the
     * voice. A measurement build never sleeps (GR_ALWAYS_LIVE). */
    if(!GR_ALWAYS_LIVE && !trig && GR_AMP_IDLE(t)){
        if(g->quiet<GR_REST_BLOCKS)g->quiet++;
        if(g->quiet==GR_REST_BLOCKS && g->live){g->live=0;grain_stop(&g->voice);}
    }else g->quiet=0;
    /* The native update sees SYN 1's words neutral (no tune, no sample start
     * or loop of its own): they are set in the row itself around the call
     * and put back after. The native update only reads its parameters
     * (checked on the routine in analog-emu), so it gets what a copy of the
     * row gave it, without copying the row's 71 words every block. */
    {
        unsigned short *row=(unsigned short *)params;
        for(i=0;i<8;i++)keep[i]=row[0x12+i];
        row[0x12]=row[0x13]=row[0x14]=0x4000;
        row[0x15]=0;row[0x16]=row[0x17]=0x4000;
        row[0x18]=0;row[0x19]=0x7f00;
#if GR_PROFILE
        prof_native=GR_CLOCK;
#endif
        GR_NATIVE_UPDATE(60u<<16,voice,params);
#if GR_PROFILE
        prof_native=GR_CLOCK-prof_native;grain_prof[GR_PROF_NATIVE]+=prof_native;
#endif
        for(i=0;i<8;i++)row[0x12+i]=keep[i];
    }
    v[2]=0x3fffffffu;v[3]=0;
    if(trig){v[6]=0x3fffffffu;v[7]=0;}
    v[0x6d4/4]=0;v[0x6d8/4]=0;v[0x6e8/4]=0;
    /* The stock reset clears this word; it is not passed to the PCM render filter. */
    v[0x6f8/4]=GR_SIGNATURE;
#if GR_PROFILE
    grain_prof[GR_PROF_UPDATE]+=GR_CLOCK-prof_start-prof_native;
#endif
}
void grain_render(void *out,void *voice)
{
    int *a,*r,*rout=0;
    unsigned *v=voice,i,spread,want,rendered=0,left;
    int t=grain_track_of(voice);
    struct grain_track *g;
#if GR_PROFILE
    unsigned prof_start=GR_CLOCK,prof_tail;
#endif
    if(t<0){for(i=0;i<32;i++)((int *)out)[i]=0;return;}
#if GR_BENCH
    if((unsigned)t<=grain_spawns_track){grain_bench();prof_start=GR_CLOCK;}
#endif
    g=grain_tracks+t;
    /* PAN above 0 spreads the grains, but not while grains past GR_MAX_PAN
     * still fade out (engine.c, cut: PAN went up while more played): those
     * 5 ms stay mono, so that a turn of PAN on every track never has seven
     * grains a track on both sides in one block. */
    {unsigned m=g->voice.on,n=0;for(;m;m&=m-1u)n++;spread=g->in.pan!=0 && n<=GR_MAX_PAN;}
    a=GR_ACC_L;r=GR_ACC_R;
    for(i=0;i<32;i++)a[i]=0;
    if(spread)for(i=0;i<32;i++)r[i]=0;
    if((unsigned)t<=grain_spawns_track){                        /* a new block */
        grain_spawns_used=0;
#if GR_PROFILE
        grain_prof_new_block();
#endif
    }
    grain_spawns_track=(unsigned)t;
    left=grain_spawns_used<GR_SPAWNS_BLOCK?GR_SPAWNS_BLOCK-grain_spawns_used:0;
    g->in.spawns=left<GR_SPAWNS_TRACK?left:GR_SPAWNS_TRACK;
    if(g->loaded && g->live){
#if GR_PROFILE
        grain_prof_at=GR_CLOCK;
#endif
        rendered=grain_block(&g->voice,&g->in,a,spread?r:0);
#if GR_PROFILE
        grain_prof_mark(GR_PROF_AFTER);grain_prof[GR_PROF_GRAINS]+=rendered;
#endif
        grain_spawns_used+=g->voice.spawned;
    }
    if(g->loaded && ++g->shown>=GR_SHOW_BLOCKS){
        unsigned on=g->live && g->in.pcm;
        g->shown=0;
        if(on)grain_marks(&g->voice,g->marks);
        GR_CURSOR((unsigned)t,on?(unsigned)g->in.pcm:0,on?g->in.frames:0,on?grain_playhead(&g->voice,&g->in):0,on);
#if GR_PROFILE
        /* this track's pitch, TUNE and the step's fraction (0: whole-frame runs) on the P line */
        grain_prof_shown[GR_PROF_PERIOD]=g->pitch8;grain_prof_shown[10]=g->tune;
        grain_prof_shown[11]=(unsigned short)(g->in.step&0xffffu);
        GR_MARKS((unsigned)t,(unsigned)g->in.pcm,g->in.frames,
                 GR_BENCH && (t&1)?GR_BENCH_SHOWN:grain_prof_shown);
#else
        GR_MARKS((unsigned)t,on?(unsigned)g->in.pcm:0,on?g->in.frames:0,on?g->marks:0);
#endif
    }
    /* Stereo while the output can sound. A spread track is stereo while it
     * has grains (no need to look at the signal then), on its trig block, and
     * while the previous block still sounds after the chain on either side
     * (out and R hold it; the stereo engine zeroes R of a track it did not
     * run), so that a tail ends stereo. With PAN at 0 only a stereo tail still
     * sounding on R keeps it, and R is looked at only after a stereo block. */
    if(spread)want=rendered || v[0x38/4]!=0 || st_stereo_audible(GR_R(t)) || st_stereo_audible(out);
    else want=g->claimed && st_stereo_audible(GR_R(t));
    if(want)rout=GR_CLAIM((unsigned)t);
    g->claimed=rout!=0;
    if(!rout && spread)for(i=0;i<32;i++)a[i]=(a[i]>>1)+(r[i]>>1);
    if(rout && !spread)for(i=0;i<32;i++)r[i]=a[i];
    /* The native declick control (it sets the gain target), then the tail
     * in one pass (tail.c): the sum x 4 saturating, the native gain ramp and
     * output ramp, the same words as grain_output and the native calls; R
     * takes the same ramps from the values L started from. */
#if GR_PROFILE
    prof_tail=GR_CLOCK;
#endif
    GR_DECLICK(voice);
    if(rout)GR_TAIL2(a,r,out,rout,voice);else GR_TAIL1(a,out,voice);
#if GR_PROFILE
    {unsigned now=GR_CLOCK;grain_prof[GR_PROF_TAIL]+=now-prof_tail;grain_prof[GR_PROF_RENDER]+=now-prof_start;}
#endif
}
