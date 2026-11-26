/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ELEKLOADER_ST_MODULES_H
#define ELEKLOADER_ST_MODULES_H
#include "machines.h"
enum st_smz_event { ST_EV_TICK,ST_EV_DRAW,ST_EV_KEY,ST_EV_ENC,ST_EV_SETTINGS,
    ST_EV_RENDER_IN,ST_EV_RENDER_OUT,ST_EV_FS_ROUTE,ST_EV_FS_WRITE,
    ST_EV_FS_WRITTEN,ST_EV_MAIN_MIX,ST_EV_NATIVE,
    /* Core 1.2: mixer FX-send events (fx-send.s, MAIN audio IRQ). An older
     * core's bank parser refuses a bank that subscribes to them. */
    ST_EV_TRACK_SEND,ST_EV_DELAY_IN,ST_EV_REVERB_IN,
    /* Core 2.4: FX bus VCA control, MAIN IRQ before native clamp/store.
     * void f(struct st_fx_cv *). Gains are unsigned native CV values; only
     * left/right may change. hardware is borrowed. No heap/IO, preserve
     * ACC2/3; ACC0/1 are scratch. Native clamp/store still executes. */
    ST_EV_FX_CV,
    /* Core 2.7: the PATTERN menu's build events, task context.
     * void f(void *menu) at the end of PatternMenuView's (16) and
     * PatternReloadMenuView's (17) constructors, after the native items;
     * add items with core_additem or the OS's MenuItem/addItem. The OS builds
     * each menu once, at boot. Older core parsers reject events 16/17. */
    ST_EV_PATTERN_MENU,ST_EV_RELOAD_MENU,
    /* Core 2.10: normal MAIN mixer output, see <syntakt/output.h>. */
    ST_EV_USB_MAIN,ST_EV_MAIN_OUT,ST_EV_COUNT };
struct st_fx_cv {void *hardware;int left,right;};
/* Core 0.10 / module service API 2: opt into the native receiving-view phase
 * of the SAME event collection. Ordinary subscriptions retain their ABI and
 * run once at the global site. No second input registry is involved.
 * DRAW: void f(view, bitmap, 0), after that view, below later native overlays.
 * KEY: void f(view, event, 0), after that view's native key processing.
 * ENC: int f(view, normalized_event, parameter), before the native edit;
 * nonzero consumes it. Only DRAW/KEY/ENC accept this flag. */
#define ST_EV_VIEW 0x100u
/* API 3: pre-native, consuming KEY context in the same KEY collection.
 * Callback int f(view, native_event, 1). Existing post-native KEY stays void. */
#define ST_EV_PRE 0x200u
#define ST_EV_INDEX(event) ((event)&0xffu)
struct st_smz_api {st_u32 version;const struct st_machine_ui_api *ui;};
struct st_smz_subscription {st_u32 event;void (*callback)(void);} __attribute__((aligned(4)));
struct st_smz_module {
    const char *name;
    int (*init)(const struct st_smz_api *); /* zero success; private state only */
    const struct st_smz_subscription *subscriptions;
    st_u32 count;
} __attribute__((aligned(4)));
/* Event signatures match the resident elekloader hook bus. KEY/ENC and FS
 * routing return nonzero to consume. IRQ events must not allocate, wait or IO.
 * Subscriptions are appended to the existing event lists once at boot. */
#endif
