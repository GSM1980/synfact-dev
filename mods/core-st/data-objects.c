/* SPDX-License-Identifier: GPL-2.0-or-later
 * Host API 29: modules' own Data objects (syntakt/data.h). The core builds
 * the native descriptor as for /samples high windows (high-storage.c): type 8,
 * a header check before any body IO (validate), the destination again at the
 * writer (ev_fs_write), and a completion (ev_fs_written) the module may turn
 * into a failed close. Up to four providers, asked in order.
 * A writable descriptor carries what the checks need in its own captures:
 * validate.data the id, written.data the capacity and (bits 30..31) the
 * provider. No table: a stale descriptor checks against itself.
 */
#include <syntakt/data.h>
#include <syntakt/high-ram.h>
#include "file-info.h"
#include "cold.h"
extern u32 fw_empty_string[];
extern void fw_info_copy(void *,const void *),fw_string_ctor(void *,const char *,void *),core_fn_manager(void);
extern void fw_string_assign(void *,const char *);
extern void core_data_validate(void);
void core_data_written(const struct fn *,const u8 *);
static const struct st_data_provider *providers[4];
static const char refused[]="Mod object refused";   /* one message: the transfer's own error */
static void zero(void *p,u32 n){u8 *q=p;while(n--)*q++=0;}
static u32 rd(const u8 *p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static void error(void *out,const char *s,u32 n)
{u8 a=0;zero(out,n);fw_string_ctor((u8 *)out+4,s,&a);}
static void ok(void *out){u8 *x=out;zero(out,8);x[0]=1;*(void **)(x+4)=fw_empty_string;}
int core_data_provider_set(const struct st_data_provider *p)
{
    u32 i;
    if(!p || !p->route)return 0;
    for(i=0;i<4;i++)if(!providers[i] || providers[i]==p){providers[i]=p;return 1;}
    return 0;
}
/* Inside its zone: RAM (read only) in high RAM; eMMC sector-aligned in the mods' zone. */
static int placed(u32 kind,u32 address,u32 n)
{
    if(kind==ST_DATA_RAM)return address>=ST_HIGH_RAM && address<=ST_HIGH_RAM_END && n<=ST_HIGH_RAM_END-address;
    return kind==ST_DATA_EMMC && !(address&511u) && address>=ST_DATA_EMMC_FIRST &&
           address<=ST_DATA_EMMC_END && n<=ST_DATA_EMMC_END-address;
}
int core_data_route(void *router,const char *const *path,void *out)
{
    struct st_data_object o;struct info info;u32 i;(void)router;
    if(!path || !*path || (*path)[0]!='/')return 0;
    for(i=0;i<4;i++){zero(&o,sizeof o);if(providers[i] && providers[i]->route(*path,&o))break;}
    if(i==4)return 0;
    if(!o.bytes && !o.capacity){error(out,refused,0x84);return 1;}
    if(o.capacity>=0x40000000u || (o.capacity && o.kind!=ST_DATA_EMMC) ||
       !placed(o.kind,o.address,o.bytes>o.capacity?o.bytes:o.capacity)){error(out,refused,0x84);return 1;}
    zero(&info,sizeof(info));info.type=8;info.kind=o.kind;
    info.permissions=(unsigned short)((o.bytes?2u:0u)|(o.capacity?4u:0u));
    info.address=o.address;info.bytes=o.bytes; /* a write takes its header's length */
    info.id=o.id;info.tag=0xffffffffu;
    if(o.capacity){
        info.validate.data=o.id;info.validate.manager=core_fn_manager;info.validate.invoke=core_data_validate;
        info.written.data=o.capacity|i<<30;info.written.manager=core_fn_manager;info.written.invoke=core_data_written;
    }
    ok(out);fw_info_copy((u8 *)out+8,&info);return 1;
}
/* The header, before any body IO: type 8 and this descriptor's id. The
 * length is checked at the writer, against the capacity. */
void core_data_check_header(void *out,const struct fn *fn,const u8 *h)
{
    if(!h || rd(h+13)!=8 || rd(h+21)!=fn->data || !rd(h+25)){error(out,refused,12);return;}
    zero(out,12);ok(out);((u8 *)out)[8]=1;
}
/* Native DataWriteClose calls its completion only with this capture present. */
void core_data_written(const struct fn *fn,const u8 *header){(void)fn;(void)header;}
/* At the writer, the header length is in info->bytes: within the capacity and the zone. */
int core_data_write(void *router,const struct info *info,void *out)
{
    u32 cap=info->written.data&0x3fffffffu;(void)router;
    if(info->validate.manager!=(void *)core_fn_manager || info->validate.invoke!=(void *)core_data_validate)return 0;
    if(info->type!=8 || info->id!=info->validate.data || info->written.invoke!=(void *)core_data_written ||
       !info->bytes || info->bytes>cap || !placed(info->kind,info->address,cap)){
        error(out,refused,16);return 1;
    }
    return 0;                           /* the stock bounded SafeMmcStreamWriter */
}
void core_data_finish(const struct fn *fn,const u8 *header,void *status)
{
    const struct st_data_provider *p;
    if(fn->manager!=(void *)core_fn_manager || fn->invoke!=(void *)core_data_written || !header || !*(u8 *)status)return;
    p=providers[fn->data>>30];
    if(!p || !p->written || p->written(rd(header+21),rd(header+25))){
        *(u8 *)status=0;fw_string_assign((u8 *)status+4,refused);
    }
}
