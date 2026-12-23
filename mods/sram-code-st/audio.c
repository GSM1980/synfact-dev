/* SPDX-License-Identifier: GPL-2.0-or-later
 * The bank's busiest code in the AUDIO CPU's internal SRAM.
 *
 * Three windows (mod.json). One is free: 800040b0..800049e0, which nothing in
 * the stock OS uses (examples/audio-sram-probe-st watched it on the unit). The
 * other two are three stock tables':
 *   8000a080  257 + 257 words  SD VINTAGE's
 *   8000a888  2,048 words      an octave of pitch, read about twice a voice a block
 *   8000d890  513 + 513 words  SY BITS'
 * The tables move to DDR, copied from the unit's own SRAM, and every
 * instruction that names them is given the new address: six in the stock code
 * for the pitch table, and those in the bank; five for the others.
 *
 * The bank builder links the code marked in <syntakt/audio-hot.h> at the
 * windows and lists its bytes at st_hot_windows. All of this runs once at boot,
 * before audio starts. */
typedef unsigned int u32;typedef unsigned short u16;typedef unsigned char u8;
#ifndef PITCH_TABLE
#define PITCH_TABLE 0x8000a888u
#endif
#ifndef BANK
#define BANK 0x4204f750u
#endif
#ifndef STOCK
#define STOCK(at) (at)
#endif
#define VINTAGE_TABLE 0x8000a080u
#define BITS_TABLE 0x8000d890u
extern const u32 st_hot_windows[];     /* {address, bytes, data...}..., 0 */
u32 st_pitch_table[2048] __attribute__((aligned(16)));
u32 st_vintage_table[514] __attribute__((aligned(16)));
u32 st_bits_table[1026] __attribute__((aligned(16)));
u32 st_pitch_sites;                    /* instructions changed: stock << 16 | bank */
u32 st_voice_sites;                    /* SD VINTAGE's and SY BITS', of 5 */
static const u32 stock_sites[]={0x400025fau,0x400026e4u,0x40006116u,0x40006748u,0x40007aaeu,0x4000915eu};
/* move.l #address,Dn in the two voices' setup and update */
static const struct {u32 at,old;u32 *table;} voice_sites[]={
    {0x40008372u,VINTAGE_TABLE+0x404,st_vintage_table+257},{0x40008392u,VINTAGE_TABLE,st_vintage_table},
    {0x40008e6cu,BITS_TABLE,st_bits_table},{0x40008e72u,BITS_TABLE+0x804,st_bits_table+513},
    {0x40008f7au,BITS_TABLE,st_bits_table}};

static void put(u16 *at,u32 to)
{
    at[1]=(u16)(to>>16);at[2]=(u16)to;
    /* the operand may cross a cache line: both to memory, both dropped */
    __asm__ volatile("cpushl %%bc,(%0)\n\tcpushl %%bc,(%1)\n\tnop"
        ::"a"((u32)(at+1)&~15u),"a"((u32)(at+2)&~15u):"memory");
}
/* lea table,An or move.l table,Dn */
static u32 retarget(u16 *at)
{
    if(at[1]!=(u16)(PITCH_TABLE>>16) || at[2]!=(u16)PITCH_TABLE)return 0;
    if((at[0]&0xf1ffu)!=0x41f9u && (at[0]&0xf1ffu)!=0x2039u)return 0;
    put(at,(u32)st_pitch_table);return 1;
}
static void copy(u32 *to,u32 from,u32 words)
{
    volatile u32 *d=to;const volatile u32 *s=(const volatile u32 *)from;
    while(words--)*d++=*s++;
}
void sram_code_init(void)
{
    const u32 *from=st_hot_windows;u16 *at,*end;volatile u32 *to;u32 i,n=0,m=0;
    copy(st_pitch_table,PITCH_TABLE,2048);
    copy(st_vintage_table,VINTAGE_TABLE,514);copy(st_bits_table,BITS_TABLE,1026);
    for(i=0;i<sizeof(stock_sites)/4;i++)n+=retarget((u16 *)STOCK(stock_sites[i]));
    while(from[0])from+=2+from[1]/4;
    end=(u16 *)from;                                   /* the windows' own bytes too */
    for(at=(u16 *)BANK;at<end;at++)if(at[1]==(u16)(PITCH_TABLE>>16))m+=retarget(at);
    st_pitch_sites=n<<16|m;
    for(i=n=0;i<sizeof(voice_sites)/sizeof(voice_sites[0]);i++){
        at=(u16 *)STOCK(voice_sites[i].at);
        if((at[0]&0xf1ffu)!=0x203cu || ((u32)at[1]<<16|at[2])!=voice_sites[i].old)continue;
        put(at,(u32)voice_sites[i].table);n++;
    }
    st_voice_sites=n;
    for(from=st_hot_windows;from[0];from+=2+n/4){
        to=(volatile u32 *)from[0];n=from[1];
        for(i=0;i<n/4;i++)to[i]=from[2+i];
    }
    /* No line of the instruction cache may hold what was there before. The
     * stock CACR with the instruction cache's invalidate bit alone. */
    __asm__ volatile("nop\n\tmove.l #0xa40ce100,%%d0\n\tmovec %%d0,%%cacr\n\tnop":::"d0","memory");
}
