/* OpenMOSAIC engine: module registry, node list, parameters, processing. */
#include "om_engine.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* ---- registry ----------------------------------------------------------- */
#define MODULES_MAX 128
static const om_module_t *s_mods[MODULES_MAX];
static unsigned s_nmods;
static const om_module_t *s_self;

void om_module_add(const om_module_t *m)
{
    if (!m || m->abi != OM_MODULE_ABI || !m->id || !m->process || m->n_params > OM_PARAMS_MAX ||
        s_nmods == MODULES_MAX || om_module_find(m->id))
        return;
    /* keep the menu grouped by category, then by name */
    unsigned i = s_nmods++;
    for (; i; i--) {
        int c = strcmp(s_mods[i - 1]->category, m->category);
        if (c < 0 || (c == 0 && strcmp(s_mods[i - 1]->name, m->name) <= 0)) break;
        s_mods[i] = s_mods[i - 1];
    }
    s_mods[i] = m;
}
const om_module_t *om_module_find(const char *id)
{
    for (unsigned i = 0; i < s_nmods; i++)
        if (!strcmp(s_mods[i]->id, id)) return s_mods[i];
    return NULL;
}
const om_module_t *om_module_at(unsigned i) { return i < s_nmods ? s_mods[i] : NULL; }
unsigned om_module_count(void) { return s_nmods; }
const om_module_t *om_self(void) { return s_self; }

/* ---- state -------------------------------------------------------------- */
static om_node_t *s_node[OM_NODES_MAX];
static volatile int s_count;
static float s_tempo = 120.0f;
static volatile int s_bypass;
static float s_dry;                     /* 1 = whole chain bypassed            */
static volatile int s_mute;             /* an edit is waiting                  */
static float s_gate = 1.0f;
static volatile uint32_t s_blocks;
static uint32_t s_load_x16, s_hot;      /* smoothed us per block; hot blocks   */
static uint32_t s_block_us = 1000;
static uint16_t s_uid;
static uint32_t s_rev;

static float host_tempo(void) { return s_tempo; }
static om_host_t s_host = { 48000.0f, OM_BLOCK_MAX, om_port_alloc, om_port_free, host_tempo };

#define EV_MAX 32
static om_event_t s_ev[EV_MAX];
static volatile uint32_t s_evw, s_evr;

int om_engine_init(float sr)
{
    s_host.sample_rate = sr;
    s_block_us = (uint32_t)(OM_BLOCK_MAX * 1e6f / sr);
    return 0;
}

/* ---- parameters --------------------------------------------------------- */
float om_param_to_norm(const om_param_t *p, float v)
{
    if (p->max <= p->min) return 0;
    v = v < p->min ? p->min : v > p->max ? p->max : v;
    if (p->type == OM_P_LOG && p->min > 0) return logf(v / p->min) / logf(p->max / p->min);
    return (v - p->min) / (p->max - p->min);
}
float om_param_from_norm(const om_param_t *p, float n)
{
    float v;
    n = n < 0 ? 0 : n > 1 ? 1 : n;
    if (p->type == OM_P_LOG && p->min > 0) return p->min * powf(p->max / p->min, n);
    v = p->min + n * (p->max - p->min);
    return p->type >= OM_P_INT ? floorf(v + 0.5f) : v;
}
float om_param_step(const om_param_t *p, float v, int clicks)
{
    if (p->type >= OM_P_INT) {
        v += (float)clicks;
        return v < p->min ? p->min : v > p->max ? p->max : v;
    }
    return om_param_from_norm(p, om_param_to_norm(p, v) + 0.01f * (float)clicks);
}

/* ---- processing (audio thread) ------------------------------------------ */
static void apply_params(om_node_t *n)
{
    n->any_dirty = 0;
    for (uint32_t i = 0; i < n->mod->n_params; i++)
        if (n->dirty[i]) {
            n->dirty[i] = 0;
            if (n->mod->set) n->mod->set(n->state, i, n->value[i]);
        }
}

static float peak(float *const b[2], uint32_t n)
{
    float m = 0;
    for (uint32_t i = 0; i < n; i++) { float x = fabsf(b[0][i]), y = fabsf(b[1][i]); m = x > m ? x : m; m = y > m ? y : m; }
    return m;
}

static float s_buf[2][2][OM_BLOCK_MAX];
static float s_in[2][OM_BLOCK_MAX];

static void run(float *l, float *r, uint32_t n)
{
    uint32_t t0 = om_port_us();
    int cur = 0;
    memcpy(s_in[0], l, n * 4); memcpy(s_in[1], r, n * 4);
    memcpy(s_buf[0][0], l, n * 4); memcpy(s_buf[0][1], r, n * 4);

    if (s_mute) {                       /* edit pending: fade to silence, then idle */
        s_blocks++;
        if (s_gate <= 0) { memset(l, 0, n * 4); memset(r, 0, n * 4); return; }
    }
    uint32_t evw = s_evw;
    float pk = -1;                      /* level at this point of the chain, -1 = not measured */
    for (int k = 0; k < s_count; k++) {
        om_node_t *nd = s_node[k];
        float *in[2] = { s_buf[cur][0], s_buf[cur][1] }, *out[2] = { s_buf[cur ^ 1][0], s_buf[cur ^ 1][1] };
        if (nd->any_dirty) apply_params(nd);
        if (nd->mod->event)
            for (uint32_t e = s_evr; e != evw; e++) nd->mod->event(nd->state, &s_ev[e % EV_MAX]);
        float want = nd->enabled && !nd->overload ? 1.0f : 0.0f;
        if (want == 0 && nd->mix == 0) { nd->load_us_x16 = 0; continue; }
        if (nd->mix == 0 && nd->mod->reset) nd->mod->reset(nd->state);   /* no old tail */
        uint32_t t = om_port_us();
        nd->mod->process(nd->state, (const float *const *)in, out, n);
        t = om_port_us() - t;
        nd->load_us_x16 += t - nd->load_us_x16 / 16;
        for (int c = 0; c < 2; c++)      /* a broken module must not poison the rest */
            if (!(fabsf(out[c][n - 1]) < 1e6f) || !(fabsf(out[c][0]) < 1e6f)) {
                memset(out[0], 0, n * 4); memset(out[1], 0, n * 4);
                if (nd->mod->reset) nd->mod->reset(nd->state);
                break;
            }
        if (nd->mix != want) {
            float m = nd->mix, d = (want - m) / (float)n;
            for (uint32_t i = 0; i < n; i++) {
                m += d;
                out[0][i] = in[0][i] + m * (out[0][i] - in[0][i]);
                out[1][i] = in[1][i] + m * (out[1][i] - in[1][i]);
            }
            nd->mix = want;
        }
        cur ^= 1;
        if (pk < 0) pk = peak(in, n);
        if (pk > nd->peak[0]) nd->peak[0] = pk;
        pk = peak(out, n);
        if (pk > nd->peak[1]) nd->peak[1] = pk;
    }
    s_evr = evw;

    float gate = s_mute ? 0.0f : 1.0f, dry = s_bypass ? 1.0f : 0.0f;
    float g = s_gate, dg = (gate - g) / (float)n, b = s_dry, db = (dry - b) / (float)n;
    for (uint32_t i = 0; i < n; i++) {
        g += dg; b += db;
        l[i] = g * (s_buf[cur][0][i] + b * (s_in[0][i] - s_buf[cur][0][i]));
        r[i] = g * (s_buf[cur][1][i] + b * (s_in[1][i] - s_buf[cur][1][i]));
    }
    s_gate = gate; s_dry = dry;

    /* Too slow for real time: switch off the most expensive node, or the pedal
     * would have no time left for USB, buttons and the watchdog. */
    s_load_x16 += (om_port_us() - t0) - s_load_x16 / 16;
    s_hot = s_load_x16 / 16 > s_block_us * 85 / 100 ? s_hot + 1 : 0;
    if (s_hot > 50) {
        om_node_t *w = NULL;
        for (int k = 0; k < s_count; k++)
            if (!w || s_node[k]->load_us_x16 > w->load_us_x16) w = s_node[k];
        if (w) w->overload = 1;
        s_hot = 0;
    }
}

void om_engine_process(float *l, float *r, uint32_t frames)
{
    while (frames) {
        uint32_t n = frames > OM_BLOCK_MAX ? OM_BLOCK_MAX : frames;
        run(l, r, n);
        l += n; r += n; frames -= n;
    }
}

/* ---- edits (control thread) --------------------------------------------- */
static void edit_begin(void)
{
    uint32_t b = s_blocks;
    s_mute = 1;
    for (int i = 0; i < 20 && s_blocks - b < 2; i++) om_port_sleep_ms(1);
}
static void edit_end(void) { s_mute = 0; }

void om_engine_foot(int pos, int foot)
{
    if (pos < 0 || pos >= s_count) return;
    s_rev += s_node[pos]->foot != (foot & 3);
    s_node[pos]->foot = (uint8_t)(foot & 3);
}

uint32_t om_engine_rev(void) { return s_rev; }
static float limit(const om_param_t *p, float v)
{
    if (!(v >= p->min)) v = p->min;
    if (v > p->max) v = p->max;
    return p->type >= OM_P_INT ? floorf(v + 0.5f) : v;
}

static void node_free(om_node_t *n)
{
    if (!n) return;
    if (n->mod->close) n->mod->close(n->state);
    om_port_free(n->state); om_port_free(n->value); om_port_free((void *)n->dirty);
    om_port_free(n);
}

static om_node_t *node_new(const om_module_t *m, const om_node_cfg_t *cfg)
{
    om_node_t *n = om_port_alloc(sizeof *n, OM_MEM_FAST);
    if (!n) return NULL;
    n->mod = m;
    n->state = om_port_alloc(m->state_size ? m->state_size : 4, OM_MEM_FAST);
    n->value = om_port_alloc((m->n_params + 1) * sizeof(float), OM_MEM_FAST);
    n->dirty = om_port_alloc(m->n_params + 1, OM_MEM_FAST);
    if (!n->state || !n->value || !n->dirty) {
        om_port_free(n->state); om_port_free(n->value); om_port_free((void *)n->dirty); om_port_free(n);
        return NULL;
    }
    for (uint32_t i = 0; i < m->n_params; i++) {
        n->value[i] = limit(&m->params[i], cfg && i < cfg->n ? cfg->value[i] : m->params[i].def);
        n->dirty[i] = 1;
    }
    n->any_dirty = 1; n->enabled = cfg ? cfg->enabled != 0 : 1; n->uid = ++s_uid; n->foot = cfg ? cfg->foot & 3 : 0;
    s_self = m;
    if (m->open && m->open(n->state, &s_host)) { node_free(n); return NULL; }
    apply_params(n);                    /* not in the list yet: safe here */
    if (m->reset) m->reset(n->state);
    return n;
}

int om_engine_insert(const om_module_t *m, int pos)
{
    if (!m || s_count >= OM_NODES_MAX) return -1;
    if (pos < 0 || pos > s_count) pos = s_count;
    om_node_t *n = node_new(m, NULL);
    if (!n) return -2;
    s_rev++;

    edit_begin();
    unsigned long s = om_port_lock();
    for (int i = s_count; i > pos; i--) s_node[i] = s_node[i - 1];
    s_node[pos] = n; s_count++;
    om_port_unlock(s);
    edit_end();
    return 0;
}

int om_engine_load(const om_node_cfg_t *cfg, int n)
{
    static om_node_t *nu[OM_NODES_MAX], *old[OM_NODES_MAX];
    int k = 0, no = 0;
    s_rev++;
    if (n > OM_NODES_MAX) n = OM_NODES_MAX;
    /* build the new chain beside the old one, so the sound stops only for the swap */
    for (int i = 0; i < n; i++) if ((nu[k] = node_new(cfg[i].mod, &cfg[i]))) k++;
    for (int pass = 0; ; pass++) {
        edit_begin();
        unsigned long s = om_port_lock();
        no = s_count;
        for (int i = 0; i < no; i++) old[i] = s_node[i];
        for (int i = 0; i < OM_NODES_MAX; i++) s_node[i] = i < k ? nu[i] : NULL;
        s_count = k;
        om_port_unlock(s);
        if (k == n || pass) edit_end();     /* else stay silent for the second try */
        for (int i = 0; i < no; i++) node_free(old[i]);
        if (k == n || pass) return k;
        /* not enough memory for both: now the old one is gone, take this one out too and rebuild */
        edit_begin();
        s = om_port_lock();
        for (int i = 0; i < k; i++) { old[i] = s_node[i]; s_node[i] = NULL; }
        no = k; s_count = 0;
        om_port_unlock(s);
        for (int i = 0; i < no; i++) node_free(old[i]);
        k = 0;
        for (int i = 0; i < n; i++) if ((nu[k] = node_new(cfg[i].mod, &cfg[i]))) k++;
    }
}

int om_engine_remove(int pos)
{
    if (pos < 0 || pos >= s_count) return -1;
    s_rev++;
    edit_begin();
    unsigned long s = om_port_lock();
    om_node_t *n = s_node[pos];
    for (int i = pos; i + 1 < s_count; i++) s_node[i] = s_node[i + 1];
    s_node[--s_count] = NULL;
    om_port_unlock(s);
    edit_end();
    node_free(n);
    return 0;
}

int om_engine_move(int from, int to)
{
    if (from < 0 || from >= s_count || to < 0 || to >= s_count) return -1;
    if (from == to) return 0;
    s_rev++;
    edit_begin();
    unsigned long s = om_port_lock();
    om_node_t *n = s_node[from];
    for (int i = from; i < to; i++) s_node[i] = s_node[i + 1];
    for (int i = from; i > to; i--) s_node[i] = s_node[i - 1];
    s_node[to] = n;
    om_port_unlock(s);
    edit_end();
    return 0;
}

int om_engine_count(void) { return s_count; }
const om_node_t *om_engine_node(int pos) { return pos >= 0 && pos < s_count ? s_node[pos] : NULL; }

void om_engine_enable(int pos, int on)
{
    if (pos < 0 || pos >= s_count) return;
    s_node[pos]->overload = 0;
    s_rev += s_node[pos]->enabled != (on ? 1 : 0);
    s_node[pos]->enabled = on ? 1 : 0;
}
void om_engine_set(int pos, uint32_t i, float v)
{
    if (pos < 0 || pos >= s_count || i >= s_node[pos]->mod->n_params) return;
    om_node_t *n = s_node[pos];
    const om_param_t *p = &n->mod->params[i];
    v = limit(p, v);
    s_rev += v != n->value[i];
    n->value[i] = v; n->dirty[i] = 1; n->any_dirty = 1;
}
float om_engine_get(int pos, uint32_t i)
{
    return pos < 0 || pos >= s_count || i >= s_node[pos]->mod->n_params ? 0 : s_node[pos]->value[i];
}
void om_engine_text(int pos, uint32_t i, char *t, size_t size)
{
    const om_node_t *n = om_engine_node(pos);
    if (!size) return;
    t[0] = 0;
    if (!n || i >= n->mod->n_params) return;
    const om_param_t *p = &n->mod->params[i];
    float v = n->value[i];
    if (n->mod->format) { n->mod->format(n->state, i, v, t, size); if (t[0]) return; }
    if (p->type == OM_P_ENUM && p->labels) { snprintf(t, size, "%s", p->labels[(int)(v - p->min + 0.5f)]); return; }
    if (p->type == OM_P_BOOL) { snprintf(t, size, "%s", v >= 0.5f ? "On" : "Off"); return; }
    /* integers only: the target's printf has no float support */
    const char *u = p->unit ? p->unit : "", *sg = v < 0 ? "-" : "";
    float a = fabsf(v);
    if (p->type == OM_P_INT || a >= 100.0f) {
        int q = (int)(a + 0.5f);
        snprintf(t, size, "%s%d%s%s", q ? sg : "", q, u[0] && u[0] != '%' ? " " : "", u);
    } else {
        int dec = p->max - p->min > 20.0f ? 10 : 100, q = (int)(a * (float)dec + 0.5f);
        snprintf(t, size, dec == 10 ? "%s%d.%d%s%s" : "%s%d.%02d%s%s", q ? sg : "", q / dec, q % dec,
                 u[0] && u[0] != '%' ? " " : "", u);
    }
}

void  om_engine_bypass(int on) { s_bypass = on ? 1 : 0; }
int   om_engine_bypassed(void) { return s_bypass; }
void  om_engine_set_tempo(float bpm) { bpm = bpm < 30 ? 30 : bpm > 300 ? 300 : bpm; s_rev += bpm != s_tempo; s_tempo = bpm; }
float om_engine_tempo(void) { return s_tempo; }
int   om_engine_load_percent(void) { return (int)(s_load_x16 / 16 * 100 / s_block_us); }
void  om_engine_meters(uint32_t now)
{
    for (int i = 0; i < s_count; i++) {
        om_node_t *n = s_node[i];
        n->in = n->peak[0]; n->out = n->peak[1]; n->peak[0] = n->peak[1] = 0;
        n->red = n->mod->reduction && n->enabled && !n->overload ? n->mod->reduction(n->state) : 0;
        if (n->in >= 1.0f || n->out >= 1.0f) { n->clip = 1; n->clip_ms = now; }
        else if (now - n->clip_ms > 2000) n->clip = 0;
    }
}
void  om_engine_midi(uint8_t st, uint8_t d1, uint8_t d2)
{
    unsigned long l = om_port_lock();       /* USB interrupt and Bluetooth thread */
    if (s_evw - s_evr < EV_MAX) {
        s_ev[s_evw % EV_MAX] = (om_event_t){ st, d1, d2, 0 };
        s_evw++;
    }
    om_port_unlock(l);
}

/* The stock signal order, as far as the blocks exist: gate, fx, amp, cab, eq,
 * mod, delay, reverb. Only the harmless ones start switched on. */
void om_engine_load_default(void)
{
    static const struct { const char *id; int on; } d[] = {
        { "om.gate", 0 }, { "om.drive", 0 }, { "om.amp", 1 }, { "om.cab", 1 }, { "om.eq", 1 },
        { "om.chorus", 0 }, { "om.delay", 0 }, { "om.reverb", 1 },
    };
    for (unsigned i = 0; i < sizeof d / sizeof d[0]; i++) {
        const om_module_t *m = om_module_find(d[i].id);
        if (m && !om_engine_insert(m, -1)) om_engine_enable(s_count - 1, d[i].on);
    }
}
