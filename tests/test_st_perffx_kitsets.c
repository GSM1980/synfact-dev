/* SPDX-License-Identifier: GPL-2.0-or-later
 * Performance FX: MASHUP's arrow sets saved with each Kit
 * (mods/perffx-st/mashup/kitsets.c), on a 32-bit host.
 *
 *  - the record: 1,000,000 random sets and the extremes go through pack and
 *    unpack unchanged; four neutral sets write 22 zero bytes and an all-zero
 *    record reads neutral; every single-bit change of a record is refused;
 *    a number beyond 24 values with a right hash is refused;
 *  - the slot: KIT_ENCODE writes exactly the two gaps (14d2h..14dfh and
 *    15f8h..15ffh) of a known slot and nothing of an unknown one;
 *  - the lifecycle: KIT_DECODE (a known slot, an unknown one), COPY and
 *    RELOCATE between live Kits and to a Kit outside the live array (kept
 *    while its bytes stay, forgotten when they change or are freed), NEW,
 *    PROJECT_NEW;
 *  - touched sets reach kit_changed once per Kit, and only for live Kits.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PFK_HOST_TEST 1
#include "../mods/perffx-st/mashup/kitsets.c"

const br_s32 mu_knob_lo[MU_KNOBS] = {-100, 0, 1, 10, 0, 0}, mu_knob_hi[MU_KNOBS] = {100, 100, 12, 100, 100, 100};
const br_s32 mu_knob_def[MU_KNOBS] = {0, 0, 1, 100, 0, 100};

static int failures;
#define CHECK(c, ...) do {if (!(c)) {printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); failures++; return;}} while (0)
static unsigned rng = 0x2545f491u;
static unsigned rnd(void) {rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng;}
static void random_sets(s8 *v)
{
    for (unsigned i = 0; i < PFK_VALUES; i++) {
        unsigned k = i % MU_KNOBS;
        v[i] = (s8)(mu_knob_lo[k] + (int)(rnd() % (unsigned)(mu_knob_hi[k] - mu_knob_lo[k] + 1)));
    }
}
static unsigned changed[PFK_KITS + 1], calls;
static int kit_changed(unsigned k) {changed[k < PFK_KITS ? k : PFK_KITS]++; calls++; return 1;}
static unsigned kit_slot(unsigned a) {(void)a; return 0;}
static const struct st_persistence_api fake = {20, kit_slot, 0, 0, kit_changed, 0};

static void test_record(void)
{
    s8 v[PFK_VALUES], w[PFK_VALUES];
    u8 r[PFK_RECORD_BYTES], z[PFK_RECORD_BYTES] = {0};
    for (unsigned n = 0; n < 1000000; n++) {
        random_sets(v);
        if (n == 1) for (unsigned i = 0; i < PFK_VALUES; i++) v[i] = (s8)mu_knob_hi[i % MU_KNOBS];
        if (n == 2) for (unsigned i = 0; i < PFK_VALUES; i++) v[i] = (s8)mu_knob_lo[i % MU_KNOBS];
        pfk_pack(r, v);
        CHECK(pfk_unpack(r, w) == 1 && !memcmp(v, w, sizeof v), "round trip %u", n);
    }
    neutral(v);
    pfk_pack(r, v);
    CHECK(!memcmp(r, z, sizeof r), "neutral writes zeros");
    CHECK(pfk_unpack(z, w) == 0 && !memcmp(v, w, sizeof v), "zeros read neutral");
    random_sets(v);
    pfk_pack(r, v);
    for (unsigned bit = 0; bit < 8 * PFK_RECORD_BYTES; bit++) {
        r[bit >> 3] ^= (u8)(1u << (bit & 7));
        CHECK(pfk_unpack(r, w) == 0, "bit %u accepted", bit);
        for (unsigned i = 0; i < PFK_VALUES; i++) CHECK(w[i] == mu_knob_def[i % MU_KNOBS], "bit %u: not neutral", bit);
        r[bit >> 3] ^= (u8)(1u << (bit & 7));
    }
    memset(r, 0xff, PFK_NUMBER_BYTES);       /* beyond 24 values, hash right */
    {
        u32 h = fnv(0x811c9dc5u ^ SALT, r, PFK_NUMBER_BYTES);
        r[19] = (u8)(h >> 16); r[20] = (u8)(h >> 8); r[21] = (u8)h;
    }
    CHECK(pfk_unpack(r, w) == 0, "an overflowing number accepted");
    printf("record: 1,000,000 random sets and the extremes round-trip in 22 bytes; neutral is zeros; "
           "176 single-bit changes and an overflowing number refused\n");
}

#define KIT(k) (ST_KIT_BASE + (k) * ST_KIT_BYTES)
static void ev(u32 kind, u32 a, u32 b, u32 n) {u32 e[4] = {kind, a, b, n}; pfk_meta(e);}

static void test_lifecycle(void)
{
    u8 *container = malloc(KIT_SLOTS + PFK_KITS * KIT_SLOT + 16), *loose = malloc(KIT_SLOT), *kit = malloc(ST_KIT_BYTES);
    u32 c = (u32)container, slot5 = c + KIT_SLOTS + 5 * KIT_SLOT;
    s8 v[PFK_VALUES], w[PFK_VALUES], n[PFK_VALUES];
    struct st_machine_host_api host;
    CHECK(container && loose && kit, "memory");
    memset(&host, 0, sizeof host);
    host.version = 26; host.persistence = &fake;
    pfk_init(&host);
    neutral(n);
    for (unsigned k = 0; k <= PFK_KITS; k++) CHECK(!memcmp(live[k], n, sizeof n), "init neutral");
    memset(container, 0xa5, KIT_SLOTS + PFK_KITS * KIT_SLOT);
    random_sets(v);
    copy(live[5], v);
    ev(ST_SOUND_KIT_ENCODE, slot5, KIT(5), c);
    for (u32 i = 0; i < KIT_SLOT; i++) {
        int ours = (i >= PFK_RECORD_A && i < PFK_RECORD_A + PFK_RECORD_A_BYTES) || (i >= PFK_RECORD_B && i < KIT_SLOT);
        CHECK(ours || ((u8 *)slot5)[i] == 0xa5, "encode wrote outside the gaps at %x", i);
    }
    memset(loose, 0xa5, KIT_SLOT);
    ev(ST_SOUND_KIT_ENCODE, (u32)loose, KIT(5), 0);      /* not a known slot */
    for (u32 i = 0; i < KIT_SLOT; i++) CHECK(loose[i] == 0xa5, "an unknown slot written at %x", i);
    ev(ST_SOUND_KIT_DECODE, KIT(7), slot5, c);
    CHECK(!memcmp(live[7], v, sizeof v), "decode into Kit 8");
    ev(ST_SOUND_KIT_DECODE, KIT(8), (u32)loose, 0);      /* unknown: neutral */
    CHECK(!memcmp(live[8], n, sizeof n), "an unknown slot reads neutral");
    ev(ST_SOUND_COPY, KIT(9), KIT(7), ST_KIT_BYTES);
    CHECK(!memcmp(live[9], v, sizeof v), "copy");
    ev(ST_SOUND_COPY, KIT(10), KIT(7), 0x123);           /* a Sound, not a Kit */
    CHECK(!memcmp(live[10], n, sizeof n), "a Sound copy moves no sets");
    memset(kit, 0x3c, ST_KIT_BYTES);
    ev(ST_SOUND_COPY, (u32)kit, KIT(7), ST_KIT_BYTES);   /* to a clipboard Kit */
    sets_of((u32)kit, w);
    CHECK(!memcmp(w, v, sizeof v), "side table");
    ev(ST_SOUND_COPY, KIT(11), (u32)kit, ST_KIT_BYTES);  /* pasted back */
    CHECK(!memcmp(live[11], v, sizeof v), "paste");
    kit[100] ^= 1;                                       /* its bytes changed: forgotten */
    sets_of((u32)kit, w);
    CHECK(!memcmp(w, n, sizeof n), "a stale side entry used");
    kit[100] ^= 1;
    ev(ST_SOUND_COPY, (u32)kit, KIT(7), ST_KIT_BYTES);
    ev(ST_SOUND_FREE, (u32)kit, 0, ST_KIT_BYTES);
    sets_of((u32)kit, w);
    CHECK(!memcmp(w, n, sizeof n), "a freed Kit kept its sets");
    ev(ST_SOUND_RELOCATE, KIT(12), KIT(9), ST_KIT_BYTES);
    CHECK(!memcmp(live[12], v, sizeof v), "relocate");
    ev(ST_SOUND_NEW, KIT(12), 0, ST_KIT_BYTES);
    CHECK(!memcmp(live[12], n, sizeof n), "new Kit neutral");
    ev(ST_SOUND_PROJECT_NEW, c, 0, 0);
    for (u32 k = 0; k < PFK_KITS; k++) {
        u32 s = c + KIT_SLOTS + k * KIT_SLOT;
        for (u32 i = 0; i < PFK_RECORD_A_BYTES; i++) CHECK(((u8 *)s)[PFK_RECORD_A + i] == 0, "project new A");
        for (u32 i = 0; i < 8; i++) CHECK(((u8 *)s)[PFK_RECORD_B + i] == 0, "project new B");
        CHECK(((u8 *)s)[PFK_RECORD_A - 1] == 0xa5 && ((u8 *)s)[PFK_RECORD_A + 14] == 0xa5 && ((u8 *)s)[PFK_RECORD_B - 1] == 0xa5,
              "project new wrote outside the gaps");
    }
    ev(ST_SOUND_KIT_DECODE, KIT(7), slot5, c);
    CHECK(!memcmp(live[7], n, sizeof n), "a cleared slot reads neutral");
    CHECK(mutex[0] == mutex[1] && mutex[0] > 10, "every event under the mutex");
    memset(changed, 0, sizeof changed); calls = 0;
    mu_kit_touch(&live[3][7]); mu_kit_touch(&live[3][0]); mu_kit_touch(&live[127][23]);
    mu_kit_touch(&live[PFK_KITS][0]);                    /* no live Kit plays: nothing to save */
    pfk_commit();
    CHECK(calls == 2 && changed[3] == 1 && changed[127] == 1, "kit_changed %u", calls);
    pfk_commit();
    CHECK(calls == 2, "committed twice");
    free(container); free(loose); free(kit);
    printf("kits: encode writes only the two gaps of a known slot; decode, copy, paste, relocate, new, free and project new "
           "follow the Kit; a changed clipboard Kit is forgotten; touched live Kits re-encoded once\n");
}

int main(void)
{
    test_record();
    test_lifecycle();
    if (failures) {printf("FAIL: %d\n", failures); return 1;}
    printf("PASS: Performance FX arrow sets saved with the Kit\n");
    return 0;
}
