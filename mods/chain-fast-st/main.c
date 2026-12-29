/* SPDX-License-Identifier: GPL-2.0-or-later
 * Chain fast, MAIN side: a module with no event. The work is on the AUDIO CPU
 * (drive.c, multimode.c), started by the core's AUDIO initializer (2.19). */
#include <syntakt/modules.h>
static int start(const struct st_smz_api *api){return !api || !api->version;}
const struct st_smz_module chain_fast_module={
    "CHAIN FAST",start,(const struct st_smz_subscription *)0xffffffffu,0};
