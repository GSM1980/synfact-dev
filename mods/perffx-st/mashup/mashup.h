/* SPDX-License-Identifier: GPL-2.0-or-later
 * MASHUP on Performance FX's page 2.
 *
 * Ported from MASHUP 0.6.1 for the Digitakt mk1 by Robbie
 * (https://github.com/ClaidArremer/digitakt-mashup, GPL-2.0-or-later):
 * its repeats, scrambles, half time, pitch steps, rolls and spin-backs, and
 * its knobs, played from Beat Repeat's history ring. See README.md.
 */
#ifndef PERFFX_MASHUP_H
#define PERFFX_MASHUP_H
#include "../beat-repeat/engine.h"

#define MU_KEYS 16u             /* page 2's trig keys */
#define MU_KNOBS 6u             /* A..F: FILTER CRUSH STEP GATE REV MIX (MASHUP's BEND is not here) */
#define MU_XF 64                /* crossfade and edge frames, as MASHUP */
#define MU_ARROWS 4u            /* the knob sets: UP, DOWN, LEFT, RIGHT */

/* What the UI publishes: MASHUP's two key masks and its two lengths.
 * fx: trig 1..8 (SCRAMBLE .. BACKSPIN). held: lengths 0..5 (1/2 bar, 1/4,
 * 1/8, 1/16, 1/32, 1/8 triplet; trigs 10, 11, 12, 14, 15, 13), bit 6 REV
 * (trig 9), bit 7 HALF (trig 16). */
#define MU_PACK(fx,held,len,len2) ((br_u32)(fx)|(br_u32)(held)<<8| \
    (br_u32)((len)+1)<<16|(br_u32)((len2)+1)<<20)

struct mu_voice {
    br_s32 type;
    br_u32 s;                   /* LOOP: the slice's first ring frame */
    br_s32 l,l2,plen,o,pass;    /* its lengths (l2 alternates), this pass's, the place, passes */
    br_s32 rev,half,prev;       /* backwards, half speed; this pass backwards (REV CHANCE) */
    br_s32 semis,dsemi,warble;  /* PITCH: semitones now, the step a pass, alternating */
    br_s32 pi,gend,rate;        /* read place in the pass, where GATE closes it, speed (65536 = 1) */
    br_u32 pf;                  /* the read place's fraction (16 bits) */
    br_u32 pos,frac;            /* TAPE and RUN: the ring frame and its fraction */
    br_s32 speed,decel,gfade,gone,keep;
    br_s32 seam,from_l,from_r;  /* a plain repeat's seam: frames left, and where it blends from */
};

/* The first nine words are read by Beat Repeat's per-block entries
 * (beat-repeat/hot.s, br_hot_*) to tell an idle block in a few loads:
 * keep their offsets (mashup.c checks them). */
struct mu_engine {
    volatile br_u32 keys,knobs0,knobs1;    /* UI -> IRQ, under br_irq_lock; knobs1's top byte counts resets */
    br_u32 applied;             /* the configuration playing, 0 live */
    br_s32 xf,w;                /* frames left of the crossfade; the effect's share 0..MU_XF */
    br_u32 gap;                 /* a block went unrecorded: the next one is blended in */
    br_s32 junction_left;       /* frames of that blend still to go */
    br_u32 recorded;            /* frames recorded since start, up to the ring: Beat Repeat
                                   restarts its own count (ring->valid) after every gap */
    struct mu_voice cur,old;
    br_s32 l16,t,ph,n16,left,g16,gnext;
    br_u32 rand;
    br_s32 b_bend,b_gate,b_rev,b_step,b_filt,b_fa,b_bits,b_hold,b_mix,b_mixg;
    br_s32 f_l,f_r,h_l,h_r,h_n;
    br_s32 edge,e_l,e_r,last_l,last_r;  /* a blend from the last frame, when a crossfade is cut short */
    br_u32 k_gen;               /* the knob reset seen last */
    br_s32 o_n,o_l,o_r,out_l,out_r;     /* after a reset: the output blends from the last frame out */
    br_u32 k_seen0,k_seen1;     /* the knob words knobs_block last applied (0: none yet) */
    br_u32 w_keys,w_n16,w_val,w_ok;     /* want()'s last answer, for those keys at that 16th count */
    br_u32 sready;              /* set after each full block: what only the IRQ changes lets a steady block run */
};

/* UI task (main.c): page 2's keys, FUNC's latch and the knobs. When no key
 * is left, the knobs return to neutral for the next effect. */
void mu_init(void);
int mu_press(br_u32 key);       /* 1 when the press unlatched the key */
void mu_release(br_u32 key);
br_u32 mu_latch(void);          /* FUNC: the held keys latch; returns how many */
void mu_clear(void);            /* NO, or the mode closing: no keys, no latches */
br_u32 mu_on(void);             /* bit k: page-2 key k is on (held or latched) */
br_u32 mu_latched(void);
br_u32 mu_physical(void);
int mu_turn(br_u32 knob,br_s32 delta);   /* knob 0..5, only while a key it acts on is on, or a set is shown; 1 when it changed */
int mu_knob_used(br_u32 knob);  /* 1 when the knob acts on what plays (STEP: only with PITCH that plays), or a set is shown */
/* The arrows' knob sets (a: 0 UP, 1 DOWN, 2 LEFT, 3 RIGHT). With no effect
 * on, a held arrow shows its set and A-F edit it; held with an effect, or
 * pressed during one, the effect plays with that set until it ends, and the
 * knobs turned then are kept in the set. */
void mu_arrow(br_u32 a,int down);
/* The playing Kit's four sets, MU_ARROWS x MU_KNOBS values in the knobs'
 * order (kitsets.c; the host tests give their own), and a set changed. */
signed char *mu_kit_sets(void);
void mu_kit_touch(const signed char *set);
br_s32 mu_set(void);            /* the set playing (effect on) or shown (none on), -1 none */
br_u32 mu_arrows(void);         /* bit a: arrow a is held */
extern const br_s32 mu_knob_lo[MU_KNOBS],mu_knob_hi[MU_KNOBS];   /* each knob's range */
extern const br_s32 mu_knob_def[MU_KNOBS];                       /* and its neutral value */
/* Knob k's encoder and place on the knob page, 0..5 = A..F: STEP (k 2) is
 * on D and GATE (k 3) on C, so that a hidden STEP leaves no gap in the row.
 * Its own inverse. The knobs' order everywhere else (engine, Kit record)
 * is k's. */
#define MU_KNOB_SLOT(k) ((k)==2u?3u:(k)==3u?2u:(k))
br_s32 mu_knob_value(br_u32 knob);
const char *mu_shown(void);     /* the effect that plays, 0 when no key is on */
const char *mu_modifiers(void); /* what modifies it, after mu_shown(): "" or "1/16 REV" */
/* ui.c: the knob page, over the whole screen. last = the knob turned last + 1
 * (framed), page = Perf FX's page 0..1, latched = keys latched on every page. */
void mu_ui_draw(void *bitmap,br_u32 last,br_u32 page,br_u32 latched);     /* what the keys play, for the bar; 0 when nothing */

/* MAIN IRQ (beat-repeat/module.c). ring: Beat Repeat's history. native: pcm
 * holds the native mix (else the block is replaced and pcm is output only).
 * phase: br_grid_phase() or BR_GRID_FREE when stopped. */
int mu_engaged(void);
int mu_can_replace(void);
/* One block; returns 1 when it recorded pcm in the ring. */
int mu_block(struct br_engine *ring,br_s32 *pcm,int native,br_u32 phase,br_u32 tempo);
/* Beat Repeat's own blocks: one not recorded (a replacement block), and one
 * recorded (call after its capture). */
void mu_unrecorded(void);
void mu_recorded(struct br_engine *ring);
br_u32 mu_history(void);        /* frames recorded since the ring started over, up to the ring */
void mu_forget(void);           /* IRQ excluded: the ring starts over, nothing recorded */

/* For tests: the engine and the UI's configuration. */
struct mu_engine *mu_engine(void);
#endif
