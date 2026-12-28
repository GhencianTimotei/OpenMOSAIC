/* Remote control by an app, see om_remote.h. */
#include <math.h>
#include <string.h>
#include "om_engine.h"
#include "om_ir.h"
#include "om_midi.h"
#include "om_nam.h"
#include "om_preset.h"
#include "om_remote.h"
#include "om_store.h"
#include "om_tuner.h"

/* ---- in: messages waiting for the control thread -------------------------- */
#define IN_N   64
#define IN_LEN 60
static struct { uint8_t n, d[IN_LEN]; } s_inq[IN_N];
static volatile uint32_t s_iw, s_ir;
static volatile uint8_t s_lost;             /* the link went away */
static volatile uint8_t s_via, s_watch;     /* the app is on: 0 USB, 1 Bluetooth; it is listening */
static void drop(void);

void om_remote_post(const uint8_t *d, unsigned n, int wireless)
{
    if (!n || n > IN_LEN) return;
    unsigned long l = om_port_lock();
    if (wireless != s_via) {
        if (wireless && s_watch) { om_port_unlock(l); return; }     /* USB wins */
        drop(); s_via = (uint8_t)wireless;
    }
    if (d[0] == 0x10 && s_iw != s_ir) {     /* a turning knob: only its latest position matters */
        uint32_t k = (s_iw - 1) % IN_N;
        if (s_inq[k].n == n && !memcmp(s_inq[k].d, d, 4)) s_iw--;
    }
    if (s_iw - s_ir < IN_N) { s_inq[s_iw % IN_N].n = (uint8_t)n; memcpy(s_inq[s_iw % IN_N].d, d, n); s_iw++; }
    om_port_unlock(l);
}

/* ---- out: USB-MIDI packets ------------------------------------------------ */
#define OUT 8192                            /* power of two */
#define MSG 1024                            /* longest message */
static uint8_t s_out[OUT], s_msg[MSG];
static volatile uint32_t s_ow, s_or;
static unsigned s_n;

static int room(void) { return OUT - (s_ow - s_or) >= (MSG + 2) / 3 * 4; }
static void drop(void) { s_lost = 1; s_or = s_ow; s_ir = s_iw; }
unsigned om_remote_take(uint8_t *b, unsigned max, int wireless)
{
    unsigned n = 0;
    unsigned long l = om_port_lock();
    while (wireless == s_via && n + 4 <= max && s_or != s_ow) { memcpy(b + n, s_out + s_or % OUT, 4); s_or += 4; n += 4; }
    om_port_unlock(l);
    return n;
}
static void u7(unsigned v) { if (s_n < MSG - 1) s_msg[s_n++] = v & 0x7f; }
static void u14(unsigned v) { u7(v); u7(v >> 7); }
static void f32(float f) { uint32_t v; memcpy(&v, &f, 4); for (int i = 0; i < 5; i++, v >>= 7) u7(v); }
static void str(const char *s)
{
    size_t n = s ? strlen(s) : 0;
    if (n > 60) n = 60;
    u7((unsigned)n);
    for (size_t i = 0; i < n; i++) u7((unsigned char)s[i] < 0x20 || (unsigned char)s[i] > 0x7e ? '?' : (unsigned char)s[i]);
}
static void begin(unsigned op) { s_n = 0; s_msg[s_n++] = 0xF0; u7(0x7D); u7('O'); u7('M'); u7(op); }
/* Only call when there was room() before begin(). */
static void end(void)
{
    s_msg[s_n++] = 0xF7;
    unsigned long l = om_port_lock();
    for (unsigned i = 0; i < s_n; i += 3) {
        unsigned k = s_n - i;
        uint8_t *p = s_out + s_ow % OUT;
        p[0] = k > 3 ? 4 : (uint8_t)(4 + k);
        p[1] = s_msg[i]; p[2] = k > 1 ? s_msg[i + 1] : 0; p[3] = k > 2 ? s_msg[i + 2] : 0;
        s_ow += 4;
    }
    om_port_unlock(l);
    om_remote_kick();
}

/* ---- what the app already knows ------------------------------------------- */
static uint8_t s_stale;            /* stale: send everything again */
static uint32_t s_watch_ms, s_load_ms;
static struct { uint16_t id; uint8_t mod, flags, n; float v[OM_PARAMS_MAX]; uint8_t sent[OM_PARAMS_MAX]; } s_known[OM_NODES_MAX];
static int s_known_n = -1;
static uint16_t s_sys[OM_R_N], s_sys_was[OM_R_N];
static uint32_t s_pre_was, s_ir_was, s_nam_was;
static int s_desc = -1, s_desc_p;           /* module being described */

static unsigned id_of(const om_node_t *n) { return n->uid & 0x3fff; }
static int find(unsigned id)
{
    for (int i = 0; i < om_engine_count(); i++) if (id_of(om_engine_node(i)) == id) return i;
    return -1;
}
static unsigned mod_index(const om_module_t *m) { unsigned i = 0; while (i < om_module_count() && om_module_at(i) != m) i++; return i; }
static unsigned flags_of(const om_node_t *n) { return (n->enabled ? 1u : 0u) | (unsigned)n->foot << 1 | (n->overload ? 8u : 0u); }

void om_remote_reset(int wireless)
{
    unsigned long l = om_port_lock();
    if (wireless == s_via) drop();
    om_port_unlock(l);
}

static void send_chain(void)
{
    int n = om_engine_count();
    begin(0x44); u7((unsigned)n);
    for (int i = 0; i < n; i++) {
        const om_node_t *nd = om_engine_node(i);
        uint32_t us = nd->load_us_x16 / 16;
        u14(id_of(nd)); u7(mod_index(nd->mod)); u7(flags_of(nd)); u14(us > 16383 ? 16383 : us);
    }
    end();
}
/* 1 = everything the app should know about the chain is on its way */
static int sync_chain(uint32_t now)
{
    int n = om_engine_count(), differ = n != s_known_n;
    for (int i = 0; i < n && !differ; i++) { const om_node_t *nd = om_engine_node(i); differ = s_known[i].id != id_of(nd) || s_known[i].flags != flags_of(nd); }
    if (differ || now - s_load_ms >= 1000) {
        if (!room()) return 0;
        send_chain(); s_load_ms = now;
    }
    if (differ) {
        /* keep what is known about modules that only moved */
        static __typeof__(s_known[0]) t;
        for (int i = 0; i < n; i++) {
            const om_node_t *nd = om_engine_node(i);
            int j = i;
            while (j < OM_NODES_MAX && !(j < s_known_n && s_known[j].id == id_of(nd))) j++;
            if (j == OM_NODES_MAX) {        /* new here: make room by moving the rest up */
                memmove(&s_known[i + 1], &s_known[i], (size_t)(OM_NODES_MAX - 1 - i) * sizeof s_known[0]);
                if (s_known_n < OM_NODES_MAX) s_known_n++;
                memset(&s_known[i], 0, sizeof s_known[i]);
                s_known[i].id = (uint16_t)id_of(nd);
            } else if (j != i) {
                t = s_known[j];
                memmove(&s_known[i + 1], &s_known[i], (size_t)(j - i) * sizeof t);
                s_known[i] = t;
            }
            s_known[i].flags = (uint8_t)flags_of(nd);
        }
        s_known_n = n;
    }
    char t[40];
    for (int i = 0; i < n; i++) {
        const om_node_t *nd = om_engine_node(i);
        for (uint32_t k = 0; k < nd->mod->n_params; k++) {
            float v = nd->value[k];
            if (s_known[i].sent[k] && s_known[i].v[k] == v) continue;
            if (!room()) return 0;
            om_engine_text(i, k, t, sizeof t);
            begin(0x46); u14(id_of(nd)); u7(k); f32(v); str(t); end();
            s_known[i].v[k] = v; s_known[i].sent[k] = 1;
        }
    }
    return 1;
}
static void sync_presets(void)
{
    uint32_t h = 2166136261u;               /* of all names, the current one and its state */
#define MIX(x) (h = (h ^ (uint32_t)(x)) * 16777619u)
    for (int i = 0; i < OM_PRESETS; i++) { for (const char *s = om_preset_name(i); s && *s; s++) MIX(*s); MIX(256); }
    MIX(om_preset_current() + 1); MIX(om_preset_modified());
    h |= 1;
    if (h == s_pre_was || !room()) return;
    s_pre_was = h;
    begin(0x50); u7((unsigned)om_preset_current() + 1); u7((unsigned)om_preset_modified()); u7(OM_PRESETS);
    for (int i = 0; i < OM_PRESETS; i++) str(om_preset_name(i));
    end();
}
/* these modules show the name of what they play: say it again */
static void renamed(const char *id) { for (int i = 0; i < s_known_n; i++) if (!strcmp(om_engine_node(i)->mod->id, id)) s_known[i].sent[0] = 0; }
static void sync_irs(void)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < OM_IR_N; i++) MIX(om_ir_version(i));
    h |= 1;
    if (h == s_ir_was || !room()) return;
    s_ir_was = h;
    begin(0x51); u7(OM_IR_BUILTIN); u7(OM_IR_N); for (int i = 0; i < OM_IR_N; i++) str(om_ir_name(i));
    end();
    renamed("om.ir");
}
static void sync_nams(void)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < OM_NAM_USER; i++) MIX(om_nam_version(i));
    h |= 1;
    if (h == s_nam_was || !room()) return;
    s_nam_was = h;
    begin(0x52); u7(OM_NAM_USER); for (int i = 0; i < OM_NAM_USER; i++) str(om_nam_name(i));
    end();
    renamed("om.nam");
}
static void sync_system(void)
{
    s_sys[OM_R_VOLUME] = om_volume; s_sys[OM_R_INPUT] = om_in_mode; s_sys[OM_R_USB] = om_usb_mode; s_sys[OM_R_FOOT] = om_foot_mode;
    s_sys[OM_R_BT] = om_bt_mode; s_sys[OM_R_BTVOL] = om_bt_volume; s_sys[OM_R_TEMPO] = (uint16_t)(om_engine_tempo() * 10 + .5f);
    s_sys[OM_R_BYPASS] = om_engine_bypassed() != 0; s_sys[OM_R_TUNER] = om_tuner_on != 0;
    if (!memcmp(s_sys, s_sys_was, sizeof s_sys) || !room()) return;
    memcpy(s_sys_was, s_sys, sizeof s_sys);
    begin(0x58); for (int i = 0; i < OM_R_N; i++) u14(s_sys[i]); end();
}

/* ---- commands -------------------------------------------------------------- */
static void answer(unsigned op, int r) { begin(0x47); u7(op); u7(r < 0 ? (unsigned)(64 - r) : (unsigned)(r > 63 ? 63 : r)); end(); }
/* The message about a module (p < 0) or one of its settings, up to end(). */
static void describe_one(unsigned mi, int pi)
{
    const om_module_t *m = om_module_at(mi);
    if (pi < 0) { begin(0x42); u7(mi); str(m->id); str(m->name); str(m->category); u7(m->n_params); return; }
    const om_param_t *p = &m->params[pi];
    int n = p->type == OM_P_ENUM && p->labels ? (int)(p->max - p->min + 1.5f) : 0;
    begin(0x43); u7(mi); u7((unsigned)pi); u7(p->type); f32(p->min); f32(p->max); f32(p->def); str(p->name); str(p->unit);
    if (n > 100) n = 100;
    u7((unsigned)n); for (int i = 0; i < n; i++) str(p->labels[i]);
}
static void describe(void)
{
    while (room()) {
        describe_one((unsigned)s_desc, s_desc_p); end();
        if (++s_desc_p >= (int)om_module_at((unsigned)s_desc)->n_params) { s_desc = -1; return; }
    }
}
/* FNV-1a of all these messages: an app that has them already need not ask. */
static uint32_t about(void)
{
    static uint32_t h;
    if (h) return h;
    h = 2166136261u;
    for (unsigned i = 0; i < om_module_count(); i++) for (int k = -1; k < (int)om_module_at(i)->n_params; k++) {
        describe_one(i, k);
        for (unsigned b = 0; b < s_n; b++) MIX(s_msg[b]);
        MIX(0xF7);
    }
    return h;
}
static void setting(unsigned key, unsigned v)
{
    unsigned pc = v > 100 ? 100 : v;
    switch (key) {
    case OM_R_VOLUME: om_volume = (uint8_t)pc; break;
    case OM_R_INPUT:  if (v <= OM_IN_OFF) om_in_mode = (uint8_t)v; break;
    case OM_R_USB:    om_usb_mode = v ? OM_USB_FX : OM_USB_MIX; break;
    case OM_R_FOOT:   om_foot_mode = v != 0; break;
    case OM_R_BT:     if (v <= OM_BT_FX) om_bt_mode = (uint8_t)v; break;
    case OM_R_BTVOL:  om_bt_volume = (uint8_t)pc; break;
    case OM_R_TEMPO:  om_engine_set_tempo((float)v * 0.1f); break;
    case OM_R_BYPASS: om_engine_bypass(v != 0); break;
    case OM_R_TUNER:  om_app_tuner(v != 0); break;
    }
}
static uint8_t s_nam_busy;                  /* a capture is being prepared */
static int name_of(const uint8_t *d, unsigned n, char *t, unsigned size)        /* op, place, str */
{
    int ok = n >= 3 && d[2] && d[2] < size && n == 3u + d[2];
    for (unsigned i = 0; ok && i < d[2]; i++) t[i] = d[3 + i] < 0x20 || d[3 + i] > 0x7e ? '?' : (char)d[3 + i];
    return ok;
}
static float f32_of(const uint8_t *d) { uint32_t v = 0; float f; for (int i = 0; i < 5; i++) v |= (uint32_t)d[i] << (7 * i); memcpy(&f, &v, 4); return f; }
static uint8_t s_piece[OM_STORE_MAX];       /* a preset coming in */
static void send_preset(unsigned i, unsigned from)
{
    unsigned len, e;
    const uint8_t *b = om_preset_read((int)i, &len);
    begin(0x53); u7(i); u14(len); u14(from);
    if (from > len) from = len;
    e = len - from > 420 ? from + 420 : len;
    for (; from < e; from += 7) {
        unsigned k = e - from > 7 ? 7 : e - from, top = 0;
        for (unsigned j = 0; j < k; j++) top |= (unsigned)(b[from + j] >> 7) << j;
        u7(top); for (unsigned j = 0; j < k; j++) u7(b[from + j]);
    }
    end();
}
static int take_piece(const uint8_t *d, unsigned n)     /* op, from, bytes */
{
    if (n < 5) return -9;
    unsigned at = d[1] | (unsigned)d[2] << 7;
    for (unsigned i = 3, k = 0, top = 0; i < n; i++, k = (k + 1) & 7) {
        if (!k) { top = d[i]; continue; }
        if (at >= sizeof s_piece) return -9;
        s_piece[at++] = (uint8_t)(d[i] | (top >> (k - 1) & 1) << 7);
    }
    return 0;
}
static int store_preset(const uint8_t *d, unsigned n)   /* op, preset, size, check */
{
    if (n != 9) return -9;
    unsigned len = d[2] | (unsigned)d[3] << 7;
    uint32_t h = 2166136261u, want = 0;
    for (int i = 0; i < 5; i++) want |= (uint32_t)d[4 + i] << (7 * i);
    if (len > sizeof s_piece) return -2;
    for (unsigned i = 0; i < len; i++) h = (h ^ s_piece[i]) * 16777619u;
    return h == want ? om_preset_write(d[1], s_piece, len) : -2;
}
static void command(const uint8_t *d, unsigned n, uint32_t now)
{
    unsigned op = d[0], a = n > 1 ? d[1] : 0, id = n > 2 ? d[1] | (unsigned)d[2] << 7 : 0;
    int pos = n > 2 ? find(id) : -1, edit = 1;
    const om_node_t *nd = om_engine_node(pos);
    switch (op) {
    case 0x01: {
        uint32_t h = about();
        begin(0x41); u7(OM_REMOTE_PROTOCOL); str("OpenMOSAIC"); u7(om_module_count()); u7(OM_NODES_MAX); u7(OM_PRESETS);
        for (int i = 0; i < 5; i++, h >>= 7) u7(h);
        end();
        return;
    }
    case 0x02: if (n == 2 && om_module_at(a)) { s_desc = (int)a; s_desc_p = -1; } return;
    case 0x03: if (a == 2) { s_watch = 0; s_desc = -1; unsigned long l = om_port_lock(); s_or = s_ow; om_port_unlock(l); return; }    /* goodbye */
               s_stale |= !s_watch || a; s_watch = 1; s_watch_ms = now; return;
    case 0x10:
        if (n == 9 && nd && d[3] < nd->mod->n_params) {
            om_engine_set(pos, d[3], f32_of(d + 4));
            /* limited or rounded: the app should hear what became of it */
            for (int i = 0; i < s_known_n; i++) if (s_known[i].id == id) s_known[i].sent[d[3]] = 0;
        }
        break;
    case 0x11: if (n == 4) om_engine_enable(pos, d[3]); break;
    case 0x12: edit = n == 3; if (edit) answer(op, om_module_at(a) ? om_engine_insert(om_module_at(a), d[2] == 127 ? -1 : d[2]) : -9); break;
    case 0x13: answer(op, n == 3 ? om_engine_remove(pos) : -9); break;
    case 0x14: answer(op, n == 4 ? om_engine_move(pos, d[3]) : -9); break;
    case 0x15: if (n == 4 && d[3] < 4) om_engine_foot(pos, d[3]); break;
    case 0x16: answer(op, nd ? om_app_duplicate(pos) : -9); break;
    case 0x20: answer(op, n == 2 ? om_app_load(a) : -9); break;
    case 0x21: {
        char t[OM_NAME_LEN + 1] = { 0 };
        answer(op, name_of(d, n, t, sizeof t) ? om_preset_save((int)a, t) : -9);
        break;
    }
    case 0x22: answer(op, n == 2 ? om_preset_erase((int)a) : -9); break;
    case 0x30: om_ir_begin(); answer(op, 0); return;
    case 0x31: {
        int16_t s[OM_IR_CHUNK];
        if (n != 2 + 3 * OM_IR_CHUNK) { answer(op, -9); return; }
        for (int i = 0; i < OM_IR_CHUNK; i++) s[i] = (int16_t)(uint16_t)(d[2 + 3 * i] | (unsigned)d[3 + 3 * i] << 7 | (unsigned)d[4 + 3 * i] << 14);
        answer(op, om_ir_chunk(a, s)); return;
    }
    case 0x32: {
        char t[OM_IR_NAME] = { 0 };
        answer(op, name_of(d, n, t, sizeof t) ? om_ir_commit((int)a, t) : -9);
        break;
    }
    case 0x33: answer(op, n == 2 ? om_ir_erase((int)a) : -9); break;
    case 0x34: answer(op, om_nam_begin()); return;
    case 0x35: {
        float w[OM_NAM_CHUNK];
        if (n != 3 + 5 * OM_NAM_CHUNK) { answer(op, -9); return; }
        for (int i = 0; i < OM_NAM_CHUNK; i++) w[i] = f32_of(d + 3 + 5 * i);
        answer(op, om_nam_chunk(id, w)); return;
    }
    case 0x36: {
        char t[OM_NAM_NAME] = { 0 };
        if (s_nam_busy) return;             /* asked again: the answer comes when it is done */
        int r = name_of(d, n, t, sizeof t) ? om_nam_commit((int)a, t) : -9;
        if (r) answer(op, r); else s_nam_busy = 1;
        return;
    }
    case 0x37: answer(op, n == 2 ? om_nam_erase((int)a) : -9); break;
    case 0x38: if (n == 4 && a < OM_PRESETS) send_preset(a, d[2] | (unsigned)d[3] << 7); else answer(op, -9); return;
    case 0x39: answer(op, take_piece(d, n)); return;
    case 0x3A: answer(op, store_preset(d, n)); break;
    case 0x28: if (n == 4) setting(a, d[2] | (unsigned)d[3] << 7); break;
    default: return;
    }
    if (edit) om_app_changed(now);
}

void om_remote_tick(uint32_t now)
{
    if (s_lost) { s_lost = 0; s_watch = 0; s_desc = -1; }
    if (s_watch && now - s_watch_ms > (s_via ? 1600u : 3000u)) s_watch = 0;    /* the Bluetooth chip keeps what nobody takes */
    if (s_nam_busy && room()) {
        int r = om_nam_work(10);
        if (r <= 0) { s_nam_busy = 0; answer(0x36, r); om_app_changed(now); }
    }
    for (;;) {
        uint8_t d[IN_LEN]; unsigned n = 0;
        if (s_desc >= 0) { describe(); if (s_desc >= 0) return; }
        if (!room()) return;
        unsigned long l = om_port_lock();
        if (s_ir != s_iw) { n = s_inq[s_ir % IN_N].n; memcpy(d, s_inq[s_ir % IN_N].d, n); s_ir++; }
        om_port_unlock(l);
        if (!n) return;
        command(d, n, now);
    }
}

static unsigned level(float x) { float d = 100.0f + 20.0f * log10f(x > 1e-5f ? x : 1e-5f); return d < 0 ? 0 : d > 127 ? 127 : (unsigned)(d + 0.5f); }
void om_remote_status(const om_sys_t *s, uint32_t now)
{
    if (!s_watch || s_desc >= 0) return;
    if (s_stale) { s_stale = 0; s_known_n = -1; s_pre_was = s_ir_was = s_nam_was = 0; memset(s_sys_was, 0xff, sizeof s_sys_was); memset(s_known, 0, sizeof s_known); }
    s_sys[OM_R_BATTERY] = s->bat < 0 ? 127 : (uint16_t)s->bat; s_sys[OM_R_POWER] = s->power != 0; s_sys[OM_R_BTSTATE] = (uint16_t)s->bt;
    if (!sync_chain(now)) return;
    sync_presets();
    sync_irs();
    sync_nams();
    sync_system();
    if (!room() || (s_via && s_ow - s_or > 512)) return;    /* Bluetooth is slow: no levels while it is behind */
    begin(0x5E); u7((unsigned)om_engine_count());
    for (int i = 0; i < om_engine_count(); i++) {
        const om_node_t *n = om_engine_node(i);
        u7(level(n->in)); u7(level(n->out)); u7(n->red > 63 ? 127 : (unsigned)(n->red * 2 + 0.5f)); u7((unsigned)n->clip | (n->mod->reduction ? 2u : 0u));
    }
    end();
    if (!room()) return;
    int load = om_engine_load_percent();
    begin(0x5F); u7(level(s->in_l)); u7(level(s->in_r)); u7(level(s->out)); u7(load > 127 ? 127 : (unsigned)load); f32(om_tuner_on ? om_tuner_pitch() : 0); end();
}
