/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SYNFACT_BEAT_REPEAT_ENGINE_H
#define SYNFACT_BEAT_REPEAT_ENGINE_H
typedef unsigned int br_u32;
typedef int br_s32;
#ifndef BR_CAPACITY
#define BR_CAPACITY 131072u
#endif
#define BR_BLOCK 32u
#define BR_FADE 32u
#define BR_MODE_MASK 7u
#define BR_RETRIGGER 8u
#define BR_EPOCH_MASK (~15u)
#define BR_KNOBS(a,b,c,d) ((a)|((b)<<8)|((c)<<16)|((d)<<24))
#define BR_DEFAULT_KNOBS (~0u)
enum br_effect {BR_SCATTER=1,BR_BRAKE,BR_CRUSH_GATE,BR_SPINBACK};
static inline br_u32 br_knob(br_u32 settings,br_u32 index)
{return (settings>>(8u*index))&255u;}
typedef char br_capacity_is_power_of_two[
    BR_CAPACITY>=BR_BLOCK && !(BR_CAPACITY&(BR_CAPACITY-1u))?1:-1];
/* PCM is interleaved stereo signed 32-bit. Only process owns these cursors.
 * Task publishes quarter, settings and command under a short IRQ exclusion.
 * Command: bits 0..2 = off or br_effect, bit 3 = retrigger, high bits = gesture.
 * No shared cursor, IO, allocation, floating point or EMAC use in process. */
struct br_engine {
    br_s32 *history,*take;
    volatile br_u32 quarter,command;
    br_u32 applied,epoch,write,valid,base,maximum,copied,length,position,active;
    br_s32 last[2],from[2];
    br_u32 fade;
    br_u32 slice_width,phase;
    br_s32 speed,speed_change;
    volatile br_u32 settings;
    br_u32 applied_settings,slices,reverse,crush_mask,hold_mask;
    br_u32 order,flip,duty,tail_shift;
    br_s32 speed_start;
};
br_u32 br_default_settings(br_u32 effect);
void br_engine_init(struct br_engine *,br_s32 *,br_s32 *);
void br_engine_process(struct br_engine *,br_s32 *);
void br_engine_work(struct br_engine *,br_s32 *);
/* The selected gesture is already active. out contains no native audio.
 * Keep the history and saved prefix frozen while rendering this block. */
void br_engine_replay(struct br_engine *,br_s32 *);
void br_copy_block(br_s32 *destination,const br_s32 *source);
void br_copy_frames(br_s32 *destination,const br_s32 *source,br_u32 frames);
/* Release ownership survives TRACK-up, NO and view changes. */
struct br_control {
    br_u32 command,quarter,swallowed,settings[4];
    br_s32 remainder[4];
};
void br_control_init(struct br_control *);
br_u32 br_control_limit(br_u32 mode,br_u32 knob);
int br_control_turn(struct br_control *,br_u32 knob,br_s32 delta);
int br_control_key(struct br_control *,br_u32 key,br_u32 flags,
                   br_u32 eligible,br_u32 track_held,br_u32 bpm120);
void br_ui_draw(void *bitmap,br_u32 mode,br_u32 settings);
#endif
