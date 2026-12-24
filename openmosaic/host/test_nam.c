/* The capture module against the network calculated in the plainest way. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "om_engine.h"
#include "om_nam.h"
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
void test_audio_tick(void) { static float l[48], r[48]; om_engine_process(l, r, 48); }
enum { T = 48 * 500, NL = OM_NAM_LAYERS, NW = OM_NAM_WEIGHTS };
static float in[T], out[T], w[NW], w2[NW]; static double ref[T];
static void play(int from, int to) { float r[48]; for (int i = from; i < to; i += 48) { memcpy(out + i, in + i, 192); memcpy(r, in + i, 192); om_engine_process(out + i, r, 48); } }
static float rnd(void) { return (float)rand() / (float)RAND_MAX - 0.5f; }
static void make(float *v, float a) { for (int i = 0; i < NW; i++) v[i] = a * rnd(); v[NW - 1] = 1; }
static int send(const float *v, int place, const char *name)
{
    om_nam_begin();
    for (unsigned k = 0; k < OM_NAM_PIECES; k++) { float p[OM_NAM_CHUNK] = { 0 }; for (unsigned i = 0; i < OM_NAM_CHUNK && k * OM_NAM_CHUNK + i < NW; i++) p[i] = v[k * OM_NAM_CHUNK + i]; if (om_nam_chunk(k, p)) return -9; }
    int r = om_nam_commit(place, name); if (!r) { if (!om_nam_begin()) return -8; while ((r = om_nam_work(1)) == 1) ; } return r;
}
/* steps[] and order as in the reference implementation: conv [to][from][tap], bias, input, 1x1, bias */
static void exact(const float *v, float gain)
{
    static double x[T][3], y[T][3], sk[T][3]; const float *p = v + 3;
    memset(sk, 0, sizeof sk); for (int n = 0; n < T; n++) for (int c = 0; c < 3; c++) x[n][c] = (double)in[n] * v[c];
    double r[3] = { 0 }, rs[3] = { 0 };                 /* the same for endless silence before */
    for (int i = 0; i < NL; i++) {
        int k = om_nam_taps(i), d = om_nam_step(i); const float *b = p + 9 * k; double q[3];
        for (int n = -1; n < T; n++) {
            double z[3];
            for (int c = 0; c < 3; c++) { z[c] = b[c] + (double)b[3 + c] * (n < 0 ? 0 : in[n]); for (int e = 0; e < 3; e++) for (int t = 0; t < k; t++) { int m = n - (k - 1 - t) * d; z[c] += (double)p[(3 * c + e) * k + t] * (m < 0 ? r[e] : x[m][e]); } if (z[c] < 0) z[c] *= 0.01; }
            for (int c = 0; c < 3; c++) { double o = b[15 + c] + (double)b[6 + 3 * c] * z[0] + (double)b[7 + 3 * c] * z[1] + (double)b[8 + 3 * c] * z[2]; if (n < 0) { rs[c] += z[c]; q[c] = r[c] + o; } else { sk[n][c] += z[c]; y[n][c] = x[n][c] + o; } }
        }
        memcpy(x, y, sizeof x); memcpy(r, q, sizeof r); p += 9 * k + 18;
    }
    double lx = 0, ly = 0;
    for (int n = -1; n < T; n++) {
        double a = p[48]; for (int t = 0; t < 16; t++) for (int c = 0; c < 3; c++) a += (double)p[16 * c + t] * (n - 15 + t < 0 ? rs[c] : sk[n - 15 + t][c]);
        a *= p[49]; if (n < 0) { lx = a; continue; }
        ly = a - lx + 0.999 * ly; lx = a; ref[n] = ly * gain;
    }
}
static double err(int from, int to) { double e = 0, p = 0; for (int i = from; i < to; i++) { e += (ref[i] - out[i]) * (ref[i] - out[i]); p += ref[i] * ref[i]; } return 10 * log10(e / p + 1e-30); }
int main(void)
{
    char t[40]; om_nam_mount(); om_engine_init(48000);
    const om_module_t *m = om_module_find("om.nam"); CHECK(m, "module"); om_engine_load(0, 0);
    int all = 3 + 48 + 2, reach = 16; for (int i = 0; i < NL; i++) { all += 9 * om_nam_taps(i) + 18; reach += (om_nam_taps(i) - 1) * om_nam_step(i); }
    CHECK(all == NW && reach == 6347, "shape %d %d", all, reach);
    /* networks of different loudness; right from the first sample */
    for (int k = 0; k < 6; k++) {
        make(w, (float[]){ 0.05f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f }[k]); int e = send(w, 0, "Amp"); CHECK(!e, "send %d", e); if (e) continue;
        const om_nam_t *c = om_nam_get(0); float q = 0;
        for (int i = 0; i < T; i++) { q += 0.1f * (rnd() - q); in[i] = (i < T / 2 ? 0.5f : 0.05f) * (sinf(6.2831853f * 82 * (float)i / 48000) + q); }
        om_engine_load(0, 0); om_engine_insert(m, 0); play(0, T); exact(w, c->gain);
        double a = err(480, T / 2), b = err(T / 2 + 48 * 140, T);
        printf("  weights %d: error %.0f dB loud, %.0f dB soft, volume x %g\n", k, a, b, c->gain); CHECK(a < -60 && b < (k ? -52 : -40), "network %d: %f %f", k, a, b);
    }
    om_engine_text(0, 0, t, sizeof t); CHECK(!strcmp(t, "Amp"), "%s", t);
    /* far too loud: limited, not wrapped around */
    make(w, 0.4f); send(w, 0, "Amp"); om_engine_set(0, 1, 24); for (int i = 0; i < T; i++) in[i] = sinf(6.2831853f * 60 * (float)i / 48000) > 0 ? 1 : -1; play(0, T); float top = 0; for (int i = T / 2; i < T; i++) top = fmaxf(top, fabsf(out[i])); CHECK(top < 40, "top %f", top); om_engine_set(0, 1, 0);
    /* switching while playing: silence stays silent, no jumps */
    make(w2, 0.3f); CHECK(!send(w2, 7, "Other"), "second"); memset(in, 0, sizeof in); play(0, T); float z = 0;
    for (int k = 0; k < 60; k++) { om_engine_set(0, 0, (float)(1 + rand() % 8)); int n = 48 * (1 + rand() % 60); play(0, n); for (int i = 0; i < n; i++) z = fmaxf(z, fabsf(out[i])); } CHECK(z < 1e-3f, "silence while switching %g", z);
    for (int i = 0; i < T; i++) in[i] = 0.2f * sinf(6.2831853f * 100 * (float)i / 48000);
    om_engine_set(0, 0, 8); play(0, T); play(0, T); exact(w2, om_nam_get(7)->gain); CHECK(err(T / 2, T) < -50, "after switching %f", err(T / 2, T));
    om_engine_set(0, 0, 3); play(0, T); double e = 0; for (int i = T / 2; i < T; i++) e = fmax(e, fabs(out[i] - in[i])); CHECK(e < 1e-6, "empty place %g", e); om_engine_text(0, 0, t, sizeof t); CHECK(!strcmp(t, "Empty 3"), "%s", t);
    om_engine_set(0, 0, 8); om_engine_set(0, 2, 0); play(0, T); e = 0; for (int i = T / 2; i < T; i++) e = fmax(e, fabs(out[i] - in[i])); CHECK(e < 1e-4, "dry %g", e);
    /* refused */
    float bad[OM_NAM_CHUNK] = { NAN }; om_nam_begin(); CHECK(om_nam_chunk(0, bad) && om_nam_commit(1, "x") == -2, "broken weights"); memset(w, 0, sizeof w); CHECK(send(w, 1, "x") == -2, "silent"); CHECK(send(w2, 8, "x") == -1, "place");
    om_nam_t was = *om_nam_get(7); om_nam_mount(); CHECK(om_nam_get(7) && !memcmp(&was, om_nam_get(7), sizeof was), "after a restart"); CHECK(!om_nam_erase(7) && !om_nam_name(7) && om_nam_erase(7), "erase");
    extern int om_fake_broken; om_fake_broken = 1; CHECK(send(w2, 3, "z") == -1 && !om_nam_name(3), "broken flash"); om_fake_broken = 0;
    printf("nam %s\n", fails ? "FAILED" : "ok"); return fails != 0;
}
