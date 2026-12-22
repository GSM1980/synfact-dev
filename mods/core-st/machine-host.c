/* SPDX-License-Identifier: GPL-2.0-or-later
 * Expose existing services; no new hooks, storage implementation or dispatcher.
 */
#include <syntakt/host.h>
#include <syntakt/output.h>
#include "sample-pool.h"
#include "crc.h"
extern int st_pool_live_sync(const unsigned short *);
extern void st_pool_preview_stop(void);
extern int core_event_view(unsigned int,void *,void *,unsigned int);
extern void core_clock_snapshot(unsigned int *),core_clock_peak(unsigned int *),core_additem(void *,const void *);
extern unsigned int core_native_original(unsigned int,const unsigned int *);
extern unsigned int core_native(unsigned int,const unsigned int *);
extern unsigned int core_pool_query_owner;
extern volatile unsigned int core_machine_telemetry[];
extern void core_native_profile(unsigned int *);
extern void core_native_interest_set(void (*)(void),unsigned int);
extern void core_native_page_view_set(void (*)(void),unsigned int);
extern void core_native_relation_scope(void (*)(void),unsigned int,unsigned int);
extern volatile unsigned int core_voice_groups;
extern void core_voice_groups_set(unsigned int,const int *);
extern void core_parameter_provider_set(int (*)(unsigned int,unsigned int *,void *,unsigned int *));
extern const unsigned char core_mod_info[];
extern const unsigned char *core_bank_info;
extern const struct st_audio_idle_owner *volatile core_audio_idle_owner;
extern const struct st_persistence_api core_persistence_api;
extern const struct st_modulation_cache *volatile core_modulation_cache;
extern const struct st_pitch_api core_pitch_api;
extern void core_main_output_replace(void);
extern void core_main_output_replace_cached(struct st_smoother_cache *);
extern volatile unsigned int core_main_output_replacing;
#include "usb-sram.h"
extern int core_data_provider_set(const struct st_data_provider *);
static const struct st_main_output_api main_output_api={
    core_main_output_replace,&core_main_output_replacing,core_main_output_replace_cached};
const struct st_machine_host_api core_machine_host_api={
    31,&core_hzfs_native_io,core_hzfs_open_windows,core_hzfs_close,core_crc_update,
    core_pool_read,core_pool_write,core_pool_ready,st_pool_live_sync,
    st_pool_preview_stop,core_event_view,core_clock_snapshot,core_additem,
    &core_pool_busy,&core_pool_query_owner,core_native_original,core_machine_telemetry,
    core_native_profile,core_native_interest_set,core_native_page_view_set,
    core_parameter_provider_set,{core_native},&core_sample_pool_api,core_mod_info,&core_bank_info,
    &core_audio_idle_owner,&core_persistence_api,core_native_relation_scope,
    &core_voice_groups,core_voice_groups_set,&core_modulation_cache,core_clock_peak,&core_pitch_api,&main_output_api,
    &core_usb_sram_status.lent,core_data_provider_set,core_hzfs_open};
