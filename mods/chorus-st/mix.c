/* SPDX-License-Identifier: GPL-2.0-or-later
 * The chorus's subscriptions to core 1.2's events: each calls its hot.c
 * entry, in MAIN SRAM once chorus_place copied it there (dsp.c). */
#include <syntakt/host.h>
#include <syntakt/mix.h>
#include <syntakt/output.h>
#include "chorus.h"
#include "ids.h"
static const volatile unsigned int *chorus_main_replacing;
u32 chorus_routes_available DATA=0;
s32 *chorus_delay_bus DATA=ST_FX_SEND_BUS;
s32 *chorus_reverb_bus DATA=ST_FX_SEND_BUS;
s32 *chorus_return_bus DATA=ST_FX_TRACK_BUS;
s32 chorus_adc_input[32] DATA __attribute__((aligned(16)))={0};
static s32 gain[2][2] DATA={{0,0},{0,0}};
u32 chorus_input_live DATA=0;

extern u32 chorus_adc_mix(s32 *,const s32 *,const s32 *,s32,s32,s32,s32,u32);

/* Same quadratic send law as the native mixer, downmixed for the existing
 * mono Chorus input. Keep the two ADC channel weights separate at the tap. */
static u32 input_send(const s32 *left,const s32 *right,u32 raw,s32 pan,u32 source,u32 add)
{
    s32 level=(s32)(4u*raw*raw);
    s32 l=level,r=level,gl=gain[source][0],gr=gain[source][1];
    if(!(l|gl|gr))return add;
    if(pan<0)pan=0;
    if(pan>0x7f00)pan=0x7f00;
    if(pan<0x4000)r=(r*pan)>>14;
    if(pan>0x4000)l=(l*(0x7f00-pan))/0x3f00;
    s32 dl=(l-gl)/32,dr=(r-gr)/32;
    /* Q16 to Q31, with 1/2 for the mono sum. */
    u32 active=chorus_adc_mix(chorus_adc_input,left,right,gl*16384,gr*16384,dl*16384,dr*16384,add);
    gain[source][0]=l;
    gain[source][1]=r;
    return active!=0;
}

void chorus_bind_main_output(const struct st_machine_host_api *host)
{
    chorus_routes_available=host && host->version>=ST_FX_MIXER_HOST_API;
    if(host && host->version>=ST_MAIN_OUTPUT_HOST_API && host->main_output)
        chorus_main_replacing=host->main_output->replacing;
}
int st_chorus_capture(const s32 **wet)
{
    extern u32 chorus_refused;
    /* The production 48 kHz engine renders its wet block at DELAY_IN.
     * The older 24 kHz comparison engine may defer or skip reconstruction. */
    int available=!chorus_refused && chorus_sample_rate==48000;
    if(wet)*wet=available && chorus_ch->initialized && !chorus_ch->idle?chorus_samples_wet:0;
    return available;
}
void chorus_sends(const struct st_track_sends *t) {chorus_e.sends(t);}
void chorus_before_delay(const struct st_fx_mixer *mixer,u32 muted)
{
    u32 cfg=0;
    if(chorus_routes_available && mixer)
        cfg=chorus_kit_routing();
    chorus_input_live=0;
    u32 post=cfg&CHORUS_ROUTE_POST;
    /* The native USB sum reads the direct bus at ADC + 0x100. The
     * physical mixer reads it separately, with its own native gain. */
    chorus_return_bus=post?ST_PREVIEW_BUS:ST_FX_TRACK_BUS;
    if((cfg&(CHORUS_ROUTE_POST-1u)) || gain[0][0] || gain[0][1] || gain[1][0] || gain[1][1]){
        u32 ext=cfg&127u,fx=post?(cfg>>7)&127u:0;
        if(!post)gain[1][0]=gain[1][1]=0;
        if(mixer){
            u32 feeds_back=fx || gain[1][0] || gain[1][1];
            u32 rev_pre=!mixer->reverb_post;
            u32 block_delay=feeds_back &&
                (!mixer->delay_post || (rev_pre && !(muted&(1u<<12)) && mixer->delay_to_reverb>0));
            u32 block_reverb=feeds_back && rev_pre;
            if(block_delay)chorus_ch->return_gain[0]=0;
            if(block_reverb)chorus_ch->return_gain[1]=0;
            chorus_delay_bus=block_delay?0:ST_FX_SEND_BUS;
            chorus_reverb_bus=block_reverb?0:ST_FX_SEND_BUS;
            chorus_input_live=input_send(ST_EXT_ADC_L,ST_EXT_ADC_R,ext,mixer->input_balance,0,0);
            chorus_input_live=input_send(ST_FX_ADC_L,ST_FX_ADC_R,fx,mixer->fx_pan,1,chorus_input_live);
            if(chorus_input_live)chorus_ch->idle=0;
        }
    }else{
        chorus_delay_bus=ST_FX_SEND_BUS;
        chorus_reverb_bus=ST_FX_SEND_BUS;
    }
    chorus_e.before_delay();
}
void chorus_before_reverb(void) {chorus_e.before_reverb();}
void chorus_master_return(void)
{
    struct chorus_state *state;
    if(!chorus_main_replacing || !*chorus_main_replacing){
        chorus_e.master_return();
        return;
    }
    state=chorus_ch;
    if(state->idle)return;
    if(state->post==1){
        /* VOL had the only use for reconstructed PCM. Keep the last eight
         * frames that the next reconstruction needs. DEL/REV already ran. */
        state->post=0;
        for(unsigned int i=0;i<16;i++)chorus_up[i]=chorus_up[32+i];
    }else state->return_gain[2]=state->desired[2];
}
