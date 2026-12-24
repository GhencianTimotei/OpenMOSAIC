/* The two bass modules, played with simulated bass notes. */
#include "om_engine.h"
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define SR 48000
void test_audio_tick(void) {}
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL "); printf(__VA_ARGS__); puts(""); } } while (0)
static float I[SR * 4], O[SR * 4];
static void play(int len) { for (int i = 0; i < len; i += 48) { float r[48]; memcpy(O + i, I + i, sizeof r); memcpy(r, I + i, sizeof r); om_engine_process(O + i, r, 48); } }
static double level(const float *x, int from, int len, double f)
{
    double c = 0, s = 0; for (int i = 0; i < len; i++) { double w = 0.5 - 0.5 * cos(2 * M_PI * i / len), p = 2 * M_PI * f * i / SR; c += w * x[from + i] * cos(p); s += w * x[from + i] * sin(p); }
    return 20 * log10(4 * sqrt(c * c + s * s) / len + 1e-9);
}
/* plucked string: harmonics that die faster the higher they are; `weak` = pickup hardly hears the fundamental */
static void note(int at, int len, double f, float vol, int weak)
{
    for (int i = 0; i < len; i++) { double t = (double)i / SR, y = 0;
        for (int h = 1; h <= 20 && h * f < 6000; h++) { double a = (h == 1 && weak ? 0.35 : 1.0) / pow(h, 1.1); y += a * exp(-t * (1.0 + 0.5 * h)) * sin(2 * M_PI * h * f * (1 + 0.0001 * h * h) * t + 0.7 * h * h); }
        I[at + i] += vol * (float)(y * (1 - exp(-t * 700)) * (i > len - 480 ? (len - i) / 480.0 : 1)); }
}
static void only(const char *id) { while (om_engine_count()) om_engine_remove(0); om_engine_insert(om_module_find(id), -1); }
static void set(const char *name, float v)
{
    const om_node_t *n = om_engine_node(0);
    for (uint32_t i = 0; i < n->mod->n_params; i++) if (!strcmp(n->mod->params[i].name, name)) { om_engine_set(0, i, v); return; }
    CHECK(0, "no parameter %s", name);
}
static double gain_at(double f) { for (int i = 0; i < SR; i++) I[i] = 0.002f * (float)sin(2 * M_PI * f * i / SR); play(SR); return level(O, SR / 2, SR / 2, f) - level(I, SR / 2, SR / 2, f); }
static double rmsof(const float *x, int a, int n) { double s = 0; for (int i = 0; i < n; i++) s += x[a + i] * x[a + i]; return sqrt(s / n); }
int main(void)
{
    om_engine_init(SR);
    /* ---- preamp against the figures in the manual ---- */
    only("om.basspre"); set("Gain", 0); set("Volume", 0);
    printf("flat:"); for (double f = 40; f < 11000; f *= 2) { double g = gain_at(f); printf(" %.1f", g); CHECK(fabs(g) < 0.5, "not flat at %.0f", f); } puts("");
    struct { const char *p; double f, want; } E[] = { { "Bass", 40, 18 }, { "Treble", 4000, 18 }, { "Mid", 500, 17 } };
    for (int i = 0; i < 3; i++) for (int s = -1; s <= 1; s += 2) {
        set(E[i].p, (float)(s * E[i].want)); double g = gain_at(E[i].f); printf("%s %+.0f: %+.1f dB at %.0f Hz (60:%+.1f 500:%+.1f 2k:%+.1f 8k:%+.1f)\n", E[i].p, s * E[i].want, g, E[i].f, gain_at(60), gain_at(500), gain_at(2000), gain_at(8000));
        CHECK(fabs(g - s * E[i].want) < 2.0, "%s", E[i].p); set(E[i].p, 0); }
    /* drive: louder and dirtier, but no big jump in level */
    set("Gain", 6);
    memset(I, 0, sizeof I); note(0, SR, 55, 0.15f, 0); play(SR); double clean = rmsof(O, 4800, 24000);
    set("Drive on", 1);
    for (int d = 0; d <= 10; d += 5) {
        set("Drive", (float)d); memset(I, 0, sizeof I); note(0, SR, 55, 0.15f, 0); play(SR); double r = 20 * log10(rmsof(O, 4800, 24000) / clean);
        double lo = gain_at(40) - gain_at(500), hi = gain_at(5000) - gain_at(500);
        printf("drive %2d: level %+.1f dB, 40 Hz %+.1f, 5 kHz %+.1f against 500 Hz\n", d, r, lo, hi); CHECK(r > -6 && r < 14, "drive level");
    }
    /* ---- synth ---- */
    static const double F[] = { 30.87, 41.2, 55, 73.4, 98, 146.8, 196, 261.6 };
    only("om.basssynth"); set("Start freq", 12000); set("Stop freq", 12000); set("Resonance", 0);
    for (int w = 0; w < 2; w++) {
    double lo_[4] = { 99, 99, 99, 99 }, hi_[4] = { -99, -99, -99, -99 };
    for (int k = 0; k < 8; k++) {
        double f = F[k]; double r[4]; const char *V[4] = { "Bass", "Sub octave", "Octave", "Square" };
        for (int v = 0; v < 4; v++) {
            for (int j = 0; j < 4; j++) set(V[j], j == v ? 100 : 0);
            memset(I, 0, sizeof I); play(SR / 2); note(0, SR, f, 0.12f, w); play(SR);
            r[v] = 20 * log10(rmsof(O, 9600, 24000));
            if (v == 1) { double a = level(O, 9600, 24000, f / 2), b = level(O, 9600, 24000, f), c = level(O, 9600, 24000, f / 3), d = level(O, 9600, 24000, f / 4); if (!(a > b - (w ? 6 : 0) && a > c + 10 && a > d + 10)) CHECK(0, "sub of %.0f Hz (weak %d): f/2 %.1f f %.1f f/3 %.1f f/4 %.1f", f, w, a, b, c, d); }
            if (v == 2) { double b = level(O, 9600, 24000, f), a = -200; for (int h = 2; h <= 6; h++) { double q = level(O, 9600, 24000, h * f); if (q > a) a = q; } if (!(a > b + 10)) CHECK(0, "octave of %.0f Hz (weak %d): %.1f, played pitch %.1f", f, w, a, b); }
        }
        for (int v = 1; v < 4; v++) { if (r[v] < lo_[v]) lo_[v] = r[v]; if (r[v] > hi_[v]) hi_[v] = r[v]; }
        printf("%5.0f Hz weak %d: bass %.1f sub %.1f octave %.1f square %.1f dB\n", f, w, r[0], r[1], r[2], r[3]);
    }
    for (int v = 1; v < 4; v += 2) CHECK(hi_[v] - lo_[v] < 6, "voice %d uneven along the neck: %.1f to %.1f dB", v, lo_[v], hi_[v]);
    }
    /* clean at real playing level: a hard note (0.31 peak, measured on the pedal) must be the soft note, only louder */
    { static float ref[SR]; static const char *M[5] = { "Bass", "Sub octave", "Octave", "Square", "other three" };
      for (int v = 0; v < 5; v++) for (int k = 1; k < 8; k += 3) {
        const char *V[4] = { "Bass", "Sub octave", "Octave", "Square" }; double e = 0, t = 0; float pk = 0;
        for (int j = 0; j < 4; j++) set(V[j], (v == 4 && j != 1) || j == v ? 100 : 0);     /* the sub may be upside down from one time to the next */
        memset(I, 0, sizeof I); note(0, SR, F[k], 0.1f, 0); play(SR);      /* both start after the same note */
        for (int loud = 0; loud < 2; loud++) {
            memset(I, 0, sizeof I); play(2 * SR); note(0, SR, F[k], 1.0f, 0); pk = 0; for (int i = 0; i < SR; i++) if (fabsf(I[i]) > pk) pk = fabsf(I[i]);
            for (int i = 0; i < SR; i++) I[i] *= (loud ? 0.31f : 0.031f) / pk;
            play(SR); if (!loud) memcpy(ref, O, sizeof ref);
        }
        /* the sub may start one period earlier or later: compare with both */
        double best = 1e30; int T = (int)(SR / F[k] + 0.5);
        for (int lag = -T - 2; lag <= T + 2; lag++) { if (abs(lag) > 2 && abs(abs(lag) - T) > 2) continue;
            for (int sg = -10; sg <= 10; sg += 20) { e = t = 0; for (int i = 4800; i < 24000; i++) { double d = O[i] - sg * ref[i + lag]; e += d * d; t += O[i] * O[i]; } if (e / t < best) best = e / t; } }
        e = best; t = 1;
        double db = 10 * log10(e / t + 1e-12); printf("%-10s %3.0f Hz: distortion %.0f dB\n", M[v], F[k], db); CHECK(db < -30, "%s distorts", M[v]); } }
    /* feel: every voice must start with the string and fade with it. Loudness in 10 ms steps, summed up. */
    { const char *V[4] = { "Bass", "Sub octave", "Octave", "Square" }; double t0[8] = { 0 }, dry[8] = { 0 };
      for (int v = 0; v < 4; v++) for (int k = 1; k < 8; k += 2) {
        for (int j = 0; j < 4; j++) set(V[j], j == v ? 100 : 0);
        memset(I, 0, sizeof I); note(0, SR, F[0], 0.2f, 0); play(SR); memset(I, 0, sizeof I); play(SR);
        note(480, SR, F[k], 0.2f, 0); play(SR);
        double top = 0; int per = (int)(SR / F[k]); static double e[SR]; double sum = 0;
        int win = v == 1 ? 2 * per : per;       /* whole cycles, looking back */
        for (int i = 0; i < SR; i++) { sum += O[i] * O[i]; if (i >= win) sum -= O[i - win] * O[i - win]; e[i] = sum / win; if (i < SR / 2 && e[i] > top) top = e[i]; }
        int half = 0; while (e[half] < 0.25 * top) half++;
        double ms = (half - 480) / 48.0, fade = 10 * log10(e[SR * 9 / 10] / e[SR / 5]);
        if (!v) { t0[k] = ms; dry[k] = fade; }
        printf("%-10s %3.0f Hz: half loudness after %3.0f ms (dry %3.0f), fades %5.1f dB (dry %5.1f)\n", V[v], F[k], ms, t0[k], fade, dry[k]);
        CHECK(ms - t0[k] < fmax(0.75 * 1000 / F[k] + 3, 10), "%s late", V[v]); CHECK(fabs(fade - dry[k]) < (v == 2 ? 6 : 4),   /* even overtones die sooner on the string too */
            "%s does not fade with the string", V[v]); } }
    /* no thump at the start, also on a note repeated while the old one rings: peak of the first 80 ms against the next 80 */
    { const char *V[4] = { "Bass", "Sub octave", "Octave", "Square" }; double dry[8] = { 0 };
      for (int v = 0; v < 4; v++) for (int k = 1; k < 8; k++) {
        for (int j = 0; j < 4; j++) set(V[j], j == v ? 100 : 0);
        memset(I, 0, sizeof I); play(SR); for (int i = 0; i < 4; i++) note(i * SR / 4, SR / 4, F[k], 0.3f, 0); play(SR);
        double worst = -99; for (int n = 0; n < 4; n++) { double a = 0, b = 1e-9; for (int i = 0; i < 3840; i++) { double x = fabsf(O[n * SR / 4 + i]), y = fabsf(O[n * SR / 4 + 3840 + i]); if (x > a) a = x; if (y > b) b = y; }
            if (20 * log10(a / b) > worst) worst = 20 * log10(a / b); }
        if (!v) dry[k] = worst;
        if (getenv("SHOW") && v) { printf("%s %.0f, peaks per 10 ms:", V[v], F[k]); for (int n = 0; n < 4; n++) { printf(" |"); for (int b = 0; b < 12; b++) { double p = 0; for (int i = 0; i < 480; i++) { double x = fabsf(O[n * SR / 4 + b * 480 + i]); if (x > p) p = x; } printf(" %.0f", 1000 * p); } } puts(""); }
        printf("%-10s %3.0f Hz: start %+.1f dB (dry %+.1f)\n", V[v], F[k], worst, dry[k]); CHECK(worst < dry[k] + (v == 2 ? 5.5 : 2),  /* even overtones die sooner, and a new pitch takes two periods to learn */
            "%s thumps", V[v]); } }
    /* no glitch: a melody must not make anything sharper in a voice than there is while its notes just ring */
    { const char *V[4] = { "Bass", "Sub octave", "Octave", "Square" }; static const int T[8] = { 1, 4, 4, 2, 6, 3, 1, 5 };
      for (int v = 0; v < 4; v++) {
        for (int j = 0; j < 4; j++) set(V[j], j == v ? 100 : 0);
        memset(I, 0, sizeof I); play(SR); for (int i = 0; i < 4; i++) note(i * SR / 4, SR / 4, F[T[i]], 0.3f, 0); play(SR);
        for (int i = 0; i < SR; i++) I[i] = 0;
        for (int i = 0; i < 4; i++) note(i * SR / 4, SR / 4, F[T[4 + i]], 0.3f, 0);
        srand(1); for (int i = 0; i < SR; i++) { double t = (i % (SR / 4)) / 48.0; if (t < 40) I[i] = I[i] * (float)(1 + 0.5 * exp(-t / 15) * sin(t * 0.9)) + 0.12f * (float)exp(-t / 6) * ((float)rand() / RAND_MAX - 0.5f); }
        { static int cnt; if (getenv("WAV")) { char nm[200]; snprintf(nm, sizeof nm, "%s/in.f32", getenv("WAV")); if (!cnt++) { FILE *q = fopen(nm, "wb"); fwrite(I, 4, SR, q); fclose(q); } } }
        play(SR);
        double top = 0, on = 0, ring = 0, h[4] = { 0 }, k = 1 - exp(-2 * M_PI * 1000 / SR);
        for (int i = 0; i < SR; i++) { double x = O[i]; if (fabs(x) > top) top = fabs(x);
            for (int p = 0; p < 4; p++) { h[p] += k * (x - h[p]); x -= h[p]; }
            int at = i % (SR / 4); if (i > 4800 && at < 3840 && fabs(x) > on) on = fabs(x); if (at > 4800 && at < SR / 4 - 480 && fabs(x) > ring) ring = fabs(x); }
        if (getenv("WAV")) { char nm[200]; snprintf(nm, sizeof nm, "%s/v%d.f32", getenv("WAV"), v); FILE *q = fopen(nm, "wb"); fwrite(O, 4, SR, q); fclose(q); }
        double a = 20 * log10(on / top), b = 20 * log10(ring / top);
        printf("%-10s above 1 kHz: note starts %.0f dB, ringing %.0f dB\n", V[v], a, b); if (v == 1) CHECK(a < -50, "sub clicks"); } }
    /* soft notes over pickup hum: the sub must stay the same sub */
    { static float ref[SR]; set("Bass", 0); set("Sub octave", 100); set("Octave", 0); set("Square", 0);
      for (int k = 1; k < 7; k++) { for (int hum = 0; hum < 2; hum++) {
            memset(I, 0, sizeof I); note(4800, SR - 4800, F[k], 0.01f, 0);
            for (int i = 0; hum && i < SR; i++) { double t = 2 * M_PI * 50 * i / SR; I[i] += 0.0002f * (float)(sin(t) + 0.5 * sin(2 * t + 1) + 0.6 * sin(3 * t + 2) + 0.3 * sin(5 * t)); }
            static float in[SR]; memcpy(in, I, sizeof in); memset(I, 0, sizeof I); play(SR); memcpy(I, in, sizeof in); play(SR); if (!hum) memcpy(ref, O, sizeof ref); }
        double a = 0, b = 0, t = 1e-12; for (int i = 9600; i < 24000; i++) { a += (O[i] - ref[i]) * (O[i] - ref[i]); b += (O[i] + ref[i]) * (O[i] + ref[i]); t += ref[i] * ref[i]; }
        double db = 10 * log10(fmin(a, b) / t); printf("soft %3.0f Hz with hum: sub off by %.0f dB\n", F[k], db); CHECK(db < -18, "soft notes break up"); } }
    /* Poly: every note of a chord gets its own sub and octave; Mono is not expected to */
    { static const struct { const char *n; double f[3]; } C[] = { { "low E", { 41.2 } }, { "A", { 110 } }, { "E+B", { 41.2, 61.7 } }, { "A+E", { 55, 82.4 } }, { "E+E", { 41.2, 82.4 } }, { "G+B", { 49, 123.5 } }, { "A C# E", { 110, 138.6, 164.8 } } };
      for (int p = 0; p < 2; p++) { set("Poly", (float)p); for (int c = 0; c < 7; c++) { double lo[2] = { 99, 99 }, tot[2];
        for (int v = 0; v < 2; v++) { set("Bass", 0); set("Square", 0); set("Sub octave", v ? 0 : 100); set("Octave", v ? 100 : 0);
            memset(I, 0, sizeof I); play(SR / 2); for (int j = 0; j < 3 && C[c].f[j] > 0; j++) note(0, 2 * SR, C[c].f[j], 0.1f, 0); play(2 * SR);
            tot[v] = 20 * log10(rmsof(O, 14400, 48000));
            for (int j = 0; j < 3 && C[c].f[j] > 0; j++) { double q = level(O, 14400, 48000, C[c].f[j] * (v ? 2 : 0.5)); if (q < lo[v]) lo[v] = q; } }
        printf("%s %-7s sub %.0f dB, weakest note %.0f | octave %.0f, weakest %.0f\n", p ? "poly" : "mono", C[c].n, tot[0], lo[0], tot[1], lo[1]);
        if (p) { CHECK(lo[0] > tot[0] - 9, "a note has no sub"); CHECK(lo[1] > tot[1] - 12, "a note has no octave"); } } }
      /* switching while a note rings must not click */
      set("Sub octave", 100); set("Octave", 0); set("Poly", 0); memset(I, 0, sizeof I); note(0, 2 * SR, 55, 0.3f, 0); play(SR); set("Poly", 1); memmove(I, I + SR, SR * sizeof(float)); play(SR);
      float jump = 0, top = 0; for (int i = 1; i < 4800; i++) { float d = fabsf(O[i] - O[i - 1]), q = fabsf(O[i]); if (d > jump) jump = d; if (q > top) top = q; }
      printf("switching to Poly: biggest step %.4f of %.3f\n", jump, top); CHECK(jump < 0.03f * top, "switch clicks"); set("Poly", 0); }
    /* the sub should be a smooth low note: the octave below on top, little of the fifth above it, no roughness */
    set("Bass", 0); set("Octave", 0); set("Square", 0); set("Sub octave", 100);
    for (int k = 0; k < 8; k++) {
        double f = F[k]; memset(I, 0, sizeof I); play(SR / 2); note(0, SR, f, 0.12f, 0); play(SR);
        double a = level(O, 9600, 24000, f / 2), b = level(O, 9600, 24000, f * 1.5) - a, c = level(O, 9600, 24000, f * 2.5) - a;
        /* roughness: jumps of the loudness from one period to the next */
        double was = 0, rough = 0, d[400], m = 0; int per = (int)(2 * SR / f), cnt = 0;
        for (int i = 9600; i + per < 33600; i += per) { double r = 20 * log10(rmsof(O, i, per) + 1e-9); if (cnt) { d[cnt - 1] = r - was; m += r - was; } cnt++; was = r; }
        m /= cnt - 1; for (int i = 0; i < cnt - 1; i++) rough += fabs(d[i] - m) / (cnt - 1);      /* the steady decay is fine */
        printf("sub of %3.0f Hz: 3rd harmonic %+.1f, 5th %+.1f dB, wobble %.2f dB\n", f, b, c, rough);
        CHECK(b < -18 && c < -30 && rough < 0.3, "sub not smooth");
    }
    /* octave: like the original no sine, but a bright voice with hardly any of the played pitch */
    set("Sub octave", 0); set("Octave", 100);
    for (int k = 0; k < 8; k++) { double f = F[k]; memset(I, 0, sizeof I); play(SR / 2); note(0, SR, f, 0.12f, 0); play(SR);
        printf("octave of %3.0f Hz:", f); for (int h = 1; h <= 8; h++) printf(" %.0f", level(O, 9600, 24000, h * f)); puts(" dB at 1x..8x"); }
    /* tied notes: the sub is on the new note within 100 ms, up and down */
    set("Bass", 0); set("Octave", 0); set("Square", 0); set("Sub octave", 100);
    for (int k = 0; k < 7; k++) for (int dir = 0; dir < 2; dir++) {
        double f1 = dir ? F[k + 1] : F[k], f2 = dir ? F[k] : F[k + 1]; memset(I, 0, sizeof I); play(SR / 2);
        note(0, SR / 2, f1, 0.12f, 0); note(SR / 2, SR / 2, f2, 0.08f, 0); play(SR); int at = SR / 2 + 4800;
        double a = level(O, at, 9600, f2 / 2), b = level(O, at, 9600, f1 / 2); CHECK(a > b + 3 && a > level(O, at, 9600, f2), "tied %.0f to %.0f: %.1f / %.1f", f1, f2, a, b); }
    /* sweep: bright at the start, dark at the end, once per note, soft notes do not trigger */
    for (int j = 0; j < 1; j++) { set("Bass", 0); set("Sub octave", 0); set("Octave", 0); set("Square", 100); set("Start freq", 3000); set("Stop freq", 150); set("Rate", 300); }
    for (int t = 0; t < 2; t++) for (int k = 0; k < 8; k += 3) {
        int sweeps = 0, step = SR / 2; memset(I, 0, sizeof I); play(SR * 2);
        for (int q = 0; q < 6; q++) note(q * step, step, F[k], t ? 0.12f : (q & 1 ? 0.12f : 0.10f), t);
        play(6 * step);
        /* brightness = how fast the output moves compared with its size, in 40 ms or two periods */
        int win = (int)(4 * SR / F[k]) < 3110 ? 1920 : 3110;      /* low B: two whole periods */
        double lo = 1e9, hi = 0, br[400]; int nb = 0, up = 0;
        for (int i = 0; i + win < 6 * step; i += 1920) { double h = 0, r = 1e-9; for (int j = 1; j < win; j++) { double d = O[i + j] - O[i + j - 1]; h += d * d; r += O[i + j] * O[i + j]; } br[nb] = sqrt(h / r); if (br[nb] < lo) lo = br[nb]; if (br[nb] > hi) hi = br[nb]; nb++; }
        hi = 0; for (int i = nb / 6; i < nb; i++) if (br[i] > hi) hi = br[i];      /* the very first note has nothing before it */
        double mid = sqrt(lo * hi); for (int i = 0; i < nb; i++) { if (!up && br[i] > mid * 1.1) { up = 1; sweeps++; } else if (up && br[i] < mid * 0.9) up = 0; }
        if (getenv("SHOW")) { for (int i = 0; i < nb; i++) printf("%.0f ", 1000 * br[i]); puts(""); }
        printf("brightness %.3f to %.3f, ", hi, lo); CHECK(hi > 1.6 * lo, "no sweep");
        printf("%.0f Hz, 6 notes: %d sweeps\n", F[k], sweeps); CHECK(sweeps == 6 || sweeps == 5 /* first note: nothing darker before it */, "sweeps");
    }
    /* attack: fades in, every note */
    set("Start freq", 12000); set("Stop freq", 12000); set("Attack", 400); memset(I, 0, sizeof I); play(SR);
    note(0, SR, 55, 0.12f, 0); note(SR, SR, 55, 0.12f, 0); play(2 * SR);
    for (int q = 0; q < 2; q++) { double a = rmsof(O, q * SR + 1440, 1920), b = rmsof(O, q * SR + 21600, 1920); printf("attack note %d: %.3f then %.3f\n", q, a, b); CHECK(b > 6 * a, "attack"); }
    set("Attack", 0); set("Resonance", 100); set("Start freq", 60); set("Stop freq", 12000); set("Input", 24); set("Sub octave", 100); set("Octave", 100); set("Bass", 100);
    memset(I, 0, sizeof I); for (int q = 0; q < 8; q++) note(q * SR / 4, SR / 4, F[q], 0.5f, 0);
    play(2 * SR); float pk = 0; for (int i = 0; i < 2 * SR; i++) if (!(fabsf(O[i]) <= pk)) pk = fabsf(O[i]); printf("everything up: peak %.2f\n", pk); CHECK(pk < 2, "peak");
    printf(fails ? "bass: %d FAILED\n" : "bass ok\n", fails);
    return fails != 0;
}
