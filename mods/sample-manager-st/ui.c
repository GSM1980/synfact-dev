/* SPDX-License-Identifier: GPL-2.0-or-later
 * Native three-pane project sample manager. Owned views/captures only;
 * the task streams audition PCM and the MAIN mix event consumes it.
 */
#include <syntakt/sample-pool.h>


#include <syntakt/mix.h>
typedef unsigned int u32;typedef int s32;typedef unsigned short u16;typedef unsigned char u8;
#define DATA
extern void *fw_malloc(u32);extern void fw_free(void *);
extern int fw_mmc_read(u32,u32,void *);
#ifndef MALLOC
#define MALLOC fw_malloc
#endif
#ifndef FREE
#define FREE fw_free
#endif
#ifndef MMC_READ
#define MMC_READ fw_mmc_read
#endif
#ifndef SLOT_READ
#define SLOT_READ ((s32 (*)(u32,void *,void *,u32,u32))0x401133ceu)
#endif
#ifndef MMCFS
#define MMCFS ((u8 *(*)(void))0x4016f292u)
#endif
#ifndef QSTR_ASSIGN
#define QSTR_ASSIGN ((void (*)(void *,const char *))0x401be0ceu)
#endif
#define WORKING_PROJECT ((u8 *)0x40653514u)
#define SLOTS 128u
#define STOCK_SLOTS CORE_POOL_STOCK_SLOTS
#define HZ_FLAG 0x8000u
#define HZ_BLOCK_SECTORS 1024u
#define HZ_ENTRIES 0x140u
#define HZ_ENTRY 64u
/* Waveform glyph in native column format, expressed entirely as C data. */
#define SAMPLE_MENU_ICON_COLUMNS {0,0x7fc00000u,0,0x1f000000u,0,0x0e000000u,0,0x04000000u,0,0x04000000u,0,0}
#define SAMPLE_MENU_ICON_MASK {0xffe00000u,0xffe00000u,0xffe00000u,0xffe00000u,0xffe00000u,0xffe00000u,0xffe00000u,0xffe00000u,0xffe00000u,0xffe00000u,0xffe00000u,0xffe00000u}
static u16 st_pool_now[SLOTS];
static u32 be32(const void *data){const u8 *p=data;return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static u32 be16(const u8 *p){return (u32)p[0]<<8|p[1];}
static void put32(u8 *p,u32 v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
#define crc_update core_crc_update
static int heap_ok(const void *p){return (u32)p>=0x40000000u;}
static void name_copy(char *d,const u8 *s,u32 n){u32 i;for(i=0;i<n && s[i];i++)d[i]=s[i]>=32 && s[i]<127?s[i]:'?';d[i]=0;}
static int st_pool_read(const u8 *p,u16 *entries){int valid=core_pool_valid(p);core_pool_read(p,entries);return valid;}
#define st_pool_write core_pool_write
#define st_pool_live_ready core_pool_ready
#ifndef MANAGER_SERVICES
s32 st_pool_live_sync(const u16 *before);
extern s32 manager_preview(u32);
extern void manager_refill(void),manager_preview_release(void);
#endif
static const u8 *hz_find(const u8 *index,u32 length,u32 id)
{u32 i;const u8 *e;if(!index || length<ST_HZ_ENTRIES || !id || id>32767)return 0;
 for(i=0;i<be32(index+12);i++){e=index+ST_HZ_ENTRIES+64*i;if(be32(e)==id)return e;}return 0;}
static u8 *hz_load(u32 *length)
{struct st_hzfs fs;u8 *p;*length=0;if(core_hzfs_open(&fs,&core_hzfs_native_io)!=1)return 0;
 p=fs.copy[fs.best];*length=fs.length[fs.best];fs.copy[fs.best]=0;core_hzfs_close(&fs);return p;}
#ifndef UI_LIST_INIT
#define UI_LIST_INIT ((void (*)(void *,const char *,u32,s32,s32,s32,s32,u32,u32))0x400f53e0u)
#endif
#ifndef UI_ITEM_INIT
#define UI_ITEM_INIT ((void (*)(void *,void *,void *,void *,void *,s32,u32))0x400fa84cu)
#endif
#ifndef UI_LIST_CLEAR
#define UI_LIST_CLEAR ((void (*)(void *))0x400fa1a4u)
#endif
#ifndef UI_LIST_SELECT
#define UI_LIST_SELECT ((void (*)(void *,u32,u32))0x400f9d4cu)
#endif
#ifndef UI_THREE_INIT
#define UI_THREE_INIT ((void (*)(void *,const char *,u32,u32,u32,u32))0x400fad82u)
#endif
#ifndef UI_THREE_FOCUS
#define UI_THREE_FOCUS ((void (*)(void *,void *))0x400fad38u)
#endif
#ifndef UI_THREE_DTOR
#define UI_THREE_DTOR ((void (*)(void *))0x40184fc0u)
#endif
#ifndef UI_LIST_DTOR
#define UI_LIST_DTOR ((void (*)(void *))0x40184ebeu)
#endif
#ifndef UI_PUSH
#define UI_PUSH ((u32 (*)(void *,void *,u32))0x40100d86u)
#endif
#ifndef UI_DROP
#define UI_DROP ((void (*)(void *))0x4016dfacu)
#endif
#ifndef UI_CLOSE
#define UI_CLOSE ((void (*)(void *))0x400ffec6u)
#endif
#ifndef UI_DIRTY
#define UI_DIRTY ((void (*)(void *))0x400ffe22u)
#endif
#ifndef UI_OPAQUE
#define UI_OPAQUE ((void (*)(void *,u32))0x400ffcb8u)
#endif
#ifndef QSTR_INIT
#define QSTR_INIT ((void *(*)(void *,const char *,void *))0x401bf31eu)
#endif
#ifndef UI_FONT
#define UI_FONT ((void *(*)(void *))0x400f9478u)
#define UI_TEXT ((void (*)(void *,void *,s32,s32,u32,const char *))0x400f8b68u)
#define UI_FILL ((void (*)(void *,s32,s32,s32,s32,u32))0x400f7fb6u)
#define UI_NATIVE_DRAW ((void (*)(void *,void *))0x400faa2eu)
#endif
#ifndef UI_ROOT
#define UI_ROOT (*(u8 *volatile *)0x444e2334u)
#endif
#define PREVIEW_CHUNK 0x8000u
#define PREVIEW_FRAMES (2*PREVIEW_CHUNK)
#ifndef MAIN_BUS
#define MAIN_BUS ((s32 *)ST_PREVIEW_BUS)
#endif

enum { ROW_OPEN, ROW_VIEW, ROW_APPLY, ROW_FILE, ROW_SLOT, ROW_EMPTY };
struct row_capture { u32 kind, code; u8 *menu; };
struct fn_capture { void *data; u32 reserved; void *manager, *invoke; };
static u8 *ui_view DATA = 0;
static u8 *ui_manager DATA = 0;
static u8 *ui_index DATA = 0;
static u32 ui_index_len DATA = 0, ui_mode DATA = 0, ui_count DATA = 0;
static u16 *ui_codes DATA = 0;
static u32 ui_folder DATA=0;
#define UI_PARENT_FOLDER 0x7fffu
static u32 library_folder(u32 code){return code && !(code&HZ_FLAG);}

static int library_name_before(const u8 *names,u32 stride,u16 a,u16 b)
{
    const u8 *left=names+stride*a,*right=names+stride*b;
    for(u32 i=0;i<32;i++) {
        u32 x=left[i],y=right[i];
        if(x>='A' && x<='Z')x+='a'-'A';
        if(y>='A' && y<='Z')y+='a'-'A';
        if(x!=y)return x<y;
        if(!x)break;
    }
    return a<b;  /* retain catalogue order for equivalent names */
}

static void library_sift(u16 *rows,u32 root,u32 count,const u8 *names,u32 stride)
{
    u32 child;
    while((child=2*root+1)<count) {
        if(child+1<count && library_name_before(names,stride,rows[child],rows[child+1]))child++;
        if(!library_name_before(names,stride,rows[root],rows[child]))break;
        u16 row=rows[root];rows[root]=rows[child];rows[child]=row;
        root=child;
    }
}

/* Sort catalogue indices in place so each comparison reads names directly.
 * Restore the real folder/sample IDs before the list builds its actions. */
static void library_sort(u16 *rows,u32 count,const u8 *entries,u32 stride,u32 name_offset,u32 flag)
{
    const u8 *names=entries+name_offset;
    for(u32 i=count/2;i;i--)library_sift(rows,i-1,count,names,stride);
    for(u32 i=count;i>1;i--) {
        u16 row=rows[0];rows[0]=rows[i-1];rows[i-1]=row;
        library_sift(rows,0,i-1,names,stride);
    }
    for(u32 i=0;i<count;i++)rows[i]=(u16)(flag|be32(entries+stride*rows[i]));
}

static void library_list(void)
{
    u32 i,first,n=ui_index?be32(ui_index+12):0,f=ui_index?st_hz_folder_count(ui_index):0;
    const u8 *e;ui_count=0;
    if(!ui_codes)return;
    if(ui_folder)ui_codes[ui_count++]=UI_PARENT_FOLDER;
    first=ui_count;
    for(i=0;i<f;i++){
        e=st_hz_folder_record(ui_index,i);
        if(be32(e+4)==ui_folder)ui_codes[ui_count++]=(u16)i;
    }
    if(ui_count>first)
        library_sort(ui_codes+first,ui_count-first,st_hz_folder_record(ui_index,0),ST_HZ_FOLDER_BYTES,8,0);
    first=ui_count;
    for(i=0;i<n;i++){
        e=ui_index+ST_HZ_ENTRIES+ST_HZ_ENTRY*i;
        if(st_hz_member(ui_index,i)==ui_folder && be32(e) && be32(e)<32768 && be32(e+16))
            ui_codes[ui_count++]=(u16)i;
    }
    if(ui_count>first)
        library_sort(ui_codes+first,ui_count-first,ui_index+ST_HZ_ENTRIES,ST_HZ_ENTRY,32,HZ_FLAG);
}
static u8 *ui_selected DATA = 0;
static u8 ui_pool_selected[SLOTS] DATA = {0};
static u32 ui_table[45] DATA = {1};
static u32 ui_view_table[19] DATA = {1};
static char ui_status[40] DATA = "YES ADD  FUNC+NO REMOVE";
static u32 ui_combo_keys DATA = 0;
static u32 ui_yes_down DATA = 0;
/* Set by a FUNC+YES audition of a sample: FUNC+UP/DOWN then step one row,
 * so DOWN, YES, DOWN, YES auditions neighbours under one FUNC hold. A FUNC
 * press or release (key 1, not a repeat) restores the eight-row step. */
static u32 ui_fine_step DATA = 0;
static u32 ui_loading DATA = 0, ui_progress_done DATA = 0, ui_progress_total DATA = 0;
static u32 ui_progress_count DATA = 0, ui_progress_percent DATA = 101;
static char ui_progress_label[40] DATA = {0};
static struct st_pool_memory ui_memory DATA = {0};

u32 st_pool_ui_report[8] DATA = {0};

static void text_set(char *dst,const char *src,u32 max)
{
    u32 i; for(i=0;i<max && src[i];i++) dst[i]=src[i]; dst[i]=0;
}
static void number3(char *dst,u32 n)
{
    dst[0]='0'+(n/100)%10; dst[1]='0'+(n/10)%10; dst[2]='0'+n%10;
}
/* Display MiB as MB, with two decimals, without floating point or bytes*100
 * overflow for the expanded AUDIO pool. Return the trailing NUL. */
static char *memory_mb(char *dst,u32 bytes)
{
    char digits[10];u32 n=bytes>>20,frac=((bytes&0xfffffu)*100u+0x80000u)>>20,k=0;
    if(frac==100){n++;frac=0;}
    do{digits[k++]='0'+n%10;n/=10;}while(n);
    while(k)*dst++=digits[--k];
    *dst++='.';*dst++='0'+frac/10;*dst++='0'+frac%10;*dst=0;return dst;
}
static void memory_refresh(void){core_pool_memory(&ui_memory);}
/* Native ASCII font metrics (400f9482/400f9584): inter-glyph gap of one
 * pixel, optional signed width table at +8. No QString allocation in draw. */
static u32 text_width(const void *font,const char *s)
{
    const u32 *f=font;const signed char *widths=(const signed char *)f[2];u32 w=0;
    while(*s){u32 c=(u8)*s++;if(w)w++;w+=widths && widths[c]?widths[c]:f[0];}return w;
}
static u32 row_width(void){return *(u32 *)(ui_view+0x1a0)-13u;}
static u32 row_size(const struct row_capture *c,char *s)
{
    const u8 *e;u32 bytes,code;
    if(c->kind==ROW_SLOT){
        st_pool_read(WORKING_PROJECT,st_pool_now);if(!st_pool_now[c->code])return 0;
        bytes=ui_memory.bytes[c->code];
    }else if(c->kind==ROW_FILE){
        code=ui_codes[c->code];if(library_folder(code))return 0;
        e=hz_find(ui_index,ui_index_len,code&~HZ_FLAG);if(!e)return 0;
        bytes=be32(e+16);if(bytes>0x7fffffffu)return 0;bytes*=2;
    }else return 0;
    text_set(memory_mb(s,bytes),"MB",2);return 1;
}
static void row_truncate(char *text,const struct row_capture *c)
{
    char size[16];void *font;u32 n=0,limit;
    if(!ui_view || !row_size(c,size))return;
    font=UI_FONT(ui_view+0x94);limit=row_width()-text_width(font,size)-3;
    if(text_width(font,text)<=limit)return;
    while(text[n])n++;
    /* Keep the slot prefix; shorten only the sample name. */
    do{if(n>4)n--;text_set(text+n,"...",3);}while(n>4 && text_width(font,text)>limit);
}
static void row_name(char *text,u32 code);
static void preview_stop(void);
static void ui_redraw(void)
{
    if(ui_view) UI_DIRTY(ui_view+0x38);
}
static void ui_message(const char *s)
{
    text_set(ui_status,s,39);
    if(ui_view) QSTR_ASSIGN(ui_view+0x1BC,s);
    ui_redraw();
}
static u32 code_slot(u32 code)
{
    u32 i; st_pool_read(WORKING_PROJECT,st_pool_now);
    for(i=0;i<SLOTS;i++) if(st_pool_now[i]==code && code) return i+1;
    return 0;
}

/* Live edits publish descriptors only after AUDIO confirms the PCM transfer. */
s32 st_pool_ui_add(u32 code)
{
    u32 i,j;u16 before[SLOTS];s32 result;
    if(!st_pool_live_ready()) { ui_message("AUDIO NOT READY");return -4; }
    if(!(code&HZ_FLAG) || !ui_index || !hz_find(ui_index,ui_index_len,code&~HZ_FLAG)) {
        ui_message("SAMPLE MISSING"); return -1;
    }
    if(code_slot(code)) { ui_message("ALREADY IN POOL"); return -2; }
    for(j=0;j<SLOTS;j++) before[j]=st_pool_now[j];
    for(i=STOCK_SLOTS;i<SLOTS;i++) if(!st_pool_now[i]) {
        st_pool_now[i]=(u16)code; st_pool_write(WORKING_PROJECT,st_pool_now);
        preview_stop();result=st_pool_live_sync(before);memory_refresh();
        if(result!=1) { ui_message(result==-6?"AUDIO FULL":"LOAD FAILED");return result; }
        st_pool_ui_report[1]++; ui_message("ADDED - SAVE PROJECT"); return (s32)i+1;
    }
    ui_message("POOL FULL (65-128)"); return -3;
}
s32 st_pool_ui_remove(u32 slot)
{
    u32 j;u16 before[SLOTS];s32 result;
    if(slot>=SLOTS) return -1;
    if(slot<STOCK_SLOTS) { ui_message("STOCK SLOT PROTECTED");return -1; }
    if(!st_pool_live_ready()) { ui_message("AUDIO NOT READY");return -4; }
    st_pool_read(WORKING_PROJECT,st_pool_now);
    if(!st_pool_now[slot]) { ui_message("SLOT EMPTY"); return 0; }
    for(j=0;j<SLOTS;j++) before[j]=st_pool_now[j];
    st_pool_now[slot]=0; st_pool_write(WORKING_PROJECT,st_pool_now);
    preview_stop();result=st_pool_live_sync(before);memory_refresh();
    if(result!=1) { ui_message("REMOVE FAILED");return result; }
    st_pool_ui_report[2]++; ui_message("REMOVED - SAVE PROJECT"); return 1;
}

static void preview_stop(void){st_pool_preview_stop();}
/* +0x1c is the native last opaque view, maintained by 40100ade.
 * Transparent hints above it must not disable audition. A newer opaque dialog
 * still owns input and stops preview. The native dispatcher visits overlays. */
static u32 ui_foreground(void)
{
    u8 *node;
    if(!ui_view || !ui_manager || ui_view[0x68]) return 0;
    node=*(u8 **)(ui_manager+0x1C);
    return node && node!=ui_manager+0x14 && *(u8 **)(node+8)==ui_view+0x38;
}

/* Paint through the same bitmap/view-stack path as the native App repaint.
 * Do not call the App maintenance loop: its idle counter is time based.
 * The native framebuffer cursor must be updated after each LCD buffer swap. */
void st_pool_ui_draw(u8 *iface,void *ctx)
{
    u32 width,i,n,limit;void *font;char memory[32],status[44],*p;
    UI_NATIVE_DRAW(iface-0x38,ctx);
    font=UI_FONT(ui_view+0x94);
    /* 128-pixel LCD: a two-line right-hand block keeps the full title and
     * Project MEM readable. Native lists reserve six rows below y=49. */
    UI_FILL(ctx,0,49,127,63,0);
    UI_TEXT(ctx,font,2,58,0xffffffffu,"SAMPLE MANAGER");
    UI_TEXT(ctx,font,126-text_width(font,"Project MEM"),58,0xffffffffu,"Project MEM");
    memory[0]='(';p=memory_mb(memory+1,ui_memory.used);*p++='/';
    p=memory_mb(p,ui_memory.total);text_set(p,") MB",4);
    width=text_width(font,memory);
    UI_TEXT(ctx,font,126-width,50,0xffffffffu,memory);
    /* ui_message used to replace the centered native title. Keep errors and
     * action/preview feedback visible beside the meter's second line. */
    for(i=0;ui_status[i] && ui_status[i]=="SAMPLE MANAGER"[i];i++){}
    if(ui_status[i] || "SAMPLE MANAGER"[i]){
        text_set(status,ui_status,39);limit=121-width;
        if(text_width(font,status)>limit){
            for(n=0;status[n];n++){}
            do{if(n)n--;text_set(status+n,"...",3);}while(n && text_width(font,status)>limit);
        }
        UI_TEXT(ctx,font,2,50,0xffffffffu,status);
    }
    if(!ui_loading) return;
    ((void (*)(void *,s32,s32,s32,s32,u32))0x400f7fb6u)(ctx,1,1,126,19,0);
    ((void (*)(void *,void *,s32,s32,u32,const char *))0x400f8b68u)(ctx,font,3,12,0xFFFFFFFFu,ui_progress_label);
    ((void (*)(void *,s32,s32,s32,s32,u32))0x400f7fb6u)(ctx,2,2,125,7,1);
    ((void (*)(void *,s32,s32,s32,s32,u32))0x400f7fb6u)(ctx,3,3,124,6,0);
    width=ui_progress_total?120u*ui_progress_done/ui_progress_total:0;
    if(width>120) width=120;
    if(width) ((void (*)(void *,s32,s32,s32,s32,u32))0x400f7fb6u)(ctx,4,4,3+width,5,1);
}
static void progress_paint(void)
{
    u32 bitmap[8],pixels;
    if(!ui_foreground()) return;
    ui_redraw();pixels=*(u32 *)0x405d4a18u;
    if(!pixels) return; /* Native App has not yet initialised its LCD context. */
    ((void (*)(void *,u32,u32,u32,u32))0x400f72beu)(bitmap,128,64,pixels,0x405d4618u);
    ((void (*)(void *,void *))0x40100992u)(ui_manager,bitmap);
    *(u32 *)0x405d4a18u=((u32 (*)(void))0x4011391au)();
    ((void (*)(void *))0x400f71f0u)(bitmap);
}
static void st_pool_ui_progress_begin(u32 count)
{
    ui_progress_count=count;ui_loading=count && ui_foreground();
    ui_progress_done=0;ui_progress_total=0;ui_progress_percent=101;
    if(ui_loading) { UI_THREE_FOCUS(ui_view,ui_view);ui_message("LOADING SAMPLES"); }
}
static void st_pool_ui_progress_file(u32 code,u32 ordinal,u32 bytes)
{
    char name[40];
    ui_progress_done=0;ui_progress_total=bytes;ui_progress_percent=0;
    number3(ui_progress_label,ordinal);ui_progress_label[3]='/';
    number3(ui_progress_label+4,ui_progress_count);ui_progress_label[7]=' ';
    row_name(name,code);text_set(ui_progress_label+8,name,31);
    progress_paint();
}
static void st_pool_ui_progress_bytes(u32 bytes) __attribute__((unused));
static void st_pool_ui_progress_bytes(u32 bytes)
{
    u32 percent;
    ui_progress_done+=bytes;
    if(ui_progress_done>ui_progress_total) ui_progress_done=ui_progress_total;
    percent=ui_progress_total?100u*ui_progress_done/ui_progress_total:0;
    if(percent!=ui_progress_percent) { ui_progress_percent=percent;progress_paint(); }
}
static void st_pool_ui_progress_end(void) { ui_loading=0;memory_refresh();ui_redraw(); }

s32 st_pool_ui_preview(u32 code)
{
    s32 result=manager_preview(code);
    ui_message(result>0?"PREVIEWING":result==-2?"PREVIEW: NO MEMORY":"PREVIEW: SAMPLE ERROR");
    return result;
}
static void manager_tick(void *controller)
{
    (void)controller;
    if(ui_view){if(ui_foreground())manager_refill();else {preview_stop();ui_yes_down=0;ui_fine_step=0;}}
}
static void row_name(char *s,u32 code)
{
    const u8 *e;
    if(!code) { text_set(s,"EMPTY",32); return; }
    if(!ui_index && core_pool_cached_name(code,s))return;
    if(code<=64) {
        u8 *fs=MMCFS(); if(fs) { name_copy(s,fs+0x12E28+(code-1)*24,16); return; }
    }
    if((code&HZ_FLAG) && ui_index && (e=hz_find(ui_index,ui_index_len,code&~HZ_FLAG))) {
        /* Core 1.8: entry flag ST_HZ_STEREO (interleaved L, R; an even count). */
        if((be32(e+28)&ST_HZ_STEREO) && !(be32(e+16)&1u)){text_set(s,"ST ",4);s+=3;}
        /* Core 2.8: a canonical wavetable (wavetable.h). */
        else if(st_wt_waves(be32(e+28),be32(e+16))){text_set(s,"WT ",4);s+=3;}
        name_copy(s,e+32,32); return;
    }
    text_set(s,"MISSING",32);
}
void *st_pool_item_label(void *ret,const struct fn_capture *fn)
{
    const struct row_capture *c=fn->data; char text[48]; u8 alloc=0; u32 s;
    if(!c) text_set(text,"NO MEMORY",47);
    else if(c->kind==ROW_EMPTY) text_set(text,"NO SAMPLES",47);
    else if(c->kind==ROW_OPEN) text_set(text,"SAMPLE MANAGER",47);
    else if(c->kind==ROW_VIEW) text_set(text,ui_mode?"VIEW POOL":"VIEW eMMC",47);
    else if(c->kind==ROW_APPLY) text_set(text,ui_mode?"ADD TO POOL":"REMOVE FROM POOL",47);
    else if(c->kind==ROW_FILE && library_folder(ui_codes[c->code])) {
        const u8 *d;u32 i,code=ui_codes[c->code];text_set(text,"..",47);
        if(code!=UI_PARENT_FOLDER)for(i=0;i<st_hz_folder_count(ui_index);i++){
            d=st_hz_folder_record(ui_index,i);
            if(be32(d)==code){text[0]='[';name_copy(text+1,d+8,32);i=1;
                while(text[i])i++;text[i]=']';text[i+1]=0;break;}
        }
    }
    else if(c->kind==ROW_SLOT) {
        number3(text,c->code+1); text[3]=' '; st_pool_read(WORKING_PROJECT,st_pool_now);
        row_name(text+4,st_pool_now[c->code]);
    } else {
        s=code_slot(ui_codes[c->code]);
        if(s) number3(text,s); else { text[0]='-';text[1]='-';text[2]='-'; }
        text[3]=' '; row_name(text+4,ui_codes[c->code]);
    }
    if(c)row_truncate(text,c);
    QSTR_INIT(ret,text,&alloc); return ret;
}
/* Native C++ uses A0 for the return address of a nontrivial QString value. */
extern void st_pool_label_invoker(void);
#ifndef CORE_ST_NATIVE_TEST
__asm__(".globl st_pool_label_invoker\n"
        "st_pool_label_invoker:\n"
        "move.l 4(%sp),-(%sp)\n"
        "move.l %a0,-(%sp)\n"
        "jsr st_pool_item_label\n"
        "addq.l #8,%sp\n"
        "rts\n");
#endif
static u32 row_manager(struct fn_capture *dst,const struct fn_capture *src,u32 op)
{
    struct row_capture *c;
    if(op==0) dst->data=0;
    else if(op==1) dst->data=src->data;
    else if(op==2) {
        dst->data=0;c=MALLOC(sizeof(*c)); if(!heap_ok(c)) return 0;
        *c=*(const struct row_capture *)src->data; dst->data=c;
    } else if(op==3) FREE(dst->data);
    return 0;
}
static void row_action(const struct fn_capture *fn);
void st_pool_ui_open(u8 *menu);
u32 st_pool_ui_event(const u8 *ev);
u32 st_pool_ui_key(u8 *iface,const u8 *ev)
{
    if(!ui_foreground() || iface!=ui_view+0x38) return 0;
    if(st_pool_ui_event(ev)) return 1;
    return ((u32 (*)(void *,const void *))0x400faec4u)(iface-0x38,ev);
}
static u32 st_pool_row_selected(void *view,u32 row)
{
    if(view!=ui_view) return 0;
    if(ui_mode && ui_selected && row<ui_count) return library_folder(ui_codes[row])?0:ui_selected[row];
    if(!ui_mode && row<SLOTS) return ui_pool_selected[row];
    return 0;
}
static const u32 sample_menu_pixels[12]=SAMPLE_MENU_ICON_COLUMNS;
static const u32 sample_menu_mask[12]=SAMPLE_MENU_ICON_MASK;
/* The native item's third callback runs after its label, at the same x/y,
 * before the native XOR selection rectangle (400f59ec..400f5a8c). */
void st_pool_row_size_draw(const struct fn_capture *fn,void *item,void *ctx,s32 x,s32 y)
{
    char size[16];void *font;const struct row_capture *c=fn->data;(void)item;
    if(!c || !row_size(c,size))return;
    font=UI_FONT(ui_view+0x94);
    UI_TEXT(ctx,font,x+row_width()-text_width(font,size),y,0xffffffffu,size);
}
void st_pool_menu_icon_draw(const struct fn_capture *fn,void *item,void *ctx,s32 x,s32 y)
{
    u32 bitmap[8];
    (void)fn;(void)item;
    /* Non-owning descriptor over original ROM-format columns; no pixel heap. */
    ((void (*)(void *,u32,u32,const void *,void *))0x400f72beu)
        (bitmap,12,11,sample_menu_pixels,(void *)sample_menu_mask);
    ((void (*)(void *,void *,s32,s32,u32))0x400f8f70u)(ctx,bitmap,x,y-1,0);
    ((void (*)(void *))0x400f71f0u)(bitmap);
}
static void add_row(u8 *view,u32 kind,u32 code,u8 *menu)
{
    struct row_capture c={kind,code,menu};
    struct fn_capture label={&c,0,row_manager,st_pool_label_invoker};
    struct fn_capture action={&c,0,row_manager,row_action};
    struct fn_capture icon={&c,0,row_manager,(void *)st_pool_menu_icon_draw};
    struct fn_capture size={&c,0,row_manager,(void *)st_pool_row_size_draw};
    struct fn_capture empty={0,0,0,0}; u8 *item=MALLOC(0x54);
    if(!heap_ok(item)) return;
    UI_ITEM_INIT(item,&label,&action,kind==ROW_OPEN?&icon:
        kind==ROW_SLOT || (kind==ROW_FILE && !library_folder(ui_codes[code]))?&size:&empty,&empty,-1,8);
    ((void (*)(void *,void *))(*(u32 **)view)[2])(view,item);
}
static void rebuild_list(void)
{
    u32 i;
    UI_LIST_CLEAR(ui_view);
    if(ui_mode) {
        for(i=0;i<ui_count;i++) add_row(ui_view,ROW_FILE,i,0);
        /* Native selected-item maintenance reads row zero even for an empty
         * vector. Keep a real owned, non-actionable row instead of exposing
         * unused vector capacity as an item/control-block pair. */
        if(!ui_count) add_row(ui_view,ROW_EMPTY,0,0);
    }
    else for(i=0;i<SLOTS;i++) add_row(ui_view,ROW_SLOT,i,0);
    UI_LIST_SELECT(ui_view,0,0); ui_redraw();
}
static void apply_selection(void)
{
    u32 i,j,k,n=0,full=0,protected=0; char message[24];u16 before[SLOTS];s32 result=1;
    if(!st_pool_live_ready()) { ui_message("AUDIO NOT READY");return; }
    preview_stop();
    st_pool_read(WORKING_PROJECT,st_pool_now);
    for(i=0;i<SLOTS;i++) before[i]=st_pool_now[i];
    if(ui_mode) {
        for(i=0;i<ui_count;i++) if(ui_selected[i] && !library_folder(ui_codes[i])) {
            for(j=0;j<SLOTS && st_pool_now[j]!=ui_codes[i];j++) {}
            if(j<SLOTS) { ui_selected[i]=0; continue; }
            for(k=STOCK_SLOTS;k<SLOTS && st_pool_now[k];k++) {}
            if(k==SLOTS) { full=1; continue; }
            st_pool_now[k]=ui_codes[i];ui_selected[i]=0;n++;
        }
    } else {
        for(i=0;i<SLOTS;i++) if(ui_pool_selected[i]) {
            if(i<STOCK_SLOTS)protected=1;
            if(i>=STOCK_SLOTS && st_pool_now[i]) { st_pool_now[i]=0;n++; }
            ui_pool_selected[i]=0;
        }
    }
    if(n) {
        st_pool_write(WORKING_PROJECT,st_pool_now);result=st_pool_live_sync(before);memory_refresh();
        st_pool_read(WORKING_PROJECT,st_pool_now);n=0;
        for(i=0;i<SLOTS;i++) if(before[i]!=st_pool_now[i]) n++;
        st_pool_ui_report[ui_mode?1:2]+=n;
    }
    text_set(message,ui_mode?"ADDED 000":"REMOVED 000",23);
    number3(message+(ui_mode?6:8),n);
    UI_THREE_FOCUS(ui_view,ui_view);
    ui_message(result!=1?(result==-6?"AUDIO FULL":"AUDIO ERROR"):full?"POOL FULL":
        protected && !n?"STOCK SLOTS PROTECTED":message);
}
/* Enter a folder, or leave the open one (UI_PARENT_FOLDER). As on the
 * Digitakt and Analog Rytm (1.3.5), leaving selects the folder just left
 * instead of "..". */
static void library_open(u32 code)
{
    u32 i,from=ui_folder,row=0;const u8 *d;
    preview_stop();
    if(code==UI_PARENT_FOLDER){
        if(!ui_folder)return;
        for(i=0;i<st_hz_folder_count(ui_index);i++){
            d=st_hz_folder_record(ui_index,i);
            if(be32(d)==ui_folder){ui_folder=be32(d+4);break;}
        }
    }else ui_folder=code;
    library_list();for(i=0;i<ui_count;i++)ui_selected[i]=0;
    rebuild_list();
    if(code==UI_PARENT_FOLDER)
        for(i=0;i<ui_count;i++)if(ui_codes[i]==from){row=i;break;}
    if(row){UI_LIST_SELECT(ui_view,row,0);ui_redraw();}
    ui_message("SAMPLE MANAGER");
}
static void row_action(const struct fn_capture *fn)
{
    const struct row_capture *c=fn->data;
    if(!c || c->kind==ROW_EMPTY) return;
    if(c->kind==ROW_OPEN) st_pool_ui_open(c->menu);
    else if(c->kind==ROW_VIEW) {
        preview_stop();ui_mode=!ui_mode;rebuild_list();
        UI_THREE_FOCUS(ui_view,ui_view);ui_message("SAMPLE MANAGER");
    } else if(c->kind==ROW_APPLY) apply_selection();
    else if(c->kind==ROW_FILE && c->code<ui_count) {
        u32 code=ui_codes[c->code];
        if(library_folder(code))library_open(code);
        else {ui_selected[c->code]^=1;ui_redraw();}
    } else if(c->kind==ROW_SLOT && c->code<SLOTS) {
        ui_pool_selected[c->code]^=1;ui_redraw();
    }
}
void st_pool_ui_dispose(u8 *view)
{
    preview_stop();
    if(ui_view==view) {
        ui_view=0;
        ui_manager=0;
        if(ui_index) FREE(ui_index);
        ui_index=0;
        if(ui_selected) FREE(ui_selected);
        ui_selected=0;
        if(ui_codes) FREE(ui_codes);
        ui_codes=0;
        manager_preview_release();
        ui_count=0;
    }
    UI_THREE_DTOR(view);
}
/* Refcount wrapper uses the native control-block destructor and free methods,
 * with our newly constructed UI list at +16. No dynamic cast is needed. */
void st_pool_ui_open(u8 *menu)
{
    u8 *root,*view; u32 i,j,n,code; void *pair[2]; const u8 *e;
    if(ui_view) return;
    root=MALLOC(16+0x550); if(!heap_ok(root)) return;
    *(u32 *)root=0x401c9910u; put32(root+4,1);put32(root+8,1);
    view=root+16; *(u8 **)(root+12)=view;
    UI_THREE_INIT(view,"SAMPLE MANAGER",128,1,1,1);
    /* Native viewport/visible-count fields: root draws an eight-pixel title
     * above its viewport; side panes have no title. All start rows at y=42. */
    *(u32 *)(view+0x84)=15;
    *(u32 *)(view+0x1a4)=56;*(u32 *)(view+0x1c)=6;
    *(u32 *)(view+0x1c0+0x1a4)=48;*(u32 *)(view+0x1c0+0x1c)=6;
    *(u32 *)(view+0x380+0x1a4)=48;*(u32 *)(view+0x380+0x1c)=6;
    /* Wider owned action pane fits REMOVE FROM POOL in the native small font.
     * Native three-pane draw reads the list viewport at +198/+1a0. */
    *(u32 *)(view+0x380+0x198)=49;
    *(u32 *)(view+0x380+0x1A0)=79;
    UI_OPAQUE(view+0x38,1);
    /* Both primary and secondary tables retain the complete two-word C++
     * offset/RTTI header: native dynamic_cast reads the primary header too. */
    for(i=0;i<45;i++) ui_table[i]=((const u32 *)0x4024110cu)[i];
    ui_table[2]=(u32)st_pool_ui_dispose;
    ui_table[2+0x64/4]=(u32)st_pool_row_selected;
    *(u32 **)view=ui_table+2;
    /* Copy only raw immutable vtable entries into our own table, retaining its
     * offset-to-top and RTTI header. The native list remains otherwise intact. */
    for(i=0;i<19;i++) ui_view_table[i]=((const u32 *)0x402411c0u)[i];
    ui_view_table[2+2]=(u32)st_pool_ui_key;
    ui_view_table[2+4]=(u32)st_pool_ui_draw;
    /* Native idle/lifetime methods remain untouched. Streaming refill uses
     * the ordinary ev_tick subscription, like other periodic core UI work. */
    *(u32 **)(view+0x38)=ui_view_table+2;
    ui_view=view;ui_mode=1;ui_count=0;ui_combo_keys=0;ui_yes_down=0;ui_fine_step=0;
    if(st_pool_read(WORKING_PROJECT,st_pool_now)!=1) st_pool_write(WORKING_PROJECT,st_pool_now);
    memory_refresh();
    ui_index=hz_load(&ui_index_len);
    ui_folder=0;
    n=ui_index?be32(ui_index+12)+st_hz_folder_count(ui_index)+1:1;
    if(ui_index){ui_codes=MALLOC(2*n);if(!heap_ok(ui_codes))ui_codes=0;}
    ui_selected=MALLOC(n);if(!heap_ok(ui_selected))ui_selected=0;
    if(ui_codes && ui_selected){library_list();for(i=0;i<n;i++)ui_selected[i]=0;}
    for(i=0;i<SLOTS;i++) ui_pool_selected[i]=0;
    add_row(view+0x1C0,ROW_VIEW,0,0);
    add_row(view+0x380,ROW_APPLY,0,0);
    text_set(ui_status,"SAMPLE MANAGER",39);
    rebuild_list();
    pair[0]=view+0x38;pair[1]=root;
    ui_manager=menu?*(u8 **)(menu+0x64):0;
    if(ui_manager) UI_PUSH(ui_manager,pair,0);
    UI_DROP(pair+1);
    st_pool_ui_report[0]=ui_count;
}
void st_pool_ui_menu(u8 *menu)
{
    /* Pool belongs to the project, so it remains accessible on every track. */
    add_row(menu,ROW_OPEN,0,menu);
}
/* FUNC combos must reach the active pool before the app's pre-dispatch
 * listeners (4000839e) can act on the underlying SOUND view. Use the native
 * manager dispatcher directly so release callback cleanup remains native. */
u32 st_pool_ui_pre_event(void *app,const u8 *ev)
{
    u32 key=be32(ev+12),flags=be32(ev+16),bit;
    (void)app;
    if(!ui_foreground()) { ui_combo_keys=0;ui_yes_down=0;ui_fine_step=0;preview_stop();return 0; }
    /* FUNC itself stays native; its press and release end the fine step. */
    if(key==1) { if(!(flags&8)) ui_fine_step=0;return 0; }
    if(key!=12 && key!=13 && key!=16 && key!=17) return 0;
    bit=key==12?1:key==13?2:key==16?4:8;
    if(flags&1) {
        if(!(flags&2)) return 0;
        ui_combo_keys|=bit;
    } else {
        if(!(ui_combo_keys&bit)) return 0;
        ui_combo_keys&=~bit;
    }
    ((u32 (*)(void *,const void *))0x40101498u)(ui_manager,ev);
    st_pool_ui_report[7]++;
    return 1;
}
/* Native IView key callback: code +12, flags +16 (pressed bit0, FUNC bit1;
 * YES/NO edges bit4). Root dispatch, release callbacks and view cleanup remain
 * native: only our independently owned view's virtual key method is replaced. */
u32 st_pool_ui_event(const u8 *ev)
{
    u32 key,flags,row,code=0,count,step; u8 *active;
    struct row_capture c; struct fn_capture fn;
    if(!ui_foreground()) { ui_yes_down=0;ui_fine_step=0;preview_stop();return 0; }
    if(ui_loading) return 1;
    key=be32(ev+12);flags=be32(ev+16);
    if(key<12 || key>17) return 0;
    /* A press without FUNC means FUNC was let go, even if its release was missed. */
    if((flags&1) && !(flags&2)) ui_fine_step=0;
    active=*(u8 **)(ui_view+0x540);
    if(!(flags&1)) {
        if(key==12) {
            ui_yes_down=0;preview_stop();
            if(ui_status[0]=='P' && ui_status[7]=='I') ui_message("SAMPLE MANAGER");
            return 1;
        }
        if(key==13 && !(flags&2)) return 0; /* native back/close on release */
        return 1;
    }
    if(key==12) { if(ui_yes_down) return 1;ui_yes_down=1; }
    row=*(u32 *)(ui_view+16);
    if(ui_mode && row<ui_count) code=ui_codes[row];
    else if(!ui_mode && row<SLOTS) { st_pool_read(WORKING_PROJECT,st_pool_now);code=st_pool_now[row]; }
    if(key==12 && (flags&2)) {
        /* 1.3.6: a folder (or "..") has no audio. Its record number was read
         * as a stock slot, so one of 1..64 played that stock sample. */
        if(ui_mode && library_folder(code)) return 1;
        if(code) ui_fine_step=1;
        st_pool_ui_preview(code);return 1;
    }
    if(key==13 && (flags&2)) return 1;
    if(key==13) { preview_stop();return 0; }
    /* FUNC+RIGHT enters the folder on the cursor, FUNC+LEFT leaves the open
     * folder from any row (1.3.5). Elsewhere they move between panes. */
    if((key==16 || key==17) && (flags&2) && active==ui_view && ui_mode && ui_codes) {
        if(key==16 && ui_folder) { library_open(UI_PARENT_FOLDER);return 1; }
        if(key==17 && row<ui_count && library_folder(code)) { library_open(code);return 1; }
        if(ui_folder || key==17) return 1;
    }
    if(key==16 || key==17) {
        preview_stop();
        UI_THREE_FOCUS(ui_view,active==ui_view?ui_view+(key==16?0x1C0:0x380):ui_view);
        ui_message("SAMPLE MANAGER");return 1;
    }
    if(key==14 || key==15) {
        count=active==ui_view?(ui_mode?ui_count:SLOTS):1;
        row=*(u32 *)(active+16);step=(flags&2) && !ui_fine_step?8:1;preview_stop();
        if(!count) return 1;
        if(key==14) row=row>step?row-step:0;
        else row=row+step<count?row+step:count-1;
        UI_LIST_SELECT(active,row,0);ui_message("SAMPLE MANAGER");return 1;
    }
    if(key==12) {
        c.kind=active==ui_view?(ui_mode?ROW_FILE:ROW_SLOT):active==ui_view+0x1C0?ROW_VIEW:ROW_APPLY;
        c.code=row;c.menu=0;fn.data=&c;row_action(&fn);
    }
    return 1;
}

static void manager_progress(u32 done,u32 total)
{
    u32 percent;
    if(!ui_loading || !ui_foreground())return;
    ui_progress_done=done;ui_progress_total=total;
    percent=total?100u*done/total:0;if(percent!=ui_progress_percent){ui_progress_percent=percent;progress_paint();}
}
static void manager_file(u32 code,u32 ordinal,u32 bytes)
{if(ui_loading)st_pool_ui_progress_file(code,ordinal,bytes);}
