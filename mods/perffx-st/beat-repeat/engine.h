/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SYNFACT_BEAT_REPEAT_ENGINE_H
#define SYNFACT_BEAT_REPEAT_ENGINE_H
typedef unsigned int br_u32;
typedef int br_s32;
#ifndef BR_CAPACITY
#define BR_CAPACITY 1310720u
#endif
#define BR_BLOCK 32u
#define BR_FADE 32u
#define BR_MODE_MASK 31u
#define BR_RETRIGGER 32u
#define BR_EPOCH_STEP 64u
#define BR_EPOCH_MASK (~(BR_EPOCH_STEP-1u))
#define BR_KNOBS(a,b,c,d) ((a)|((b)<<8)|((c)<<16)|((d)<<24))
#define BR_DEFAULT_KNOBS (~0u)
#define BR_GRID_FREE (~0u)
#define BR_GRID_TICK 900000u
#define BR_GRID_QUARTER (24u * BR_GRID_TICK)
#define BR_GRID_BAR (4u * BR_GRID_QUARTER)
/* Divisions in half of a native tick. This includes triplets and 1/64. */
enum br_division {BR_DIV_4=48,BR_DIV_8=24,BR_DIV_8T=16,BR_DIV_16=12,
                  BR_DIV_16T=8,BR_DIV_32=6,BR_DIV_64=3};
enum br_effect {
    BR_SCATTER=1,BR_BRAKE,BR_CRUSH_GATE,BR_SPINBACK,BR_STUTTER,
    BR_DECAY,BR_RAMP_FILL,BR_RAMP_DOWN,BR_SHRINK,BR_INSTANT,BR_SHUFFLE,
    BR_SKIP,BR_REVERSE,BR_REVERSE_IN,BR_TAPE_START,BR_HALF,BR_DOUBLE,
    BR_SCRATCH,BR_FREEZE,BR_SCRUB,BR_TONAL,BR_EFFECT_COUNT
};
static inline br_u32 br_knob(br_u32 settings,br_u32 index)
{return (settings>>(8u*index))&255u;}
/* MAIN advances two BPM×120 units per 32 stereo frames. */
static inline br_u32 br_grid_frames(br_u32 units,br_u32 bpm120)
{return (units<<4)/bpm120;}
typedef char br_capacity_is_block_aligned[
    BR_CAPACITY>=BR_BLOCK && !(BR_CAPACITY&(BR_BLOCK-1u))?1:-1];
/* PCM is interleaved stereo signed 32-bit. Only process owns these cursors.
 * Task publishes quarter, settings, division and command under IRQ exclusion.
 * Command: bits 0..4 = off or br_effect, bit 5 = retrigger, high bits = gesture.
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
    br_u32 grid_phase,grid_tempo,frozen_phase,frozen_tempo,loop_start;
    volatile br_u32 division;
    br_u32 applied_division;
    br_u32 play_span,cycles,seed;
};
static inline int br_engine_pending(const struct br_engine *s,br_u32 command,
                                     br_u32 settings,br_u32 division)
{
    return command!=s->applied || settings!=s->applied_settings || division!=s->applied_division;
}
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
    br_u32 command,quarter;
};
void br_control_init(struct br_control *);
br_u32 br_quarter_frames(br_u32 bpm120);
br_u32 br_grid_phase(br_u32 now,br_u32 deadline,br_u32 step,br_u32 tick,
                     br_u32 ticks_per_step,br_u32 bpm120);
#endif
