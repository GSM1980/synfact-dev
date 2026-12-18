/* SPDX-License-Identifier: GPL-2.0-or-later
 * Host API 29 (core 2.17): the project manager's workers, told to modules.
 * Notification 42 comes after every one of them {worker, result, capture}:
 * the worker's address (below), its result (low byte nonzero on success)
 * and its capture, still the caller's. The core stays small (MAIN's margin):
 * st_project_slots reads the slots a worker took.
 *   copy        **capture = the slot copied into the clipboard
 *   paste       **capture = the target slot (the clipboard: the last copy)
 *   clear       **capture = the slot, made an empty project
 *   clear_many  ***capture = a vector {begin, end} of slots, each cleared
 *   delete_many the same, each deleted
 * Task-only, like 40 and 41 (the same API: save and load).
 */
#ifndef SYNTAKT_PROJECT_H
#define SYNTAKT_PROJECT_H
#define ST_PROJECT_EVENT 42u
#define ST_PROJECT_COPY 0x4005a788u
#define ST_PROJECT_PASTE 0x4005a7aau
#define ST_PROJECT_CLEAR 0x4005a7d0u
#define ST_PROJECT_CLEAR_MANY 0x4005a828u
#define ST_PROJECT_DELETE_MANY 0x4005a8a2u
static inline unsigned int st_project_word(unsigned int p)
{
    return p>=0x40000000u && p<0x48000000u && !(p&3u) ? *(const unsigned int *)p : 0xffffffffu;
}
/* The slots (0..127) a successful worker took, into slots[0..max); their
 * count. 0 for a failed worker, another worker or a capture that does not
 * hold. */
static inline unsigned int st_project_slots(const unsigned int *event,unsigned int *slots,unsigned int max)
{
    unsigned int w=event[0],v=st_project_word(st_project_word(event[2])),e,n=0;
    if(!(event[1]&255u))return 0;
    if(w==ST_PROJECT_COPY || w==ST_PROJECT_PASTE || w==ST_PROJECT_CLEAR){
        if(v>=128u || !max)return 0;
        slots[0]=v;return 1;
    }
    if(w!=ST_PROJECT_CLEAR_MANY && w!=ST_PROJECT_DELETE_MANY)return 0;
    e=st_project_word(v+4u);v=st_project_word(v);
    if(v==0xffffffffu || e<v || e-v>4u*128u)return 0;
    for(;v<e && n<max;v+=4u)if(*(const unsigned int *)v<128u)slots[n++]=*(const unsigned int *)v;
    return n;
}
#endif
