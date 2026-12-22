/* SPDX-License-Identifier: GPL-2.0-or-later; actual parser, no code execution. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../mods/core-st/smz.h"
#include <syntakt/machines.h>
#include <syntakt/modules.h>
static void put(unsigned char *p,unsigned n){p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;}
static void sum(unsigned char *b,unsigned size,const struct core_smz_view *v)
{unsigned i,s=0;for(i=80;i<v->image+v->bytes;i+=4)s+=core_smz_be(b+i);put(b+68,s);put(b+16,core_smz_adler(1,b+20,size-20));}
/* Core 2.19: the AUDIO section's own checksum too. */
static int audio_ok(unsigned char *b,unsigned size,struct core_smz_reader *r,const struct core_smz_view *v)
{struct core_smz_view w;put(b+v->audio+12,core_smz_adler(1,b+v->audio+16,v->audio_bytes-16));sum(b,size,v);return core_smz_validate(r,&w);}
int main(int argc,char **argv)
{
    unsigned k,n,at;unsigned char *b,*bad;FILE *f;struct core_smz_reader r;struct core_smz_view v;
    assert(argc>=2);
    for(k=1;k<(unsigned)argc;k++){
        f=fopen(argv[k],"rb");assert(f);fseek(f,0,SEEK_END);n=ftell(f);rewind(f);b=malloc(n);assert(fread(b,1,n,f)==n);fclose(f);
        r=(struct core_smz_reader){b,core_smz_memory_read,n};assert(core_smz_validate(&r,&v));bad=malloc(n);r.context=bad;
        /* Configuration aliases belong only to contiguous extended controls.
         * Check both permitted endpoints and every rejected position/value. */
        for(unsigned machine=0;machine<v.count;machine++){
            unsigned desc=v.image+v.descriptors+40*machine;
            unsigned params=core_smz_be(b+desc+4),param=core_smz_be(b+desc+20);
            for(unsigned index=0;index<params;index++){
                at=v.image+param+24*index+20;
                memcpy(bad,b,n);put(bad+at,ST_MACHINE_CONFIG_PARAMETER);sum(bad,n,&v);
                assert(!!core_smz_validate(&r,&v)==(index>=8 && index<24));
                memcpy(bad,b,n);put(bad+at,ST_MACHINE_TEMPO_PARAMETER);sum(bad,n,&v);   /* core 2.8 */
                assert(!!core_smz_validate(&r,&v)==(index>=8 && index<24));
                memcpy(bad,b,n);put(bad+at,0xfffffffcu);sum(bad,n,&v);
                assert(!core_smz_validate(&r,&v));
                memcpy(bad,b,n);put(bad+at,0x1f9u);sum(bad,n,&v);
                assert(!core_smz_validate(&r,&v));
            }
        }
        /* 1.42 must reject both historical contracts and untagged 1.41 banks,
         * with valid checksums, before any initializer can call old addresses. */
        memcpy(bad,b,n);put(bad+64,0x53594603u);sum(bad,n,&v);assert(!core_smz_validate(&r,&v));
        memcpy(bad,b,n);put(bad+64,0x53594604u);sum(bad,n,&v);assert(!core_smz_validate(&r,&v));
        memcpy(bad,b,n);put(bad+24,core_smz_be(bad+24)&~16u);put(bad+64,CORE_SMZ_NONE);
        sum(bad,n,&v);assert(!core_smz_validate(&r,&v));
        if(v.ui!=CORE_SMZ_NONE){
            at=v.image+v.ui+4;memcpy(bad,b,n);put(bad+at,5);sum(bad,n,&v);assert(!core_smz_validate(&r,&v));
            memcpy(bad,b,n);put(bad+at,0);sum(bad,n,&v);assert(!core_smz_validate(&r,&v));
            memcpy(bad,b,n);at=v.image+core_smz_be(b+v.image+v.ui+8);put(bad+at,32);sum(bad,n,&v);assert(!core_smz_validate(&r,&v));
        }
        /* The modules' AUDIO initializers (core 2.19): the first word after the
         * directory is 0 or a zero-terminated list of even code addresses. */
        at=v.audio+16+16*v.count;
        if(v.audio_bytes>16+16*v.count+CORE_SMZ_EXT_STATE+8){
            unsigned lo=16+16*v.count+CORE_SMZ_EXT_STATE,end=v.audio_bytes,list=(end-8)&~3u;
            unsigned bad_list[]={CORE_SMZ_AUDIO+lo-4,CORE_SMZ_AUDIO+list+1,CORE_SMZ_AUDIO+list+2,CORE_SMZ_AUDIO+end,1,0xfffffffcu};
            unsigned bad_entry[]={CORE_SMZ_AUDIO+lo-2,CORE_SMZ_AUDIO+lo+1,CORE_SMZ_AUDIO+end,4,0xfffffffeu};
            memcpy(bad,b,n);put(bad+at,0);assert(audio_ok(bad,n,&r,&v));
            put(bad+at,CORE_SMZ_AUDIO+list);put(bad+v.audio+list,CORE_SMZ_AUDIO+lo);put(bad+v.audio+list+4,0);assert(audio_ok(bad,n,&r,&v));
            put(bad+v.audio+list+4,CORE_SMZ_AUDIO+lo);assert(!audio_ok(bad,n,&r,&v));   /* no terminator */
            put(bad+v.audio+list+4,0);
            for(unsigned q=0;q<sizeof(bad_entry)/sizeof(bad_entry[0]);q++){
                put(bad+v.audio+list,bad_entry[q]);assert(!audio_ok(bad,n,&r,&v));}
            put(bad+v.audio+list,CORE_SMZ_AUDIO+lo);
            for(unsigned q=0;q<sizeof(bad_list)/sizeof(bad_list[0]);q++){
                put(bad+at,bad_list[q]);assert(!audio_ok(bad,n,&r,&v));}
        }
        if(v.nmods){
            /* Core 2.6.1: up to CORE_SMZ_MODULES (32) modules, never more. */
            memcpy(bad,b,n);put(bad+36,CORE_SMZ_MODULES+1);sum(bad,n,&v);assert(!core_smz_validate(&r,&v));
            memcpy(bad,b,n);put(bad+36,0);sum(bad,n,&v);assert(!core_smz_validate(&r,&v));
            memcpy(bad,b,n);at=v.image+v.modules+12;put(bad+at,17);sum(bad,n,&v);assert(!core_smz_validate(&r,&v));
            memcpy(bad,b,n);at=core_smz_be(b+v.image+v.modules+8);
            if(at==CORE_SMZ_NONE)put(bad+v.image+v.modules+8,0); /* init-only module */
            else put(bad+v.image+at,ST_EV_COUNT);
            sum(bad,n,&v);assert(!core_smz_validate(&r,&v));
            if(at!=CORE_SMZ_NONE){
                unsigned invalid[]={ST_EV_COUNT,ST_EV_COUNT+1,0x100,0x104,0x10b,0x110,0x111,0x112,0x113,
                                    0x201,0x301,0x303,0x30b,0x310,0xffffffffu};
                for(unsigned q=0;q<sizeof(invalid)/sizeof(invalid[0]);q++){
                    memcpy(bad,b,n);put(bad+v.image+at,invalid[q]);sum(bad,n,&v);
                    assert(!core_smz_validate(&r,&v));
                }
                for(unsigned event=ST_EV_TRACK_SEND;event<ST_EV_COUNT;event++){
                    memcpy(bad,b,n);put(bad+v.image+at,event);sum(bad,n,&v);
                    assert(core_smz_validate(&r,&v));
                }
                for(unsigned event=0x101;event<=0x103;event++){
                    memcpy(bad,b,n);put(bad+v.image+at,event);sum(bad,n,&v);
                    assert(core_smz_validate(&r,&v));
                }
                for(unsigned q=0;q<2;q++){
                    memcpy(bad,b,n);put(bad+v.image+at,q?0x302:11);sum(bad,n,&v);
                    assert(core_smz_validate(&r,&v));
                }
            }
        }
        free(bad);free(b);
    }
    puts("PASS: OS 1.42 banks, AUDIO initializers, configuration and tempo alias bounds, old/untagged bank refusal, UI layouts/callbacks and checksummed invalid metadata");return 0;
}
