/* Parametric EQ: response, silence when flat, no clicks while turning. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "om_engine.h"
void test_audio_tick(void) {}
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
enum { LOCUT, SHAPE1, F1, G1, Q1, F2, G2, Q2, F3, G3, Q3, SHAPE4, F4, G4, Q4, HICUT, LEVEL };
static const om_module_t *M; static void *st;
static const om_host_t H = { 48000, 48, om_port_alloc, om_port_free, 0 };
static void fresh(void) { free(st); st = calloc(1, M->state_size); M->open(st, &H); for (uint32_t i = 0; i < M->n_params; i++) M->set(st, i, M->params[i].def); }
static float x[2][48], y[2][48]; static double ph;
static void block(double hz, double a)
{
    const float *in[2] = { x[0], x[1] }; float *out[2] = { y[0], y[1] };
    for (int i = 0; i < 48; i++) { x[0][i] = x[1][i] = (float)(a * sin(2 * M_PI * ph)); ph += hz / 48000; ph -= floor(ph); }
    M->process(st, in, out, 48);
}
static double gain(double hz)
{
    double s = 0, c = 0; int k = 0;
    ph = 0; for (int m = 0; m < 4000; m++) block(hz, 0.1);
    ph = 0;
    for (int m = 0; m < 1000; m++) { block(hz, 0.1); for (int i = 0; i < 48; i++, k++) { s += y[1][i] * sin(2 * M_PI * hz / 48000 * k); c += y[1][i] * cos(2 * M_PI * hz / 48000 * k); } }
    return 20 * log10(2 * hypot(s, c) / k / 0.1);
}
static void near_(const char *what, double hz, double want, double tol) { double g = gain(hz); CHECK(fabs(g - want) < tol, "%s at %.0f Hz: %.2f dB, not %.1f", what, hz, g, want); }

int main(void)
{
    M = om_module_find("om.peq"); if (!M) { puts("FAIL no om.peq"); return 1; }
    fresh();
    for (int m = 0; m < 100; m++) { block(110, 0.5); CHECK(!memcmp(x, y, sizeof x), "flat is not untouched"); if (fails) break; }
    static const int F[] = { F1, F2, F3, F4 };
    for (int b = 0; b < 4; b++) {               /* every band as bell */
        fresh(); M->set(st, SHAPE1, 0); M->set(st, SHAPE4, 0);
        M->set(st, F[b], 400); M->set(st, F[b] + 1, 12); M->set(st, F[b] + 2, 2);
        near_("bell", 400, 12, 0.1); near_("bell", 40, 0, 0.4); near_("bell", 6000, 0, 0.3);
        M->set(st, F[b] + 1, -18); near_("cut", 400, -18, 0.2);
        M->set(st, F[b] + 2, 10); near_("narrow", 400, -18, 0.3); near_("narrow", 300, 0, 1);
    }
    fresh(); M->set(st, F1, 200); M->set(st, G1, 9); near_("low shelf", 25, 9, 0.3); near_("low shelf", 200, 4.5, 0.3); near_("low shelf", 3000, 0, 0.1);
    fresh(); M->set(st, F4, 2000); M->set(st, G4, -9); near_("high shelf", 15000, -9, 0.3); near_("high shelf", 100, 0, 0.1);
    fresh(); M->set(st, LOCUT, 80); near_("low cut", 80, -3, 0.2); near_("low cut", 40, -12.3, 0.4); near_("low cut", 1000, 0, 0.1);
    fresh(); M->set(st, HICUT, 4000); near_("high cut", 4000, -3, 0.2); near_("high cut", 200, 0, 0.1); near_("high cut", 8000, -12.6, 1);
    fresh(); M->set(st, LEVEL, -6); near_("level", 500, -6, 0.05);
    fresh(); M->set(st, F2, 20); M->set(st, G2, 18); M->set(st, Q2, 10); near_("lowest", 20, 18, 0.5);
    fresh(); M->set(st, F3, 20000); M->set(st, G3, 18); near_("highest", 20000, 18, 0.5);
    /* back to flat: untouched again */
    M->set(st, G3, 0); M->set(st, LOCUT, 60); for (int m = 0; m < 300; m++) block(110, 0.5);
    M->set(st, LOCUT, 20); for (int m = 0; m < 1000; m++) block(110, 0.5); CHECK(!memcmp(x, y, sizeof x), "does not come to rest");
    /* jump every knob from end to end while a 60 Hz note plays: listen above 3 kHz for clicks, against the loudest note */
    static const struct { int p; float a, b; } T[] = { { LOCUT, 20, 200 }, { SHAPE1, 0, 1 }, { F1, 40, 300 }, { G1, -18, 18 }, { Q1, 0.3f, 10 }, { G2, 0, 12 }, { F3, 60, 2000 }, { SHAPE4, 0, 1 }, { G4, -18, 18 }, { HICUT, 1000, 20000 }, { LEVEL, -24, 0 } };
    double worst = 0;
    for (unsigned t = 0; t < sizeof T / sizeof T[0]; t++) {
        double z[3] = { 0 }, zi[3] = { 0 }, pk = 0, top = 0;
        fresh(); M->set(st, G1, 12); M->set(st, F1, 60); M->set(st, G4, 12); M->set(st, F4, 100); M->set(st, G3, 9);
        for (int m = 0; m < 2000; m++) {
            if (m >= 500 && m % 100 == 0) M->set(st, (uint32_t)T[t].p, m / 100 & 1 ? T[t].b : T[t].a);
            block(60, 0.3);
            for (int i = 0; i < 48; i++) { double v = y[0][i]; if (fabs(v) > top) top = fabs(v); for (int k = 0; k < 3; k++) { double d = v - zi[k]; z[k] = 0.67 * (z[k] + d); zi[k] = v; v = z[k]; } if (m > 400 && fabs(v) > pk) pk = fabs(v); }
        }
        double db = 20 * log10(pk / top + 1e-9); if (db > worst || !t) worst = db;
        if (db > -50) { printf("  turning %s: %.0f dB\n", M->params[T[t].p].name, db); }
        CHECK(db < -50, "clicks");
    }
    /* nonsense settings never blow up */
    fresh(); srand(1);
    for (int m = 0; m < 200000; m++) {
        if (m % 3 == 0) { uint32_t i = (uint32_t)rand() % M->n_params; const om_param_t *p = &M->params[i]; M->set(st, i, p->min + (p->max - p->min) * (float)(rand() % 1001) / 1000); }
        block(20 + rand() % 5000, 0.3);
        for (int i = 0; i < 48; i++) if (!(fabsf(y[0][i]) < 1000)) { CHECK(0, "blew up"); m = 200000; break; }
    }
    printf("param eq %s, loudest click %.0f dB\n", fails ? "FAILED" : "ok", worst);
    return fails != 0;
}
