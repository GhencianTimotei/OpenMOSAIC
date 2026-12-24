/*
 * Pitch by normalised autocorrelation (McLeod): 48 kHz is filtered and thinned
 * out to 6 kHz; the first strong peak gives the period. The same peak several
 * periods later gives the fine reading, since the error shrinks with distance.
 */
#include <math.h>
#include <string.h>
#include "om_tuner.h"

#define SR    6000.0f
#define RING  1024
#define WIN   480           /* 80 ms compared with itself      */
#define FIRST 220           /* longest period: 27 Hz           */
#define LAST  520           /* later repeats, for the fine step */

volatile uint8_t om_tuner_on;
static float s_ring[RING], s_x[WIN + LAST + 2], s_z[4];
static volatile uint32_t s_w;

void om_tuner_feed(const float *l, const float *r, uint32_t n)
{
    static uint32_t k;
    for (uint32_t i = 0; i < n; i++) {
        float v = 0.5f * (l[i] + r[i]);
        for (int p = 0; p < 4; p++) { s_z[p] += 0.0633f * (v - s_z[p]) + 1e-20f; v = s_z[p]; }    /* four poles at 500 Hz */
        if (++k >= 8) { k = 0; s_ring[s_w % RING] = v; s_w++; }
    }
}

static float match(int lag)         /* 1 = repeats exactly */
{
    const float *a = s_x, *b = s_x + lag;
    float r = 0, m = 1e-12f;
    for (int i = 0; i < WIN; i++) { r += a[i] * b[i]; m += a[i] * a[i] + b[i] * b[i]; }
    return 2 * r / m;
}
static float top(int lag)           /* parabola through three points */
{
    float a = match(lag - 1), b = match(lag), c = match(lag + 1), d = a - 2 * b + c;
    return (float)lag + (d < 0 ? 0.5f * (a - c) / d : 0);
}

/* height of the peak between the samples, or 0 if there is none here */
static float peak(const float *q, int i)
{
    float a = q[i - 1], b = q[i], c = q[i + 1], d = a - 2 * b + c;
    return b < a || b < c || d >= 0 ? 0 : b - (a - c) * (a - c) / (8 * d);
}

float om_tuner_pitch(void)
{
    static float q[FIRST + 2];
    const int len = WIN + LAST + 2;
    uint32_t w = s_w;
    float e = 0, dc = 0, best = 0;
    int lag, period = 0;
    if (w < (uint32_t)len) return 0;
    for (int i = 0; i < len; i++) { s_x[i] = s_ring[(w - (uint32_t)len + (uint32_t)i) % RING]; dc += s_x[i]; }
    dc /= (float)len;
    for (int i = 0; i < len; i++) { s_x[i] -= dc; e += s_x[i] * s_x[i]; }
    if (e / (float)len < 2.5e-7f) return 0;                 /* below -66 dB */

    for (lag = 1; lag < FIRST + 2; lag++) q[lag] = match(lag);
    for (lag = 1; lag < FIRST && q[lag] > 0; lag++) {}      /* leave the peak at zero */
    int from = lag;
    for (; lag <= FIRST; lag++) { float h = peak(q, lag); if (h > best) best = h; }
    if (best < 0.85f) return 0;
    for (lag = from; lag <= FIRST; lag++)
        if (peak(q, lag) > 0.93f * best) { period = lag; break; }
    if (!period) return 0;

    float t = top(period);
    for (int k = 2; (float)k * t < (float)LAST; k *= 2) {
        int c = (int)((float)k * t + 0.5f), m = c;
        for (int j = c - 1; j <= c + 1; j++) if (match(j) > match(m)) m = j;
        if (match(m) < 0.8f) break;
        t = top(m) / (float)k;
    }
    return SR / t;
}

int om_tuner_note(float hz, float *cents)
{
    float n = 69.0f + 12.0f * log2f(hz / 440.0f);
    int k = (int)floorf(n + 0.5f);
    if (cents) *cents = 100.0f * (n - (float)k);
    return k;
}
