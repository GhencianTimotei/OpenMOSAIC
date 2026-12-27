#include <math.h>
#include <string.h>
#include "om_engine.h"
#include "om_io.h"
#include "om_preset.h"
#include "om_store.h"

/* store keys: 2-21 the first 20 presets, 22 the start counter, 23-26 the rest */
enum { K_SETTINGS, K_CHAIN, K_STARTS = 22 };
static unsigned key(int i) { return (unsigned)(i < 20 ? 2 + i : 3 + i); }
#define VERSION 1
#define SAVE_AFTER_MS 1500
#define SAVE_MIDI_MS  30000      /* automation from a computer must not wear out the flash */

volatile uint8_t om_foot_mode, om_view;
static char s_name[OM_PRESETS][OM_NAME_LEN + 1];
static int s_cur = -1, s_restored;
static int s_tries;                      /* failed saves in a row since the last change */
static int s_midi;                       /* a change since the last save came by MIDI */
static uint32_t s_rev, s_saved_rev, s_seen_rev, s_seen_ms;
static uint8_t s_blob[OM_STORE_MAX], s_set[8], s_set_seen[8];

/* version, count, name[16], tempo, then per module: id length, id,
 * on + 2 * footswitch, n, n floats */
static int pack(const char *name)
{
    unsigned p = 0;
    float t = om_engine_tempo();
    int n = om_engine_count();
    s_blob[p++] = VERSION; s_blob[p++] = (uint8_t)n;
    memset(s_blob + p, 0, OM_NAME_LEN);
    for (int i = 0; i < OM_NAME_LEN && name[i]; i++) s_blob[p + (unsigned)i] = (uint8_t)name[i];
    p += OM_NAME_LEN;
    memcpy(s_blob + p, &t, 4); p += 4;
    for (int i = 0; i < n; i++) {
        const om_node_t *nd = om_engine_node(i);
        unsigned l = (unsigned)strlen(nd->mod->id), k = nd->mod->n_params;
        if (l > 255 || p + 3 + l + 4 * k > sizeof s_blob) return -1;
        s_blob[p++] = (uint8_t)l; memcpy(s_blob + p, nd->mod->id, l); p += l;
        s_blob[p++] = (uint8_t)(nd->enabled | nd->foot << 1); s_blob[p++] = (uint8_t)k;
        memcpy(s_blob + p, nd->value, 4 * k); p += 4 * k;
    }
    return (int)p;
}
/* Builds the chain in s_blob. Returns how many modules could not be loaded. */
static int unpack(unsigned len)
{
    static om_node_cfg_t cfg[OM_NODES_MAX];
    static float val[OM_STORE_MAX / 4];
    unsigned p = 22, nv = 0, n = 0, missing = 0;
    float t;
    if (len < p || s_blob[0] != VERSION || s_blob[1] > OM_NODES_MAX) return -1;
    for (int i = 0; i < s_blob[1]; i++) {
        char id[256];
        unsigned l, k;
        if (p + 1 > len || p + 3 + (l = s_blob[p]) > len) return -1;
        memcpy(id, s_blob + p + 1, l); id[l] = 0; p += 1 + l;
        om_node_cfg_t *c = &cfg[n];
        c->enabled = s_blob[p] & 1; c->foot = s_blob[p++] >> 1 & 3; k = s_blob[p++];
        if (p + 4 * k > len) return -1;
        c->mod = om_module_find(id); c->value = val + nv; c->n = k;
        memcpy(val + nv, s_blob + p, 4 * k); p += 4 * k; nv += k;
        if (c->mod) n++; else missing++;
    }
    memcpy(&t, s_blob + 18, 4);
    if (isfinite(t)) om_engine_set_tempo(t);
    return (int)(missing + n) - om_engine_load(cfg, (int)n);
}

static void settings(uint8_t *b)
{
    memset(b, 0, 8);
    b[0] = VERSION; b[1] = om_volume; b[2] = om_in_mode; b[3] = om_usb_mode; b[4] = (uint8_t)(om_foot_mode | om_view << 1);
    b[5] = (uint8_t)(s_cur + 1); b[6] = (uint8_t)om_preset_modified();
    b[7] = (uint8_t)(om_bt_mode << 6 | (100 - om_bt_volume) / 2);      /* 0, as saved by older versions = off, 100% */
}
static void mark_clean(void) { s_rev = om_engine_rev(); }

int om_state_restore(int safe)
{
    uint8_t b[8];
    int len;
    s_cur = -1; s_restored = 0;
    om_store_mount();
    /* counted up at every start and cleared once the pedal runs properly */
    uint8_t starts = 0;
    if (om_store_get(K_STARTS, &starts, 1) == 1 && starts >= 2) safe = 1;
    if (starts < 200) starts++;
    om_store_put(K_STARTS, &starts, 1);
    for (int i = 0; i < OM_PRESETS; i++) {
        s_name[i][0] = 0;
        if (om_store_get(key(i), s_blob, sizeof s_blob) >= 22) {
            memcpy(s_name[i], s_blob + 2, OM_NAME_LEN);
            if (!s_name[i][0]) strcpy(s_name[i], "?");
        }
    }
    memset(b, 0, sizeof b);
    if (om_store_get(K_SETTINGS, b, sizeof b) == 8 && b[0] == VERSION) {
        om_volume = b[1] <= 100 ? b[1] : 100;
        om_in_mode = b[2] <= OM_IN_OFF ? b[2] : OM_IN_LEFT;
        om_usb_mode = b[3] ? OM_USB_FX : OM_USB_MIX;
        om_foot_mode = b[4] & 1; om_view = b[4] >> 1 & 1;
        om_bt_mode = b[7] >> 6 <= OM_BT_FX ? b[7] >> 6 : OM_BT_OFF;
        om_bt_volume = (uint8_t)((b[7] & 63) <= 50 ? 100 - 2 * (b[7] & 63) : 0);
    } else memset(b, 0, sizeof b);
    if (!safe && (len = om_store_get(K_CHAIN, s_blob, sizeof s_blob)) > 0 && unpack((unsigned)len) >= 0) {
        s_restored = 1;
        if (b[5] && b[5] <= OM_PRESETS && s_name[b[5] - 1][0]) s_cur = b[5] - 1;
    } else { om_engine_load(0, 0); om_engine_load_default(); }
    mark_clean();
    if (s_restored && b[6]) s_rev--;            /* still differs from its preset */
    s_saved_rev = s_seen_rev = om_engine_rev();
    settings(s_set); memcpy(s_set_seen, s_set, 8);
    return s_restored ? 1 : safe ? -1 : 0;
}
void om_state_confirm(void) { om_store_put(K_STARTS, 0, 0); }

#define RETRY_MS  10000
#define MAX_TRIES 6
int om_state_flush(void)
{
    int bad = 0;
    uint8_t b[8];
    uint32_t rev = om_engine_rev();
    settings(b);
    if (rev != s_saved_rev) {
        int n = pack("");
        if (n > 0 && !om_store_put(K_CHAIN, s_blob, (unsigned)n)) s_saved_rev = rev; else bad = -1;
    }
    if (memcmp(b, s_set, 8)) { if (om_store_put(K_SETTINGS, b, 8)) bad = -1; else memcpy(s_set, b, 8); }
    return bad;
}
void om_state_by_midi(void) { s_midi = 1; }
/* Waits until nothing has changed for a moment, so turning a knob is one write.
 * A failed save is tried again a few times, not for ever. */
int om_state_tick(uint32_t now)
{
    uint8_t b[8];
    uint32_t rev = om_engine_rev();
    settings(b);
    if (rev != s_seen_rev || memcmp(b, s_set_seen, 8)) { s_seen_rev = rev; memcpy(s_set_seen, b, 8); s_seen_ms = now; s_tries = 0; return 0; }
    if (s_tries >= MAX_TRIES || now - s_seen_ms < (s_tries ? RETRY_MS : s_midi ? SAVE_MIDI_MS : SAVE_AFTER_MS)) return 0;
    if (!om_state_flush()) { s_tries = s_midi = 0; return 0; }
    s_tries++; s_seen_ms = now;
    return -1;
}

const char *om_preset_name(int i) { return i >= 0 && i < OM_PRESETS && s_name[i][0] ? s_name[i] : 0; }
int om_preset_current(void) { return s_cur; }
int om_preset_modified(void) { return s_cur >= 0 && om_engine_rev() != s_rev; }

int om_preset_save(int i, const char *name)
{
    char nm[OM_NAME_LEN + 1] = { 0 };
    int n;
    if (i < 0 || i >= OM_PRESETS) return -1;
    strncpy(nm, name && name[0] ? name : "Preset", OM_NAME_LEN);
    n = pack(nm);
    if (n < 0 || om_store_put(key(i), s_blob, (unsigned)n)) return -1;
    strcpy(s_name[i], nm);
    s_cur = i; mark_clean();
    return 0;
}
int om_preset_load(int i)
{
    int len, r;
    if (!om_preset_name(i) || (len = om_store_get(key(i), s_blob, sizeof s_blob)) <= 0) return -1;
    r = unpack((unsigned)len);
    if (r < 0) return r;
    s_cur = i; mark_clean();
    return r;
}
int om_preset_erase(int i)
{
    if (!om_preset_name(i) || om_store_put(key(i), 0, 0)) return -1;
    s_name[i][0] = 0;
    if (s_cur == i) s_cur = -1;
    return 0;
}
const uint8_t *om_preset_read(int i, unsigned *len)
{
    int n = om_preset_name(i) ? om_store_get(key(i), s_blob, sizeof s_blob) : 0;
    *len = n > 0 ? (unsigned)n : 0;
    return n > 0 ? s_blob : 0;
}
static int valid(const uint8_t *d, unsigned len)
{
    unsigned p = 22;
    float f;
    if (len < p || len > OM_STORE_MAX || d[0] != VERSION || d[1] > OM_NODES_MAX || !d[2]) return 0;
    for (unsigned i = 0; i < OM_NAME_LEN && d[2 + i]; i++) if (d[2 + i] < 0x20 || d[2 + i] > 0x7e) return 0;
    for (int i = 0; i < d[1]; i++) {
        if (p + 1 > len || (p += 1u + d[p]) + 2 > len) return 0;
        unsigned k = d[p + 1];
        p += 2;
        if (p + 4 * k > len) return 0;
        for (; k; k--, p += 4) { memcpy(&f, d + p, 4); if (!isfinite(f)) return 0; }
    }
    return p == len;
}
int om_preset_write(int i, const uint8_t *d, unsigned len)
{
    if (i < 0 || i >= OM_PRESETS) return -1;
    if (!valid(d, len)) return -2;
    /* the same again: spare the flash */
    if (!(om_preset_name(i) && om_store_get(key(i), s_blob, sizeof s_blob) == (int)len && !memcmp(s_blob, d, len))) {
        if (om_store_put(key(i), d, len)) return -1;
        if (s_cur == i) s_rev = om_engine_rev() - 1;        /* what plays now is no longer what is saved */
    }
    memset(s_name[i], 0, sizeof s_name[i]); memcpy(s_name[i], d + 2, OM_NAME_LEN);
    return 0;
}
int om_preset_step(int dir)
{
    int from = s_cur < 0 ? (dir > 0 ? -1 : OM_PRESETS) : s_cur;
    for (int k = 1; k <= OM_PRESETS; k++) {
        int i = ((from + dir * k) % OM_PRESETS + OM_PRESETS) % OM_PRESETS;
        if (s_name[i][0]) return i;
    }
    return -1;
}
