/* SPDX-License-Identifier: GPL-2.0-or-later
 * MASHUP's arrow sets, saved with each pattern's Kit (pattern k plays Kit k).
 * The record and its place are in kitsets.h.
 *
 * As Playhead's modes (mods/playhead-st/persist.c), the Kit codec and its
 * lifecycle reach this file as the Sound metadata notifications that LFO3's
 * object/codec adapter publishes on the core's native bus
 * (<syntakt/sound-meta.h>); no firmware site is hooked here. Without LFO3 in
 * the bank nothing arrives and the sets last until a restart.
 *
 *   KIT_ENCODE (slot, kit, container)  a known slot gets the Kit's sets
 *   KIT_DECODE (kit, slot, container)  the Kit gets the slot's (none: neutral)
 *   COPY / RELOCATE (dst, src, 1618h)  a Kit copied: its sets go with it
 *   NEW (kit, 0, 1618h)                a Kit initialised: neutral
 *   FREE (base, 0, bytes)              forget Kits that were there
 *   PROJECT_NEW (container)            clear the records of its 128 slots
 *
 * A known slot is one by construction, as Playhead's: the two project
 * containers, the event's own container (+2e0200h + k * 1600h, k < 128),
 * the native save and reload buffers, and what host API 20's kit_slot
 * recognizes; a SysEx export buffer of 14d2h bytes is never written past the
 * native record. Kits outside the live array (undo, clipboard, decode
 * buffers) keep their sets in a small table keyed by address and checked
 * against a hash of the Kit's bytes, so a stale entry is never used.
 *
 * Playhead and this file keep a per-Kit record the same way; that part could
 * become a core service.
 */
#include <syntakt/native.h>
#include <syntakt/sound-meta.h>
#include <syntakt/kit.h>
#include "kitsets.h"

typedef unsigned int u32;
typedef unsigned char u8;
typedef signed char s8;
#define DATA __attribute__((section(".data")))
#define KIT_SLOT 0x1600u
#define KIT_SLOTS 0x2e0200u
#define SIDE 16u
#define SALT 0x50464b31u                    /* 'PFK1' */

static s8 live[PFK_KITS + 1][PFK_VALUES] DATA;   /* [128]: no live Kit plays */
static struct {u32 address, hash; s8 v[PFK_VALUES];} side[SIDE] DATA;
static u32 side_next DATA;
static u32 dirty[PFK_KITS / 32] DATA;
static u32 mutex[4] DATA;                    /* the native recursive task mutex, as Playhead's */
static const struct st_persistence_api *persistence DATA;
#ifndef PFK_HOST_TEST
static void enter(void) {((void (*)(void *))0x40001980u)(mutex);}
static void leave(void) {((void (*)(void *))0x40001aa2u)(mutex);}
#else                                        /* tests/test_st_perffx_kitsets.c */
static void enter(void) {mutex[0]++;}
static void leave(void) {mutex[1]++;}
#endif

static u32 fnv(u32 h, const volatile u8 *p, u32 n) {while (n--) h = (h ^ *p++) * 0x1000193u; return h;}
static u32 kit_hash(u32 kit) {return fnv(0x811c9dc5u, (const volatile u8 *)kit, ST_KIT_BYTES);}
static u32 kit_index(u32 kit)
{
    u32 off = kit - ST_KIT_BASE;
    return kit >= ST_KIT_BASE && off < PFK_KITS * ST_KIT_BYTES && !(off % ST_KIT_BYTES) ? off / ST_KIT_BYTES : PFK_KITS;
}
static void neutral(s8 *v) {u32 i; for (i = 0; i < PFK_VALUES; i++) v[i] = (s8)mu_knob_def[i % MU_KNOBS];}
static int is_neutral(const s8 *v)
{u32 i; for (i = 0; i < PFK_VALUES; i++) if (v[i] != mu_knob_def[i % MU_KNOBS]) return 0; return 1;}
static void copy(s8 *d, const s8 *s) {u32 i; for (i = 0; i < PFK_VALUES; i++) d[i] = s[i];}

/* ---- the record ----------------------------------------------------------------------------- */
void pfk_pack(u8 *r, const s8 *v)
{
    u32 i, j, c, h;
    for (i = 0; i < PFK_RECORD_BYTES; i++) r[i] = 0;
    if (is_neutral(v)) return;               /* no record: neutral */
    for (i = 0; i < PFK_VALUES; i++) {       /* r = r * radix + digit */
        u32 k = i % MU_KNOBS, radix = (u32)(mu_knob_hi[k] - mu_knob_lo[k] + 1);
        c = (u32)(v[i] - mu_knob_lo[k]);
        for (j = PFK_NUMBER_BYTES; j-- > 0;) {c += r[j] * radix; r[j] = (u8)c; c >>= 8;}
    }
    h = fnv(0x811c9dc5u ^ SALT, r, PFK_NUMBER_BYTES);
    r[19] = (u8)(h >> 16); r[20] = (u8)(h >> 8); r[21] = (u8)h;
}
int pfk_unpack(const u8 *r, s8 *v)
{
    u8 n[PFK_NUMBER_BYTES];
    u32 i, j, h = fnv(0x811c9dc5u ^ SALT, r, PFK_NUMBER_BYTES);
    s8 out[PFK_VALUES];
    neutral(v);
    if (r[19] != (u8)(h >> 16) || r[20] != (u8)(h >> 8) || r[21] != (u8)h) return 0;
    for (i = 0; i < PFK_NUMBER_BYTES; i++) n[i] = r[i];
    for (i = PFK_VALUES; i-- > 0;) {         /* the last value is the lowest digit */
        u32 k = i % MU_KNOBS, radix = (u32)(mu_knob_hi[k] - mu_knob_lo[k] + 1), rem = 0;
        for (j = 0; j < PFK_NUMBER_BYTES; j++) {u32 cur = rem << 8 | n[j]; n[j] = (u8)(cur / radix); rem = cur % radix;}
        out[i] = (s8)((int)rem + mu_knob_lo[k]);
    }
    for (i = 0; i < PFK_NUMBER_BYTES; i++) if (n[i]) return 0;   /* more than 24 values' worth */
    copy(v, out);
    return 1;
}
static void slot_read(u32 slot, u8 *r)
{
    const volatile u8 *a = (const volatile u8 *)(slot + PFK_RECORD_A), *b = (const volatile u8 *)(slot + PFK_RECORD_B);
    u32 i;
    for (i = 0; i < PFK_RECORD_A_BYTES; i++) r[i] = a[i];
    for (; i < PFK_RECORD_BYTES; i++) r[i] = b[i - PFK_RECORD_A_BYTES];
}
static void slot_write(u32 slot, const u8 *r)
{
    volatile u8 *a = (volatile u8 *)(slot + PFK_RECORD_A), *b = (volatile u8 *)(slot + PFK_RECORD_B);
    u32 i;
    for (i = 0; i < PFK_RECORD_A_BYTES; i++) a[i] = r[i];
    for (; i < PFK_RECORD_BYTES; i++) b[i - PFK_RECORD_A_BYTES] = r[i];
}

/* ---- the Kits ------------------------------------------------------------------------------- */
static u32 in_container(u32 a, u32 base)
{
    u32 off = a - (base + KIT_SLOTS);
    return base && a >= base + KIT_SLOTS && off < PFK_KITS * KIT_SLOT && off % KIT_SLOT == 0;
}
static u32 known_slot(u32 a, u32 container)
{
    return a && ((persistence && persistence->kit_slot(a) == KIT_SLOT) || a == ST_SOUND_KIT_SAVE_BUFFER ||
                 a == ST_SOUND_KIT_RELOAD_BUFFER || in_container(a, 0x43c0dfc0u) || in_container(a, 0x43ff45d0u) ||
                 in_container(a, container));
}
/* A Kit's sets: the live table, the side table, or neutral. */
static void sets_of(u32 kit, s8 *out)
{
    u32 k = kit_index(kit), i;
    neutral(out);
    if (k < PFK_KITS) {copy(out, live[k]); return;}
    for (i = 0; i < SIDE; i++) if (side[i].address == kit) {
        if (side[i].hash == kit_hash(kit)) copy(out, side[i].v);
        else side[i].address = 0;
        return;
    }
}
static void forget(u32 begin, u32 bytes)
{u32 i; for (i = 0; i < SIDE; i++) if (side[i].address - begin < bytes) side[i].address = 0;}
static void store(u32 kit, const s8 *v)
{
    u32 k = kit_index(kit), i;
    if (k < PFK_KITS) {copy(live[k], v); return;}
    forget(kit, 1);
    if (!kit || is_neutral(v)) return;       /* no entry: neutral */
    i = side_next++ % SIDE;
    side[i].address = kit; side[i].hash = kit_hash(kit); copy(side[i].v, v);
}
static void meta(const u32 *a)
{
    s8 v[PFK_VALUES];
    u8 r[PFK_RECORD_BYTES];
    u32 k, i;
    switch (a[0]) {
    case ST_SOUND_KIT_ENCODE:
        if (known_slot(a[1], a[3])) {sets_of(a[2], v); pfk_pack(r, v); slot_write(a[1], r);}
        break;
    case ST_SOUND_KIT_DECODE:
        if (known_slot(a[2], a[3])) {slot_read(a[2], r); pfk_unpack(r, v);}
        else neutral(v);
        store(a[1], v);
        break;
    case ST_SOUND_COPY: if (a[3] == ST_KIT_BYTES) {sets_of(a[2], v); store(a[1], v);} break;
    case ST_SOUND_RELOCATE: if (a[3] == ST_KIT_BYTES) {sets_of(a[2], v); forget(a[2], 1); store(a[1], v);} break;
    case ST_SOUND_NEW: if (a[3] == ST_KIT_BYTES) {neutral(v); store(a[1], v);} break;
    case ST_SOUND_FREE: forget(a[1], a[3]); break;
    case ST_SOUND_PROJECT_NEW:
        if (a[1]) for (k = 0; k < PFK_KITS; k++) {
            for (i = 0; i < PFK_RECORD_BYTES; i++) r[i] = 0;
            slot_write(a[1] + KIT_SLOTS + k * KIT_SLOT, r);
        }
        break;
    }
}
void pfk_meta(const u32 *args)
{
    if (!args) return;
    enter(); meta(args); leave();
}

/* ---- MASHUP's side -------------------------------------------------------------------------- */
signed char *mu_kit_sets(void)
{
    return live[kit_index(*(const volatile u32 *)ST_KIT_PLAYING)];
}
void mu_kit_touch(const signed char *set)
{
    u32 k = (u32)(set - &live[0][0]) / PFK_VALUES;
    if (set >= &live[0][0] && k < PFK_KITS) dirty[k >> 5] |= 1u << (k & 31);
}
void pfk_commit(void)
{
    u32 k;
    for (k = 0; k < PFK_KITS; k++) if (dirty[k >> 5] >> (k & 31) & 1u) {
        dirty[k >> 5] &= ~(1u << (k & 31));
        if (persistence) persistence->kit_changed(k);   /* re-encodes its mirrors: KIT_ENCODE above */
    }
}
void pfk_init(const struct st_machine_host_api *host)
{
    u32 k;
    persistence = host && host->version >= 20 ? host->persistence : 0;
    for (k = 0; k <= PFK_KITS; k++) neutral(live[k]);
    for (k = 0; k < SIDE; k++) side[k].address = 0;
    for (k = 0; k < PFK_KITS / 32; k++) dirty[k] = 0;
    side_next = 0;
}
