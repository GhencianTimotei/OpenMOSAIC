/* Runs the engine and every module on the computer: sh host/test.sh */
#include "om_engine.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
static float L[48], R[48], peak, rms; static double ph; static int src = 1; static unsigned rng = 1;
static float in_level = 0.3f;
void test_audio_tick(void)
{
    double sum = 0;
    for (int i = 0; i < 48; i++) {
        rng = rng * 1664525u + 1013904223u; ph += 220.0 / 48000;
        L[i] = R[i] = src == 1 ? in_level * (float)sin(6.283185307 * ph) : src == 2 ? in_level * ((int)rng / 2147483648.0f) : 0;
    }
    om_engine_process(L, R, 48);
    peak = 0;
    for (int i = 0; i < 48; i++) {
        float a = fabsf(L[i]), b = fabsf(R[i]); if (!(a < 1e9f) || !(b < 1e9f)) { peak = 1e9f; return; }
        if (a > peak) peak = a; if (b > peak) peak = b; sum += L[i] * L[i];
    }
    rms = (float)sqrt(sum / 48);
}
static float run(int ms) { float p = 0; while (ms--) { test_audio_tick(); if (peak > p) p = peak; } return p; }
static void clear(void) { while (om_engine_count()) om_engine_remove(0); run(5); }
int main(void)
{
    char t[32];
    om_engine_init(48000);
    printf("%u modules\n", om_module_count());
    CHECK(om_module_count() >= 14, "modules missing");
    {   /* Warmth: noon = as loud as before, the ends are 20 dB up and down; a sound saved without Volume gets noon */
        const om_module_t *w = om_module_find("om.warmth"); const float old[3] = { 0.4f, 0.5f, 1.0f };
        om_node_cfg_t c = { 0 }; c.mod = w; c.value = old; c.n = 3; c.enabled = 1;
        clear(); om_engine_load(&c, 1); CHECK(om_engine_get(0, 3) == 0.5f, "old warmth sound"); src = 1; run(200); float mid = run(50);
        om_engine_text(0, 3, t, sizeof t); CHECK(!strcmp(t, "0.0 dB"), "warmth text %s", t);
        om_engine_set(0, 3, 1); run(200); float up = run(50); om_engine_set(0, 3, 0); run(200); float down = run(50);
        om_engine_text(0, 3, t, sizeof t); CHECK(!strcmp(t, "-20.0 dB"), "warmth text %s", t);
        CHECK(fabsf(up / mid - 10) < 0.1f && fabsf(down / mid - 0.1f) < 0.001f, "warmth volume %f %f %f", mid, up, down);
    }
    clear(); src = 1; run(20); peak = run(20); CHECK(fabsf(peak - 0.3f) < 0.01f, "empty chain not transparent %f", peak);

    for (unsigned m = 0; m < om_module_count(); m++) {
        const om_module_t *mod = om_module_at(m);
        clear(); CHECK(!om_engine_insert(mod, -1), "%s open", mod->id);
        src = 1; float d = run(1500);
        CHECK(d > 0.001f && d < 3.0f, "%s default peak %f", mod->id, d);
        printf("%-14s %-12s peak %.3f :", mod->id, mod->name, d);
        for (unsigned i = 0; i < mod->n_params; i++) { om_engine_text(0, i, t, sizeof t); CHECK(t[0], "%s text %u", mod->id, i); printf(" %s=%s", mod->params[i].name, t); }
        puts("");
        /* every parameter to both ends and random mixes, sine and noise */
        for (int k = 0; k < 400; k++) {
            for (unsigned i = 0; i < mod->n_params; i++) {
                const om_param_t *p = &mod->params[i]; rng = rng * 1664525u + 1013904223u; int c = rng >> 29;
                om_engine_set(0, i, c == 0 ? p->min : c == 1 ? p->max : om_param_from_norm(p, (rng & 0xffff) / 65535.0f));
            }
            src = 1 + (k & 1); in_level = 1.0f; float q = run(25);
            if (!(q < 100.0f))      /* EQ: 36 dB of legitimate boost */ { CHECK(0, "%s unstable peak %f", mod->id, q); break; }
        }
        in_level = 0.3f;
        for (unsigned i = 0; i < mod->n_params; i++) om_engine_set(0, i, mod->params[i].def);
        src = 0; run(9000); float q = run(50); CHECK(q < 0.003f, "%s does not decay: %f", mod->id, q);
        om_engine_enable(0, 0); src = 1; run(20); peak = run(20); CHECK(fabsf(peak - 0.3f) < 0.01f, "%s bypass peak %f", mod->id, peak);
    }

    /* the point of it: several instances, separate settings */
    clear(); const om_module_t *g = om_module_find("om.gain"), *dl = om_module_find("om.delay");
    for (int i = 0; i < 3; i++) om_engine_insert(g, -1);
    om_engine_set(0, 0, -6); om_engine_set(1, 0, -6); om_engine_set(2, 0, 12); src = 1; run(100); peak = run(20);
    CHECK(fabsf(peak - 0.3f) < 0.01f, "3 gains %f", peak);
    om_engine_set(1, 0, 0); run(100); peak = run(20); CHECK(fabsf(peak - 0.6f) < 0.02f, "independent %f", peak);
    clear(); om_engine_insert(dl, -1); om_engine_insert(dl, -1);
    om_engine_set(0, 1, 100); om_engine_set(1, 1, 333); CHECK(om_engine_get(0, 1) == 100 && om_engine_get(1, 1) == 333, "delay settings");

    /* order matters and edits don't click: output steps stay small */
    clear(); om_engine_load_default(); CHECK(om_engine_count() == 8, "default chain %d", om_engine_count()); run(500);
    printf("default chain peak %.3f\n", run(100));
    srand(1); float worst = 0;
    for (int k = 0; k < 1500; k++) {
        int n = om_engine_count(), c = rand() % 4;
        if (c == 0 && n < OM_NODES_MAX) om_engine_insert(om_module_at(rand() % om_module_count()), rand() % (n + 1));
        else if (c == 1 && n > 1) om_engine_remove(rand() % n);
        else if (n) c == 2 ? (void)om_engine_move(rand() % n, rand() % n) : om_engine_enable(rand() % n, rand() & 1);
        float p = run(5); if (p > worst) worst = p;
        CHECK(p < 60, "edit %d peak %f", k, p);
    }
    printf("random edits: worst peak %.2f\n", worst);
    while (om_engine_count() < OM_NODES_MAX) om_engine_insert(g, 0);
    CHECK(om_engine_insert(g, 0) < 0, "limit");
    clear(); CHECK(om_engine_remove(0) < 0 && om_engine_move(0, 1) < 0, "bounds");

    /* NaN must not get out */
    om_engine_insert(om_module_find("om.reverb"), -1); L[0] = NAN; for (int i = 0; i < 48; i++) L[i] = R[i] = NAN;
    om_engine_process(L, R, 48); src = 1; peak = run(200); CHECK(peak < 2, "NaN stuck %f", peak);
    clear();
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
