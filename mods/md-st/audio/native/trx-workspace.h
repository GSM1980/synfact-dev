/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_TRX_WORKSPACE_H
#define MD_TRX_WORKSPACE_H
#include "../voices/md-types.h"

#if defined(MD_ST_TARGET) && defined(MD_EMAC) && !defined(MD_ST_NO_NATIVE) && !defined(MD_ST_EXACT)
/* AUDIO renders one source block at a time. These buffers hold block
 * intermediates only; oscillator and filter histories stay in the voice. */
extern uint32_t md_trx_workspace[128];
extern uint32_t md_trx_auxiliary[128];
#define MD_TRX_WORK(s) (md_trx_workspace)
#define MD_TRX_AUX(s) (md_trx_auxiliary)
#else
#define MD_TRX_WORK(s) ((s)->workspace)
#define MD_TRX_AUX(s) ((s)->auxiliary)
#endif
#endif
