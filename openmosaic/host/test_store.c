/* Presets and flash store: normal use, wear, garbage, and pulling the plug at
 * every possible moment of a write. */
#include "om_engine.h"
#include "om_flash.h"
#include "om_io.h"
#include "om_preset.h"
#include "om_store.h"
#include "om_shutdown.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern uint8_t om_fake_flash[OM_STORE_SECTORS * OM_FLASH_SECTOR]; extern long om_fake_power; extern int om_fake_erases;

void test_audio_tick(void) { static float l[48], r[48]; om_engine_process(l, r, 48); }
static int fails;
#define CHECK(c, ...) do { if (!(c)) { if (fails++ < 20) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } } while (0)
static uint8_t want[OM_STORE_KEYS][OM_STORE_MAX], got[OM_STORE_MAX]; static int wl[OM_STORE_KEYS];
static void fill(uint8_t *b, int n) { for (int i = 0; i < n; i++) b[i] = (uint8_t)rand(); }
static void verify(const char *w, int skip)
{
    for (int k = 0; k < OM_STORE_KEYS; k++) {
        if (k == skip) continue;
        int n = om_store_get(k, got, sizeof got);
        CHECK(n == wl[k] && !memcmp(got, want[k], n), "%s: key %d length %d want %d", w, k, n, wl[k]);
    }
}
/* runs for ms and returns what was reported last (0 = nothing) and how often */
static uint32_t pt = 5000; static int seen[6];
static int power(int ms, int key, int mv, int ext)
{
    int last = 0; memset(seen, 0, sizeof seen);
    for (int i = 0; i < ms; i += 5) { int r = om_shutdown_step(pt += 5, key, mv, ext); if (r) { seen[r]++; last = r; } }
    return last;
}
static void test_shutdown(void)
{
    CHECK(!power(10000, 1, 4000, 0), "still held from switching on");
    CHECK(!power(100, 0, 4000, 0) && !power(400, 1, 4000, 0) && !power(50, 0, 4000, 0), "short press");
    CHECK(power(1900, 1, 4000, 0) == OM_PWR_HOLDING && seen[OM_PWR_HOLDING] == 1 && !power(50, 0, 4000, 0), "let go in time");
    CHECK(power(2100, 1, 4000, 0) == OM_PWR_OFF_KEY && seen[OM_PWR_OFF_KEY] == 1, "2 s switches off"); power(50, 0, 4000, 0);
    CHECK(power(2100, 1, 0, 1) == OM_PWR_OFF_KEY, "also on the charger"); power(50, 0, 4000, 0);
    CHECK(!power(60000, 0, 3000, 1) && !power(60000, 0, 0, 0), "never while charging or without a reading");
    CHECK(!power(60000, 0, 3700, 0), "normal"); CHECK(!power(1000, 0, 3300, 0), "short dip"); power(30000, 0, 3700, 0);
    CHECK(power(60000, 0, 3550, 0) == OM_PWR_LOW && seen[OM_PWR_LOW] == 1, "one warning");
    CHECK(power(15000, 0, 3450, 0) == OM_PWR_EMPTY && !power(10000, 0, 4100, 1) && !power(5000, 0, 3700, 0), "charger in time");
    power(60000, 0, 3450, 0); CHECK(seen[OM_PWR_OFF_EMPTY] && seen[OM_PWR_LOW] && seen[OM_PWR_EMPTY], "empty switches off");
}
int main(void)
{
    test_shutdown();
    /* worst case: every place full with the largest record that 16 modules make */
    srand(3); memset(om_fake_flash, 0xff, sizeof om_fake_flash); CHECK(!om_store_mount(), "mount");
    for (int i = 0; i < 6000; i++) {
        int k = rand() % 26, n = i < 26 ? 1100 : rand() % 8 ? rand() % 1100 : 0; if (i < 26) k = i;
        fill(want[k], n); wl[k] = n; CHECK(!om_store_put(k, want[k], n), "put %d", i);
        if (i % 97 == 0) { verify("run", -1); om_store_mount(); verify("remount", -1); }
    }
    printf("store: 6000 writes, %d erases\n", om_fake_erases);
    /* power cut at a random moment, over and over: only the record being written may be old or new */
    int cuts = 0;
    for (int i = 0; i < 60000; i++) {
        static uint8_t nw[OM_STORE_MAX]; int k = rand() % 26, n = rand() % 1100; fill(nw, n);
        om_fake_power = rand() % (i & 1 ? 1500 : 9000); int e = om_store_put(k, nw, n); int cut = om_fake_power == 0; om_fake_power = -1;
        if (cut) { cuts++; om_store_mount(); }
        int m = om_store_get(k, got, sizeof got), isnew = m == n && !memcmp(got, nw, n), isold = m == wl[k] && !memcmp(got, want[k], m);
        CHECK(isnew || isold, "cut %d key %d", i, k); CHECK(e || isnew, "reported saved but is not");
        if (isnew) { memcpy(want[k], nw, n); wl[k] = n; }
        if (cut || i % 50 == 0) verify("cut", -1);
        unsigned u, b, w; om_store_info(&u, &b, &w);
        if (cut && !b) { int z = om_store_put(k, want[k], wl[k]); CHECK(!z, "stuck after cut %d", i); }
        if (fails > 20) break;
    }
    printf("store: %d power cuts\n", cuts);
    /* power cut during the repair itself */
    for (int i = 0; i < 20000 && fails < 20; i++) {
        int k = rand() % 26, n = rand() % 1100; static uint8_t nw[OM_STORE_MAX]; fill(nw, n);
        om_fake_power = rand() % 3000; om_store_put(k, nw, n);
        for (int j = 0; j < 3; j++) { om_fake_power = rand() % 300; om_store_mount(); }
        om_fake_power = -1; om_store_mount();
        int m = om_store_get(k, got, sizeof got); if (m == n && !memcmp(got, nw, n)) { memcpy(want[k], nw, n); wl[k] = n; }
        verify("double cut", -1); CHECK(!om_store_put(k, want[k], wl[k]), "stuck %d", i);
    }
    /* garbage must not crash or hang */
    for (int i = 0; i < 300; i++) {
        for (int j = 0; j < 200; j++) om_fake_flash[rand() % sizeof om_fake_flash] = (uint8_t)rand();
        if (i % 10 == 0) for (unsigned j = 0; j < sizeof om_fake_flash; j++) om_fake_flash[j] = (uint8_t)rand();
        om_store_mount(); om_store_put(3, want[3], 100);
    }

    /* presets */
    memset(om_fake_flash, 0xff, sizeof om_fake_flash);
    om_engine_init(48000);
    CHECK(!om_state_restore(0) && om_engine_count() == 8, "first start gives the default chain");
    CHECK(om_preset_step(1) == -1, "no presets");
    om_engine_set(2, 1, 7.5f); om_engine_set_tempo(133); CHECK(!om_preset_save(4, "Crunch"), "save"); CHECK(!om_preset_modified(), "clean");
    om_engine_remove(7); om_engine_enable(0, 1); om_engine_foot(1, 3); CHECK(om_preset_modified(), "changed"); CHECK(!om_preset_save(0, "A name that is longer"), "save 2");
    CHECK(!strcmp(om_preset_name(0), "A name that is l"), "name cut: %s", om_preset_name(0));
    CHECK(!om_preset_load(4) && !om_engine_node(1)->foot && !om_preset_load(0) && om_engine_node(1)->foot == 3 && om_engine_node(0)->enabled, "footswitch");
    CHECK(om_preset_step(1) == 4 && om_preset_step(-1) == 4, "step"); CHECK(!om_preset_load(4), "load");
    CHECK(om_engine_count() == 8 && om_engine_get(2, 1) == 7.5f && !om_engine_node(0)->enabled && om_engine_tempo() == 133, "contents");
    /* everything comes back after power-off, also unsaved edits */
    om_engine_insert(om_module_find("om.delay"), 0); om_engine_set(0, 1, 444); om_volume = 37; om_in_mode = 2; om_foot_mode = 1; om_view = 1; om_bt_mode = 2; om_bt_volume = 38;
    uint32_t t = 1000; for (int i = 0; i < 1000; i++) om_state_tick(t += 5);
    unsigned u, b, w0, w; om_store_info(&u, &b, &w0); for (int i = 0; i < 5000; i++) om_state_tick(t += 5); om_store_info(&u, &b, &w); CHECK(w == w0, "writes while idle");
    om_engine_set(0, 1, 100); om_volume = 100; om_in_mode = 0; om_foot_mode = 0; om_view = 0; om_bt_mode = 0; om_bt_volume = 100;
    CHECK(om_state_restore(0) == 1 && om_engine_count() == 9 && om_engine_get(0, 1) == 444 && om_volume == 37 && om_in_mode == 2 && om_foot_mode == 1 && om_view == 1 && om_bt_mode == 2 && om_bt_volume == 38, "restored");
    CHECK(om_preset_current() == 4 && om_preset_modified(), "still marked as changed");
    om_state_confirm(); CHECK(om_state_restore(0) == 1 && om_state_restore(0) == 1, "one failed start is forgiven"); CHECK(om_state_restore(0) == -1, "two failed starts must give a safe start"); om_state_confirm(); CHECK(om_state_restore(0) == 1, "normal again");
    CHECK(om_state_restore(1) == -1 && om_engine_count() == 8 && om_engine_get(0, 1) != 444, "safe start"); om_state_confirm(); CHECK(om_state_restore(0) == 1 && om_engine_get(0, 1) == 444, "safe start keeps the saved chain");
    om_state_confirm(); CHECK(!om_preset_erase(4) && !om_preset_name(4) && om_preset_load(4) < 0, "erase"); om_state_restore(0); CHECK(!om_preset_name(4) && om_preset_name(0), "erase stays");
    om_engine_set(0, 0, om_engine_node(0)->mod->params[0].min); om_volume = 55; om_state_flush(); om_volume = 100; CHECK(om_state_restore(0) == 1 && om_volume == 55, "saved at once"); om_state_confirm();
    /* the flash chip stops working for a while: say so, do not hammer it, and save once it is back */
    { extern int om_fake_broken; int told = 0; om_fake_broken = 1; om_engine_set(0, 0, om_engine_node(0)->mod->params[0].max); unsigned w2;
      om_store_info(&u, &b, &w0); for (int i = 0; i < 40000; i++) told += om_state_tick(t += 5) != 0; om_store_info(&u, &b, &w2);
      CHECK(told == 6, "told %d times", told); CHECK(w2 - w0 < 400, "%u attempts", w2 - w0);
      om_engine_set(0, 0, om_engine_node(0)->mod->params[0].min); for (int i = 0; i < 1000; i++) om_state_tick(t += 5);
      om_fake_broken = 0; for (int i = 0; i < 4000; i++) om_state_tick(t += 5);
      float v = om_engine_get(0, 0); om_engine_set(0, 0, om_engine_node(0)->mod->params[0].max); CHECK(om_state_restore(0) == 1 && om_engine_get(0, 0) == v, "saved after the fault"); om_state_confirm(); }
    /* the largest chain fits in every place */
    const om_module_t *big = om_module_at(0); for (unsigned i = 0; i < om_module_count(); i++) if (om_module_at(i)->n_params * 4 + strlen(om_module_at(i)->id) > big->n_params * 4 + strlen(big->id)) big = om_module_at(i);
    while (om_engine_count()) om_engine_remove(0); while (om_engine_count() < 16) om_engine_insert(big, 0);
    for (int i = 0; i < OM_PRESETS; i++) { om_engine_set(0, 0, big->params[0].min + 0.01f * i); CHECK(!om_preset_save(i, "Big"), "big %d", i); }
    for (int i = 0; i < OM_PRESETS; i++) CHECK(!om_preset_load(i) && om_engine_count() == 16, "big load %d", i);
    om_store_info(&u, &b, &w); printf("24 presets of 16 x %s: %u bytes, %u sectors blank\n", big->name, u, b);
    printf(fails ? "store: %d FAILED\n" : "store ok\n", fails); return fails != 0;
}
