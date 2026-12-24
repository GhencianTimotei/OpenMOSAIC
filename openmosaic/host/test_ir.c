/* The cabinet module against plain convolution, its loading and its switching. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "om_engine.h"
#include "om_ir.h"
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
void test_audio_tick(void) { static float l[48], r[48]; om_engine_process(l, r, 48); }
enum { L = 48 * 400 };
static float in[2][L], out[2][L];
static void play(int from, int to) { for (int i = from; i < to; i += 48) { memcpy(out[0] + i, in[0] + i, 192); memcpy(out[1] + i, in[1] + i, 192); om_engine_process(out[0] + i, out[1] + i, 48); } }
static float rnd(void) { return (float)rand() / (float)RAND_MAX - 0.5f; }
static double err(int c, int from, int to, const int16_t *s, unsigned n, float g)       /* dB below the signal */
{
    double e = 0, p = 0;
    for (int i = from; i < to; i++) { double y = 0; for (unsigned k = 0; k < n && (int)k <= i; k++) y += (double)s[k] * g * in[c][i - (int)k]; e += (y - out[c][i]) * (y - out[c][i]); p += y * y; }
    return 10 * log10(e / p + 1e-30);
}
int main(void)
{
    om_ir_mount(); om_engine_init(48000);
    const om_module_t *m = om_module_find("om.ir"); unsigned n; float g; char t[40];
    CHECK(m, "module"); om_engine_load(0, 0); om_engine_insert(m, 0);
    for (int i = 0; i < L; i++) { in[0][i] = in[1][i] = rnd(); if (i > 48 * 100 && i < 48 * 220) in[1][i] = rnd(); }    /* mono, stereo, mono */
    const int16_t *s = om_ir_data(0, &n, &g); play(0, L);
    for (int c = 0; c < 2; c++) { double a = err(c, 480, 4800, s, n, g), b = err(c, 48 * 95, 48 * 140, s, n, g), d = err(c, 48 * 215, 48 * 290, s, n, g); CHECK(a < -100 && b < -100 && d < -100, "convolution %d: %f %f %f", c, a, b, d); }
    /* a full-length one of the player's */
    static int16_t u[OM_IR_LEN]; for (int i = 0; i < OM_IR_LEN; i++) u[i] = (int16_t)(20000 * rnd() * exp(-i / 700.0));
    om_ir_begin(); CHECK(om_ir_commit(0, "x") == -2, "incomplete"); for (unsigned k = 0; k < 112; k++) om_ir_chunk(k, u + k * 18); CHECK(!om_ir_commit(3, "Mine"), "commit"); CHECK(om_ir_commit(8, "x") == -1, "place");
    om_engine_set(0, 0, 12); om_engine_text(0, 0, t, sizeof t); CHECK(!strcmp(t, "Mine"), "%s", t);
    play(0, L); s = om_ir_data(11, &n, &g); double e = err(0, 48 * 240, 48 * 300, s, n, g); CHECK(n == OM_IR_LEN && e < -90, "own %f", e);
    /* replaced while playing: heard soon, without a click */
    for (int i = 0; i < OM_IR_LEN; i++) u[i] = (int16_t)(i ? 0 : 20000); om_ir_begin(); for (unsigned k = 0; k < 112; k++) om_ir_chunk(k, u + k * 18); om_ir_commit(3, "Mine");
    play(0, L); e = 0; for (int i = 48 * 60; i < L; i++) e = fmax(e, fabs(out[0][i] - in[0][i])); CHECK(e < 1e-4, "single sample should change nothing: %g", e);
    /* switching through all, also faster than they load: no jumps on a low tone */
    for (int i = 0; i < L; i++) in[0][i] = in[1][i] = 0.3f * sinf(6.2831853f * 250 * (float)i / 48000);
    float jump = 0, top = 0, last = 0;
    for (int k = 0; k < 200; k++) { om_engine_set(0, 0, (float)(1 + rand() % 16)); int w = 4 * (1 + rand() % 10); play(0, 48 * w); for (int i = 1; i < 48 * w; i++) { jump = fmaxf(jump, fabsf(out[0][i] - out[0][i - 1])); top = fmaxf(top, fabsf(out[0][i])); } last = out[0][48 * w - 1]; }
    (void)last; CHECK(jump < 0.03f && top < 2, "jump %f top %f", jump, top);
    om_engine_set(0, 0, 16); play(0, L); e = 0; for (int i = 48 * 60; i < L; i++) e = fmax(e, fabs(out[0][i] - in[0][i])); CHECK(e < 1e-6, "empty place: as it came"); om_engine_text(0, 0, t, sizeof t); CHECK(!strcmp(t, "Empty 8"), "%s", t);
    /* mix 0 = dry; silence stays silence; all built in are about as loud */
    om_engine_set(0, 0, 1); om_engine_set(0, 1, 0); play(0, L); e = 0; for (int i = 48 * 80; i < L; i++) e = fmax(e, fabs(out[0][i] - in[0][i])); CHECK(e < 1e-4, "dry %g", e); om_engine_set(0, 1, 100);
    for (int k = 1; k <= 8; k++) { float z = 0, p = 0, q = 0; om_engine_set(0, 0, (float)k); for (int i = 0; i < L; i++) { z += 0.05f * (rnd() - z); in[0][i] = in[1][i] = z; } play(0, L); for (int i = L / 2; i < L; i++) { p += in[0][i] * in[0][i]; q += out[0][i] * out[0][i]; } float d = 10 * log10f(q / p); CHECK(fabsf(d) < 4, "%s %f dB", om_ir_name(k - 1), d); }
    memset(in, 0, sizeof in); play(0, L); play(0, L); for (int i = 0; i < L; i++) CHECK(fabsf(out[0][i]) < 1e-9f, "silence %g", out[0][i]);
    /* broken flash: refused, the place is empty then */
    extern int om_fake_broken; om_fake_broken = 1; CHECK(om_ir_commit(3, "z") == -1 && !om_ir_name(11), "broken"); om_fake_broken = 0; om_ir_mount();
    printf("ir %s\n", fails ? "FAILED" : "ok"); return fails != 0;
}
