/* SPDX-License-Identifier: GPL-2.0-or-later
 * The stock sample voice's render tail, on one channel or two (samplers-st
 * 1.6.7; two since 1.4). Written in the core's shape: any machine that renders
 * through the native voice helpers can use it.
 *
 * A sampler track's render runs, after its PCM: the render filter 400068ea
 * (two one-pole stages, voice + 0x6f8: coefficients, then memory), the gain
 * control 40003d42, the gain ramp 400045a0 and the output ramp 400049f4. Here
 * the filter and both ramps are one loop a channel (voice-tail.s). For a
 * stereo track R takes the same, with L's coefficients and its own filter
 * memory, and the ramps from the values L started from
 * (docs/MACHINE-REFERENCE.md). The output and the voice's state are the
 * natives', word for word, under the caller's MACSR
 * (tests/test_st_stereo_natives_emu.py runs both in analog-emu). The input
 * buffers are left as they were: the natives leave the gained signal in
 * them, which nothing reads.
 *
 * The gain control goes first: it sets the gain target the ramps read, and
 * neither it nor the filter touches a word of the other's. One of its paths
 * has a product, so what the caller left in ACC0 is put back for the filter's
 * first one, as the native order has it.
 */
#include <syntakt/audio-hot.h>
#include "sampler.h"
#include <syntakt/voice-gain.h>
#ifdef __mcoldfire__
void sp_tail_still(const sp_s32 *in,sp_s32 *out,sp_u32 *filter,const struct st_voice_ramps *r);
void sp_tail_ramps(const sp_s32 *in,sp_s32 *out,sp_u32 *filter,const struct st_voice_ramps *r);
/* r, out_r and fr (R's filter: 4 words) null for a mono track. */
ST_AUDIO_HOT(20,st_voice_tail)
void st_voice_tail(const sp_s32 *l,const sp_s32 *r,sp_s32 *out_l,sp_s32 *out_r,sp_u32 *voice,sp_u32 *fr)
{
    struct st_voice_ramps ramps;sp_u32 *fl=voice+0x6f8/4,left;
    void (*tail)(const sp_s32 *,sp_s32 *,sp_u32 *,const struct st_voice_ramps *);
    __asm__ volatile("movclr.l %%acc0,%0":"=d"(left)::"cc");
    ((void (*)(void *))0x40003d42u)(voice);
    __asm__ volatile("move.l %0,%%acc0"::"d"(left));
    tail=st_voice_ramps(voice,&ramps)?sp_tail_still:sp_tail_ramps;
    tail(l,out_l,fl,&ramps);
    if(r){fr[0]=fl[0];fr[1]=fl[1];tail(r,out_r,fr,&ramps);}
}
#endif
