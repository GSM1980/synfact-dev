/* SPDX-License-Identifier: GPL-3.0-only
 * AUDIO CPU: eight independent DDR voices, 48 kHz / 32 frames, no UI work.
 * Native update prepares declick/gains, then our oscillator replaces the PCM.
 * The stock render filter (TwinShot anti-imaging) is deliberately omitted:
 * this is a 48 kHz synth, not a resampled PCM reader. FLTR/AMP/FX follow in OS.
 */
#include <syntakt/audio-hot.h>
#include <syntakt/machines.h>
#include "types.h"

/* Test substitutes only the firmware boundaries, never the engine. */
#ifndef DM_STOCK_BOUNDARIES
#define DM_TRACK_BASE ((uintptr_t)0x80000000u)
#define DM_EXTENDED st_machine_extended
#define DM_NATIVE_UPDATE(p,v,n) ((void (*)(unsigned,void *,const void *))0x400097dcu)(p,v,n)
#define DM_DECLICK(v) ((void (*)(void *))0x40003d42u)(v)
#define DM_GAIN(a,v) ((void (*)(void *,void *))0x400045a0u)(a,v)
#define DM_MIX(a,b,o,l,v) ((void (*)(void *,void *,void *,void *,void *))0x400049f4u)(a,b,o,l,v)
#define DM_FAST_GAIN 1
#endif
#define DM_SIGNATURE 0x444d0101u
/* Every loaded track renders every block (0.9.0): no TYPE is held back to
 * one track, and a voice keeps running through silence and after STOP, so
 * the AUDIO load does not depend on what has played. */
struct dm_track {
    struct mono_voice engine;
    struct dm_m2k_voice m2k;
    struct dm_ens_voice ens;
    unsigned loaded,pending,increment;
    int32_t pitch;
    uint16_t m2p[MONO_PARAMS];
    uint8_t p[MONO_PARAMS];
};
static struct dm_track dm_tracks[8];
/* upstream mono_init (mono.c, pinned) clears the voice byte by byte; the same
 * result by words, then its rng seed: a TYPE change on eight tracks at once
 * cleared every engine's state in one block */
static void dm_mono_clear(struct mono_voice *v)
{
    uint32_t *w=(uint32_t *)v;unsigned char *b=(unsigned char *)v;unsigned i;
    for(i=0;i<sizeof(*v)/4;i++)w[i]=0;
    for(i=sizeof(*v)&~3u;i<sizeof(*v);i++)b[i]=0;
    v->rng=0x6d2b79f5u;
}
static int dm_track_of(const void *voice)
{
    uintptr_t offset=(uintptr_t)voice-DM_TRACK_BASE;
    return offset<8u*0x708u && offset%0x708u==0 ? (int)(offset/0x708u) : -1;
}
ST_AUDIO_HOT(40,dm_previous_pitch)
static __attribute__((noinline)) int32_t dm_previous_pitch(const struct dm_track *s,unsigned track)
{
    unsigned prev=track?track-1:7;
    const unsigned *voice=(const unsigned *)(DM_TRACK_BASE+prev*0x708u);
    if(voice[0x6f8/4]==DM_SIGNATURE && dm_tracks[prev].loaded)return dm_tracks[prev].pitch;
    /* No public pitch service for other backends: use SID's MFRQ until the
     * preceding track runs SY MONOMACHINE. Never reuse a stale backend note. */
    return 48*64+((s->m2p[6]*24)>>8);
}
/* DPRO-WAVE's PRCH: the preceding SY MnM track's pitch, or -1 (none) */
ST_AUDIO_HOT(20,dm_previous_mnm)
static __attribute__((noinline)) int32_t dm_previous_mnm(unsigned track)
{
    unsigned prev=track?track-1:7;
    const unsigned *voice=(const unsigned *)(DM_TRACK_BASE+prev*0x708u);
    return voice[0x6f8/4]==DM_SIGNATURE && dm_tracks[prev].loaded?dm_tracks[prev].pitch:-1;
}

ST_AUDIO_HOT(40,dm_update)
void dm_update(unsigned pitch,void *voice,const unsigned short *params)
{
    static const unsigned char slots[8]={0x12,0x13,0x14,0x15,0x16,0x17,0x1a,0x19};
    unsigned *v=voice,i,trig;
    unsigned short native[71] __attribute__((aligned(4)));
    const unsigned short *ext;
    struct dm_track *s;
    int t=dm_track_of(voice),note,tune;
    if(t<0)return;
    s=dm_tracks+t;trig=v[0x38/4]!=0;
    if(v[0x6f8/4]!=DM_SIGNATURE || !s->loaded) {
        dm_mono_clear(&s->engine);dm_m2k_init(&s->m2k);s->loaded=0;s->pending=DM_DEFAULT_TYPE;
    }
    ext=DM_EXTENDED(params);
    if(ext)s->pending=dm_clamp_type(ext[0]);
    /* TYPE is note-latched: no phase restarts in the middle of a held note. */
    if(!s->loaded || (trig && s->loaded!=s->pending+1u)) {
        dm_mono_clear(&s->engine);dm_m2k_init(&s->m2k);s->loaded=s->pending+1u;
        if(s->loaded==DM_ENS+1u)dm_ens_init_mono(&s->ens);
    }
    for(i=0;i<MONO_PARAMS;i++) {
        unsigned k=params[slots[i+1]]>>8;
        s->p[i]=(uint8_t)(k>127?127:k);
        s->m2p[i]=params[slots[i+1]]>0x7f00?0x7f00:params[slots[i+1]];
    }
    /* ENS's chorus is off (0.9.0): CHRL and CHRW read as 0. */
    if(s->loaded==DM_ENS+1u){s->p[5]=s->p[6]=0;s->m2p[5]=s->m2p[6]=0;}
    tune=(int)params[slots[0]]-0x4000; /* signed Q8 semitones */
    if(tune < -0x4000)tune=-0x4000;
    if(tune > 0x3f00)tune=0x3f00;
    note=((int32_t)pitch>>9)+(tune>>1); /* Q16 -> 1/128 semitone */
    /* only the Digi Mono engines (SIN..CHORDS but ENS) read the increment */
    if(s->loaded-1u<DM_SID && s->loaded-1u!=DM_ENS)s->increment=mono_pitch_inc(note);
    s->pitch=note>>1; /* MONO2K: 1/64 semitone, common TUNE already applied. */
    if(trig) {
        if(s->loaded-1u==DM_ENS)dm_ens_trig(&s->ens);
        else if(s->loaded-1u>=DM_SID)dm_m2k_trig(&s->m2k,s->loaded-1u,s->m2p);
        else mono_trig(&s->engine,dm_engine_type[s->loaded-1u]);
    }
    /* No Digitakt overload shedding (eco stays zero) and no sleep: the voice
     * renders every block, before its first trig and after AMP has ended. */
    /* 142 bytes as 35 longs and a word: params is the mirror's even row */
    for(i=0;i<35;i++)((uint32_t *)native)[i]=((const uint32_t *)params)[i];
    native[70]=params[70];
    /* params is the track's native parameter row (+1Ch); its word 1a, where
     * control 6 is stored, is row word 28: the native drive's dry/wet mix,
     * which the track's chain reads after the render. Control 6 is read
     * above; the row word is kept at 0 (dry) every block, as SP GRAIN and the
     * SP samplers do, so that the voice never goes through the native
     * clipper (docs/MACHINE-REFERENCE.md, control 6). The stock IRQ copies
     * it from MAIN's frame again at the next block's start. */
    ((unsigned short *)params)[0x1a]=0;
    native[0x12]=native[0x13]=native[0x14]=0x4000;
    native[0x15]=0;native[0x16]=native[0x17]=0x4000;
    native[0x18]=0;native[0x19]=0x7f00;
    DM_NATIVE_UPDATE(60u<<16,voice,native);
    v[2]=0x3fffffffu;v[3]=0;
    if(trig){v[6]=0x3fffffffu;v[7]=0;}
    v[0x6d4/4]=0;v[0x6d8/4]=0;v[0x6e8/4]=0;
    /* Stock reset invalidates this word; not passed to the PCM render filter. */
    v[0x6f8/4]=DM_SIGNATURE;
}

#if defined(DM_FAST_GAIN)
/* 0.9.0: the two native gain steps (0x400045a0, then 0x400049f4 with A only:
 * B, TwinShot's second reader, is always silent here) in one pass over our
 * 16-bit PCM, as md-st's md_voice_gain and samplers-st's mono gain do: the
 * same ramps, saturation, products and final voice state, under the
 * caller's MACSR. The declick stage runs first and leaves ACC0 clear. */
ST_AUDIO_HOT(20,dm_gain)
static __attribute__((noinline)) void dm_gain(const int16_t *pcm,int32_t *out,uint32_t *v)
{
    if(v[0x34/4])v[0x3d0/4]=0;
    else if(v[0x38/4] && v[0x3e8/4]==0x80000000u)v[0x3d4/4]=v[0x3d0/4];
    const int32_t target=(int32_t)v[0x3d0/4];
    int32_t gain=(int32_t)v[0x3d4/4],delta=target;
    __asm__("sub.l %[start],%[delta]\n\tsats.l %[delta]":[delta]"+d"(delta):[start]"d"(gain):"cc");
    const int32_t step=delta>>5;
    const uint32_t stop=v[2];
    int32_t ramp=(int32_t)v[6];
    const int32_t slope=(int32_t)(stop-(uint32_t)ramp)>>5;
    const int16_t *end=pcm+32;
    int32_t word;
    uint32_t mac_mode=0;
    if(!step && !slope && gain==(-2147483647-1))
        __asm__ volatile("move.l %%macsr,%0":"=d"(mac_mode));
    if((mac_mode&0x70u)==0x20u){
        /* MSAC at negative full scale gives its input exactly: one product */
        __asm__ volatile(
            "1: move.w (%[pcm])+,%[word]\n\tswap %[word]\n\tclr.w %[word]\n\t"
            "mac.l %[ramp],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
            "move.l %[word],(%[out])+\n\tcmpa.l %[end],%[pcm]\n\tbne.s 1b"
            :[pcm]"+&a"(pcm),[out]"+&a"(out),[word]"=&d"(word)
            :[end]"a"(end),[ramp]"r"(ramp):"cc","memory");
    }else{
        __asm__ volatile(
            "1: move.w (%[pcm])+,%[word]\n\tswap %[word]\n\tclr.w %[word]\n\t"
            "msac.l %[gain],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
            "add.l %[step],%[gain]\n\tsats.l %[gain]\n\t"
            "mac.l %[ramp],%[word],%%acc0\n\tmovclr.l %%acc0,%[word]\n\t"
            "move.l %[word],(%[out])+\n\t"
            "add.l %[slope],%[ramp]\n\tcmpa.l %[end],%[pcm]\n\tbne.s 1b"
            :[pcm]"+&a"(pcm),[out]"+&a"(out),[gain]"+&d"(gain),[ramp]"+&d"(ramp),[word]"=&d"(word)
            :[end]"a"(end),[step]"d"(step),[slope]"d"(slope):"cc","memory");
    }
    v[0x3d4/4]=(uint32_t)target;
    v[6]=stop;
    v[7]=v[3];
}
#endif
void dm_render(void *out,void *voice)
{
    int16_t pcm[32];
#if !defined(DM_FAST_GAIN)
    int32_t a[32],b[32];int locals[2]={0,1};
#endif
    int t=dm_track_of(voice);unsigned i;
    struct dm_track *s;
    if(t<0) {for(i=0;i<32;i++)((int32_t *)out)[i]=0;return;}
    s=dm_tracks+t;
    unsigned type=s->loaded-1u;
    /* 0.9.0: SY MnM is mono. ENS's chorus is hidden and off (CHRL/CHRW read
     * as 0, its output with CHRL 0), as DENS's: the bank's Chorus FX serves
     * both, without the shared stereo service's second pass. */
    if(s->loaded) {
        if(type==DM_ENS)dm_ens_mono(&s->ens,s->m2p,s->pitch,pcm);
        else if(DM_IS_DPRO(type)){
            dm_m2k_render(&s->m2k,type,s->m2p,s->pitch,dm_previous_mnm((unsigned)t),pcm);
        }else if(type>=DM_SID)dm_m2k_render(&s->m2k,type,s->m2p,s->pitch,
                                           dm_previous_pitch(s,(unsigned)t),pcm);
        else mono_render(&s->engine,dm_engine_type[type],s->p,s->increment,pcm,32);
    }else for(i=0;i<32;i++)pcm[i]=0;
    DM_DECLICK(voice);
#if defined(DM_FAST_GAIN)
    dm_gain(pcm,out,voice);
#else
    for(i=0;i<32;i++){a[i]=pcm[i]*65536;b[i]=0;}
    DM_GAIN(a,voice);
    DM_MIX(a,b,out,locals,voice);
#endif
}
