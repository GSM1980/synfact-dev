/* SPDX-License-Identifier: GPL-2.0-or-later
 * Real core C on a native 32-bit host; sparse fake block device, no emulator.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../mods/core-st/hzfs.c"
#include "../mods/core-st/file-info.h"
#define STOCK_BODY (64u+48000u*5u*2u)
extern int core_sample_write_guard(void *,const struct info *,void *);
extern int core_high_route(void *,const char *const *,void *);
extern void core_high_check_header(void *,const struct fn *,const u8 *);
extern void core_high_written(const struct fn *,const u8 *);
static u8 disk[12][ST_HZ_WINDOW];
static u32 writes,reads,live_allocs,alloc_fail,read_fail,write_fail,sink_bytes;
static u32 source_fail,fail_after_write;
static const char *error_message;
u32 fw_mmc_ready[]={1},fw_mmc_sectors[]={0x3a4000},fw_empty_string[]={0};
void core_fn_manager(void){}
void core_high_validate(void){}
void core_pool_stock_changed(u32 address){assert(address>=0x400000u && address<0x2400000u);}
static int disk_io(u32 lba,u32 n,void *p,int writing)
{
    u32 k=lba>>10,off=(lba&1023)*512;
    assert(k>=ST_HZ_FIRST && k<ST_HZ_FIRST+12 && n && !(n&511) && off+n<=ST_HZ_WINDOW);
    if(writing){writes++;if(write_fail || (fail_after_write && writes>=fail_after_write))return -1;
        memcpy(disk[k-ST_HZ_FIRST]+off,p,n);
    }else{reads++;if(read_fail)return -1;memcpy(p,disk[k-ST_HZ_FIRST]+off,n);}return 0;
}
int fw_mmc_read(u32 lba,u32 n,void *p){return disk_io(lba,n,p,0);}
int fw_mmc_write(u32 lba,u32 n,const void *p){return disk_io(lba,n,(void *)p,1);}
void *fw_malloc(u32 n){void *p;if(alloc_fail)return 0;p=malloc(n);if(p)live_allocs++;return p;}
void fw_free(void *p){assert(p && live_allocs);live_allocs--;free(p);}
void fw_info_copy(void *a,const void *b){memcpy(a,b,sizeof(struct info));}
void fw_string_ctor(void *out,const char *s,void *allocator)
{(void)allocator;*(void **)out=fw_empty_string;error_message=s;}
static const struct st_storage_io *native=&core_hzfs_native_io;
static u8 sample[ST_HZ_WINDOW+130];
static u8 *body;   /* the source and sink's sample; sample unless set */
static int source(void *opaque,u32 offset,u32 n,void *p)
{(void)opaque;if(source_fail && offset>=4096)return -1;memcpy(p,(body?body:sample)+offset,n);return 0;}
static int sink(void *opaque,u32 offset,u32 n,void *p)
{(void)opaque;assert(!memcmp((body?body:sample)+offset,p,n));sink_bytes+=n;return 0;}
static void check_count(u32 expected)
{struct st_hzfs fs;assert(core_hzfs_open(&fs,native)==1);assert(core_hzfs_count(&fs)==expected);core_hzfs_close(&fs);assert(!live_allocs);}
static void file_guards(void)
{
    struct info info;u32 out[33],before=writes,k;u8 h[31]={0};const char *path;
    memset(&info,0,sizeof(info));info.address=0x02380000;info.type=8;info.kind=2;info.bytes=STOCK_BODY;
    assert(!core_sample_write_guard(0,&info,out));
    info.bytes=STOCK_BODY+2;assert(core_sample_write_guard(0,&info,out)==1 && !*(u8 *)out);
    info.bytes=ST_HZ_WINDOW;assert(core_sample_write_guard(0,&info,out)==1);
    info.bytes=0xffffffffu;assert(core_sample_write_guard(0,&info,out)==1);
    info.bytes=STOCK_BODY;info.address++;assert(core_sample_write_guard(0,&info,out)==1);
    info.address=0x00400000;assert(!core_sample_write_guard(0,&info,out));
    info.bytes=ST_HZ_WINDOW+1;assert(core_sample_write_guard(0,&info,out)==1);
    path="/samples/9721";assert(core_high_route(0,&path,out)==1 && *(u8 *)out);
    memcpy(&info,(u8 *)out+8,sizeof(info));assert(info.address==0x30000000 && info.id==9721 && info.permissions==6);
    assert(info.written.manager==(void *)core_fn_manager && info.written.invoke==(void *)core_high_written);
    ((void (*)(const struct fn *,const u8 *))info.written.invoke)(&info.written,h);
    info.bytes=0x1ff000;assert(!core_sample_write_guard(0,&info,out));
    wr(h+13,8);wr(h+21,info.id);wr(h+25,info.bytes);
    core_high_check_header(out,&info.validate,h);assert(*(u8 *)out);
    wr(h+21,64);core_high_check_header(out,&info.validate,h);assert(!*(u8 *)out);
    info.bytes=0xffffffffu;assert(core_sample_write_guard(0,&info,out)==1);
    k=(fw_mmc_sectors[0]>>10)-1;info.validate.data=k;info.address=k<<19;info.id=8185+k;
    info.bytes=ST_HZ_WINDOW;assert(!core_sample_write_guard(0,&info,out));
    info.bytes++;assert(core_sample_write_guard(0,&info,out)==1);
    path="/samples/16376";assert(core_high_route(0,&path,out)==1 && *(u8 *)out);
    memcpy(&info,(u8 *)out+8,sizeof(info));assert(info.bytes==0 && info.permissions==2);
    assert(core_sample_write_guard(0,&info,out)==1);
    path="/samples/64";assert(!core_high_route(0,&path,out));
    path="/samples/09721";assert(!core_high_route(0,&path,out));
    path="/samples/4294977017";assert(!core_high_route(0,&path,out));
    path="/samples/9721/";assert(!core_high_route(0,&path,out));
    assert(before==writes && error_message);
}
/* Core 2.18.0: HZFS version 3 (4 KiB units, runs). A catalogue built here,
 * published in both copies, then opened, read and refused by the real core. */
static u8 cat[0x4000];static u32 cat_len,cat_n;
static u8 *unit_at(u32 u){return disk[(u>>7)-ST_HZ_FIRST]+(u&127)*ST_HZ_UNIT;}
static void cat_begin(u32 next,u32 n)
{memset(cat,0,sizeof cat);wr(cat,0x485a4653);wr(cat+4,3);wr(cat+12,n);wr(cat+16,ST_HZ_UNIT);wr(cat+20,ST_HZ_DATA_UNIT);
 wr(cat+24,fw_mmc_sectors[0]>>3);wr(cat+28,next);wr(cat+44,1);cat_n=n;cat_len=ST_HZ_ENTRIES+68*n;}
static u8 *cat_entry(u32 i,u32 id,u32 first,u32 units,u32 bytes,const char *name)
{u8 *e=cat+ST_HZ_ENTRIES+64*i;wr(e,id);wr(e+4,first);wr(e+8,units);wr(e+12,bytes);wr(e+16,(bytes-64)/2);strcpy((char *)e+32,name);return e;}
static void cat_run(u32 id,u32 first,u32 units)
{u8 *x=cat+cat_len;wr(x,id);wr(x+4,first);wr(x+8,units);cat_len+=ST_HZ_RUN;wr(cat+0x30,rd(cat+0x30)+1);}
static int cat_publish(u32 seq)
{
    struct st_hzfs fs;int r;
    wr(cat+8,seq);wr(cat+36,cat_len);wr(cat+32,checksum(cat,cat_len));
    memset(disk[0],0,ST_HZ_WINDOW);memset(disk[1],0,ST_HZ_WINDOW);memcpy(disk[0],cat,cat_len);memcpy(disk[1],cat,cat_len);
    r=core_hzfs_open(&fs,native);if(r==1)core_hzfs_close(&fs);assert(!live_allocs);return r;
}
static void units_v3(void)
{
    struct st_hzfs fs;struct st_sample_entry e;u32 a,b,c,i,*m,left,bytes=64+2*9000;u8 *p;
    static u8 split[64+2*9000];const u32 runs[3][2]={{0x30200,2},{0x30300,1},{0x30190,2}};
    /* A blank zone made version 3 (host tests only): unit fields. */
    memset(disk,255,sizeof(disk));assert(core_hzfs_ensure_version(native,3)==1);check_count(0);
    assert(rd(disk[0]+4)==3 && rd(disk[0]+16)==ST_HZ_UNIT && rd(disk[0]+20)==ST_HZ_DATA_UNIT && rd(disk[0]+24)==0x3a4000u>>3);
    /* Writers keep the WAV1 record's room: a 2064-byte body takes one unit,
     * zero after it; 524418 bytes take 129 units. */
    for(i=0;i<sizeof(split);i++)split[i]=(u8)(i*7);memset(split,0,64);wr(split,0x53414d50);wr(split+8,9000);
    body=split;wr(split+8,1000);memset(unit_at(0x30100),0x55,ST_HZ_UNIT);
    assert(core_hzfs_put(native,"a",2064,0,source,0,&a)==1 && a==1);wr(split+8,(bytes-64)/2);
    assert(core_hzfs_open(&fs,native)==1 && core_hzfs_entry(&fs,0,&e)==1 && e.first==0x30100 && e.blocks==1);core_hzfs_close(&fs);
    for(i=2064;i<ST_HZ_UNIT;i++)assert(!unit_at(0x30100)[i]);
    body=sample;assert(core_hzfs_put(native,"b",sizeof(sample),0,source,0,&b)==1 && b==2);
    assert(core_hzfs_open(&fs,native)==1 && core_hzfs_entry(&fs,1,&e)==1 && e.first==0x30101 && e.blocks==129);core_hzfs_close(&fs);
    sink_bytes=0;assert(core_hzfs_get(native,b,sink,0)==1 && sink_bytes==sizeof(sample));
    /* Removal drops the entry; its units stay reserved by the other copy. */
    assert(core_hzfs_remove(native,a)==1);check_count(1);
    body=split;wr(split+8,1000);assert(core_hzfs_put(native,"c",2064,0,source,0,&c)==1 && c==3);
    assert(core_hzfs_open(&fs,native)==1 && core_hzfs_entry(&fs,1,&e)==1 && e.first==0x30182);core_hzfs_close(&fs);
    wr(split+8,9000);
    /* A file in three runs, out of data order: read, mapped and CRC-checked. */
    for(i=0,c=0;i<3;i++){memcpy(unit_at(runs[i][0]),split+c,runs[i][1]*ST_HZ_UNIT<bytes-c?runs[i][1]*ST_HZ_UNIT:bytes-c);c+=runs[i][1]*ST_HZ_UNIT;}
    cat_begin(5,2);p=cat_entry(0,4,0x30200,2,bytes,"split");wr(p+20,~crc_step(0,split,bytes));
    cat_entry(1,2,0x30101,129,sizeof(sample),"b");
    cat_run(4,0x30300,1);cat_run(4,0x30190,2);assert(cat_publish(9)==1);
    sink_bytes=0;assert(core_hzfs_get(native,4,sink,0)==1 && sink_bytes==bytes);
    assert(core_hzfs_sector(cat,0,0,&left)==0x30200u<<3 && left==16);
    assert(core_hzfs_sector(cat,0,20,&left)==(0x30300u<<3)+4 && left==4);
    assert(core_hzfs_sector(cat,0,39,&left)==(0x30190u<<3)+15 && left==1);
    assert(!core_hzfs_sector(cat,0,40,&left));
    assert(core_hzfs_sector(cat,1,1030,&left)==(0x30101u<<3)+1030 && left==129*8-1030);
    m=core_hzfs_map(native,cat,0);assert(m && m[0]==0x30200u<<3 && m[1]==16 && m[2]==0x30300u<<3 && m[3]==8 &&
                                    m[4]==0x30190u<<3 && m[5]==16 && !m[6] && !m[7]);fw_free(m);
    alloc_fail=1;assert(!core_hzfs_map(native,cat,0));alloc_fail=0;
    /* Refused: each change below is CRC-valid and must not mount. */
    cat_len-=2*ST_HZ_RUN;wr(cat+0x30,0);cat_run(4,0x30190,2);cat_run(4,0x30300,1);assert(cat_publish(9)==1);  /* another order of the same runs */
    cat_len-=2*ST_HZ_RUN;wr(cat+0x30,0);cat_run(4,0x30300,1);cat_run(4,0x30101,2);assert(cat_publish(9)==ST_HZ_CORRUPT); /* overlaps b */
    cat_len-=2*ST_HZ_RUN;wr(cat+0x30,0);cat_run(4,0x30300,1);cat_run(9,0x30190,2);assert(cat_publish(9)==ST_HZ_CORRUPT); /* no file 9 */
    cat_len-=2*ST_HZ_RUN;wr(cat+0x30,0);cat_run(4,0x30300,1);assert(cat_publish(9)==ST_HZ_CORRUPT);   /* 3 units < 18064 bytes */
    cat_run(4,0x30190,2);cat_run(4,0x30400,1);assert(cat_publish(9)==ST_HZ_CORRUPT);  /* 6 units: more than the record's room */
    cat_len-=ST_HZ_RUN;wr(cat+0x30,2);assert(cat_publish(9)==1);
    wr(cat+0x34,1);assert(cat_publish(9)==ST_HZ_CORRUPT);wr(cat+0x34,0);
    wr(cat+28,0x8000);assert(cat_publish(9)==ST_HZ_CORRUPT);wr(cat+28,5);
    wr(cat+16,ST_HZ_WINDOW);assert(cat_publish(9)==ST_HZ_CORRUPT);wr(cat+16,ST_HZ_UNIT);
    wr(cat+ST_HZ_ENTRIES+64+4,0x300ff);assert(cat_publish(9)==ST_HZ_CORRUPT);wr(cat+ST_HZ_ENTRIES+64+4,0x30101);
    /* 64 runs at most: the entry's and 63 more. */
    cat_begin(2,1);cat_entry(0,1,0x30100,1,64+2*((64*ST_HZ_UNIT-1024-64)/2),"many");
    for(i=1;i<64;i++)cat_run(1,0x30100+2*i,1);assert(cat_publish(3)==1);
    cat_begin(2,1);cat_entry(0,1,0x30100,1,64+2*((65*ST_HZ_UNIT-1024-64)/2),"many");
    for(i=1;i<65;i++)cat_run(1,0x30100+2*i,1);assert(cat_publish(3)==ST_HZ_CORRUPT);
    /* Ids exhausted (next 7fff): put takes the lowest id neither copy uses. */
    cat_begin(0x7fff,2);cat_entry(0,1,0x30100,1,2064,"x");cat_entry(1,3,0x30101,1,2064,"y");
    assert(cat_publish(3)==1);body=split;wr(split+8,1000);
    assert(core_hzfs_put(native,"z",2064,0,source,0,&c)==1 && c==2 && rd(disk[1]+28)==0x7fff);
    cat_begin(0x7fff,1);cat_entry(0,0x7fff,0x30100,1,2064,"x");assert(cat_publish(3)==ST_HZ_CORRUPT);
    /* A version 2 copy beside it (an interrupted migration): its windows are
     * 128 units each and stay reserved. */
    cat_begin(2,1);cat_entry(0,1,0x30100,1,2064,"x");cat_publish(5);
    memset(disk[1],0,ST_HZ_WINDOW);wr(disk[1],0x485a4653);wr(disk[1]+4,2);wr(disk[1]+8,4);wr(disk[1]+12,1);wr(disk[1]+16,ST_HZ_WINDOW);
    wr(disk[1]+20,ST_HZ_DATA);wr(disk[1]+24,0xe90);wr(disk[1]+28,2);wr(disk[1]+44,1);
    p=disk[1]+ST_HZ_ENTRIES;wr(p,1);wr(p+4,0x602);wr(p+8,1);wr(p+12,2064);wr(p+16,1000);strcpy((char *)p+32,"x");
    wr(disk[1]+36,ST_HZ_ENTRIES+68);wr(disk[1]+32,checksum(disk[1],ST_HZ_ENTRIES+68));
    assert(core_hzfs_open(&fs,native)==1 && fs.copy[1] && !fs.best);core_hzfs_close(&fs);
    assert(core_hzfs_put(native,"w",2064,0,source,0,&c)==1 && c==2);
    assert(core_hzfs_open(&fs,native)==1 && core_hzfs_entry(&fs,1,&e)==1 && e.first==0x30180);core_hzfs_close(&fs);
    wr(split+8,9000);body=sample;assert(!live_allocs);
}
static void unit_route(void)
{
    struct info info;u32 out[33],before=writes;u8 h[31]={0};const char *path;
    path="/hz4k/196864";assert(core_high_route(0,&path,out)==1 && *(u8 *)out);
    memcpy(&info,(u8 *)out+8,sizeof(info));
    assert(info.address==0x30100000u && info.id==196864 && info.permissions==6 && info.bytes==ST_HZ_WINDOW);
    info.bytes=ST_HZ_UNIT;assert(!core_sample_write_guard(0,&info,out));
    wr(h+13,8);wr(h+21,196864);wr(h+25,ST_HZ_UNIT);core_high_check_header(out,&info.validate,h);assert(*(u8 *)out);
    wr(h+21,9721);core_high_check_header(out,&info.validate,h);assert(!*(u8 *)out);
    info.address+=ST_HZ_UNIT;assert(core_sample_write_guard(0,&info,out)==1);info.address-=ST_HZ_UNIT;
    info.id=9721;assert(core_sample_write_guard(0,&info,out)==1);info.id=196864;
    info.bytes=(0x3a4000u-0x180800u)*512u+1;assert(core_sample_write_guard(0,&info,out)==1);
    /* The card's last unit: a 4 KiB read, nothing past it. */
    path="/hz4k/477183";assert(core_high_route(0,&path,out)==1);
    memcpy(&info,(u8 *)out+8,sizeof(info));assert(info.bytes==ST_HZ_UNIT && info.permissions==6);
    path="/hz4k/477184";assert(core_high_route(0,&path,out)==1);
    memcpy(&info,(u8 *)out+8,sizeof(info));assert(!info.bytes && info.permissions==2);
    path="/hz4k/196863";assert(!core_high_route(0,&path,out));   /* the catalogue windows */
    path="/hz4k/1048576";assert(!core_high_route(0,&path,out));
    path="/hz4k/0196864";assert(!core_high_route(0,&path,out));
    path="/hz4k/196864x";assert(!core_high_route(0,&path,out));
    path="/hz4k/42949672961";assert(!core_high_route(0,&path,out));
    assert(writes==before);
}
int main(void)
{
    struct st_hzfs fs;struct st_sample_entry e;u32 before,a=0,b=0,i,seq;
    file_guards();
    memset(disk,255,sizeof(disk));disk[1][ST_HZ_WINDOW-1]=0x73;before=writes;
    assert(core_hzfs_ensure(native)==ST_HZ_CORRUPT && writes==before);disk[1][ST_HZ_WINDOW-1]=255;
    read_fail=1;assert(core_hzfs_ensure(native)==ST_HZ_IO && writes==before);read_fail=0;
    alloc_fail=1;assert(core_hzfs_ensure(native)==ST_HZ_MEMORY && writes==before);alloc_fail=0;
    assert(core_hzfs_ensure(native)==1 && writes==before+2);check_count(0);
    assert(rd(disk[0])==0x485a4653 && rd(disk[0]+24)==0xe90);
    /* Shared Python/C golden catalogue CRC. */
    assert(rd(disk[0]+32)==0x1b940a04u);
    before=writes;assert(core_hzfs_ensure(native)==1 && writes==before);
    for(i=0;i<sizeof(sample);i++)sample[i]=(u8)i;
    memset(sample,0,64);wr(sample,0x53414d50);wr(sample+8,(sizeof(sample)-64)/2);
    assert(core_hzfs_put(native,"long",sizeof(sample),123,source,0,&a)==1 && a==1);check_count(1);
    assert(core_hzfs_open(&fs,native)==1);assert(core_hzfs_entry(&fs,0,&e)==1);
    assert(e.first==ST_HZ_DATA && e.blocks==2 && e.bytes==sizeof(sample));core_hzfs_close(&fs);
    assert(core_hzfs_get(native,a,sink,0)==1 && sink_bytes==sizeof(sample));assert(!live_allocs);
    before=writes;assert(core_hzfs_put(native,"long",sizeof(sample),123,source,0,&b)==ST_HZ_EXISTS && writes==before);
    source_fail=1;assert(core_hzfs_put(native,"interrupted",sizeof(sample),0,source,0,&b)==ST_HZ_IO);
    source_fail=0;check_count(1);
    /* Failed catalogue publication leaves the old entry visible. */
    fail_after_write=writes+1;assert(core_hzfs_remove(native,a)==ST_HZ_IO);fail_after_write=0;check_count(1);
    assert(core_hzfs_remove(native,a)==1);check_count(0);
    assert(core_hzfs_put(native,"second",sizeof(sample),0,source,0,&b)==1 && b==2);
    assert(core_hzfs_open(&fs,native)==1);assert(core_hzfs_entry(&fs,0,&e)==1);
    assert(e.first==ST_HZ_DATA+2); /* Deleted entry still reserved by older valid index. */
    core_hzfs_close(&fs);
    sink_bytes=0;disk[4][100]^=1;
    assert(core_hzfs_get(native,b,sink,0)==ST_HZ_CORRUPT && !sink_bytes);disk[4][100]^=1;
    assert(core_hzfs_remove(native,b)==1);check_count(0);
    /* CRC-valid malformed extents cannot be ignored in favour of another copy. */
    assert(core_hzfs_put(native,"bad",sizeof(sample),0,source,0,&b)==1);
    assert(core_hzfs_open(&fs,native)==1);i=fs.best;seq=rd(fs.copy[i]+8);core_hzfs_close(&fs);
    wr(disk[i]+ST_HZ_ENTRIES+4,0x5ff);wr(disk[i]+32,checksum(disk[i],rd(disk[i]+36)));before=writes;
    assert(core_hzfs_ensure(native)==ST_HZ_CORRUPT && writes==before && rd(disk[i]+8)==seq);
    assert(!live_allocs && reads);
    units_v3();unit_route();
    puts("PASS: high-zone format/CRC, streamed put/get, delete, aborted writes, union allocation, corruption, slot 64 and card guards;"
         " version 3: units, runs, map, refused run tables, 64 runs, id reuse, a version 2 copy beside it, /hz4k/<unit>");
    return 0;
}
