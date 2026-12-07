/* SPDX-License-Identifier: GPL-2.0-or-later
 * Main repeat: capture USB MAIN and replace physical main while latched.
 * Heap and input are task-only; native output gating lasts one IRQ only.
 */
#include <syntakt/modules.h>
#include <syntakt/output.h>
#include <syntakt/host.h>
#include "engine.h"
#ifndef BR_NATIVE
#define BR_MALLOC ((void *(*)(br_u32))0x401036d0u)
#define BR_HELD ((br_u32 (*)(br_u32))0x40102f40u)
#define BR_BPM (*(const volatile br_u32 *)0x402d7360u)
#endif
/* Native 1.42 MAIN buddy arena (MACHINE-REFERENCE.md). */
#define BR_MAIN_HEAP_BASE 0x444e48c0u
#define BR_MAIN_HEAP_BYTES 0x01000000u
#define BR_BUFFER_BYTES (4u * BR_CAPACITY * sizeof(br_s32))
_Static_assert(BR_BUFFER_BYTES <= BR_MAIN_HEAP_BYTES, "Beat Repeat exceeds the native heap");

extern br_u32 br_irq_lock(void);
extern void br_irq_unlock(br_u32);
extern void br_sink32(br_s32 *,const br_s32 *);
extern void br_publish32(br_s32 *,const br_s32 *);
static struct br_engine engine;
static struct br_control control;
static void (*replace_output)(void);
static unsigned char output_only,history_gap,page_visible;
/* Readable in a debugger; 0 waiting, 1 capturing, 2 allocation failed.
 * A failure disables this effect without rejecting the rest of the bank. */
volatile br_u32 br_status;
static br_u32 physical_active;
static unsigned char physical_saved;
static unsigned char *top(void *controller)
{
    unsigned char *m=controller,*n=*(unsigned char **)(m+0x1c);
    return n && n!=m+0x14?*(unsigned char **)(n+8):0;
}
static int main_screen(void *controller)
{
    unsigned char *v=controller?top(controller):0;
    return v && *(const br_u32 *)v==0x401c849cu;
}
static void publish(void)
{
    br_u32 sr,mode=control.command&BR_MODE_MASK;
    br_u32 settings=mode?control.settings[mode-1]:BR_DEFAULT_KNOBS;
    sr=br_irq_lock();engine.quarter=control.quarter;
    engine.settings=settings;
    __asm__ volatile("" ::: "memory");engine.command=control.command;
    br_irq_unlock(sr);
}
static void redraw(void *controller)
{
    if(controller)*((unsigned char *)controller+0x20)=1;
}
/* TICK and DRAW receive the controller; KEY and ENC receive its app owner. */
static void tick(void *controller)
{
    br_s32 *pcm;br_u32 sr;
    if(!br_status){
        pcm=BR_MALLOC(BR_BUFFER_BYTES);
        br_u32 offset=(br_u32)pcm-BR_MAIN_HEAP_BASE;
        if(offset>BR_MAIN_HEAP_BYTES-BR_BUFFER_BYTES || (offset&15u)){
            br_status=2;return;
        }
        /* No buffer clear: valid history starts at zero. Publish only after
         * allocation has returned; no IRQ exclusion surrounds malloc. */
        sr=br_irq_lock();engine.take=pcm+2u*BR_CAPACITY;
        __asm__ volatile("" ::: "memory");engine.history=pcm;br_status=1;
        br_irq_unlock(sr);
    }
    if(control.command&BR_MODE_MASK){
        int visible=main_screen(controller);
        if(visible && !page_visible)redraw(controller);
        page_visible=(unsigned char)visible;
    }
}
static int key(void *app,void *event)
{
    void *controller=app?(unsigned char *)app+0x40:0;
    br_u32 old=control.command;
    br_u32 k=((const br_u32 *)event)[3],flags=((const br_u32 *)event)[4];int taken;
    taken=br_control_key(&control,k,flags,
        br_status==1 && k>=36 && k<=39 && main_screen(controller) && !BR_HELD(1),
        BR_HELD(2),BR_BPM);
    if(old!=control.command){
        publish();redraw(controller);
        if(!(control.command&BR_MODE_MASK))page_visible=0;
    }
    return taken;
}
static int encoder(void *app,void *event)
{
    if(!(control.command&BR_MODE_MASK))return 0;
    void *controller=app?(unsigned char *)app+0x40:0;
    br_u32 index=((const br_u32 *)event)[3];
    if(index<1 || index>4 || !main_screen(controller))return 0;
    if(br_control_turn(&control,index-1,((const br_s32 *)event)[4])){
        publish();redraw(controller);
    }
    return 1;
}
static void draw(void *bitmap,void *controller)
{
    br_u32 mode=control.command&BR_MODE_MASK;
    if(mode && main_screen(controller)){
        br_ui_draw(bitmap,mode,control.settings[mode-1]);
        page_visible=1;
    }
}
static void audio(br_s32 *pcm)
{
    if(output_only){
        history_gap=1;
        br_engine_replay(&engine,pcm);
        return;
    }
    if(history_gap){
        /* A new gesture may only use the contiguous audio after the gap. */
        engine.valid=0;
        history_gap=0;
    }
    br_engine_process(&engine,pcm);
}
static void physical_begin(void)
{
    br_u32 command=engine.command,selection=command&BR_MODE_MASK;
    output_only=0;
    if(engine.history && (selection || engine.active || engine.fade)){
        physical_saved=ST_OUTPUT_INT_TO_MAIN;
        physical_active=1;ST_OUTPUT_INT_TO_MAIN=0;
        /* Entry, release and a new gesture require real live PCM. Length
         * changes within the same gesture reuse its frozen endpoint. */
        if(replace_output && engine.active && selection && selection<=4 &&
           (command&BR_EPOCH_MASK)==engine.epoch){
            output_only=1;
            replace_output();
        }
    }
}
/* Also subscribed at IRQ exit: an early native path that skipped the mixer
 * must never leave the runtime setting muted for the next block/UI task. */
static void physical_restore(void)
{
    if(physical_active){ST_OUTPUT_INT_TO_MAIN=physical_saved;physical_active=0;}
}
static void physical_output(br_s32 *codec,const br_s32 *pcm)
{
    if(!physical_active)return;
    physical_restore();
    if(output_only)br_publish32(codec,pcm);
    else br_sink32(codec,pcm);
}
static int initialize(const struct st_smz_api *api)
{
    if(!api || !api->ui || api->ui->version<6)return 1;
    if(api->ui->host && api->ui->host->version>=ST_MAIN_OUTPUT_HOST_API && api->ui->host->main_output)
        replace_output=api->ui->host->main_output->replace;
    br_engine_init(&engine,0,0);br_control_init(&control);return 0;
}
static const struct st_smz_subscription subscriptions[]={
    {ST_EV_KEY,(void (*)(void))key},{ST_EV_TICK,(void (*)(void))tick},
    {ST_EV_DRAW,(void (*)(void))draw},{ST_EV_ENC,(void (*)(void))encoder},
    {ST_EV_RENDER_IN,(void (*)(void))physical_begin},
    {ST_EV_USB_MAIN,(void (*)(void))audio},
    {ST_EV_MAIN_OUT,(void (*)(void))physical_output},
    {ST_EV_RENDER_OUT,(void (*)(void))physical_restore}};
const struct st_smz_module br_module={"BEAT REPEAT",initialize,subscriptions,
    sizeof(subscriptions)/sizeof(subscriptions[0])};
