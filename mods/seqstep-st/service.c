/* SPDX-License-Identifier: GPL-2.0-or-later
 * The sequencer step service's module entry. The sites and the step logic
 * are seq-direction.c/.s, built here once for every client
 * (README.md): Playhead's step order and the 128-step tracks' second halves
 * share the five sequencer sites through it. */
#include <syntakt/modules.h>
static int initialize(const struct st_smz_api *api){(void)api;return 0;}
const struct st_smz_module seqstep_service_module={"STEPS",initialize,(const struct st_smz_subscription *)0xffffffffu,0};
