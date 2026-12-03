/* SPDX-License-Identifier: GPL-2.0-or-later
 * Read-only bank gate for direct-hook preimages and known ABI mismatches.
 * Keep this before ANY bank initializer. The table is generated from their
 * own preimage declarations, and is checked for drift by the regressions.
 */
#include "boot-preimages.h"
#include "smz.h"
typedef core_u32 u32;typedef core_u8 u8;
#include "boot-preimages.inc"
#include "cold.h"
#ifdef CORE_ST_NATIVE_TEST
extern u8 core_boot_byte(u32);
#else
static u8 core_boot_byte(u32 at){return *(const volatile u8 *)at;}
#endif
static int name_is(const u8 *p,const char *name)
{
    u32 i=0;while(name[i]){if(i>=24 || p[i]!=(u8)name[i])return 0;i++;}
    return i<24 && !p[i];
}
static int check(const u8 *table,u32 count,u32 expected)
{
    u32 k,i,c=0xffffffffu,at,n;
    for(k=0;k<count;k++,table+=4){
        at=0x40000000u+((u32)table[0]<<16|(u32)table[1]<<8|table[2]);n=table[3];
        for(i=0;i<n;i++){
            u32 j;c^=core_boot_byte(at+i);
            for(j=0;j<8;j++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);
        }
    }
    return ~c==expected;
}
int core_boot_preimages_ok(const u8 *info)
{
    u32 i,lfo3=0,skip=0;
    if(!info)return 0;
    /* Every folder of the directory (core 2.6.1: up to 48): LFO3 or MSKIP
     * listed late must not skip its preimage check. */
    for(i=0;i<CORE_SMZ_MOD_INFO_MAX && info[40*i];i++){
        const u8 *row=info+40*i,*version=row+24;
        if(name_is(row,"lfo3-st") || name_is(row,"state-st"))lfo3=1;
        if(name_is(row,"modulation-skip-st"))skip=1;
        /* Drafts used the POLY op or cast API 24's clock_peak to a pitch API. */
        if(name_is(row,"microtune-st") && version[0]=='0' && version[1]=='.' && version[3]=='.' &&
           ((u32)(version[2]-'0')<4u || (version[2]=='4' && version[4]=='0' && !version[5])))return 0;
    }
    return (!lfo3 || check(lfo3_preimages,LFO3_PREIMAGES,LFO3_PREIMAGE_CRC)) &&
           (!skip || check(modulation_skip_preimages,MODULATION_SKIP_PREIMAGES,MODULATION_SKIP_PREIMAGE_CRC));
}
