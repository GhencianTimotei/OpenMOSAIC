/* Drives the interface with simulated knobs and writes the screens as PPM files. */
#include "om_app.h"
#include "om_engine.h"
#include "om_preset.h"
#include "om_tuner.h"
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
 static int dfu; void om_app_request_dfu(void) { dfu++; }
void test_audio_tick(void) { static float l[48], r[48]; om_engine_process(l, r, 48); }
static uint16_t px[OM_SCR_W * OM_SCR_H]; static uint32_t now = 1000; static om_sys_t sys = { 1, 1, 1, 0, 1, 0, 0, 75, 0.2f, 0, 0.6f, 72, 0 };
static void ev(int t, int k, int d) { om_input_ev_t e = { t, k, d }; now += 100; om_app_tick(now); om_app_event(&e, now); }
static void pass(int ms) { while (ms-- > 0) om_app_tick(++now); }
static void sel(int n)    { for (int i = 0; i < abs(n); i++) ev(OM_EV_SELECT, 0, n > 0 ? 1 : -1); }
static void master(int n) { for (int i = 0; i < abs(n); i++) ev(OM_EV_MASTER, 0, n > 0 ? 1 : -1); }
static void push(int k) { ev(OM_EV_DOWN, k, 0); ev(OM_EV_CLICK, k, 0); ev(OM_EV_UP, k, 0); }
static void hold(int k) { ev(OM_EV_DOWN, k, 0); ev(OM_EV_HOLD, k, 0); ev(OM_EV_UP, k, 0); }
static void fast(int t, int k) { om_input_ev_t e = { t, k, 0 }; om_app_event(&e, now); }
static void step_on(int k) { fast(OM_EV_DOWN, k); pass(60); fast(OM_EV_CLICK, k); fast(OM_EV_UP, k); pass(200); }
static void pair(int k1, int k2, int ms)    /* second switch 40 ms after the first */
{
    fast(OM_EV_DOWN, k1); pass(40); fast(OM_EV_DOWN, k2); pass(ms); if (ms >= 600) { fast(OM_EV_HOLD, k1); fast(OM_EV_HOLD, k2); }
    fast(OM_EV_UP, k2); pass(30); fast(OM_EV_UP, k1); pass(200);
}
#define SEL OM_PUSH_SELECT
#define MAS OM_PUSH_MASTER
#define A OM_FS_A
#define B OM_FS_B
#define C OM_FS_C
static int lit(int k) { static uint8_t v[3][3]; om_app_leds(v, now); int m = 0; for (int i = 0; i < 3; i++) if (v[k][i] > m) m = v[k][i]; return m > 20 ? 2 : m > 0; }
static void quiet(void) { now += 3000; sys.seconds = now / 1000 + 1; }
static void shot(const char *dir, const char *n)
{
    char f[300]; snprintf(f, sizeof f, "%s/%s.ppm", dir, n); om_app_draw(px, OM_SCR_W, &sys, 1);
    FILE *o = fopen(f, "wb"); fprintf(o, "P6 %d %d 255\n", OM_SCR_W, OM_SCR_H);
    for (int i = 0; i < OM_SCR_W * OM_SCR_H; i++) { unsigned p = px[i]; fputc(p >> 8 & 0xf8, o); fputc(p >> 3 & 0xfc, o); fputc(p << 3 & 0xf8, o); }
    fclose(o);
}
#define NEED(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
int main(int c, char **v)
{
    const char *d = c > 1 ? v[1] : "."; int bad = 0;
    om_engine_init(48000); om_state_restore(0);
    shot(d, "1_chain");
    /* SELECTOR moves, opens and edits; MASTER is volume, back and on/off */
    sel(2); push(SEL); sel(1); push(SEL); float v0 = om_engine_get(2, 1); sel(10); shot(d, "2_params"); NEED(om_engine_get(2, 1) > v0);
    float v1 = om_engine_get(2, 1); push(SEL); sel(1); NEED(om_engine_get(2, 1) == v1); sel(-1); push(SEL); sel(5); NEED(om_engine_get(2, 1) != v1); push(MAS); NEED(om_engine_get(2, 1) == v1);
    master(-10); NEED(om_volume == 80); shot(d, "2b_volume"); quiet(); push(MAS);
    hold(SEL); sel(1); shot(d, "3_menu"); push(SEL); sel(6); shot(d, "4_picker"); push(SEL);
    NEED(om_engine_count() == 9); quiet(); shot(d, "5_added");
    hold(SEL); sel(4); push(SEL); NEED(om_engine_count() == 10); NEED(om_engine_node(3)->mod == om_engine_node(4)->mod);
    const om_module_t *m = om_engine_node(4)->mod; hold(SEL); sel(2); push(SEL); sel(2); shot(d, "5b_moving"); push(SEL); NEED(om_engine_node(6)->mod == m);
    master(-10); NEED(om_volume == 60); quiet(); master(99); NEED(om_volume == 100); master(-99); NEED(om_volume == 0); master(30);
    push(MAS); NEED(!om_engine_node(6)->enabled); push(MAS); NEED(om_engine_node(6)->enabled);
    /* STOMP without assignments */
    om_foot_mode = 0;
    step_on(C); NEED(!om_engine_node(6)->enabled && !lit(2)); step_on(C); NEED(lit(2) == 2 && !lit(0)); NEED(om_engine_node(6)->enabled);
    step_on(B); pass(240); step_on(B); NEED((int)(om_engine_tempo() + .5f) == 120); { int on = 0; for (int i = 0; i < 500; i++) { now++; on += lit(1) == 2; } NEED(on == 60); } shot(d, "6_tap");
    step_on(A); NEED(om_engine_bypassed() && lit(0) == 2 && !lit(2)); quiet(); shot(d, "7_bypass"); step_on(A); NEED(!om_engine_bypassed());
    /* one switch for two modules */
    hold(SEL); sel(5); push(SEL); push(SEL); push(SEL); shot(d, "7b_assign"); NEED(om_engine_node(6)->foot == 3); push(MAS); sel(-4); hold(SEL); sel(5); push(SEL); push(SEL); push(SEL); push(MAS);
    int e2 = om_engine_node(2)->enabled, e6 = om_engine_node(6)->enabled; NEED(om_engine_node(2)->foot == 3); step_on(C); NEED(om_engine_node(2)->enabled == om_engine_node(6)->enabled && om_engine_node(2)->enabled == !(e2 | e6)); quiet(); shot(d, "7c_stomp");
    step_on(C); NEED(om_engine_node(2)->enabled && om_engine_node(6)->enabled); om_engine_foot(2, 0); om_engine_foot(6, 0);
    /* system */
    hold(SEL); sel(19); push(SEL); sel(1); push(SEL); sel(1); quiet(); shot(d, "8_system"); NEED(om_usb_mode == OM_USB_FX); push(MAS); NEED(om_usb_mode != OM_USB_FX);
    sel(1); push(SEL); sel(1); push(SEL); NEED(om_bt_mode == OM_BT_MIX); sel(1); push(SEL); sel(-10); quiet(); shot(d, "8b_bt"); NEED(om_bt_volume == 80); push(MAS); NEED(om_bt_volume == 100); om_bt_mode = 0;
    sel(3); push(SEL); sel(1); NEED(om_view == 1); push(SEL); push(MAS); shot(d, "8c_grid"); hold(SEL); sel(19); push(SEL); sel(6); push(SEL); sel(-1); push(SEL); NEED(!om_view); sel(5); push(SEL); shot(d, "9_dfu"); push(SEL); NEED(!dfu); push(MAS); push(SEL); hold(SEL); NEED(dfu == 1); push(MAS); push(MAS);
    /* presets: save under a new name, change, reload, delete */
    hold(MAS); quiet(); shot(d, "12_presets_empty"); push(SEL); push(SEL); sel(1); shot(d, "13_naming"); hold(SEL);
    NEED(om_preset_name(0) && !strcmp(om_preset_name(0), "Pseset 1A")); NEED(om_preset_current() == 0 && !om_preset_modified());
    int cnt = om_engine_count(); om_engine_remove(0); NEED(om_preset_modified()); quiet(); shot(d, "14_changed");
    hold(MAS); sel(1); push(SEL); hold(SEL); NEED(om_preset_current() == 1);
    hold(MAS); sel(-1); quiet(); shot(d, "15_presets"); push(SEL); NEED(om_engine_count() == cnt); shot(d, "16_loaded");
    /* pairs: hold A+B = STOMP on/off, short = bank, hold B+C = tuner; no single switch may fire */
    float bpm = om_engine_tempo(); int en = om_engine_node(0)->enabled;
    pair(A, B, 700); NEED(om_foot_mode == 1); shot(d, "17_mode"); NEED(!om_engine_bypassed() && om_engine_tempo() == bpm);
    step_on(B); NEED(om_preset_current() == 1 && om_engine_count() == cnt - 1); step_on(A); NEED(om_preset_current() == 0 && om_engine_count() == cnt); step_on(C); NEED(om_preset_current() == 0); shot(d, "17b_empty");
    NEED(lit(0) == 2 && lit(1) == 1 && !lit(2)); pair(C, B, 100); NEED(!lit(0) && !lit(1)); shot(d, "18_bank"); NEED(om_preset_current() == 0); step_on(A); NEED(om_preset_current() == 0); pair(B, A, 100); step_on(B); NEED(om_preset_current() == 1);
    pair(A, B, 100); shot(d, "18b_bank_wrap"); push(MAS); pair(B, C, 100); step_on(A); NEED(om_preset_current() == 0);
    pair(B, A, 700); NEED(om_foot_mode == 0); NEED(om_engine_node(0)->enabled == en);
    pair(B, C, 700); NEED(om_tuner_on);
    static float l[48], r[48]; for (int hz = 0; hz < 3; hz++) {
        for (int b = 0; b < 400; b++) { for (int i = 0; i < 48; i++) l[i] = r[i] = 0.1f * sinf(6.2831853f * (hz == 0 ? 110.0f : hz == 1 ? 81.7f : 200.0f) * (float)(b * 48 + i) / 48000.0f); om_tuner_feed(l, r, 48); }
        for (int k = 0; k < 20; k++) { now += 40; om_app_tick(now); om_app_draw(px, OM_SCR_W, &sys, 0); }
        NEED(lit(0) == (hz == 1 ? 2 : 0) && lit(1) == (hz == 0 ? 2 : 0) && lit(2) == (hz == 2 ? 2 : 0));
        shot(d, hz == 0 ? "21_tuner" : hz == 1 ? "21b_flat" : "21c_sharp");
    }
    step_on(A); NEED(!om_tuner_on && !om_engine_bypassed()); pair(C, B, 700); NEED(om_tuner_on); push(MAS); NEED(!om_tuner_on);
    /* MIDI: >= 64 = on; channel = module for the knobs */
#define CC(ch, n, v) (now += 100, om_app_midi(0xB0 | (ch), n, v, now))
#define PC(n) (now += 100, om_app_midi(0xC0, n, 0, now))
    PC(1); NEED(om_preset_current() == 1); PC(0); NEED(om_preset_current() == 0); PC(5); NEED(om_preset_current() == 0); PC(99); NEED(om_preset_current() == 0);
    CC(0, 82, 127); NEED(om_preset_current() == 1); CC(0, 82, 0); NEED(om_preset_current() == 1); CC(0, 82, 127); NEED(om_preset_current() == 0); CC(0, 81, 127); NEED(om_preset_current() == 1); PC(0);
    CC(3, 22, 0); NEED(!om_engine_node(2)->enabled); CC(0, 22, 127); NEED(om_engine_node(2)->enabled); CC(0, 35, 127); CC(0, 36, 0); NEED(om_engine_bypassed()); CC(0, 36, 127); NEED(!om_engine_bypassed());
    for (int i = 0; i < om_engine_count(); i++) for (uint32_t k = 0; k < om_engine_node(i)->mod->n_params && k < 30; k++) { const om_param_t *p = &om_engine_node(i)->mod->params[k]; float was = om_engine_get(i, k);
        CC(i, 50 + k, 127); NEED(fabsf(om_engine_get(i, k) - p->max) < 1e-3f * (1 + fabsf(p->max))); CC(i, 50 + k, 0); NEED(fabsf(om_engine_get(i, k) - p->min) < 1e-3f * (1 + fabsf(p->min))); om_engine_set(i, k, was); }
    CC(15, 50, 127); CC(0, 79, 127); CC(0, 7, 127); NEED(om_volume == 100); CC(0, 7, 0); NEED(om_volume == 0); CC(0, 7, 76); NEED(om_volume == 60);
    CC(0, 80, 127); NEED(om_tuner_on); CC(0, 85, 127); NEED(!om_tuner_on && !om_engine_bypassed()); CC(0, 80, 127); CC(0, 80, 0); NEED(!om_tuner_on);
    om_foot_mode = 0; CC(0, 85, 127); NEED(om_engine_bypassed()); CC(0, 85, 0); NEED(om_engine_bypassed()); CC(0, 85, 127); NEED(!om_engine_bypassed()); om_foot_mode = 1; CC(0, 86, 127); NEED(om_preset_current() == 1); PC(0); om_foot_mode = 0;
    now += 3000; CC(0, 88, 127); now += 400; CC(0, 88, 127); NEED((int)(om_engine_tempo() + .5f) == 120); quiet(); hold(MAS); sel(1); PC(0); NEED(om_preset_current() == 0); push(MAS); push(MAS);
    /* save and delete from the preset list */
    hold(MAS); sel(-30); sel(1); hold(SEL); shot(d, "19_slotmenu"); sel(1); push(SEL); shot(d, "19b_delete"); push(SEL); NEED(om_preset_name(1)); hold(SEL); NEED(!om_preset_name(1)); push(MAS);
    sys.bat = 9; quiet(); shot(d, "19_low"); sys.power = 1; sys.bat = 100; hold(MAS); hold(MAS); shot(d, "20_power"); sys.power = 0;
    while (om_engine_count() < 16) om_engine_insert(om_module_at(om_engine_count() % om_module_count()), -1);
    quiet(); sel(-40);
    {   /* meters: a loud sine through all kinds of modules */
        static float l[48], r[48]; int gr = -1; static om_sys_t s2; s2 = sys; for (int i = 0; i < om_engine_count(); i++) om_engine_enable(i, 1);
        for (int b = 0; b < 3000; b++) { for (int i = 0; i < 48; i++) l[i] = r[i] = 0.7f * sinf(6.2831853f * 200.0f * (float)(b * 48 + i) / 48000.0f); om_engine_process(l, r, 48); if (b % 40 == 39) { now += 40; om_engine_meters(now); om_app_meters(px, OM_SCR_W, &s2); } }
        shot(d, "22_meters"); om_view = 1; om_app_touch(); shot(d, "22b_grid"); om_view = 0; om_app_touch();
        /* the levels go on beside a message, and never over it */
        for (int v = 0; v < 2; v++) {
            static uint16_t was[OM_SCR_W * OM_SCR_H]; float in[OM_NODES_MAX]; int in_box = 0, moved = 0;
            om_view = (uint8_t)v; om_app_note("Bass Synth off"); shot(d, v ? "25b_note_grid" : "25_note"); memcpy(was, px, sizeof was);
            for (int i = 0; i < om_engine_count(); i++) { om_node_t *n = (om_node_t *)om_engine_node(i); in[i] = n->in; n->in = 0; }
            for (int i = 0; i < 40; i++) om_app_meters(px, OM_SCR_W, &s2);
            for (int i = 0; i < OM_SCR_W * OM_SCR_H; i++) if (px[i] != was[i]) { int x = i % OM_SCR_W, y = i / OM_SCR_W; if (y >= 60 && y < 98 && x >= 100 && x < 220) in_box++; else moved++; }
            NEED(!in_box && moved > 100);
            for (int i = 0; i < om_engine_count(); i++) ((om_node_t *)om_engine_node(i))->in = in[i];
        }
        om_view = 0; quiet(); int clips = 0; for (int i = 0; i < om_engine_count(); i++) { const om_node_t *n = om_engine_node(i); clips += n->clip; if (!strcmp(n->mod->id, "om.comp")) gr = i; }
        NEED(om_engine_node(0)->in > 0.69f && om_engine_node(0)->in < 0.71f);
        if (gr < 0) { om_engine_remove(1); om_engine_insert(om_module_find("om.comp"), 0); gr = 0; for (int b = 0; b < 400; b++) { for (int i = 0; i < 48; i++) l[i] = r[i] = 0.7f * sinf(6.2831853f * 200.0f * (float)(b * 48 + i) / 48000.0f); om_engine_process(l, r, 48); } om_engine_meters(now); }
        { const om_node_t *n = om_engine_node(gr); float want = (20 * log10f(n->in) - om_engine_get(gr, 0)) * (1 - 1 / om_engine_get(gr, 1)); printf("in %.1f dB, full reduction %.1f\n", 20 * log10f(n->in), want); NEED(n->red < want + 0.1f && n->red > want - 4); } printf("meters: %d clipping, compressor turns down %.1f dB\n", clips, om_engine_node(gr)->red);
        sel(gr); push(SEL); shot(d, "23_comp"); push(MAS); sel(-40); sel(gr ? 0 : 2); push(SEL); shot(d, "24_module"); push(MAS); sel(-40);
    }
    sel(40); shot(d, "10_full"); for (int i = 0; i < 40 && om_engine_count(); i++) { hold(SEL); sel(7); push(SEL); } NEED(!om_engine_count()); shot(d, "11_empty");
    srand(7); for (int i = 0; i < 40000; i++) {
        if (!(rand() % 4)) om_app_midi(rand() & 1 ? 0xB0 | (rand() & 15) : 0xC0, rand() & 127, rand() & 127, now);
        int k = rand() % 9; if (k < 4) (k & 1 ? sel : master)(rand() % 9 - 4); else if (k == 4) push(rand() % 5); else if (k == 5) hold(rand() % 5);
        else if (k == 6) pair(A + rand() % 3, A + rand() % 3, rand() % 900); else if (k == 7) { fast(rand() & 1 ? OM_EV_DOWN : OM_EV_UP, A + rand() % 3); pass(rand() % 200); }
        else { om_app_draw(px, OM_SCR_W, &sys, 0); om_state_tick(now); } }
    printf(bad ? "ui FAILED\n" : "ui ok\n"); return bad;
}
