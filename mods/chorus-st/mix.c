/* SPDX-License-Identifier: GPL-2.0-or-later
 * The chorus's subscriptions to core 1.2's events: each calls its hot.c
 * entry, in MAIN SRAM once chorus_place copied it there (dsp.c). */
#include <syntakt/host.h>
#include <syntakt/output.h>
#include "chorus.h"
static const volatile unsigned int *chorus_main_replacing;
void chorus_bind_main_output(const struct st_machine_host_api *host)
{
    if(host && host->version>=ST_MAIN_OUTPUT_HOST_API && host->main_output)
        chorus_main_replacing=host->main_output->replacing;
}
void chorus_sends(const struct st_track_sends *t) {chorus_e.sends(t);}
void chorus_before_delay(void) {chorus_e.before_delay();}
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
