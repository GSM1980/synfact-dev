/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SP_SAMPLER_H
#define SP_SAMPLER_H
typedef unsigned int sp_u32;typedef int sp_s32;
/* channels: 2 for interleaved L, R (core 1.8); 0 or 1 is mono. frames counts
 * frames (pairs when stereo). */
struct sp_sample {sp_u32 frames;const short *pcm;sp_u32 channels;};
enum {SP_ONE,SP_WERP,SP_REPITCH,SP_SLICE};
struct sp_state {
    struct sp_sample source;
    sp_u32 kind,initialized,slot,active,play,wrapped;
    sp_u32 start,end,loop,frame,fraction,step,br;
    sp_u32 position,segment,phase,running,heard;
    sp_u32 old_start,old_end,old_loop,old_play;
    unsigned short control[8];
    /* samplers 1.6.3: sp_snap's points 1..255 (value + 1; 0 not known yet)
     * for the sample named by snap_pcm, snap_frames, snap_channels */
    sp_u32 snap_pcm,snap_frames,snap_channels;
    sp_u32 snap[255];
};
sp_u32 sp_min(sp_u32,sp_u32);
sp_u32 sp_scale(sp_u32 frames,sp_u32 raw);
sp_u32 sp_point(const struct sp_sample *,sp_u32 point);
sp_u32 sp_snap(struct sp_state *,sp_u32 point);
void sp_window(struct sp_state *,sp_u32 start,sp_u32 end,sp_u32 loop,sp_u32 play,int restart);
void sp_one_window(struct sp_state *,sp_u32 pitch,sp_u32 tempo,int trigger);
void sp_werp_window(struct sp_state *,sp_u32 pitch,sp_u32 tempo,int trigger);
void sp_repitch_window(struct sp_state *,sp_u32 pitch,sp_u32 tempo,int trigger);
void sp_slice_window(struct sp_state *,sp_u32 pitch,sp_u32 tempo,int trigger);
void sp_pcm(struct sp_state *,sp_s32 *out,sp_s32 *right);
void sp_update(sp_u32 kind,sp_u32 pitch,void *voice,const unsigned short *params);
void sp_render(void *out,void *voice);
sp_u32 sp_stereo_wanted(const sp_s32 *l,const sp_s32 *r,const sp_s32 *pcm_l,const sp_s32 *pcm_r,sp_u32 trig,sp_u32 *heard);
/* voice-stereo.c: the native voice tail on L and R (target only) */
void st_voice_filter2(sp_s32 *l,sp_s32 *r,sp_u32 *filter_l,sp_u32 *filter_r);
void st_voice_gains2(sp_s32 *l,sp_s32 *r,sp_s32 *out_l,sp_s32 *out_r,void *voice);
#endif
