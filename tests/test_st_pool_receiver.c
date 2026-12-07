/* SPDX-License-Identifier: GPL-2.0-or-later
 * Native C receiver fixture. Explicit RAM buffers; no emulator or device IO.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
static unsigned int table[256],win[256],bell,stocks[128];
static unsigned char chans[128];
#define CHANNELS chans
#define TABLE table
#define WIN win
#define DOORBELL bell
#define STOCK_TABLE stocks
#include "../mods/core-st/audio-pool.c"
static void request(u32 seq,u32 cmd,u32 dest,u32 length,const u32 *payload,u32 words)
{
    u32 i;memset(win,0,sizeof(win));win[0]=MAGIC;win[1]=seq<<16|cmd;win[2]=dest;win[3]=length;
    win[4]=win[0]+win[1]+dest+length;
    for(i=0;i<words;i++){win[8+i]=payload[i];win[4]+=payload[i];}
    audio_pool_receive();
}
int main(void)
{
    u32 payload[4]={0x12345678,0xabcdef12,0,0},pointer=LO;
    /* the PCM this test writes: LO up to LO + 0x1010 (core 2.2: LO is 44050f50) */
    void *ram=VirtualAlloc((void *)(LO&~0xffffu),0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    assert(ram==(void *)(LO&~0xffffu));
    request(1,1,LO,8,0,0);assert(win[6]==0x10001);
    request(2,2,LO,8,payload,2);assert(win[6]==0x20001 && *(u32 *)LO==payload[0]);
    request(3,3,7,4,0,0);assert(win[6]==0x30001 && table[14]==4 && table[15]==LO);
    request(3,3,7,4,0,0);assert(win[6]==0x30001); /* lost ACK: idempotent */
    request(4,1,LO,8,0,0);assert((win[6]&65535)==2); /* live PCM cannot be overwritten */
    request(5,5,8,4,&pointer,1);assert((win[6]&65535)==1 && table[16]==4 && table[17]==LO);
    request(6,4,7,0,0,0);assert(!table[14]);
    request(7,1,LO,8,0,0);assert((win[6]&65535)==2); /* second reference still owns it */
    request(8,4,8,0,0,0);assert(!table[16]);
    request(9,1,LO-4,8,0,0);assert((win[6]&65535)==2);
    request(10,1,HI-4,8,0,0);assert((win[6]&65535)==2);
    request(11,1,LO,8,0,0);assert((win[6]&65535)==1);
    request(12,3,7,4,0,0);assert((win[6]&65535)==2 && !table[14]); /* incomplete transfer */
    request(13,2,LO+4,8,payload,2);assert((win[6]&65535)==2); /* out of order */
    request(14,2,LO,8,payload,2);assert((win[6]&65535)==1);
    request(15,3,128,4,0,0);assert((win[6]&65535)==2);
    request(16,3,7,4,0,0);assert((win[6]&65535)==1);
    request(17,5,8,5,&pointer,1);assert((win[6]&65535)==2); /* wrong extent size */
    stocks[0]=240000;stocks[1]=0x4004f754;pointer=stocks[1];
    request(18,5,0,240000,&pointer,1);assert((win[6]&65535)==1 && table[0]==240000);
    request(19,5,1,240001,&pointer,1);assert((win[6]&65535)==2);
    win[0]=MAGIC;win[1]=20<<16|2;win[2]=LO;win[3]=8;win[4]=0;win[6]=0;
    audio_pool_receive();assert(!win[6]); /* bad checksum has no side effects/ACK */
    audio_pool_cursor(0,LO,100,150,1);audio_pool_cursor(7,LO+256,300,40,1);
    audio_pool_cursor(8,0,0,0,0); /* invalid track cannot overwrite a record */
    request(21,6,0,0,0,0);
    assert(win[6]==0x150001 && win[8]==LO && win[9]==100 && win[10]==100 && win[11]==1);
    assert(win[36]==LO+256 && win[37]==300 && win[38]==40 && win[39]==1);
    {u32 i,sum=21;for(i=0;i<32;i++)sum+=win[8+i];assert(sum==win[7]);}
    request(22,6,0,1,0,0);assert((win[6]&65535)==2);
    /* Core 2.8: records 8..15 (a track's second record) answer too, past 16 none. */
    audio_pool_cursor(15,LO+512,64,10,1);audio_pool_cursor(16,1,2,3,4);
    request(46,6,0,0,0,0);
    assert(win[68]==LO+512 && win[69]==64 && win[70]==10 && win[71]==1 && win[8]==LO);
    {u32 i,sum=46;for(i=0;i<144;i++)sum+=win[8+i];assert(sum==win[7]);}
    /* Core 2.11: display marks, tracks 0..7, after the 64 cursor words. */
    {u16 m[16];u32 i,sum=47;for(i=0;i<16;i++)m[i]=(u16)(0x8000u+i);
     audio_pool_marks(3,LO,100,m);audio_pool_marks(8,1,2,m);    /* track 8 has none */
     audio_pool_marks(7,LO+4,50,m);audio_pool_marks(7,LO+4,50,0); /* null clears */
     request(47,6,0,0,0,0);
     assert(win[72+30]==LO && win[72+31]==100 && win[72+32]==0x80008001u && win[72+39]==0x800e800fu);
     assert(win[72+70]==LO+4 && win[72+71]==50 && !win[72+72] && !win[72+79] && !win[72]);
     for(i=0;i<144;i++)sum+=win[8+i];assert(sum==win[7]);}
    /* Core 1.8, stereo: bit 8 of the slot. 4 frame pairs span 16 bytes. */
    {u32 st=LO+0x1000,data[4]={1,2,3,4};
     request(23,1,st,16,0,0);request(24,2,st,16,data,4);
     request(25,3,9,4,0,0);assert((win[6]&65535)==2);          /* 4 mono frames span 8, not 16 */
     request(26,3,9|0x100,4,0,0);assert((win[6]&65535)==1 && table[18]==4 && table[19]==st && chans[9]==2);
     request(27,1,st+8,8,0,0);assert((win[6]&65535)==2);        /* the R half is live too */
     request(28,5,10,4,&st,1);assert((win[6]&65535)==2);        /* a mono alias of stereo PCM */
     request(29,5,10|0x100,4,&st,1);assert((win[6]&65535)==1 && table[20]==4 && chans[10]==2);
     pointer=stocks[1];request(30,5,11|0x100,240000,&pointer,1);assert((win[6]&65535)==2); /* stock is mono */
     request(31,4,9,0,0,0);assert(!table[18] && chans[9]==1);
     request(32,4,10,0,0,0);assert(!table[20] && chans[10]==1);
     request(33,1,st+8,8,0,0);assert((win[6]&65535)==1);}       /* retired: free again */
    /* Core 2.8, wavetable: bit 9 of the slot, mono PCM, kind byte 0x81. */
    {u32 wt=LO+0x1000,data[4]={5,6,7,8};
     request(34,1,wt,16,0,0);request(35,2,wt,16,data,4);
     request(36,3,12|0x300,8,0,0);assert((win[6]&65535)==2);    /* stereo and wavetable at once */
     request(37,3,12|0x200,8,0,0);assert((win[6]&65535)==1 && table[24]==8 && table[25]==wt && chans[12]==0x81);
     request(38,5,13,8,&wt,1);assert((win[6]&65535)==2);        /* a plain mono alias of a wavetable */
     request(39,5,13|0x100,4,&wt,1);assert((win[6]&65535)==2);  /* a stereo alias of it */
     request(40,5,13|0x200,8,&wt,1);assert((win[6]&65535)==1 && table[26]==8 && chans[13]==0x81);
     pointer=stocks[1];request(41,5,14|0x200,240000,&pointer,1);assert((win[6]&65535)==2); /* stock is no wavetable */
     request(42,5,14|0x300,8,&wt,1);assert((win[6]&65535)==2);
     request(43,4,12,0,0,0);assert(!table[24] && chans[12]==1);
     request(44,4,13,0,0,0);assert(!table[26] && chans[13]==1);
     request(45,1,wt,16,0,0);assert((win[6]&65535)==1);}        /* retired: free again */
    assert(bell);assert(VirtualFree(ram,0,MEM_RELEASE));
    puts("PASS: core AUDIO pool staged publication, duplicate ACK, retirement, overlap, boundaries, checksums, stereo and wavetable slots, 16 cursor records, 8 tracks of display marks");return 0;
}
