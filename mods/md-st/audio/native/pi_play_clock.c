/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pi_play_clock.h"

#if defined(__GNUC__) && (defined(__mcoldfire__) || defined(__mcfv4__))
#pragma GCC optimize ("O2", "no-peel-loops", "no-unroll-loops", "no-tree-loop-distribute-patterns")
#endif

typedef uint32_t __attribute__((may_alias)) md_pi_clock_word;
#define WORDS(array) ((md_pi_clock_word *)(void *)(array))

enum { PUBLISH = 1u, TRIGGER = 2u, FIRST = 4u };

static unsigned md_pi_publish(md_pi_clock_word *current, const md_pi_clock_word *next)
{
    const uint32_t d0 = current[0] ^ next[0], d1 = current[1] ^ next[1];
    const uint32_t d2 = current[2] ^ next[2], d3 = current[3] ^ next[3];
    const uint32_t d4 = current[4] ^ next[4], d5 = current[5] ^ next[5];
    const uint32_t d6 = current[6] ^ next[6], d7 = current[7] ^ next[7];
    if (!(d0 | d1 | d2 | d3 | d4 | d5 | d6 | d7)) return 0;
    for (unsigned i = 0; i < 8; ++i) current[i] = next[i];
    return PUBLISH;
}

/* The old clock's last_raw is never read. Keep its storage and use the
 * first word to remember that activation may have overwritten controls. */
unsigned md_pi_play_boundary(mdkit_control_clock *c, md_pi_play_events *e)
{
    md_pi_clock_word *raw = WORDS(c->raw), *pending = WORDS(c->pending);
    md_pi_clock_word *current = WORDS(c->current), *target = WORDS(c->target);
    const unsigned block = c->block++;
    unsigned result = 0;
    if (c->pending_valid && block >= c->publish_block) {
        c->pending_valid = 0;
        if (!e->trigger)
            result = md_pi_publish(current, pending) | e->last_raw[0];
    }
    if (block == c->next_update) {
        unsigned differs = 0;
        for (unsigned i = 0; i < 8; ++i) {
            const uint32_t prev = raw[i];
            pending[i] = prev;
            raw[i] = (3u * prev + 128u * target[i]) >> 2;
            differs |= current[i] ^ prev;
        }
        /* A trigger may publish a different raw during this same boundary. */
        c->pending_valid = !!(differs | e->last_raw[0] | e->trigger);
        c->publish_block = block + 1u;
        c->next_update = block + 12u;
    }
    if (e->targets) {
        for (unsigned i = 0; i < 8; ++i)
            if (e->targets & (1u << i)) target[i] = e->queued[i];
        e->targets = 0;
    }
    if (e->trigger) {
        const unsigned first = !e->triggered;
        result = md_pi_publish(current, raw) | TRIGGER | e->last_raw[0];
        if (first) result |= PUBLISH | FIRST;
        e->last_raw[0] = first;
        e->trigger = 0;
        e->triggered = 1;
    } else if (result & PUBLISH) {
        e->last_raw[0] = 0;
    }
    return result;
}
