/* Band compressor: how much, which band only, timing, distortion, clicks. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "om_engine.h"
void test_audio_tick(void) {}
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
enum { F1, Q1, T1, R1, F2, Q2, T2, R2, F3, Q3, T3, R3, ATT, REL, LISTEN, LEVEL };
static const om_module_t *M; static void *st;
static const om_host_t H = { 48000, 48, om_port_alloc, om_port_free, 0 };
static void set(int i, double v) { M->set(st, (uint32_t)i, (float)v); }
static void fresh(void) { free(st); st = calloc(1, M->state_size); M->open(st, &H); for (uint32_t i = 0; i < M->n_params; i++) M->set(st, i, M->params[i].def); }
static float x[2][48], y[2][48]; static long T;
/* up to two tones */
static double A[2], W[2];
static void block(void)
{
    const float *in[2] = { x[0], x[1] }; float *out[2] = { y[0], y[1] };
    for (int i = 0; i < 48; i++, T++) x[0][i] = x[1][i] = (float)(A[0] * sin(2 * M_PI * W[0] * T / 48000) + A[1] * sin(2 * M_PI * W[1] * T / 48000));
    M->process(st, in, out, 48);
}
static void tones(double h0, double d0, double h1, double d1) { W[0] = h0; W[1] = h1; A[0] = pow(10, d0 / 20); A[1] = h1 ? pow(10, d1 / 20) : 0; T = 0; }
/* change of each tone in dB, and everything else in the output (dB below tone 0); 1 s after 3 s */
static double rest;
static double measure(int which)
{
    double s[2] = { 0 }, c[2] = { 0 }, all = 0; int k = 0;
    static double v[48000];
    for (int m = 0; m < 3000; m++) block();
    for (int m = 0; m < 1000; m++) { long t0 = T; block(); for (int i = 0; i < 48; i++, k++) { v[k] = y[0][i]; for (int j = 0; j < 2; j++) { s[j] += v[k] * sin(2 * M_PI * W[j] * (t0 + i) / 48000); c[j] += v[k] * cos(2 * M_PI * W[j] * (t0 + i) / 48000); } } }
    for (int i = 0; i < k; i++) { double d = v[i]; long t = T - k + i; for (int j = 0; j < (A[1] > 0 ? 2 : 1); j++) d -= 2 * (s[j] * sin(2 * M_PI * W[j] * t / 48000) + c[j] * cos(2 * M_PI * W[j] * t / 48000)) / k; all += d * d; }
    rest = 10 * log10(all / k / 2 / (A[0] * A[0] / 4) + 1e-20);
    return 20 * log10(2 * hypot(s[which], c[which]) / k / A[which] + 1e-12);
}

int main(void)
{
    double g;
    M = om_module_find("om.bandcomp"); if (!M) { puts("FAIL no om.bandcomp"); return 1; }
    /* everything off or quiet: untouched */
    fresh(); set(R1, 1); tones(100, -3, 0, 0); for (int m = 0; m < 200; m++) { block(); if (memcmp(x, y, sizeof x)) { CHECK(0, "off is not untouched"); break; } }
    fresh(); tones(100, -40, 0, 0); for (int m = 0; m < 200; m++) block(); CHECK(!memcmp(x, y, sizeof x), "below the threshold is not untouched");
    /* how much: 20 dB over at 4:1 = 15 dB less, in each band, at several frequencies */
    static const double HZ[] = { 41, 100, 400, 2500, 9000 };
    for (int b = 0; b < 3; b++) for (int h = 0; h < 5; h++) {
        fresh(); set(R1, 1); set(F1 + 4 * b, HZ[h]); set(Q1 + 4 * b, 2); set(T1 + 4 * b, -30); set(R1 + 4 * b, 4);
        tones(HZ[h], -10, 0, 0); g = measure(0); CHECK(fabs(g + 15) < 0.2, "band %d at %.0f Hz: %.2f dB, not -15", b + 1, HZ[h], g);
    }
    fresh(); set(T1, -30); set(R1, 20); tones(100, -10, 0, 0); g = measure(0); CHECK(fabs(g + 19) < 0.2, "20:1 %.2f", g);
    /* only its own band: a loud low note comes down, the note above it stays, and the other way round */
    fresh(); set(F1, 60); set(Q1, 2); tones(60, -10, 1500, -20); g = measure(1); CHECK(fabs(g) < 0.3, "1500 Hz moved %.2f dB", g); g = measure(0); CHECK(g < -14, "60 Hz only %.2f dB", g);
    fresh(); set(F1, 60); set(Q1, 2); tones(1500, -5, 60, -40); g = measure(1); CHECK(fabs(g) < 0.5, "quiet 60 Hz moved %.2f dB by a loud 1500 Hz", g);
    /* Q: at half an octave away a wide band works much more than a narrow one */
    fresh(); set(Q1, 0.5); tones(200, -10, 0, 0); double wide = measure(0); set(Q1, 8); double narrow = measure(0);
    printf("band comp: an octave above, Q 0.5: %.1f dB, Q 8: %.1f dB\n", wide, narrow); CHECK(wide < -3.5 && narrow > -0.8, "Q");
    /* distortion on a low E, fastest settings */
    fresh(); set(F1, 41); set(ATT, 0.5); set(REL, 20); tones(41, -6, 0, 0); measure(0); printf("band comp: low E, fastest settings: distortion %.0f dB\n", rest); CHECK(rest < -60, "distorts");
    fresh(); set(ATT, 0.5); set(REL, 20); tones(55, -6, 0, 0); measure(0); CHECK(rest < -60, "distorts beside the centre: %.0f dB", rest);
    /* timing: time until 63 % of the reduction */
    static const double AT[] = { 5, 30, 100 };
    for (int i = 0; i < 3; i++) {
        fresh(); set(F1, 1000); set(Q1, 1); set(ATT, AT[i]); tones(1000, -60, 0, 0); for (int m = 0; m < 500; m++) block();
        A[0] = pow(10, -0.5); int ms = 0; for (; ms < 1000; ms++) { block(); double p = 0; for (int j = 0; j < 48; j++) if (fabsf(y[0][j]) > p) p = fabsf(y[0][j]); if (20 * log10(p / A[0]) < -15 * 0.632) break; }
        CHECK(ms > AT[i] * 0.7 - 1 && ms < AT[i] * 1.3 + 3, "attack %.0f ms took %d", AT[i], ms);
    }
    /* listen: only the band */
    fresh(); set(R1, 1); set(F1, 100); set(Q1, 4); set(LISTEN, 1); tones(100, -10, 2000, -10); g = measure(1); CHECK(g < -35, "listen lets 2 kHz through: %.1f", g); g = measure(0); CHECK(fabs(g) < 0.2, "listen changes the band: %.2f", g);
    set(LISTEN, 0); for (int m = 0; m < 1000; m++) block(); g = measure(1); CHECK(fabs(g) < 0.05, "listen off");
    /* jump every knob while a 60 Hz note plays: listen above 3 kHz, against the loudest note */
    static const struct { int p; double a, b; } K[] = { { F1, 40, 400 }, { Q1, 0.3, 10 }, { T1, -60, 0 }, { R1, 1, 20 }, { ATT, 1, 200 }, { REL, 20, 2000 }, { LISTEN, 0, 1 }, { LISTEN, 1, 2 }, { LEVEL, -24, 0 } };
    double worst = -200;
    for (unsigned t = 0; t < sizeof K / sizeof K[0]; t++) {
        double z[3] = { 0 }, zi[3] = { 0 }, pk = 0, top = 0;
        fresh(); set(F1, 60); set(R2, 4); set(F2, 90); tones(60, -6, 0, 0);
        for (int m = 0; m < 2000; m++) {
            if (m >= 500 && m % 100 == 0) set(K[t].p, m / 100 & 1 ? K[t].b : K[t].a);
            block();
            for (int i = 0; i < 48; i++) { double v = y[0][i]; if (fabs(v) > top) top = fabs(v); for (int k = 0; k < 3; k++) { double d = v - zi[k]; z[k] = 0.67 * (z[k] + d); zi[k] = v; v = z[k]; } if (m > 400 && fabs(v) > pk) pk = fabs(v); }
        }
        double db = 20 * log10(pk / top + 1e-9); if (db > worst) worst = db;
        CHECK(db < -50, "turning %s clicks: %.0f dB", M->params[K[t].p].name, db);
    }
    fresh(); srand(1);
    for (int m = 0; m < 200000; m++) {
        if (m % 3 == 0) { uint32_t i = (uint32_t)rand() % M->n_params; const om_param_t *p = &M->params[i]; M->set(st, i, p->min + (p->max - p->min) * (float)(rand() % 1001) / 1000); }
        if (m % 50 == 0) tones(20 + rand() % 8000, -(rand() % 40), 20 + rand() % 300, -(rand() % 40));
        block();
        for (int i = 0; i < 48; i++) if (!(fabsf(y[0][i]) < 100)) { CHECK(0, "blew up"); m = 200000; break; }
    }
    printf("band comp %s, loudest click %.0f dB\n", fails ? "FAILED" : "ok", worst);
    return fails != 0;
}
