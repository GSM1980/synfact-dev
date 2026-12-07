/* SPDX-License-Identifier: GPL-2.0-or-later
 * native/pi_hh_half_block.c - PI-HH's block: at half rate under MD_PI_HALF and MD_AP_STRUCT
 * (native/pi_metal_half.c: the same stages, in mdkit's order, half the noise pairs), else
 * mdkit's (mdkit/src/pi/hh/mdkit_pi_hh.c). Included by the generated voice in place of block
 * (tools/md_port.py, NATIVE).
 */
#if defined(MD_PI_HALF) && defined(MD_AP_STRUCT)
#define MD_MH_TYPE 72u
#include "pi_metal_half.c"
#undef MD_MH_TYPE
static void block(mdkit_pi_hh*s){
#ifdef MD_PI_METAL_SHORT_DELAY
 uint32_t work[8 + MD_MH_N];
#else
 uint32_t *const work = s->work;
#endif
 uint32_t old=s->storage.voice.ring_amplitude;uint64_t ring=mdkit_mpy(old,s->storage.voice.grab);
 if(mdkit_s56(ring)>((int64_t)84<<24))s->storage.voice.excitation_threshold=mdkit_acc_to_word(mdkit_sub(mdkit_from24(s->storage.voice.hardness),mdkit_from24(0x4ccccd)));
 else if(mdkit_s24(old)>=84){s->storage.voice.gate=0x20000;s->storage.voice.impulse_step=0xccccd;s->storage.voice.excitation_decay=0x75c28f;s->storage.voice.excitation_threshold=s->storage.voice.close_envelope=0xccccd;s->storage.voice.close_decay=0x733333;}
 s->storage.voice.ring_amplitude=mdkit_acc_to_word(ring);old=s->storage.voice.close_envelope;
 s->storage.voice.close_envelope=md_mh_exact_product(old,s->storage.voice.close_decay);
 s->storage.voice.amplitude=mdkit_acc_to_word(mdkit_add(mdkit_from24(s->storage.voice.amplitude),mdkit_from24(old)));
 if(s->storage.voice.gate)s->storage.voice.close_memory=s->storage.voice.amplitude;
 md_mh_excitation(s,work,s->storage.voice.impulse_step,s->storage.voice.excitation_threshold);md_mh_body_filters(s,work);
 uint32_t step=md_mh_exact_product(s->storage.voice.gate?0x733333:s->storage.voice.pitch,0x49);
 md_mh_window(s,work,step,0x19999a,0);md_mh_amplitude(s,work);const uint32_t *coeff = md_mh_coefficients(s);
 int32_t mix[MD_MH_N];md_mh_coupling(s,work,mix,coeff);
 md_mh_output(s,work,0x666666,mix);
}
#else
static void block(mdkit_pi_hh*s){
 uint32_t old=s->storage.voice.ring_amplitude;uint64_t ring=mdkit_mpy(old,s->storage.voice.grab);
 if(mdkit_s56(ring)>((int64_t)84<<24))s->storage.voice.excitation_threshold=mdkit_acc_to_word(mdkit_sub(mdkit_from24(s->storage.voice.hardness),mdkit_from24(0x4ccccd)));
 else if(mdkit_s24(old)>=84){s->storage.voice.gate=0x20000;s->storage.voice.impulse_step=0xccccd;s->storage.voice.excitation_decay=0x75c28f;s->storage.voice.excitation_threshold=s->storage.voice.close_envelope=0xccccd;s->storage.voice.close_decay=0x733333;}
 s->storage.voice.ring_amplitude=mdkit_acc_to_word(ring);old=s->storage.voice.close_envelope;
 s->storage.voice.close_envelope=metal_product(old,s->storage.voice.close_decay);
 s->storage.voice.amplitude=mdkit_acc_to_word(mdkit_add(mdkit_from24(s->storage.voice.amplitude),mdkit_from24(old)));
 if(s->storage.voice.gate)s->storage.voice.close_memory=s->storage.voice.amplitude;
 metal_noise(s,17);metal_excitation(s,s->storage.voice.impulse_step,s->storage.voice.excitation_threshold);metal_body_filters(s);
 uint32_t step=metal_product(s->storage.voice.gate?0x733333:s->storage.voice.pitch,0x49);
 metal_window(s,step,0x19999a,0);metal_amplitude(s);metal_coefficients(s);metal_coupling(s);
 metal_output(s,0x666666);
}
#endif
#undef MD_PM_T
