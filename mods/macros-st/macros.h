/* SPDX-License-Identifier: GPL-2.0-or-later
 * macros-st: Performance Macros. Shared declarations (main.c, ui.c, persist.c).
 */
#ifndef MACROS_H
#define MACROS_H
#include <syntakt/modules.h>
#include <syntakt/host.h>
#include <syntakt/persist.h>
typedef unsigned int u32;typedef unsigned short u16;typedef unsigned char u8;
typedef signed char s8;typedef int s32;

#define MACROS_COUNT 8u                 /* one per encoder, A..H */
#define MACROS_DESTS 4u                 /* destinations per macro */
#define MACROS_KITS 128u                /* pattern k plays Kit k */
#define MACROS_TRACKS 12u               /* audio tracks 0..11; the FX track is not a target yet */
#define MACROS_NONE 0xffu               /* no track */
#define MACROS_SLOTS 70u                /* native Sound slots 1..70, as LFO DEST */
#define MACROS_DEPTH_MIN (-64)
#define MACROS_DEPTH_MAX 63
#define MACROS_VALUE_MAX 127u

/* One destination: a track's Sound slot (the LFO DEST numbering: slot << 8 is
 * the native DEST value) and a signed depth. */
struct macros_dest {u8 track,slot;s8 depth;u8 reserved;};
/* A pattern's macros: eight positions and their destinations. */
#define MACROS_NAME 8u                  /* characters in a macro's name */
/* A pattern's macros: eight positions (0..127; bipolar macros read them as
 * position - 64), which are bipolar (bit m), their destinations and names
 * (NUL-padded printable ASCII; empty shows "MACRO n"). */
struct macros_set {
    u8 value[MACROS_COUNT];
    u8 bipolar,reserved[3];
    struct macros_dest dest[MACROS_COUNT][MACROS_DESTS];
    char name[MACROS_COUNT][MACROS_NAME];
};
_Static_assert(sizeof(struct macros_set)==204,"macros_set layout");

/* ---- persist.c: the per-pattern table and its record in the Kit slot ---- */
/* The live Kits (41ad6134 + k * 1618h), as kit.h / playhead / COMP. */
#define MACROS_KIT_BASE 0x41ad6134u
#define MACROS_KIT_BYTES 0x1618u
#define MACROS_KIT_PLAYING 0x43bd843cu
/* The record in each encoded Kit slot (1600h bytes; the native codec uses
 * [0, 14d2h)). macros-st takes [14e0h, 1550h). In upstream Synfact that range
 * belongs to LFO3's trailer (the state-st service), so this module must not
 * share a bank with lfo3-st, arp-st, playhead-st or anything that includes
 * state-st. README.md, "Saving". */
#define MACROS_RECORD 0x14e0u
#define MACROS_RECORD_BYTES 0xb4u        /* PMC2: [14e0h, 1594h) */
#define MACROS_MAGIC 0x504d4332u        /* 'PMC2' */
#define MACROS_MAGIC_V1 0x504d4331u     /* 'PMC1' (0.1.x, 112 bytes): still read */
extern struct macros_set macros_live[MACROS_KITS];
void macros_persist_init(const struct st_machine_host_api *host);
u32 macros_kit_index(u32 kit);
u32 macros_active_kit(void);           /* the playing pattern's Kit index, or MACROS_KITS */
void macros_enter(void);               /* the native recursive task mutex */
void macros_leave(void);
void macros_set_default(struct macros_set *s);
void macros_set_copy(struct macros_set *d,const struct macros_set *s);
/* A live Kit's macros changed: re-encode its power-cycle mirrors (deferred). */
void macros_mark_changed(u32 k);
void macros_persist_tick(void);
/* The parameter-provider callback (query 34, Kit lifecycle). */
int macros_query(u32 q,u32 *a,void *out,u32 *value);

/* ---- main.c: targets ---- */
/* The engine ID of a track's slot, or 0 when the slot is not an LFO
 * destination for the track's current machine. */
u32 macros_dest_id(u32 track,u32 slot);
/* Short label of a destination ("FREQ"), or 0. */
const char *macros_dest_label(u32 track,u32 slot);
/* Next valid slot from `slot` in direction dir (+1/-1); 0 is NONE. */
u32 macros_next_slot(u32 track,u32 slot,int dir);

/* ---- ui.c: drawing ---- */
/* The pages, after the Analog Four MKII's PERFORMANCE mode (manual 9.3). */
enum {MACROS_PAGE_PERF,MACROS_PAGE_SETUP,MACROS_PAGE_CONFIG,MACROS_PAGE_RENAME,
      MACROS_PAGE_MOD,MACROS_PAGE_NAME};
struct macros_view {
    u32 open,page,macro,row,kit,dirty;
    u32 back;                           /* MOD returns here: PERF or CONFIG */
    u32 column;                         /* MOD: the column last used, 0..3 */
    u32 track_mode;                     /* MOD: bit c, knob c chooses the track */
    u32 last;                           /* PERF: the macro last turned */
    u32 cursor;                         /* NAME: the character edited */
    char edit[MACROS_NAME];             /* NAME: the name being edited */
};
extern struct macros_view macros_ui;
/* The muted tracks (bit t: 0..11, 12 FX), as the sequencer decides. */
u32 macros_mutes(void);
/* "MACRO 3" or the macro's name; the short form is three characters. */
void macros_name(const struct macros_set *s,u32 m,char *out9);
void macros_short_name(const struct macros_set *s,u32 m,char *out4);
/* leds.c: the trig keys mute tracks (1..12, 13 FX); the trig LEDs show it. */
struct st_machine_host_api;
int macros_leds_open(void *app,const struct st_machine_host_api *host);
void macros_leds_close(void);
u32 macros_leds_shown(void);
void macros_mute_key(void *app,u32 k,u32 func);
void macros_mute_release(void *app);
u32 macros_mute_marks(void);
void macros_render(void);
void macros_blit(void *bitmap);
#endif
