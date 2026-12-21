/* SPDX-License-Identifier: GPL-2.0-or-later
 * Host driver for ACID GEN's generator (mods/acid-gen-st/gen.c), for
 * tests/test_acid_gen.py. One command per line on stdin:
 *   g length track_note mask root density accent slide range octave mutate seed
 *   m (same fields; mutates the last line)
 * Each prints: length, then trig/note/accent/slide per step, then the seed.
 */
#include <stdio.h>
#include "gen.h"
int main(void)
{
    static struct acid_line line;
    char op;unsigned int length,mask,i,seed;int note,root;
    struct acid_gen_params p;struct acid_gen_scale s;
    while(scanf(" %c %u %d %u %d %u %u %u %u %u %u %u",&op,&length,&note,&mask,&root,
                &p.density,&p.accent,&p.slide,&p.range,&p.octave,&p.mutate,&seed)==12){
        s.mask=mask;s.root=root;
        if(op=='g')acid_gen_generate(&line,length,note,&s,&p,&seed);
        else acid_gen_mutate(&line,note,&s,&p,&seed);
        printf("%u",line.length);
        for(i=0;i<line.length;i++)printf(" %u,%u,%u,%u",line.trig[i],line.note[i],line.accent[i],line.slide[i]);
        printf(" | %u\n",seed);
    }
    return 0;
}
