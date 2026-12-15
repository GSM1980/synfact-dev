/* SPDX-License-Identifier: GPL-2.0-or-later
 * I-cache lock: keeps 4 KB of the stock audio block's hottest code in ways
 * 0-1 of MAIN's 8 KB instruction cache (lock.s, lines.c). No sites, no
 * patches, no UI. Every code change in the core and the mods ends with an
 * instruction-cache invalidate, which also unlocks the cache, so the lock is
 * applied from the UI task on a one-second cadence. An unsafe DMA phase
 * defers the refill to the next tick.
 *
 * 0.2: while core 2.15's USB SRAM lender runs stock audio code from MAIN SRAM
 * (host API 27), that code no longer misses in DDR: a table per plan (USB
 * MIDI, USB AUDIO/MIDI) names the lines that miss most then. A change of
 * state refills at the next tick.
 */
#include <syntakt/modules.h>
#include <syntakt/machines.h>
#include <syntakt/host.h>
#define ICACHE_LOCK_PERIOD 30u   /* ticks; ev_tick runs 30 times a second */
extern const unsigned short icache_lock_tags[256], icache_lock_tags_lent[256],
    icache_lock_tags_lent_audio[256];
extern st_u32 icache_lock_apply(const unsigned short *tags);
static st_u32 ticks, applied;
static const volatile unsigned int *lent;
static int start(const struct st_smz_api *api)
{
    const struct st_machine_host_api *h;
    ticks = 0;
    applied = 0;
    lent = 0;
    if (api->version != 1) return 1;
    if (api->ui && api->ui->version >= 7 && (h = api->ui->host) != 0 && h->version >= 27)
        lent = h->usb_sram_lent;
    return 0;
}
static void tick(void *controller)
{
    st_u32 now = lent && *lent <= 2u ? *lent : 0u;
    (void)controller;
    if (now != applied) ticks = ICACHE_LOCK_PERIOD;
    if (ticks < ICACHE_LOCK_PERIOD) ticks++;
    if (ticks == ICACHE_LOCK_PERIOD &&
        icache_lock_apply(now == 2u ? icache_lock_tags_lent_audio :
                          now ? icache_lock_tags_lent : icache_lock_tags)) {
        ticks = 0;
        applied = now;
    }
}
static const struct st_smz_subscription events[] __attribute__((aligned(4)))={
    {ST_EV_TICK,(void (*)(void))tick}};
const struct st_smz_module icache_lock_module={"ICACHE LOCK",start,events,1};
