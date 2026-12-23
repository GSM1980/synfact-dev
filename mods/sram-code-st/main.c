/* SPDX-License-Identifier: GPL-2.0-or-later
 * SRAM code, MAIN side: a module with no event. The work is on the AUDIO CPU
 * (audio.c), started by the core's AUDIO initializer (2.19). */
#include <syntakt/modules.h>
static int start(const struct st_smz_api *api){return !api || !api->version;}
const struct st_smz_module sram_code_module={
    "SRAM CODE",start,(const struct st_smz_subscription *)0xffffffffu,0};
