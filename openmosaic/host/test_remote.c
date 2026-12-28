/* Talks to the remote control like an app does and keeps a copy of the pedal
 * from its messages alone. In the end both must agree. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "om_engine.h"
#include "om_midi.h"
#include "om_ir.h"
#include "om_nam.h"
#include "om_preset.h"
#include "om_remote.h"
#include "om_tuner.h"
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
void om_app_request_dfu(void) {}
void om_remote_kick(void) {}
void test_audio_tick(void) { static float l[48], r[48]; om_engine_process(l, r, 48); }

static struct { unsigned id, mod, flags; float v[64]; int has[64]; } m_node[16];
static int m_n, m_cur, m_mod, m_params[128], m_seen[128], m_res = -1, m_op, m_status, m_hello, m_chains; static char m_name[24][20], m_text[80];
static char m_ir[OM_IR_N][20], m_nam[OM_NAM_USER][20]; static unsigned m_sys[OM_R_N];
static uint8_t m_pre[2000]; static unsigned m_size, m_got;
static unsigned g14(const uint8_t *p) { return p[0] | (unsigned)p[1] << 7; }
static float gf(const uint8_t *p) { uint32_t v = 0; float f; for (int i = 0; i < 5; i++) v |= (uint32_t)p[i] << (7 * i); memcpy(&f, &v, 4); return f; }
static unsigned gs(const uint8_t *p, char *t, unsigned max) { unsigned n = p[0]; CHECK(n < max, "string %u", n); if (n < max) { memcpy(t, p + 1, n); t[n] = 0; } return n + 1; }
static uint32_t m_check, m_about = 2166136261u;
static void message(const uint8_t *b, unsigned n)
{
    char t[80]; unsigned p = 5;
    if (b[4] == 0x42 || b[4] == 0x43) for (unsigned i = 0; i < n; i++) m_about = (m_about ^ b[i]) * 16777619u;
    CHECK(n > 5 && b[0] == 0xF0 && b[1] == 0x7D && b[2] == 'O' && b[3] == 'M' && b[n - 1] == 0xF7, "frame"); for (unsigned i = 1; i + 1 < n; i++) CHECK(b[i] < 128, "8 bit");
    switch (b[4]) {
    case 0x41: m_hello++; p += 1 + gs(b + 6, t, 80); CHECK(b[p] == om_module_count() && b[p + 1] == 16 && b[p + 2] == 24, "hello"); p += 3; m_check = 0; for (int i = 0; i < 5; i++) m_check |= (uint32_t)b[p++] << (7 * i); break;
    case 0x42: { const om_module_t *m = om_module_at(b[5]); p = 6; p += gs(b + p, t, 80); CHECK(!strcmp(t, m->id), "id"); p += gs(b + p, t, 80); CHECK(!strcmp(t, m->name), "name"); p += gs(b + p, t, 80); CHECK(b[p] == m->n_params, "n"); m_params[b[5]] = b[p++]; m_seen[b[5]] = 0; break; }
    case 0x43: { const om_param_t *q = &om_module_at(b[5])->params[b[6]]; CHECK(b[6] == m_seen[b[5]], "order"); m_seen[b[5]]++; CHECK(b[7] == q->type && gf(b + 8) == q->min && gf(b + 13) == q->max && gf(b + 18) == q->def, "param"); p = 23; p += gs(b + p, t, 80); CHECK(!strcmp(t, q->name), "%s", t); p += gs(b + p, t, 80); int k = b[p++]; CHECK(k == (q->type == OM_P_ENUM && q->labels ? (int)(q->max - q->min) + 1 : 0), "labels %d", k); for (int i = 0; i < k; i++) { p += gs(b + p, t, 80); CHECK(!strcmp(t, q->labels[i]), "%s", t); } break; }
    case 0x44: { static __typeof__(m_node[0]) o[16]; memcpy(o, m_node, sizeof o); int on = m_n; m_n = b[5]; m_chains++; p = 6; for (int i = 0; i < m_n; i++, p += 6) { memset(&m_node[i], 0, sizeof m_node[i]); for (int j = 0; j < on; j++) if (o[j].id == g14(b + p)) m_node[i] = o[j]; m_node[i].id = g14(b + p); m_node[i].mod = b[p + 2]; m_node[i].flags = b[p + 3]; } break; }
    case 0x46: { int f = 0; for (int i = 0; i < m_n; i++) if (m_node[i].id == g14(b + 5)) { m_node[i].v[b[7]] = gf(b + 8); m_node[i].has[b[7]] = 1; f = 1; } CHECK(f, "value for unknown node"); p = 13; p += gs(b + p, m_text, 80); break; }
    case 0x47: m_op = b[5]; m_res = b[6]; p = 7; break;
    case 0x50: m_cur = b[5]; m_mod = b[6]; CHECK(b[7] == 24, "presets"); p = 8; for (int i = 0; i < 24; i++) p += gs(b + p, m_name[i], 20); break;
    case 0x51: CHECK(b[5] == OM_IR_BUILTIN && b[6] == OM_IR_N, "irs"); p = 7; for (int i = 0; i < OM_IR_N; i++) p += gs(b + p, m_ir[i], 20); break;
    case 0x52: CHECK(b[5] == OM_NAM_USER, "captures"); p = 6; for (int i = 0; i < OM_NAM_USER; i++) p += gs(b + p, m_nam[i], 20); break;
    case 0x53: { m_op = 0x53; m_size = g14(b + 6); unsigned at = g14(b + 8); for (p = 10; p + 1 < n; ) { unsigned top = b[p++]; for (unsigned j = 0; j < 7 && p + 1 < n; j++) m_pre[at++] = (uint8_t)(b[p++] | (top >> j & 1) << 7); } m_got = at; break; }
    case 0x58: for (int i = 0; i < OM_R_N; i++, p += 2) m_sys[i] = g14(b + p); break;
    case 0x5E: CHECK(b[5] == m_n, "meters for %d of %d", b[5], m_n); p = 6 + 4u * b[5]; break;
    case 0x5F: m_status++; p += 9; break;
    default: CHECK(0, "message %02x", b[4]);
    }
    CHECK(p + 1 == n, "%02x: length %u, read %u", b[4], n, p + 1);
}
static uint8_t rx[4096]; static unsigned rx_n;
static int link;                            /* 1 = the app is on Bluetooth */
static void pull(int packets)
{
    uint8_t b[60]; unsigned k;
    while (packets-- > 0 && (k = om_remote_take(b, sizeof b, link))) for (unsigned i = 0; i < k; i += 4) {
        int c = b[i] == 4 || b[i] == 7 ? 3 : b[i] == 6 ? 2 : b[i] == 5 ? 1 : 0; CHECK(c, "packet type %02x", b[i]);
        for (int j = 1; j <= c; j++) { rx[rx_n++] = b[i + j]; if (b[i + j] == 0xF7) { message(rx, rx_n); rx_n = 0; } }
    }
}
static om_midi_t in; static uint32_t now = 1000; static om_sys_t sys = { .bat = 72, .in_l = 0.1f, .out = 1 };
static void h(const om_midi_msg_t *m, void *u) { (void)u; if (m->type == OM_MIDI_REMOTE) om_remote_post(m->payload, m->payload_len, link); }
static void tx(const uint8_t *d, unsigned n) { uint8_t f[80] = { 0xF0, 0x7D, 'O', 'M' }; memcpy(f + 4, d, n); f[4 + n] = 0xF7; om_midi_feed_raw(&in, f, n + 5); }
#define TX(...) do { const uint8_t d_[] = { __VA_ARGS__ }; tx(d_, sizeof d_); } while (0)
static void run(int ms, int packets) { static int k; for (; ms > 0; ms -= 5) { now += 5; om_app_tick(now); om_remote_tick(now); if (++k % 8 == 0) om_remote_status(&sys, now); pull(packets); } }
#define ID(i) (uint8_t)(om_engine_node(i)->uid & 127), (uint8_t)(om_engine_node(i)->uid >> 7 & 127)
static void set(int pos, unsigned par, float f) { uint32_t v; memcpy(&v, &f, 4); TX(0x10, ID(pos), (uint8_t)par, v & 127, v >> 7 & 127, v >> 14 & 127, v >> 21 & 127, v >> 28); }
static void same(void)
{
    CHECK(m_n == om_engine_count(), "count %d %d", m_n, om_engine_count());
    for (int i = 0; i < m_n; i++) {
        const om_node_t *n = om_engine_node(i);
        CHECK(m_node[i].id == (n->uid & 0x3fff) && om_module_at(m_node[i].mod) == n->mod, "node %d", i);
        CHECK((m_node[i].flags & 7) == (unsigned)(n->enabled | n->foot << 1), "flags %d", i);
        for (unsigned k = 0; k < n->mod->n_params; k++) CHECK(m_node[i].has[k] && m_node[i].v[k] == n->value[k], "node %d value %u: %f %f", i, k, m_node[i].v[k], n->value[k]);
    }
    for (int i = 0; i < 24; i++) CHECK(!strcmp(m_name[i], om_preset_name(i) ? om_preset_name(i) : ""), "preset %d '%s'", i, m_name[i]);
    CHECK(m_cur == om_preset_current() + 1 && m_mod == (om_preset_modified() != 0), "current"); CHECK(m_sys[OM_R_VOLUME] == om_volume && m_sys[OM_R_TUNER] == om_tuner_on && m_sys[OM_R_BATTERY] == 72, "system");
}
static void put(int i, const uint8_t *x, unsigned len, int damage)
{
    uint32_t c = 2166136261u; for (unsigned k = 0; k < len; k++) c = (c ^ x[k]) * 16777619u;
    for (unsigned at = 0; at < len; at += 42) { uint8_t d[60] = { 0x39, at & 127, (uint8_t)(at >> 7) }; unsigned n = 3; for (unsigned g = at; g < at + 42 && g < len; g += 7) { unsigned t = n++; for (unsigned j = 0; j < 7 && g + j < len; j++) { d[t] |= (uint8_t)(x[g + j] >> 7 << j); d[n++] = x[g + j] & 127; } } if (damage && !at) d[5] ^= 1; tx(d, n); run(10, 9); CHECK(m_op == 0x39 && !m_res, "piece"); }
    TX(3, 0); TX(0x3A, (uint8_t)i, len & 127, (uint8_t)(len >> 7), c & 127, c >> 7 & 127, c >> 14 & 127, c >> 21 & 127, c >> 28); run(100, 9); CHECK(m_op == 0x3A, "answer");
}
static void get(int i) { m_got = 0; do { unsigned at = m_got; TX(0x38, (uint8_t)i, at & 127, (uint8_t)(at >> 7)); m_op = 0; run(20, 9); CHECK(m_op == 0x53, "read"); if (m_got == at) break; } while (m_got < m_size); }
int main(void)
{
    om_ir_mount(); om_nam_mount(); om_engine_init(48000); om_state_restore(0); om_midi_init(&in, h, 0);
    run(1000, 9); CHECK(!m_status && !m_chains, "speaks unasked");
    TX(1); for (unsigned i = 0; i < om_module_count(); i++) TX(2, (uint8_t)i);
    run(1000, 9); CHECK(m_hello == 1, "hello"); CHECK(m_check == m_about, "check of the descriptions"); for (unsigned i = 0; i < om_module_count(); i++) CHECK(m_params[i] == m_seen[i] && m_params[i] == (int)om_module_at(i)->n_params, "module %u", i);
    TX(3, 1); run(500, 9); same(); CHECK(m_status > 5, "meters");
    set(2, 0, 1e9f); run(100, 9); CHECK(m_node[2].v[0] == om_engine_node(2)->mod->params[0].max, "limited"); CHECK(m_text[0], "text"); set(2, 0, NAN); run(100, 9); same();
    TX(0x11, ID(0), 1); TX(0x15, ID(1), 2); TX(0x12, 0, 127); run(100, 9); CHECK(m_op == 0x12 && !m_res, "add"); same(); int n = om_engine_count();
    TX(0x14, ID(n - 1), 0); run(100, 9); same(); TX(0x16, ID(0)); run(100, 9); CHECK(om_engine_count() == n + 1 && om_engine_node(0)->mod == om_engine_node(1)->mod, "duplicate"); same();
    TX(0x21, 4, 5, 'H', 'e', 'l', 'l', 'o'); run(100, 9); CHECK(om_preset_name(4) && !strcmp(om_preset_name(4), "Hello") && !m_res, "save"); same();
    TX(0x13, ID(0)); run(100, 9); CHECK(m_mod, "modified"); same(); TX(0x20, 4); run(200, 9); CHECK(!m_res && om_engine_count() == n + 1 && !m_mod, "load"); same();
    TX(0x20, 9); run(100, 9); CHECK(m_op == 0x20 && m_res >= 64, "empty preset"); TX(0x22, 4); run(100, 9); CHECK(!om_preset_name(4), "delete"); same();
    TX(0x28, OM_R_VOLUME, 55, 0); TX(0x28, OM_R_TUNER, 1, 0); TX(0x28, OM_R_TEMPO, 1000 & 127, 1000 >> 7); run(100, 9); CHECK(om_volume == 55 && om_tuner_on && om_engine_tempo() == 100, "settings"); same(); TX(0x28, OM_R_TUNER, 0, 0); run(100, 9); CHECK(!om_tuner_on, "tuner off");
    {   /* an impulse response arrives in pieces */
        CHECK(!strcmp(m_ir[0], om_ir_name(0)) && !m_ir[OM_IR_BUILTIN + 2][0], "ir list");
        static int16_t s[OM_IR_LEN]; for (int i = 0; i < OM_IR_LEN; i++) s[i] = (int16_t)(i < 900 ? rand() - 16384 : 0); s[0] = -32768; s[1] = 32767;
        for (int skip = 1; skip >= 0; skip--) {
            TX(3, 0); TX(0x30); run(20, 9); CHECK(m_op == 0x30 && !m_res, "begin");
            for (int k = skip; k < 112; k++) { uint8_t d[56] = { 0x31, (uint8_t)k }; for (int i = 0; i < 18; i++) { unsigned v = (uint16_t)s[k * 18 + i]; d[2 + 3 * i] = v & 127; d[3 + 3 * i] = v >> 7 & 127; d[4 + 3 * i] = (uint8_t)(v >> 14); } tx(d, 56); run(10, 9); CHECK(m_op == 0x31 && !m_res, "piece %d: %02x %d", k, m_op, m_res); }
            TX(3, 0); TX(0x32, 2, 6, 'M', 'y', ' ', 'c', 'a', 'b'); run(100, 9); CHECK(m_op == 0x32 && m_res == (skip ? 66 : 0), "commit %d", m_res);
        }
        unsigned n; float g; CHECK(!strcmp(m_ir[OM_IR_BUILTIN + 2], "My cab") && !memcmp(om_ir_data(OM_IR_BUILTIN + 2, &n, &g), s, sizeof s), "stored");
        om_ir_mount(); CHECK(!strcmp(om_ir_name(OM_IR_BUILTIN + 2), "My cab") && !memcmp(om_ir_data(OM_IR_BUILTIN + 2, &n, &g), s, sizeof s), "from flash");
        TX(0x33, 2); run(100, 9); CHECK(!m_res && !om_ir_name(OM_IR_BUILTIN + 2) && !m_ir[OM_IR_BUILTIN + 2][0], "deleted"); om_ir_mount(); CHECK(!om_ir_name(OM_IR_BUILTIN + 2), "gone"); same();
    }
    {   /* a capture too */
        TX(0x34); run(20, 9); CHECK(m_op == 0x34 && !m_res, "begin");
        for (unsigned k = 0; k < OM_NAM_PIECES; k++) { uint8_t d[58] = { 0x35, k & 127, k >> 7 }; for (int i = 0; i < 11; i++) { float f = 0.3f * ((float)rand() / (float)RAND_MAX - 0.5f); uint32_t v; memcpy(&v, &f, 4); for (int j = 0; j < 5; j++) d[3 + 5 * i + j] = v >> 7 * j & 127; } tx(d, 58); run(10, 9); CHECK(m_op == 0x35 && !m_res, "piece %u: %d", k, m_res); }
        TX(3, 0); TX(0x36, 7, 3, 'S', 'V', 'T'); m_op = 0; for (int i = 0; i < 400 && m_op != 0x36; i++) { run(5, 9); if (i == 3) TX(0x36, 7, 3, 'S', 'V', 'T'); } run(100, 9); CHECK(m_op == 0x36 && !m_res && !strcmp(m_nam[7], "SVT") && om_nam_get(7), "commit %d", m_res);
        TX(0x36, 8, 1, 'x'); run(100, 9); CHECK(m_res >= 64, "place"); TX(0x37, 7); run(100, 9); CHECK(!m_res && !m_nam[7][0] && !om_nam_get(7), "deleted"); same();
    }
    {   /* back up two presets, put them back; the chain does not notice */
        while (om_engine_count() < 16) { TX(0x12, (uint8_t)((om_engine_count() + 4) % om_module_count()), 127); run(50, 9); }
        TX(3, 0); set(0, 0, 0.123f); TX(0x15, ID(3), 3); TX(0x21, 5, 3, 'B', 'i', 'g'); run(200, 9); CHECK(!m_res, "save");
        static uint8_t big[2000]; get(5); unsigned len = m_size, rev = om_engine_rev(); memcpy(big, m_pre, len); CHECK(m_got == len && len > 420, "%u of %u", m_got, len);
        unsigned l2; const uint8_t *b = om_preset_read(5, &l2); CHECK(b && l2 == len && !memcmp(b, big, len), "read back");
        TX(3, 0); get(23); CHECK(!m_size && !m_got, "empty place"); TX(0x38, 24, 0, 0); run(20, 9); CHECK(m_op == 0x38 && m_res >= 64, "no such place");
        put(23, big, len, 0); CHECK(!m_res && om_preset_name(23) && !strcmp(om_preset_name(23), "Big") && om_engine_rev() == rev && om_preset_current() == 5 && !om_preset_modified(), "restore"); same();
        put(5, big, len, 0); CHECK(!m_res && !om_preset_modified(), "the same again");
        put(22, big, len, 1); CHECK(m_res == 66 && !om_preset_name(22), "damaged: %d", m_res); put(22, big, len - 1, 0); CHECK(m_res == 66, "cut off"); put(24, big, len, 0); CHECK(m_res >= 64, "place 25");
        big[2] = 'P'; put(5, big, len, 0); CHECK(!m_res && om_preset_modified() && !strcmp(om_preset_name(5), "Pig"), "replaced under the chain"); same();
        for (int i = 0; i < 20000; i++) { static uint8_t x[2000]; memcpy(x, big, len); for (int k = rand() % 4; k >= 0; k--) x[(unsigned)rand() % len] = (uint8_t)rand(); if (!om_preset_write(21, x, rand() % 3 ? len : (unsigned)rand() % (len + 1)) && !(i % 8)) om_preset_load(21); } om_preset_load(23);
        CHECK(om_engine_count() == 16 && om_engine_get(0, 0) == om_engine_node(0)->value[0], "loads"); get(23); big[2] = 'B'; CHECK(m_size == len && !memcmp(m_pre, big, len), "unchanged");
        TX(0x22, 5); TX(0x22, 21); TX(0x22, 23); TX(3, 0); run(500, 9); same();
    }
    while (om_engine_count() < 16) { TX(0x12, 0, 127); run(50, 9); } TX(0x12, 0, 127); run(100, 9); CHECK(m_res == 65, "full %d", m_res); same();
    /* over Bluetooth: USB wins while an app listens there; then the other app gets everything, and USB can take over again */
    in.wireless = 1; TX(3, 0); run(50, 9); link = 1; TX(0x13, ID(0)); run(100, 9); CHECK(om_engine_count() == 16, "USB must win");
    link = 0; run(4000, 9); link = 1; memset(m_node, 0, sizeof m_node); m_n = 0; m_hello = 0; TX(1); TX(3, 1); run(1000, 9); CHECK(m_hello == 1, "hello over Bluetooth"); same();
    TX(0x13, ID(15)); run(100, 9); CHECK(om_engine_count() == 15 && m_res == 0, "remove over Bluetooth"); same(); TX(0x12, 0, 127); TX(3, 0); run(100, 9); same();
    { uint8_t b[60]; CHECK(!om_remote_take(b, 60, 0), "USB must not get the answers"); }
    { int t = m_status, c; for (int i = 0; i < 60; i++) { TX(3, 0); run(40, 0); } c = m_status; run(5, 200); CHECK(c == t && m_status - t < 25, "too many levels waiting: %d", m_status - t); }
    m_status = 0; TX(3, 2); run(200, 9); m_status = 0; run(1000, 9); CHECK(m_status == 0, "goodbye: %d levels after it", m_status); TX(3, 1); run(1000, 9); same(); CHECK(m_status > 5, "back after goodbye");
    link = 0; in.wireless = 0; rx_n = 0; TX(3, 1); run(1000, 9); same(); CHECK(om_engine_count() == 16, "back on USB");
    /* stops by itself, and catches up on return */
    run(4000, 9); int st = m_status; run(1000, 9); CHECK(m_status == st, "still talking"); om_engine_remove(3); om_engine_set(0, 0, om_engine_node(0)->mod->params[0].min); TX(3, 0); run(500, 9); same();
    /* the computer stops reading, then the cable goes */
    for (int i = 0; i < 40; i++) { TX(3, 0); TX(3, 1); run(100, 0); } om_remote_reset(0); rx_n = 0; TX(3, 1); run(1000, 9); same();
    srand(5);
    for (int i = 0; i < 30000; i++) {
        uint8_t d[24]; unsigned k = 1 + (unsigned)rand() % 23; for (unsigned j = 0; j < k; j++) d[j] = rand() & 127;
        int c = om_engine_count(), a = c ? rand() % c : 0;
        if (rand() % 3 && c) { d[0] = (uint8_t)(0x10 + rand() % 7); d[1] = om_engine_node(a)->uid & 127; d[2] = om_engine_node(a)->uid >> 7 & 127; if (d[0] == 0x12) { d[1] %= om_module_count(); d[2] &= 15; } }
        if (rand() % 5 == 0) d[0] = (uint8_t)(0x20 + rand() % 3), d[1] %= 24, d[2] = k > 3 ? (uint8_t)(k - 3) : 0;
        tx(d, k); if (!(rand() % 3)) { TX(3, 0); }
        om_input_ev_t e = { (uint8_t)(1 + rand() % 6), (uint8_t)(rand() % 5), (int8_t)(rand() % 5 - 2) }; if (!(rand() % 4)) om_app_event(&e, now);
        run(rand() % 60, rand() % 9); om_state_tick(now);
    }
    TX(3, 0); run(1500, 9); same();
    printf("remote %s\n", fails ? "FAILED" : "ok"); return fails != 0;
}
