/* SPDX-License-Identifier: GPL-2.0-or-later
 * HZFS v1/v2/v3, source implementation. No firmware blobs or runtime patch plans.
 * Sector IO is confined to the high zone. Both valid catalogues reserve data
 * until a new verified catalogue replaces the older one.
 */
#include "hzfs.h"
#include "crc.h"
#include "cold.h"
typedef unsigned int u32;typedef unsigned char u8;
#define CHUNK 4096u
static u32 rd(const u8 *p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static void wr(u8 *p,u32 n){p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;}
static void zero(void *p,u32 n){u8 *q=p;while(n--)*q++=0;}
static void cp(void *d,const void *s,u32 n){u8 *a=d;const u8 *b=s;while(n--)*a++=*b++;}
static int eq(const void *a,const void *b,u32 n)
{const u8 *p=a,*q=b;while(n--)if(*p++!=*q++)return 0;return 1;}
/* zlib.crc32(bytes, 0xffffffff): internal register begins at zero. */
#define crc_step core_crc_update
static u32 checksum(u8 *p,u32 n)
{u32 saved=rd(p+32),c;wr(p+32,0);c=~crc_step(0,p,n);wr(p+32,saved);return c;}
static u32 sectors(const struct st_storage_io *io)
{u32 n=io->sectors();return n>0x800000u?0x800000u:n;}
static u32 windows(const struct st_storage_io *io){return sectors(io)>>10;}
static int transfer(const struct st_storage_io *io,int writing,u32 lba,u32 n,void *p)
{
    u32 card=io->sectors();
    if(lba<(ST_HZ_FIRST<<10) || lba>=0x800000u || !n || (n&511) ||
       n>CHUNK || lba>=card || (n>>9)>card-lba || (n>>9)>0x800000u-lba)return ST_HZ_CAPACITY;
    return (writing?io->write(lba,n,p):io->read(lba,n,p))?ST_HZ_IO:ST_HZ_OK;
}
static const u8 *entry(const u8 *p,u32 i){return p+ST_HZ_ENTRIES+64*i;}
/* Spans: entries' first runs, then version 3's extra runs: (first, length). */
static const u8 *span(const u8 *p,u32 a)
{u32 n=rd(p+12);return a<n?entry(p,a)+4:st_hz_run_record(p,a-n)+4;}
static int compare(const u8 *p,u32 a,u32 b,u32 mode)
{
    const u8 *x=entry(p,a),*y=entry(p,b);u32 i,l,r;
    if(mode==2){l=st_hz_member(p,a);r=st_hz_member(p,b);if(l!=r)return l<r?-1:1;}
    if(mode<2){if(mode){x=span(p,a);y=span(p,b);}l=rd(x);r=rd(y);return l<r?-1:l>r;}
    for(i=32;i<64;i++){if(x[i]!=y[i])return x[i]<y[i]?-1:1;if(!x[i])return 0;}return 0;
}
/* Heapsort a bounded array of entry indices: no recursion or quadratic scan
 * of the maximum-size catalogue during boot. */
static void sift(u32 *a,u32 root,u32 n,const u8 *p,u32 mode)
{
    u32 child,t;while((child=2*root+1)<n){
        if(child+1<n && compare(p,a[child],a[child+1],mode)<0)child++;
        if(compare(p,a[root],a[child],mode)>=0)return;
        t=a[root];a[root]=a[child];a[child]=t;root=child;
    }
}
static void sort(u32 *a,u32 n,const u8 *p,u32 mode)
{u32 i,t;for(i=0;i<n;i++)a[i]=i;for(i=n/2;i;i--)sift(a,i-1,n,p,mode);
 for(i=n;i>1;i--){t=a[0];a[0]=a[i-1];a[i-1]=t;sift(a,0,i-1,p,mode);}}
/* Task-only validation; all pointers are bounded by the checked catalogue
 * length before this traversal. Folders consume no PCM extents or pool IDs. */
static int folders_valid(const u8 *p)
{
    u32 n=rd(p+12),f=st_hz_folder_count(p),i,j,k,parent,depth,next=rd(p+44);
    const u8 *d,*other;
    if(rd(p+4)<2)return 1;
    if(!next)return 0;
    for(i=0;i<f;i++) {
        d=st_hz_folder_record(p,i);
        if(!rd(d) || rd(d)>=32767 || rd(d)>=next || !d[8] || rd(d+40) || rd(d+44))return 0;
        for(k=8;k<40 && d[k];k++)if(d[k]<32 || d[k]=='/' || d[k]=='\\')return 0;
        if((d[8]=='.' && !d[9]) || (d[8]=='.' && d[9]=='.' && !d[10]))return 0;
        for(j=0;j<i;j++) {
            other=st_hz_folder_record(p,j);
            if(rd(d)==rd(other) || (rd(d+4)==rd(other+4) && eq(d+8,other+8,32)))return 0;
        }
        parent=rd(d+4);depth=1;
        while(parent) {
            if(++depth>16 || parent==rd(d))return 0;
            for(j=0;j<f && rd(st_hz_folder_record(p,j))!=parent;j++){}
            if(j==f)return 0;
            parent=rd(st_hz_folder_record(p,j)+4);
        }
    }
    for(i=0;i<n;i++)if((parent=st_hz_member(p,i))) {
        for(j=0;j<f && rd(st_hz_folder_record(p,j))!=parent;j++){}
        if(j==f)return 0;
    }
    return 1;
}
static int valid(const struct st_storage_io *io,u8 *p,u32 length,u32 capacity)
{
    u32 f=st_hz_folder_count(p),version=rd(p+4),count=rd(p+12),next=rd(p+28),n=rd(p+24),i,j,k,id,first,blocks,bytes,frames;
    u32 r=st_hz_runs(p),v3=version==3,data=v3?ST_HZ_DATA_UNIT:ST_HZ_DATA,total,m,c;
    u32 *order;const u8 *e,*prev;
    if(v3)capacity=sectors(io)>>3;
    if(rd(p)!=0x485a4653u || version-1>2 || !rd(p+8) || r>ST_HZ_WINDOW/ST_HZ_RUN ||
       count>ST_HZ_MAX_ENTRIES || f>ST_HZ_MAX_FOLDERS || length>ST_HZ_WINDOW ||
       length!=st_hz_length(version,count,f)+ST_HZ_RUN*r || rd(p+36)!=length ||
       rd(p+16)!=(v3?ST_HZ_UNIT:ST_HZ_WINDOW) || rd(p+20)!=data || (v3 && (next>0x7fff || rd(p+0x34) || rd(p+0x38) || rd(p+0x3c))) ||
       n<=data || n>capacity || !next)return ST_HZ_CORRUPT;  /* load() has checked the CRC */
    if(!folders_valid(p))return ST_HZ_CORRUPT;
    for(i=k=0;i<count;i++){
        e=entry(p,i);id=rd(e);first=rd(e+4);blocks=rd(e+8);bytes=rd(e+12);frames=rd(e+16);
        /* Version 3: the file's extra runs follow, grouped, in entry order. */
        for(total=blocks,j=1;k<r && rd(prev=st_hz_run_record(p,k))==id;j++,k++){
            if(rd(prev+4)<data || rd(prev+4)>=n || !rd(prev+8) || rd(prev+8)>n-rd(prev+4))return ST_HZ_CORRUPT;
            total+=rd(prev+8);
        }
        if(!id || (id>=next && !(v3 && next==0x7fff)) || id>=(v3?0x7fffu:0xffffffffu) || j>ST_HZ_MAX_RUNS ||
           first<data || first>=n || !blocks || blocks>n-first ||
           bytes<64 || frames>(0xffffffffu-64)/2 || bytes!=64+2*frames || !e[32] ||
           (v3?total<(bytes+ST_HZ_UNIT-1)/ST_HZ_UNIT || total>(bytes+1024+ST_HZ_UNIT-1)/ST_HZ_UNIT:
               blocks!=1+(bytes-1)/ST_HZ_WINDOW))return ST_HZ_CORRUPT;
    }
    if(k!=r)return ST_HZ_CORRUPT;
    m=count+r;order=m?io->alloc(4*m):0;if(m && !order)return ST_HZ_MEMORY;
    for(j=0;j<3;j++){
        c=j==1?m:count;sort(order,c,p,j);
        for(i=1;i<c;i++){
            prev=span(p,order[i-1]);e=span(p,order[i]);
            if((j==1 && rd(e)<rd(prev)+rd(prev+4)) ||
               (j!=1 && !compare(p,order[i-1],order[i],j))){io->free(order);return ST_HZ_CORRUPT;}
        }
    }
    if(order)io->free(order);
    for(i=0;i<64;i++)if((id=rd(p+64+4*i))){
        for(j=0;j<count && rd(entry(p,j))!=id;j++){}
        if(j==count)return ST_HZ_CORRUPT;
    }
    return ST_HZ_OK;
}
static int load(const struct st_storage_io *io,u32 k,u32 capacity,u8 **out,u32 *length)
{
    u8 head[512],*p;u32 len,off,bytes;int r;
    *out=0;*length=0;r=transfer(io,0,k<<10,512,head);if(r<0)return r;
    len=rd(head+36);
    if(rd(head)!=0x485a4653u)return ST_HZ_ABSENT;
    /* Validate CRC before classifying a recognizable newer/malformed header.
     * Never silently use a stale copy's allocation map for such metadata. */
    if(len<ST_HZ_ENTRIES || len>ST_HZ_WINDOW)return ST_HZ_CORRUPT;
    bytes=(len+511)&~511u;p=io->alloc(bytes);if(!p)return ST_HZ_MEMORY;
    for(off=0;off<bytes;off+=CHUNK){
        r=transfer(io,0,(k<<10)+(off>>9),bytes-off>CHUNK?CHUNK:bytes-off,p+off);
        if(r<0){io->free(p);return r;}
    }
    if(checksum(p,len)!=rd(p+32)){io->free(p);return ST_HZ_ABSENT;}
    r=valid(io,p,len,capacity);
    if(r!=ST_HZ_OK){io->free(p);return r;}
    *out=p;*length=len;return ST_HZ_OK;
}
void core_hzfs_close(struct st_hzfs *fs)
{u32 i;for(i=0;i<2;i++)if(fs->copy[i]){fs->io->free(fs->copy[i]);fs->copy[i]=0;}}
int core_hzfs_open(struct st_hzfs *fs,const struct st_storage_io *io)
{
    int r;u32 i;zero(fs,sizeof(*fs));fs->io=io;fs->windows=windows(io);
    if(fs->windows<=ST_HZ_DATA)return ST_HZ_CAPACITY;
    for(i=0;i<2;i++){
        r=load(io,ST_HZ_FIRST+i,fs->windows,&fs->copy[i],&fs->length[i]);
        if(r<0){core_hzfs_close(fs);return r;}
    }
    if(!fs->copy[0] && !fs->copy[1])return ST_HZ_ABSENT;
    fs->best=!fs->copy[0] || (fs->copy[1] && rd(fs->copy[1]+8)>rd(fs->copy[0]+8));
    /* Equal sequences must describe exactly the same state. */
    if(fs->copy[0] && fs->copy[1] && rd(fs->copy[0]+8)==rd(fs->copy[1]+8) &&
       (fs->length[0]!=fs->length[1] || !eq(fs->copy[0],fs->copy[1],fs->length[0]))){
        core_hzfs_close(fs);return ST_HZ_CORRUPT;
    }
    return ST_HZ_OK;
}
int core_hzfs_open_windows(struct st_hzfs *fs,const struct st_storage_io *io)
{
    int r=core_hzfs_open(fs,io);u32 i;
    if(r==ST_HZ_OK)for(i=0;i<2;i++)if(fs->copy[i] && rd(fs->copy[i]+4)>=3){core_hzfs_close(fs);return ST_HZ_VERSION;}
    return r;
}
static int write_verify(const struct st_storage_io *io,u32 lba,u8 *p,u32 n)
{
    u8 back[512];u32 off;int r;
    for(off=0;off<n;off+=512){
        r=transfer(io,1,lba+(off>>9),512,p+off);if(r<0)return r;
        r=transfer(io,0,lba+(off>>9),512,back);if(r<0)return r;
        if(!eq(back,p+off,512))return ST_HZ_IO;
    }return ST_HZ_OK;
}
/* A blank zone gets version 1 until Transfer writes version 3 (core 2.18.0:
 * an older Transfer cannot add samples to a version 3 library). */
static int ensure(const struct st_storage_io *io,u32 version)
{
    struct st_hzfs fs;u8 buf[512],*scan;u32 k,off,i;int r=core_hzfs_open(&fs,io);
    if(r==ST_HZ_OK){core_hzfs_close(&fs);return r;}if(r!=ST_HZ_ABSENT)return r;
    /* Scan both COMPLETE index windows before the first write. */
    scan=io->alloc(CHUNK);if(!scan)return ST_HZ_MEMORY;
    for(k=ST_HZ_FIRST;k<ST_HZ_DATA;k++)for(off=0;off<ST_HZ_WINDOW;off+=CHUNK){
        r=transfer(io,0,(k<<10)+(off>>9),CHUNK,scan);if(r<0){io->free(scan);return r;}
        for(i=0;i<CHUNK;i++)if(scan[i]!=0 && scan[i]!=255){io->free(scan);return ST_HZ_CORRUPT;}
    }
    io->free(scan);
    zero(buf,512);wr(buf,0x485a4653);wr(buf+4,version);wr(buf+8,1);
    if(version==3){wr(buf+16,ST_HZ_UNIT);wr(buf+20,ST_HZ_DATA_UNIT);wr(buf+24,sectors(io)>>3);wr(buf+44,1);}
    else{wr(buf+16,ST_HZ_WINDOW);wr(buf+20,ST_HZ_DATA);wr(buf+24,windows(io));}
    wr(buf+28,1);wr(buf+36,ST_HZ_ENTRIES);wr(buf+32,checksum(buf,ST_HZ_ENTRIES));
    for(k=ST_HZ_FIRST;k<ST_HZ_DATA;k++){
        r=write_verify(io,k<<10,buf,512);if(r<0)return r;
    }return ST_HZ_OK;
}
int core_hzfs_ensure(const struct st_storage_io *io){return ensure(io,1);}
u32 core_hzfs_count(const struct st_hzfs *fs){return rd(fs->copy[fs->best]+12);}
u32 core_hzfs_sector(const u8 *p,u32 i,u32 s,u32 *left)
{
    const u8 *e=entry(p,i),*x=e+4;u32 k=0,r=st_hz_runs(p),shift=rd(p+4)==3?3:10,len;
    while(s>=(len=rd(x+4)<<shift)){
        s-=len;
        while(k<r && rd(st_hz_run_record(p,k))!=rd(e))k++;
        if(k==r)return 0;
        x=st_hz_run_record(p,k++)+4;
    }
    *left=len-s;return (rd(x)<<shift)+s;
}
u32 *core_hzfs_map(const struct st_storage_io *io,const u8 *p,u32 i)
{
    u32 *m=0,n,s,left,lba,pass;
    for(pass=0;pass<2;pass++){
        for(n=s=0;(lba=core_hzfs_sector(p,i,s,&left));n+=2,s+=left)if(m){m[n]=lba;m[n+1]=left;}
        if(m){m[n]=m[n+1]=0;break;}
        if(!(m=io->alloc(4*n+8)))return 0;
    }
    return m;
}
int core_hzfs_entry(const struct st_hzfs *fs,u32 n,struct st_sample_entry *out)
{
    const u8 *e;if(n>=core_hzfs_count(fs))return ST_HZ_NOT_FOUND;
    e=entry(fs->copy[fs->best],n);
    out->id=rd(e);out->first=rd(e+4);out->blocks=rd(e+8);out->bytes=rd(e+12);
    out->frames=rd(e+16);out->crc=rd(e+20);out->created=rd(e+24);out->flags=rd(e+28);
    cp(out->name,e+32,32);out->name[32]=0;return ST_HZ_OK;
}
static u32 find(const struct st_hzfs *fs,u32 id)
{u32 i,n=core_hzfs_count(fs);for(i=0;i<n && rd(entry(fs->copy[fs->best],i))!=id;i++){}return i;}
static int samp(const u8 *p,u32 bytes)
{return rd(p)==0x53414d50u && bytes>=64 && rd(p+8)==(bytes-64)/2 && !(bytes&1);}
#ifdef CORE_HZFS_WRITER
/* Host tests only (core 2.18.0). The device never writes the catalogue in the
 * core: Transfer and the SDK do (and allocate, version 3), the Recorder its
 * takes. These build test libraries of any version. */
int core_hzfs_ensure_version(const struct st_storage_io *io,u32 version){return ensure(io,version);}
static int commit(struct st_hzfs *fs,u8 *p,u32 len)
{
    u32 seq=rd(fs->copy[fs->best]+8),target=1-fs->best;
    if(seq==0xffffffffu)return ST_HZ_FULL;
    wr(p+8,seq+1);wr(p+36,len);wr(p+32,checksum(p,len));
    return write_verify(fs->io,(ST_HZ_FIRST+target)<<10,p,(len+511)&~511u);
}
int core_hzfs_remove(const struct st_storage_io *io,u32 id)
{
    struct st_hzfs fs;u8 *p,*next;const u8 *x;u32 i,n,k,at,f,v,src,len;int r=core_hzfs_open(&fs,io);if(r!=1)return r;
    n=core_hzfs_count(&fs);i=find(&fs,id);if(i==n){r=ST_HZ_NOT_FOUND;goto done;}
    p=fs.copy[fs.best];v=rd(p+4);f=st_hz_folder_count(p);len=fs.length[fs.best];
    next=io->alloc((len+511)&~511u);if(!next){r=ST_HZ_MEMORY;goto done;}
    zero(next,(len+511)&~511u);cp(next,p,ST_HZ_ENTRIES+64*i);
    cp(next+ST_HZ_ENTRIES+64*i,entry(p,i+1),64*(n-i-1));at=ST_HZ_ENTRIES+64*(n-1);
    if(v>=2){
        src=ST_HZ_ENTRIES+64*n;
        cp(next+at,p+src,4*i);cp(next+at+4*i,p+src+4*(i+1),4*(n-i-1));at+=4*(n-1);
        cp(next+at,p+src+4*n,ST_HZ_FOLDER_BYTES*f);at+=ST_HZ_FOLDER_BYTES*f;
    }
    for(k=0;k<st_hz_runs(p);k++){
        x=st_hz_run_record(p,k);
        if(rd(x)!=id){cp(next+at,x,ST_HZ_RUN);at+=ST_HZ_RUN;}else wr(next+0x30,rd(next+0x30)-1);
    }
    wr(next+12,n-1);
    for(i=0;i<64;i++)if(rd(next+64+4*i)==id)wr(next+64+4*i,0);
    r=commit(&fs,next,at);io->free(next);
done:core_hzfs_close(&fs);return r;
}
/* Version 3: next id until 7fff, then the lowest id neither copy uses. */
static u32 new_id(const struct st_hzfs *fs)
{
    const u8 *p=fs->copy[fs->best];u32 id=rd(p+28),k,j;
    if(rd(p+4)!=3 || id<0x7fff)return id;
    for(id=1;id<0x7fff;id++){
        for(k=0;k<2;k++)if(fs->copy[k]){for(j=0;j<rd(fs->copy[k]+12) && rd(entry(fs->copy[k],j))!=id;j++){}if(j<rd(fs->copy[k]+12))break;}
        if(k==2)return id;
    }
    return 0xffffffffu;
}
int core_hzfs_put(const struct st_storage_io *io,const char *name,u32 bytes,u32 created,
                  st_sample_stream source,void *opaque,u32 *id_out)
{
    struct st_hzfs fs;u8 *index=0,*buf=0,*back=0,*e;const u8 *old,*x;
    u32 n,len,i,j,k,first,blocks,limit,off,take,physical,again,end,lo,c=0,name_len=0,id,v,shift,grow,scale,total;
    int r;
    if(!name || !source || !id_out || bytes<64 || (bytes&1))return ST_HZ_ARGUMENT;
    while(name[name_len] && name_len<33)name_len++;
    if(!name_len || name_len>32)return ST_HZ_ARGUMENT;
    r=core_hzfs_ensure(io);if(r!=1)return r;r=core_hzfs_open(&fs,io);if(r!=1)return r;
    old=fs.copy[fs.best];len=fs.length[fs.best];n=core_hzfs_count(&fs);limit=rd(old+24);v=rd(old+4);
    id=new_id(&fs);shift=v==3?3:10;grow=v>=2?68u:64u;first=v==3?ST_HZ_DATA_UNIT:ST_HZ_DATA;
    if(len>ST_HZ_WINDOW-grow || n==ST_HZ_MAX_ENTRIES || id==0xffffffffu || rd(old+8)==0xffffffffu){r=ST_HZ_FULL;goto done;}
    for(i=0;i<n;i++){
        e=(u8 *)entry(old,i);for(j=0;j<32 && e[32+j] && j<name_len && e[32+j]==(u8)name[j];j++){}
        if(!st_hz_member(old,i) && j==name_len && (j==32 || !e[32+j])){r=ST_HZ_EXISTS;goto done;}
    }
    /* Version 3 keeps room for the WAV1 record; one run here. */
    blocks=v==3?(bytes+1024+ST_HZ_UNIT-1)/ST_HZ_UNIT:1+(bytes-1)/ST_HZ_WINDOW;
    /* First fit over the union of both copies' runs, in this version's unit. */
    do{
        again=0;if(first>=limit || blocks>limit-first){r=ST_HZ_FULL;goto done;}
        for(k=0;k<2;k++)if(fs.copy[k]){
            scale=v==3 && rd(fs.copy[k]+4)<3?128u:1u;
            for(i=0;i<rd(fs.copy[k]+12)+st_hz_runs(fs.copy[k]);i++){
                x=span(fs.copy[k],i);lo=rd(x)*scale;end=lo+rd(x+4)*scale;
                if(first<end && lo<first+blocks){first=end;again=1;}
            }
        }
    }while(again);
    index=io->alloc((len+grow+511)&~511u);buf=io->alloc(CHUNK);back=io->alloc(CHUNK);
    if(!index || !buf || !back){r=ST_HZ_MEMORY;goto done;}
    zero(index,(len+grow+511)&~511u);cp(index,old,ST_HZ_ENTRIES+64*n);
    if(v>=2){
        cp(index+ST_HZ_ENTRIES+64*(n+1),old+ST_HZ_ENTRIES+64*n,4*n);
        cp(index+ST_HZ_ENTRIES+68*(n+1),old+ST_HZ_ENTRIES+68*n,len-(ST_HZ_ENTRIES+68*n));
    }
    /* Version 3: the body, then zeros to the end of its units. */
    total=v==3?blocks*ST_HZ_UNIT:bytes;
    for(off=0;off<total;off+=take){
        take=total-off>CHUNK?CHUNK:total-off;physical=(take+511)&~511u;zero(buf,physical);
        if(off<bytes && source(opaque,off,bytes-off<take?bytes-off:take,buf)){r=ST_HZ_IO;goto done;}
        if(!off && !samp(buf,bytes)){r=ST_HZ_ARGUMENT;goto done;}
        r=transfer(io,1,(first<<shift)+(off>>9),physical,buf);if(r<0)goto done;
        if(off<bytes)c=crc_step(c,buf,bytes-off<take?bytes-off:take);
    }
    /* Full readback compared with the original source before publication. */
    for(off=0;off<bytes;off+=take){
        take=bytes-off>CHUNK?CHUNK:bytes-off;physical=(take+511)&~511u;
        r=transfer(io,0,(first<<shift)+(off>>9),physical,back);if(r<0)goto done;
        if(source(opaque,off,take,buf) || !eq(buf,back,take)){r=ST_HZ_IO;goto done;}
    }
    e=index+ST_HZ_ENTRIES+64*n;wr(e,id);wr(e+4,first);wr(e+8,blocks);wr(e+12,bytes);wr(e+16,(bytes-64)/2);
    wr(e+20,~c);wr(e+24,created);cp(e+32,name,name_len);wr(index+12,n+1);
    if(id==rd(old+28))wr(index+28,id+1);
    r=commit(&fs,index,len+grow);if(r==1)*id_out=id;
done:if(index)io->free(index);if(buf)io->free(buf);if(back)io->free(back);core_hzfs_close(&fs);return r;
}
#endif
int core_hzfs_get(const struct st_storage_io *io,u32 id,st_sample_stream sink,void *opaque)
{
    struct st_hzfs fs;u8 *buf=0;const u8 *e;u32 i,pass,bytes,off,take,c=0,left;int r;
    if(!sink)return ST_HZ_ARGUMENT;r=core_hzfs_open(&fs,io);if(r!=1)return r;
    i=find(&fs,id);if(i==core_hzfs_count(&fs)){r=ST_HZ_NOT_FOUND;goto done;}
    e=entry(fs.copy[fs.best],i);bytes=rd(e+12);
    buf=io->alloc(CHUNK);if(!buf){r=ST_HZ_MEMORY;goto done;}
    for(pass=0;pass<2;pass++){
        for(off=0;off<bytes;off+=take){
            take=bytes-off>CHUNK?CHUNK:bytes-off;
            /* CHUNK never crosses a run: runs are whole units or windows. */
            r=transfer(io,0,core_hzfs_sector(fs.copy[fs.best],i,off>>9,&left),(take+511)&~511u,buf);if(r<0)goto done;
            if(!off && !samp(buf,bytes)){r=ST_HZ_CORRUPT;goto done;}
            if(!pass)c=crc_step(c,buf,take);else if(sink(opaque,off,take,buf)){r=ST_HZ_IO;goto done;}
        }
        if(!pass && ~c!=rd(e+20)){r=ST_HZ_CORRUPT;goto done;}
    }r=ST_HZ_OK;
done:if(buf)io->free(buf);core_hzfs_close(&fs);return r;
}
