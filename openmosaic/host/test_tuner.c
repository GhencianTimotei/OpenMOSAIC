/* Tuner accuracy: plucked strings with overtones, a weak fundamental, noise. */
#include "om_tuner.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
void test_audio_tick(void) {}
static double ph[8];
static void feed(double hz, float amp, float noise, int ms, int kind)
{
    static float l[48];
    for (int b = 0; b < ms; b++) {
        for (int i = 0; i < 48; i++) {
            double v = 0;
            for (int h = 1; h <= 7; h++) {
                double a = kind == 0 ? h == 1 : kind == 1 ? 1.0 / h : h == 1 ? 0.25 : 1.0 / (h - 1);    /* 2: weak fundamental */
                double st = hz * h * sqrt(1 + 0.00005 * h * h);     /* strings are slightly stiff */
                ph[h] += 2 * M_PI * st / 48000; v += a * sin(ph[h]);
            }
            l[i] = amp * (float)v + noise * ((float)rand() / RAND_MAX * 2 - 1);
        }
        om_tuner_feed(l, l, 48);
    }
}
int main(void)
{
    int fails = 0; double worst = 0;
    for (int kind = 0; kind < 3; kind++) for (int note = 23; note <= 81; note++) for (int off = -40; off <= 40; off += 20) {
        double hz = 440 * pow(2, (note - 69 + off / 100.0) / 12); float c = 0;
        feed(hz, 0.05f, 0.0005f, 260, kind); float p = om_tuner_pitch(); int n = p > 0 ? om_tuner_note(p, &c) : -1;
        double e = p > 0 ? 1200 * log2(p / hz) : 9999; if (fabs(e) > worst && p > 0) worst = fabs(e);
        if (n != note || fabs(e) > 3) { if (fails++ < 12) printf("FAIL kind %d note %d%+d: %.2f Hz want %.2f (%.1f cents)\n", kind, note, off, p, hz, e); }
    }
    feed(110, 0, 0.0003f, 300, 0); if (om_tuner_pitch() != 0) { fails++; puts("FAIL silence"); }
    int heard = 0; for (int i = 0; i < 50; i++) { feed(110, 0, 0.05f, 50, 0); heard += om_tuner_pitch() != 0; } if (heard > 1) { fails++; printf("FAIL noise heard %d\n", heard); }
    printf("tuner %s, worst %.2f cents\n", fails ? "FAILED" : "ok", worst); return fails != 0;
}
