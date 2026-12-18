/* SPDX-License-Identifier: GPL-2.0-or-later
 * USB SRAM lender: stock audio code borrows MAIN SRAM the USB stack is not using.
 *
 * OS 1.42 keeps a buffer pool for its OVERBRIDGE (driver 6) and USB AUDIO/MIDI
 * (driver 5) USB drivers at 0x80008000..0x8000c100. It is zero in the boot
 * image; both drivers clear it when they start, and the USB MIDI driver (2)
 * never touches it (static reading and device maps: examples/usb-sram-probe-st).
 * The USB AUDIO/MIDI driver allocates from five rings that end at 0x800096ff
 * (32 x 64 bytes at 0x80008000, 16 x 64 at 0x80008800 and 0x80008c00,
 * 16 x 56 at 0x80009000 and 0x80009380); only OVERBRIDGE uses the rest.
 * So with the current driver (0x405d44a4) not 5 or 6 the lender copies the
 * stock code the audio interrupt runs every block to the whole window, as
 * the plan usb-sram-plan.h lists it; with driver 5, the smaller plan
 * usb-sram-plan-audio.h to 0x80009700..0x8000c100; with driver 6, nothing.
 * tools/build_st_usb_sram_plan.py chooses both from an emulator profile.
 * SRAM never misses in cache.
 *
 * A piece is copied byte for byte. Its PC-relative transfers that leave it
 * are rewritten in the copy, same length (the plan's fixups): to the copy of
 * another piece, or to a stub (jmp abs.l) beside it. A fixup is applied only
 * where the DDR instruction is still the stock one; where a module replaced
 * it (always with an absolute jump), the copy keeps the module's bytes. Then
 * the stock absolute calls into the pieces that run at audio level (the
 * plan's roots) and this core's own operands (listed in core_usb_refs_*)
 * are pointed at the copy.
 *
 * The stock code itself is never changed: every path not redirected still
 * runs the DDR original, and giving the window back only restores the
 * redirected operands. Code the core rewrites at run time (its native hook
 * sites, through core_event_publish) is mirrored into the copy at once, byte
 * by byte where it changes (a change inside a field the copy rewrote gives
 * the window back instead); any other later difference is found by the copy check (256 bytes a tick),
 * which gives the window back and copies again.
 *
 * The drivers' starts (USB interrupt, level 4) clear the window first; the two
 * clears are hooked (core_usb_reclaim_*): with all interrupts masked the
 * operands are restored before the clear, and a quiet spell follows before
 * the next lend. A change of driver seen by the tick gives the window back
 * too, and the next lend uses the plan of the new driver. Only code that runs inside the MAIN
 * audio interrupt (level 5) is redirected, so none of it can be running when a
 * level-4 start reclaims the window.
 */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#define USB_DRIVER (*(const volatile u32 *)0x405d44a4u)
#define USB_AUDIO_MIDI 5u
#define USB_OVERBRIDGE 6u
#define CYMBAL_RENDER_SLOT 0x402a1f04u
#define CYMBAL_RENDER_DDR 0x4009b73cu
#define ANALOG_RENDER_CACHE 0x43bdd7f8u
#define ANALOG_RENDER_VOICES 4u
#define SETTLE_TICKS 200u      /* let the bank's modules patch stock code first */
#define QUIET_TICKS 50u       /* same driver, no reclaim, this long before lending */
#define COPY_STEP 512u
#define CHECK_STEP 256u
#define MAX_SITES 96u

struct usb_sram_piece { u32 src; u16 len; u32 dst, head, tail; u8 hb, ha, tb, ta; };
struct usb_sram_fix { u32 at, was, now; u16 op; u8 kind; };
struct usb_sram_stub { u32 at, target; };
#ifndef USB_SRAM_PLAN
#define USB_SRAM_PLAN "usb-sram-plan.h"
#endif
#ifndef USB_SRAM_PLAN_AUDIO
#define USB_SRAM_PLAN_AUDIO "usb-sram-plan-audio.h"
#endif
#include USB_SRAM_PLAN
#include USB_SRAM_PLAN_AUDIO

struct plan {
    const struct usb_sram_piece *pieces;
    const struct usb_sram_fix *fixes;
    const struct usb_sram_stub *stubs;
    const u32 *roots;
    u32 npieces, nfixes, nstubs, nroots;
};
/* 1: USB MIDI (and any driver but 5 or 6), the whole window; 2: USB AUDIO/MIDI. */
static const struct plan plans[2] = {
    {plan_pieces, plan_fixes, plan_stubs, plan_roots,
     USB_PLAN_PIECES, USB_PLAN_FIXES, USB_PLAN_STUBS, USB_PLAN_ROOTS},
    {plan_audio_pieces, plan_audio_fixes, plan_audio_stubs, plan_audio_roots,
     USB_PLAN_AUDIO_PIECES, USB_PLAN_AUDIO_FIXES, USB_PLAN_AUDIO_STUBS, USB_PLAN_AUDIO_ROOTS},
};
typedef char usb_sram_audio_window[USB_PLAN_AUDIO_WINDOW >= 0x80009700u ? 1 : -1];
#define MAX_FIXES (USB_PLAN_FIXES > USB_PLAN_AUDIO_FIXES ? USB_PLAN_FIXES : USB_PLAN_AUDIO_FIXES)

extern u32 core_usb_sram_ipl(u32 level);      /* returns the old SR */
extern void core_usb_sram_sr(u32 sr);
extern void core_usb_sram_store(u32 at, u32 value);  /* + D-cache push */
extern void core_usb_sram_sync(void);         /* I/branch cache invalidate */
/* The core stubs' operands into stock audio code, listed beside them. */
extern const u32 core_usb_refs_sample_ui[], core_usb_refs_fx_send[], core_usb_refs_audio_idle[],
    core_usb_refs_usb_main[], core_usb_refs_output_replace[], core_usb_refs_native[],
    core_usb_refs_sample_hooks[], core_usb_refs_main_out[], core_usb_refs_accounting[],
    core_usb_refs_note_events[], core_usb_refs_pitch_hook[], core_usb_refs_track_relations[];
static const u32 *const core_refs[] = {
    core_usb_refs_sample_ui, core_usb_refs_fx_send, core_usb_refs_audio_idle,
    core_usb_refs_usb_main, core_usb_refs_output_replace, core_usb_refs_native,
    core_usb_refs_sample_hooks, core_usb_refs_main_out, core_usb_refs_accounting,
    core_usb_refs_note_events, core_usb_refs_pitch_hook, core_usb_refs_track_relations,
};
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

#include "usb-sram.h"
struct core_usb_sram_status core_usb_sram_status;
static volatile u32 claimed;      /* set by a reclaim, cleared by the tick */
static const struct plan *P = &plans[0];   /* the plan lent, or being lent */
static u32 ticks, quiet, last_mode, lending, nsites, check_piece, check_at;
static u32 site_at[MAX_SITES], site_was[MAX_SITES], site_set[MAX_SITES];
static u8 raw[MAX_FIXES];         /* fixup left out: a module's bytes are there */

static u32 rd32(u32 at)
{
    const volatile u16 *p = (const volatile u16 *)at;
    return (u32)p[0] << 16 | p[1];
}
static u32 rd16(u32 at)
{
    return *(const volatile u16 *)at;
}
static void wr16(u32 at, u32 v)
{
    *(volatile u16 *)at = (u16)v;
}
/* The plan the current driver allows: 0 none (OVERBRIDGE), 1, 2. */
static u32 mode(void)
{
    u32 n = USB_DRIVER;
    return n == USB_OVERBRIDGE ? 0 : n == USB_AUDIO_MIDI ? 2 : 1;
}
/* The copy's address of DDR address a in plan P, or 0. Pieces are in address order. */
static u32 sram_of(u32 a)
{
    u32 lo = 0, hi = P->npieces;
    while (lo < hi) {
        u32 m = (lo + hi) / 2;
        const struct usb_sram_piece *p = &P->pieces[m];
        if (a < p->src) hi = m;
        else if (a >= p->src + p->len) lo = m + 1;
        else return p->dst + (a - p->src);
    }
    return 0;
}
static void add_site(u32 at)
{
    u32 was = rd32(at), i;
    if (!sram_of(was) || nsites >= MAX_SITES) return;
    for (i = 0; i < nsites; i++) if (site_at[i] == at) return;
    site_at[nsites] = at;
    site_was[nsites] = was;
    site_set[nsites++] = 0;
}
/* MAIN's level-5 renderer reads the stock table at 400a4ef0 and caches
 * four callbacks at 43bdd7f8. It reuses them between triggers. Remap the
 * live callbacks along with the table while all interrupts are masked. */
static __attribute__((noinline)) void remap_cymbal_cache(u32 from, u32 to)
{
    u32 i;
    for (i = 0; i < ANALOG_RENDER_VOICES; i++) {
        volatile u32 *slot = (volatile u32 *)ANALOG_RENDER_CACHE + i;
        if (*slot == from) *slot = to;
    }
}
/* Plan P's stock call sites and the core operands into its pieces, as they
 * are now (nothing lent: every operand holds its DDR target). */
static void find_sites(void)
{
    u32 i;
    const u32 *r;
    nsites = 0;
    for (i = 0; i < P->nroots; i++) add_site(P->roots[i]);
    if (rd32(CYMBAL_RENDER_SLOT) == CYMBAL_RENDER_DDR) add_site(CYMBAL_RENDER_SLOT);
    for (i = 0; i < COUNT(core_refs); i++)
        for (r = core_refs[i]; *r; r++) add_site(*r);
    core_usb_sram_status.sites = nsites;
}
static void give_back(void)
{
    u32 i;
    for (i = 0; i < nsites; i++) {
        u32 at, was, from;
        if (!site_set[i]) continue;
        at = site_at[i];
        was = site_was[i];
        from = sram_of(was);
        if (rd32(at) == from) core_usb_sram_store(at, was);
        /* A voice can still hold our callback after another writer changes the table. */
        if (at == CYMBAL_RENDER_SLOT) remap_cymbal_cache(from, was);
        site_set[i] = 0;
    }
    core_usb_sram_sync();
    core_usb_sram_status.lent = 0;
}
/* From the two USB driver starts (interrupt level 4), before their clear. */
void core_usb_sram_reclaim(void)
{
    u32 sr = core_usb_sram_ipl(7);
    claimed = 1;
    if (core_usb_sram_status.lent) {
        give_back();
        core_usb_sram_status.reclaims++;
    }
    core_usb_sram_sr(sr);
}
/* The stock instruction of fixup f is still in DDR. */
static u32 fix_stock(const struct usb_sram_fix *f)
{
    if (rd16(f->at) != f->op) return 0;
    if (f->kind == 2) return rd16(f->at + 2) == (u16)f->was;
    if (f->kind == 4) return rd32(f->at + 2) == f->was;
    return 1;
}
static void fix_apply(const struct usb_sram_fix *f, u32 to)
{
    if (f->kind == 1) wr16(to, (f->op & 0xff00u) | f->now);
    else if (f->kind == 2) wr16(to + 2, f->now);
    else { wr16(to + 2, f->now >> 16); wr16(to + 4, f->now); }
}
/* A step with the USB interrupt kept out; 0 when the window was claimed or
 * the driver changed. */
static u32 enter(u32 *sr)
{
    *sr = core_usb_sram_ipl(4);
    if (claimed || mode() != lending) { core_usb_sram_sr(*sr); return 0; }
    return 1;
}
/* FNV-1a of the DDR bytes [b - before, b + after). */
static u32 edge(u32 b, u32 before, u32 after)
{
    u32 h = 0x811c9dc5u, a;
    for (a = b - before; a < b + after; a++)
        h = (h ^ *(const volatile u8 *)a) * 0x01000193u;
    return h;
}
/* A piece's ends must still hold the bytes the plan was made with: a patch
 * across a boundary would be cut in two by the copy. Then nothing is lent. */
static u32 edges_stock(void)
{
    u32 p;
    for (p = 0; p < P->npieces; p++) {
        const struct usb_sram_piece *k = &P->pieces[p];
        if (edge(k->src, k->hb, k->ha) != k->head ||
            edge(k->src + k->len, k->tb, k->ta) != k->tail) return 0;
    }
    return 1;
}
static u32 lend(u32 m)
{
    u32 p, off, n, sr, i, to, bytes = 0, nraw = 0;
    P = &plans[m - 1];
    lending = m;
    find_sites();
    if (!edges_stock()) { core_usb_sram_status.refused++; return 0; }
    for (p = 0; p < P->npieces; p++) {
        const struct usb_sram_piece *k = &P->pieces[p];
        for (off = 0; off < k->len; off += n) {
            n = k->len - off;
            if (n > COPY_STEP) n = COPY_STEP;
            if (!enter(&sr)) return 0;
            for (i = 0; i < n; i += 2) wr16(k->dst + off + i, rd16(k->src + off + i));
            core_usb_sram_sr(sr);
        }
        bytes += k->len;
    }
    if (!enter(&sr)) return 0;
    for (i = 0; i < P->nstubs; i++) {
        const struct usb_sram_stub *s = &P->stubs[i];
        wr16(s->at, 0x4ef9u);
        wr16(s->at + 2, s->target >> 16);
        wr16(s->at + 4, s->target);
    }
    for (i = 0; i < P->nfixes; i++) {
        const struct usb_sram_fix *f = &P->fixes[i];
        u32 to = sram_of(f->at);
        /* the copy came from DDR: where a module's bytes are, they stay */
        raw[i] = !fix_stock(f) || rd16(to) != f->op;
        if (!raw[i]) fix_apply(f, to);
        nraw += raw[i];
    }
    core_usb_sram_sr(sr);
    sr = core_usb_sram_ipl(7);
    if (claimed || mode() != m) { core_usb_sram_sr(sr); return 0; }
    for (i = 0; i < nsites; i++) {
        if (rd32(site_at[i]) != site_was[i]) continue;   /* changed since the scan */
        to = sram_of(site_was[i]);
        core_usb_sram_store(site_at[i], to);
        if (site_at[i] == CYMBAL_RENDER_SLOT) remap_cymbal_cache(CYMBAL_RENDER_DDR, to);
        site_set[i] = 1;
    }
    core_usb_sram_sync();
    core_usb_sram_status.lent = m;
    core_usb_sram_status.lends++;
    core_usb_sram_status.bytes = bytes;
    core_usb_sram_status.raw = nraw;
    core_usb_sram_sr(sr);
    check_piece = check_at = 0;
    return 1;
}
/* The first fixup of P whose opcode is at or after a. */
static u32 fix_from(u32 a)
{
    u32 lo = 0, hi = P->nfixes;
    while (lo < hi) {
        u32 m = (lo + hi) / 2;
        if (P->fixes[m].at < a) lo = m + 1; else hi = m;
    }
    return lo;
}
/* The fixup whose rewritten field holds halfword a, + 1; 0 for none. */
static u32 fixed_half(u32 a, u32 i)
{
    for (; i < P->nfixes && P->fixes[i].at <= a; i++) {
        const struct usb_sram_fix *f = &P->fixes[i];
        if (raw[i]) continue;
        if (f->kind == 1 ? a == f->at : a >= f->at + 2 && a < f->at + 2 + f->kind)
            return i + 1;
    }
    return 0;
}
/* Compare CHECK_STEP bytes of the copy with the DDR original. */
static u32 copy_matches(void)
{
    const struct usb_sram_piece *k = &P->pieces[check_piece];
    u32 a = k->src + check_at, end = a + CHECK_STEP, i, hit;
    if (end > k->src + k->len) end = k->src + k->len;
    i = fix_from(a - 4);
    for (; a < end; a += 2) {
        while (i < P->nfixes && P->fixes[i].at + 6 <= a) i++;
        hit = fixed_half(a, i);
        if (hit) {
            /* a rewritten field: DDR must still hold the stock instruction */
            if (!fix_stock(&P->fixes[hit - 1])) return 0;
            continue;
        }
        if (rd16(a) != rd16(k->dst + (a - k->src))) return 0;
    }
    check_at += CHECK_STEP;
    if (check_at >= k->len) {
        check_at = 0;
        if (++check_piece == P->npieces) {
            check_piece = 0;
            for (i = 0; i < P->nstubs; i++)
                if (rd16(P->stubs[i].at) != 0x4ef9u || rd32(P->stubs[i].at + 2) != P->stubs[i].target)
                    return 0;
        }
    }
    return 1;
}
/* Byte b of pair p: the value about to be written, or ~0 when it is the
 * byte DDR already holds. */
static u32 changed(const u32 *p, u32 b)
{
    u32 x = (u8)(p[1] >> (24 - 8 * b));
    return *(const volatile u8 *)(p[0] + b) == x ? ~0u : x;
}
/* From core_event_publish, all interrupts masked, before its writes: the
 * (address, value) pairs it is about to write. Only the bytes that change
 * reach the copy: an aligned long may also hold part of a neighbour's
 * rewritten field, which the copy keeps (the PUBLISH hook's long at 400a4b54
 * holds the low half of the jsr at 400a4b50; copying it whole sent that jsr
 * to 8000942a on the unit). A change inside a rewritten field gives the
 * window back; the tick copies again from the new bytes. */
void core_usb_sram_mirror(const u32 *pairs)
{
    const u32 *p;
    u32 a, b, s, x;
    if (!core_usb_sram_status.lent) return;
    for (p = pairs; p[0]; p += 2)
        for (b = 0; b < 4; b++) {
            a = p[0] + b;
            if (changed(p, b) != ~0u && sram_of(a) &&
                fixed_half(a & ~1u, fix_from((a & ~1u) - 4))) {
                give_back();
                core_usb_sram_status.rechecks++;
                return;
            }
        }
    for (p = pairs; p[0]; p += 2)
        for (b = 0; b < 4; b++)
            if ((x = changed(p, b)) != ~0u && (s = sram_of(p[0] + b)) != 0)
                *(volatile u8 *)s = (u8)x;
}
void core_usb_sram_tick(void *ctrl)
{
    u32 sr, m;
    (void)ctrl;
    if (ticks < SETTLE_TICKS) { ticks++; return; }
    m = mode();
    if (core_usb_sram_status.lent) {
        /* the clears are the reclaim; this covers a driver change without one */
        if (m == core_usb_sram_status.lent && copy_matches()) return;
        sr = core_usb_sram_ipl(7);
        if (core_usb_sram_status.lent) {
            if (m == core_usb_sram_status.lent) core_usb_sram_status.rechecks++;
            give_back();
        }
        core_usb_sram_sr(sr);
        return;
    }
    if (m != last_mode || claimed) {
        /* a new driver, or a USB start cleared the window: a quiet spell first */
        last_mode = m;
        claimed = 0;
        quiet = 0;
    }
    if (!m) return;
    if (quiet < QUIET_TICKS) { quiet++; return; }
    if (!lend(m)) quiet = 0;   /* try again after another quiet spell */
}
