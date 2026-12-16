/* SPDX-License-Identifier: GPL-2.0-or-later
 * SY ACID's engine on the ColdFire, for tests/test_acid_st.py --coldfire:
 * the test writes acid_cf_in, calls acid_cf_block and reads acid_cf_acc. */
#include "../mods/acid-st/engine.h"
struct acid_voice acid_cf_voice;
struct acid_in acid_cf_in;
acid_s32 acid_cf_acc[ACID_BLOCK];
void acid_cf_init(void){acid_init(&acid_cf_voice);}
void acid_cf_block(void)
{
    unsigned i;
    for(i=0;i<ACID_BLOCK;i++)acid_cf_acc[i]=0;
    acid_block(&acid_cf_voice,&acid_cf_in,acid_cf_acc);
}
