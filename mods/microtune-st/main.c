/* SPDX-License-Identifier: GPL-2.0-or-later
 * microtune-st: microtuning on the 12 audio tracks. See README.md.
 *
 * The host API 25 pitch service supplies the final MAIN pitches, voice
 * owners and detune. The IRQ reads the active tuning table; SETTINGS
 * prepares the other table and publishes it in one pointer store.
 *
 * In SETTINGS > MICRO TUNE, TUNING picks OFF or a factory tuning; TUNE ROOT the note the
 * tuning starts from; TRACKS which of the 12 tracks it applies to
 * (LEFT/RIGHT pick a track or ALL, YES switches it); A4 the reference pitch
 * in Hz (400..480, LEFT/RIGHT 1 Hz, YES back to 440). YES steps forward on
 * TUNING and TUNE ROOT, LEFT/RIGHT step either way. With host API 20+ the
 * choice is kept in the core's preferences (key ST_PREF_MICROTUNE: tuning,
 * root, track mask; key ST_PREF_MICROTUNE_A4: Hz) across power-off.
 *
 * The A4 reference includes the scale's offset at A4. POLY voices use their
 * owner's selection and keep their original UNISON detune.
 */
#include <syntakt/modules.h>
#include <syntakt/host.h>
#include <syntakt/persist.h>
#include <syntakt/settings-icon.h>
#include "tune.h"
#include "tunings.h"

#define MT_TRACKS ST_PITCH_TRACKS
#define INVALIDATE ((void (*)(void *))0x400ffe22u)   /* (view + 0x38): redraw */
#define MENU_NEW ((void *(*)(unsigned int))0x4010394cu)
#define LIST_INIT ((void (*)(void *,const char *,unsigned int,int,int,int,int,unsigned int,unsigned int))0x400f53e0u)
#define LIST_SELECT ((void (*)(void *,unsigned int,unsigned int))0x400f9d4cu)
#define VIEW_OPAQUE ((void (*)(void *,unsigned int))0x400ffcb8u)
#define VIEW_PUSH ((unsigned int (*)(void *,void *,unsigned int))0x40100d86u)
#define SHARED_DROP ((void (*)(void *))0x4016dfacu)

unsigned int mt_tuning __attribute__((section(".data"))) = 0;   /* 0 off, 1..MT_FACTORY */
unsigned int mt_root __attribute__((section(".data"))) = 0;     /* 0 = C .. 11 = B */
unsigned int mt_mask __attribute__((section(".data"))) = 0xfffu; /* bit t: track t+1 is tuned */
unsigned int mt_a4 __attribute__((section(".data"))) = 440;       /* reference pitch in Hz */
unsigned int mt_cursor __attribute__((section(".data"))) = 12;  /* TRACKS row: 0..11 a track, 12 ALL */
static const struct st_machine_host_api *mt_host __attribute__((section(".data"))) = 0;
static unsigned int mt_token __attribute__((section(".data"))) = 0;

/* Two tables: the settings task fills the one MAIN is not reading, then
 * switches the pointer with one aligned word store. NULL is off. */
struct mt_live_table { struct mt_table t; unsigned int mask; mt_s32 a4; };
static struct mt_live_table mt_tables[2] __attribute__((section(".data")));
static struct mt_live_table *volatile mt_live __attribute__((section(".data"))) = 0;
static void mt_apply(void)
{
    struct mt_live_table *previous = mt_live;
    struct mt_live_table *t;
    if (mt_mask & 0xfffu) {
        t = previous == &mt_tables[0] ? &mt_tables[1] : &mt_tables[0];
        mt_prepare(&t->t, mt_factory[mt_tuning && mt_tuning <= MT_FACTORY ? mt_tuning - 1 : 0], (int)mt_root);
        t->mask = mt_mask & 0xfffu;
        t->a4 = mt_a4 >= MT_A4_MIN && mt_a4 <= MT_A4_MAX ? mt_a4_q16[mt_a4 - MT_A4_MIN] : 0;
        t->a4 -= mt_map(&t->t, 69 << 16) - (69 << 16);
        if (!t->t.flat || t->a4) {
            mt_live = t;
            if (!previous) mt_host->pitch->enable(mt_token, 1);
            return;
        }
    }
    if (previous) mt_host->pitch->enable(mt_token, 0);
    mt_live = 0;
}

/* The core's preferences (host API 20, task only): {tuning, root, track
 * mask} and, in a record of its own so a change of one never rewrites the
 * other, {A4 Hz}. A record of another length reads as absent. */
static void mt_prefs(unsigned int write)
{
    unsigned int v[3] = {mt_tuning, mt_root, mt_mask}, a[1] = {mt_a4};
    if (!mt_host || mt_host->version < 20 || !mt_host->persistence) return;
    if (write == 2u) { mt_host->persistence->preferences(ST_PREF_MICROTUNE_A4, a, 1, 1); return; }
    if (write) { mt_host->persistence->preferences(ST_PREF_MICROTUNE, v, 3, 1); return; }
    if (mt_host->persistence->preferences(ST_PREF_MICROTUNE, v, 3, 0) == 1 &&
        v[0] <= MT_FACTORY && v[1] < 12u && v[2] <= 0xfffu) { mt_tuning = v[0]; mt_root = v[1]; mt_mask = v[2]; }
    if (mt_host->persistence->preferences(ST_PREF_MICROTUNE_A4, a, 1, 0) == 1 &&
        a[0] >= MT_A4_MIN && a[0] <= MT_A4_MAX) mt_a4 = a[0];
}

/* Transform the underlying note before restoring each voice's UNISON offset. */
void mt_pitch(int *p, const unsigned char *owners, const int *detune)
{
    const struct mt_live_table *t = mt_live;
    unsigned int i;
    if (!t) return;
    for (i = 0; i < MT_TRACKS; i++) {
        int bias;
        if (!(t->mask >> owners[i] & 1u)) continue;
        bias = detune ? detune[i] : 0;
        p[i] = mt_map(&t->t, p[i] - bias) + bias + t->a4;
    }
}

/* SETTINGS rows: the four MenuItem callbacks (label, select, draw, change),
 * added with the host's additem. The OS calls them through std::function
 * invokers: select(storage, item), change(storage, item, amount) with amount
 * -1 for LEFT and +1 for RIGHT (the encoder: its accelerated step, signed). */
static char mt_line[24] __attribute__((section(".data")));
static unsigned int mt_list_vtable[19] __attribute__((section(".data")));
static const char mt_notes[12][3] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

static const char *mt_compose(const char *head, const char *tail)
{
    unsigned int i = 0;
    while (*head && i < sizeof mt_line - 1) mt_line[i++] = *head++;
    while (*tail && i < sizeof mt_line - 1) mt_line[i++] = *tail++;
    mt_line[i] = 0;
    return mt_line;
}
const char *mt_tuning_text(void)
{
    return mt_compose("TUNING: ", mt_tuning ? mt_factory_name[mt_tuning - 1] : "OFF");
}
const char *mt_root_text(void) { return mt_compose("TUNE ROOT: ", mt_notes[mt_root % 12u]); }
static const char mt_trk[13][8] = {"T1 ", "T2 ", "T3 ", "T4 ", "T5 ", "T6 ", "T7 ", "T8 ", "T9 ", "T10 ", "T11 ", "T12 ", "ALL "};
const char *mt_a4_text(void)
{
    char n[4] = {(char)('0' + mt_a4 / 100u % 10u), (char)('0' + mt_a4 / 10u % 10u), (char)('0' + mt_a4 % 10u), 0};
    mt_compose("A4: ", n);
    return mt_compose(mt_line, " HZ");
}
static unsigned int mt_owner_bits(void)
{
    unsigned int i, bits = 0;
    for (i = 0; i < MT_TRACKS; i++) bits |= 1u << mt_host->pitch->owners[i];
    return bits;
}
const char *mt_tracks_text(void)
{
    unsigned int c = mt_cursor > 12u ? 12u : mt_cursor;
    unsigned int on, owner;
    mt_compose("TRACKS: ", mt_trk[c]);
    if (c == 12u) {
        unsigned int bits = mt_owner_bits();
        return mt_compose(mt_line, (mt_mask & bits) == bits ? "ON" : (mt_mask & bits) ? "SOME" : "OFF");
    }
    owner = mt_host->pitch->owners[c];
    on = mt_mask >> owner & 1u;
    if (owner != c) mt_compose(mt_line, mt_trk[owner]);
    return mt_compose(mt_line, on ? "ON" : "OFF");
}

/* label(item) -> std::string, built in place at a0 from the C string */
#define MT_LABEL(name, text)                                   \
    __asm__(".text\n.globl " #name "\n" #name ":\n"             \
            "  move.l %a0,-(%sp)\n"                             \
            "  jsr " #text "\n"                                 \
            "  move.l (%sp),%a0\n"                              \
            "  pea 3(%sp)\n"                                    \
            "  move.l %d0,-(%sp)\n"                             \
            "  move.l %a0,-(%sp)\n"                             \
            "  jsr 0x401bf31e\n"                                \
            "  lea 12(%sp),%sp\n"                               \
            "  move.l (%sp)+,%d0\n"                             \
            "  rts\n")
MT_LABEL(mt_tuning_label, mt_tuning_text);
MT_LABEL(mt_root_label, mt_root_text);
MT_LABEL(mt_tracks_label, mt_tracks_text);
MT_LABEL(mt_a4_label, mt_a4_text);

const char *mt_menu_text(void) { return "MICRO TUNE"; }
MT_LABEL(mt_menu_label, mt_menu_text);

static void mt_changed(const unsigned int *fn, unsigned int record)
{
    mt_apply();
    mt_prefs(record);
    if (fn && fn[0]) INVALIDATE((char *)fn[0] + 0x38);
}
void mt_tuning_select(const unsigned int *fn) { mt_tuning = (mt_tuning + 1u) % (MT_FACTORY + 1u); mt_changed(fn, 1); }
void mt_tuning_change(const unsigned int *fn, void *item, int amount)
{
    mt_tuning = (mt_tuning + (amount > 0 ? 1u : MT_FACTORY)) % (MT_FACTORY + 1u);
    mt_changed(fn, 1);
}
void mt_root_select(const unsigned int *fn) { mt_root = (mt_root + 1u) % 12u; mt_changed(fn, 1); }
void mt_root_change(const unsigned int *fn, void *item, int amount)
{
    mt_root = (mt_root + (amount > 0 ? 1u : 11u)) % 12u;
    mt_changed(fn, 1);
}
void mt_tracks_select(const unsigned int *fn)
{
    if (mt_cursor >= 12u) {
        unsigned int bits = mt_owner_bits();
        mt_mask = (mt_mask & bits) == bits ? 0u : 0xfffu;
    } else mt_mask ^= 1u << mt_host->pitch->owners[mt_cursor];
    mt_changed(fn, 1);
}
void mt_tracks_change(const unsigned int *fn, void *item, int amount)
{
    mt_cursor = (mt_cursor + (amount > 0 ? 1u : 12u)) % 13u;
    if (fn && fn[0]) INVALIDATE((char *)fn[0] + 0x38);      /* the cursor is not stored: no write */
}
void mt_a4_select(const unsigned int *fn) { mt_a4 = 440; mt_changed(fn, 2); }
void mt_a4_change(const unsigned int *fn, void *item, int amount)
{
    if (amount > 0 && mt_a4 < MT_A4_MAX) mt_a4++;
    else if (amount <= 0 && mt_a4 > MT_A4_MIN) mt_a4--;
    mt_changed(fn, 2);
}
void mt_draw(const unsigned int *fn, void *item, void *bmp, int x, int y)
{
    (void)fn; (void)item; (void)bmp; (void)x; (void)y;
}
static void mt_draw_menu(void *iface, void *bmp)
{
    ((void (*)(void *,void *))0x400f5af6u)(iface, bmp);
    ((void (*)(void *,int,int,int,int,unsigned int))0x400f7fb6u)(bmp, 0, 54, 127, 63, 0);
}

void mt_open_menu(void *const *fn)
{
    extern void mt_tuning_label(void), mt_root_label(void), mt_tracks_label(void), mt_a4_label(void);
    static const void *tuning[4] = {(const void *)mt_tuning_label, (const void *)mt_tuning_select,
                                    (const void *)mt_draw, (const void *)mt_tuning_change};
    static const void *root[4] = {(const void *)mt_root_label, (const void *)mt_root_select,
                                  (const void *)mt_draw, (const void *)mt_root_change};
    static const void *tracks[4] = {(const void *)mt_tracks_label, (const void *)mt_tracks_select,
                                    (const void *)mt_draw, (const void *)mt_tracks_change};
    static const void *a4[4] = {(const void *)mt_a4_label, (const void *)mt_a4_select,
                                (const void *)mt_draw, (const void *)mt_a4_change};
    unsigned int *owner, i;
    const unsigned int *native_vtable;
    unsigned char *view;
    void *pair[2], *manager;

    if (!fn || !fn[0] || !(manager = *(void **)((unsigned char *)fn[0] + 0x64))) return;
    /* As in Sample Manager, the shared control block calls the view's
     * virtual destructor; the view manager owns the list after push. */
    owner = MENU_NEW(16 + 0x1c0);
    if ((unsigned int)owner < 0x40000000u) return;
    view = (unsigned char *)(owner + 4);
    owner[0] = 0x401c9910u;
    owner[1] = owner[2] = 1;
    owner[3] = (unsigned int)view;
    /* Leave the top ten pixels available for the System Info meter. */
    LIST_INIT(view, "MICRO TUNE", 128, 0, 0, 127, 53, 10, 1);
    *(unsigned int *)(view + 0x84) = 17;
    native_vtable = *(const unsigned int **)(view + 0x38) - 2;
    for (i = 0; i < 19; i++) mt_list_vtable[i] = native_vtable[i];
    mt_list_vtable[2 + 4] = (unsigned int)mt_draw_menu;
    *(unsigned int **)(view + 0x38) = mt_list_vtable + 2;
    VIEW_OPAQUE(view + 0x38, 1);
    mt_host->additem(view, tuning);
    mt_host->additem(view, root);
    mt_host->additem(view, tracks);
    mt_host->additem(view, a4);
    LIST_SELECT(view, 0, 0);
    pair[0] = view + 0x38;
    pair[1] = owner;
    VIEW_PUSH(manager, pair, 0);
    SHARED_DROP(pair + 1);
}

void mt_menu_icon(const unsigned int *fn, void *item, void *bmp, int x, int y)
{
    /* Tuning fork. */
    static const unsigned int pixels[9] = {
        0, 0, 0x0f800000u, 0x90000000u, 0xf0000000u,
        0x90000000u, 0x0f800000u, 0, 0
    };
    (void)fn; (void)item;
    st_settings_icon(bmp, x, y, pixels);
}

static void mt_menu_change(const unsigned int *fn, void *item, int amount)
{
    (void)fn; (void)item; (void)amount;
}

void mt_settings(void *menu)
{
    extern void mt_menu_label(void);
    static const void *row[4] = {mt_menu_label, mt_open_menu, mt_menu_icon, mt_menu_change};
    if (mt_host) mt_host->additem(menu, row);
}

static int initialize(const struct st_smz_api *api)
{
    const struct st_machine_host_api *h;
    if (!api || !api->ui || !(h = api->ui->host) || h->version < 25 || !h->pitch ||
        !h->pitch->subscribe || !h->pitch->enable || !h->pitch->owners) return 1;
    mt_token = h->pitch->subscribe(mt_pitch);
    if (!mt_token) return 1;
    mt_host = h;
    mt_prefs(0);
    mt_apply();
    return 0;
}

static const struct st_smz_subscription subscriptions[] = {
    {ST_EV_SETTINGS, (void (*)(void))mt_settings}};
const struct st_smz_module microtune_module = {"MICROTUNE", initialize, subscriptions, 1};
